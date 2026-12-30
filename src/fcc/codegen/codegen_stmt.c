#include "codegen_stmt.h"

#include "codegen_expr.h"
#include "codegen_type.h"

#include <assert.h>

static struct loop_ctx *find_loop(struct codegen *ctx)
{
    struct break_ctx *it;
    for (it = ctx->brk; it; it = it->prev) {
        if (it->kind == BREAK_LOOP) {
            return container_of(it, struct loop_ctx, brk);
        }
    }

    return nullptr;
}

static struct switch_ctx *find_switch(struct codegen *ctx)
{
    struct break_ctx *it;
    for (it = ctx->brk; it; it = it->prev) {
        if (it->kind == BREAK_SWITCH) {
            return container_of(it, struct switch_ctx, brk);
        }
    }

    return nullptr;
}

static void codegen_if(struct codegen *ctx, struct IfStmt *stmt)
{
    bool cond;
    if (expr_evaluate_bool(ctx->ast, stmt->cond, &cond)) {
        if (cond) {
            codegen_stmt(ctx, stmt->then_stmt);
        } else if (stmt->else_stmt) {
            codegen_stmt(ctx, stmt->else_stmt);
        }
        return;
    }

    struct HirBlock *bb_then = hir_block_new(&ctx->builder);
    struct HirBlock *bb_next = hir_block_new(&ctx->builder);
    struct HirBlock *bb_else = stmt->else_stmt ? hir_block_new(&ctx->builder) : bb_next;
    codegen_branch_expr(ctx, stmt->cond, bb_then, bb_else);

    hir_builder_append(&ctx->builder, bb_then);
    codegen_stmt(ctx, stmt->then_stmt);
    hir_emit_br(&ctx->builder, bb_next);

    if (stmt->else_stmt) {
        hir_builder_append(&ctx->builder, bb_else);
        codegen_stmt(ctx, stmt->else_stmt);
        hir_emit_br(&ctx->builder, bb_next);
    }

    hir_builder_append(&ctx->builder, bb_next);
}

static void codegen_while(struct codegen *ctx, struct WhileStmt *stmt)
{
    bool cond;
    bool is_const_true = expr_evaluate_bool(ctx->ast, stmt->cond, &cond) && cond;

    struct HirBlock *bb_body = hir_block_new(&ctx->builder);
    struct HirBlock *bb_next = hir_block_new(&ctx->builder);
    struct HirBlock *bb_cond = !is_const_true ? hir_block_new(&ctx->builder) : bb_body;

    struct loop_ctx loop;
    loop_push(ctx, &loop, bb_next, bb_cond);
    hir_emit_br(&ctx->builder, bb_cond);

    if (!is_const_true) {
        hir_builder_append(&ctx->builder, bb_cond);
        struct HirValue *cond = codegen_expr_to_bool(ctx, stmt->cond);
        hir_emit_brif(&ctx->builder, cond, bb_body, bb_next);
    }

    hir_builder_append(&ctx->builder, bb_body);
    codegen_stmt(ctx, stmt->body);
    hir_emit_br(&ctx->builder, bb_cond);

    hir_builder_append(&ctx->builder, bb_next);
    break_pop(ctx);
}

static void codegen_do(struct codegen *ctx, struct DoStmt *stmt)
{
    bool cond;
    bool is_const_false = expr_evaluate_bool(ctx->ast, stmt->cond, &cond) && !cond;

    struct HirBlock *bb_body = hir_block_new(&ctx->builder);
    struct HirBlock *bb_next = hir_block_new(&ctx->builder);
    struct HirBlock *bb_cond = !is_const_false ? hir_block_new(&ctx->builder) : bb_next;

    struct loop_ctx loop;
    loop_push(ctx, &loop, bb_next, bb_cond);

    hir_emit_br(&ctx->builder, bb_body);
    hir_builder_append(&ctx->builder, bb_body);
    codegen_stmt(ctx, stmt->body);
    hir_emit_br(&ctx->builder, bb_cond);

    if (!is_const_false) {
        hir_builder_append(&ctx->builder, bb_cond);
        struct HirValue *cond = codegen_expr_to_bool(ctx, stmt->cond);
        hir_emit_brif(&ctx->builder, cond, bb_body, bb_next);
    }

    hir_builder_append(&ctx->builder, bb_next);
    break_pop(ctx);
}

