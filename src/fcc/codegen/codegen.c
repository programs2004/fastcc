#include "codegen.h"
#include "codegen_decl.h"
#include "codegen_expr.h"
#include "codegen_type.h"

#include <assert.h>

enum sysv_slot {
    SYSV_SLOT_NONE,
    SYSV_SLOT_GP,
    SYSV_SLOT_FP,
    SYSV_SLOT_STACK,
};

struct ir_value *codegen_load(struct codegen *ctx, struct QualType *type, struct ir_value *addr)
{
    struct QualType *canon = type_canonical(ctx->ast, type);
    if (IsAggregateType(canon))
        return addr;

    if (IsBoolType(canon)) {
        struct ir_value *value = ir_load(ctx->builder, ir_type_i8(ctx->module), addr, 0, type_alignof(ctx->ast, canon));
        return ir_ireduce(ctx->builder, value, ir_type_i1(ctx->module), false);
    }

    return ir_load(ctx->builder, codegen_type(ctx, canon), addr, 0, type_alignof(ctx->ast, canon));
}

void codegen_store(struct codegen *ctx, struct QualType *type, struct ir_value *dst, struct ir_value *value)
{
    struct QualType *canon = type_canonical(ctx->ast, type);
    if (IsAggregateType(canon)) {
        ir_memcpy(ctx->builder, dst, value, type_sizeof(ctx->ast, canon), type_alignof(ctx->ast, canon));
        return;
    }

    if (IsBoolType(canon)) {
        struct ir_type *type = codegen_memory_type(ctx, canon);
        struct ir_value *stored = ir_uextend(ctx->builder, value, type);
        ir_store(ctx->builder, type, dst, stored, 0, type_alignof(ctx->ast, canon));
        return;
    }

    ir_store(ctx->builder, codegen_type(ctx, canon), dst, value, 0, type_alignof(ctx->ast, canon));
}

static void sysv_merge_arguments(enum sysv_slot slots[2], size_t offset, size_t size, enum sysv_slot kind)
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
                                        enum sysv_slot slots[2])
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
        struct Redecl *redecl = redecl_definition(&record_ty->decl->redecl);

        size_t offset = 0;
        auto record = container_of(redecl, struct RecordDecl, redecl);

        struct ValueDecl *it = nullptr;
        while ((it = record_next(it, record))) {
            if (it->kind != FieldDecl)
                continue;

            auto field = container_of(it, struct FieldDecl, vdecl);
            size_t align = decl_alignof(ctx->ast, it);
            offset = aligned(offset, align);

            codegen_sysv_classify_slots(ctx, field->type, base + offset, slots);
            offset += type_sizeof(ctx->ast, field->type);
        }

        return;
    }

    sysv_merge_arguments(slots, base, size, SYSV_SLOT_STACK);
}

static struct ir_type *codegen_registers_type(struct codegen *ctx, struct abi_registers *abi)
{
    size_t num_regs = abi->num_gp + abi->num_fp;
    assert(num_regs > 0 && num_regs <= 2);

    struct ir_type *ty_i64 = ir_type_i64(ctx->module);
    struct ir_type *ty_f64 = ir_type_f64(ctx->module);

    if (num_regs == 1)
        return abi->num_gp ? ty_i64 : ty_f64;

    bool gp_second = (abi->num_gp == 2) || (!abi->gp_first && abi->num_gp);
    struct ir_type *fields[2] = {
        abi->gp_first ? ty_i64 : ty_f64,
        gp_second ? ty_i64 : ty_f64,
    };

    return ir_type_struct(ctx->module, "", 2, fields);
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

