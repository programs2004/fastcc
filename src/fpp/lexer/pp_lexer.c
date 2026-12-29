#include "pp_lexer.h"

#include "driver.h"

struct pp_lexer_mark {
    struct SrcLoc Loc;
    const char *source;
};

static void pp_lexer_mark_init(struct pp_lexer *ctx, struct pp_lexer_mark *new)
{
    new->Loc = ctx->Loc;
    new->source = ctx->source;
}

static void pp_lexer_token(struct pp_lexer *ctx, struct pp_token *token, struct pp_lexer_mark *mark,
                           enum pp_token_kind kind)
{
    struct sv lexeme = sv_new(mark->source, ctx->source - mark->source);
    pp_token_init(token, kind, mark->Loc, lexeme, ctx->space, ctx->newline);
}

static void pp_lexer_match(struct pp_lexer *ctx)
{
    if (ctx->source[0] == '\0')
        return;

    if (ctx->source[0] == '\n') {
        ctx->Loc.line++;
        ctx->Loc.column = 0;
        ctx->Loc.start = ctx->source + 1;
    }

    ctx->source++;
    ctx->Loc.column++;
}

static void pp_lexer_advance(struct pp_lexer *ctx, const char *end)
{
    ctx->Loc.column += end - ctx->source;
    ctx->source = end;
}

static void pp_lexer_space(struct pp_lexer *ctx)
{
    const char *end = ctx->source + 1;
    while (*end == ' ' || *end == '\t')
        end++;

    pp_lexer_advance(ctx, end);
}

static const char *pp_lexer_splice_newline(const char *source)
{
    if (*source != '\\')
        return nullptr;

    const char *newline = source + 1;
    while (*newline == ' ' || *newline == '\t' || *newline == '\v' || *newline == '\f')
        newline++;

    return *newline == '\n' ? newline : nullptr;
}

static bool pp_lexer_skip_splice(struct pp_lexer *ctx)
{
    const char *newline = pp_lexer_splice_newline(ctx->source);
    if (newline == nullptr)
        return false;

    ctx->source = newline;
    pp_lexer_match(ctx);
    return true;
}

static bool pp_lexer_next_splice(struct pp_lexer *ctx)
{
    const char *newline = pp_lexer_splice_newline(ctx->source);
    if (newline != nullptr && newline != ctx->source + 1)
        report_warning(&ctx->driver->report, ctx->Loc, "backslash and newline separated by space");

    return pp_lexer_skip_splice(ctx);
}

static struct sv pp_lexer_literal_lexeme(struct pp_lexer *ctx, struct pp_lexer_mark *mark)
{
    const char *src = mark->source;
    const char *end = ctx->source;

    if (ctx->Loc.line == mark->Loc.line)
        return sv_new(src, end - src);

    struct arena arena;
    arena_init(&arena);

    char *new = arena_bump(&arena, end - src);
    char *dst = new;

    while (src < end) {
        const char *newline = pp_lexer_splice_newline(src);
        if (newline != nullptr) {
            src = newline + 1;
            continue;
        }

        *dst++ = *src++;
    }

    struct sv spelling = sv_new(new, dst - new);
    const char *data = intern_sv(&ctx->driver->intern, spelling);

    arena_dispose(&arena);
    return sv_new(data, spelling.size);
}

static void pp_lexer_literal(struct pp_lexer *ctx, struct pp_token *token, struct pp_lexer_mark *mark,
                             enum pp_token_kind kind)
{
    struct sv lexeme = pp_lexer_literal_lexeme(ctx, mark);
    pp_token_init(token, kind, mark->Loc, lexeme, ctx->space, ctx->newline);
}

static void pp_lexer_line_comment(struct pp_lexer *ctx)
{
    const char *end = ctx->source + 2;
    while (*end != '\n' && *end != '\0')
        end++;

    pp_lexer_advance(ctx, end);
}

