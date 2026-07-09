#include "codegen_expr.h"
#include "codegen_decl.h"
#include "codegen_stmt.h"
#include "codegen_type.h"

#include <assert.h>

static inline struct IrValue *codegen_block_param(struct IrBlock *block)
{
    struct IrParamValue *param = list_first_entry(&block->params, struct IrParamValue, node);
    return &param->value;
}

static inline struct IrValue *codegen_zero(struct codegen *ctx, struct QualType *type)
{
    return ir_value_zero(ctx->module, codegen_type(ctx, type));
}

static inline struct IrValue *codegen_iconst(struct codegen *ctx, struct QualType *type, struct mpi value)
{
    return ir_value_iconst(ctx->module, codegen_type(ctx, type), value);
}

static inline struct IrValue *codegen_fconst(struct codegen *ctx, struct QualType *type, f64 value)
{
    return ir_value_fconst(ctx->module, codegen_type(ctx, type), value);
}

static inline struct IrValue *codegen_iadd_imm(struct IrBuilder *ctx, struct IrValue *lhs, u64 rhs)
{
    struct IrValue *imm = ir_value_iconst(ctx->module, lhs->type, mpi(rhs));
    return ir_emit_iadd(ctx, lhs, imm, false);
}

static inline struct IrValue *codegen_imul_imm(struct IrBuilder *ctx, struct IrValue *lhs, u64 rhs)
{
    struct IrValue *imm = ir_value_iconst(ctx->module, lhs->type, mpi(rhs));
    return ir_emit_imul(ctx, lhs, imm, false);
}

static inline struct IrValue *codegen_sdiv_imm(struct IrBuilder *ctx, struct IrValue *lhs, u64 rhs)
{
    struct IrValue *imm = ir_value_iconst(ctx->module, lhs->type, mpi(rhs));
    return ir_emit_sdiv(ctx, lhs, imm, true);
}

static inline struct IrValue *codegen_bxor_imm(struct IrBuilder *ctx, struct IrValue *lhs, u64 rhs)
{
    struct IrValue *imm = ir_value_iconst(ctx->module, lhs->type, mpi(rhs));
    return ir_emit_bxor(ctx, lhs, imm);
}

static struct FieldDecl *codegen_union_field(struct codegen *ctx, struct RecordDecl *record)
{
    size_t field_size = 0;
    struct FieldDecl *found = nullptr;

    struct ValueDecl *it = nullptr;
    while ((it = record_next(it, record))) {
        if (it->kind != FieldDecl)
            continue;

        auto field = container_of(it, struct FieldDecl, vdecl);
        size_t size = type_sizeof(ctx->ast, field->type);
        size_t align = decl_alignof(ctx->ast, it);
        size_t size_aligned = aligned(size, align);

        if (!found || size_aligned > field_size) {
            found = field;
            field_size = size_aligned;
        }
    }

    return found;
}

static struct IrValue *codegen_union(struct codegen *ctx, struct RecordType *union_ty, struct FieldDecl *field,
                                     struct IrValue *value)
{
    struct IrValue *values[2] = {value};

    size_t union_size = type_sizeof(ctx->ast, CreateRecordType(ctx->ast, union_ty->decl));
    size_t field_size = type_sizeof(ctx->ast, field->type);

    if (union_size > field_size) {
        size_t pad = union_size - field_size;
        struct IrType *ty_i8 = ir_type_i8();
        struct IrValue **elems = arena_bump(&ctx->arena, pad * sizeof(*elems));

        for (size_t i = 0; i < pad; i++) {
            elems[i] = ir_value_iconst(ctx->module, ty_i8, mpi(0));
        }

        struct IrArrayType *array_ty = ir_type_array(ctx->module, pad, ir_type_i8());
        values[1] = ir_value_array(ctx->module, array_ty, elems);
    }

    struct IrStructType *struct_ty = codegen_union_type(ctx, union_ty, field);
    return ir_value_struct(ctx->module, struct_ty, values);
}

static struct IrValue *codegen_gep_imm(struct codegen *ctx, struct PointerType *type, struct IrValue *ptr, size_t index)
{
    if (index == 0)
        return ptr;

    struct IrValue *idx = codegen_iconst(ctx, GetIntPtrType(ctx->ast), mpi(index));
    return codegen_gep(ctx, type, ptr, idx, false);
}

static inline void codegen_array_tail(struct codegen *ctx, struct PointerType *type, struct AggValueSlot *dst,
                                      size_t lo, size_t hi)
{
    if (dst->zeroed || lo >= hi)
        return;

    struct IrValue *begin = codegen_gep_imm(ctx, type, dst->addr, lo);
    struct IrValue *end = codegen_gep_imm(ctx, type, dst->addr, hi);

    struct IrType *ty_ptr = ir_type_ptr();
    struct IrBlock *bb_body = ir_block_new(&ctx->builder, 1, &ty_ptr);
    struct IrBlock *bb_next = codegen_block_new(ctx);
    codegen_branch_with(ctx, bb_body, &begin);

    codegen_block(ctx, bb_body);
    struct IrValue *current = codegen_block_param(bb_body);

    struct AggValueSlot slot;
    value_slot_init(&slot, current);
    codegen_zero_init(ctx, type->pointee, &slot);

    struct IrValue *next = codegen_gep_imm(ctx, type, current, 1);
    struct IrValue *cond = ir_emit_icmp_eq(&ctx->builder, next, end);
    ir_emit_brif(&ctx->builder, cond, bb_next, bb_body, nullptr, &next);

    codegen_block(ctx, bb_next);
}

static inline size_t min(size_t a, size_t b)
{
    return a < b ? a : b;
}

static inline size_t offset_alignof(size_t offset, size_t align)
{
    if (offset == 0)
        return align;

    return min(align, offset & -offset);
}

static inline void codegen_zero_padding(struct codegen *ctx, struct QualType *type, struct AggValueSlot *slot,
                                        size_t lo, size_t hi)
{
    if (slot->zeroed || lo >= hi)
        return;

    struct IrValue *dst = slot->addr;
    if (lo != 0) {
        struct IrValue *offset = ir_value_iconst(ctx->module, ir_type_i64(), mpi(lo));
        dst = ir_emit_gep(&ctx->builder, ir_type_i8(), dst, offset, false);
    }

    size_t align = offset_alignof(lo, type_alignof(ctx->ast, type));
    struct IrValue *value = ir_value_iconst(ctx->module, ir_type_i8(), mpi(0));
    struct IrValue *len = ir_value_iconst(ctx->module, ir_type_i64(), mpi(hi - lo));
    ir_emit_memset(&ctx->builder, dst, value, len, align);
}

static void codegen_init_expr(struct codegen *ctx, struct InitListExpr *expr, struct AggValueSlot *dst)
{
    struct QualType *canon = type_canonical(ctx->ast, expr->type);
    if (IsArrayType(canon)) {
        auto arr_ty = type_container_of(canon, struct IncompleteArrayType);

        struct QualType *decay = type_decay(ctx->ast, canon);
        auto ptr_ty = type_container_of(decay, struct PointerType);

        size_t i = 0;
        struct Expr *it;

        list_for_each_entry (it, &expr->inits, node) {
            struct IrValue *elem = codegen_gep_imm(ctx, ptr_ty, dst->addr, i++);
            codegen_store_expr(ctx, arr_ty->elem, it, elem);
        }

        if (IsConstantArrayType(canon)) {
            auto arr_ty = type_container_of(canon, struct ConstantArrayType);
            codegen_array_tail(ctx, ptr_ty, dst, i, arr_ty->size);
        }

        return;
    }

    if (IsRecordType(canon)) {
        auto record_ty = type_container_of(canon, struct RecordType);
        struct RecordDecl *record = type_record_decl(record_ty);

        if (record->is_union) {
            auto init = list_first_entry(&expr->inits, struct Expr, node);
            struct IrValue *elem = codegen_member(ctx, record_ty, &expr->field->vdecl, dst->addr);
            codegen_store_expr(ctx, expr->field->type, init, elem);
            return;
        }

        size_t i = 0;
        size_t prev = 0;

        struct Expr *it;
        list_for_each_entry (it, &expr->inits, node) {
            struct FieldDecl *field = record_indexof(record, i++);
            size_t offset = record_offset(ctx->ast, record, field);
            codegen_zero_padding(ctx, canon, dst, prev, offset);

            struct IrValue *elem = codegen_member(ctx, record_ty, &field->vdecl, dst->addr);
            codegen_store_expr(ctx, field->type, it, elem);

            prev = offset + type_sizeof(ctx->ast, field->type);
        }

        size_t size = type_sizeof(ctx->ast, canon);
        codegen_zero_padding(ctx, canon, dst, prev, size);
        return;
    }

    unreachable();
}