static void codegen_for(struct codegen *ctx, struct ForStmt *stmt)
{
    codegen_stmt(ctx, stmt->init);

    struct HirBlock *bb_body = hir_block_new(&ctx->builder);
    struct HirBlock *bb_next = hir_block_new(&ctx->builder);
    struct HirBlock *bb_cond = stmt->cond ? hir_block_new(&ctx->builder) : bb_body;
    struct HirBlock *bb_iter = stmt->iter ? hir_block_new(&ctx->builder) : bb_cond;

    struct loop_ctx loop;
    loop_push(ctx, &loop, bb_next, bb_iter);
    hir_emit_br(&ctx->builder, bb_cond);

    if (stmt->cond) {
        hir_builder_append(&ctx->builder, bb_cond);
        struct HirValue *cond = codegen_expr_to_bool(ctx, stmt->cond);
        hir_emit_brif(&ctx->builder, cond, bb_body, bb_next);
    }

    hir_builder_append(&ctx->builder, bb_body);
    codegen_stmt(ctx, stmt->body);
    hir_emit_br(&ctx->builder, bb_iter);

    if (stmt->iter) {
        hir_builder_append(&ctx->builder, bb_iter);
        codegen_ignored_expr(ctx, stmt->iter);
        hir_emit_br(&ctx->builder, bb_cond);
    }

    hir_builder_append(&ctx->builder, bb_next);
    break_pop(ctx);
}

static void codegen_switch(struct codegen *ctx, struct SwitchStmt *stmt)
{
    struct HirBlock *bb_next = hir_block_new(&ctx->builder);
    struct HirBlock *bb_default = stmt->has_default ? hir_block_new(&ctx->builder) : bb_next;

    struct HirValue *cond = codegen_expr(ctx, stmt->cond);
    struct HirInst *inst = hir_emit_switch(&ctx->builder, cond, bb_default);
    auto sw_inst = container_of(inst, struct HirSwitchInst, inst);

    struct switch_ctx sw_ctx;
    switch_push(ctx, &sw_ctx, bb_next, bb_default, sw_inst);

    codegen_stmt(ctx, stmt->body);
    break_pop(ctx);

    hir_emit_br(&ctx->builder, bb_next);
    hir_builder_append(&ctx->builder, bb_next);
}

static void codegen_var_init(struct codegen *ctx, struct VarDecl *var, struct HirValue *dst)
{
    if (!var->expr)
        return;

    struct Type *canon = type_canonical(var->type->base);
    if ((var->is_constexpr || IsPODType(ctx->ast, canon)) && IsAggregateType(canon)) {
        u64 size = type_sizeof(ctx->ast, canon);
        struct ExprConstant *constant = expr_evaluate(ctx->ast, var->expr);

        if (IsZeroConstant(constant)) {
            codegen_zero_init(ctx, lvalue_new(dst, nullptr));
            return;
        }

        if (IsCompileTimeConstant(constant) && size < expr_nonzero(ctx->ast, var->expr) * 4) {
            struct HirType *type = codegen_type(ctx, canon);
            struct HirValue *init = codegen_constexpr(ctx, var->expr);

            const char *sym = fcc_aprintf(&ctx->arena, "__const.%s.%s", ctx->function->symbol, var->symbol);
            struct HirGlobal *global = hir_module_global(ctx->module, sym, type, init, HIR_LINKAGE_LOCAL, true, false);

            struct HirValue *src = hir_emit_global(ctx->module, global, 0);
            struct HirValue *len = hir_emit_integer(ctx->module, hir_type_i64(), u64_to_mpi(size));
            hir_emit_memcpy(&ctx->builder, dst, src, len);
            return;
        }
    } else if (var->is_constexpr) {
        struct HirValue *init = codegen_constexpr(ctx, var->expr);
        codegen_store_scalar(ctx, dst, init);
        return;
    }

    codegen_store_expr(ctx, var->expr, dst);
}

static void codegen_decl_stmt(struct codegen *ctx, struct DeclStmt *stmt)
{
    struct DeclGroup *group = stmt->decls;
    if (!group)
        return;

    struct Decl *it;
    list_for_each_entry (it, &group->decls, node) {
        if (it->kind != VarDecl)
            continue;

        auto var = container_of(it, struct VarDecl, decl);
        struct HirType *type = codegen_type(ctx, var->type->base);

        if (var->is_static) {
            const char *sym = fcc_aprintf(&ctx->arena, "%s.%s", ctx->function->symbol, var->symbol);

            struct HirValue *init = nullptr;
            if (var->expr)
                init = codegen_constexpr(ctx, var->expr);

            struct HirGlobal *global = hir_module_global(ctx->module, sym, type, init, HIR_LINKAGE_LOCAL, false, false);
            codegen_put_global(ctx, it, global);
            continue;
        }

        struct HirValue *alloca;
        if (var->is_nrvo) {
            alloca = hir_function_result(&ctx->builder);
        } else {
            alloca = hir_emit_alloca(&ctx->builder, type);
        }

        codegen_put_value(ctx, it, alloca);
        codegen_var_init(ctx, var, alloca);
    }
}

