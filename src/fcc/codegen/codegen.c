#include "codegen.h"
#include "codegen_decl.h"
#include "codegen_expr.h"
#include "codegen_type.h"

#include "align.h"

#include <assert.h>

void value_slot_init(struct AggValueSlot *slot, struct IrValue *addr)
{
    slot->addr = addr;
    slot->zeroed = false;
}

void codegen_zero_init(struct codegen *ctx, struct QualType *type, struct AggValueSlot *dst)
{
    if (dst->zeroed)
        return;

    struct QualType *canon = type_canonical(ctx->ast, type);
    if (IsAggregateType(canon)) {
        size_t size = type_sizeof(ctx->ast, canon);
        size_t align = type_alignof(ctx->ast, canon);
        struct IrValue *value = ir_value_iconst(ctx->module, ir_type_i8(), mpi(0));
        struct IrValue *len = ir_value_iconst(ctx->module, ir_type_i64(), mpi(size));
        ir_emit_memset(&ctx->builder, dst->addr, value, len, align);
    } else {
        struct IrType *type = codegen_type(ctx, canon);
        struct IrValue *zero = ir_value_zero(ctx->module, type);
        codegen_store(ctx, canon, dst->addr, zero);
    }

    dst->zeroed = true;
}

struct IrValue *codegen_alloca(struct codegen *ctx, struct QualType *type)
{
    size_t align = type_alignof(ctx->ast, type);
    return ir_emit_alloca(&ctx->builder, codegen_memory_type(ctx, type), align);
}

struct IrValue *codegen_load(struct codegen *ctx, struct QualType *type, struct IrValue *addr)
{
    struct QualType *canon = type_canonical(ctx->ast, type);
    if (IsAggregateType(canon))
        return addr;

    size_t align = type_alignof(ctx->ast, canon);
    if (IsBoolType(canon)) {
        struct IrValue *value = ir_emit_load(&ctx->builder, ir_type_i8(), addr, 0, align);
        return ir_emit_ireduce(&ctx->builder, value, ir_type_i1(), false);
    }

    return ir_emit_load(&ctx->builder, codegen_type(ctx, canon), addr, 0, align);
}

void codegen_store(struct codegen *ctx, struct QualType *type, struct IrValue *dst, struct IrValue *value)
{
    struct QualType *canon = type_canonical(ctx->ast, type);
    size_t align = type_alignof(ctx->ast, canon);

    if (IsAggregateType(canon)) {
        size_t size = type_sizeof(ctx->ast, canon);
        struct IrValue *len = ir_value_iconst(ctx->module, ir_type_i64(), mpi(size));
        ir_emit_memcpy(&ctx->builder, dst, value, len, align);
        return;
    }

    if (IsBoolType(canon)) {
        struct IrType *type = codegen_memory_type(ctx, canon);
        struct IrValue *stored = ir_emit_uextend(&ctx->builder, value, type);
        ir_emit_store(&ctx->builder, dst, stored, 0, align);
        return;
    }

    ir_emit_store(&ctx->builder, dst, value, 0, align);
}

struct IrValue *codegen_gep(struct codegen *ctx, struct PointerType *type, struct IrValue *ptr, struct IrValue *idx,
                            bool nuw)
{
    return ir_emit_gep(&ctx->builder, codegen_memory_type(ctx, type->pointee), ptr, idx, nuw);
}

struct IrValue *codegen_array_gep(struct codegen *ctx, struct IncompleteArrayType *type, struct IrValue *ptr,
                                  struct IrValue *idx, bool nuw)
{
    return ir_emit_array_gep(&ctx->builder, codegen_array_type(ctx, type), ptr, idx, nuw);
}

struct IrValue *codegen_struct_gep(struct codegen *ctx, struct RecordType *type, struct FieldDecl *field,
                                   struct IrValue *ptr)
{
    return ir_emit_struct_gep(&ctx->builder, codegen_struct_type(ctx, type), ptr, field->index, true);
}

static struct IrValue *codegen_member_path(struct codegen *ctx, struct RecordType *type, struct IrValue *ptr,
                                           size_t num_paths, struct FieldDecl **paths)
{
    for (size_t i = 0; i < num_paths; i++) {
        struct FieldDecl *path = paths[i];
        struct RecordDecl *record = type->decl;

        if (!record->is_union) {
            ptr = codegen_struct_gep(ctx, type, path, ptr);
        }

        if (i + 1 == num_paths)
            break;

        assert(IsRecordType(path->type));
        type = type_container_of(path->type, struct RecordType);
    }

    return ptr;
}

