#ifndef PP_TOKEN_H
#define PP_TOKEN_H

#include "source.h"

#include <assert.h>
#include <string.h>

enum pp_token_kind {
    PP_AMP_AMP,
    PP_AMP_EQUAL,
    PP_AMP,
    PP_ARROW,
    PP_CARET_EQUAL,
    PP_CARET,
    PP_CHAR,
    PP_COLON_COLON,
    PP_COLON,
    PP_COMMA,
    PP_ELLIPSIS,
    PP_EOL,
    PP_EQUAL_EQUAL,
    PP_EQUAL,
    PP_EXCL_EQUAL,
    PP_EXCL,
    PP_GREATER_EQUAL,
    PP_GREATER_GREATER_EQUAL,
    PP_GREATER_GREATER,
    PP_GREATER,
    PP_HASH_HASH,
    PP_HASH,
    PP_IDENT,
    PP_UNKNOWN,
    PP_L_BRACE,
    PP_L_PAREN,
    PP_L_SQUARE,
    PP_LESS_EQUAL,
    PP_LESS_LESS_EQUAL,
    PP_LESS_LESS,
    PP_LESS,
    PP_MINUS_EQUAL,
    PP_MINUS_MINUS,
    PP_MINUS,
    PP_NUMBER,
    PP_PERCENT_EQUAL,
    PP_PERCENT,
    PP_PERIOD,
    PP_PIPE_EQUAL,
    PP_PIPE_PIPE,
    PP_PIPE,
    PP_PLUS_EQUAL,
    PP_PLUS_PLUS,
    PP_PLUS,
    PP_QUESTION,
    PP_QUOTE,
    PP_R_BRACE,
    PP_R_PAREN,
    PP_R_SQUARE,
    PP_SEMI,
    PP_SLASH_EQUAL,
    PP_SLASH,
    PP_STAR_EQUAL,
    PP_STAR,
    PP_STRING,
    PP_TILDE,

    PP_DEFINE,
    PP_DEFINED,
    PP_ELIF,
    PP_ELIFDEF,
    PP_ELIFNDEF,
    PP_ELSE,
    PP_EMBED,
    PP_ENDIF,
    PP_ERROR,
    PP_FALSE,
    PP_IF_EMPTY,
    PP_IF,
    PP_IFDEF,
    PP_IFNDEF,
    PP_INCLUDE_NEXT,
    PP_INCLUDE,
    PP_LIMIT,
    PP_LINE,
    PP_MACRO_BASE_FILE,
    PP_MACRO_COUNTER,
    PP_MACRO_DATE,
    PP_MACRO_FILE_NAME,
    PP_MACRO_FILE,
    PP_MACRO_HAS_BUILTIN,
    PP_MACRO_HAS_C_ATTRIBUTE,
    PP_MACRO_HAS_CONSTEXPR_BUILTIN,
    PP_MACRO_HAS_EMBED,
    PP_MACRO_HAS_EXTENSION,
    PP_MACRO_HAS_INCLUDE_NEXT,
    PP_MACRO_HAS_INCLUDE,
    PP_MACRO_INCLUDE_LEVEL,
    PP_MACRO_LINE,
    PP_MACRO_PRAGMA,
    PP_MACRO_TIME,
    PP_MACRO_TIMESTAMP,
    PP_PRAGMA,
    PP_PREFIX,
    PP_SUFFIX,
    PP_TRUE,
    PP_UNDEF,
    PP_VA_ARGS,
    PP_VA_OPT,
    PP_WARNING,
};

struct pp_token {
    enum pp_token_kind kind;
    bool space;
    bool newline;
    bool pasting;
    struct sv lexeme;
    struct SrcLoc Loc;
    struct list_head node;
};

bool pp_token_equals(struct pp_token *a, struct pp_token *b);

bool pp_tokens_equals(struct list_head *a, struct list_head *b);

struct sv pp_tokens_stringfy(struct arena *arena, struct list_head *tokens);

static inline void pp_token_init(struct pp_token *token, enum pp_token_kind kind, struct SrcLoc Loc, struct sv lexeme,
                                 bool space, bool newline)
{
    token->Loc = Loc;
    token->kind = kind;
    token->lexeme = lexeme;
    token->space = space;
    token->newline = newline;
    token->pasting = false;
}

static inline bool pp_token_is(struct pp_token *token, enum pp_token_kind kind)
{
    if (kind != PP_IDENT)
        return token->kind == kind;

    return token->kind == PP_IDENT || (token->kind >= PP_DEFINE && token->kind <= PP_WARNING);
}

static inline struct pp_token *pp_token_dup(struct arena *ctx, struct pp_token *token)
{
    struct pp_token *new = arena_bump(ctx, sizeof *new);
    memcpy(new, token, sizeof *new);
    return new;
}

struct pp_stream {
    struct pp_stream *prev;
    bool (*fn_stream_next)(struct pp_stream *ctx, struct pp_token *token);
};

typedef bool (*fn_stream_next)(struct pp_stream *ctx, struct pp_token *token);

void pp_stream_init(struct pp_stream *ctx, fn_stream_next pp_stream_next);

static inline bool pp_stream_next(struct pp_stream *ctx, struct pp_token *token)
{
    assert(ctx->fn_stream_next != nullptr);
    return ctx->fn_stream_next(ctx, token);
}

struct pp_buffer {
    union {
        struct pp_stream;
        struct pp_stream stream;
    };

    struct list_head tokens;
    struct pp_token *current;
};

void pp_buffer_init(struct pp_buffer *ctx, struct list_head *tokens);

static inline bool pp_buffer_eof(struct pp_buffer *ctx)
{
    if (!ctx->current)
        return true;

    return list_entry_is_head(ctx->current, &ctx->tokens, node);
}

static inline bool pp_buffer_peek(struct pp_buffer *ctx, struct pp_token *token)
{
    if (pp_buffer_eof(ctx))
        return false;

    *token = *ctx->current;
    return true;
}

static inline bool pp_buffer_next(struct pp_buffer *ctx, struct pp_token *token)
{
    if (pp_buffer_eof(ctx))
        return false;

    *token = *ctx->current;
    ctx->current = list_next_entry(ctx->current, node);
    return true;
}

#endif
