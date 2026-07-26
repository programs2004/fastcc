#include "codegen.h"
#include "codegen_decl.h"
#include "codegen_expr.h"
#include "codegen_type.h"

#include "align.h"

#include <assert.h>

void value_slot_init(struct AggValueSlot *slot, struct HirValue addr)
{
    slot->addr = addr;
    slot->zeroed = false;
}

void codegen_zero_init(struct codegen *ctx, struct AggValueSlot *dst)
{
    if (dst->zeroed)
        return;

    auto ptr_ty = container_of(dst->addr.type, struct HirPointerType, type);
    struct HirType *type = ptr_ty->pointee;

    if (type_array(type) || type_record(type)) {
        size_t size = ALIGN((type->size + 7) / 8, type->alignment);
        struct HirValue value = hir_value_iconst(ctx->module, hir_type_i8(), mpi(0));
        struct HirValue len = hir_value_iconst(ctx->module, hir_type_i64(), mpi(size));
        hir_emit_memset(&ctx->builder, dst->addr, value, len);
    } else {
        struct HirValue zero = hir_value_zero(ctx->module, type);
        codegen_store(ctx, dst->addr, zero);
    }

    dst->zeroed = true;
}

struct HirValue codegen_load(struct codegen *ctx, struct HirValue addr)
{
    auto ptr_ty = container_of(addr.type, struct HirPointerType, type);
    struct HirType *type = ptr_ty->pointee;

    if (type_array(type) || type_record(type))
        return addr;

    return hir_emit_load(&ctx->builder, addr);
}

void codegen_store(struct codegen *ctx, struct HirValue dst, struct HirValue value)
{
    auto ptr_ty = container_of(dst.type, struct HirPointerType, type);
    struct HirType *type = ptr_ty->pointee;

    if (type_array(type) || type_record(type)) {
        size_t size = ALIGN((type->size + 7) / 8, type->alignment);
        if (size > 0) {
            struct HirValue len = hir_value_iconst(ctx->module, hir_type_i64(), mpi(size));
            hir_emit_memcpy(&ctx->builder, dst, value, len);
        }

        return;
    }

    hir_emit_store(&ctx->builder, dst, value);
}

static struct HirValue codegen_member_path(struct codegen *ctx, struct HirValue ptr, struct FieldDecl **paths,
                                           size_t num_paths)
{
    for (size_t i = 0; i < num_paths; i++) {
        struct FieldDecl *path = paths[i];
        auto ptr_ty = container_of(ptr.type, struct HirPointerType, type);
        auto record_ty = container_of(ptr_ty->pointee, struct HirRecordType, type);

        if (!record_ty->IsUnion) {
            ptr = hir_emit_get_member(&ctx->builder, ptr, path->index);
        } else {
            struct HirType *field = codegen_type(ctx, path->type->base);
            ptr = hir_emit_bitcast(&ctx->builder, ptr, hir_type_pointer(ctx->module, field));
        }

        if (i + 1 == num_paths)
            break;

        assert(IsRecordType(path->type->base));
    }

    return ptr;
}

struct HirValue codegen_member(struct codegen *ctx, struct ValueDecl *decl, struct HirValue ptr)
{
    if (decl->kind == FieldDecl) {
        auto field = container_of(decl, struct FieldDecl, decl);
        return codegen_member_path(ctx, ptr, &field, 1);
    }

    assert(decl->kind == IndirectFieldDecl);
    auto field = container_of(decl, struct IndirectFieldDecl, decl);
    return codegen_member_path(ctx, ptr, field->paths, field->num_paths);
}

static inline bool expr_lvalue(struct Expr *expr)
{
    expr = expr_unsugar(expr);
    if (expr->kind != ImplicitCastExpr)
        return false;

    auto cast = container_of(expr, struct CastExpr, expr);
    return cast->cast_kind == CE_LValueToRValue;
}

static struct HirValue *codegen_call_arguments(struct codegen *ctx, struct CallExpr *expr, bool **lvalue)
{
    size_t index = 0;
    size_t count = list_count_nodes(&expr->args);

    *lvalue = arena_bump(&ctx->arena, count * sizeof(bool));
    struct HirValue *args = arena_bump(&ctx->arena, count * sizeof(*args));