static void codegen_aggregate_expr(struct codegen *ctx, struct Expr *expr, struct AggValueSlot *dst)
{
    struct Expr *base = expr_unsugar(expr);
    switch (base->kind) {
    case CStyleCastExpr:
    case ImplicitCastExpr: {
        auto expr = container_of(base, struct CastExpr, expr);
        codegen_aggregate_expr(ctx, expr->Sub, dst);
        return;
    }

    case CompoundLiteralExpr: {
        auto expr = container_of(base, struct CompoundLiteralExpr, expr);
        codegen_aggregate_expr(ctx, &expr->init->expr, dst);
        return;
    }

    case ImplicitValueInitExpr:
        codegen_zero_init(ctx, base->type, dst);
        return;

    case InitListExpr: {
        auto expr = container_of(base, struct InitListExpr, expr);
        codegen_init_expr(ctx, expr, dst);
        return;
    }

    case ConditionalExpr: {
        auto expr = container_of(base, struct ConditionalExpr, expr);

        struct IrBlock *bb_then = codegen_block_new(ctx);
        struct IrBlock *bb_else = codegen_block_new(ctx);

        codegen_branch_expr(ctx, expr->Cond, bb_then, bb_else, nullptr, nullptr);
        struct IrBlock *bb_next = codegen_block_new(ctx);

        codegen_block(ctx, bb_then);
        codegen_aggregate_expr(ctx, expr->LHS, dst);
        codegen_branch(ctx, bb_next);

        codegen_block(ctx, bb_else);
        codegen_aggregate_expr(ctx, expr->RHS, dst);

        codegen_block(ctx, bb_next);
        return;
    }

    case CallExpr: {
        auto expr = container_of(base, struct CallExpr, expr);
        codegen_call_aggregate(ctx, expr, dst->addr);
        return;
    }

    case BinaryExpr: {
        auto expr = container_of(base, struct BinaryExpr, expr);
        if (expr->opcode == BE_Comma) {
            codegen_expr(ctx, expr->LHS);
            codegen_aggregate_expr(ctx, expr->RHS, dst);
            return;
        }

        break;
    }

    default:
        break;
    }

    struct IrValue *value = codegen_expr(ctx, base);
    codegen_store(ctx, base->type, dst->addr, value);
}

void codegen_store_expr(struct codegen *ctx, struct QualType *type, struct Expr *expr, struct IrValue *dst)
{
    struct QualType *canon = type_canonical(ctx->ast, type);
    if (IsAggregateType(canon)) {
        struct AggValueSlot slot;
        value_slot_init(&slot, dst);
        codegen_aggregate_expr(ctx, expr, &slot);
        return;
    }

    struct IrValue *value = codegen_expr(ctx, expr);
    codegen_store(ctx, type, dst, value);
}

static struct IrValue *codegen_cast_int_to_bool(struct codegen *ctx, struct IrValue *value, struct QualType *from)
{
    struct IrInst *inst = ir_value_inst(value);
    if (inst && inst->kind == IR_INST_UEXTEND) {
        auto cast = container_of(inst, struct CastInst, inst);
        if (cast->value->type == ir_type_i1()) {
            struct IrValue *result = cast->value;
            if (value->num_uses == 0)
                ir_block_unlink(ctx->builder.current, inst);

            return result;
        }
    }

    struct IrValue *zero = codegen_iconst(ctx, from, mpi(0));
    return ir_emit_icmp_ne(&ctx->builder, value, zero);
}

static struct IrValue *codegen_cast_to_bool(struct codegen *ctx, struct IrValue *value, struct QualType *from)
{
    struct QualType *canon = type_canonical(ctx->ast, from);
    if (IsBoolType(canon))
        return value;

    if (IsIntegerType(canon))
        return codegen_cast_int_to_bool(ctx, value, canon);

    if (IsFloatingType(canon)) {
        struct IrValue *zero = codegen_fconst(ctx, canon, 0);
        return ir_emit_fcmp_une(&ctx->builder, value, zero);
    }

    if (IsPointerType(canon) || IsNullptrType(canon)) {
        struct IrValue *zero = codegen_zero(ctx, canon);
        return ir_emit_icmp_ne(&ctx->builder, value, zero);
    }

    unreachable();
}

static struct IrValue *codegen_int_cast(struct codegen *ctx, struct IrValue *value, struct QualType *from,
                                        struct QualType *to)
{
    size_t src_bits = type_bitsof(ctx->ast, from);
    size_t dst_bits = type_bitsof(ctx->ast, to);

    if (dst_bits == src_bits)
        return value;

    struct IrType *type = codegen_type(ctx, to);
    if (dst_bits < src_bits)
        return ir_emit_ireduce(&ctx->builder, value, type, false);

    return IsSignedIntegerOrEnumerationType(ctx->ast, from) ? ir_emit_sextend(&ctx->builder, value, type)
                                                            : ir_emit_uextend(&ctx->builder, value, type);
}

static struct IrValue *codegen_cast(struct codegen *ctx, struct IrValue *value, struct QualType *from,
                                    struct QualType *to)
{
    to = type_canonical(ctx->ast, to);
    from = type_canonical(ctx->ast, from);

    if (IsVoidType(to))
        return nullptr;

    if (IsBoolType(to))
        return codegen_cast_to_bool(ctx, value, from);

    if (IsArrayType(from) && IsPointerType(to)) {
        auto array_ty = type_container_of(from, struct IncompleteArrayType);
        struct IrValue *idx = codegen_iconst(ctx, GetIntPtrType(ctx->ast), mpi(0));
        return codegen_array_gep(ctx, array_ty, value, idx, false);
    }

    if (IsFunctionProtoType(from) && IsPointerType(to))
        return value;

    if (IsIntegerType(from) && IsIntegerType(to))
        return codegen_int_cast(ctx, value, from, to);

    struct IrType *type = codegen_type(ctx, to);
    if (IsFloatingType(from) && IsFloatingType(to)) {
        size_t src_bits = type_bitsof(ctx->ast, from);
        size_t dst_bits = type_bitsof(ctx->ast, to);

        if (dst_bits > src_bits)
            return ir_emit_fpromote(&ctx->builder, value, type);

        if (dst_bits < src_bits)
            return ir_emit_fdemote(&ctx->builder, value, type);

        return value;
    }

    if (IsIntegerType(from) && IsFloatingType(to)) {
        if (IsUnsignedIntegerOrEnumerationType(ctx->ast, from)) {
            return ir_emit_fcvt_from_uint(&ctx->builder, value, type);
        } else {
            return ir_emit_fcvt_from_sint(&ctx->builder, value, type);
        }
    }

    if (IsFloatingType(from) && IsIntegerType(to)) {
        if (IsUnsignedIntegerOrEnumerationType(ctx->ast, to)) {
            return ir_emit_fcvt_to_uint(&ctx->builder, value, type);
        } else {
            return ir_emit_fcvt_to_sint(&ctx->builder, value, type);
        }
    }

    if (IsPointerType(from) && IsIntegerType(to))
        return ir_emit_ptr_to_int(&ctx->builder, value, type);

    if (IsIntegerType(from) && IsPointerType(to))
        return ir_emit_int_to_ptr(&ctx->builder, value);

    return ir_emit_reinterpret(&ctx->builder, value, type);
}

static struct IrValue *codegen_decl_addr(struct codegen *ctx, struct ValueDecl *decl)
{
    struct IrValue *addr = codegen_get_value(ctx, &decl->decl);
    if (addr)
        return addr;

    if (decl->kind == VarDecl) {
        auto var = container_of(decl, struct VarDecl, vdecl);
        struct IrGlobal *global = codegen_get_or_create_global(ctx, var);
        return ir_value_global(ctx->module, global);
    }

    if (decl->kind == FunctionDecl) {
        auto func = container_of(decl, struct FunctionDecl, vdecl);
        struct IrFunction *function = codegen_get_or_create_function(ctx, func);
        return ir_value_function(ctx->module, function);
    }

    unreachable();
}

static struct IrValue *codegen_string_literal(struct codegen *ctx, struct sv val)
{
    static size_t num_strings;
    const char *sym = fcc_aprintf(&ctx->arena, ".str.%zu", num_strings++);

    struct IrValue *init = ir_value_string(ctx->module, val);
    struct IrGlobal *global = ir_module_global(ctx->module, sym, init->type, init, IR_LINKAGE_LOCAL, true, false);
    return ir_value_global(ctx->module, global);
}

