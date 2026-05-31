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
    struct APValue *value = expr_evaluate(ctx->ast, expr);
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

static inline struct ir_block *codegen_ensure_block(struct codegen *ctx, struct ir_block *block)
{
    return block ? block : ir_block_new(ctx->builder, 0, nullptr);
}

static void codegen_if(struct codegen *ctx, struct IfStmt *stmt, struct ir_block *block)
{
    enum const_bool cond = expr_const_bool(ctx, stmt->cond);
    if (cond == CONST_BOOL_TRUE) {
        codegen_stmt_to(ctx, stmt->then_stmt, block);
        return;
    }

    if (cond == CONST_BOOL_FALSE) {
        if (stmt->else_stmt) {
            codegen_stmt_to(ctx, stmt->else_stmt, block);
        }
        return;
    }

    struct ir_block *bb_then = ir_block_new(ctx->builder, 0, nullptr);
    struct ir_block *bb_else = stmt->else_stmt ? ir_block_new(ctx->builder, 0, nullptr) : nullptr;
    struct ir_block *bb_next = codegen_ensure_block(ctx, block);
    codegen_branch_expr(ctx, stmt->cond, bb_then, bb_else ? bb_else : bb_next, nullptr, nullptr);

    ir_block_append(ctx->builder, bb_then);
    codegen_stmt(ctx, stmt->then_stmt);
    ir_br(ctx->builder, bb_next, nullptr);

    if (stmt->else_stmt) {
        ir_block_append(ctx->builder, bb_else);
        codegen_stmt(ctx, stmt->else_stmt);
        ir_br(ctx->builder, bb_next, nullptr);
    }

    ir_block_append(ctx->builder, bb_next);
}

static void codegen_while(struct codegen *ctx, struct WhileStmt *stmt, struct ir_block *block)
{
    bool is_const_true = (expr_const_bool(ctx, stmt->cond) == CONST_BOOL_TRUE);

    struct ir_block *bb_cond = !is_const_true ? ir_block_new(ctx->builder, 0, nullptr) : nullptr;
    struct ir_block *bb_body = ir_block_new(ctx->builder, 0, nullptr);
    struct ir_block *bb_next = codegen_ensure_block(ctx, block);

    struct ir_block *bb_cont = !is_const_true ? bb_cond : bb_body;
    ir_br(ctx->builder, bb_cont, nullptr);

    struct loop_ctx loop;
    loop_push(ctx, &loop, bb_next, bb_cont);

    if (!is_const_true) {
        ir_block_append(ctx->builder, bb_cond);
        struct ir_value *cond = codegen_expr_to_bool(ctx, stmt->cond);
        ir_brif(ctx->builder, cond, bb_body, bb_next, nullptr, nullptr);
    }

    ir_block_append(ctx->builder, bb_body);
    codegen_stmt(ctx, stmt->body);
    ir_br(ctx->builder, bb_cont, nullptr);

    ir_block_append(ctx->builder, bb_next);
    break_pop(ctx);
}

static void codegen_do(struct codegen *ctx, struct DoStmt *stmt, struct ir_block *block)
{
    bool is_const_false = (expr_const_bool(ctx, stmt->cond) == CONST_BOOL_FALSE);

    struct ir_block *bb_body = ir_block_new(ctx->builder, 0, nullptr);
    struct ir_block *bb_cond = !is_const_false ? ir_block_new(ctx->builder, 0, nullptr) : nullptr;
    struct ir_block *bb_next = codegen_ensure_block(ctx, block);

    struct ir_block *bb_cont = !is_const_false ? bb_cond : bb_next;
    ir_br(ctx->builder, bb_body, nullptr);

    struct loop_ctx loop;
    loop_push(ctx, &loop, bb_next, bb_cont);

    ir_block_append(ctx->builder, bb_body);
    codegen_stmt(ctx, stmt->body);
    ir_br(ctx->builder, bb_cont, nullptr);

    if (!is_const_false) {
        ir_block_append(ctx->builder, bb_cond);
        struct ir_value *cond = codegen_expr_to_bool(ctx, stmt->cond);
        ir_brif(ctx->builder, cond, bb_body, bb_next, nullptr, nullptr);
    }

    ir_block_append(ctx->builder, bb_next);
    break_pop(ctx);
}

