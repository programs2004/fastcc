#ifndef CODEGEN_TYPE_H
#define CODEGEN_TYPE_H

#include "ast_type.h"
#include "codegen.h"

struct HirType *codegen_type(struct codegen *ctx, struct Type *type);

struct HirFunctionType *codegen_function_type(struct codegen *ctx, struct FunctionProtoType *type);

#endif