static bool pp_lexer_block_comment(struct pp_lexer *ctx)
{
    const char *end = ctx->source + 2;

    while (*end != '\0') {
        if (end[0] == '*' && end[1] == '/') {
            pp_lexer_advance(ctx, end + 2);
            return true;
        }

        if (*end == '\n') {
            pp_lexer_advance(ctx, end);
            pp_lexer_match(ctx);
        }

        end++;
    }

    pp_lexer_advance(ctx, end);
    return false;
}

static bool is_digit(char c)
{
    return '0' <= c && c <= '9';
}

static bool is_nondigit(char c)
{
    return c == '_' || ('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z');
}

static bool is_exponent(char c)
{
    return c == 'e' || c == 'E' || c == 'p' || c == 'P';
}

static void pp_lexer_skip_number(struct pp_lexer *ctx)
{
    pp_lexer_match(ctx);

    while (true) {
        if (is_exponent(ctx->source[0]) && (ctx->source[1] == '+' || ctx->source[1] == '-')) {
            pp_lexer_match(ctx);
            pp_lexer_match(ctx);
            continue;
        }

        if (ctx->source[0] == '\'' && (is_digit(ctx->source[1]) || is_nondigit(ctx->source[1]))) {
            pp_lexer_match(ctx);
            pp_lexer_match(ctx);
            continue;
        }

        if (ctx->source[0] == '.' || is_digit(ctx->source[0]) || is_nondigit(ctx->source[0])) {
            pp_lexer_match(ctx);
            continue;
        }

        break;
    }
}

static void pp_lexer_next_number(struct pp_lexer *ctx, struct pp_token *token)
{
    struct pp_lexer_mark mark;
    pp_lexer_mark_init(ctx, &mark);

    pp_lexer_skip_number(ctx);
    pp_lexer_token(ctx, token, &mark, PP_NUMBER);
}

static bool is_character_constant(struct pp_lexer *ctx)
{
    if (ctx->source[0] == '\'')
        return true;

    if (ctx->source[0] == 'u' && ctx->source[1] == '\'')
        return true;

    if (ctx->source[0] == 'U' && ctx->source[1] == '\'')
        return true;

    if (ctx->source[0] == 'L' && ctx->source[1] == '\'')
        return true;

    if (ctx->source[0] == 'u' && ctx->source[1] == '8' && ctx->source[2] == '\'')
        return true;

    return false;
}

static void pp_lexer_next_character(struct pp_lexer *ctx, struct pp_token *token)
{
    struct pp_lexer_mark mark;
    pp_lexer_mark_init(ctx, &mark);

    if (ctx->source[0] == 'u') {
        pp_lexer_match(ctx);
        if (ctx->source[0] == '8') {
            pp_lexer_match(ctx);
        }
    } else if (ctx->source[0] == 'U' || ctx->source[0] == 'L') {
        pp_lexer_match(ctx);
    }

    pp_lexer_match(ctx);
    if (ctx->source[0] == '\'') {
        report_error(&ctx->driver->report, ctx->Loc, "empty character constant");
    }

    while (ctx->source[0] != '\'') {
        if (ctx->source[0] == '\\' && pp_lexer_next_splice(ctx))
            continue;

        if (ctx->source[0] == '\0' || ctx->source[0] == '\n') {
            report_error(&ctx->driver->report, ctx->Loc, "missing terminating ' character");
            break;
        }

        if (ctx->source[0] == '\\') {
            pp_lexer_match(ctx);
            pp_lexer_match(ctx);
        } else {
            pp_lexer_match(ctx);
        }
    }

    pp_lexer_match(ctx);
    pp_lexer_literal(ctx, token, &mark, PP_CHAR);
}

static bool is_string_literal(struct pp_lexer *ctx)
{
    if (ctx->source[0] == '"')
        return true;

    if (ctx->source[0] == 'u' && ctx->source[1] == '"')
        return true;

    if (ctx->source[0] == 'U' && ctx->source[1] == '"')
        return true;

    if (ctx->source[0] == 'L' && ctx->source[1] == '"')
        return true;

    if (ctx->source[0] == 'u' && ctx->source[1] == '8' && ctx->source[2] == '"')
        return true;

    return false;
}

