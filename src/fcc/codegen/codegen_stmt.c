#include "codegen_stmt.h"
#include "codegen_expr.h"
#include "codegen_type.h"

#include <assert.h>

enum const_bool {
    CONST_BOOL_NONE,
    CONST_BOOL_TRUE,
    CONST_BOOL_FALSE,
};

static enum const_bool expr_const_bool(struct codegen *ctx, struct Expr *expr)
{
    struct APValue *value = EvalExpr(ctx->ast, expr);
    if (IsAPInvalid(value) || IsAPLValue(value))
        return CONST_BOOL_NONE;

    if (IsAPInt(value)) {
        auto ival = container_of(value, struct APInt, base);
        return mps_sign(ival->value) != 0 ? CONST_BOOL_TRUE : CONST_BOOL_FALSE;
    }

    if (IsAPFloat(value)) {
        auto fval = container_of(value, struct APFloat, base);
        return fval->value != 0 ? CONST_BOOL_TRUE : CONST_BOOL_FALSE;
    }

    return CONST_BOOL_NONE;
}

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
    enum const_bool cond = expr_const_bool(ctx, stmt->cond);
    if (cond == CONST_BOOL_TRUE) {
        codegen_stmt(ctx, stmt->then_stmt);
        return;
    }

    if (cond == CONST_BOOL_FALSE) {
        if (stmt->else_stmt) {
            codegen_stmt(ctx, stmt->else_stmt);
        }
        return;
    }

    struct MirBlock *bb_then = hir_block_new(&ctx->builder);
    struct MirBlock *bb_else = stmt->else_stmt ? hir_block_new(&ctx->builder) : nullptr;
    struct MirBlock *bb_next = hir_block_new(&ctx->builder);
    codegen_branch_expr(ctx, stmt->cond, bb_then, bb_else ? bb_else : bb_next);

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
    bool is_const_true = (expr_const_bool(ctx, stmt->cond) == CONST_BOOL_TRUE);

    struct MirBlock *bb_cond = !is_const_true ? hir_block_new(&ctx->builder) : nullptr;
    struct MirBlock *bb_body = hir_block_new(&ctx->builder);
    struct MirBlock *bb_next = hir_block_new(&ctx->builder);
    struct MirBlock *bb_cont = !is_const_true ? bb_cond : bb_body;

    struct loop_ctx loop;
    loop_push(ctx, &loop, bb_next, bb_cont);

    if (is_const_true) {
        hir_emit_br(&ctx->builder, bb_body);
    } else {
        hir_emit_br(&ctx->builder, bb_cond);
        hir_builder_append(&ctx->builder, bb_cond);
        struct HirValue cond = codegen_expr_to_bool(ctx, stmt->cond);
        hir_emit_brif(&ctx->builder, cond, bb_body, bb_next);
    }

    hir_builder_append(&ctx->builder, bb_body);
    codegen_stmt(ctx, stmt->body);
    hir_emit_br(&ctx->builder, bb_cont);

    hir_builder_append(&ctx->builder, bb_next);
    break_pop(ctx);
}

static void codegen_do(struct codegen *ctx, struct DoStmt *stmt)
{
    bool is_const_false = (expr_const_bool(ctx, stmt->cond) == CONST_BOOL_FALSE);

    struct MirBlock *bb_body = hir_block_new(&ctx->builder);
    struct MirBlock *bb_cond = !is_const_false ? hir_block_new(&ctx->builder) : nullptr;
    struct MirBlock *bb_next = hir_block_new(&ctx->builder);
    struct MirBlock *bb_cont = !is_const_false ? bb_cond : bb_next;

    struct loop_ctx loop;
    loop_push(ctx, &loop, bb_next, bb_cont);

    hir_emit_br(&ctx->builder, bb_body);
    hir_builder_append(&ctx->builder, bb_body);
    codegen_stmt(ctx, stmt->body);

    if (is_const_false) {
        hir_emit_br(&ctx->builder, bb_next);
    } else {
        hir_emit_br(&ctx->builder, bb_cond);
        hir_builder_append(&ctx->builder, bb_cond);
        struct HirValue cond = codegen_expr_to_bool(ctx, stmt->cond);
        hir_emit_brif(&ctx->builder, cond, bb_body, bb_next);
    }

    hir_builder_append(&ctx->builder, bb_next);
    break_pop(ctx);
}

