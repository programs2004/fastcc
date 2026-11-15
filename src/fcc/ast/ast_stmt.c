#include "ast_stmt.h"

#include "ast_expr.h"
#include "ast_type.h"

static inline void stmt_init(struct Stmt *stmt, struct SrcLoc Loc, enum StmtClass kind)
{
    stmt->Loc = Loc;
    stmt->kind = kind;
}

struct Stmt *CreateAttributedStmt(struct ASTContext *ctx, struct SrcLoc Loc, struct Stmt *Sub, struct list_head *attrs)
{
    struct AttributedStmt *new = arena_bump(&ctx->arena, sizeof *new);
    stmt_init(&new->stmt, Loc, AttributedStmt);
    new->Sub = Sub;
    list_cut_before(&new->attrs, attrs, attrs);
    return &new->stmt;
}

struct Stmt *CreateBreakStmt(struct ASTContext *ctx, struct JumpContext *scope, struct SrcLoc Loc)
{
    if (!scope->scope_break) {
        report_error(ctx->report, Loc, "'break' statement not in loop or switch statement");
    }

    struct BreakStmt *new = arena_bump(&ctx->arena, sizeof *new);
    stmt_init(&new->stmt, Loc, BreakStmt);
    return &new->stmt;
}

struct Stmt *CreateCompoundStmt(struct ASTContext *ctx, struct SrcLoc Loc, struct list_head *stmts)
{
    struct CompoundStmt *new = arena_bump(&ctx->arena, sizeof *new);
    stmt_init(&new->stmt, Loc, CompoundStmt);
    list_cut_before(&new->stmts, stmts, stmts);
    return &new->stmt;
}

struct Stmt *CreateContinueStmt(struct ASTContext *ctx, struct JumpContext *scope, struct SrcLoc Loc)
{
    if (!scope->scope_continue) {
        report_error(ctx->report, Loc, "'continue' statement not in loop statement");
    }

    struct ContinueStmt *new = arena_bump(&ctx->arena, sizeof *new);
    stmt_init(&new->stmt, Loc, ContinueStmt);
    return &new->stmt;
}

struct Stmt *CreateDeclStmt(struct ASTContext *ctx, struct SrcLoc Loc, struct DeclGroup *decls)
{
    struct DeclStmt *new = arena_bump(&ctx->arena, sizeof *new);
    stmt_init(&new->stmt, Loc, DeclStmt);
    new->decls = decls;
    return &new->stmt;
}

struct Stmt *CreateDoStmt(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *cond, struct Stmt *body)
{
    struct Type *canon = type_canonical(cond->type->base);
    if (!IsErrorType(cond->type->base) && !IsScalarType(canon)) {
        report_error(ctx->report, cond->Loc, "statement requires expression of scalar type ('%T' invalid)", cond->type);
    }

    struct DoStmt *new = arena_bump(&ctx->arena, sizeof *new);
    stmt_init(&new->stmt, Loc, DoStmt);
    new->cond = cond;
    new->body = body;

    return &new->stmt;
}

struct Stmt *CreateExprStmt(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *expr)
{
    IgnoredValueConversions(ctx, &expr);

    struct ExprStmt *new = arena_bump(&ctx->arena, sizeof *new);
    stmt_init(&new->stmt, Loc, ExprStmt);
    new->expr = expr;
    return &new->stmt;
}

struct Stmt *CreateForStmt(struct ASTContext *ctx, struct SrcLoc Loc, struct Stmt *Init, struct Expr *Cond,
                           struct Expr *Iter, struct Stmt *body)
{
    if (Cond) {
        struct Type *canon = type_canonical(Cond->type->base);
        if (!IsErrorType(Cond->type->base) && !IsScalarType(canon)) {
            report_error(ctx->report, Cond->Loc, "statement requires expression of scalar type ('%T' invalid)",
                         Cond->type);
        }
    }

    if (Iter)
        IgnoredValueConversions(ctx, &Iter);

    struct ForStmt *new = arena_bump(&ctx->arena, sizeof *new);
    stmt_init(&new->stmt, Loc, ForStmt);
    new->init = Init;
    new->cond = Cond;
    new->iter = Iter;
    new->body = body;

    return &new->stmt;
}

struct Stmt *CreateGotoStmt(struct ASTContext *ctx, struct SrcLoc Loc, struct LabelDecl *label)
{
    struct GotoStmt *new = arena_bump(&ctx->arena, sizeof *new);
    stmt_init(&new->stmt, Loc, GotoStmt);
    new->target_decl = label;
    return &new->stmt;
}