static void pp_lexer_next_string(struct pp_lexer *ctx, struct pp_token *token)
{
    struct pp_lexer_mark mark;
    pp_lexer_mark_init(ctx, &mark);

    if (ctx->source[0] == 'u') {
        pp_lexer_match(ctx);
        if (ctx->source[0] == '8') {
            pp_lexer_match(ctx);
        }
    } else if (ctx->source[0] == 'U' || ctx->source[0] == 'L') {
        pp_lexer_match(ctx);
    }

    pp_lexer_match(ctx);

    while (ctx->source[0] != '"') {
        if (ctx->source[0] == '\\' && pp_lexer_next_splice(ctx))
            continue;

        if (ctx->source[0] == '\0' || ctx->source[0] == '\n') {
            report_error(&ctx->driver->report, ctx->Loc, "missing terminating \" character");
            break;
        }

        if (ctx->source[0] == '\\') {
            pp_lexer_match(ctx);
            pp_lexer_match(ctx);
        } else {
            pp_lexer_match(ctx);
        }
    }

    pp_lexer_match(ctx);
    pp_lexer_literal(ctx, token, &mark, PP_STRING);
}

static void pp_lexer_skip_literal(struct pp_lexer *ctx)
{
    char quote = ctx->source[0];
    pp_lexer_match(ctx);

    while (ctx->source[0] != quote) {
        if (ctx->source[0] == '\\' && pp_lexer_skip_splice(ctx))
            continue;

        if (ctx->source[0] == '\0' || ctx->source[0] == '\n')
            return;

        if (ctx->source[0] == '\\')
            pp_lexer_match(ctx);

        pp_lexer_match(ctx);
    }

    pp_lexer_match(ctx);
}

