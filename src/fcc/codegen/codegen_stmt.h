#ifndef CODEGEN_STMT_H
#define CODEGEN_STMT_H

#include "ast_stmt.h"
#include "codegen.h"

void codegen_stmt(struct codegen *ctx, struct Stmt *stmt);

#endif
