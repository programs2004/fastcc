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
        return fval->val != 0 ? CONST_BOOL_TRUE : CONST_BOOL_FALSE;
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

    struct MirBlock *bb_then = codegen_block_new(ctx);
    struct MirBlock *bb_else = stmt->else_stmt ? codegen_block_new(ctx) : nullptr;
    struct MirBlock *bb_next = codegen_block_new(ctx);
    codegen_branch_expr(ctx, stmt->cond, bb_then, bb_else ? bb_else : bb_next, nullptr, nullptr);

    codegen_block(ctx, bb_then);
    codegen_stmt(ctx, stmt->then_stmt);
    codegen_branch(ctx, bb_next);

    if (stmt->else_stmt) {
        codegen_block(ctx, bb_else);
        codegen_stmt(ctx, stmt->else_stmt);
    }

    codegen_block(ctx, bb_next);
}

static void codegen_while(struct codegen *ctx, struct WhileStmt *stmt)
{
    bool is_const_true = (expr_const_bool(ctx, stmt->cond) == CONST_BOOL_TRUE);

    struct MirBlock *bb_cond = !is_const_true ? codegen_block_new(ctx) : nullptr;
    struct MirBlock *bb_body = codegen_block_new(ctx);
    struct MirBlock *bb_next = codegen_block_new(ctx);
    struct MirBlock *bb_cont = !is_const_true ? bb_cond : bb_body;

    struct loop_ctx loop;
    loop_push(ctx, &loop, bb_next, bb_cont);

    if (!is_const_true) {
        codegen_block(ctx, bb_cond);
        struct MirValue *cond = codegen_expr_to_bool(ctx, stmt->cond);
        mir_emit_brif(&ctx->builder, cond, bb_body, bb_next, nullptr, nullptr);
    }

    codegen_block(ctx, bb_body);
    codegen_stmt(ctx, stmt->body);
    codegen_branch(ctx, bb_cont);

    codegen_block(ctx, bb_next);
    break_pop(ctx);
}

static void codegen_do(struct codegen *ctx, struct DoStmt *stmt)
{
    bool is_const_false = (expr_const_bool(ctx, stmt->cond) == CONST_BOOL_FALSE);

    struct MirBlock *bb_body = codegen_block_new(ctx);
    struct MirBlock *bb_cond = !is_const_false ? codegen_block_new(ctx) : nullptr;
    struct MirBlock *bb_next = codegen_block_new(ctx);
    struct MirBlock *bb_cont = !is_const_false ? bb_cond : bb_next;

    struct loop_ctx loop;
    loop_push(ctx, &loop, bb_next, bb_cont);

    codegen_block(ctx, bb_body);
    codegen_stmt(ctx, stmt->body);

    if (!is_const_false) {
        codegen_block(ctx, bb_cond);
        struct MirValue *cond = codegen_expr_to_bool(ctx, stmt->cond);
        mir_emit_brif(&ctx->builder, cond, bb_body, bb_next, nullptr, nullptr);
    }

    codegen_block(ctx, bb_next);
    break_pop(ctx);
}

static void codegen_for(struct codegen *ctx, struct ForStmt *stmt)
{
    codegen_stmt(ctx, stmt->init);

    struct MirBlock *bb_cond = stmt->cond ? codegen_block_new(ctx) : nullptr;
    struct MirBlock *bb_body = codegen_block_new(ctx);
    struct MirBlock *bb_iter = stmt->iter ? codegen_block_new(ctx) : nullptr;
    struct MirBlock *bb_next = codegen_block_new(ctx);

    struct MirBlock *bb_loop = bb_cond ? bb_cond : bb_body;
    struct MirBlock *bb_cont = bb_iter ? bb_iter : bb_loop;

    struct loop_ctx loop;
    loop_push(ctx, &loop, bb_next, bb_cont);

    if (bb_cond != nullptr) {
        codegen_block(ctx, bb_cond);
        struct MirValue *cond = codegen_expr_to_bool(ctx, stmt->cond);
        mir_emit_brif(&ctx->builder, cond, bb_body, bb_next, nullptr, nullptr);
    }

    codegen_block(ctx, bb_body);
    codegen_stmt(ctx, stmt->body);
    codegen_branch(ctx, bb_cont);

    if (bb_iter != nullptr) {
        codegen_block(ctx, bb_iter);
        codegen_expr(ctx, stmt->iter);
        codegen_branch(ctx, bb_loop);
    }

    codegen_block(ctx, bb_next);
    break_pop(ctx);
}

static void codegen_switch(struct codegen *ctx, struct SwitchStmt *stmt)
{
    struct MirBlock *bb_next = codegen_block_new(ctx);
    struct MirBlock *bb_default = stmt->has_default ? codegen_block_new(ctx) : bb_next;

    struct MirValue *cond = codegen_expr(ctx, stmt->cond);
    struct MirInst *inst = mir_emit_switch(&ctx->builder, cond, bb_default, nullptr);
    auto sw_inst = container_of(inst, struct SwitchInst, inst);

    struct switch_ctx sw_ctx;
    switch_push(ctx, &sw_ctx, bb_next, bb_default, sw_inst);

    codegen_stmt(ctx, stmt->body);
    break_pop(ctx);

    codegen_block(ctx, bb_next);
}