static enum pp_token_kind pp_lexer_keyword(struct sv lexeme)
{
    switch (lexeme.data[0]) {
    case '_':
        if (!sv_strcmp(lexeme, sv("_Pragma")))
            return PP_MACRO_PRAGMA;
        if (!sv_strcmp(lexeme, sv("__BASE_FILE__")))
            return PP_MACRO_BASE_FILE;
        if (!sv_strcmp(lexeme, sv("__COUNTER__")))
            return PP_MACRO_COUNTER;
        if (!sv_strcmp(lexeme, sv("__DATE__")))
            return PP_MACRO_DATE;
        if (!sv_strcmp(lexeme, sv("__FILE__")))
            return PP_MACRO_FILE;
        if (!sv_strcmp(lexeme, sv("__FILE_NAME__")))
            return PP_MACRO_FILE_NAME;
        if (!sv_strcmp(lexeme, sv("__INCLUDE_LEVEL__")))
            return PP_MACRO_INCLUDE_LEVEL;
        if (!sv_strcmp(lexeme, sv("__LINE__")))
            return PP_MACRO_LINE;
        if (!sv_strcmp(lexeme, sv("__TIME__")))
            return PP_MACRO_TIME;
        if (!sv_strcmp(lexeme, sv("__TIMESTAMP__")))
            return PP_MACRO_TIMESTAMP;
        if (!sv_strcmp(lexeme, sv("__has_builtin")))
            return PP_MACRO_HAS_BUILTIN;
        if (!sv_strcmp(lexeme, sv("__has_c_attribute")))
            return PP_MACRO_HAS_C_ATTRIBUTE;
        if (!sv_strcmp(lexeme, sv("__has_constexpr_builtin")))
            return PP_MACRO_HAS_CONSTEXPR_BUILTIN;
        if (!sv_strcmp(lexeme, sv("__has_embed")))
            return PP_MACRO_HAS_EMBED;
        if (!sv_strcmp(lexeme, sv("__has_extension")))
            return PP_MACRO_HAS_EXTENSION;
        if (!sv_strcmp(lexeme, sv("__has_include")))
            return PP_MACRO_HAS_INCLUDE;
        if (!sv_strcmp(lexeme, sv("__has_include_next")))
            return PP_MACRO_HAS_INCLUDE_NEXT;
        if (!sv_strcmp(lexeme, sv("__if_empty__")))
            return PP_IF_EMPTY;
        if (!sv_strcmp(lexeme, sv("__limit__")))
            return PP_LIMIT;
        if (!sv_strcmp(lexeme, sv("__prefix__")))
            return PP_PREFIX;
        if (!sv_strcmp(lexeme, sv("__suffix__")))
            return PP_SUFFIX;
        if (!sv_strcmp(lexeme, sv("__VA_ARGS__")))
            return PP_VA_ARGS;
        if (!sv_strcmp(lexeme, sv("__VA_OPT__")))
            return PP_VA_OPT;
        break;

    case 'd':
        if (!sv_strcmp(lexeme, sv("define")))
            return PP_DEFINE;
        if (!sv_strcmp(lexeme, sv("defined")))
            return PP_DEFINED;
        break;

    case 'e':
        if (!sv_strcmp(lexeme, sv("elif")))
            return PP_ELIF;
        if (!sv_strcmp(lexeme, sv("elifdef")))
            return PP_ELIFDEF;
        if (!sv_strcmp(lexeme, sv("elifndef")))
            return PP_ELIFNDEF;
        if (!sv_strcmp(lexeme, sv("else")))
            return PP_ELSE;
        if (!sv_strcmp(lexeme, sv("endif")))
            return PP_ENDIF;
        if (!sv_strcmp(lexeme, sv("embed")))
            return PP_EMBED;
        if (!sv_strcmp(lexeme, sv("error")))
            return PP_ERROR;
        break;

    case 'f':
        if (!sv_strcmp(lexeme, sv("false")))
            return PP_FALSE;
        break;

    case 'i':
        if (!sv_strcmp(lexeme, sv("if")))
            return PP_IF;
        if (!sv_strcmp(lexeme, sv("ifdef")))
            return PP_IFDEF;
        if (!sv_strcmp(lexeme, sv("ifndef")))
            return PP_IFNDEF;
        if (!sv_strcmp(lexeme, sv("include")))
            return PP_INCLUDE;
        if (!sv_strcmp(lexeme, sv("include_next")))
            return PP_INCLUDE_NEXT;
        if (!sv_strcmp(lexeme, sv("if_empty")))
            return PP_IF_EMPTY;
        break;

    case 'l':
        if (!sv_strcmp(lexeme, sv("line")))
            return PP_LINE;
        if (!sv_strcmp(lexeme, sv("limit")))
            return PP_LIMIT;
        break;

    case 'p':
        if (!sv_strcmp(lexeme, sv("pragma")))
            return PP_PRAGMA;
        if (!sv_strcmp(lexeme, sv("prefix")))
            return PP_PREFIX;
        break;

    case 's':
        if (!sv_strcmp(lexeme, sv("suffix")))
            return PP_SUFFIX;
        break;

    case 't':
        if (!sv_strcmp(lexeme, sv("true")))
            return PP_TRUE;
        break;

    case 'u':
        if (!sv_strcmp(lexeme, sv("undef")))
            return PP_UNDEF;
        break;

    case 'w':
        if (!sv_strcmp(lexeme, sv("warning")))
            return PP_WARNING;
        break;
    }

    return PP_IDENT;
}

static void pp_lexer_skip_ident(struct pp_lexer *ctx)
{
    const char *end = ctx->source + 1;
    while (is_digit(*end) || is_nondigit(*end))
        end++;

    pp_lexer_advance(ctx, end);
}

static void pp_lexer_next_ident(struct pp_lexer *ctx, struct pp_token *token)
{
    struct pp_lexer_mark mark;
    pp_lexer_mark_init(ctx, &mark);

    pp_lexer_skip_ident(ctx);

    struct sv spelling = sv_new(mark.source, ctx->source - mark.source);
    const char *data = intern_sv(&ctx->driver->intern, spelling);

    struct sv lexeme = sv_new(data, spelling.size);
    enum pp_token_kind kind = pp_lexer_keyword(lexeme);

    pp_token_init(token, kind, mark.Loc, lexeme, ctx->space, ctx->newline);
}

