#include "codegen.h"

#include "codegen_decl.h"
#include "codegen_expr.h"
#include "codegen_type.h"

#include "linux/align.h"
#include "linux/ilog2.h"
#include "linux/math.h"

#include <assert.h>
#include <string.h>

static bool hir_type_is_vec3(struct HirType *type)
{
    if (!hir_type_is_vector(type))
        return false;

    auto vector = container_of(type, struct HirVectorType, type);
    return vector->count == 3 && !hir_type_is_bool(vector->elem);
}

static struct HirValue codegen_load_scalar(struct codegen *ctx, struct HirValue addr)
{
    auto pointer = container_of(addr.type, struct HirPointerType, type);
    if (!hir_type_is_vec3(pointer->pointee))
        return hir_emit_load(&ctx->builder, addr);

    auto vector = container_of(pointer->pointee, struct HirVectorType, type);
    struct HirType *memory = hir_type_vector(ctx->module, vector->elem, 4);
    struct HirType *memory_ptr = hir_type_pointer(ctx->module, memory);

    addr = hir_emit_bitcast(&ctx->builder, addr, memory_ptr);
    struct HirValue value = hir_emit_load(&ctx->builder, addr);

    struct HirValue poison = hir_emit_poison(ctx->module, memory);
    return hir_emit_vec_shuffle(&ctx->builder, value, poison, (s32[]){0, 1, 2}, 3);
}

void codegen_store_scalar(struct codegen *ctx, struct HirValue addr, struct HirValue value)
{
    if (!hir_type_is_vec3(value.type)) {
        hir_emit_store(&ctx->builder, addr, value);
        return;
    }

    auto vector = container_of(value.type, struct HirVectorType, type);
    struct HirType *memory = hir_type_vector(ctx->module, vector->elem, 4);
    struct HirType *memory_ptr = hir_type_pointer(ctx->module, memory);

    struct HirValue undef = hir_emit_undef(ctx->module, value.type);
    value = hir_emit_vec_shuffle(&ctx->builder, value, undef, (s32[]){0, 1, 2, 3}, 4);

    addr = hir_emit_bitcast(&ctx->builder, addr, memory_ptr);
    hir_emit_store(&ctx->builder, addr, value);
}

void value_slot_init(struct AggValueSlot *slot, struct HirValue addr, bool aliased)
{
    slot->addr = addr;
    slot->zeroed = false;
    slot->potentially_aliased = aliased;
}

void value_slot_ignore(struct AggValueSlot *slot)
{
    slot->zeroed = false;
    slot->potentially_aliased = false;
    slot->addr.type = nullptr;
    slot->addr.real = nullptr;
}

void value_slot_ensure(struct codegen *ctx, struct Expr *expr, struct AggValueSlot *slot)
{
    if (hir_value_empty(slot->addr)) {
        struct HirValue addr = hir_emit_alloca(&ctx->builder, codegen_type(ctx, expr->type->base));
        value_slot_init(slot, addr, false);
    }
}

void codegen_zero_init(struct codegen *ctx, struct LValue dst)
{
    auto pointer = container_of(dst.addr.type, struct HirPointerType, type);

    struct HirType *type = pointer->pointee;
    if (dst.bitfield)
        type = dst.bitfield->type;

    if (hir_type_is_scalar(type)) {
        struct HirValue zero = hir_emit_zero(ctx->module, type);
        lvalue_store(ctx, dst, zero);
    } else {
        u64 size = ALIGN(DIV_ROUND_UP(type->size, 8), type->alignment);
        struct HirValue val = hir_emit_integer(ctx->module, hir_type_i8(), u64_to_mpi(0));
        struct HirValue len = hir_emit_integer(ctx->module, hir_type_i64(), u64_to_mpi(size));
        hir_emit_memset(&ctx->builder, dst.addr, val, len);
    }
}

struct HirValue lvalue_load(struct codegen *ctx, struct LValue lvalue)
{
    if (lvalue.bitfield)
        return hir_emit_get_bitfield(&ctx->builder, lvalue.addr, lvalue.bitfield);

    if (!hir_value_empty(lvalue.index)) {
        struct HirValue vector = hir_emit_load(&ctx->builder, lvalue.addr);
        return hir_emit_vec_extract(&ctx->builder, vector, lvalue.index);
    }

    return codegen_load_scalar(ctx, lvalue.addr);
}

struct HirValue lvalue_store(struct codegen *ctx, struct LValue lvalue, struct HirValue value)
{
    if (lvalue.bitfield)
        return hir_emit_set_bitfield(&ctx->builder, lvalue.addr, value, lvalue.bitfield);

    if (!hir_value_empty(lvalue.index)) {
        struct HirValue vector = hir_emit_load(&ctx->builder, lvalue.addr);
        vector = hir_emit_vec_insert(&ctx->builder, vector, value, lvalue.index);
        hir_emit_store(&ctx->builder, lvalue.addr, vector);
        return value;
    }