static void codegen_for(struct codegen *ctx, struct ForStmt *stmt)
{
    codegen_stmt(ctx, stmt->init);

    struct MirBlock *bb_cond = stmt->cond ? hir_block_new(&ctx->builder) : nullptr;
    struct MirBlock *bb_body = hir_block_new(&ctx->builder);
    struct MirBlock *bb_iter = stmt->iter ? hir_block_new(&ctx->builder) : nullptr;
    struct MirBlock *bb_next = hir_block_new(&ctx->builder);

    struct MirBlock *bb_loop = bb_cond ? bb_cond : bb_body;
    struct MirBlock *bb_cont = bb_iter ? bb_iter : bb_loop;

    struct loop_ctx loop;
    loop_push(ctx, &loop, bb_next, bb_cont);

    if (bb_cond == nullptr) {
        hir_emit_br(&ctx->builder, bb_body);
    } else {
        hir_emit_br(&ctx->builder, bb_cond);
        hir_builder_append(&ctx->builder, bb_cond);
        struct HirValue cond = codegen_expr_to_bool(ctx, stmt->cond);
        hir_emit_brif(&ctx->builder, cond, bb_body, bb_next);
    }

    hir_builder_append(&ctx->builder, bb_body);
    codegen_stmt(ctx, stmt->body);
    hir_emit_br(&ctx->builder, bb_cont);

    if (bb_iter != nullptr) {
        hir_builder_append(&ctx->builder, bb_iter);
        codegen_ignored_expr(ctx, stmt->iter);
        hir_emit_br(&ctx->builder, bb_loop);
    }

    hir_builder_append(&ctx->builder, bb_next);
    break_pop(ctx);
}

static void codegen_switch(struct codegen *ctx, struct SwitchStmt *stmt)
{
    struct MirBlock *bb_next = hir_block_new(&ctx->builder);
    struct MirBlock *bb_default = stmt->has_default ? hir_block_new(&ctx->builder) : bb_next;

    struct HirValue cond = codegen_expr(ctx, stmt->cond);
    struct MirInst *inst = hir_emit_switch(&ctx->builder, cond, bb_default);
    auto sw_inst = container_of(inst, struct SwitchInst, inst);

    struct switch_ctx sw_ctx;
    switch_push(ctx, &sw_ctx, bb_next, bb_default, sw_inst);

    codegen_stmt(ctx, stmt->body);
    break_pop(ctx);

    hir_emit_br(&ctx->builder, bb_next);
    hir_builder_append(&ctx->builder, bb_next);
}

static void codegen_var_init(struct codegen *ctx, struct VarDecl *var, struct HirValue dst)
{
    if (!var->expr)
        return;

    struct QualType *canon = type_canonical(ctx->ast, var->type);
    if (var->is_constexpr) {
        struct HirValue init = codegen_constexpr(ctx, var->expr);
        hir_emit_store(&ctx->builder, dst, init);
        return;
    }

    if (IsAggregateType(canon->base)) {
        size_t size = type_sizeof(ctx->ast, canon->base);
        struct APValue *value = EvalExpr(ctx->ast, var->expr);

        if (IsAPZero(value)) {
            struct HirValue value = hir_emit_iconst(ctx->module, hir_type_i8(), mpi(0));
            struct HirValue len = hir_emit_iconst(ctx->module, hir_type_i64(), mpi(size));
            hir_emit_memset(&ctx->builder, dst, value, len);
            return;
        }

        if (IsAPConst(value)) {
            struct HirType *type = codegen_type(ctx, canon->base);
            struct HirValue init = codegen_constexpr(ctx, var->expr);

            const char *sym = fcc_aprintf(&ctx->arena, "__const.%S.%S", ctx->fn_decl->symbol, var->symbol);
            struct HirGlobal *global = hir_module_global(ctx->module, sym, type, init, MIR_LINKAGE_LOCAL, true, false);

            struct HirValue src = hir_emit_global(ctx->module, global, 0);
            struct HirValue len = hir_emit_iconst(ctx->module, hir_type_i64(), mpi(size));
            hir_emit_memcpy(&ctx->builder, dst, src, len);
            return;
        }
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

        auto var = list_entry(it, struct VarDecl, decl);
        struct HirType *type = codegen_type(ctx, var->type->base);

        if (var->is_static) {
            const char *sym = fcc_aprintf(&ctx->arena, "%S.%S", ctx->fn_decl->symbol, var->symbol);

            struct HirValue init;
            if (!var->expr) {
                init = hir_emit_zero(ctx->module, type);
            } else {
                init = codegen_constexpr(ctx, var->expr);
            }

            struct HirGlobal *global = hir_module_global(ctx->module, sym, type, init, MIR_LINKAGE_LOCAL, false, false);
            codegen_put_global(ctx, it, global);
            continue;
        }

        struct QualType *canon = type_canonical(ctx->ast, var->type);
        if (IsVariableArrayType(canon->base)) {
            report_fatal_error(ctx->ast->report, "variable length array used");
        }

        struct HirValue alloca;
        if (var->is_nrvo) {
            alloca = ctx->builder.function->result;
        } else {
            alloca = hir_emit_alloca(&ctx->builder, type);
        }

        codegen_put_value(ctx, it, alloca);
        codegen_var_init(ctx, var, alloca);
    }
}