static void codegen_return_stmt(struct codegen *ctx, struct ReturnStmt *stmt)
{
    struct Expr *result = stmt->result;
    if (result == nullptr) {
        hir_emit_return(&ctx->builder, nullptr);
        return;
    }

    struct Type *canon = type_canonical(result->type->base);
    if (!IsAggregateType(canon)) {
        struct HirValue *value = codegen_expr(ctx, result);
        hir_emit_return(&ctx->builder, value);
        return;
    }

    struct HirValue *addr = hir_function_result(&ctx->builder);
    if (!stmt->nrvo || !stmt->nrvo->is_nrvo)
        codegen_store_expr(ctx, result, addr);

    struct HirValue *value = hir_emit_load(&ctx->builder, addr);
    hir_emit_return(&ctx->builder, value);
}

static struct HirBlock *codegen_label(struct codegen *ctx, struct LabelDecl *label)
{
    struct HirBlock *block = codegen_get_block(ctx, &label->decl);
    if (!block) {
        block = hir_block_new(&ctx->builder);
        codegen_put_block(ctx, &label->decl, block);
    }

    return block;
}

void codegen_stmt(struct codegen *ctx, struct Stmt *stmt)
{
    switch (stmt->kind) {
    case NullStmt:
        break;

    case AttributedStmt: {
        auto derived = container_of(stmt, struct AttributedStmt, stmt);
        codegen_stmt(ctx, derived->Sub);
        break;
    }

    case IfStmt: {
        auto derived = container_of(stmt, struct IfStmt, stmt);
        codegen_if(ctx, derived);
        break;
    }

    case WhileStmt: {
        auto derived = container_of(stmt, struct WhileStmt, stmt);
        codegen_while(ctx, derived);
        break;
    }

    case DoStmt: {
        auto derived = container_of(stmt, struct DoStmt, stmt);
        codegen_do(ctx, derived);
        break;
    }

    case ForStmt: {
        auto derived = container_of(stmt, struct ForStmt, stmt);
        codegen_for(ctx, derived);
        break;
    }

    case SwitchStmt: {
        auto derived = container_of(stmt, struct SwitchStmt, stmt);
        codegen_switch(ctx, derived);
        break;
    }

    case DeclStmt: {
        auto derived = container_of(stmt, struct DeclStmt, stmt);
        codegen_decl_stmt(ctx, derived);
        break;
    }

    case CompoundStmt: {
        auto derived = container_of(stmt, struct CompoundStmt, stmt);

        struct Stmt *it;
        list_for_each_entry (it, &derived->stmts, node) {
            codegen_stmt(ctx, it);
        }

        break;
    }

    case ReturnStmt: {
        auto derived = container_of(stmt, struct ReturnStmt, stmt);
        codegen_return_stmt(ctx, derived);
        break;
    }

    case ExprStmt: {
        auto derived = container_of(stmt, struct ExprStmt, stmt);
        codegen_ignored_expr(ctx, derived->expr);
        break;
    }

    case ContinueStmt: {
        struct loop_ctx *loop = find_loop(ctx);
        hir_emit_br(&ctx->builder, loop->bb_continue);
        break;
    }

    case BreakStmt:
        hir_emit_br(&ctx->builder, ctx->brk->bb_break);
        break;

    case LabelStmt: {
        auto derived = container_of(stmt, struct LabelStmt, stmt);
        struct HirBlock *block = codegen_label(ctx, derived->decl);
        hir_emit_br(&ctx->builder, block);
        hir_builder_append(&ctx->builder, block);
        codegen_stmt(ctx, derived->Sub);
        break;
    }

    case GotoStmt: {
        auto derived = container_of(stmt, struct GotoStmt, stmt);
        struct HirBlock *block = codegen_label(ctx, derived->target_decl);
        hir_emit_br(&ctx->builder, block);
        break;
    }

    case CaseStmt: {
        struct switch_ctx *sw = find_switch(ctx);
        struct HirBlock *block = hir_block_new(&ctx->builder);

        while (stmt->kind == CaseStmt) {
            auto derived = container_of(stmt, struct CaseStmt, stmt);
            hir_switch_add_case(&ctx->builder, sw->inst, derived->constant->value.mpi, block);
            stmt = derived->Sub;
        }

        hir_emit_br(&ctx->builder, block);
        hir_builder_append(&ctx->builder, block);
        codegen_stmt(ctx, stmt);
        break;
    }

    case DefaultStmt: {
        auto derived = container_of(stmt, struct DefaultStmt, stmt);
        struct switch_ctx *sw = find_switch(ctx);
        hir_emit_br(&ctx->builder, sw->else_block);
        hir_builder_append(&ctx->builder, sw->else_block);
        codegen_stmt(ctx, derived->Sub);
        break;
    }
    }
}
