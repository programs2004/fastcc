#ifndef LEXER_H
#define LEXER_H

#include "pp_parser.h"
#include "token.h"

#include <assert.h>

struct driver;

struct lexer {
    struct arena arena;
    struct driver *driver;
    struct report *report;
    struct pp_lexer pp_lexer;
    struct pp_parser pp_parser;

    struct token current;
    struct token next;
};

void lexer_init(struct lexer *ctx, struct driver *driver, struct source *source);

void lexer_error(struct lexer *ctx, const char *fmt, ...);

void lexer_warning(struct lexer *ctx, const char *fmt, ...);

void lexer_advance(struct lexer *ctx);

static inline bool lexer_is(struct lexer *ctx, enum token_kind kind)
{
    return token_is(&ctx->current, kind);
}

static inline bool lexer_next_is(struct lexer *ctx, enum token_kind kind)
{
    return token_is(&ctx->next, kind);
}

static inline bool lexer_eof(struct lexer *ctx)
{
    return lexer_is(ctx, EOFToken);
}

static inline bool lexer_match(struct lexer *ctx, enum token_kind kind)
{
    if (lexer_is(ctx, kind)) {
        lexer_advance(ctx);
        return true;
    }

    return false;
}

static inline void lexer_assert(struct lexer *ctx, enum token_kind kind)
{
    assert(lexer_is(ctx, kind));
    lexer_advance(ctx);
}

#endif