    if (hir_type_is_complex(value.type)) {
        struct HirValue real = hir_emit_complex_real_ptr(&ctx->builder, lvalue.addr);
        struct HirValue imag = hir_emit_complex_imag_ptr(&ctx->builder, lvalue.addr);
        hir_emit_store(&ctx->builder, real, hir_emit_complex_real(&ctx->builder, value));
        hir_emit_store(&ctx->builder, imag, hir_emit_complex_imag(&ctx->builder, value));
        return value;
    }

    codegen_store_scalar(ctx, lvalue.addr, value);
    return value;
}

static struct LValue codegen_member_path(struct codegen *ctx, struct HirValue addr, struct FieldDecl **paths,
                                         size_t num_paths)
{
    struct BitFieldInfo *bitfield = nullptr;
    for (size_t i = 0; i < num_paths; i++) {
        struct FieldDecl *path = paths[i];

        auto ptr_ty = container_of(addr.type, struct HirPointerType, type);
        addr = hir_emit_get_member(&ctx->builder, addr, path->index);

        if (i == num_paths - 1) {
            bitfield = hir_type_bitfield(ctx->module, ptr_ty->pointee, path->index);
            break;
        }

        struct Type *canon = type_canonical(path->type->base);
        assert(IsRecordType(canon));
    }

    return lvalue_new(addr, bitfield);
}

struct LValue codegen_member(struct codegen *ctx, struct ValueDecl *decl, struct HirValue ptr)
{
    if (decl->kind == FieldDecl) {
        auto field = container_of(decl, struct FieldDecl, decl);
        return codegen_member_path(ctx, ptr, &field, 1);
    }

    assert(decl->kind == IndirectFieldDecl);
    auto field = container_of(decl, struct IndirectFieldDecl, decl);
    return codegen_member_path(ctx, ptr, field->paths, field->num_paths);
}

static struct Expr *expr_lvalue(struct Expr *expr)
{
    expr = expr_unsugar(expr);
    if (expr->kind != ImplicitCastExpr)
        return nullptr;

    auto cast = container_of(expr, struct CastExpr, expr);
    if (cast->opcode != CE_LValueToRValue)
        return nullptr;

    return cast->sub;
}

static struct HirValue *codegen_call_arguments(struct codegen *ctx, struct CallExpr *expr, bool **hasLV)
{
    size_t index = 0;
    size_t count = list_count_nodes(&expr->args);

    *hasLV = arena_bump(&ctx->arena, count * sizeof(bool));
    struct HirValue *args = arena_bump(&ctx->arena, count * sizeof(struct HirValue));

    struct Expr *it;
    list_for_each_entry (it, &expr->args, node) {
        struct Expr *expr = expr_lvalue(it);
        struct HirType *type = codegen_type(ctx, it->type->base);

        struct HirValue value;
        if (expr && hir_type_is_aggregate(type)) {
            value = codegen_lvalue(ctx, expr).addr;
        } else {
            value = codegen_expr(ctx, it);
        }

        if (hir_type_is_aggregate(type))
            value = hir_emit_load(&ctx->builder, value);

        args[index] = value;
        (*hasLV)[index++] = (expr != nullptr);
    }

    return args;
}

struct HirValue codegen_call(struct codegen *ctx, struct CallExpr *expr)
{
    struct Type *canon = type_canonical(expr->callee->type->base);

    struct HirValue callee;
    if (IsFunctionProtoType(canon)) {
        callee = codegen_lvalue(ctx, expr->callee).addr;
    } else {
        callee = codegen_expr(ctx, expr->callee);
    }

    struct FunctionDecl *fn_decl = call_function_definition(expr);

    bool *hasLV;
    struct HirValue *args = codegen_call_arguments(ctx, expr, &hasLV);

    size_t num_args = list_count_nodes(&expr->args);
    struct HirValue result = hir_emit_call(&ctx->builder, callee, args, hasLV, num_args);

    if (fn_decl && fn_decl->is_noreturn)
        hir_emit_unreachable(&ctx->builder);

    return result;
}

static void break_push(struct codegen *ctx, struct break_ctx *brk, enum break_kind kind, struct MirBlock *bb_break)
{
    brk->kind = kind;
    brk->prev = ctx->brk;
    brk->bb_break = bb_break;
    ctx->brk = brk;
}

void loop_push(struct codegen *ctx, struct loop_ctx *loop, struct MirBlock *bb_break, struct MirBlock *bb_continue)
{
    break_push(ctx, &loop->brk, BREAK_LOOP, bb_break);
    loop->bb_continue = bb_continue;
}

