#ifndef CODEGEN_DECL_H
#define CODEGEN_DECL_H

#include "codegen.h"

void codegen_decl(struct codegen *ctx, struct Decl *decl);

void codegen_deferred_functions(struct codegen *ctx);

struct HirGlobal *codegen_get_or_create_global(struct codegen *ctx, struct VarDecl *decl);

struct HirFunction *codegen_get_or_create_function(struct codegen *ctx, struct FunctionDecl *decl);

#endif