static struct IrValue *codegen_lvalue(struct codegen *ctx, struct Expr *base)
{
    switch (base->kind) {
    case ParenExpr: {
        auto expr = container_of(base, struct ParenExpr, expr);
        return codegen_lvalue(ctx, expr->Sub);
    }

    case CompoundLiteralExpr: {
        auto expr = container_of(base, struct CompoundLiteralExpr, expr);
        struct IrValue *alloca = codegen_alloca(ctx, expr->type);

        struct AggValueSlot slot;
        value_slot_init(&slot, alloca);
        codegen_aggregate_expr(ctx, base, &slot);
        return alloca;
    }

    case ImplicitCastExpr:
    case CStyleCastExpr: {
        auto expr = container_of(base, struct CastExpr, expr);
        return codegen_lvalue(ctx, expr->Sub);
    }

    case StringLiteral:
    case PredefinedExpr: {
        auto expr = container_of(base, struct StringLiteral, expr);
        return codegen_string_literal(ctx, expr->val);
    }

    case DeclRefExpr: {
        auto expr = container_of(base, struct DeclRefExpr, expr);
        return codegen_decl_addr(ctx, expr->decl);
    }

    case UnaryExpr: {
        auto expr = container_of(base, struct UnaryExpr, expr);
        assert(expr->opcode == UE_Deref && "not implemented");
        return codegen_expr(ctx, expr->Sub);
    }

    case MemberExpr: {
        auto expr = container_of(base, struct MemberExpr, expr);

        struct QualType *type = expr->base->type;
        if (expr->is_arrow) {
            type = GetPointeeType(ctx->ast, type);
        }

        struct QualType *canon = type_canonical(ctx->ast, type);
        assert(IsRecordType(canon));

        auto record_ty = type_container_of(canon, struct RecordType);
        struct RecordDecl *record = type_record_decl(record_ty);

        struct IrValue *addr = codegen_expr(ctx, expr->base);
        struct ValueDecl *member = record_lookup(record, expr->member->symbol);

        return codegen_member(ctx, record_ty, member, addr);
    }

    case ArraySubscriptExpr: {
        auto expr = container_of(base, struct ArraySubscriptExpr, expr);

        struct Expr *LHS = expr->LHS;
        struct Expr *RHS = expr->RHS;

        if (LHS->kind == ImplicitCastExpr) {
            auto cast = container_of(LHS, struct CastExpr, expr);
            if (cast->cast_kind == CE_ArrayToPointerDecay) {
                LHS = cast->Sub;
            }
        }

        struct QualType *LT = type_canonical(ctx->ast, LHS->type);
        struct QualType *RT = type_canonical(ctx->ast, RHS->type);

        struct IrValue *addr = codegen_expr(ctx, LHS);
        struct IrValue *idx = codegen_expr(ctx, RHS);
        idx = codegen_int_cast(ctx, idx, RT, GetIntPtrType(ctx->ast));

        bool nuw = !IsSignedIntegerOrEnumerationType(ctx->ast, RT);
        if (IsPointerType(LT)) {
            auto ptr_ty = type_container_of(LT, struct PointerType);
            return codegen_gep(ctx, ptr_ty, addr, idx, nuw);
        } else {
            assert(IsArrayType(LT));
            auto arr_ty = type_container_of(LT, struct IncompleteArrayType);
            return codegen_array_gep(ctx, arr_ty, addr, idx, nuw);
        }
    }

    default:
        unreachable();
    }
}

static struct IrValue *codegen_offsetof_expr(struct codegen *ctx, struct OffsetOfExpr *expr)
{
    struct IrValue *result = codegen_iconst(ctx, expr->type, mpi(0));

    struct OffsetOfNode *it;
    struct QualType *type = expr->base;

    list_for_each_entry (it, &expr->nodes, node) {
        struct QualType *canon = type_canonical(ctx->ast, type);

        if (it->field) {
            assert(IsRecordType(canon));
            auto record_ty = type_container_of(canon, struct RecordType);

            type = it->field->type;
            struct RecordDecl *record = type_record_decl(record_ty);

            size_t field_offset = record_offset(ctx->ast, record, it->field);
            result = codegen_iadd_imm(&ctx->builder, result, field_offset);
            continue;
        }

        if (it->index) {
            assert(IsArrayType(canon));
            auto arr_ty = type_container_of(canon, struct IncompleteArrayType);

            type = arr_ty->elem;
            size_t elem_size = type_sizeof(ctx->ast, arr_ty->elem);

            struct IrValue *offset = codegen_expr(ctx, it->index);
            offset = codegen_cast(ctx, offset, it->index->type, expr->type);

            if (elem_size != 1) {
                offset = codegen_imul_imm(&ctx->builder, offset, elem_size);
            }

            result = ir_emit_iadd(&ctx->builder, result, offset, false);
            continue;
        }

        unreachable();
    }

    return result;
}

void codegen_branch_expr(struct codegen *ctx, struct Expr *expr, struct IrBlock *bb_true, struct IrBlock *bb_false,
                         struct IrValue *true_values[], struct IrValue *false_values[])
{
    struct Expr *base = expr_unsugar(expr);

    switch (base->kind) {
    case UnaryExpr: {
        auto expr = container_of(base, struct UnaryExpr, expr);
        if (expr->opcode == UE_LNot) {
            codegen_branch_expr(ctx, expr->Sub, bb_false, bb_true, false_values, true_values);
            return;
        }

        break;
    }

    case BinaryExpr: {
        auto expr = container_of(base, struct BinaryExpr, expr);

        switch (expr->opcode) {
        case BE_Comma:
            codegen_expr(ctx, expr->LHS);
            codegen_branch_expr(ctx, expr->RHS, bb_true, bb_false, true_values, false_values);
            return;

        case BE_LAnd: {
            struct IrBlock *bb_rhs = codegen_block_new(ctx);
            codegen_branch_expr(ctx, expr->LHS, bb_rhs, bb_false, nullptr, false_values);
            codegen_block(ctx, bb_rhs);
            codegen_branch_expr(ctx, expr->RHS, bb_true, bb_false, true_values, false_values);
            return;
        }

        case BE_LOr: {
            struct IrBlock *bb_rhs = codegen_block_new(ctx);
            codegen_branch_expr(ctx, expr->LHS, bb_true, bb_rhs, true_values, nullptr);
            codegen_block(ctx, bb_rhs);
            codegen_branch_expr(ctx, expr->RHS, bb_true, bb_false, true_values, false_values);
            return;
        }

        default:
            break;
        }

        break;
    }

    case ConditionalExpr: {
        auto expr = container_of(base, struct ConditionalExpr, expr);

        struct IrBlock *bb_then = codegen_block_new(ctx);
        struct IrBlock *bb_else = codegen_block_new(ctx);
        codegen_branch_expr(ctx, expr->Cond, bb_then, bb_else, nullptr, nullptr);

        codegen_block(ctx, bb_then);
        codegen_branch_expr(ctx, expr->LHS, bb_true, bb_false, true_values, false_values);

        codegen_block(ctx, bb_else);
        codegen_branch_expr(ctx, expr->RHS, bb_true, bb_false, true_values, false_values);
        return;
    }

    default:
        break;
    }

    struct IrValue *cond = codegen_expr_to_bool(ctx, base);
    ir_emit_brif(&ctx->builder, cond, bb_true, bb_false, true_values, false_values);
}