struct IrValue *codegen_member(struct codegen *ctx, struct RecordType *type, struct ValueDecl *decl,
                               struct IrValue *ptr)
{
    if (decl->kind == FieldDecl) {
        auto field = container_of(decl, struct FieldDecl, decl);
        return codegen_member_path(ctx, type, ptr, 1, &field);
    }

    assert(decl->kind == IndirectFieldDecl);
    auto field = container_of(decl, struct IndirectFieldDecl, decl);
    return codegen_member_path(ctx, type, ptr, field->num_paths, field->paths);
}

enum SystemVSlot {
    SYSV_SLOT_NONE,
    SYSV_SLOT_GP,
    SYSV_SLOT_FP,
    SYSV_SLOT_STACK,
};

static void sysv_merge_arguments(enum SystemVSlot slots[2], size_t offset, size_t size, enum SystemVSlot kind)
{
    if (size + offset > 16) {
        slots[0] = SYSV_SLOT_STACK;
        slots[1] = SYSV_SLOT_STACK;
        return;
    }

    size_t begin = offset / 8;
    size_t end = (offset + size - 1) / 8;

    for (size_t i = begin; i <= end; i++) {
        if (slots[i] == SYSV_SLOT_NONE) {
            slots[i] = kind;
        } else if (slots[i] != kind) {
            slots[i] = SYSV_SLOT_STACK;
        }
    }
}

static void codegen_sysv_classify_slots(struct codegen *ctx, struct QualType *type, size_t base,
                                        enum SystemVSlot slots[2])
{
    size_t size = type_sizeof(ctx->ast, type);

    struct QualType *canon = type_canonical(ctx->ast, type);
    if (IsBuiltinClass(canon, LongDouble)) {
        sysv_merge_arguments(slots, base, size, SYSV_SLOT_STACK);
        return;
    }

    if (IsFloatingType(canon)) {
        sysv_merge_arguments(slots, base, size, SYSV_SLOT_FP);
        return;
    }

    if (IsIntegerType(canon) || IsPointerType(canon)) {
        sysv_merge_arguments(slots, base, size, SYSV_SLOT_GP);
        return;
    }

    if (IsConstantArrayType(canon)) {
        auto arr_ty = type_container_of(canon, struct ConstantArrayType);
        size_t elem_size = type_sizeof(ctx->ast, arr_ty->elem);

        for (size_t i = 0; i < arr_ty->size; i++) {
            size_t offset = i * elem_size;
            codegen_sysv_classify_slots(ctx, arr_ty->elem, base + offset, slots);
        }

        return;
    }

    if (IsRecordType(canon)) {
        auto record_ty = type_container_of(canon, struct RecordType);

        size_t offset = 0;
        struct RecordDecl *record = type_record_decl(record_ty);

        struct ValueDecl *it = nullptr;
        while ((it = record_next(it, record))) {
            if (it->kind != FieldDecl)
                continue;

            auto field = container_of(it, struct FieldDecl, vdecl);
            size_t align = decl_alignof(ctx->ast, it);
            offset = ALIGN(offset, align);

            codegen_sysv_classify_slots(ctx, field->type, base + offset, slots);
            offset += type_sizeof(ctx->ast, field->type);
        }

        return;
    }

    sysv_merge_arguments(slots, base, size, SYSV_SLOT_STACK);
}

static struct IrType *codegen_registers_type(struct codegen *ctx, struct abi_registers *abi)
{
    size_t num_regs = abi->num_gp + abi->num_fp;
    assert(num_regs > 0 && num_regs <= 2);

    struct IrType *ty_i64 = ir_type_i64();
    struct IrType *ty_f64 = ir_type_f64();

    if (num_regs == 1)
        return abi->num_gp ? ty_i64 : ty_f64;

    bool gp_second = (abi->num_gp == 2) || (!abi->gp_first && abi->num_gp);
    struct IrType *fields[2] = {
        abi->gp_first ? ty_i64 : ty_f64,
        gp_second ? ty_i64 : ty_f64,
    };

    return &ir_type_struct(ctx->module, "", 2, fields)->type;
}

