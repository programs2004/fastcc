#include "pp_token.h"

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

struct sv pp_tokens_stringfy(struct arena *arena, struct list_head *tokens)
{
    size_t size = 2;

    struct pp_token *it;
    list_for_each_entry (it, tokens, node) {
        size += it->lexeme.size * 2 + 1;
    }

    char *new = arena_bump(arena, size);
    char *p = new;
    *p++ = '"';

    list_for_each_entry (it, tokens, node) {
        bool is_first = list_is_first(&it->node, tokens);
        if (!is_first && (it->space || it->newline)) {
            *p++ = ' ';
        }

        for (size_t i = 0; i < it->lexeme.size; i++) {
            char c = it->lexeme.data[i];
            if (c == '"' || c == '\\') {
                *p++ = '\\';
            }

            *p++ = c;
        }
    }

    *p++ = '"';
    return sv_new(new, p - new);
}

void pp_stream_init(struct pp_stream *ctx, fn_stream_next pp_stream_next)
{
    ctx->prev = nullptr;
    ctx->fn_stream_next = pp_stream_next;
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