static struct IrValue *codegen_unary(struct codegen *ctx, struct UnaryExpr *expr)
{
    switch (expr->opcode) {
    case UE_Plus:
        return codegen_expr(ctx, expr->Sub);

    case UE_Minus: {
        struct QualType *canon = type_canonical(ctx->ast, expr->type);
        if (IsIntegerType(canon)) {
            struct IrValue *value = codegen_expr(ctx, expr->Sub);
            return ir_emit_ineg(&ctx->builder, value, IsSignedIntegerOrEnumerationType(ctx->ast, canon));
        } else {
            struct IrValue *value = codegen_expr(ctx, expr->Sub);
            return ir_emit_fneg(&ctx->builder, value);
        }
    }

    case UE_Not: {
        struct IrValue *value = codegen_expr(ctx, expr->Sub);
        return ir_emit_bnot(&ctx->builder, value);
    }

    case UE_LNot: {
        struct IrValue *value = codegen_expr_to_bool(ctx, expr->Sub);
        struct IrValue *cmp = codegen_bxor_imm(&ctx->builder, value, 1);
        return ir_emit_uextend(&ctx->builder, cmp, codegen_type(ctx, expr->type));
    }

    case UE_AddrOf:
        return codegen_lvalue(ctx, expr->Sub);

    case UE_Deref: {
        struct QualType *pointee = GetPointeeType(ctx->ast, expr->Sub->type);
        struct IrValue *addr = codegen_expr(ctx, expr->Sub);
        return codegen_load(ctx, pointee, addr);
    }

    case UE_PreInc:
    case UE_PreDec:
    case UE_PostInc:
    case UE_PostDec: {
        bool is_inc = (expr->opcode == UE_PreInc || expr->opcode == UE_PostInc);
        bool is_pre = (expr->opcode == UE_PreInc || expr->opcode == UE_PreDec);

        struct IrValue *addr = codegen_lvalue(ctx, expr->Sub);
        struct QualType *canon = type_canonical(ctx->ast, expr->Sub->type);
        struct IrValue *value = codegen_load(ctx, canon, addr);

        struct IrValue *next;
        if (IsFloatingType(canon)) {
            struct IrValue *step = codegen_fconst(ctx, canon, is_inc ? 1 : -1);
            next = ir_emit_fadd(&ctx->builder, value, step);
        } else if (IsIntegerType(canon)) {
            struct IrValue *step = codegen_iconst(ctx, canon, mpi(is_inc ? 1 : -1));
            next = ir_emit_iadd(&ctx->builder, value, step, IsSignedIntegerOrEnumerationType(ctx->ast, canon));
        } else {
            assert(IsPointerType(canon));
            struct IrType *ty_i32 = ir_type_i32();
            struct IrValue *idx = ir_value_iconst(ctx->module, ty_i32, mpi(is_inc ? 1 : -1));

            auto ptr_ty = type_container_of(canon, struct PointerType);
            next = codegen_gep(ctx, ptr_ty, value, idx, is_inc);
        }

        codegen_store(ctx, canon, addr, next);
        return is_pre ? next : value;
    }

    default:
        unreachable();
    }
}

static inline struct BinaryExpr *codegen_mul_expr(struct codegen *ctx, struct Expr *expr, struct QualType *type)
{
    expr = expr_unsugar(expr);
    if (expr->kind != BinaryExpr)
        return nullptr;

    auto mul = container_of(expr, struct BinaryExpr, expr);
    if (mul->opcode != BE_Mul)
        return nullptr;

    if (!type_unqual_equals(ctx->ast, mul->type, type))
        return nullptr;

    return mul;
}

static inline struct IrValue *codegen_try_fmuladd(struct codegen *ctx, struct BinaryExpr *expr)
{
    if (expr->opcode != BE_Add && expr->opcode != BE_Sub)
        return nullptr;

    struct QualType *canon = type_canonical(ctx->ast, expr->type);
    if (!IsFloatingType(canon))
        return nullptr;

    struct BinaryExpr *LHS = codegen_mul_expr(ctx, expr->LHS, canon);
    if (LHS) {
        struct IrValue *val = codegen_expr(ctx, LHS->LHS);
        struct IrValue *mul = codegen_expr(ctx, LHS->RHS);
        struct IrValue *add = codegen_expr(ctx, expr->RHS);

        if (expr->opcode == BE_Sub) {
            add = ir_emit_fneg(&ctx->builder, add);
        }

        return ir_emit_fmuladd(&ctx->builder, val, mul, add);
    }

    struct BinaryExpr *RHS = codegen_mul_expr(ctx, expr->RHS, canon);
    if (RHS) {
        struct IrValue *add = codegen_expr(ctx, expr->LHS);
        struct IrValue *val = codegen_expr(ctx, RHS->LHS);
        struct IrValue *mul = codegen_expr(ctx, RHS->RHS);

        if (expr->opcode == BE_Sub) {
            val = ir_emit_fneg(&ctx->builder, val);
        }

        return ir_emit_fmuladd(&ctx->builder, val, mul, add);
    }

    return nullptr;
}

static struct IrValue *codegen_shift_cast(struct codegen *ctx, struct IrValue *value, struct QualType *from,
                                          struct QualType *to)
{
    size_t src_bits = type_bitsof(ctx->ast, from);
    size_t dst_bits = type_bitsof(ctx->ast, to);

    struct IrType *type = codegen_type(ctx, to);
    if (dst_bits > src_bits)
        return ir_emit_uextend(&ctx->builder, value, type);

    if (dst_bits < src_bits)
        return ir_emit_ireduce(&ctx->builder, value, type, false);

    return value;
}

static struct IrValue *codegen_binary(struct codegen *ctx, struct BinaryExpr *expr)
{
    struct IrValue *result = codegen_try_fmuladd(ctx, expr);
    if (result)
        return result;

    struct QualType *LT = type_canonical(ctx->ast, expr->LHS->type);
    struct QualType *RT = type_canonical(ctx->ast, expr->RHS->type);
    struct QualType *ResultTy = type_canonical(ctx->ast, expr->type);