static void pp_lexer_next_punct(struct pp_lexer *ctx, struct pp_token *token)
{
    struct pp_lexer_mark mark;
    pp_lexer_mark_init(ctx, &mark);

    switch (ctx->source[0]) {
    case '[':
        pp_lexer_match(ctx);
        pp_lexer_token(ctx, token, &mark, PP_L_SQUARE);
        break;

    case ']':
        pp_lexer_match(ctx);
        pp_lexer_token(ctx, token, &mark, PP_R_SQUARE);
        break;

    case '(':
        pp_lexer_match(ctx);
        pp_lexer_token(ctx, token, &mark, PP_L_PAREN);
        break;

    case ')':
        pp_lexer_match(ctx);
        pp_lexer_token(ctx, token, &mark, PP_R_PAREN);
        break;

    case '{':
        pp_lexer_match(ctx);
        pp_lexer_token(ctx, token, &mark, PP_L_BRACE);
        break;

    case '}':
        pp_lexer_match(ctx);
        pp_lexer_token(ctx, token, &mark, PP_R_BRACE);
        break;

    case ';':
        pp_lexer_match(ctx);
        pp_lexer_token(ctx, token, &mark, PP_SEMI);
        break;

    case ',':
        pp_lexer_match(ctx);
        pp_lexer_token(ctx, token, &mark, PP_COMMA);
        break;

    case '~':
        pp_lexer_match(ctx);
        pp_lexer_token(ctx, token, &mark, PP_TILDE);
        break;

    case '?':
        pp_lexer_match(ctx);
        pp_lexer_token(ctx, token, &mark, PP_QUESTION);
        break;

    case '!':
        pp_lexer_match(ctx);
        if (ctx->source[0] == '=') {
            pp_lexer_match(ctx);
            pp_lexer_token(ctx, token, &mark, PP_EXCL_EQUAL);
        } else {
            pp_lexer_token(ctx, token, &mark, PP_EXCL);
        }
        break;

    case ':':
        pp_lexer_match(ctx);
        if (ctx->source[0] == ':') {
            pp_lexer_match(ctx);
            pp_lexer_token(ctx, token, &mark, PP_COLON_COLON);
        } else {
            pp_lexer_token(ctx, token, &mark, PP_COLON);
        }
        break;

    case '/':
        pp_lexer_match(ctx);
        if (ctx->source[0] == '=') {
            pp_lexer_match(ctx);
            pp_lexer_token(ctx, token, &mark, PP_SLASH_EQUAL);
        } else {
            pp_lexer_token(ctx, token, &mark, PP_SLASH);
        }
        break;

    case '*':
        pp_lexer_match(ctx);
        if (ctx->source[0] == '=') {
            pp_lexer_match(ctx);
            pp_lexer_token(ctx, token, &mark, PP_STAR_EQUAL);
        } else {
            pp_lexer_token(ctx, token, &mark, PP_STAR);
        }
        break;

    case '%':
        pp_lexer_match(ctx);
        if (ctx->source[0] == '=') {
            pp_lexer_match(ctx);
            pp_lexer_token(ctx, token, &mark, PP_PERCENT_EQUAL);
        } else {
            pp_lexer_token(ctx, token, &mark, PP_PERCENT);
        }
        break;

    case '=':
        pp_lexer_match(ctx);
        if (ctx->source[0] == '=') {
            pp_lexer_match(ctx);
            pp_lexer_token(ctx, token, &mark, PP_EQUAL_EQUAL);
        } else {
            pp_lexer_token(ctx, token, &mark, PP_EQUAL);
        }
        break;

    case '^':
        pp_lexer_match(ctx);
        if (ctx->source[0] == '=') {
            pp_lexer_match(ctx);
            pp_lexer_token(ctx, token, &mark, PP_CARET_EQUAL);
        } else {
            pp_lexer_token(ctx, token, &mark, PP_CARET);
        }
        break;

    case '|':
        pp_lexer_match(ctx);
        if (ctx->source[0] == '|') {
            pp_lexer_match(ctx);
            pp_lexer_token(ctx, token, &mark, PP_PIPE_PIPE);
        } else if (ctx->source[0] == '=') {
            pp_lexer_match(ctx);
            pp_lexer_token(ctx, token, &mark, PP_PIPE_EQUAL);
        } else {
            pp_lexer_token(ctx, token, &mark, PP_PIPE);
        }
        break;

    case '+':
        pp_lexer_match(ctx);
        if (ctx->source[0] == '+') {
            pp_lexer_match(ctx);
            pp_lexer_token(ctx, token, &mark, PP_PLUS_PLUS);
        } else if (ctx->source[0] == '=') {
            pp_lexer_match(ctx);
            pp_lexer_token(ctx, token, &mark, PP_PLUS_EQUAL);
        } else {
            pp_lexer_token(ctx, token, &mark, PP_PLUS);
        }
        break;

    case '&':
        pp_lexer_match(ctx);
        if (ctx->source[0] == '&') {
            pp_lexer_match(ctx);
            pp_lexer_token(ctx, token, &mark, PP_AMP_AMP);
        } else if (ctx->source[0] == '=') {
            pp_lexer_match(ctx);
            pp_lexer_token(ctx, token, &mark, PP_AMP_EQUAL);
        } else {
            pp_lexer_token(ctx, token, &mark, PP_AMP);
        }
        break;

    case '#':
        pp_lexer_match(ctx);
        if (ctx->source[0] == '#') {
            pp_lexer_match(ctx);
            pp_lexer_token(ctx, token, &mark, PP_HASH_HASH);
        } else {
            pp_lexer_token(ctx, token, &mark, PP_HASH);
        }
        break;

    case '-':
        pp_lexer_match(ctx);
        if (ctx->source[0] == '>') {
            pp_lexer_match(ctx);
            pp_lexer_token(ctx, token, &mark, PP_ARROW);
        } else if (ctx->source[0] == '-') {
            pp_lexer_match(ctx);
            pp_lexer_token(ctx, token, &mark, PP_MINUS_MINUS);
        } else if (ctx->source[0] == '=') {
            pp_lexer_match(ctx);
            pp_lexer_token(ctx, token, &mark, PP_MINUS_EQUAL);
        } else {
            pp_lexer_token(ctx, token, &mark, PP_MINUS);
        }
        break;

    case '.':
        pp_lexer_match(ctx);
        if (ctx->source[0] == '.' && ctx->source[1] == '.') {
            pp_lexer_match(ctx);
            pp_lexer_match(ctx);
            pp_lexer_token(ctx, token, &mark, PP_ELLIPSIS);
        } else {
            pp_lexer_token(ctx, token, &mark, PP_PERIOD);
        }
        break;

    case '>':
        pp_lexer_match(ctx);
        if (ctx->source[0] == '>') {
            pp_lexer_match(ctx);
            if (ctx->source[0] == '=') {
                pp_lexer_match(ctx);
                pp_lexer_token(ctx, token, &mark, PP_GREATER_GREATER_EQUAL);
            } else {
                pp_lexer_token(ctx, token, &mark, PP_GREATER_GREATER);
            }
        } else if (ctx->source[0] == '=') {
            pp_lexer_match(ctx);
            pp_lexer_token(ctx, token, &mark, PP_GREATER_EQUAL);
        } else {
            pp_lexer_token(ctx, token, &mark, PP_GREATER);
        }
        break;

    case '<':
        pp_lexer_match(ctx);
        if (ctx->source[0] == '<') {
            pp_lexer_match(ctx);
            if (ctx->source[0] == '=') {
                pp_lexer_match(ctx);
                pp_lexer_token(ctx, token, &mark, PP_LESS_LESS_EQUAL);
            } else {
                pp_lexer_token(ctx, token, &mark, PP_LESS_LESS);
            }
        } else if (ctx->source[0] == '=') {
            pp_lexer_match(ctx);
            pp_lexer_token(ctx, token, &mark, PP_LESS_EQUAL);
        } else {
            pp_lexer_token(ctx, token, &mark, PP_LESS);
        }
        break;

    case '`':
        pp_lexer_match(ctx);
        pp_lexer_token(ctx, token, &mark, PP_QUOTE);
        break;

    default:
        pp_lexer_match(ctx);
        pp_lexer_token(ctx, token, &mark, PP_UNKNOWN);
        break;
    }
}