void codegen_classify_registers(struct codegen *ctx, struct QualType *type, struct abi_registers *abi)
{
    abi->gp_first = false;
    abi->num_gp = 0;
    abi->num_fp = 0;

    struct QualType *canon = type_canonical(ctx->ast, type);
    if (!IsAggregateType(canon)) {
        if (IsBuiltinClass(canon, LongDouble))
            return;

        bool fp = IsFloatingType(canon);
        abi->gp_first = !fp;
        abi->num_gp = !fp;
        abi->num_fp = fp;
        return;
    }

    enum SystemVSlot slots[2] = {
        SYSV_SLOT_NONE,
        SYSV_SLOT_NONE,
    };
    codegen_sysv_classify_slots(ctx, canon, 0, slots);

    if (slots[0] == SYSV_SLOT_STACK || slots[1] == SYSV_SLOT_STACK)
        return;

    abi->gp_first = (slots[0] == SYSV_SLOT_GP);
    for (size_t i = 0; i < 2; i++) {
        abi->num_gp += (slots[i] == SYSV_SLOT_GP);
        abi->num_fp += (slots[i] == SYSV_SLOT_FP);
    }
}

static inline void abi_argument_init_coerce(struct abi_type *abi, struct IrType *type)
{
    abi->kind = ABI_TYPE_COERCE;
    abi->noundef = false;
    abi->type = type;
    abi->byval = nullptr;
    abi->extend = IR_EXT_NONE;
}

static inline void abi_argument_init_direct(struct abi_type *abi, struct IrType *type, bool noundef)
{
    abi->kind = ABI_TYPE_DIRECT;
    abi->noundef = noundef;
    abi->type = type;
    abi->byval = nullptr;
    abi->extend = IR_EXT_NONE;
}

static inline void abi_argument_init_indirect(struct abi_type *abi, struct IrType *type, struct IrType *byval,
                                              bool noundef)
{
    abi->kind = ABI_TYPE_INDIRECT;
    abi->noundef = noundef;
    abi->type = type;
    abi->byval = byval;
    abi->extend = IR_EXT_NONE;
}

static inline bool ir_type_is_integer(struct IrType *type)
{
    switch (type->kind) {
    case IR_TYPE_I1:
    case IR_TYPE_I8:
    case IR_TYPE_I16:
    case IR_TYPE_I32:
    case IR_TYPE_I64:
    case IR_TYPE_I128:
        return true;
    default:
        return false;
    }
}

static inline size_t ir_type_bitsof(struct IrType *type)
{
    switch (type->kind) {
    case IR_TYPE_I1:
        return 1;
    case IR_TYPE_I8:
        return 8;
    case IR_TYPE_I16:
        return 16;
    case IR_TYPE_I32:
        return 32;
    case IR_TYPE_I64:
        return 64;
    case IR_TYPE_I128:
        return 128;
    default:
        unreachable();
    }
}

static struct IrValue *codegen_cast_coerce(struct codegen *ctx, struct IrValue *value, struct IrType *type)
{
    struct IrType *from = value->type;
    if (from == type)
        return value;

    if (type == ir_type_ptr() && ir_type_is_integer(from))
        return ir_emit_int_to_ptr(&ctx->builder, value);

    if (from == ir_type_ptr() && ir_type_is_integer(type))
        return ir_emit_ptr_to_int(&ctx->builder, value, type);

    if (ir_type_is_integer(from) && ir_type_is_integer(type)) {
        size_t src_bits = ir_type_bitsof(from);
        size_t dst_bits = ir_type_bitsof(type);

        if (dst_bits < src_bits)
            return ir_emit_ireduce(&ctx->builder, value, type, false);

        if (dst_bits > src_bits)
            return ir_emit_uextend(&ctx->builder, value, type);
    }

    return value;
}

static inline bool abi_is_direct_scalar(struct abi_type *abi)
{
    if (abi->kind != ABI_TYPE_DIRECT)
        return false;

    return abi->type == ir_type_ptr() || ir_type_is_integer(abi->type);
}

static inline struct ValueDecl *record_single(struct RecordDecl *record)
{
    if (record->num_fields != 1)
        return nullptr;

    struct ValueDecl *it = nullptr;
    while ((it = record_next(it, record))) {
        if (sv_empty(it->symbol))
            continue;

        return it;
    }

    unreachable();
}

