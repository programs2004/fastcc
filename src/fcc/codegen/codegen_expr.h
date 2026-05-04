#ifndef CODEGEN_EXPR_H
#define CODEGEN_EXPR_H

#include "ast_expr.h"
#include "codegen.h"

struct ir_value *codegen_expr(struct codegen *ctx, struct Expr *expr);

struct ir_value *codegen_zero(struct codegen *ctx, struct QualType *type);

void codegen_store_expr(struct codegen *ctx, struct QualType *type, struct Expr *expr, struct ir_value *dst);

struct ir_value *codegen_expr_as(struct codegen *ctx, struct Expr *expr, struct QualType *result_ty);

void codegen_branch_expr(struct codegen *ctx, struct Expr *expr, struct ir_block *bb_true, struct ir_block *bb_false,
                         struct ir_value *true_values[], struct ir_value *false_values[]);

struct ir_const *codegen_constexpr(struct codegen *ctx, struct Expr *expr);

struct ir_const *codegen_constzero(struct codegen *ctx, struct QualType *type);

#endif
