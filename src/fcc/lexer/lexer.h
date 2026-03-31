#ifndef LEXER_H
#define LEXER_H

#include "pp_parser.h"
#include "token.h"

struct driver;

struct lexer {
    struct arena arena;
    struct report *report;
    struct pp_lexer pp_lexer;
    struct pp_parser pp_parser;

    struct token current;
    struct token next;
};

void lexer_init(struct lexer *ctx, struct driver *driver, struct source *source);

void lexer_dispose(struct lexer *ctx);

void lexer_error(struct lexer *ctx, const char *fmt, ...);

void lexer_warning(struct lexer *ctx, const char *fmt, ...);

bool lexer_eof(struct lexer *ctx);

bool lexer_is(struct lexer *ctx, enum token_kind kind);

bool lexer_next_is(struct lexer *ctx, enum token_kind kind);

void lexer_advance(struct lexer *ctx);

bool lexer_match(struct lexer *ctx, enum token_kind kind);

void lexer_assert(struct lexer *ctx, enum token_kind kind);

#endif