bool pp_lexer_next(struct pp_lexer *ctx, struct pp_token *token)
{
    while (true) {
        switch (ctx->source[0]) {
        case '\0': {
            struct pp_lexer_mark mark;
            pp_lexer_mark_init(ctx, &mark);
            pp_lexer_token(ctx, token, &mark, PP_EOL);
            return false;
        }

        case '\n': {
            ctx->newline = true;
            struct pp_lexer_mark mark;
            pp_lexer_mark_init(ctx, &mark);
            pp_lexer_match(ctx);
            pp_lexer_token(ctx, token, &mark, PP_EOL);
            return true;
        }

        case ' ':
        case '\t':
        case '\v':
        case '\f':
        case '\r':
            ctx->space = true;
            pp_lexer_space(ctx);
            continue;

        case '\\':
            if (pp_lexer_next_splice(ctx))
                continue;

            pp_lexer_next_punct(ctx, token);
            break;

        case '/':
            if (ctx->source[1] == '/') {
                ctx->space = true;
                pp_lexer_line_comment(ctx);
                continue;
            }

            if (ctx->source[1] == '*') {
                ctx->space = true;

                if (!pp_lexer_block_comment(ctx))
                    report_error(&ctx->driver->report, ctx->Loc, "unterminated /* comment");

                continue;
            }

            pp_lexer_next_punct(ctx, token);
            break;

        case '0':
        case '1':
        case '2':
        case '3':
        case '4':
        case '5':
        case '6':
        case '7':
        case '8':
        case '9':
            pp_lexer_next_number(ctx, token);
            break;

        case '_':
        case 'A':
        case 'B':
        case 'C':
        case 'D':
        case 'E':
        case 'F':
        case 'G':
        case 'H':
        case 'I':
        case 'J':
        case 'K':
        case 'L':
        case 'M':
        case 'N':
        case 'O':
        case 'P':
        case 'Q':
        case 'R':
        case 'S':
        case 'T':
        case 'U':
        case 'V':
        case 'W':
        case 'X':
        case 'Y':
        case 'Z':
        case 'a':
        case 'b':
        case 'c':
        case 'd':
        case 'e':
        case 'f':
        case 'g':
        case 'h':
        case 'i':
        case 'j':
        case 'k':
        case 'l':
        case 'm':
        case 'n':
        case 'o':
        case 'p':
        case 'q':
        case 'r':
        case 's':
        case 't':
        case 'u':
        case 'v':
        case 'w':
        case 'x':
        case 'y':
        case 'z':
            if (is_string_literal(ctx)) {
                pp_lexer_next_string(ctx, token);
                break;
            }

            if (is_character_constant(ctx)) {
                pp_lexer_next_character(ctx, token);
                break;
            }

            pp_lexer_next_ident(ctx, token);
            break;

        case '\"':
            pp_lexer_next_string(ctx, token);
            break;

        case '\'':
            pp_lexer_next_character(ctx, token);
            break;

        default:
            pp_lexer_next_punct(ctx, token);
            break;
        }

        ctx->space = false;
        ctx->newline = false;
        return true;
    }
}