    enum sysv_slot slots[2] = {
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

static inline void abi_argument_init_direct(struct abi_type *abi, struct ir_type *type, bool noundef)
{
    abi->kind = ABI_ARGUMENT_DIRECT;
    abi->noundef = noundef;
    abi->type = type;
    abi->byval = nullptr;
    abi->extend = IR_EXT_NONE;
}

static inline void abi_argument_init_coerce(struct abi_type *abi, struct ir_type *type)
{
    abi->kind = ABI_ARGUMENT_COERCE;
    abi->noundef = false;
    abi->type = type;
    abi->byval = nullptr;
    abi->extend = IR_EXT_NONE;
}

static inline void abi_argument_init_indirect(struct abi_type *abi, struct ir_type *type, struct ir_type *byval,
                                              bool noundef)
{
    abi->kind = ABI_ARGUMENT_INDIRECT;
    abi->noundef = noundef;
    abi->type = type;
    abi->byval = byval;
    abi->extend = IR_EXT_NONE;
}

static enum ir_extend_kind codegen_integer_extend(struct codegen *ctx, struct QualType *type)
{
    if (target_is_aarch64(ctx->target) && target_is_linux(ctx->target))
        return IR_EXT_NONE;

    struct QualType *canon = type_canonical(ctx->ast, type);
    if (!IsIntegerType(canon))
        return IR_EXT_NONE;

    if (type_sizeof(ctx->ast, canon) >= 4)
        return IR_EXT_NONE;

    return IsUnsignedInteger(canon) ? IR_EXT_ZERO : IR_EXT_SIGN;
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
    if (target_is_x86_64(target)) {
        struct abi_registers regs;
        codegen_classify_registers(ctx, canon, &regs);

        size_t num_regs = regs.num_gp + regs.num_fp;
        if (num_regs == 0) {
            struct ir_type *byval_ty = codegen_type(ctx, canon);
            abi_argument_init_indirect(abi, ir_type_ptr(ctx->module), byval_ty, true);
            return;
        }

        abi_argument_init_coerce(abi, codegen_registers_type(ctx, &regs));
        return;
    }

    if (target_is_aarch64(target)) {
        size_t num_members = 0;
        struct QualType *member = nullptr;

        if (IsHomogeneousType(ctx->ast, canon, &member, &num_members)) {
            struct ir_type *member_ty = codegen_type(ctx, member);
            struct ir_type *param_ty = ir_type_array(ctx->module, num_members, member_ty);
            abi_argument_init_coerce(abi, param_ty);
            return;
        }

        size_t ty_size = type_sizeof(ctx->ast, canon);
        struct ir_type *ty_i64 = ir_type_i64(ctx->module);

        if (ty_size <= 8) {
            abi_argument_init_coerce(abi, ty_i64);
            return;
        }

        if (ty_size <= 16) {
            struct ir_type *param_ty = ir_type_array(ctx->module, 2, ty_i64);
            abi_argument_init_coerce(abi, param_ty);
            return;
        }

        abi_argument_init_indirect(abi, ir_type_ptr(ctx->module), nullptr, true);
        return;
    }