struct IrValue *codegen_load_return(struct codegen *ctx, struct QualType *type, struct IrValue *src)
{
    struct abi_type abi;
    codegen_classify_return(ctx, type, &abi);

    if (!abi_is_direct_scalar(&abi))
        goto fallback;

    struct QualType *canon = type_canonical(ctx->ast, type);
    if (!IsRecordType(canon))
        goto fallback;

    auto record_ty = type_container_of(canon, struct RecordType);
    struct RecordDecl *record = type_record_decl(record_ty);

    struct ValueDecl *field = record_single(record);
    if (!field)
        goto fallback;

    struct IrValue *addr = codegen_member(ctx, record_ty, field, src);
    struct IrValue *value = codegen_load(ctx, field->type, addr);
    return codegen_cast_coerce(ctx, value, abi.type);

fallback:
    size_t align = type_alignof(ctx->ast, type);
    return ir_emit_load(&ctx->builder, abi.type, src, 0, align);
}

static void codegen_store_return(struct codegen *ctx, struct QualType *type, struct IrValue *dst, struct IrValue *value)
{
    struct abi_type abi;
    codegen_classify_return(ctx, type, &abi);

    if (!abi_is_direct_scalar(&abi))
        goto fallback;

    struct QualType *canon = type_canonical(ctx->ast, type);
    if (!IsRecordType(canon))
        goto fallback;

    auto record_ty = type_container_of(canon, struct RecordType);
    struct RecordDecl *record = type_record_decl(record_ty);

    struct ValueDecl *field = record_single(record);
    if (!field)
        goto fallback;

    struct IrValue *addr = codegen_member(ctx, record_ty, field, dst);
    struct IrValue *cast = codegen_cast_coerce(ctx, value, codegen_type(ctx, field->type));
    codegen_store(ctx, field->type, addr, cast);
    return;

fallback:
    size_t align = type_alignof(ctx->ast, type);
    ir_emit_store(&ctx->builder, dst, value, 0, align);
}

static enum IrExtendKind codegen_integer_extend(struct codegen *ctx, struct QualType *type)
{
    if (target_aarch64(ctx->target) && target_linux(ctx->target))
        return IR_EXT_NONE;

    struct QualType *canon = type_canonical(ctx->ast, type);
    if (!IsIntegerType(canon))
        return IR_EXT_NONE;

    if (type_sizeof(ctx->ast, canon) >= 4)
        return IR_EXT_NONE;

    return IsUnsignedIntegerOrEnumerationType(ctx->ast, canon) ? IR_EXT_ZERO : IR_EXT_SIGN;
}

static inline struct IrType *small_argument_type(struct codegen *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx->ast, type);
    if (!IsRecordType(canon))
        return ir_type_i64();

    auto record_ty = type_container_of(canon, struct RecordType);
    struct RecordDecl *record = type_record_decl(record_ty);

    struct ValueDecl *field = record_single(record);
    if (!field)
        return ir_type_i64();

    struct QualType *member_ty = type_canonical(ctx->ast, field->type);
    if (!IsPointerType(member_ty))
        return ir_type_i64();

    return ir_type_ptr();
}

void codegen_classify_argument(struct codegen *ctx, struct QualType *type, struct abi_type *abi)
{
    struct QualType *canon = type_canonical(ctx->ast, type);
    if (!IsAggregateType(canon)) {
        abi_argument_init_direct(abi, codegen_type(ctx, canon), true);
        abi->extend = codegen_integer_extend(ctx, canon);
        return;
    }

    struct target *target = ctx->target;
    if (target_x86_64(target)) {
        struct abi_registers regs;
        codegen_classify_registers(ctx, canon, &regs);

        size_t num_regs = regs.num_gp + regs.num_fp;
        if (num_regs == 0) {
            struct IrType *byval_ty = codegen_type(ctx, canon);
            abi_argument_init_indirect(abi, ir_type_ptr(), byval_ty, true);
            return;
        }

        abi_argument_init_coerce(abi, codegen_registers_type(ctx, &regs));
        return;
    }

    if (target_aarch64(target)) {
        size_t num_members = 0;
        struct QualType *member = nullptr;

        if (IsHomogeneousType(ctx->ast, canon, &member, &num_members)) {
            struct IrType *member_ty = codegen_type(ctx, member);
            struct IrArrayType *param_ty = ir_type_array(ctx->module, num_members, member_ty);
            abi_argument_init_coerce(abi, &param_ty->type);
            return;
        }

        size_t size = type_sizeof(ctx->ast, canon);
        if (size <= 8) {
            abi_argument_init_coerce(abi, small_argument_type(ctx, canon));
            return;
        }

        if (size <= 16) {
            struct IrArrayType *i64x2 = ir_type_array(ctx->module, 2, ir_type_i64());
            abi_argument_init_coerce(abi, &i64x2->type);
            return;
        }

        abi_argument_init_indirect(abi, ir_type_ptr(), nullptr, true);
        return;
    }

    unreachable();
}