void switch_push(struct codegen *ctx, struct switch_ctx *sw, struct MirBlock *bb_break, struct MirBlock *bb_default,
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

void codegen_init(struct codegen *ctx, struct ASTContext *ast, struct HirModule *module)
{
    ctx->brk = nullptr;
    ctx->fn_decl = nullptr;

    ctx->ast = ast;
    ctx->module = module;
    ctx->target = ast->target;

    ctx->types = RB_ROOT;
    ctx->blocks = RB_ROOT;
    ctx->globals = RB_ROOT;
    ctx->strings = RB_ROOT;
    ctx->functions = RB_ROOT;

    hash_init(ctx->values);
    arena_init(&ctx->arena);
    INIT_LIST_HEAD(&ctx->deferred);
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

struct HirType *codegen_get_type(struct codegen *ctx, struct RecordDecl *key)
{
    struct decl_entry *found = decl_get(&ctx->types, &key->decl);
    return found ? found->value : nullptr;
}

void codegen_put_type(struct codegen *ctx, struct RecordDecl *key, struct HirType *type)
{
    struct decl_entry *found = decl_put(ctx, &ctx->types, &key->decl);
    found->value = type;
}

struct MirBlock *codegen_get_block(struct codegen *ctx, struct Decl *key)
{
    struct decl_entry *found = decl_get(&ctx->blocks, key);
    return found ? found->value : nullptr;
}

void codegen_put_block(struct codegen *ctx, struct Decl *key, struct MirBlock *addr)
{
    struct decl_entry *found = decl_put(ctx, &ctx->blocks, key);
    found->value = addr;
}

struct value_entry {
    struct Decl *key;
    struct HirValue value;
    struct hlist_node node;
};

struct HirValue codegen_get_value(struct codegen *ctx, struct Decl *key)
{
    struct value_entry *entry;
    hash_for_each_possible (ctx->values, entry, node, (uintptr_t)key) {
        if (entry->key == key)
            return entry->value;
    }
    return (struct HirValue){};
}

void codegen_put_value(struct codegen *ctx, struct Decl *key, struct HirValue addr)
{
    struct value_entry *entry;
    hash_for_each_possible (ctx->values, entry, node, (uintptr_t)key) {
        if (entry->key == key) {
            entry->value = addr;
            return;
        }
    }

    struct value_entry *new = arena_bump(&ctx->arena, sizeof *new);
    new->key = key;
    new->value = addr;

    hash_add(ctx->values, &new->node, (uintptr_t)key);
}

struct HirGlobal *codegen_get_global(struct codegen *ctx, struct Decl *key)
{
    struct decl_entry *found = decl_get(&ctx->globals, key);
    return found ? found->value : nullptr;
}

void codegen_put_global(struct codegen *ctx, struct Decl *key, struct HirGlobal *addr)
{
    struct decl_entry *found = decl_put(ctx, &ctx->globals, key);
    found->value = addr;
}

struct function_entry {
    const char *name;
    struct HirFunction *function;
    struct rb_node node;
};

static struct function_entry *function_get(struct rb_root *root, const char *name)
{
    struct rb_node *cur = root->rb_node;

    while (cur) {
        auto data = rb_entry(cur, struct function_entry, node);
        int c = strcmp(name, data->name);
        if (c < 0)
            cur = cur->rb_left;
        else if (c > 0)
            cur = cur->rb_right;
        else
            return data;
    }

    return nullptr;
}

static struct function_entry *function_put(struct codegen *ctx, struct rb_root *root, const char *name)
{
    assert(!function_get(root, name));

    struct rb_node **cur = &root->rb_node;
    struct rb_node *parent = nullptr;

    while (*cur) {
        parent = *cur;
        auto data = rb_entry(*cur, struct function_entry, node);
        int c = strcmp(name, data->name);
        if (c < 0)
            cur = &(*cur)->rb_left;
        else if (c > 0)
            cur = &(*cur)->rb_right;
        else
            return data;
    }

    struct function_entry *new = arena_bump(&ctx->arena, sizeof *new);
    new->name = name;
    new->function = nullptr;
    rb_link_node(&new->node, parent, cur);
    rb_insert_color(&new->node, root);
    return new;
}

struct HirFunction *codegen_get_function(struct codegen *ctx, const char *name)
{
    auto found = function_get(&ctx->functions, name);
    return found ? found->function : nullptr;
}

void codegen_put_function(struct codegen *ctx, const char *name, struct HirFunction *function)
{
    auto found = function_put(ctx, &ctx->functions, name);
    found->function = function;
}

void codegen_del_deferred(struct codegen *ctx, struct FunctionDecl *decl)
{
    struct FunctionEmit *it;
    list_for_each_entry (it, &ctx->deferred, node) {
        if (it->decl == decl) {
            list_del(&it->node);
            return;
        }
    }
}

void codegen_put_deferred(struct codegen *ctx, struct FunctionDecl *decl)
{
    struct FunctionEmit *it;
    list_for_each_entry (it, &ctx->deferred, node) {
        if (it->decl == decl)
            return;
    }

    struct FunctionEmit *new = arena_bump(&ctx->arena, sizeof *new);
    new->decl = decl;
    list_add_tail(&new->node, &ctx->deferred);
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