static void codegen_for(struct codegen *ctx, struct ForStmt *stmt, struct ir_block *block)
{
    codegen_stmt(ctx, stmt->init);

    struct ir_block *bb_cond = stmt->cond ? ir_block_new(ctx->builder, 0, nullptr) : nullptr;
    struct ir_block *bb_body = ir_block_new(ctx->builder, 0, nullptr);
    struct ir_block *bb_iter = stmt->iter ? ir_block_new(ctx->builder, 0, nullptr) : nullptr;
    struct ir_block *bb_next = codegen_ensure_block(ctx, block);

    struct ir_block *bb_loop = bb_cond ? bb_cond : bb_body;
    struct ir_block *bb_cont = bb_iter ? bb_iter : bb_loop;
    ir_br(ctx->builder, bb_loop, nullptr);

    struct loop_ctx loop;
    loop_push(ctx, &loop, bb_next, bb_cont);

    if (bb_cond != nullptr) {
        ir_block_append(ctx->builder, bb_cond);
        struct ir_value *cond = codegen_expr_to_bool(ctx, stmt->cond);
        ir_brif(ctx->builder, cond, bb_body, bb_next, nullptr, nullptr);
    }

    ir_block_append(ctx->builder, bb_body);
    codegen_stmt(ctx, stmt->body);
    ir_br(ctx->builder, bb_cont, nullptr);

    if (bb_iter != nullptr) {
        ir_block_append(ctx->builder, bb_iter);
        codegen_expr(ctx, stmt->iter);
        ir_br(ctx->builder, bb_loop, nullptr);
    }

    ir_block_append(ctx->builder, bb_next);
    break_pop(ctx);
}

static inline struct CaseStmt *switch_case_entry(struct CaseStmt *stmt)
{
    while (stmt->Sub->kind == CaseStmt) {
        stmt = container_of(stmt->Sub, struct CaseStmt, stmt);
    }

    return stmt;
}

static void codegen_switch(struct codegen *ctx, struct SwitchStmt *stmt, struct ir_block *fallthrough)
{
    struct SwitchContext *scope = stmt->scope;
    size_t num_cases = list_count_nodes(&scope->cases);

    struct mpi *values = arena_bump(&ctx->arena, num_cases * sizeof(struct mpi));
    struct ir_block **blocks = arena_bump(&ctx->arena, num_cases * sizeof(struct ir_block *));

    size_t i = 0;
    struct ir_block *block = nullptr;
    struct CaseStmt *entry = nullptr;

    struct CaseStmt *it;
    list_for_each_entry (it, &scope->cases, sw_node) {
        struct CaseStmt *next_entry = switch_case_entry(it);
        if (next_entry != entry) {
            entry = next_entry;
            block = ir_block_new(ctx->builder, 0, nullptr);
        }

        blocks[i] = block;
        values[i++] = it->Cond_v->value.base;
    }

    struct ir_block *bb_next = codegen_ensure_block(ctx, fallthrough);
    struct ir_block *bb_default = scope->exist_default ? ir_block_new(ctx->builder, 0, nullptr) : bb_next;

    struct ir_value *cond = codegen_expr(ctx, stmt->cond);
    ir_br_table(ctx->builder, cond, bb_default, num_cases, values, blocks);

    struct switch_ctx sw_ctx;
    switch_push(ctx, &sw_ctx, bb_next, bb_default, blocks);

    codegen_stmt_to(ctx, stmt->body, bb_next);
    break_pop(ctx);

    ir_br(ctx->builder, bb_next, nullptr);
    ir_block_append(ctx->builder, bb_next);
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
        if (var->is_static) {
            static int num_static;
            const char *sym = fcc_aprintf(&ctx->arena, ".static.%S.%d", var->symbol, num_static++);

            struct ir_const *init;
            if (!var->expr) {
                init = codegen_global_zero(ctx, var->type);
            } else {
                init = codegen_global_expr(ctx, var->expr);
            }

            struct ir_type *type = codegen_memory_type(ctx, var->type);
            struct ir_global *global = ir_module_global(ctx->module, sym, type, init, IR_LINKAGE_LOCAL, false);

            codegen_put_global(ctx, it, global);
            continue;
        }

        struct QualType *canon = type_canonical(ctx->ast, var->type);
        if (IsVariableArrayType(canon)) {
            report_fatal_error(ctx->ast->report, "variable length array used");
        }

        struct ir_value *alloca;
        if (var->is_nrvo) {
            alloca = ctx->fn_return;
        } else {
            alloca = ir_alloca(ctx->builder, codegen_memory_type(ctx, var->type), decl_alignof(ctx->ast, &var->vdecl));
        }

        codegen_put_value(ctx, it, alloca);

        if (var->expr) {
            if (var->is_constexpr) {
                struct ir_value *init = codegen_constexpr_as(ctx, var->value, var->type);
                codegen_store(ctx, var->type, alloca, init);
            } else {
                codegen_store_expr(ctx, var->type, var->expr, alloca);
            }
        }
    }
}

