#include "parser_stmt.h"

#include "parser_decl.h"
#include "parser_expr.h"

static struct Stmt *parse_stmt_body(struct parser *ctx, bool in_break, bool in_continue)
{
    parser_push(ctx);

    struct Scope *scope = ctx->fn_scope.scope;
    scope->jump.scope_break = in_break || scope->jump.scope_break;
    scope->jump.scope_continue = in_continue || scope->jump.scope_continue;

    struct Stmt *stmt = parse_stmt(ctx);
    parser_pop(ctx);

    return stmt;
}

static struct Stmt *parse_switch_body(struct parser *ctx, struct SwitchContext *swctx)
{
    parser_push(ctx);

    struct Scope *scope = ctx->fn_scope.scope;
    scope->swctx = swctx;
    scope->jump.scope_break = true;

    struct Stmt *stmt = parse_stmt(ctx);
    parser_pop(ctx);

    return stmt;
}

static struct Stmt *parse_stmt_impl(struct parser *ctx, enum StmtContext stmt_ctx)
{
    LIST_HEAD(attrs);

    parse_attribute_specifiers_opt(ctx, &attrs);

    if (stmt_ctx & StmtCtx_AllowDecl) {
        if (lexer_is(ctx->lexer, StaticAssertToken))
            return parse_decl_stmt(ctx, &attrs);

        if (!list_empty(&attrs) && lexer_is(ctx->lexer, SemicolonToken))
            return parse_decl_stmt(ctx, &attrs);

        if (is_declspec(ctx))
            return parse_decl_stmt(ctx, &attrs);
    }

    struct token tt = ctx->lexer->current;
    if (!list_empty(&attrs)) {
        struct Stmt *sub = parse_stmt_impl(ctx, stmt_ctx);
        return CreateAttributedStmt(ctx->ast, tt.Loc, sub, &attrs);
    }

    switch (tt.kind) {
    case SemicolonToken:
        return parse_null_stmt(ctx);

    case CaseToken:
        return parse_case_stmt(ctx, stmt_ctx);

    case DefaultToken:
        return parse_default_stmt(ctx, stmt_ctx);

    case LeftBraceToken:
        return parse_compound_stmt(ctx);

    case IfToken:
        return parse_if_stmt(ctx);

    case SwitchToken:
        return parse_switch_stmt(ctx);

    case WhileToken:
        return parse_while_stmt(ctx);

    case DoToken:
        return parse_do_stmt(ctx);

    case ForToken:
        return parse_for_stmt(ctx);

    case GotoToken:
        return parse_goto_stmt(ctx);

    case BreakToken:
        return parse_break_stmt(ctx);

    case ContinueToken:
        return parse_continue_stmt(ctx);

    case ReturnToken:
        return parse_return_stmt(ctx);

    case IdentToken:
        if (lexer_next_is(ctx->lexer, ColonToken))
            return parse_label_stmt(ctx, stmt_ctx);

        return parse_expr_stmt(ctx);

    case RightBraceToken:
        if (stmt_ctx & StmtCtx_EmptyLabel) {
            return CreateNullStmt(ctx->ast, tt.Loc);
        }

        return parse_expr_stmt(ctx);

    default:
        return parse_expr_stmt(ctx);
    }
}

struct Stmt *parse_stmt(struct parser *ctx)
{
    /**
     * statement:
     *     labeled-statement
     *     unlabeled-statement
     *
     * unlabeled-statement:
     *     expression-statement
     *     attribute-specifier-sequence[opt] primary-block
     *     attribute-specifier-sequence[opt] jump-statement
     *
     * primary-block:
     *     compound-statement
     *     selection-statement
     *     iteration-statement
     *
     * secondary-block:
     *     statement
     */

    return parse_stmt_impl(ctx, StmtCtx_None);
}

struct Stmt *parse_label_stmt(struct parser *ctx, enum StmtContext stmt_ctx)
{
    /**
     * label:
     *     attribute-specifier-sequence[opt] identifier :
     *     attribute-specifier-sequence[opt] case constant-expression :
     *     attribute-specifier-sequence[opt] default :
     *
     * labeled-statement:
     *     label statement
     */