    unreachable();
}

static void codegen_signature_add_argument(struct codegen *ctx, struct ir_signature *sig, struct QualType *type,
                                           bool is_variadic)
{
    struct abi_type abi;
    codegen_classify_argument(ctx, type, &abi);

    if (abi.byval != nullptr) {
        ir_signature_add_param(ctx->module, sig, abi.byval, IR_PARAM_BYVAL, abi.extend, abi.noundef, is_variadic);
    } else if (abi.kind == ABI_ARGUMENT_INDIRECT) {
        ir_signature_add_param(ctx->module, sig, abi.type, IR_PARAM_DEAD_ON_RETURN, abi.extend, abi.noundef,
                               is_variadic);
    } else {
        ir_signature_add_param(ctx->module, sig, abi.type, IR_PARAM_NONE, abi.extend, abi.noundef, is_variadic);
    }
}

static void codegen_argument_load(struct codegen *ctx, struct Expr *expr, struct ir_value *args[], size_t *arg_index)
{
    struct ir_builder *builder = ctx->builder;
    struct ir_value *value = codegen_expr(ctx, expr);

    struct abi_type abi;
    codegen_classify_argument(ctx, expr->type, &abi);

    if (abi.kind == ABI_ARGUMENT_DIRECT) {
        args[(*arg_index)++] = value;
        return;
    }

    struct ir_value *slot = value;
    struct QualType *canon = type_canonical(ctx->ast, expr->type);

    if (!IsAggregateType(canon)) {
        slot = ir_alloca(builder, codegen_memory_type(ctx, expr->type), type_alignof(ctx->ast, expr->type));
        codegen_store(ctx, expr->type, slot, value);
    }

    if (abi.kind == ABI_ARGUMENT_INDIRECT) {
        if (abi.byval == nullptr) {
            struct ir_value *copy =
                ir_alloca(builder, codegen_memory_type(ctx, expr->type), type_alignof(ctx->ast, expr->type));

            size_t size = type_sizeof(ctx->ast, canon);
            ir_memcpy(builder, copy, slot, size, type_alignof(ctx->ast, canon));
            slot = copy;
        }

        args[(*arg_index)++] = slot;
        return;
    }

    args[(*arg_index)++] = ir_load(builder, abi.type, slot, 0, type_alignof(ctx->ast, canon));
}

struct ir_value *codegen_argument_store(struct codegen *ctx, struct ir_block *entry, struct QualType *type,
                                        size_t *arg_index)
{
    struct abi_type abi;
    codegen_classify_argument(ctx, type, &abi);

    struct ir_builder *builder = ctx->builder;

    if (abi.kind == ABI_ARGUMENT_DIRECT) {
        struct ir_value *dst = ir_alloca(builder, codegen_memory_type(ctx, type), type_alignof(ctx->ast, type));
        struct ir_value *value = ir_block_param(builder, entry, (*arg_index)++);
        codegen_store(ctx, type, dst, value);
        return dst;
    }

    if (abi.kind == ABI_ARGUMENT_INDIRECT) {
        struct ir_value *value = ir_block_param(builder, entry, (*arg_index)++);
        struct ir_value *dst = ir_alloca(builder, ir_type_ptr(ctx->module), 8);
        ir_store(builder, ir_type_ptr(ctx->module), dst, value, 0, 8);
        return value;
    }

    struct ir_value *dst = ir_alloca(builder, codegen_memory_type(ctx, type), type_alignof(ctx->ast, type));
    struct ir_value *value = ir_block_param(builder, entry, (*arg_index)++);
    ir_store(builder, abi.type, dst, value, 0, type_alignof(ctx->ast, type));

    return dst;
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
    if (target_is_x86_64(target)) {
        struct abi_registers regs;
        codegen_classify_registers(ctx, canon, &regs);

        size_t num_regs = regs.num_gp + regs.num_fp;
        if (num_regs == 0) {
            abi_argument_init_indirect(abi, codegen_type(ctx, type), nullptr, false);
            return;
        }

        struct ir_type *ret_ty = codegen_registers_type(ctx, &regs);
        if (num_regs == 1) {
            abi_argument_init_direct(abi, ret_ty, false);
            return;
        }

        abi_argument_init_coerce(abi, ret_ty);
        return;
    }

    if (target_is_aarch64(target)) {
        size_t num_members = 0;
        struct QualType *member = nullptr;

        if (IsHomogeneousType(ctx->ast, canon, &member, &num_members)) {
            abi_argument_init_coerce(abi, codegen_type(ctx, type));
            return;
        }

        size_t ty_size = type_sizeof(ctx->ast, canon);
        struct ir_type *ty_i64 = ir_type_i64(ctx->module);

        if (ty_size <= 8) {
            abi_argument_init_direct(abi, ty_i64, false);
            return;
        }

        if (ty_size <= 16) {
            abi_argument_init_coerce(abi, ir_type_array(ctx->module, 2, ty_i64));
            return;
        }

        abi_argument_init_indirect(abi, codegen_type(ctx, type), nullptr, false);
        return;
    }

    unreachable();
}

void codegen_return(struct codegen *ctx, struct QualType *return_ty, struct ir_value *slot)
{
    struct QualType *canon = type_canonical(ctx->ast, return_ty);

    struct abi_type abi;
    codegen_classify_return(ctx, canon, &abi);

    if (abi.kind == ABI_ARGUMENT_INDIRECT || IsVoidType(canon)) {
        ir_return(ctx->builder, nullptr);
    } else {
        struct ir_value *ret_value = ir_load(ctx->builder, abi.type, slot, 0, type_alignof(ctx->ast, canon));
        ir_return(ctx->builder, ret_value);
    }
}

struct ir_signature *codegen_function_signature(struct codegen *ctx, struct FunctionProtoType *proto_ty)
{
    struct ir_signature *sig = ir_signature_new(ctx->module, proto_ty->is_vararg);

