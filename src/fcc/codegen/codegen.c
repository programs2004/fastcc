#include "codegen.h"
#include "codegen_decl.h"
#include "codegen_expr.h"
#include "codegen_type.h"

#include <assert.h>

#include <string.h>

enum sysv_slot {
    SYSV_SLOT_NONE,
    SYSV_SLOT_GP,
    SYSV_SLOT_FP,
    SYSV_SLOT_STACK,
};

static inline struct ir_value *codegen_ptradd_imm(struct codegen *ctx, struct ir_value *addr, u64 offset)
{
    struct ir_value *value = ir_iconst(ctx->builder, ir_type_i64(ctx->module), mpi_new(64, false, 0, offset));
    return ir_ptradd(ctx->builder, addr, value);
}

struct ir_value *codegen_load(struct codegen *ctx, struct QualType *type, struct ir_value *addr)
{
    return ir_load(ctx->builder, codegen_type(ctx, type), addr, 0);
}

void codegen_store(struct codegen *ctx, struct QualType *type, struct ir_value *dst, struct ir_value *value)
{
    ir_store(ctx->builder, codegen_type(ctx, type), dst, value, 0);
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

static inline void abi_argument_init(struct abi_argument *abi)
{
    memset(abi, 0, sizeof(*abi));
}

static inline void abi_argument_append(struct abi_argument *abi, struct ir_type *type, size_t offset)
{
    size_t index = abi->num_types++;
    assert(index < 4);
    abi->types[index] = type;
    abi->offsets[index] = offset;
}

static inline void abi_argument_append_mem(struct abi_argument *abi, struct ir_type *type, size_t offset,
                                           struct ir_type *byval)
{
    abi->byval = byval;
    abi->kind = ABI_ARGUMENT_INDIRECT;
    abi_argument_append(abi, type, offset);
}

static inline void abi_argument_append_gp(struct abi_argument *abi, struct ir_type *type, size_t offset)
{
    if (abi->num_gp == 0 && abi->num_fp == 0) {
        abi->gp_first = true;
    }

    abi->num_gp++;
    abi_argument_append(abi, type, offset);
}

static inline void abi_argument_append_fp(struct abi_argument *abi, struct ir_type *type, size_t offset)
{
    if (abi->num_gp == 0 && abi->num_fp == 0) {
        abi->gp_first = false;
    }

    abi->num_fp++;
    abi_argument_append(abi, type, offset);
}

static inline void codegen_classify_scalar(struct codegen *ctx, struct QualType *canon, struct abi_argument *abi)
{
    struct ir_type *ty = codegen_type(ctx, canon);
    if (IsBuiltinClass(canon, LongDouble)) {
        abi_argument_append(abi, ty, 0);
        return;
    }

    if (IsFloatingType(canon)) {
        abi_argument_append_fp(abi, ty, 0);
    } else {
        abi_argument_append_gp(abi, ty, 0);
    }
}

void codegen_classify_argument(struct codegen *ctx, struct QualType *type, struct abi_argument *abi)
{
    struct ir_type *ty_i64 = ir_type_i64(ctx->module);
    struct ir_type *ty_f64 = ir_type_f64(ctx->module);

    abi_argument_init(abi);

    struct QualType *canon = type_canonical(ctx->ast, type);
    if (!IsAggregateType(canon)) {
        codegen_classify_scalar(ctx, canon, abi);
        return;
    }

    abi->kind = ABI_ARGUMENT_COERCE;

    struct target *target = ctx->target;
    if (target_is_x86_64(target)) {
        enum sysv_slot slots[2] = {
            SYSV_SLOT_NONE,
            SYSV_SLOT_NONE,
        };

        codegen_sysv_classify_slots(ctx, canon, 0, slots);

        if (slots[0] == SYSV_SLOT_STACK && slots[1] == SYSV_SLOT_STACK) {
            abi_argument_append_mem(abi, ir_type_ptr(ctx->module), 0, codegen_type(ctx, canon));
            return;
        }

        if (slots[0] == SYSV_SLOT_GP) {
            abi_argument_append_gp(abi, ty_i64, 0);
        } else {
            assert(slots[0] == SYSV_SLOT_FP);
            abi_argument_append_fp(abi, ty_f64, 0);
        }

        if (slots[1] != SYSV_SLOT_NONE) {
            if (slots[1] == SYSV_SLOT_GP) {
                abi_argument_append_gp(abi, ty_i64, 8);
            } else {
                assert(slots[1] == SYSV_SLOT_FP);
                abi_argument_append_fp(abi, ty_f64, 8);
            }
        }
        return;
    }

    if (target_is_aarch64(target)) {
        size_t num_members = 0;
        struct QualType *member = nullptr;

        if (IsHomogeneousType(ctx->ast, canon, &member, &num_members)) {
            struct ir_type *member_ty = codegen_type(ctx, member);
            size_t member_size = type_sizeof(ctx->ast, member);
            for (size_t i = 0; i < num_members; i++) {
                abi_argument_append_fp(abi, member_ty, i * member_size);
            }
            return;
        }

        size_t ty_size = type_sizeof(ctx->ast, canon);
        if (ty_size <= 8) {
            abi_argument_append_gp(abi, ir_type_i64(ctx->module), 0);
            return;
        }

        if (ty_size <= 16) {
            abi_argument_append_gp(abi, ty_i64, 0);
            abi_argument_append_gp(abi, ty_i64, 8);
            return;
        }

        abi_argument_append_mem(abi, ir_type_ptr(ctx->module), 0, nullptr);
        return;
    }

    unreachable();
}

static inline bool codegen_argument_noundef(struct codegen *ctx, struct QualType *type, struct abi_argument *abi)
{
    struct QualType *canon = type_canonical(ctx->ast, type);
    if (!IsAggregateType(canon))
        return true;

    return abi->kind == ABI_ARGUMENT_INDIRECT;
}

void codegen_argument_load(struct codegen *ctx, struct Expr *expr, struct ir_value *args[], struct ir_type *byvals[],
                           bool noundefs[], size_t *num_args)
{
    struct ir_builder *builder = ctx->builder;
    struct ir_value *value = codegen_expr(ctx, expr);

    struct abi_argument abi;
    codegen_classify_argument(ctx, expr->type, &abi);

    bool noundef = codegen_argument_noundef(ctx, expr->type, &abi);
    if (abi.kind == ABI_ARGUMENT_DIRECT) {
        args[*num_args] = value;
        byvals[*num_args] = nullptr;
        noundefs[*num_args] = noundef;
        *num_args += 1;
        return;
    }

    struct ir_value *slot = value;
    struct QualType *canon = type_canonical(ctx->ast, expr->type);

    if (!IsAggregateType(canon)) {
        slot = ir_alloca(builder, codegen_type(ctx, expr->type));
        codegen_store(ctx, expr->type, slot, value);
    }

    if (abi.kind == ABI_ARGUMENT_INDIRECT) {
        if (abi.byval == nullptr) {
            struct ir_value *copy = ir_alloca(builder, codegen_type(ctx, expr->type));
            size_t size = type_sizeof(ctx->ast, canon);
            ir_memcpy(builder, copy, slot, size);
            slot = copy;
        }

        args[*num_args] = slot;
        byvals[*num_args] = abi.byval;
        noundefs[*num_args] = noundef;
        *num_args += 1;
        return;
    }

    for (size_t i = 0; i < abi.num_types; i++) {
        struct ir_value *addr = codegen_ptradd_imm(ctx, slot, abi.offsets[i]);
        args[*num_args] = ir_load(builder, abi.types[i], addr, 0);
        byvals[*num_args] = nullptr;
        noundefs[*num_args] = noundef;
        *num_args += 1;
    }
}

struct ir_value *codegen_argument_store(struct codegen *ctx, struct ir_block *entry, struct QualType *type,
                                        size_t *arg_index)
{
    struct abi_argument abi;
    codegen_classify_argument(ctx, type, &abi);

    struct ir_builder *builder = ctx->builder;
    struct ir_type *param_ty = codegen_type(ctx, type);
    struct ir_value *dst = ir_alloca(builder, param_ty);

    if (abi.kind == ABI_ARGUMENT_DIRECT) {
        struct ir_value *value = ir_block_param(builder, entry, (*arg_index)++);
        ir_store(builder, param_ty, dst, value, 0);
        return dst;
    }

    if (abi.kind == ABI_ARGUMENT_INDIRECT)
        return ir_block_param(builder, entry, (*arg_index)++);

    for (size_t i = 0; i < abi.num_types; i++) {
        struct ir_value *value = ir_block_param(builder, entry, (*arg_index)++);
        struct ir_value *addr = codegen_ptradd_imm(ctx, dst, abi.offsets[i]);
        ir_store(builder, abi.types[i], addr, value, 0);
    }

    return dst;
}

struct ir_type *codegen_return_type(struct codegen *ctx, struct QualType *type, bool *indirect)
{
    assert(indirect != nullptr);
    *indirect = false;

    struct ir_type *ty_i64 = ir_type_i64(ctx->module);
    struct ir_type *ty_f64 = ir_type_f64(ctx->module);
    struct ir_type *ty_void = ir_type_void(ctx->module);

    struct QualType *canon = type_canonical(ctx->ast, type);
    if (IsVoidType(canon))
        return ty_void;

    if (!IsAggregateType(canon))
        return codegen_type(ctx, type);

    struct target *target = ctx->target;
    if (target_is_x86_64(target)) {
        enum sysv_slot slots[2] = {
            SYSV_SLOT_NONE,
            SYSV_SLOT_NONE,
        };

        codegen_sysv_classify_slots(ctx, canon, 0, slots);

        if (slots[0] == SYSV_SLOT_STACK || slots[1] == SYSV_SLOT_STACK) {
            *indirect = true;
            return ty_void;
        }

        assert(slots[0] == SYSV_SLOT_GP || slots[0] == SYSV_SLOT_FP);
        struct ir_type *slot1 = (slots[0] == SYSV_SLOT_GP) ? ty_i64 : ty_f64;

        if (slots[1] == SYSV_SLOT_NONE)
            return slot1;

        assert(slots[1] == SYSV_SLOT_GP || slots[1] == SYSV_SLOT_FP);
        struct ir_type *slot2 = (slots[1] == SYSV_SLOT_GP) ? ty_i64 : ty_f64;

        struct ir_type *fields[2] = {slot1, slot2};
        return ir_type_struct(ctx->module, "", 2, fields);
    }

    if (target_is_aarch64(target)) {
        size_t num_members = 0;
        struct QualType *member = nullptr;

        if (IsHomogeneousType(ctx->ast, canon, &member, &num_members)) {
            struct ir_type *member_ty = codegen_type(ctx, member);

            if (num_members == 1)
                return member_ty;

            struct ir_type *members[4];
            for (size_t i = 0; i < num_members; i++) {
                members[i] = member_ty;
            }

            return ir_type_struct(ctx->module, "", num_members, members);
        }

        size_t ty_size = type_sizeof(ctx->ast, canon);
        if (ty_size <= 8)
            return ty_i64;

        if (ty_size <= 16) {
            return ir_type_array(ctx->module, 2, ty_i64);
        }

        *indirect = true;
        return ty_void;
    }

    unreachable();
}

void codegen_return(struct codegen *ctx, struct Expr *result)
{
    if (result == nullptr) {
        ir_return(ctx->builder, nullptr);
        return;
    }

    struct QualType *canon = type_canonical(ctx->ast, result->type);
    if (ctx->fn_return != nullptr) {
        assert(IsAggregateType(canon));
        codegen_store_expr(ctx, result->type, result, ctx->fn_return);

        bool indirect = false;
        struct ir_type *return_ty = codegen_return_type(ctx, result->type, &indirect);

        if (indirect) {
            ir_return(ctx->builder, nullptr);
            return;
        } else {
            struct ir_value *ret_value = ir_load(ctx->builder, return_ty, ctx->fn_return, 0);
            ir_return(ctx->builder, ret_value);
            return;
        }
    }

    struct ir_value *value = codegen_expr(ctx, result);
    if (!IsAggregateType(canon)) {
        ir_return(ctx->builder, value);
        return;
    }

    bool indirect = false;
    struct ir_type *return_ty = codegen_return_type(ctx, result->type, &indirect);

    struct ir_value *ret_value = ir_load(ctx->builder, return_ty, value, 0);
    ir_return(ctx->builder, ret_value);
}

static size_t codegen_function_params(struct codegen *ctx, struct FunctionProtoType *proto_ty, struct ir_type ***byvals,
                                      bool **noundefs, struct ir_type ***params, bool indirect)
{
    size_t capacity = proto_ty->num_params * 4 + (indirect ? 1 : 0);
    *byvals = arena_bump(&ctx->arena, capacity * sizeof(**byvals));
    *params = arena_bump(&ctx->arena, capacity * sizeof(**params));
    *noundefs = arena_bump(&ctx->arena, capacity * sizeof(**noundefs));

    size_t num_params = 0;
    if (indirect) {
        size_t index = num_params++;
        (*byvals)[index] = nullptr;
        (*params)[index] = ir_type_ptr(ctx->module);
        (*noundefs)[index] = false;
    }

    struct QualType *it = nullptr;
    while ((it = proto_next(ctx->ast, it, proto_ty))) {
        struct abi_argument abi;
        codegen_classify_argument(ctx, it, &abi);

        bool noundef = codegen_argument_noundef(ctx, it, &abi);
        for (size_t i = 0; i < abi.num_types; i++) {
            size_t index = num_params++;
            (*byvals)[index] = abi.byval;
            (*params)[index] = abi.types[i];
            (*noundefs)[index] = noundef;
        }
    }

    return num_params;
}

struct ir_type *codegen_function_type(struct codegen *ctx, struct FunctionProtoType *proto_ty)
{
    bool indirect = false;
    struct ir_type *return_ty = codegen_return_type(ctx, proto_ty->return_ty, &indirect);

    bool *noundefs = nullptr;
    struct ir_type **byvals = nullptr;

    struct ir_type **params = nullptr;
    size_t num_params = codegen_function_params(ctx, proto_ty, &byvals, &noundefs, &params, indirect);

    return ir_type_function(ctx->module, return_ty, num_params, params, proto_ty->is_vararg);
}

struct ir_function *codegen_function(struct codegen *ctx, const char *name, struct FunctionProtoType *proto_ty,
                                     enum ir_linkage linkage)
{
    bool indirect = false;
    struct ir_type *return_ty = codegen_return_type(ctx, proto_ty->return_ty, &indirect);

    bool *noundefs = nullptr;
    struct ir_type **byvals = nullptr;

    struct ir_type **params = nullptr;
    size_t num_params = codegen_function_params(ctx, proto_ty, &byvals, &noundefs, &params, indirect);

    struct ir_type *sret_ty = indirect ? codegen_type(ctx, proto_ty->return_ty) : nullptr;
    struct ir_type *func_ty = ir_type_function(ctx->module, return_ty, num_params, params, proto_ty->is_vararg);

    return ir_module_function(ctx->module, name, func_ty, sret_ty, byvals, noundefs, linkage);
}

static struct ir_value *codegen_call_abi(struct codegen *ctx, struct FunctionProtoType *proto_ty,
                                         struct ir_function *fn, struct ir_value *callee, size_t num_args,
                                         struct ir_value *args[], struct ir_type *byvals[], bool noundefs[],
                                         struct ir_value *dst)
{
    struct QualType *canon = type_canonical(ctx->ast, proto_ty->return_ty);
    struct ir_type *result_ty = codegen_type(ctx, canon);

    bool indirect = false;
    codegen_return_type(ctx, canon, &indirect);

    if (indirect) {
        size_t new_nums = num_args + 1;
        bool *new_noundefs = arena_bump(&ctx->arena, new_nums * sizeof(*new_noundefs));
        struct ir_value **new_args = arena_bump(&ctx->arena, new_nums * sizeof(*new_args));
        struct ir_type **new_byvals = arena_bump(&ctx->arena, new_nums * sizeof(*new_byvals));

        new_args[0] = dst ? dst : ir_alloca(ctx->builder, result_ty);
        new_byvals[0] = nullptr;
        new_noundefs[0] = false;

        if (num_args > 0) {
            memcpy(new_args + 1, args, num_args * sizeof(*new_args));
            memcpy(new_byvals + 1, byvals, num_args * sizeof(*new_byvals));
            memcpy(new_noundefs + 1, noundefs, num_args * sizeof(*new_noundefs));
        }

        args = new_args;
        byvals = new_byvals;
        noundefs = new_noundefs;
        num_args = new_nums;
    }

    struct ir_value *call_v;
    if (fn != nullptr) {
        call_v = ir_call(ctx->builder, fn, num_args, args, byvals, noundefs);
    } else {
        struct ir_type *callee_ty = codegen_function_type(ctx, proto_ty);
        call_v = ir_call_indirect(ctx->builder, callee_ty, callee, num_args, args, byvals, noundefs);
    }

    if (indirect)
        return args[0];

    if (IsVoidType(canon))
        return nullptr;

    if (dst != nullptr) {
        if (IsAggregateType(canon)) {
            bool indirect = false;
            struct ir_type *return_ty = codegen_return_type(ctx, canon, &indirect);

            assert(!indirect);
            ir_store(ctx->builder, return_ty, dst, call_v, 0);
        } else {
            codegen_store(ctx, canon, dst, call_v);
        }

        return dst;
    }

    return call_v;
}

void codegen_call_aggregate(struct codegen *ctx, struct FunctionProtoType *proto_ty, struct ir_function *fn,
                            size_t num_args, struct ir_value *args[], struct ir_type *byvals[], bool noundefs[],
                            struct ir_value *dst)
{
    codegen_call_abi(ctx, proto_ty, fn, nullptr, num_args, args, byvals, noundefs, dst);
}

struct ir_value *codegen_call(struct codegen *ctx, struct FunctionProtoType *proto_ty, struct ir_function *fn,
                              size_t num_args, struct ir_value *args[], struct ir_type *byvals[], bool noundefs[])
{
    return codegen_call_abi(ctx, proto_ty, fn, nullptr, num_args, args, byvals, noundefs, nullptr);
}

void codegen_call_indirect_aggregate(struct codegen *ctx, struct FunctionProtoType *proto_ty, struct ir_value *callee,
                                     size_t num_args, struct ir_value *args[], struct ir_type *byvals[],
                                     bool noundefs[], struct ir_value *dst)
{
    codegen_call_abi(ctx, proto_ty, nullptr, callee, num_args, args, byvals, noundefs, dst);
}

struct ir_value *codegen_call_indirect(struct codegen *ctx, struct FunctionProtoType *proto_ty, struct ir_value *callee,
                                       size_t num_args, struct ir_value *args[], struct ir_type *byvals[],
                                       bool noundefs[])
{
    return codegen_call_abi(ctx, proto_ty, nullptr, callee, num_args, args, byvals, noundefs, nullptr);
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