    switch (expr->opcode) {
    case BE_Add: {
        struct IrValue *LHS = codegen_expr(ctx, expr->LHS);
        struct IrValue *RHS = codegen_expr(ctx, expr->RHS);

        if (IsPointerType(LT) && IsIntegerType(RT)) {
            RHS = codegen_int_cast(ctx, RHS, RT, GetIntPtrType(ctx->ast));
            auto ptr_ty = type_container_of(LT, struct PointerType);
            return codegen_gep(ctx, ptr_ty, LHS, RHS, !IsSignedIntegerOrEnumerationType(ctx->ast, RT));
        }

        if (IsIntegerType(LT) && IsPointerType(RT)) {
            LHS = codegen_int_cast(ctx, LHS, LT, GetIntPtrType(ctx->ast));
            auto ptr_ty = type_container_of(RT, struct PointerType);
            return codegen_gep(ctx, ptr_ty, RHS, LHS, !IsSignedIntegerOrEnumerationType(ctx->ast, LT));
        }

        if (IsIntegerType(ResultTy)) {
            return ir_emit_iadd(&ctx->builder, LHS, RHS, IsSignedInteger(ResultTy));
        } else {
            return ir_emit_fadd(&ctx->builder, LHS, RHS);
        }
    }

    case BE_Sub: {
        struct IrValue *LHS = codegen_expr(ctx, expr->LHS);
        struct IrValue *RHS = codegen_expr(ctx, expr->RHS);

        if (IsPointerType(LT) && IsIntegerType(RT)) {
            RHS = codegen_int_cast(ctx, RHS, RT, GetIntPtrType(ctx->ast));
            struct IrValue *offset = ir_emit_ineg(&ctx->builder, RHS, false);

            auto ptr_ty = type_container_of(LT, struct PointerType);
            return codegen_gep(ctx, ptr_ty, LHS, offset, false);
        }

        if (IsPointerType(LT) && IsPointerType(RT)) {
            struct IrType *type = codegen_type(ctx, ResultTy);
            LHS = ir_emit_ptr_to_int(&ctx->builder, LHS, type);
            RHS = ir_emit_ptr_to_int(&ctx->builder, RHS, type);

            auto ptr_ty = type_container_of(LT, struct PointerType);
            size_t step = type_sizeof(ctx->ast, ptr_ty->pointee);

            struct IrValue *offset = ir_emit_isub(&ctx->builder, LHS, RHS, false);
            if (step != 1) {
                offset = codegen_sdiv_imm(&ctx->builder, offset, step);
            }

            return offset;
        }

        if (IsIntegerType(ResultTy)) {
            return ir_emit_isub(&ctx->builder, LHS, RHS, IsSignedInteger(ResultTy));
        } else {
            return ir_emit_fsub(&ctx->builder, LHS, RHS);
        }
    }

    case BE_Mul: {
        struct IrValue *LHS = codegen_expr(ctx, expr->LHS);
        struct IrValue *RHS = codegen_expr(ctx, expr->RHS);

        if (IsIntegerType(ResultTy)) {
            return ir_emit_imul(&ctx->builder, LHS, RHS, IsSignedInteger(ResultTy));
        } else {
            return ir_emit_fmul(&ctx->builder, LHS, RHS);
        }
    }

    case BE_Div: {
        struct IrValue *LHS = codegen_expr(ctx, expr->LHS);
        struct IrValue *RHS = codegen_expr(ctx, expr->RHS);

        if (IsFloatingType(ResultTy)) {
            return ir_emit_fdiv(&ctx->builder, LHS, RHS);
        } else if (IsSignedInteger(ResultTy)) {
            return ir_emit_sdiv(&ctx->builder, LHS, RHS, false);
        } else {
            return ir_emit_udiv(&ctx->builder, LHS, RHS, false);
        }
    }

    case BE_Rem: {
        struct IrValue *LHS = codegen_expr(ctx, expr->LHS);
        struct IrValue *RHS = codegen_expr(ctx, expr->RHS);

        if (IsSignedInteger(ResultTy)) {
            return ir_emit_srem(&ctx->builder, LHS, RHS);
        } else {
            return ir_emit_urem(&ctx->builder, LHS, RHS);
        }
    }

    case BE_And: {
        struct IrValue *LHS = codegen_expr(ctx, expr->LHS);
        struct IrValue *RHS = codegen_expr(ctx, expr->RHS);
        return ir_emit_band(&ctx->builder, LHS, RHS);
    }

    case BE_Or: {
        struct IrValue *LHS = codegen_expr(ctx, expr->LHS);
        struct IrValue *RHS = codegen_expr(ctx, expr->RHS);
        return ir_emit_bor(&ctx->builder, LHS, RHS, false);
    }

    case BE_Xor: {
        struct IrValue *LHS = codegen_expr(ctx, expr->LHS);
        struct IrValue *RHS = codegen_expr(ctx, expr->RHS);
        return ir_emit_bxor(&ctx->builder, LHS, RHS);
    }

    case BE_Shl: {
        struct IrValue *LHS = codegen_expr(ctx, expr->LHS);
        struct IrValue *RHS = codegen_expr(ctx, expr->RHS);

        RHS = codegen_shift_cast(ctx, RHS, RT, ResultTy);
        return ir_emit_ishl(&ctx->builder, LHS, RHS, false);
    }

    case BE_Shr: {
        struct IrValue *LHS = codegen_expr(ctx, expr->LHS);
        struct IrValue *RHS = codegen_expr(ctx, expr->RHS);
        RHS = codegen_shift_cast(ctx, RHS, RT, ResultTy);

        if (IsSignedInteger(ResultTy)) {
            return ir_emit_sshr(&ctx->builder, LHS, RHS, false);
        } else {
            return ir_emit_ushr(&ctx->builder, LHS, RHS, false);
        }
    }

    case BE_EQ: {
        struct IrValue *LHS = codegen_expr(ctx, expr->LHS);
        struct IrValue *RHS = codegen_expr(ctx, expr->RHS);

        struct IrValue *cmp;
        if (IsFloatingType(LT))
            cmp = ir_emit_fcmp_eq(&ctx->builder, LHS, RHS);
        else
            cmp = ir_emit_icmp_eq(&ctx->builder, LHS, RHS);

        return ir_emit_uextend(&ctx->builder, cmp, codegen_type(ctx, ResultTy));
    }

    case BE_NE: {
        struct IrValue *LHS = codegen_expr(ctx, expr->LHS);
        struct IrValue *RHS = codegen_expr(ctx, expr->RHS);

        struct IrValue *cmp;
        if (IsFloatingType(LT))
            cmp = ir_emit_fcmp_une(&ctx->builder, LHS, RHS);
        else
            cmp = ir_emit_icmp_ne(&ctx->builder, LHS, RHS);

        return ir_emit_uextend(&ctx->builder, cmp, codegen_type(ctx, ResultTy));
    }

    case BE_GT: {
        struct IrValue *LHS = codegen_expr(ctx, expr->LHS);
        struct IrValue *RHS = codegen_expr(ctx, expr->RHS);

        struct IrValue *cmp;
        if (IsFloatingType(LT))
            cmp = ir_emit_fcmp_gt(&ctx->builder, LHS, RHS);
        else if (IsSignedIntegerOrEnumerationType(ctx->ast, LT))
            cmp = ir_emit_icmp_sgt(&ctx->builder, LHS, RHS);
        else
            cmp = ir_emit_icmp_ugt(&ctx->builder, LHS, RHS);

        return ir_emit_uextend(&ctx->builder, cmp, codegen_type(ctx, ResultTy));
    }

    case BE_GE: {
        struct IrValue *LHS = codegen_expr(ctx, expr->LHS);
        struct IrValue *RHS = codegen_expr(ctx, expr->RHS);

        struct IrValue *cmp;
        if (IsFloatingType(LT))
            cmp = ir_emit_fcmp_ge(&ctx->builder, LHS, RHS);
        else if (IsSignedIntegerOrEnumerationType(ctx->ast, LT))
            cmp = ir_emit_icmp_sge(&ctx->builder, LHS, RHS);
        else
            cmp = ir_emit_icmp_uge(&ctx->builder, LHS, RHS);

        return ir_emit_uextend(&ctx->builder, cmp, codegen_type(ctx, ResultTy));
    }

    case BE_LT: {
        struct IrValue *LHS = codegen_expr(ctx, expr->LHS);
        struct IrValue *RHS = codegen_expr(ctx, expr->RHS);

        struct IrValue *cmp;
        if (IsFloatingType(LT))
            cmp = ir_emit_fcmp_lt(&ctx->builder, LHS, RHS);
        else if (IsSignedIntegerOrEnumerationType(ctx->ast, LT))
            cmp = ir_emit_icmp_slt(&ctx->builder, LHS, RHS);
        else
            cmp = ir_emit_icmp_ult(&ctx->builder, LHS, RHS);

        return ir_emit_uextend(&ctx->builder, cmp, codegen_type(ctx, ResultTy));
    }

    case BE_LE: {
        struct IrValue *LHS = codegen_expr(ctx, expr->LHS);
        struct IrValue *RHS = codegen_expr(ctx, expr->RHS);

        struct IrValue *cmp;
        if (IsFloatingType(LT))
            cmp = ir_emit_fcmp_le(&ctx->builder, LHS, RHS);
        else if (IsSignedIntegerOrEnumerationType(ctx->ast, LT))
            cmp = ir_emit_icmp_sle(&ctx->builder, LHS, RHS);
        else
            cmp = ir_emit_icmp_ule(&ctx->builder, LHS, RHS);

        return ir_emit_uextend(&ctx->builder, cmp, codegen_type(ctx, ResultTy));
    }

    case BE_LAnd:
    case BE_LOr: {
        struct IrType *ty_bool = ir_type_i1();
        struct IrBlock *bb_next = codegen_block_new(ctx);
        struct IrBlock *bb_cont = ir_block_new(&ctx->builder, 1, &ty_bool);

        if (expr->opcode == BE_LOr) {
            struct IrValue *v_true = ir_value_iconst(ctx->module, ty_bool, mpi(1));
            codegen_branch_expr(ctx, expr->LHS, bb_cont, bb_next, &v_true, nullptr);
        } else {
            struct IrValue *v_false = ir_value_iconst(ctx->module, ty_bool, mpi(0));
            codegen_branch_expr(ctx, expr->LHS, bb_next, bb_cont, nullptr, &v_false);
        }

        codegen_block(ctx, bb_next);
        struct IrValue *rhs = codegen_expr_to_bool(ctx, expr->RHS);
        codegen_branch_with(ctx, bb_cont, &rhs);

        codegen_block(ctx, bb_cont);
        struct IrValue *result = codegen_block_param(bb_cont);
        return ir_emit_uextend(&ctx->builder, result, codegen_type(ctx, ResultTy));
    }

    case BE_Comma:
        codegen_expr(ctx, expr->LHS);
        return codegen_expr(ctx, expr->RHS);

    case BE_Assign:
        if (IsAggregateType(LT)) {
            struct IrValue *LHS = codegen_lvalue(ctx, expr->LHS);
            struct IrValue *RHS = codegen_expr(ctx, expr->RHS);
            codegen_store(ctx, LT, LHS, RHS);
            return RHS;
        } else {
            struct IrValue *RHS = codegen_expr(ctx, expr->RHS);
            struct IrValue *LHS = codegen_lvalue(ctx, expr->LHS);
            codegen_store(ctx, LT, LHS, RHS);
            return RHS;
        }

    default:
        unreachable();
    }
}

static struct IrValue *codegen_compound_assign(struct codegen *ctx, struct CompoundAssignExpr *expr)
{
    struct QualType *LT = type_canonical(ctx->ast, expr->LHS->type);
    struct QualType *RT = type_canonical(ctx->ast, expr->RHS->type);
    struct QualType *result_ty = type_canonical(ctx->ast, expr->ComputeResultTy);

    struct IrValue *RHS = codegen_expr(ctx, expr->RHS);
    struct IrValue *addr = codegen_lvalue(ctx, expr->LHS);

    struct IrValue *LHS = codegen_load(ctx, LT, addr);
    LHS = codegen_cast(ctx, LHS, LT, expr->ComputeLHSTy);