struct Stmt *CreateIfStmt(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *cond, struct Stmt *Then,
                          struct Stmt *Else)
{
    struct Type *canon = type_canonical(cond->type->base);
    if (!IsErrorType(cond->type->base) && !IsScalarType(canon)) {
        report_error(ctx->report, cond->Loc, "statement requires expression of scalar type ('%T' invalid)", cond->type);
    }

    struct IfStmt *new = arena_bump(&ctx->arena, sizeof *new);
    stmt_init(&new->stmt, Loc, IfStmt);
    new->cond = cond;
    new->then_stmt = Then;
    new->else_stmt = Else;

    return &new->stmt;
}

struct Stmt *CreateLabelStmt(struct ASTContext *ctx, struct SrcLoc Loc, struct LabelDecl *label, struct Stmt *Sub)
{
    struct LabelStmt *new = arena_bump(&ctx->arena, sizeof *new);
    stmt_init(&new->stmt, Loc, LabelStmt);
    new->decl = label;
    new->Sub = Sub;
    return &new->stmt;
}

struct Stmt *CreateNullStmt(struct ASTContext *ctx, struct SrcLoc Loc)
{
    struct NullStmt *new = arena_bump(&ctx->arena, sizeof *new);
    stmt_init(&new->stmt, Loc, NullStmt);
    return &new->stmt;
}

static struct VarDecl *return_nrvo_candidate(struct ASTContext *ctx, struct Expr *result)
{
    if (!result)
        return nullptr;

    struct Expr *expr = expr_unsugar(result);
    if (expr->kind != DeclRefExpr)
        return nullptr;

    auto ref = container_of(expr, struct DeclRefExpr, expr);
    if (ref->decl->kind != VarDecl)
        return nullptr;

    auto decl = container_of(ref->decl, struct VarDecl, vdecl);
    if (!IsLocalStorage(&decl->vdecl))
        return nullptr;

    struct QualType *type = type_desugar(ctx, decl->type);
    if ((type->quals & TQ_VOLATILE) || !IsRecordType(type->base))
        return nullptr;

    return decl;
}

struct Stmt *CreateReturnStmt(struct ASTContext *ctx, struct FunctionDecl *decl, struct SrcLoc Loc, struct Expr *result)
{
    struct ReturnStmt *new = arena_bump(&ctx->arena, sizeof *new);
    stmt_init(&new->stmt, Loc, ReturnStmt);

    new->nrvo = nullptr;
    new->result = result;
    new->nrvo = return_nrvo_candidate(ctx, result);

    struct Type *function = type_canonical(decl->type->base);
    auto prototype = container_of(function, struct FunctionProtoType, type);

    struct QualType *return_ty = prototype->return_ty;
    struct Type *canon = type_canonical(return_ty->base);

    if (IsVoidType(canon)) {
        if (new->result == nullptr)
            return &new->stmt;

        FunctionArrayLValueConversion(ctx, &new->result);

        if (IsVoidType(new->result->type->base)) {
            report_warning(ctx->report, Loc, "void function '%S' should not return void expression", decl->symbol);
        } else {
            report_error(ctx->report, Loc, "void function '%S' should not return a value", decl->symbol);
            return &new->stmt;
        }
    } else {
        if (new->result == nullptr) {
            report_error(ctx->report, Loc, "non-void function '%S' should return a value", decl->symbol);
            return &new->stmt;
        }

        FunctionArrayLValueConversion(ctx, &new->result);
        struct Type *result_ty = type_canonical(new->result->type->base);

        if (!IsAssignmentCompatible(ctx, new->result, return_ty->base)) {
            if (IsPointerType(canon) && IsIntegralType(result_ty)) {
                report_error(
                    ctx->report, Loc,
                    "incompatible integer to pointer conversion returning '%T' from a function with result type '%T'",
                    result->type, return_ty);
                return &new->stmt;
            }

            if (IsIntegralType(canon) && IsPointerType(result_ty)) {
                report_error(
                    ctx->report, Loc,
                    "incompatible pointer to integer conversion returning '%T' from a function with result type '%T'",
                    result->type, return_ty);
                return &new->stmt;
            }

            report_error(ctx->report, Loc, "returning '%T' from a function with incompatible result type '%T'",
                         result->type, return_ty);
            return &new->stmt;
        }
    }

