#include "token.h"

#include <assert.h>

void token_init(struct token *token, enum token_kind kind, struct SrcLoc Loc, struct sv lexeme)
{
    token->Loc = Loc;
    token->kind = kind;
    token->lexeme = lexeme;
}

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

    lhs = sv_slice(lhs, 0, lhs.size - 1);
    rhs = sv_slice(rhs, 1, rhs.size);

    size_t len = lhs.size + rhs.size;
    char *new = arena_bump(arena, len + 1);

    sv_strcpy(new, lhs);
    sv_strcpy(new + lhs.size, rhs);

    token->lexeme = sv_new(new, len);
}