    if (IsPointerType(result_ty)) {
        assert(expr->opcode == BE_AddAssign || expr->opcode == BE_SubAssign);

        if (expr->opcode == BE_SubAssign) {
            RHS = ir_emit_ineg(&ctx->builder, RHS, false);
        }

        auto ptr_ty = type_container_of(result_ty, struct PointerType);
        struct IrValue *offset = codegen_int_cast(ctx, RHS, RT, GetIntPtrType(ctx->ast));
        struct IrValue *value = codegen_gep(ctx, ptr_ty, LHS, offset, !IsSignedIntegerOrEnumerationType(ctx->ast, RT));

        struct IrValue *stored = codegen_cast(ctx, value, expr->ComputeLHSTy, LT);
        codegen_store(ctx, LT, addr, stored);
        return stored;
    }

    struct IrValue *result;
    LHS = codegen_cast(ctx, LHS, expr->ComputeLHSTy, result_ty);

    switch (expr->opcode) {
    case BE_MulAssign:
        RHS = codegen_cast(ctx, RHS, RT, result_ty);

        if (IsFloatingType(result_ty)) {
            result = ir_emit_fmul(&ctx->builder, LHS, RHS);
        } else {
            result = ir_emit_imul(&ctx->builder, LHS, RHS, IsSignedInteger(result_ty));
        }
        break;

    case BE_DivAssign:
        RHS = codegen_cast(ctx, RHS, RT, result_ty);

        if (IsFloatingType(result_ty)) {
            result = ir_emit_fdiv(&ctx->builder, LHS, RHS);
        } else if (IsSignedInteger(result_ty)) {
            result = ir_emit_sdiv(&ctx->builder, LHS, RHS, false);
        } else {
            result = ir_emit_udiv(&ctx->builder, LHS, RHS, false);
        }
        break;

    case BE_RemAssign:
        RHS = codegen_cast(ctx, RHS, RT, result_ty);

        if (IsSignedInteger(result_ty)) {
            result = ir_emit_srem(&ctx->builder, LHS, RHS);
        } else {
            result = ir_emit_urem(&ctx->builder, LHS, RHS);
        }
        break;

    case BE_AddAssign:
        RHS = codegen_cast(ctx, RHS, RT, result_ty);

        if (IsFloatingType(result_ty)) {
            result = ir_emit_fadd(&ctx->builder, LHS, RHS);
        } else {
            result = ir_emit_iadd(&ctx->builder, LHS, RHS, IsSignedInteger(result_ty));
        }
        break;

    case BE_SubAssign:
        RHS = codegen_cast(ctx, RHS, RT, result_ty);

        if (IsFloatingType(result_ty)) {
            result = ir_emit_fsub(&ctx->builder, LHS, RHS);
        } else {
            result = ir_emit_isub(&ctx->builder, LHS, RHS, IsSignedInteger(result_ty));
        }
        break;

    case BE_ShlAssign:
        RHS = codegen_shift_cast(ctx, RHS, RT, result_ty);
        result = ir_emit_ishl(&ctx->builder, LHS, RHS, false);
        break;

    case BE_ShrAssign:
        RHS = codegen_shift_cast(ctx, RHS, RT, result_ty);
        if (IsSignedInteger(result_ty)) {
            result = ir_emit_sshr(&ctx->builder, LHS, RHS, false);
        } else {
            result = ir_emit_ushr(&ctx->builder, LHS, RHS, false);
        }
        break;

    case BE_AndAssign:
        RHS = codegen_cast(ctx, RHS, RT, result_ty);
        result = ir_emit_band(&ctx->builder, LHS, RHS);
        break;

    case BE_XorAssign:
        RHS = codegen_cast(ctx, RHS, RT, result_ty);
        result = ir_emit_bxor(&ctx->builder, LHS, RHS);
        break;

    case BE_OrAssign:
        RHS = codegen_cast(ctx, RHS, RT, result_ty);
        result = ir_emit_bor(&ctx->builder, LHS, RHS, false);
        break;

    default:
        unreachable();
    }

    result = codegen_cast(ctx, result, result_ty, LT);
    codegen_store(ctx, LT, addr, result);

    return result;
}

static struct IrValue *codegen_stmt_expr(struct codegen *ctx, struct StmtExpr *expr)
{
    struct list_head *stmts = &expr->Sub->stmts;

    struct Stmt *it;
    list_for_each_entry (it, stmts, node) {
        if (list_is_last(&it->node, stmts) && (it->kind == ExprStmt)) {
            auto stmt = container_of(it, struct ExprStmt, stmt);
            return codegen_expr(ctx, stmt->expr);
        }

        codegen_stmt(ctx, it);
    }

    return nullptr;
}

static bool codegen_builtin_name(struct CallExpr *expr, struct sv *name)
{
    struct Expr *callee = expr->callee;
    if (callee->kind != DeclRefExpr)
        return false;

    auto deref = container_of(callee, struct DeclRefExpr, expr);
    if (deref->decl->kind != FunctionDecl)
        return false;

    *name = deref->decl->symbol;
    return true;
}

static bool codegen_builtin_chk(struct codegen *ctx, struct Expr *len, struct Expr *size)
{
    struct APValue *len_v = EvalExpr(ctx->ast, len);
    if (!IsAPInt(len_v))
        return false;

    struct APValue *size_v = EvalExpr(ctx->ast, size);
    if (!IsAPInt(size_v))
        return false;

    auto len_i = container_of(len_v, struct APInt, base);
    auto size_i = container_of(size_v, struct APInt, base);

    u64 len_num = mps_u64(len_i->value);
    u64 size_num = mps_u64(size_i->value);
    return size_num == u64(-1) || len_num <= size_num;
}

static bool codegen_builtin_memcpy_chk(struct codegen *ctx, struct CallExpr *expr, struct IrValue **result)
{
    auto dst = list_first_entry(&expr->args, struct Expr, node);
    auto src = list_next_entry(dst, node);
    auto len = list_next_entry(src, node);
    auto os = list_next_entry(len, node);

    if (!codegen_builtin_chk(ctx, len, os))
        return false;

    *result = codegen_expr(ctx, dst);
    struct IrValue *src_v = codegen_expr(ctx, src);
    struct IrValue *size = codegen_expr(ctx, len);
    size = codegen_cast(ctx, size, len->type, GetSizeType(ctx->ast));

    ir_emit_memcpy(&ctx->builder, *result, src_v, size, 1);
    return true;
}

static bool codegen_builtin_memset_chk(struct codegen *ctx, struct CallExpr *expr, struct IrValue **result)
{
    auto dest = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(dest, node);
    auto len = list_next_entry(value, node);
    auto os = list_next_entry(len, node);

    if (!codegen_builtin_chk(ctx, len, os))
        return false;

    *result = codegen_expr(ctx, dest);
    struct IrValue *byte = codegen_expr(ctx, value);
    byte = codegen_cast(ctx, byte, value->type, GetUCharType(ctx->ast));
    struct IrValue *size = codegen_expr(ctx, len);
    size = codegen_cast(ctx, size, len->type, GetSizeType(ctx->ast));

    ir_emit_memset(&ctx->builder, *result, byte, size, 1);
    return true;
}

static struct IrValue *codegen_builtin_count_zero(struct codegen *ctx, struct CallExpr *expr, bool clz)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct APValue *val = EvalExpr(ctx->ast, arg);

    if (IsAPInt(val)) {
        struct mps ival = container_of(val, struct APInt, base)->value;
        int count = clz ? mpi_clz(ival.base) : mpi_ctz(ival.base);
        return codegen_iconst(ctx, expr->type, mpi(count));
    }

    struct IrValue *value = codegen_expr(ctx, arg);
    struct IrValue *count = clz ? ir_emit_ctlz(&ctx->builder, value) : ir_emit_cttz(&ctx->builder, value);
    return codegen_cast(ctx, count, arg->type, expr->type);
}