static inline void codegen_return_stmt(struct codegen *ctx, struct ReturnStmt *stmt)
{
    struct Expr *result = stmt->result;
    if (result == nullptr) {
        if (ctx->fn_return_block) {
            ir_br(ctx->builder, ctx->fn_return_block, nullptr);
        } else {
            ir_return(ctx->builder, nullptr);
        }

        return;
    }

    if (ctx->fn_return != nullptr) {
        struct QualType *canon = type_canonical(ctx->ast, result->type);
        if (!stmt->nrvo || !stmt->nrvo->is_nrvo) {
            if (IsBoolType(canon)) {
                struct ir_value *value = codegen_expr(ctx, result);
                ir_store(ctx->builder, ir_type_i1(ctx->module), ctx->fn_return, value, 0,
                         type_alignof(ctx->ast, canon));
            } else {
                codegen_store_expr(ctx, canon, result, ctx->fn_return);
            }
        }

        if (ctx->fn_return_block) {
            ir_br(ctx->builder, ctx->fn_return_block, nullptr);
        } else {
            codegen_return(ctx, canon, ctx->fn_return);
        }

        return;
    }

    struct ir_value *value = codegen_expr(ctx, result);
    ir_return(ctx->builder, value);
}

void codegen_stmt(struct codegen *ctx, struct Stmt *stmt)
{
    codegen_stmt_to(ctx, stmt, nullptr);
}

void codegen_stmt_to(struct codegen *ctx, struct Stmt *base, struct ir_block *block)
{
    switch (base->kind) {
    case NullStmt:
        break;

    case AttributedStmt: {
        auto stmt = container_of(base, struct AttributedStmt, stmt);
        codegen_stmt_to(ctx, stmt->Sub, block);
        break;
    }

    case IfStmt: {
        auto stmt = container_of(base, struct IfStmt, stmt);
        codegen_if(ctx, stmt, block);
        break;
    }

    case WhileStmt: {
        auto stmt = container_of(base, struct WhileStmt, stmt);
        codegen_while(ctx, stmt, block);
        break;
    }

    case DoStmt: {
        auto stmt = container_of(base, struct DoStmt, stmt);
        codegen_do(ctx, stmt, block);
        break;
    }

    case ForStmt: {
        auto stmt = container_of(base, struct ForStmt, stmt);
        codegen_for(ctx, stmt, block);
        break;
    }

    case SwitchStmt: {
        auto stmt = container_of(base, struct SwitchStmt, stmt);
        codegen_switch(ctx, stmt, block);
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
            if (!list_is_last(&item->node, &stmt->stmts)) {
                codegen_stmt(ctx, item);
            } else {
                codegen_stmt_to(ctx, item, block);
            }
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
        ir_br(ctx->builder, loop->bb_continue, nullptr);
        break;
    }

    case BreakStmt:
        assert(ctx->brk && "'break' statement not in loop or switch statement");
        ir_br(ctx->builder, ctx->brk->bb_break, nullptr);
        break;

    case LabelStmt: {
        auto stmt = container_of(base, struct LabelStmt, stmt);
        struct LabelDecl *label = stmt->decl;

        struct ir_block *bb_label = codegen_get_block(ctx, &label->decl);
        if (!bb_label) {
            bb_label = ir_block_new(ctx->builder, 0, nullptr);
            codegen_put_block(ctx, &label->decl, bb_label);
        }

        ir_br(ctx->builder, bb_label, nullptr);

        ir_block_append(ctx->builder, bb_label);
        codegen_stmt_to(ctx, stmt->Sub, block);
        break;
    }

    case GotoStmt: {
        auto stmt = container_of(base, struct GotoStmt, stmt);
        struct LabelDecl *label = stmt->target_decl;

        struct ir_block *bb_label = codegen_get_block(ctx, &label->decl);
        if (!bb_label) {
            bb_label = ir_block_new(ctx->builder, 0, nullptr);
            codegen_put_block(ctx, &label->decl, bb_label);
        }

        ir_br(ctx->builder, bb_label, nullptr);
        break;
    }

    case CaseStmt: {
        auto stmt = container_of(base, struct CaseStmt, stmt);

        struct switch_ctx *sw = find_switch(ctx);
        assert(sw && "'case' statement not in switch statement");

        struct ir_block *bb_case = sw->bb_cases[sw->bb_offset++];
        if (switch_case_entry(stmt) == stmt) {
            ir_br(ctx->builder, bb_case, nullptr);
            ir_block_append(ctx->builder, bb_case);
        }

        codegen_stmt_to(ctx, stmt->Sub, block);
        break;
    }

    case DefaultStmt: {
        auto stmt = container_of(base, struct DefaultStmt, stmt);

        struct switch_ctx *sw = find_switch(ctx);
        assert(sw && "'default' statement not in switch statement");

        ir_br(ctx->builder, sw->bb_default, nullptr);
        ir_block_append(ctx->builder, sw->bb_default);

        codegen_stmt_to(ctx, stmt->Sub, block);
        break;
    }
    }
}