    struct Expr *it;
    list_for_each_entry (it, &expr->args, node) {
        bool is_lvalue = expr_lvalue(it);
        struct HirType *type = codegen_type(ctx, it->type->base);

        struct HirValue value;
        if (!is_lvalue && type_aggregate(type)) {
            value = hir_emit_alloca(&ctx->builder, type);
            codegen_store_expr(ctx, it, value);
        } else {
            value = codegen_expr(ctx, it);
        }

        value.type = type;
        args[index] = value;
        (*lvalue)[index++] = is_lvalue;
    }

    return args;
}

static struct HirValue codegen_call_internal(struct codegen *ctx, struct CallExpr *expr, struct HirValue dst)
{
    struct FunctionDecl *fn_decl = call_function_definition(expr);
    bool noreturn = fn_decl && fn_decl->is_noreturn;

    bool *lvalue;
    struct HirValue callee = codegen_expr(ctx, expr->callee);
    struct HirValue *args = codegen_call_arguments(ctx, expr, &lvalue);

    size_t num_args = list_count_nodes(&expr->args);
    struct HirValue result = hir_emit_call(&ctx->builder, callee, args, lvalue, num_args, dst);

    if (noreturn)
        hir_emit_unreachable(&ctx->builder);

    return result;
}

struct HirValue codegen_call(struct codegen *ctx, struct CallExpr *expr)
{
    struct QualType *canon = type_canonical(ctx->ast, expr->type);

    struct HirValue dst = {};
    if (IsAggregateType(canon->base)) {
        dst = hir_emit_alloca(&ctx->builder, codegen_type(ctx, expr->type->base));
    }

    return codegen_call_internal(ctx, expr, dst);
}

void codegen_call_aggregate(struct codegen *ctx, struct CallExpr *expr, struct HirValue dst)
{
    codegen_call_internal(ctx, expr, dst);
}

static void break_push(struct codegen *ctx, struct break_ctx *brk, enum break_kind kind, struct HirBlock *bb_break)
{
    brk->kind = kind;
    brk->prev = ctx->brk;
    brk->bb_break = bb_break;
    ctx->brk = brk;
}

void loop_push(struct codegen *ctx, struct loop_ctx *loop, struct HirBlock *bb_break, struct HirBlock *bb_continue)
{
    break_push(ctx, &loop->brk, BREAK_LOOP, bb_break);
    loop->bb_continue = bb_continue;
}

void switch_push(struct codegen *ctx, struct switch_ctx *sw, struct HirBlock *bb_break, struct HirBlock *bb_default,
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

struct HirBlock *codegen_block_new(struct codegen *ctx)
{
    return hir_block_new(&ctx->builder, nullptr, 0);
}

void codegen_block(struct codegen *ctx, struct HirBlock *block)
{
    struct HirBuilder *builder = &ctx->builder;
    hir_emit_br(builder, block, nullptr);

    if (list_empty(&builder->function->function->blocks) || !list_empty(&block->block->preds)) {
        hir_builder_append(builder, block);
    }
}

void codegen_branch(struct codegen *ctx, struct HirBlock *block)
{
    hir_emit_br(&ctx->builder, block, nullptr);
}

void codegen_branch_with(struct codegen *ctx, struct HirBlock *block, struct HirValue args[])
{
    hir_emit_br(&ctx->builder, block, args);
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

struct HirBlock *codegen_get_block(struct codegen *ctx, struct Decl *key)
{
    struct decl_entry *found = decl_get(&ctx->blocks, key);
    return found ? found->value : nullptr;
}

void codegen_put_block(struct codegen *ctx, struct Decl *key, struct HirBlock *addr)
{
    struct decl_entry *found = decl_put(ctx, &ctx->blocks, key);
    found->value = addr;
}

struct HirValue codegen_get_value(struct codegen *ctx, struct Decl *key)
{
    struct decl_entry *found = decl_get(&ctx->values, key);
    return found ? *(struct HirValue *)found->value : (struct HirValue){};
}

void codegen_put_value(struct codegen *ctx, struct Decl *key, struct HirValue addr)
{
    struct decl_entry *found = decl_put(ctx, &ctx->values, key);
    struct HirValue *stored = arena_bump(&ctx->arena, sizeof *stored);
    *stored = addr;
    found->value = stored;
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

struct HirFunction *codegen_get_function(struct codegen *ctx, struct Decl *key)
{
    struct decl_entry *found = decl_get(&ctx->functions, key);
    return found ? found->value : nullptr;
}

void codegen_put_function(struct codegen *ctx, struct Decl *key, struct HirFunction *addr)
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
