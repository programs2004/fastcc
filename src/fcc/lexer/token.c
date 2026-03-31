#include "token.h"

#include <assert.h>

bool token_is(struct token *token, enum token_kind kind)
{
    return token->kind == kind;
}

void token_concat(struct arena *arena, struct token *token, struct token *append)
{
    assert(token_is(token, StringToken));
    assert(token_is(append, StringToken));

    struct sv lhs = token->lexeme;
    struct sv rhs = append->lexeme;

    lhs = sv_substr(lhs, 0, lhs.size - 1);
    rhs = sv_substr(rhs, 1, rhs.size - 1);

    size_t len = lhs.size + rhs.size;
    char *new = arena_bump(arena, len + 1);

    sv_strcpy(new, lhs);
    sv_strcpy(new + lhs.size, rhs);

    token->lexeme = sv_new(len, new);
}
