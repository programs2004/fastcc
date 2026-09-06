#include "lexer.h"

#include <assert.h>

static enum token_kind lexer_ident(struct sv lexeme)
{
    switch (lexeme.data[0]) {
    case 'a':
        if (!sv_strcmp(lexeme, sv("asm")))
            return AsmToken;
        if (!sv_strcmp(lexeme, sv("auto")))
            return AutoToken;
        if (!sv_strcmp(lexeme, sv("alignas")))
            return AlignasToken;
        if (!sv_strcmp(lexeme, sv("alignof")))
            return AlignofToken;
        break;

    case 'b':
        if (!sv_strcmp(lexeme, sv("break")))
            return BreakToken;
        if (!sv_strcmp(lexeme, sv("bool")))
            return BoolToken;
        break;

    case 'c':
        if (!sv_strcmp(lexeme, sv("case")))
            return CaseToken;
        if (!sv_strcmp(lexeme, sv("char")))
            return CharToken;
        if (!sv_strcmp(lexeme, sv("const")))
            return ConstToken;
        if (!sv_strcmp(lexeme, sv("constexpr")))
            return ConstexprToken;
        if (!sv_strcmp(lexeme, sv("continue")))
            return ContinueToken;
        break;

    case 'd':
        if (!sv_strcmp(lexeme, sv("default")))
            return DefaultToken;
        if (!sv_strcmp(lexeme, sv("do")))
            return DoToken;
        if (!sv_strcmp(lexeme, sv("double")))
            return DoubleToken;
        break;

    case 'e':
        if (!sv_strcmp(lexeme, sv("else")))
            return ElseToken;
        if (!sv_strcmp(lexeme, sv("enum")))
            return EnumToken;
        if (!sv_strcmp(lexeme, sv("extern")))
            return ExternToken;
        break;

    case 'f':
        if (!sv_strcmp(lexeme, sv("float")))
            return FloatToken;
        if (!sv_strcmp(lexeme, sv("for")))
            return ForToken;
        if (!sv_strcmp(lexeme, sv("false")))
            return FalseToken;
        break;

    case 'g':
        if (!sv_strcmp(lexeme, sv("goto")))
            return GotoToken;
        break;

    case 'i':
        if (!sv_strcmp(lexeme, sv("if")))
            return IfToken;
        if (!sv_strcmp(lexeme, sv("inline")))
            return InlineToken;
        if (!sv_strcmp(lexeme, sv("int")))
            return IntToken;
        break;

    case 'n':
        if (!sv_strcmp(lexeme, sv("nullptr")))
            return NullptrToken;
        break;

    case 'l':
        if (!sv_strcmp(lexeme, sv("long")))
            return LongToken;
        break;

    case 'r':
        if (!sv_strcmp(lexeme, sv("register")))
            return RegisterToken;
        if (!sv_strcmp(lexeme, sv("restrict")))
            return RestrictToken;
        if (!sv_strcmp(lexeme, sv("return")))
            return ReturnToken;
        break;

    case 's':
        if (!sv_strcmp(lexeme, sv("short")))
            return ShortToken;
        if (!sv_strcmp(lexeme, sv("signed")))
            return SignedToken;
        if (!sv_strcmp(lexeme, sv("sizeof")))
            return SizeofToken;
        if (!sv_strcmp(lexeme, sv("static")))
            return StaticToken;
        if (!sv_strcmp(lexeme, sv("struct")))
            return StructToken;
        if (!sv_strcmp(lexeme, sv("switch")))
            return SwitchToken;
        if (!sv_strcmp(lexeme, sv("static_assert")))
            return StaticAssertToken;
        break;

    case 't':
        if (!sv_strcmp(lexeme, sv("typedef")))
            return TypedefToken;
        if (!sv_strcmp(lexeme, sv("typeof")))
            return TypeofToken;
        if (!sv_strcmp(lexeme, sv("typeof_unqual")))
            return TypeofUnqualToken;
        if (!sv_strcmp(lexeme, sv("true")))
            return TrueToken;
        if (!sv_strcmp(lexeme, sv("thread_local")))
            return ThreadLocalToken;
        break;

    case 'u':
        if (!sv_strcmp(lexeme, sv("union")))
            return UnionToken;
        if (!sv_strcmp(lexeme, sv("unsigned")))
            return UnsignedToken;
        break;

    case 'v':
        if (!sv_strcmp(lexeme, sv("void")))
            return VoidToken;
        if (!sv_strcmp(lexeme, sv("volatile")))
            return VolatileToken;
        break;

    case 'w':
        if (!sv_strcmp(lexeme, sv("while")))
            return WhileToken;
        break;

    case '_':
        if (!sv_strcmp(lexeme, sv("_Alignof")))
            return AlignofToken;
        if (!sv_strcmp(lexeme, sv("_Alignas")))
            return AlignasToken;
        if (!sv_strcmp(lexeme, sv("_Atomic")))
            return AtomicToken;
        if (!sv_strcmp(lexeme, sv("_BitInt")))
            return BitintToken;
        if (!sv_strcmp(lexeme, sv("_Bool")))
            return BoolToken;
        if (!sv_strcmp(lexeme, sv("_Complex")))
            return ComplexToken;
        if (!sv_strcmp(lexeme, sv("_Decimal32")))
            return Decimal32Token;
        if (!sv_strcmp(lexeme, sv("_Decimal64")))
            return Decimal64Token;
        if (!sv_strcmp(lexeme, sv("_Decimal128")))
            return Decimal128Token;
        if (!sv_strcmp(lexeme, sv("_Float16")))
            return Float16Token;
        if (!sv_strcmp(lexeme, sv("_Generic")))
            return GenericToken;
        if (!sv_strcmp(lexeme, sv("_Imaginary")))
            return ImaginaryToken;
        if (!sv_strcmp(lexeme, sv("_Noreturn")))
            return NoreturnToken;
        if (!sv_strcmp(lexeme, sv("_Static_assert")))
            return StaticAssertToken;
        if (!sv_strcmp(lexeme, sv("_Thread_local")))
            return ThreadLocalToken;
        if (!sv_strcmp(lexeme, sv("__asm")) || !sv_strcmp(lexeme, sv("__asm__")))
            return AsmToken;
        if (!sv_strcmp(lexeme, sv("__attribute")) || !sv_strcmp(lexeme, sv("__attribute__")))
            return AttributeToken;
        if (!sv_strcmp(lexeme, sv("__builtin_offsetof")))
            return OffsetofToken;
        if (!sv_strcmp(lexeme, sv("__float128")))
            return Float128Token;
        if (!sv_strcmp(lexeme, sv("__inline")) || !sv_strcmp(lexeme, sv("__inline__")))
            return InlineToken;
        if (!sv_strcmp(lexeme, sv("__int128")))
            return Int128Token;
        if (!sv_strcmp(lexeme, sv("__restrict")) || !sv_strcmp(lexeme, sv("__restrict__")))
            return RestrictToken;
        if (!sv_strcmp(lexeme, sv("__signed")))
            return SignedToken;
        if (!sv_strcmp(lexeme, sv("__signed__")))
            return SignedToken;
        if (!sv_strcmp(lexeme, sv("__typeof")))
            return TypeofToken;
        if (!sv_strcmp(lexeme, sv("__typeof__")))
            return TypeofToken;
        break;
    }