static void codegen_signature_add_argument(struct codegen *ctx, struct IrSignature *sig, struct QualType *type,
                                           bool is_variadic)
{
    struct abi_type abi;
    codegen_classify_argument(ctx, type, &abi);

    if (abi.byval != nullptr) {
        ir_signature_add_param(ctx->module, sig, abi.byval, IR_PARAM_BYVAL, abi.extend, abi.noundef, is_variadic);
    } else if (abi.kind == ABI_TYPE_INDIRECT) {
        ir_signature_add_param(ctx->module, sig, abi.type, IR_PARAM_DEAD_ON_RETURN, abi.extend, abi.noundef,
                               is_variadic);
    } else {
        ir_signature_add_param(ctx->module, sig, abi.type, IR_PARAM_NONE, abi.extend, abi.noundef, is_variadic);
    }
}

static inline struct IrValue *codegen_argument_load(struct codegen *ctx, struct Expr *expr, struct IrValue *value)
{
    expr = expr_unsugar(expr);

    struct abi_type abi;
    codegen_classify_argument(ctx, expr->type, &abi);

    if (abi.kind == ABI_TYPE_DIRECT)
        return value;

    if (abi.kind == ABI_TYPE_INDIRECT) {
        if (expr->kind == CallExpr)
            return value;

        struct IrValue *dst = codegen_alloca(ctx, expr->type);
        codegen_store(ctx, expr->type, dst, value);
        return dst;
    }

    return ir_emit_load(&ctx->builder, abi.type, value, 0, type_alignof(ctx->ast, expr->type));
}

struct IrValue *codegen_argument_store(struct codegen *ctx, struct QualType *type, struct IrValue *value)
{
    struct abi_type abi;
    codegen_classify_argument(ctx, type, &abi);

    if (abi.kind == ABI_TYPE_DIRECT) {
        struct IrValue *dst = codegen_alloca(ctx, type);
        codegen_store(ctx, type, dst, value);
        return dst;
    }

    if (abi.kind == ABI_TYPE_INDIRECT) {
        struct IrValue *dst = ir_emit_alloca(&ctx->builder, ir_type_ptr(), 8);
        ir_emit_store(&ctx->builder, dst, value, 0, 8);
        return value;
    }

    struct IrValue *dst = codegen_alloca(ctx, type);
    ir_emit_store(&ctx->builder, dst, value, 0, type_alignof(ctx->ast, type));
    return dst;
}

static inline struct IrType *codegen_integer_type(size_t size)
{
    switch (size) {
    case 1:
        return ir_type_i8();
    case 2:
        return ir_type_i16();
    case 4:
        return ir_type_i32();
    case 8:
        return ir_type_i64();
    default:
        unreachable();
    }
}

void codegen_classify_return(struct codegen *ctx, struct QualType *type, struct abi_type *abi)
{
    struct QualType *canon = type_canonical(ctx->ast, type);
    if (IsVoidType(canon)) {
        abi_argument_init_direct(abi, nullptr, false);
        return;
    }

    if (!IsAggregateType(canon)) {
        abi_argument_init_direct(abi, codegen_type(ctx, type), false);
        abi->extend = codegen_integer_extend(ctx, canon);
        return;
    }

    struct target *target = ctx->target;
    if (target_x86_64(target)) {
        struct abi_registers regs;
        codegen_classify_registers(ctx, canon, &regs);

        size_t num_regs = regs.num_gp + regs.num_fp;
        if (num_regs == 0) {
            abi_argument_init_indirect(abi, codegen_type(ctx, type), nullptr, false);
            return;
        }

        struct IrType *ret_ty = codegen_registers_type(ctx, &regs);
        if (num_regs == 1) {
            abi_argument_init_direct(abi, ret_ty, false);
            return;
        }

        abi_argument_init_coerce(abi, ret_ty);
        return;
    }

    if (target_aarch64(target)) {
        size_t num_members = 0;
        struct QualType *member = nullptr;

        if (IsHomogeneousType(ctx->ast, canon, &member, &num_members)) {
            abi_argument_init_coerce(abi, codegen_type(ctx, type));
            return;
        }

        size_t size = type_sizeof(ctx->ast, canon);
        if (size <= 8) {
            abi_argument_init_direct(abi, codegen_integer_type(size), false);
            return;
        }

        if (size <= 16) {
            struct IrArrayType *i64x2 = ir_type_array(ctx->module, 2, ir_type_i64());
            abi_argument_init_coerce(abi, &i64x2->type);
            return;
        }

        abi_argument_init_indirect(abi, codegen_type(ctx, type), nullptr, false);
        return;
    }

    unreachable();
}