    struct token tt = ctx->lexer->current;
    lexer_assert(ctx->lexer, IdentToken);
    lexer_assert(ctx->lexer, ColonToken);

    struct Stmt *stmt = parse_stmt_impl(ctx, stmt_ctx);
    if (stmt_invalid(stmt))
        return nullptr;

    struct Decl *decl = parser_get(ctx, tt.lexeme.data, NS_LABEL_RESOLVED);
    if (decl) {
        auto label = container_of(decl, struct LabelDecl, decl);
        report_error(ctx->report, tt.Loc, "redefinition of label '%S'", tt.lexeme);
        return CreateLabelStmt(ctx->ast, tt.Loc, label, stmt);
    }

    decl = parser_get(ctx, tt.lexeme.data, NS_LABEL_UNRESOLVED);
    if (decl) {
        decl->Loc = tt.Loc;
    } else {
        decl = CreateLabelDecl(ctx->ast, tt.Loc, tt.lexeme.data);
    }

    parser_put(ctx, tt.lexeme.data, decl, NS_LABEL_RESOLVED);
    auto label = container_of(decl, struct LabelDecl, decl);
    return CreateLabelStmt(ctx->ast, tt.Loc, label, stmt);
}

struct Stmt *parse_case_stmt(struct parser *ctx, enum StmtContext stmt_ctx)
{
    /**
     * label:
     *     attribute-specifier-sequence[opt] identifier :
     *     attribute-specifier-sequence[opt] case constant-expression :
     *     attribute-specifier-sequence[opt] default :
     *
     * labeled-statement:
     *     label statement
     */

    struct token tt = ctx->lexer->current;
    lexer_assert(ctx->lexer, CaseToken);

    struct Expr *cond = parse_expr(ctx);
    if (expr_invalid(cond))
        return nullptr;

