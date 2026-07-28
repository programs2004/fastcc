#ifndef CODEGEN_EXPR_H
#define CODEGEN_EXPR_H

#include "ast_expr.h"
#include "codegen.h"

void codegen_ignored_expr(struct codegen *ctx, struct Expr *expr);

struct HirValue codegen_expr(struct codegen *ctx, struct Expr *expr);

struct HirValue codegen_lvalue(struct codegen *ctx, struct Expr *expr);

struct HirValue codegen_constexpr(struct codegen *ctx, struct Expr *expr);

struct HirValue codegen_expr_to_bool(struct codegen *ctx, struct Expr *expr);

void codegen_store_expr(struct codegen *ctx, struct Expr *expr, struct HirValue dst);

void codegen_branch_expr(struct codegen *ctx, struct Expr *expr, struct HirBlock *bb_true, struct HirBlock *bb_false,
                         struct HirValue true_values[], struct HirValue false_values[]);

#endif