static bool codegen_builtin_expr(struct codegen *ctx, struct CallExpr *expr, struct IrValue **result)
{
    struct sv name;
    if (!codegen_builtin_name(expr, &name))
        return false;

    if (!sv_strcmp(name, sv("__builtin_c23_va_start"))) {
        auto ap = list_first_entry(&expr->args, struct Expr, node);
        struct IrValue *ptr_ap = codegen_lvalue(ctx, ap);
        ir_emit_va_start(&ctx->builder, ptr_ap);
        *result = nullptr;
        return true;
    }

    if (!sv_strcmp(name, sv("__builtin_unreachable"))) {
        ir_emit_unreachable(&ctx->builder);
        *result = nullptr;
        return true;
    }

    if (!sv_strcmp(name, sv("__builtin_va_copy"))) {
        auto dst = list_first_entry(&expr->args, struct Expr, node);
        auto src = list_next_entry(dst, node);

        struct IrValue *dst_v = codegen_lvalue(ctx, dst);
        struct IrValue *src_v = codegen_lvalue(ctx, src);
        ir_emit_va_copy(&ctx->builder, dst_v, src_v);
        *result = nullptr;
        return true;
    }

    if (!sv_strcmp(name, sv("__builtin_va_end"))) {
        auto ap = list_first_entry(&expr->args, struct Expr, node);
        struct IrValue *ptr_ap = codegen_lvalue(ctx, ap);
        ir_emit_va_end(&ctx->builder, ptr_ap);
        *result = nullptr;
        return true;
    }

    if (!sv_strcmp(name, sv("__builtin_clz")) || !sv_strcmp(name, sv("__builtin_clzl")) ||
        !sv_strcmp(name, sv("__builtin_clzll")) || !sv_strcmp(name, sv("__builtin_clzs"))) {
        *result = codegen_builtin_count_zero(ctx, expr, true);
        return true;
    }

    if (!sv_strcmp(name, sv("__builtin_ctz")) || !sv_strcmp(name, sv("__builtin_ctzl")) ||
        !sv_strcmp(name, sv("__builtin_ctzll")) || !sv_strcmp(name, sv("__builtin_ctzs"))) {
        *result = codegen_builtin_count_zero(ctx, expr, false);
        return true;
    }

    if (!sv_strcmp(name, sv("__builtin_object_size"))) {
        auto ptr = list_first_entry(&expr->args, struct Expr, node);
        auto type = list_next_entry(ptr, node);

        struct APInt *ival = EvalIntegerExpr(ctx->ast, type);
        assert(mps_u64(ival->value) <= 3);

        if (mps_u64(ival->value) == 3) {
            *result = ir_value_iconst(ctx->module, ir_type_i64(), mpi(0));
            return true;
        }

        size_t size = expr_object_size(ctx->ast, ptr);
        if (size > 0) {
            *result = ir_value_iconst(ctx->module, ir_type_i64(), mpi(size));
            return true;
        }

        struct IrValue *addr = codegen_expr(ctx, ptr);
        *result = ir_emit_object_size(&ctx->builder, addr, mps_u64(ival->value) & 2, true, false);
        return true;
    }

    if (!sv_strcmp(name, sv("__builtin___memcpy_chk")))
        return codegen_builtin_memcpy_chk(ctx, expr, result);

    if (!sv_strcmp(name, sv("__builtin___memset_chk")))
        return codegen_builtin_memset_chk(ctx, expr, result);

    return false;
}

static struct IrValue *codegen_constexpr_as(struct codegen *ctx, struct APValue *base, struct QualType *type);

struct IrValue *codegen_expr(struct codegen *ctx, struct Expr *expr)
{
    struct Expr *base = expr_unsugar(expr);
    switch (base->kind) {
    case ConstantExpr: {
        auto expr = container_of(base, struct ConstantExpr, expr);
        return codegen_constexpr_as(ctx, expr->value, expr->type);
    }

    case StmtExpr: {
        auto expr = container_of(base, struct StmtExpr, expr);
        struct QualType *canon = type_canonical(ctx->ast, expr->type);
        if (IsVoidType(canon)) {
            codegen_stmt_expr(ctx, expr);
            return nullptr;
        }

        struct IrValue *result = codegen_stmt_expr(ctx, expr);
        if (IsAggregateType(expr->type))
            return result;

        struct IrValue *alloca = codegen_alloca(ctx, expr->type);
        codegen_store(ctx, expr->type, alloca, result);
        return codegen_load(ctx, expr->type, alloca);
    }

    case CompoundLiteralExpr: {
        struct IrValue *addr = codegen_lvalue(ctx, base);
        return codegen_load(ctx, base->type, addr);
    }

    case ImplicitValueInitExpr:
        return codegen_zero(ctx, base->type);

    case InitListExpr: {
        auto expr = container_of(base, struct InitListExpr, expr);
        if (list_is_singular(&expr->inits)) {
            auto init = list_first_entry(&expr->inits, struct Expr, node);
            return codegen_expr(ctx, init);
        }

        assert(list_empty(&expr->inits));
        return codegen_zero(ctx, base->type);
    }

    case OffsetOfExpr: {
        auto expr = container_of(base, struct OffsetOfExpr, expr);
        return codegen_offsetof_expr(ctx, expr);
    }

    case UnaryExprOrTypeTraitExpr: {
        auto expr = container_of(base, struct UnaryExprOrTypeTraitExpr, expr);
        struct QualType *type = expr->SubType ? expr->SubType : expr->SubExpr->type;
        size_t value = expr->is_sizeof ? type_sizeof(ctx->ast, type) : type_alignof(ctx->ast, type);
        return codegen_iconst(ctx, expr->type, mpi(value));
    }

    case CStyleCastExpr:
    case ImplicitCastExpr: {
        auto expr = container_of(base, struct CastExpr, expr);
        struct QualType *canon = type_canonical(ctx->ast, expr->type);
        if (IsVoidType(canon)) {
            codegen_expr(ctx, expr->Sub);
            return nullptr;
        }

        struct IrValue *value = codegen_expr(ctx, expr->Sub);
        if (IsAggregateType(canon))
            return value;

        return codegen_cast(ctx, value, expr->Sub->type, expr->type);
    }

    case GenericSelectionExpr: {
        auto expr = container_of(base, struct GenericExpr, expr);
        return codegen_expr(ctx, expr->selected);
    }

    case BoolLiteralExpr: {
        auto expr = container_of(base, struct BoolLiteral, expr);
        return codegen_iconst(ctx, expr->type, mpi(expr->val));
    }

    case CharacterLiteral: {
        auto expr = container_of(base, struct CharacterLiteral, expr);
        return codegen_iconst(ctx, expr->type, mpi(expr->val));
    }

    case FloatingLiteral: {
        auto expr = container_of(base, struct FloatingLiteral, expr);
        return codegen_fconst(ctx, expr->type, expr->val);
    }

    case NullptrLiteralExpr:
        return ir_value_zero(ctx->module, ir_type_ptr());

    case CompoundAssignExpr: {
        auto expr = container_of(base, struct CompoundAssignExpr, expr);
        return codegen_compound_assign(ctx, expr);
    }

    case MemberExpr: {
        auto expr = container_of(base, struct MemberExpr, expr);
        struct IrValue *addr = codegen_lvalue(ctx, base);
        return codegen_load(ctx, expr->type, addr);
    }

    case StringLiteral:
    case PredefinedExpr:
        return codegen_lvalue(ctx, base);

    case IntegerLiteral: {
        auto expr = container_of(base, struct IntegerLiteral, expr);
        return codegen_iconst(ctx, expr->type, expr->val.base);
    }

    case ConditionalExpr: {
        auto expr = container_of(base, struct ConditionalExpr, expr);

        struct APValue *LHS = EvalExpr(ctx->ast, expr->LHS);
        struct APValue *RHS = EvalExpr(ctx->ast, expr->RHS);

        if (IsAPConst(LHS) && IsAPConst(RHS)) {
            struct IrValue *cond = codegen_expr_to_bool(ctx, expr->Cond);
            (void)ir_emit_uextend(&ctx->builder, cond, ir_type_i64());

            struct IrValue *lhs = codegen_expr(ctx, expr->LHS);
            struct IrValue *rhs = codegen_expr(ctx, expr->RHS);
            return ir_emit_select(&ctx->builder, cond, lhs, rhs);
        }

        struct IrBlock *bb_then = codegen_block_new(ctx);
        struct IrBlock *bb_else = codegen_block_new(ctx);

        struct QualType *canon = type_canonical(ctx->ast, expr->type);
        bool is_void = IsVoidType(canon);

        struct IrType *phi_ty;
        if (IsArrayType(canon) || IsRecordType(canon)) {
            phi_ty = ir_type_ptr();
        } else {
            phi_ty = codegen_type(ctx, canon);
        }

        struct IrBlock *bb_next = ir_block_new(&ctx->builder, !is_void ? 1 : 0, !is_void ? &phi_ty : nullptr);
        struct IrValue *result = !is_void ? codegen_block_param(bb_next) : nullptr;
        codegen_branch_expr(ctx, expr->Cond, bb_then, bb_else, nullptr, nullptr);

        codegen_block(ctx, bb_then);
        struct IrValue *lhs = codegen_expr(ctx, expr->LHS);
        codegen_branch_with(ctx, bb_next, !is_void ? &lhs : nullptr);

        codegen_block(ctx, bb_else);
        struct IrValue *rhs = codegen_expr(ctx, expr->RHS);
        codegen_branch_with(ctx, bb_next, !is_void ? &rhs : nullptr);

        codegen_block(ctx, bb_next);
        return result;
    }

    case BinaryConditionalExpr: {
        auto expr = container_of(base, struct ConditionalExpr, expr);

        struct APValue *LHS = EvalExpr(ctx->ast, expr->LHS);
        if (IsAPConst(LHS)) {
            if (!IsAPZero(LHS))
                return codegen_expr(ctx, expr->LHS);
            else
                return codegen_expr(ctx, expr->RHS);
        }

        struct IrValue *cond = codegen_expr(ctx, expr->Cond);
        struct IrValue *cast = codegen_cast_to_bool(ctx, cond, expr->Cond->type);

        struct IrBlock *bb_then = codegen_block_new(ctx);
        struct IrBlock *bb_else = codegen_block_new(ctx);

        struct QualType *canon = type_canonical(ctx->ast, expr->type);
        bool is_void = IsVoidType(canon);

        struct IrType *phi_ty;
        if (IsArrayType(canon) || IsRecordType(canon)) {
            phi_ty = ir_type_ptr();
        } else {
            phi_ty = codegen_type(ctx, canon);
        }

        struct IrBlock *bb_next = ir_block_new(&ctx->builder, !is_void ? 1 : 0, !is_void ? &phi_ty : nullptr);
        struct IrValue *result = !is_void ? codegen_block_param(bb_next) : nullptr;
        ir_emit_brif(&ctx->builder, cast, bb_then, bb_else, nullptr, nullptr);

        codegen_block(ctx, bb_then);
        struct IrValue *lhs = codegen_cast(ctx, cond, expr->Cond->type, expr->type);
        codegen_branch_with(ctx, bb_next, !is_void ? &lhs : nullptr);

        codegen_block(ctx, bb_else);
        struct IrValue *rhs = codegen_expr(ctx, expr->RHS);
        codegen_branch_with(ctx, bb_next, !is_void ? &rhs : nullptr);

        codegen_block(ctx, bb_next);
        return result;
    }

    case DeclRefExpr: {
        auto expr = container_of(base, struct DeclRefExpr, expr);

        struct ValueDecl *decl = expr->decl;
        if (decl->kind == VarDecl) {
            auto var = container_of(decl, struct VarDecl, vdecl);
            if (var->is_constexpr)
                return codegen_constexpr_as(ctx, var->value, var->type);

            return codegen_load(ctx, decl->type, codegen_decl_addr(ctx, decl));
        }

        if (decl->kind == ParmVarDecl)
            return codegen_load(ctx, decl->type, codegen_decl_addr(ctx, decl));

        if (decl->kind == FunctionDecl)
            return codegen_decl_addr(ctx, decl);

        if (decl->kind == EnumConstantDecl) {
            auto enum_const = container_of(decl, struct EnumConstantDecl, decl);
            struct APInt *ival = enum_const->value;
            return codegen_iconst(ctx, enum_const->type, ival->value.base);
        }

        unreachable();
    }

    case ArraySubscriptExpr: {
        struct IrValue *addr = codegen_lvalue(ctx, base);
        return codegen_load(ctx, base->type, addr);
    }

    case UnaryExpr: {
        auto expr = container_of(base, struct UnaryExpr, expr);
        return codegen_unary(ctx, expr);
    }

    case VaArgExpr: {
        auto expr = container_of(base, struct VaArgExpr, expr);
        struct IrValue *ptr = codegen_lvalue(ctx, expr->ap);
        struct IrType *type = codegen_memory_type(ctx, expr->type);
        return ir_emit_va_arg(&ctx->builder, ptr, type);
    }

    case BinaryExpr: {
        auto expr = container_of(base, struct BinaryExpr, expr);
        return codegen_binary(ctx, expr);
    }

    case CallExpr: {
        auto expr = container_of(base, struct CallExpr, expr);

        struct IrValue *result;
        if (codegen_builtin_expr(ctx, expr, &result))
            return result;

        return codegen_call(ctx, expr);
    }

    default:
        unreachable();
    }
}