    if (!lexer_match(ctx->lexer, ColonToken)) {
        lexer_error(ctx->lexer, "expected ':' after 'case'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    struct Stmt *body = parse_stmt_impl(ctx, stmt_ctx);
    if (stmt_invalid(body))
        return nullptr;

    struct Scope *scope = ctx->fn_scope.scope;
    return CreateCaseStmt(ctx->ast, scope->swctx, tt.Loc, cond, body);
}

struct Stmt *parse_default_stmt(struct parser *ctx, enum StmtContext stmt_ctx)
{
    /**
     * label:
     *     attribute-specifier-sequence[opt] identifier :
     *     attribute-specifier-sequence[opt] case constant-expression :
     *     attribute-specifier-sequence[opt] default :
     *
     * labeled-statement:
     *     label statement
     */

    struct token tt = ctx->lexer->current;
    lexer_assert(ctx->lexer, DefaultToken);

    if (!lexer_match(ctx->lexer, ColonToken)) {
        lexer_error(ctx->lexer, "expected ':' after 'default'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    struct Stmt *body = parse_stmt_impl(ctx, stmt_ctx);
    if (stmt_invalid(body))
        return nullptr;

    struct Scope *scope = ctx->fn_scope.scope;
    return CreateDefaultStmt(ctx->ast, scope->swctx, tt.Loc, body);
}

struct Stmt *parse_decl_stmt(struct parser *ctx, struct list_head *attrs)
{
    struct token tt = ctx->lexer->current;
    struct DeclGroup *group = parse_decl_impl(ctx, attrs);
    return CreateDeclStmt(ctx->ast, tt.Loc, group);
}

struct Stmt *parse_compound_stmt(struct parser *ctx)
{
    /**
     * compound-statement:
     *     { block-item-list[opt] }
     *
     * block-item-list:
     *     block-item
     *     block-item-list block-item
     *
     * block-item:
     *     declaration
     *     unlabeled-statement
     *     label
     */

    struct token tt = ctx->lexer->current;
    lexer_assert(ctx->lexer, LeftBraceToken);

    parser_push(ctx);
    LIST_HEAD(stmts);

    while (!lexer_eof(ctx->lexer)) {
        if (lexer_match(ctx->lexer, RightBraceToken))
            break;

        struct Stmt *item = parse_stmt_impl(ctx, StmtCtx_AllowDecl | StmtCtx_EmptyLabel);
        if (!stmt_invalid(item)) {
            list_add_tail(&item->node, &stmts);
        }
    }

    parser_pop(ctx);
    return CreateCompoundStmt(ctx->ast, tt.Loc, &stmts);
}

struct Stmt *parse_null_stmt(struct parser *ctx)
{
    struct token tt = ctx->lexer->current;
    lexer_assert(ctx->lexer, SemicolonToken);
    return CreateNullStmt(ctx->ast, tt.Loc);
}

struct Stmt *parse_expr_stmt(struct parser *ctx)
{
    /**
     * expression-statement:
     *     expression[opt] ;
     *     attribute-specifier-sequence expression ;
     */

    struct token tt = ctx->lexer->current;
    struct Expr *expr = parse_expr(ctx);
    if (expr_invalid(expr))
        return nullptr;

    if (lexer_is(ctx->lexer, RightParenToken) && lexer_next_is(ctx->lexer, SemicolonToken)) {
        lexer_error(ctx->lexer, "extraneous ')' before ';'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    if (lexer_is(ctx->lexer, RightSquareToken) && lexer_next_is(ctx->lexer, SemicolonToken)) {
        lexer_error(ctx->lexer, "extraneous ']' before ';'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    if (!lexer_match(ctx->lexer, SemicolonToken)) {
        lexer_error(ctx->lexer, "expected ';' after expression");
        return nullptr;
    }

    return CreateExprStmt(ctx->ast, tt.Loc, expr);
}

static struct Expr *parse_condition(struct parser *ctx)
{
    struct Expr *cond = parse_expr(ctx);
    if (expr_invalid(cond))
        return nullptr;

    if (!lexer_match(ctx->lexer, RightParenToken)) {
        lexer_error(ctx->lexer, "expected ')'");
        parser_skip(ctx, ConsumeAtSemi);
        return nullptr;
    }

    while (lexer_is(ctx->lexer, RightParenToken)) {
        lexer_error(ctx->lexer, "extraneous ')' after condition, expected a statement");
        lexer_advance(ctx->lexer);
    }

    return cond;
}

struct Stmt *parse_if_stmt(struct parser *ctx)
{
    /**
     * selection-statement:
     *     if ( expression ) secondary-block
     *     if ( expression ) secondary-block else secondary-block
     *     switch ( expression ) secondary-block
     */

    struct token tt = ctx->lexer->current;
    lexer_assert(ctx->lexer, IfToken);

    if (!lexer_match(ctx->lexer, LeftParenToken)) {
        lexer_error(ctx->lexer, "expected '(' after 'if'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    struct Expr *cond = parse_condition(ctx);
    if (expr_invalid(cond))
        return nullptr;

    struct Stmt *then_body = parse_stmt(ctx);
    if (stmt_invalid(then_body))
        return nullptr;

    struct Stmt *else_body = nullptr;
    if (lexer_match(ctx->lexer, ElseToken)) {
        else_body = parse_stmt(ctx);
        if (stmt_invalid(else_body))
            return nullptr;
    }

    return CreateIfStmt(ctx->ast, tt.Loc, cond, then_body, else_body);
}

struct Stmt *parse_switch_stmt(struct parser *ctx)
{
    /**
     * selection-statement:
     *     if ( expression ) secondary-block
     *     if ( expression ) secondary-block else secondary-block
     *     switch ( expression ) secondary-block
     */

    struct token tt = ctx->lexer->current;
    lexer_assert(ctx->lexer, SwitchToken);

    if (!lexer_match(ctx->lexer, LeftParenToken)) {
        lexer_error(ctx->lexer, "expected '(' after 'switch'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    struct Expr *cond = parse_condition(ctx);
    if (expr_invalid(cond))
        return nullptr;

    struct SwitchContext scope;
    InitSwitchContext(&scope, ctx->ast, &cond);

    struct Stmt *body = parse_switch_body(ctx, &scope);
    if (stmt_invalid(body))
        return nullptr;

    return CreateSwitchStmt(ctx->ast, &scope, tt.Loc, cond, body);
}

struct Stmt *parse_while_stmt(struct parser *ctx)
{
    /**
     * iteration-statement:
     *     while ( expression ) secondary-block
     *     do secondary-block while ( expression );
     *     for ( expression[opt] ; expression[opt] ; expression[opt] ) secondary-block
     *     for ( declaration expression[opt] ; expression[opt] ) secondary-block
     */

    struct token tt = ctx->lexer->current;
    lexer_assert(ctx->lexer, WhileToken);

    if (!lexer_match(ctx->lexer, LeftParenToken)) {
        lexer_error(ctx->lexer, "expected '(' after 'while'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    struct Expr *cond = parse_condition(ctx);
    if (expr_invalid(cond))
        return nullptr;

    struct Stmt *body = parse_stmt_body(ctx, true, true);
    if (stmt_invalid(body))
        return nullptr;

    return CreateWhileStmt(ctx->ast, tt.Loc, cond, body);
}

struct Stmt *parse_do_stmt(struct parser *ctx)
{
    /**
     * iteration-statement:
     *     while ( expression ) secondary-block
     *     do secondary-block while ( expression );
     *     for ( expression[opt] ; expression[opt] ; expression[opt] ) secondary-block
     *     for ( declaration expression[opt] ; expression[opt] ) secondary-block
     */

    struct token tt = ctx->lexer->current;
    lexer_assert(ctx->lexer, DoToken);

    struct Stmt *body = parse_stmt_body(ctx, true, true);
    if (stmt_invalid(body))
        return nullptr;

    if (!lexer_match(ctx->lexer, WhileToken)) {
        lexer_error(ctx->lexer, "expected 'while' in do/while loop");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    if (!lexer_match(ctx->lexer, LeftParenToken)) {
        lexer_error(ctx->lexer, "expected '(' after 'do/while'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    struct Expr *cond = parse_expr(ctx);
    if (expr_invalid(cond))
        return nullptr;

    if (!lexer_match(ctx->lexer, RightParenToken)) {
        lexer_error(ctx->lexer, "expected ')'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    if (!lexer_match(ctx->lexer, SemicolonToken)) {
        lexer_error(ctx->lexer, "expected ';' after do/while statement");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    return CreateDoStmt(ctx->ast, tt.Loc, cond, body);
}

struct Stmt *parse_for_stmt(struct parser *ctx)
{
    /**
     * iteration-statement:
     *     while ( expression ) secondary-block
     *     do secondary-block while ( expression );
     *     for ( expression[opt] ; expression[opt] ; expression[opt] ) secondary-block
     *     for ( declaration expression[opt] ; expression[opt] ) secondary-block
     */

    struct token tt = ctx->lexer->current;
    lexer_assert(ctx->lexer, ForToken);

    parser_push(ctx);

    if (!lexer_match(ctx->lexer, LeftParenToken)) {
        lexer_error(ctx->lexer, "expected '(' after 'for'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        goto panic;
    }

    struct Stmt *init = parse_stmt_impl(ctx, StmtCtx_AllowDecl);
    if (stmt_invalid(init))
        goto panic;

    struct Expr *cond = nullptr;
    if (!lexer_is(ctx->lexer, SemicolonToken)) {
        cond = parse_expr(ctx);
        if (expr_invalid(cond))
            goto panic;
    }

    if (!lexer_match(ctx->lexer, SemicolonToken)) {
        lexer_error(ctx->lexer, "expected ';' after expression");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        goto panic;
    }

    struct Expr *inc = nullptr;
    if (!lexer_is(ctx->lexer, RightParenToken)) {
        inc = parse_expr(ctx);
        if (expr_invalid(inc))
            goto panic;
    }

    if (lexer_match(ctx->lexer, SemicolonToken)) {
        lexer_error(ctx->lexer, "unexpected ';' before ')'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        goto panic;
    }

    if (!lexer_match(ctx->lexer, RightParenToken)) {
        lexer_error(ctx->lexer, "expected ')'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        goto panic;
    }

    struct Stmt *body = parse_stmt_body(ctx, true, true);
    if (stmt_invalid(body))
        goto panic;

    parser_pop(ctx);
    return CreateForStmt(ctx->ast, tt.Loc, init, cond, inc, body);

panic:
    parser_pop(ctx);
    return nullptr;
}

struct Stmt *parse_goto_stmt(struct parser *ctx)
{
    /**
     * jump-statement:
     *     goto identifier ;
     *     continue ;
     *     break ;
     *     return expression[opt] ;
     */

    struct token tt = ctx->lexer->current;
    lexer_assert(ctx->lexer, GotoToken);

    struct token ident = ctx->lexer->current;
    if (!lexer_match(ctx->lexer, IdentToken)) {
        lexer_error(ctx->lexer, "expected identifier");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    if (!lexer_match(ctx->lexer, SemicolonToken)) {
        lexer_error(ctx->lexer, "expected ';' after goto statement");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    struct Decl *decl = parser_get(ctx, ident.lexeme.data, NS_LABEL_RESOLVED);
    if (!decl) {
        decl = parser_get(ctx, ident.lexeme.data, NS_LABEL_UNRESOLVED);
    }

    if (!decl) {
        decl = CreateLabelDecl(ctx->ast, ident.Loc, ident.lexeme.data);
        parser_put(ctx, ident.lexeme.data, decl, NS_LABEL_UNRESOLVED);
    }

    auto label = container_of(decl, struct LabelDecl, decl);
    return CreateGotoStmt(ctx->ast, tt.Loc, label);
}

struct Stmt *parse_break_stmt(struct parser *ctx)
{
    /**
     * jump-statement:
     *     goto identifier ;
     *     continue ;
     *     break ;
     *     return expression[opt] ;
     */

    struct token tt = ctx->lexer->current;
    lexer_assert(ctx->lexer, BreakToken);

    if (!lexer_match(ctx->lexer, SemicolonToken)) {
        lexer_error(ctx->lexer, "expected ';' after break statement");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    struct Scope *scope = ctx->fn_scope.scope;
    return CreateBreakStmt(ctx->ast, &scope->jump, tt.Loc);
}

struct Stmt *parse_continue_stmt(struct parser *ctx)
{
    /**
     * jump-statement:
     *     goto identifier ;
     *     continue ;
     *     break ;
     *     return expression[opt] ;
     */

    struct token tt = ctx->lexer->current;
    lexer_assert(ctx->lexer, ContinueToken);

    if (!lexer_match(ctx->lexer, SemicolonToken)) {
        lexer_error(ctx->lexer, "expected ';' after continue statement");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    struct Scope *scope = ctx->fn_scope.scope;
    return CreateContinueStmt(ctx->ast, &scope->jump, tt.Loc);
}

struct Stmt *parse_return_stmt(struct parser *ctx)
{
    /**
     * jump-statement:
     *     goto identifier ;
     *     continue ;
     *     break ;
     *     return expression[opt] ;
     */

    struct token tt = ctx->lexer->current;
    lexer_assert(ctx->lexer, ReturnToken);

    if (lexer_match(ctx->lexer, SemicolonToken)) {
        struct Stmt *new = CreateReturnStmt(ctx->ast, ctx->fn_scope.fn_decl, tt.Loc, nullptr);
        parser_update_nrvo(ctx, nullptr);
        return new;
    }

    struct Expr *ret_value = parse_expr(ctx);
    if (expr_invalid(ret_value))
        return nullptr;

    if (!lexer_match(ctx->lexer, SemicolonToken)) {
        lexer_error(ctx->lexer, "expected ';' after return statement");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    struct Stmt *new = CreateReturnStmt(ctx->ast, ctx->fn_scope.fn_decl, tt.Loc, ret_value);
    auto stmt = container_of(new, struct ReturnStmt, stmt);

    parser_update_nrvo(ctx, stmt->nrvo);
    return new;
}