    struct abi_type abi;
    codegen_classify_return(ctx, proto_ty->return_ty, &abi);

    if (abi.kind == ABI_ARGUMENT_INDIRECT) {
        ir_signature_add_param(ctx->module, sig, abi.type, IR_PARAM_SRET, IR_EXT_NONE, false, false);
    } else if (abi.type != nullptr) {
        ir_signature_set_return(ctx->module, sig, abi.type, abi.extend);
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

static inline struct ir_signature *codegen_call_signature(struct codegen *ctx, struct CallExpr *expr)
{
    struct FunctionProtoType *proto_ty = codegen_call_prototype(ctx, expr);
    struct ir_signature *sig = codegen_function_signature(ctx, proto_ty);

    struct Expr *it;
    size_t params_idx = 0;

    list_for_each_entry (it, &expr->args, node) {
        if (params_idx >= proto_ty->num_params) {
            assert(proto_ty->is_vararg);
            codegen_signature_add_argument(ctx, sig, it->type, true);
        }

        params_idx++;
    }

    return sig;
}

static inline struct ir_value **codegen_call_arguments(struct codegen *ctx, struct CallExpr *expr, struct ir_value *dst,
                                                       struct abi_type *return_abi)
{
    bool indirect = return_abi->kind == ABI_ARGUMENT_INDIRECT;

    size_t args_idx = indirect ? 1 : 0;
    size_t capacity = args_idx + list_count_nodes(&expr->args);
    struct ir_value **args = arena_bump(&ctx->arena, capacity * sizeof(*args));

    if (indirect) {
        args[0] = dst ? dst : ir_alloca(ctx->builder, return_abi->type, type_alignof(ctx->ast, expr->type));
    }

    struct Expr *it;
    list_for_each_entry (it, &expr->args, node) {
        codegen_argument_load(ctx, it, args, &args_idx);
    }

    return args;
}

static inline struct ir_function *codegen_call_function(struct codegen *ctx, struct CallExpr *expr)
{
    if (expr->callee->kind != DeclRefExpr)
        return nullptr;

    auto deref = container_of(expr->callee, struct DeclRefExpr, expr);
    if (deref->decl->kind != FunctionDecl)
        return nullptr;

    auto fn_decl = container_of(deref->decl, struct FunctionDecl, decl);
    return codegen_get_or_create_function(ctx, fn_decl);
}

static struct ir_value *codegen_call_abi(struct codegen *ctx, struct CallExpr *expr, struct ir_value *dst)
{
    struct abi_type return_abi;
    codegen_classify_return(ctx, expr->type, &return_abi);

    struct ir_function *fn = codegen_call_function(ctx, expr);
    struct ir_signature *sig = codegen_call_signature(ctx, expr);

    struct ir_value *result;
    struct ir_value **args;

    if (fn != nullptr) {
        args = codegen_call_arguments(ctx, expr, dst, &return_abi);
        result = ir_call(ctx->builder, fn, sig, args);
    } else {
        struct ir_value *callee = codegen_expr(ctx, expr->callee);
        args = codegen_call_arguments(ctx, expr, dst, &return_abi);
        result = ir_call_indirect(ctx->builder, sig, callee, args);
    }

    if (return_abi.kind == ABI_ARGUMENT_INDIRECT)
        return args[0];

    if (dst != nullptr) {
        ir_store(ctx->builder, return_abi.type, dst, result, 0, type_alignof(ctx->ast, expr->type));
        return dst;
    }

    struct QualType *canon = type_canonical(ctx->ast, expr->type);
    if (IsAggregateType(canon)) {
        struct ir_value *slot =
            ir_alloca(ctx->builder, codegen_memory_type(ctx, expr->type), type_alignof(ctx->ast, expr->type));

        ir_store(ctx->builder, return_abi.type, slot, result, 0, type_alignof(ctx->ast, canon));
        return slot;
    }

    return result;
}

struct ir_value *codegen_call(struct codegen *ctx, struct CallExpr *expr)
{
    return codegen_call_abi(ctx, expr, nullptr);
}

void codegen_call_aggregate(struct codegen *ctx, struct CallExpr *expr, struct ir_value *dst)
{
    codegen_call_abi(ctx, expr, dst);
}

void loop_init(struct loop_ctx *ctx, struct ir_block *bb_break, struct ir_block *bb_cond)
{
    ctx->kind = BREAK_LOOP;
    ctx->bb_break = bb_break;
    ctx->bb_continue = bb_cond;
}

void switch_init(struct switch_ctx *ctx, struct ir_block *bb_break, struct ir_block *bb_default,
                 struct ir_block *bb_cases[])
{
    ctx->kind = BREAK_SWITCH;
    ctx->bb_offset = 0;
    ctx->has_default = false;
    ctx->bb_cases = bb_cases;
    ctx->bb_break = bb_break;
    ctx->bb_default = bb_default;
}

void codegen_init(struct codegen *ctx, struct ASTContext *ast, struct ir_module *module)
{
    ctx->ast = ast;
    ctx->brk = nullptr;
    ctx->target = ast->target;

    ctx->module = module;
    ctx->builder = nullptr;

    ctx->fn_return = nullptr;
    ctx->fn_return_block = nullptr;

    ctx->types = RB_ROOT;
    ctx->blocks = RB_ROOT;
    ctx->consts = RB_ROOT;
    ctx->values = RB_ROOT;
    ctx->globals = RB_ROOT;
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

struct ir_type *codegen_get_type(struct codegen *ctx, struct Decl *key)
{
    struct decl_entry *found = decl_get(&ctx->types, key);
    return found ? found->value : nullptr;
}

void codegen_put_type(struct codegen *ctx, struct Decl *key, struct ir_type *addr)
{
    struct decl_entry *found = decl_put(ctx, &ctx->types, key);
    found->value = addr;
}

struct ir_block *codegen_get_block(struct codegen *ctx, struct Decl *key)
{
    struct decl_entry *found = decl_get(&ctx->blocks, key);
    return found ? found->value : nullptr;
}

void codegen_put_block(struct codegen *ctx, struct Decl *key, struct ir_block *addr)
{
    struct decl_entry *found = decl_put(ctx, &ctx->blocks, key);
    found->value = addr;
}

struct ir_const *codegen_get_const(struct codegen *ctx, struct Decl *key)
{
    struct decl_entry *found = decl_get(&ctx->consts, key);
    return found ? found->value : nullptr;
}

void codegen_put_const(struct codegen *ctx, struct Decl *key, struct ir_const *cnst)
{
    struct decl_entry *found = decl_put(ctx, &ctx->consts, key);
    found->value = cnst;
}

struct ir_value *codegen_get_value(struct codegen *ctx, struct Decl *key)
{
    struct decl_entry *found = decl_get(&ctx->values, key);
    return found ? found->value : nullptr;
}

void codegen_put_value(struct codegen *ctx, struct Decl *key, struct ir_value *addr)
{
    struct decl_entry *found = decl_put(ctx, &ctx->values, key);
    found->value = addr;
}

struct ir_global *codegen_get_global(struct codegen *ctx, struct Decl *key)
{
    struct decl_entry *found = decl_get(&ctx->globals, key);
    return found ? found->value : nullptr;
}

void codegen_put_global(struct codegen *ctx, struct Decl *key, struct ir_global *addr)
{
    struct decl_entry *found = decl_put(ctx, &ctx->globals, key);
    found->value = addr;
}

struct ir_function *codegen_get_function(struct codegen *ctx, struct Decl *key)
{
    struct decl_entry *found = decl_get(&ctx->functions, key);
    return found ? found->value : nullptr;
}

void codegen_put_function(struct codegen *ctx, struct Decl *key, struct ir_function *addr)
{
    struct decl_entry *found = decl_put(ctx, &ctx->functions, key);
    found->value = addr;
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

    arena_free(&ctx->arena);
}