void pp_lexer_skip(struct pp_lexer *ctx)
{
    while (true) {
        switch (ctx->source[0]) {
        case '\0':
            return;

        case '\n':
            ctx->newline = true;
            pp_lexer_match(ctx);
            continue;

        case ' ':
        case '\t':
        case '\v':
        case '\f':
        case '\r':
            pp_lexer_space(ctx);
            continue;

        case '\\':
            if (pp_lexer_skip_splice(ctx))
                continue;

            pp_lexer_match(ctx);
            break;

        case '/':
            if (ctx->source[1] == '/') {
                pp_lexer_line_comment(ctx);
                continue;
            }

            if (ctx->source[1] == '*') {
                pp_lexer_block_comment(ctx);
                continue;
            }

            pp_lexer_match(ctx);
            break;

        case '#':
            if (ctx->newline)
                return;

            pp_lexer_match(ctx);
            break;

        case '\"':
        case '\'':
            pp_lexer_skip_literal(ctx);
            break;

        default:
            if (is_digit(ctx->source[0])) {
                pp_lexer_skip_number(ctx);
            } else if (is_nondigit(ctx->source[0])) {
                pp_lexer_skip_ident(ctx);
            } else {
                pp_lexer_match(ctx);
            }
            break;
        }

        ctx->newline = false;
    }
}

