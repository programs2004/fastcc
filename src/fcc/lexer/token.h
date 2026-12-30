#ifndef TOKEN_H
#define TOKEN_H

#include "source.h"

enum token_kind {
    AddAssignToken,
    AmpersandToken,
    AndAssignToken,
    ArrowToken,
    AssignToken,
    AsteriskToken,
    CharacterToken,
    ColonColonToken,
    ColonToken,
    CommaToken,
    DecrementToken,
    DivAssignToken,
    DotToken,
    EllipsisToken,
    EOFToken,
    EqualsEqualsToken,
    ExclamationToken,
    GreaterThanEqualsToken,
    GreaterThanToken,
    HashHashToken,
    HashToken,
    IdentToken,
    IncrementToken,
    LeftBraceToken,
    LeftParenToken,
    LeftShiftToken,
    LeftSquareToken,
    LessThanEqualsToken,
    LessThanToken,
    LogicalAndToken,
    LogicalOrToken,
    MinusToken,
    MulAssignToken,
    NotEqualsToken,
    NumberToken,
    OrAssignToken,
    OrToken,
    PercentToken,
    PlusToken,
    QuestionToken,
    QuoteToken,
    RemAssignToken,
    RightBraceToken,
    RightParenToken,
    RightShiftToken,
    RightSquareToken,
    SemicolonToken,
    ShlAssignToken,
    ShrAssignToken,
    SlashToken,
    StringToken,
    SubAssignToken,
    TildeToken,
    XorAssignToken,
    XorToken,
    UnknownToken,

    AlignasToken,
    AlignofToken,
    AsmToken,
    AtomicToken,
    AttributeToken,
    AutoToken,
    BitintToken,
    BoolToken,
    BreakToken,
    CaseToken,
    CharToken,
    ComplexToken,
    ConstexprToken,
    ConstToken,
    ContinueToken,
    Decimal128Token,
    Decimal32Token,
    Decimal64Token,
    DefaultToken,
    DoToken,
    DoubleToken,
    ElseToken,
    EnumToken,
    ExternToken,
    FalseToken,
    Float16Token,
    Float128Token,
    FloatToken,
    ForToken,
    GenericToken,
    GotoToken,
    IfToken,
    ImaginaryToken,
    InlineToken,
    Int128Token,
    IntToken,
    LongToken,
    NoreturnToken,
    NullptrToken,
    OffsetofToken,
    RegisterToken,
    RestrictToken,
    ReturnToken,
    ShortToken,
    SignedToken,
    SizeofToken,
    StaticAssertToken,
    StaticToken,
    StructToken,
    SwitchToken,
    ThreadLocalToken,
    TrueToken,
    TypedefToken,
    TypeofToken,
    TypeofUnqualToken,
    UnionToken,
    UnsignedToken,
    VoidToken,
    VolatileToken,
    WhileToken,
};

struct token {
    enum token_kind kind;
    struct SrcLoc Loc;
    struct sv lexeme;
};

void token_init(struct token *token, enum token_kind kind, struct SrcLoc Loc, struct sv lexeme);

void token_concat(struct arena *arena, struct token *token, struct token *append);

static inline bool token_is(struct token *token, enum token_kind kind)
{
    return token->kind == kind;
}

static inline bool token_is_keyword(struct token *token)
{
    return token->kind > UnknownToken;
}

#endif