    return IdentToken;
}

static void lexer_next(struct lexer *ctx, struct token *token)
{
    struct pp_token pp_token;
    if (!pp_parser_next(&ctx->pp_parser, &pp_token)) {
        token_init(token, EOFToken, ctx->pp_lexer.Loc, sv(""));
        return;
    }

    token->Loc = pp_token.Loc;
    token->lexeme = pp_token.lexeme;

    switch (pp_token.kind) {
    case PP_L_SQUARE:
        token->kind = LeftSquareToken;
        break;

    case PP_R_SQUARE:
        token->kind = RightSquareToken;
        break;

    case PP_L_PAREN:
        token->kind = LeftParenToken;
        break;

    case PP_R_PAREN:
        token->kind = RightParenToken;
        break;

    case PP_L_BRACE:
        token->kind = LeftBraceToken;
        break;

    case PP_R_BRACE:
        token->kind = RightBraceToken;
        break;

    case PP_PERIOD:
        token->kind = DotToken;
        break;

    case PP_ARROW:
        token->kind = ArrowToken;
        break;

    case PP_PLUS_PLUS:
        token->kind = IncrementToken;
        break;

    case PP_MINUS_MINUS:
        token->kind = DecrementToken;
        break;

    case PP_AMP:
        token->kind = AmpersandToken;
        break;

    case PP_STAR:
        token->kind = AsteriskToken;
        break;

    case PP_PLUS:
        token->kind = PlusToken;
        break;

    case PP_MINUS:
        token->kind = MinusToken;
        break;

    case PP_TILDE:
        token->kind = TildeToken;
        break;

    case PP_EXCL:
        token->kind = ExclamationToken;
        break;

    case PP_SLASH:
        token->kind = SlashToken;
        break;

    case PP_PERCENT:
        token->kind = PercentToken;
        break;

    case PP_LESS_LESS:
        token->kind = LeftShiftToken;
        break;

    case PP_GREATER_GREATER:
        token->kind = RightShiftToken;
        break;

    case PP_LESS:
        token->kind = LessThanToken;
        break;

    case PP_GREATER:
        token->kind = GreaterThanToken;
        break;

    case PP_LESS_EQUAL:
        token->kind = LessThanEqualsToken;
        break;

    case PP_GREATER_EQUAL:
        token->kind = GreaterThanEqualsToken;
        break;

    case PP_EQUAL_EQUAL:
        token->kind = EqualsEqualsToken;
        break;

    case PP_EXCL_EQUAL:
        token->kind = NotEqualsToken;
        break;

    case PP_CARET:
        token->kind = XorToken;
        break;

    case PP_PIPE:
        token->kind = OrToken;
        break;

    case PP_AMP_AMP:
        token->kind = LogicalAndToken;
        break;

    case PP_PIPE_PIPE:
        token->kind = LogicalOrToken;
        break;

    case PP_QUESTION:
        token->kind = QuestionToken;
        break;

    case PP_COLON:
        token->kind = ColonToken;
        break;

    case PP_COLON_COLON:
        token->kind = ColonColonToken;
        break;

    case PP_SEMI:
        token->kind = SemicolonToken;
        break;

    case PP_ELLIPSIS:
        token->kind = EllipsisToken;
        break;

    case PP_EQUAL:
        token->kind = AssignToken;
        break;

    case PP_STAR_EQUAL:
        token->kind = MulAssignToken;
        break;

    case PP_SLASH_EQUAL:
        token->kind = DivAssignToken;
        break;

    case PP_PERCENT_EQUAL:
        token->kind = RemAssignToken;
        break;

    case PP_PLUS_EQUAL:
        token->kind = AddAssignToken;
        break;

    case PP_MINUS_EQUAL:
        token->kind = SubAssignToken;
        break;

    case PP_LESS_LESS_EQUAL:
        token->kind = ShlAssignToken;
        break;

    case PP_GREATER_GREATER_EQUAL:
        token->kind = ShrAssignToken;
        break;

    case PP_AMP_EQUAL:
        token->kind = AndAssignToken;
        break;

    case PP_CARET_EQUAL:
        token->kind = XorAssignToken;
        break;

    case PP_PIPE_EQUAL:
        token->kind = OrAssignToken;
        break;

    case PP_COMMA:
        token->kind = CommaToken;
        break;

    case PP_QUOTE:
        token->kind = QuoteToken;
        break;

    case PP_HASH:
        token->kind = HashToken;
        break;

    case PP_HASH_HASH:
        token->kind = HashHashToken;
        break;

    case PP_IDENT:
        token->kind = lexer_ident(token->lexeme);
        break;

    case PP_FALSE:
        token->kind = FalseToken;
        break;

    case PP_TRUE:
        token->kind = TrueToken;
        break;

    case PP_STRING:
        token->kind = StringToken;
        break;

    case PP_NUMBER:
        token->kind = NumberToken;
        break;

    case PP_CHAR:
        token->kind = CharacterToken;
        break;

    case PP_IF:
        token->kind = IfToken;
        break;

    case PP_ELSE:
        token->kind = ElseToken;
        break;

    case PP_UNKNOWN:
        token->kind = UnknownToken;
        break;

    case PP_DEFINE:
    case PP_DEFINED:
    case PP_ELIF:
    case PP_ELIFDEF:
    case PP_ELIFNDEF:
    case PP_EMBED:
    case PP_ENDIF:
    case PP_ERROR:
    case PP_IF_EMPTY:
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
    case PP_UNDEF:
    case PP_VA_ARGS:
    case PP_VA_OPT:
    case PP_WARNING:
        token->kind = IdentToken;
        break;

    default:
        unreachable();
    }
}