static inline void codegen_return_stmt(struct codegen *ctx, struct ReturnStmt *stmt)
{
    struct Expr *result = stmt->result;
    if (result == nullptr) {
        hir_emit_return(&ctx->builder, (struct HirValue){});
        return;
    }

    struct QualType *canon = type_canonical(ctx->ast, result->type);
    if (!IsAggregateType(canon->base)) {
        struct HirValue value = codegen_expr(ctx, result);
        hir_emit_return(&ctx->builder, value);
        return;
    }

    if (!stmt->nrvo || !stmt->nrvo->is_nrvo)
        codegen_store_expr(ctx, result, ctx->builder.function->result);

    hir_emit_br(&ctx->builder, ctx->builder.function->bb_return);
}

void codegen_stmt(struct codegen *ctx, struct Stmt *base)
{
    switch (base->kind) {
    case NullStmt:
        break;

    case AttributedStmt: {
        auto stmt = container_of(base, struct AttributedStmt, stmt);
        codegen_stmt(ctx, stmt->Sub);
        break;
    }

    case IfStmt: {
        auto stmt = container_of(base, struct IfStmt, stmt);
        codegen_if(ctx, stmt);
        break;
    }

    case WhileStmt: {
        auto stmt = container_of(base, struct WhileStmt, stmt);
        codegen_while(ctx, stmt);
        break;
    }

    case DoStmt: {
        auto stmt = container_of(base, struct DoStmt, stmt);
        codegen_do(ctx, stmt);
        break;
    }

    case ForStmt: {
        auto stmt = container_of(base, struct ForStmt, stmt);
        codegen_for(ctx, stmt);
        break;
    }

    case SwitchStmt: {
        auto stmt = container_of(base, struct SwitchStmt, stmt);
        codegen_switch(ctx, stmt);
        break;
    }

    case DeclStmt: {
        auto stmt = container_of(base, struct DeclStmt, stmt);
        codegen_decl_stmt(ctx, stmt);
        break;
    }

    case CompoundStmt: {
        auto stmt = container_of(base, struct CompoundStmt, stmt);
        struct Stmt *item;
        list_for_each_entry (item, &stmt->stmts, node) {
            codegen_stmt(ctx, item);
        }
        break;
    }

    case ReturnStmt: {
        auto stmt = container_of(base, struct ReturnStmt, stmt);
        codegen_return_stmt(ctx, stmt);
        break;
    }

    case ExprStmt: {
        auto stmt = container_of(base, struct ExprStmt, stmt);
        codegen_ignored_expr(ctx, stmt->expr);
        break;
    }

    case ContinueStmt: {
        struct loop_ctx *loop = find_loop(ctx);
        assert(loop && "'continue' statement not in loop statement");
        hir_emit_br(&ctx->builder, loop->bb_continue);
        break;
    }

    case BreakStmt:
        assert(ctx->brk && "'break' statement not in loop or switch statement");
        hir_emit_br(&ctx->builder, ctx->brk->bb_break);
        break;

    case LabelStmt: {
        auto stmt = container_of(base, struct LabelStmt, stmt);
        struct LabelDecl *label = stmt->decl;

        struct MirBlock *bb_label = codegen_get_block(ctx, &label->decl);
        if (!bb_label) {
            bb_label = hir_block_new(&ctx->builder);
            codegen_put_block(ctx, &label->decl, bb_label);
        }

        hir_emit_br(&ctx->builder, bb_label);
        hir_builder_append(&ctx->builder, bb_label);
        codegen_stmt(ctx, stmt->Sub);
        break;
    }

    case GotoStmt: {
        auto stmt = container_of(base, struct GotoStmt, stmt);
        struct LabelDecl *label = stmt->target_decl;

        struct MirBlock *bb_label = codegen_get_block(ctx, &label->decl);
        if (!bb_label) {
            bb_label = hir_block_new(&ctx->builder);
            codegen_put_block(ctx, &label->decl, bb_label);
        }

        hir_emit_br(&ctx->builder, bb_label);
        break;
    }

    case CaseStmt: {
        auto stmt = container_of(base, struct CaseStmt, stmt);

        struct switch_ctx *sw = find_switch(ctx);
        assert(sw && "'case' statement not in switch statement");

        struct CaseStmt *entry = stmt;
        while (entry->Sub->kind == CaseStmt) {
            entry = container_of(entry->Sub, struct CaseStmt, stmt);
        }

        if (sw->entry != entry) {
            sw->entry = entry;
            sw->bb_case = hir_block_new(&ctx->builder);
        }

        struct mps value = stmt->Cond_v->value;
        hir_switch_add_case(&ctx->builder, sw->inst, value.base, sw->bb_case);

        if (entry == stmt) {
            hir_emit_br(&ctx->builder, sw->bb_case);
            hir_builder_append(&ctx->builder, sw->bb_case);
        }

        codegen_stmt(ctx, stmt->Sub);
        break;
    }

    case DefaultStmt: {
        auto stmt = container_of(base, struct DefaultStmt, stmt);

        struct switch_ctx *sw = find_switch(ctx);
        assert(sw && "'default' statement not in switch statement");

        hir_emit_br(&ctx->builder, sw->bb_default);
        hir_builder_append(&ctx->builder, sw->bb_default);
        codegen_stmt(ctx, stmt->Sub);
        break;
    }
    }
}
