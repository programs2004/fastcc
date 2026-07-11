#ifndef CODEGEN_EXPR_H
#define CODEGEN_EXPR_H

#include "ast_expr.h"
#include "codegen.h"

struct MirValue *codegen_expr(struct codegen *ctx, struct Expr *expr);

struct MirValue *codegen_constexpr(struct codegen *ctx, struct Expr *expr);

struct MirValue *codegen_expr_to_bool(struct codegen *ctx, struct Expr *expr);

void codegen_store_expr(struct codegen *ctx, struct QualType *type, struct Expr *expr, struct MirValue *dst);

void codegen_branch_expr(struct codegen *ctx, struct Expr *expr, struct MirBlock *bb_true, struct MirBlock *bb_false,
                         struct MirValue *true_values[], struct MirValue *false_values[]);

#endif
