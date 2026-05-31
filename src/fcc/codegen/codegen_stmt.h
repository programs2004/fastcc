#ifndef CODEGEN_STMT_H
#define CODEGEN_STMT_H

#include "ast_stmt.h"
#include "codegen.h"

void codegen_stmt(struct codegen *ctx, struct Stmt *stmt);

void codegen_stmt_to(struct codegen *ctx, struct Stmt *stmt, struct ir_block *block);

#endif