    if (IsExprDiscardsQualifiers(ctx, return_ty->base, new->result->type->base)) {
        report_warning(ctx->report, Loc, "returning '%T' from a function with result type '%T' discards qualifiers",
                       new->result->type, return_ty);
    }

    TryImplicitConversion(ctx, &new->result, return_ty);
    return &new->stmt;
}

void InitSwitchContext(struct SwitchContext *ctx, struct ASTContext *ast, struct QualType *ty_cond)
{
    ctx->cond = UsualUnaryConversions(ast, ty_cond);
    ctx->has_default = false;
    INIT_LIST_HEAD(&ctx->cases);
}

struct Stmt *CreateSwitchStmt(struct ASTContext *ctx, struct SwitchContext *scope, struct SrcLoc Loc, struct Expr *cond,
                              struct Stmt *body)
{
    if (!IsErrorType(cond->type->base)) {
        struct Type *canon = type_canonical(cond->type->base);
        if (IsIntegralType(canon)) {
            TryImplicitConversion(ctx, &cond, scope->cond);
        } else {
            report_error(ctx->report, cond->Loc, "statement requires expression of integer type ('%T' invalid)",
                         cond->type);
        }
    }

    struct SwitchStmt *new = arena_bump(&ctx->arena, sizeof *new);
    stmt_init(&new->stmt, Loc, SwitchStmt);
    new->cond = cond;
    new->body = body;
    new->has_default = scope->has_default;

    return &new->stmt;
}

static inline struct CaseStmt *switch_lookup(struct SwitchContext *scope, struct IntegerConstant *cond)
{
    struct CaseStmt *it;
    list_for_each_entry (it, &scope->cases, sw_node) {
        if (!it->constant)
            continue;

        if (integer_constant_equals(it->constant, cond))
            return it;
    }

    return nullptr;
}

struct Stmt *CreateCaseStmt(struct ASTContext *ctx, struct SwitchContext *scope, struct SrcLoc Loc, struct Expr *LHS,
                            struct Stmt *Sub)
{
    struct CaseStmt *new = arena_bump(&ctx->arena, sizeof *new);
    stmt_init(&new->stmt, Loc, CaseStmt);

    new->Sub = Sub;
    new->Cond = LHS;
    new->constant = nullptr;

    if (scope == nullptr) {
        report_error(ctx->report, Loc, "'case' statement not in switch statement");
    } else if (!IsErrorType(LHS->type->base)) {
        struct Type *canon = type_canonical(LHS->type->base);
        if (!IsIntegralType(canon)) {
            report_error(ctx->report, Loc, "integer constant expression must have integer type, not '%T'", LHS->type);
        } else {
            TryImplicitConversion(ctx, &LHS, scope->cond);

            new->Cond = LHS;
            new->constant = expr_evaluate_integer(ctx, new->Cond);

            if (new->constant && switch_lookup(scope, new->constant)) {
                struct mps value = new->constant->value;
                report_error(ctx->report, Loc, "duplicate case value '%I'", value);
            }
        }

        list_add_tail(&new->sw_node, &scope->cases);
    }

    return &new->stmt;
}

struct Stmt *CreateDefaultStmt(struct ASTContext *ctx, struct SwitchContext *scope, struct SrcLoc Loc, struct Stmt *Sub)
{
    struct DefaultStmt *new = arena_bump(&ctx->arena, sizeof *new);
    stmt_init(&new->stmt, Loc, DefaultStmt);
    new->Sub = Sub;

    if (scope == nullptr) {
        report_error(ctx->report, Loc, "'default' statement not in switch statement");
    } else if (scope->has_default) {
        report_error(ctx->report, Loc, "multiple default labels in one switch");
    } else {
        scope->has_default = true;
    }

    return &new->stmt;
}

struct Stmt *CreateWhileStmt(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *cond, struct Stmt *body)
{
    struct Type *canon = type_canonical(cond->type->base);
    if (!IsErrorType(cond->type->base) && !IsScalarType(canon)) {
        report_error(ctx->report, cond->Loc, "statement requires expression of scalar type ('%T' invalid)", cond->type);
    }

    struct WhileStmt *new = arena_bump(&ctx->arena, sizeof *new);
    stmt_init(&new->stmt, Loc, WhileStmt);
    new->cond = cond;
    new->body = body;

    return &new->stmt;
}