struct IrSignature *codegen_function_signature(struct codegen *ctx, struct FunctionProtoType *proto_ty, bool noreturn)
{
    struct IrSignature *sig = ir_signature_new(ctx->module, noreturn, proto_ty->is_vararg);

    struct abi_type abi;
    codegen_classify_return(ctx, proto_ty->return_ty, &abi);

    if (abi.kind == ABI_TYPE_INDIRECT) {
        ir_signature_add_param(ctx->module, sig, abi.type, IR_PARAM_SRET, IR_EXT_NONE, false, false);
    } else if (abi.type != nullptr) {
        ir_signature_set_return(sig, abi.type, abi.extend);
    }

    struct QualType *it = nullptr;
    while ((it = proto_next(ctx->ast, it, proto_ty))) {
        codegen_signature_add_argument(ctx, sig, it, false);
    }

    return sig;
}

static inline struct FunctionProtoType *codegen_call_prototype(struct codegen *ctx, struct CallExpr *expr)
{
    struct QualType *canon = type_canonical(ctx->ast, expr->callee->type);
    if (IsPointerType(canon)) {
        struct QualType *pointee = GetPointeeType(ctx->ast, canon);
        canon = type_canonical(ctx->ast, pointee);
    }

    assert(IsFunctionProtoType(canon));
    return type_container_of(canon, struct FunctionProtoType);
}

static inline struct IrSignature *codegen_call_signature(struct codegen *ctx, struct CallExpr *expr, bool noreturn)
{
    struct FunctionProtoType *proto_ty = codegen_call_prototype(ctx, expr);
    struct IrSignature *sig = codegen_function_signature(ctx, proto_ty, noreturn);

    struct Expr *it;
    size_t index = 0;

    list_for_each_entry (it, &expr->args, node) {
        if (index >= proto_ty->num_params) {
            assert(proto_ty->is_vararg);
            codegen_signature_add_argument(ctx, sig, it->type, true);
        }

        index++;
    }

    return sig;
}

static struct IrValue **codegen_exprs(struct codegen *ctx, struct list_head *exprs)
{
    size_t index = 0;
    struct IrValue **new = arena_bump(&ctx->arena, list_count_nodes(exprs) * sizeof(*new));

    struct Expr *it;
    list_for_each_entry (it, exprs, node) {
        new[index++] = codegen_expr(ctx, it);
    }

    return new;
}

static struct IrValue **codegen_call_arguments(struct codegen *ctx, struct CallExpr *expr, struct IrValue *dst)
{
    struct abi_type return_abi;
    codegen_classify_return(ctx, expr->type, &return_abi);

    size_t index = 0;
    struct IrValue **args = codegen_exprs(ctx, &expr->args);

    size_t count = list_count_nodes(&expr->args) + 1;
    struct IrValue **new = arena_bump(&ctx->arena, count * sizeof(*new));

    if (return_abi.kind == ABI_TYPE_INDIRECT) {
        new[index++] = dst;
    }

    struct Expr *it;
    list_for_each_entry (it, &expr->args, node) {
        new[index++] = codegen_argument_load(ctx, it, *args++);
    }

    return new;
}

static struct IrValue *codegen_call_internal(struct codegen *ctx, struct CallExpr *expr, struct IrValue *dst)
{
    struct abi_type return_abi;
    codegen_classify_return(ctx, expr->type, &return_abi);

    struct FunctionDecl *fn_decl = call_function_definition(expr);
    bool noreturn = fn_decl && fn_decl->is_noreturn;