static void codegen_var_init(struct codegen *ctx, struct VarDecl *var, struct MirValue *dst)
{
    if (!var->expr)
        return;

    struct QualType *canon = type_canonical(ctx->ast, var->type);
    if (var->is_constexpr) {
        struct MirValue *init = codegen_constexpr(ctx, var->expr);
        codegen_store(ctx, canon->base, dst, init);
        return;
    }

    if (IsAggregateType(canon->base)) {
        size_t size = type_sizeof(ctx->ast, canon->base);
        struct APValue *value = EvalExpr(ctx->ast, var->expr);

        if (IsAPZero(value)) {
            size_t align = decl_alignof(ctx->ast, &var->vdecl);
            struct MirValue *value = mir_value_iconst(ctx->module, mir_type_i8(), mpi(0));
            struct MirValue *len = mir_value_iconst(ctx->module, mir_type_i64(), mpi(size));
            mir_emit_memset(&ctx->builder, dst, value, len, align);
            return;
        }

        if (IsAPConst(value)) {
            struct MirType *type = codegen_memory_type(ctx, canon->base);
            struct MirValue *init = codegen_constexpr(ctx, var->expr);

            const char *sym = fcc_aprintf(&ctx->arena, "__const.%S.%S", ctx->fn_decl->symbol, var->symbol);
            struct MirGlobal *global = mir_module_global(ctx->module, sym, type, init, IR_LINKAGE_LOCAL, true, false);

            struct MirValue *src = mir_value_global(ctx->module, global);
            struct MirValue *len = mir_value_iconst(ctx->module, mir_type_i64(), mpi(size));
            mir_emit_memcpy(&ctx->builder, dst, src, len, type_alignof(ctx->ast, canon->base));
            return;
        }
    }

    codegen_store_expr(ctx, var->type->base, var->expr, dst);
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
        struct MirType *type = codegen_memory_type(ctx, var->type->base);

        if (var->is_static) {
            const char *sym = fcc_aprintf(&ctx->arena, "%S.%S", ctx->fn_decl->symbol, var->symbol);

            struct MirValue *init;
            if (!var->expr) {
                init = mir_value_zero(ctx->module, type);
            } else {
                init = codegen_constexpr(ctx, var->expr);
            }

            struct MirGlobal *global = mir_module_global(ctx->module, sym, type, init, IR_LINKAGE_LOCAL, false, false);
            codegen_put_global(ctx, it, global);
            continue;
        }

        struct QualType *canon = type_canonical(ctx->ast, var->type);
        if (IsVariableArrayType(canon->base)) {
            report_fatal_error(ctx->ast->report, "variable length array used");
        }

        struct MirValue *alloca;
        if (var->is_nrvo) {
            alloca = ctx->fn_return;
        } else {
            alloca = mir_emit_alloca(&ctx->builder, type, decl_alignof(ctx->ast, &var->vdecl));
        }

        codegen_put_value(ctx, it, alloca);
        codegen_var_init(ctx, var, alloca);
    }
}

static inline void codegen_return_stmt(struct codegen *ctx, struct ReturnStmt *stmt)
{
    struct Expr *result = stmt->result;
    if (result == nullptr) {
        codegen_branch(ctx, ctx->fn_return_block);
        return;
    }

    if (ctx->fn_return != nullptr) {
        struct QualType *canon = type_canonical(ctx->ast, result->type);
        if (!stmt->nrvo || !stmt->nrvo->is_nrvo) {
            if (IsBoolType(canon->base)) {
                struct MirValue *value = codegen_expr(ctx, result);
                mir_emit_store(&ctx->builder, ctx->fn_return, value, 0, type_alignof(ctx->ast, canon->base));
            } else {
                codegen_store_expr(ctx, canon->base, result, ctx->fn_return);
            }
        }

        codegen_branch(ctx, ctx->fn_return_block);
        return;
    }

    struct MirValue *value = codegen_expr(ctx, result);
    mir_emit_return(&ctx->builder, value);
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
        codegen_expr(ctx, stmt->expr);
        break;
    }

    case ContinueStmt: {
        struct loop_ctx *loop = find_loop(ctx);
        assert(loop && "'continue' statement not in loop statement");
        codegen_branch(ctx, loop->bb_continue);
        break;
    }

    case BreakStmt:
        assert(ctx->brk && "'break' statement not in loop or switch statement");
        codegen_branch(ctx, ctx->brk->bb_break);
        break;

    case LabelStmt: {
        auto stmt = container_of(base, struct LabelStmt, stmt);
        struct LabelDecl *label = stmt->decl;

        struct MirBlock *bb_label = codegen_get_block(ctx, &label->decl);
        if (!bb_label) {
            bb_label = codegen_block_new(ctx);
            codegen_put_block(ctx, &label->decl, bb_label);
        }

        codegen_block(ctx, bb_label);
        codegen_stmt(ctx, stmt->Sub);
        break;
    }

    case GotoStmt: {
        auto stmt = container_of(base, struct GotoStmt, stmt);
        struct LabelDecl *label = stmt->target_decl;

        struct MirBlock *bb_label = codegen_get_block(ctx, &label->decl);
        if (!bb_label) {
            bb_label = codegen_block_new(ctx);
            codegen_put_block(ctx, &label->decl, bb_label);
        }

        codegen_branch(ctx, bb_label);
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
            sw->bb_case = codegen_block_new(ctx);
        }

        struct mps value = stmt->Cond_v->value;
        mir_switch_add_case(&ctx->builder, sw->inst, value.base, sw->bb_case, nullptr);

        if (entry == stmt) {
            codegen_block(ctx, sw->bb_case);
        }

        codegen_stmt(ctx, stmt->Sub);
        break;
    }

    case DefaultStmt: {
        auto stmt = container_of(base, struct DefaultStmt, stmt);

        struct switch_ctx *sw = find_switch(ctx);
        assert(sw && "'default' statement not in switch statement");

        codegen_block(ctx, sw->bb_default);
        codegen_stmt(ctx, stmt->Sub);
        break;
    }
    }
}
