#ifndef PARSER_EXPR_H
#define PARSER_EXPR_H

#include "ast_expr.h"
#include "parser.h"

static inline bool expr_invalid(struct Expr *expr)
{
    return !expr;
}

struct Expr *parse_initializer(struct parser *ctx, struct QualType *init_ty);

struct Expr *parse_braced_initializer(struct parser *ctx, struct QualType *init_ty);

struct Assoc *parse_generic_assoc(struct parser *ctx);

bool parse_generic_assocs(struct parser *ctx, struct list_head *assocs);

struct Expr *parse_generic_expr(struct parser *ctx);

struct Expr *parse_builtin_offsetof(struct parser *ctx);

struct Expr *parse_primary_expr(struct parser *ctx);

struct Expr *parse_postfix_expr(struct parser *ctx, struct Expr *left_operand);

bool parse_argument_exprs(struct parser *ctx, struct list_head *exprs);

struct Expr *parse_unary_expr(struct parser *ctx);

struct Expr *parse_cast_expr(struct parser *ctx);

struct Expr *parse_assign_expr(struct parser *ctx);

struct Expr *parse_conditional_expr(struct parser *ctx);

struct Expr *parse_expr(struct parser *ctx);

struct Expr *parse_constant_expr(struct parser *ctx);

#endif