    struct IrValue *callee = codegen_expr(ctx, expr->callee);
    struct IrSignature *sig = codegen_call_signature(ctx, expr, noreturn);

    struct IrValue **args = codegen_call_arguments(ctx, expr, dst);
    struct IrValue *result = ir_emit_call(&ctx->builder, sig, callee, args);

    if (sig->noreturn) {
        ir_emit_unreachable(&ctx->builder);
    }

    if (dst == nullptr)
        return result;

    if (return_abi.kind != ABI_TYPE_INDIRECT) {
        codegen_store_return(ctx, expr->type, dst, result);
    }

    return dst;
}

struct IrValue *codegen_call(struct codegen *ctx, struct CallExpr *expr)
{
    struct QualType *canon = type_canonical(ctx->ast, expr->type);

    struct IrValue *dst = nullptr;
    if (IsAggregateType(canon)) {
        dst = codegen_alloca(ctx, expr->type);
    }

    return codegen_call_internal(ctx, expr, dst);
}

void codegen_call_aggregate(struct codegen *ctx, struct CallExpr *expr, struct IrValue *dst)
{
    codegen_call_internal(ctx, expr, dst);
}

static void break_push(struct codegen *ctx, struct break_ctx *brk, enum break_kind kind, struct IrBlock *bb_break)
{
    brk->kind = kind;
    brk->prev = ctx->brk;
    brk->bb_break = bb_break;
    ctx->brk = brk;
}

void loop_push(struct codegen *ctx, struct loop_ctx *loop, struct IrBlock *bb_break, struct IrBlock *bb_continue)
{
    break_push(ctx, &loop->brk, BREAK_LOOP, bb_break);
    loop->bb_continue = bb_continue;
}

void switch_push(struct codegen *ctx, struct switch_ctx *sw, struct IrBlock *bb_break, struct IrBlock *bb_default,
                 struct SwitchInst *inst)
{
    break_push(ctx, &sw->brk, BREAK_SWITCH, bb_break);
    sw->inst = inst;
    sw->entry = nullptr;
    sw->bb_case = nullptr;
    sw->bb_default = bb_default;
}

void break_pop(struct codegen *ctx)
{
    ctx->brk = ctx->brk->prev;
}

struct IrBlock *codegen_block_new(struct codegen *ctx)
{
    return ir_block_new(&ctx->builder, 0, nullptr);
}

void codegen_block(struct codegen *ctx, struct IrBlock *block)
{
    struct IrBuilder *builder = &ctx->builder;
    ir_emit_br(builder, block, nullptr);

    if (list_empty(&builder->function->blocks) || !list_empty(&block->preds)) {
        ir_builder_append(builder, block);
    }
}

void codegen_branch(struct codegen *ctx, struct IrBlock *block)
{
    ir_emit_br(&ctx->builder, block, nullptr);
}

void codegen_branch_with(struct codegen *ctx, struct IrBlock *block, struct IrValue *args[])
{
    ir_emit_br(&ctx->builder, block, args);
}

void codegen_init(struct codegen *ctx, struct ASTContext *ast, struct IrModule *module)
{
    ctx->brk = nullptr;
    ctx->fn_decl = nullptr;
    ctx->fn_return = nullptr;
    ctx->fn_return_block = nullptr;

    ctx->ast = ast;
    ctx->module = module;
    ctx->target = ast->target;

    ctx->types = RB_ROOT;
    ctx->blocks = RB_ROOT;
    ctx->values = RB_ROOT;
    ctx->globals = RB_ROOT;
    ctx->deferred = RB_ROOT;
    ctx->functions = RB_ROOT;

    arena_init(&ctx->arena);
}

struct decl_entry {
    struct Decl *key;
    void *value;
    struct rb_node node;
};

static struct decl_entry *decl_get(struct rb_root *root, struct Decl *key)
{
    struct rb_node *cur = root->rb_node;

    while (cur) {
        auto data = rb_entry(cur, struct decl_entry, node);

        ptrdiff_t c = key - data->key;
        if (c < 0) {
            cur = cur->rb_left;
        } else if (c > 0) {
            cur = cur->rb_right;
        } else {
            return data;
        }
    }

    return nullptr;
}

static struct decl_entry *decl_put(struct codegen *ctx, struct rb_root *root, struct Decl *key)
{
    struct rb_node **cur = &root->rb_node;
    struct rb_node *parent = nullptr;