static void lexer_concat(struct lexer *ctx)
{
    while (lexer_is(ctx, StringToken) && lexer_next_is(ctx, StringToken)) {
        token_concat(&ctx->arena, &ctx->current, &ctx->next);
        lexer_next(ctx, &ctx->next);
    }
}

void lexer_init(struct lexer *ctx, struct driver *driver, struct source *source)
{
    arena_init(&ctx->arena);
    ctx->driver = driver;
    ctx->report = &driver->report;

    pp_lexer_init(&ctx->pp_lexer, ctx->report, source);
    pp_parser_init(&ctx->pp_parser, driver, &ctx->pp_lexer.stream, source->path);

    lexer_next(ctx, &ctx->current);
    if (lexer_eof(ctx)) {
        ctx->next = ctx->current;
        return;
    }

    lexer_next(ctx, &ctx->next);
    lexer_concat(ctx);
}

void lexer_error(struct lexer *ctx, const char *fmt, ...)
{
    va_list args;
    va_start(args);

    struct token tt = ctx->current;
    report_verror(ctx->report, tt.Loc, fmt, &args);

    va_end(args);
}

void lexer_warning(struct lexer *ctx, const char *fmt, ...)
{
    va_list args;
    va_start(args);

    struct token tt = ctx->current;
    report_vwarning(ctx->report, tt.Loc, fmt, &args);

    va_end(args);
}

void lexer_advance(struct lexer *ctx)
{
    if (lexer_eof(ctx)) {
        arena_dispose(&ctx->arena);
        return;
    }

    ctx->current = ctx->next;
    lexer_next(ctx, &ctx->next);
    lexer_concat(ctx);
}

bool lexer_eof(struct lexer *ctx)
{
    return lexer_is(ctx, EOFToken);
}

bool lexer_is(struct lexer *ctx, enum token_kind kind)
{
    return token_is(&ctx->current, kind);
}

bool lexer_next_is(struct lexer *ctx, enum token_kind kind)
{
    return token_is(&ctx->next, kind);
}

bool lexer_match(struct lexer *ctx, enum token_kind kind)
{
    if (lexer_is(ctx, kind)) {
        lexer_advance(ctx);
        return true;
    }

    return false;
}

void lexer_assert(struct lexer *ctx, enum token_kind kind)
{
    assert(lexer_is(ctx, kind) && "unexpected token kind");
    lexer_advance(ctx);
}