static bool pp_lexer_stream_next(struct pp_stream *stream, struct pp_token *token)
{
    auto lexer = container_of(stream, struct pp_lexer, stream);
    return pp_lexer_next(lexer, token);
}

void pp_lexer_init(struct pp_lexer *ctx, struct driver *driver, struct source *source)
{
    ctx->space = false;
    ctx->newline = true;
    ctx->driver = driver;
    ctx->source = (const char *)source->content;

    InitSrcLoc(&ctx->Loc, source->path, ctx->source);
    pp_stream_init(&ctx->stream, pp_lexer_stream_next);
}

void pp_lexer_lineno(struct pp_lexer *ctx, int lineno)
{
    ctx->Loc.line = lineno - 1;
}

void pp_lexer_filename(struct pp_lexer *ctx, const char *filename)
{
    ctx->Loc.path = filename;
    ctx->Loc.column = 1;
}

void pp_embed_params_init(struct pp_embed_params *new)
{
    new->num_limits = 0;
    new->has_limit = false;
    new->has_prefix = false;
    new->has_suffix = false;
    new->has_if_empty = false;

    INIT_LIST_HEAD(&new->prefix_tokens);
    INIT_LIST_HEAD(&new->suffix_tokens);
    INIT_LIST_HEAD(&new->if_empty_tokens);
}

static bool pp_embed_stream_next(struct pp_stream *stream, struct pp_token *token)
{
    auto embed = container_of(stream, struct pp_embed, stream);
    return pp_embed_next(embed, token);
}

void pp_embed_init(struct pp_embed *ctx, struct driver *driver, struct source *source, struct pp_embed_params *params)
{
    ctx->params = params;
    ctx->driver = driver;
    ctx->report = &driver->report;
    ctx->source = source->content;
    ctx->num_bytes = source->num_bytes;

    arena_init(&ctx->arena);
    InitSrcLoc(&ctx->Loc, source->path, (const char *)ctx->source);

    ctx->is_first = true;
    ctx->is_comma = false;
    ctx->read_bytes = 0;

    pp_buffer_init(&ctx->prefix, &params->prefix_tokens);
    pp_buffer_init(&ctx->suffix, &params->suffix_tokens);
    pp_buffer_init(&ctx->empty, &params->if_empty_tokens);

    pp_stream_init(&ctx->stream, pp_embed_stream_next);
}

static bool pp_embed_next_token(struct pp_embed *ctx, struct pp_token *token)
{
    if (!ctx->num_bytes)
        return pp_buffer_next(&ctx->empty, token);

    if (pp_buffer_next(&ctx->prefix, token))
        return true;

    if (ctx->read_bytes >= ctx->num_bytes)
        return pp_buffer_next(&ctx->suffix, token);

    if (ctx->is_comma) {
        ctx->is_comma = false;
        pp_token_init(token, PP_COMMA, ctx->Loc, sv(","), false, false);
        return true;
    }

    ctx->is_comma = true;
    ctx->Loc.column++;

    unsigned char current = ctx->source[ctx->read_bytes++];

    char digits[sizeof "255"];
    fcc_snprintf(digits, sizeof digits, "%u", current);

    struct sv number = sv_from(digits);
    const char *data = intern_sv(&ctx->driver->intern, number);

    struct sv lexeme = sv_new(data, number.size);
    pp_token_init(token, PP_NUMBER, ctx->Loc, lexeme, true, false);
    return true;
}

bool pp_embed_next(struct pp_embed *ctx, struct pp_token *token)
{
    if (pp_embed_next_token(ctx, token)) {
        token->newline = ctx->is_first;
        ctx->is_first = false;
        return true;
    }

    arena_dispose(&ctx->arena);
    return false;
}
