#ifndef CODEGEN_EXPR_H
#define CODEGEN_EXPR_H

#include "ast_expr.h"
#include "codegen.h"

void codegen_ignored_expr(struct codegen *ctx, struct Expr *expr);

struct HirValue *codegen_expr(struct codegen *ctx, struct Expr *expr);

struct LValue codegen_lvalue(struct codegen *ctx, struct Expr *expr);

struct HirValue *codegen_constexpr(struct codegen *ctx, struct Expr *expr);

struct HirValue *codegen_expr_to_bool(struct codegen *ctx, struct Expr *expr);

void codegen_store_expr(struct codegen *ctx, struct Expr *expr, struct HirValue *dst);

void codegen_branch_expr(struct codegen *ctx, struct Expr *expr, struct MirBlock *bb_true, struct MirBlock *bb_false);

#endif