static struct IrValue *codegen_constexpr_as(struct codegen *ctx, struct APValue *base, struct QualType *type)
{
    switch (base->kind) {
    case APV_Invalid:
        unreachable();

    case APV_Int: {
        auto value = container_of(base, struct APInt, base);

        if (!mps_sign(value->value))
            return codegen_zero(ctx, type);

        struct mps ival = value->value;
        return codegen_iconst(ctx, type, ival.base);
    }

    case APV_Float: {
        auto value = container_of(base, struct APFloat, base);
        return codegen_fconst(ctx, type, value->val);
    }

    case APV_String: {
        auto value = container_of(base, struct APString, base);
        return codegen_string_literal(ctx, value->val);
    }

    case APV_Array: {
        auto value = container_of(base, struct APArray, base);

        size_t num_elem = list_count_nodes(&value->elems);
        struct QualType *elem = GetElementType(ctx->ast, type);

        struct QualType *canon = type_canonical(ctx->ast, type);
        if (IsConstantArrayType(canon)) {
            auto arr_ty = type_container_of(canon, struct ConstantArrayType);
            num_elem = arr_ty->size;
        }

        size_t i = 0;
        struct IrValue **elems = arena_bump(&ctx->arena, num_elem * sizeof(struct IrValue *));

        struct APValue *it;
        list_for_each_entry (it, &value->elems, node) {
            elems[i++] = codegen_constexpr_as(ctx, it, elem);
        }

        while (i < num_elem) {
            elems[i++] = codegen_zero(ctx, elem);
        }

        struct IrArrayType *array_ty = ir_type_array(ctx->module, num_elem, codegen_type(ctx, elem));
        struct IrValue *new = ir_value_array(ctx->module, array_ty, elems);

        if (IsPointerType(canon)) {
            static int num_array;
            const char *sym = fcc_aprintf(&ctx->arena, ".const.arr.%d", num_array++);

            struct IrGlobal *global = ir_module_global(ctx->module, sym, new->type, new, IR_LINKAGE_LOCAL, true, false);
            return ir_value_global(ctx->module, global);
        }

        return new;
    }

    case APV_Union: {
        auto value = container_of(base, struct APUnion, base);
        struct QualType *canon = type_canonical(ctx->ast, type);

        assert(IsRecordType(canon));
        auto record_ty = type_container_of(canon, struct RecordType);

        struct RecordDecl *record = type_record_decl(record_ty);
        assert(record->is_union);

        struct FieldDecl *field = value->field;
        if (!field)
            return codegen_zero(ctx, canon);

        struct IrValue *field_value = codegen_constexpr_as(ctx, value->value, field->type);
        if (field == codegen_union_field(ctx, record)) {
            struct IrType *ir_type = codegen_type(ctx, canon);
            auto struct_ty = container_of(ir_type, struct IrStructType, type);
            return ir_value_struct(ctx->module, struct_ty, &field_value);
        }

        return codegen_union(ctx, record_ty, field, field_value);
    }

    case APV_Struct: {
        auto value = container_of(base, struct APStruct, base);
        struct QualType *canon = type_canonical(ctx->ast, type);

        auto record_ty = type_container_of(canon, struct RecordType);
        struct RecordDecl *record = type_record_decl(record_ty);

        size_t i = 0;
        struct IrValue **fields = arena_bump(&ctx->arena, record->num_fields * sizeof(struct IrValue *));

        struct ValueDecl *it = nullptr;
        auto field = list_first_entry(&value->fields, struct APValue, node);

        while ((it = record_next(it, record))) {
            if (it->kind == FieldDecl) {
                auto decl = container_of(it, struct FieldDecl, vdecl);
                fields[i++] = codegen_constexpr_as(ctx, field, decl->type);
                field = list_next_entry(field, node);
            }
        }

        struct IrType *ir_type = codegen_type(ctx, type);
        auto struct_ty = container_of(ir_type, struct IrStructType, type);

        return ir_value_struct(ctx->module, struct_ty, fields);
    }

    case APV_LValue: {
        auto value = container_of(base, struct APLValue, base);
        return codegen_decl_addr(ctx, value->symbol);
    }
    }
}

struct IrValue *codegen_constexpr(struct codegen *ctx, struct Expr *expr)
{
    struct APValue *val = EvalExpr(ctx->ast, expr);
    return codegen_constexpr_as(ctx, val, expr->type);
}

struct IrValue *codegen_expr_to_bool(struct codegen *ctx, struct Expr *expr)
{
    struct IrValue *value = codegen_expr(ctx, expr);
    return codegen_cast_to_bool(ctx, value, expr->type);
}
