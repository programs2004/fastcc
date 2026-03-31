#ifndef CODEGEN_DECL_H
#define CODEGEN_DECL_H

#include "codegen.h"

void codegen_decl(struct codegen *ctx, struct Decl *decl);

struct ir_global *codegen_get_or_create_global(struct codegen *ctx, struct VarDecl *var_decl);

struct ir_function *codegen_get_or_create_function(struct codegen *ctx, struct FunctionDecl *fn_decl);

#endif