    while (*cur) {
        parent = *cur;
        auto data = rb_entry(*cur, struct decl_entry, node);

        ptrdiff_t c = key - data->key;
        if (c < 0) {
            cur = &(*cur)->rb_left;
        } else if (c > 0) {
            cur = &(*cur)->rb_right;
        } else {
            return data;
        }
    }

    struct decl_entry *new = arena_bump(&ctx->arena, sizeof *new);
    new->key = key;
    new->value = nullptr;

    rb_link_node(&new->node, parent, cur);
    rb_insert_color(&new->node, root);
    return new;
}

struct IrType *codegen_get_type(struct codegen *ctx, struct Decl *key)
{
    struct decl_entry *found = decl_get(&ctx->types, key);
    return found ? found->value : nullptr;
}

void codegen_put_type(struct codegen *ctx, struct Decl *key, struct IrType *addr)
{
    struct decl_entry *found = decl_put(ctx, &ctx->types, key);
    found->value = addr;
}

struct IrBlock *codegen_get_block(struct codegen *ctx, struct Decl *key)
{
    struct decl_entry *found = decl_get(&ctx->blocks, key);
    return found ? found->value : nullptr;
}

void codegen_put_block(struct codegen *ctx, struct Decl *key, struct IrBlock *addr)
{
    struct decl_entry *found = decl_put(ctx, &ctx->blocks, key);
    found->value = addr;
}

struct IrValue *codegen_get_value(struct codegen *ctx, struct Decl *key)
{
    struct decl_entry *found = decl_get(&ctx->values, key);
    return found ? found->value : nullptr;
}

void codegen_put_value(struct codegen *ctx, struct Decl *key, struct IrValue *addr)
{
    struct decl_entry *found = decl_put(ctx, &ctx->values, key);
    found->value = addr;
}

struct IrGlobal *codegen_get_global(struct codegen *ctx, struct Decl *key)
{
    struct decl_entry *found = decl_get(&ctx->globals, key);
    return found ? found->value : nullptr;
}

void codegen_put_global(struct codegen *ctx, struct Decl *key, struct IrGlobal *addr)
{
    struct decl_entry *found = decl_put(ctx, &ctx->globals, key);
    found->value = addr;
}

struct IrFunction *codegen_get_function(struct codegen *ctx, struct Decl *key)
{
    struct decl_entry *found = decl_get(&ctx->functions, key);
    return found ? found->value : nullptr;
}

void codegen_put_function(struct codegen *ctx, struct Decl *key, struct IrFunction *addr)
{
    struct decl_entry *found = decl_put(ctx, &ctx->functions, key);
    found->value = addr;
}

void codegen_del_deferred(struct codegen *ctx, struct FunctionDecl *decl)
{
    struct rb_node *cur = ctx->deferred.rb_node;

    while (cur) {
        auto data = rb_entry(cur, struct FunctionEmit, node);

        ptrdiff_t c = decl - data->decl;
        if (c < 0) {
            cur = cur->rb_left;
        } else if (c > 0) {
            cur = cur->rb_right;
        } else {
            rb_erase(&data->node, &ctx->deferred);
            break;
        }
    }
}

void codegen_put_deferred(struct codegen *ctx, struct FunctionDecl *decl)
{
    struct rb_node **cur = &ctx->deferred.rb_node;
    struct rb_node *parent = nullptr;

    while (*cur) {
        parent = *cur;
        auto data = rb_entry(*cur, struct FunctionEmit, node);

        ptrdiff_t c = decl - data->decl;
        if (c < 0) {
            cur = &(*cur)->rb_left;
        } else if (c > 0) {
            cur = &(*cur)->rb_right;
        } else {
            return;
        }
    }

    struct FunctionEmit *new = arena_bump(&ctx->arena, sizeof *new);
    new->decl = decl;

    rb_link_node(&new->node, parent, cur);
    rb_insert_color(&new->node, &ctx->deferred);
}

void codegen_translation_unit(struct codegen *ctx, struct TranslationUnitDecl *unit)
{
    struct DeclGroup *group;
    list_for_each_entry (group, &unit->groups, node) {
        struct Decl *decl;
        list_for_each_entry (decl, &group->decls, node) {
            codegen_decl(ctx, decl);
        }
    }

    codegen_deferred_functions(ctx);
    arena_dispose(&ctx->arena);
}
