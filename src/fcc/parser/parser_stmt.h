#ifndef PARSER_STMT_H
#define PARSER_STMT_H

#include "parser.h"

enum StmtContext {
    StmtCtx_None = 0,
    StmtCtx_AllowDecl = 1 << 0,
    StmtCtx_EmptyLabel = 1 << 1,
};

static inline bool stmt_invalid(struct Stmt *stmt)
{
    return !stmt;
}

struct Stmt *parse_stmt(struct parser *ctx);

struct Stmt *parse_label_stmt(struct parser *ctx, enum StmtContext stmt_ctx);

struct Stmt *parse_case_stmt(struct parser *ctx, enum StmtContext stmt_ctx);

struct Stmt *parse_default_stmt(struct parser *ctx, enum StmtContext stmt_ctx);

struct Stmt *parse_decl_stmt(struct parser *ctx, struct list_head *attrs);

struct Stmt *parse_block_item(struct parser *ctx);

struct Stmt *parse_compound_stmt(struct parser *ctx);

struct Stmt *parse_null_stmt(struct parser *ctx);

struct Stmt *parse_expr_stmt(struct parser *ctx);

struct Stmt *parse_if_stmt(struct parser *ctx);

struct Stmt *parse_switch_stmt(struct parser *ctx);

struct Stmt *parse_while_stmt(struct parser *ctx);

struct Stmt *parse_do_stmt(struct parser *ctx);

struct Stmt *parse_for_stmt(struct parser *ctx);

struct Stmt *parse_goto_stmt(struct parser *ctx);

struct Stmt *parse_break_stmt(struct parser *ctx);

struct Stmt *parse_continue_stmt(struct parser *ctx);

struct Stmt *parse_return_stmt(struct parser *ctx);

#endif
