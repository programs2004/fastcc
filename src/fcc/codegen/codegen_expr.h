#ifndef CODEGEN_EXPR_H
#define CODEGEN_EXPR_H

#include "ast_expr.h"
#include "codegen.h"

struct IrValue *codegen_expr(struct codegen *ctx, struct Expr *expr);

struct IrValue *codegen_constexpr(struct codegen *ctx, struct Expr *expr);

struct IrValue *codegen_expr_to_bool(struct codegen *ctx, struct Expr *expr);

void codegen_store_expr(struct codegen *ctx, struct QualType *type, struct Expr *expr, struct IrValue *dst);

void codegen_branch_expr(struct codegen *ctx, struct Expr *expr, struct IrBlock *bb_true, struct IrBlock *bb_false,
                         struct IrValue *true_values[], struct IrValue *false_values[]);

#endif
