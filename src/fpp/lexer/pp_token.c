#include "pp_token.h"

#include <assert.h>
#include <string.h>

void pp_token_init(struct pp_token *token, enum pp_token_kind kind, struct SrcLoc Loc, struct sv lexeme, bool space,
                   bool newline)
{
    token->Loc = Loc;
    token->kind = kind;
    token->lexeme = lexeme;
    token->space = space;
    token->newline = newline;
    token->pasting = false;
}

bool pp_token_is(struct pp_token *token, enum pp_token_kind kind)
{
    if (kind != PP_IDENT)
        return token->kind == kind;

    switch (token->kind) {
    case PP_DEFINE:
    case PP_DEFINED:
    case PP_ELIF:
    case PP_ELIFDEF:
    case PP_ELIFNDEF:
    case PP_ELSE:
    case PP_EMBED:
    case PP_ENDIF:
    case PP_ERROR:
    case PP_FALSE:
    case PP_IDENT:
    case PP_IF_EMPTY:
    case PP_IF:
    case PP_IFDEF:
    case PP_IFNDEF:
    case PP_INCLUDE_NEXT:
    case PP_INCLUDE:
    case PP_LIMIT:
    case PP_LINE:
    case PP_MACRO_BASE_FILE:
    case PP_MACRO_COUNTER:
    case PP_MACRO_DATE:
    case PP_MACRO_FILE_NAME:
    case PP_MACRO_FILE:
    case PP_MACRO_HAS_BUILTIN:
    case PP_MACRO_HAS_C_ATTRIBUTE:
    case PP_MACRO_HAS_CONSTEXPR_BUILTIN:
    case PP_MACRO_HAS_EMBED:
    case PP_MACRO_HAS_EXTENSION:
    case PP_MACRO_HAS_INCLUDE_NEXT:
    case PP_MACRO_HAS_INCLUDE:
    case PP_MACRO_INCLUDE_LEVEL:
    case PP_MACRO_LINE:
    case PP_MACRO_PRAGMA:
    case PP_MACRO_TIME:
    case PP_MACRO_TIMESTAMP:
    case PP_PRAGMA:
    case PP_PREFIX:
    case PP_SUFFIX:
    case PP_TRUE:
    case PP_UNDEF:
    case PP_VA_ARGS:
    case PP_VA_OPT:
    case PP_WARNING:
        return true;

    default:
        return false;
    }
}

bool pp_token_equals(struct pp_token *a, struct pp_token *b)
{
    if (a->kind != b->kind)
        return false;

    return !sv_strcmp(a->lexeme, b->lexeme);
}

bool pp_tokens_equals(struct list_head *a, struct list_head *b)
{
    auto i = list_first_entry(a, struct pp_token, node);
    auto j = list_first_entry(b, struct pp_token, node);

    while (!list_entry_is_head(i, a, node) && !list_entry_is_head(j, b, node)) {
        if (!pp_token_equals(i, j))
            return false;

        i = list_next_entry(i, node);
        j = list_next_entry(j, node);
    }

    return list_entry_is_head(i, a, node) && list_entry_is_head(j, b, node);
}

void pp_tokens_stringfy(struct arena *arena, struct pp_token *new, struct list_head *tokens)
{
    struct sv literal = sv("\"");

    struct pp_token *it;
    list_for_each_entry (it, tokens, node) {
        bool is_first = list_is_first(&it->node, tokens);
        if (!is_first && (it->space || it->newline)) {
            literal = sv_strcat(arena, literal, sv(" "));
        }

        for (size_t i = 0; i < it->lexeme.size; i++) {
            char c = it->lexeme.data[i];
            if (c == '"' || c == '\\') {
                literal = sv_strcat(arena, literal, sv("\\"));
            }

            literal = sv_strcat(arena, literal, sv_new(&it->lexeme.data[i], 1));
        }
    }

    new->kind = PP_STRING;
    new->lexeme = sv_strcat(arena, literal, sv("\""));
}

struct pp_token *pp_token_dup(struct arena *ctx, struct pp_token *token)
{
    struct pp_token *new = arena_bump(ctx, sizeof *new);
    memcpy(new, token, sizeof *new);
    return new;
}

void pp_stream_init(struct pp_stream *ctx, fn_stream_next pp_stream_next)
{
    ctx->prev = nullptr;
    ctx->fn_stream_next = pp_stream_next;
}

bool pp_stream_next(struct pp_stream *ctx, struct pp_token *token)
{
    assert(ctx->fn_stream_next != nullptr);
    return ctx->fn_stream_next(ctx, token);
}

static bool pp_buffer_stream_next(struct pp_stream *stream, struct pp_token *token)
{
    auto buffer = container_of(stream, struct pp_buffer, stream);
    return pp_buffer_next(buffer, token);
}

void pp_buffer_init(struct pp_buffer *ctx, struct list_head *tokens)
{
    INIT_LIST_HEAD(&ctx->tokens);
    pp_stream_init(&ctx->stream, pp_buffer_stream_next);

    list_cut_before(&ctx->tokens, tokens, tokens);
    ctx->current = list_first_entry_or_null(&ctx->tokens, struct pp_token, node);
}

bool pp_buffer_eof(struct pp_buffer *ctx)
{
    if (!ctx->current)
        return true;

    return list_entry_is_head(ctx->current, &ctx->tokens, node);
}

bool pp_buffer_peek(struct pp_buffer *ctx, struct pp_token *token)
{
    if (pp_buffer_eof(ctx))
        return false;

    *token = *ctx->current;
    return true;
}

bool pp_buffer_next(struct pp_buffer *ctx, struct pp_token *token)
{
    if (pp_buffer_eof(ctx))
        return false;

    *token = *ctx->current;
    ctx->current = list_next_entry(ctx->current, node);
    return true;
}
