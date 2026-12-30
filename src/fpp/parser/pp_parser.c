#include "pp_parser.h"

#include "pp_parser_stmt.h"

#include <assert.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

static int octval(int c)
{
    if ('0' <= c && c <= '7')
        return c - '0';

    return -1;
}

static int hexval(int c)
{
    if ('0' <= c && c <= '9')
        return c - '0';

    if ('a' <= c && c <= 'f')
        return (c - 'a') + 10;

    if ('A' <= c && c <= 'F')
        return (c - 'A') + 10;

    return -1;
}

static struct sv sv_string_prefix(struct sv s)
{
    if (s.size >= 2 && s.data[0] == 'u' && s.data[1] == '8')
        return sv_slice(s, 2, s.size);

    if (s.size >= 1 && (s.data[0] == 'u' || s.data[0] == 'U' || s.data[0] == 'L'))
        return sv_slice(s, 1, s.size);

    return s;
}

static struct sv sv_strip(struct sv s, char c)
{
    if (s.size > 0 && s.data[0] == c)
        s = sv_slice(s, 1, s.size);

    if (s.size > 0 && s.data[s.size - 1] == c)
        s = sv_slice(s, 0, s.size - 1);

    return s;
}

struct sv sv_string_literal(struct sv s)
{
    s = sv_string_prefix(s);
    return sv_strip(s, '"');
}

static struct sv sv_character_literal(struct sv s)
{
    s = sv_string_prefix(s);
    return sv_strip(s, '\'');
}

int sv_strtoc(struct sv s)
{
    s = sv_character_literal(s);

    const char *p = s.data;
    const char *end = s.data + s.size;

    char c = *p++;
    if (c != '\\')
        return c;

    char e = *p++;
    switch (e) {
    case '\\':
        return '\\';
    case '\"':
        return '"';
    case '\'':
        return '\'';
    case 'a':
        return '\a';
    case 'b':
        return '\b';
    case 'f':
        return '\f';
    case 'n':
        return '\n';
    case 'r':
        return '\r';
    case 't':
        return '\t';
    case 'v':
        return '\v';
    case '?':
        return '\?';

    case 'x': {
        int num = 0;
        for (int i = 0; i < 2; i++) {
            if (p >= end || hexval(*p) < 0)
                break;

            num = (num << 4) | hexval(*p++);
        }

        return num & 0xFF;
    }

    case '0':
    case '1':
    case '2':
    case '3':
    case '4':
    case '5':
    case '6':
    case '7': {
        int num = octval(e);
        for (int i = 0; i < 3; i++) {
            if (p >= end || octval(*p) < 0)
                break;

            num = (num << 3) | octval(*p++);
        }

        return num & 0xFF;
    }

    default:
        return e;
    }
}

void macro_init(struct macro *ctx, const char *name)
{
    ctx->kind = MACRO_OBJECT;
    ctx->name = name;
    ctx->usable = true;
    ctx->is_builtin = false;
    INIT_LIST_HEAD(&ctx->tokens);
}

void fn_macro_init(struct fn_macro *ctx, const char *name)
{
    ctx->kind = MACRO_FUNCTION;
    ctx->name = name;
    ctx->usable = true;
    ctx->is_builtin = false;
    ctx->va_args = nullptr;

    INIT_LIST_HEAD(&ctx->tokens);
    INIT_LIST_HEAD(&ctx->params);
}

bool fn_macro_exist(struct fn_macro *fn, const char *name)
{
    struct pp_token *it;
    list_for_each_entry (it, &fn->params, node) {
        if (it->lexeme.data == name)
            return true;
    }

    if (name == fn->va_args)
        return true;

    return false;
}

struct macro *macro_put(struct pp_parser *ctx, struct macro *m)
{
    struct macro *it;
    hash_for_each_possible (ctx->macros, it, node, (uintptr_t)m->name) {
        if (it->name == m->name)
            return it;
    }

    hash_add(ctx->macros, &m->node, (uintptr_t)m->name);
    return nullptr;
}

struct macro *macro_get(struct pp_parser *ctx, const char *name)
{
    struct macro *it;
    hash_for_each_possible (ctx->macros, it, node, (uintptr_t)name) {
        if (it->name == name)
            return it;
    }

    return nullptr;
}

static int fn_macro_indexof(struct fn_macro *fn, const char *name)
{
    size_t i = 0;
    struct pp_token *it;

    list_for_each_entry (it, &fn->params, node) {
        if (it->lexeme.data == name)
            return i;

        i++;
    }

    return i;
}

static bool fn_macro_equals(struct fn_macro *a, struct fn_macro *b)
{
    if (list_count_nodes(&a->params) != list_count_nodes(&b->params))
        return false;

    auto i = list_first_entry(&a->tokens, struct pp_token, node);
    auto j = list_first_entry(&b->tokens, struct pp_token, node);

    while (!list_entry_is_head(i, &a->tokens, node) && !list_entry_is_head(j, &b->tokens, node)) {
        if (fn_macro_indexof(a, i->lexeme.data) != fn_macro_indexof(b, j->lexeme.data))
            return false;

        i = list_next_entry(i, node);
        j = list_next_entry(j, node);
    }

    return list_entry_is_head(i, &a->tokens, node) && list_entry_is_head(j, &b->tokens, node);
}

bool macro_equals(struct macro *a, struct macro *b)
{
    if (a->kind != b->kind)
        return false;

    if (a->kind != MACRO_FUNCTION)
        return pp_tokens_equals(&a->tokens, &b->tokens);

    auto fa = container_of(a, struct fn_macro, macro);
    auto fb = container_of(b, struct fn_macro, macro);
    return fn_macro_equals(fa, fb);
}

struct macro_arg *macro_arg_new(struct arena *arena, const char *name)
{
    struct macro_arg *ctx = arena_bump(arena, sizeof *ctx);
    ctx->name = name;
    ctx->is_expanded = false;
    INIT_LIST_HEAD(&ctx->unexpand);
    INIT_LIST_HEAD(&ctx->expanded);
    return ctx;
}

struct macro_arg *macro_args_get(struct list_head *args, const char *name)
{
    struct macro_arg *it;
    list_for_each_entry (it, args, node) {
        if (it->name == name)
            return it;
    }

    return nullptr;
}

static void pp_token_concat(struct pp_macro *ctx, struct pp_token *token, struct pp_token *append)
{
    struct sv lhs = token->lexeme;
    struct sv rhs = append->lexeme;

    size_t len = lhs.size + rhs.size;
    char *concat = arena_bump(ctx->arena, len);

    memcpy(concat, lhs.data, lhs.size);
    memcpy(concat + lhs.size, rhs.data, rhs.size);

    struct sv spelling = sv_new(concat, len);
    const char *source = intern_sv(&ctx->driver->intern, spelling);

    struct pp_lexer lexer = {
        .driver = ctx->driver,
        .source = source,
        .Loc = token->Loc,
    };

    struct pp_token new;
    pp_lexer_next(&lexer, &new);

    token->kind = new.kind;
    token->lexeme = new.lexeme;
}

static bool pp_macro_stream_next(struct pp_stream *stream, struct pp_token *token)
{
    auto macro = container_of(stream, struct pp_macro, stream);
    return pp_macro_next(macro, token);
}

struct pp_macro *pp_macro_new(struct arena *arena, struct driver *driver, struct macro *macro,
                              struct list_head *expanded)
{
    struct pp_macro *new = arena_bump(arena, sizeof *new);

    new->m = macro;
    new->arena = arena;
    new->driver = driver;

    macro->usable = false;
    pp_buffer_init(&new->buffer, expanded);
    pp_stream_init(&new->stream, pp_macro_stream_next);

    return new;
}

bool pp_macro_next(struct pp_macro *ctx, struct pp_token *token)
{
    if (!pp_buffer_next(&ctx->buffer, token)) {
        ctx->m->usable = true;
        return false;
    }

    struct pp_token hash;
    while (pp_buffer_peek(&ctx->buffer, &hash) && pp_token_is(&hash, PP_HASH_HASH) && hash.pasting) {
        pp_buffer_next(&ctx->buffer, &hash);

        struct pp_token append;
        pp_buffer_next(&ctx->buffer, &append);
        pp_token_concat(ctx, token, &append);
    }

    return true;
}

static struct macro *builtin_macro(struct pp_parser *ctx, struct sv macro)
{
    const char *name = intern_sv(&ctx->driver->intern, macro);

    struct macro *new = arena_bump(&ctx->arena, sizeof *new);
    macro_init(new, name);
    new->kind = MACRO_BUILTIN;
    new->is_builtin = true;
    macro_put(ctx, new);
    return new;
}

static void builtin_keyword_macro(struct pp_parser *ctx, struct sv macro)
{
    struct macro *new = builtin_macro(ctx, macro);
    new->usable = false;
}

static void predefine_tokens(struct pp_parser *ctx, struct list_head *tokens, struct sv text)
{
    const char *source = intern_sv(&ctx->driver->intern, text);

    struct pp_lexer lexer = {
        .space = false,
        .newline = false,
        .Loc = BuiltinLoc,
        .driver = ctx->driver,
        .source = source,
    };

    struct pp_token token;
    while (pp_lexer_next(&lexer, &token)) {
        if (pp_token_is(&token, PP_EOL))
            break;

        struct pp_token *new = pp_token_dup(&ctx->arena, &token);
        list_add_tail(&new->node, tokens);
    }
}

static void predefine_macro(struct pp_parser *ctx, struct sv macro, struct sv value, bool is_builtin)
{
    const char *name = intern_sv(&ctx->driver->intern, macro);

    struct macro *new = arena_bump(&ctx->arena, sizeof *new);
    macro_init(new, name);
    new->is_builtin = is_builtin;

    predefine_tokens(ctx, &new->tokens, value);
    macro_put(ctx, new);
}

static void predefine_fn_macro(struct pp_parser *ctx, struct sv macro, struct sv value)
{
    const char *name = intern_sv(&ctx->driver->intern, macro);

    struct fn_macro *new = arena_bump(&ctx->arena, sizeof *new);
    fn_macro_init(new, name);

    new->is_builtin = true;
    new->va_args = intern_sv(&ctx->driver->intern, sv("__VA_ARGS__"));

    predefine_tokens(ctx, &new->tokens, value);
    macro_put(ctx, &new->macro);
}

static void pp_parser_init_time(struct pp_parser *ctx)
{
    if (!sv_empty(ctx->date))
        return;

    time_t now = time(nullptr);

    struct tm tm;
    localtime_r(&now, &tm);

    char datebuf[100];
    strftime(datebuf, sizeof(datebuf), "\"%b %e %Y\"", &tm);

    struct sv date = sv_from(datebuf);
    const char *date_data = intern_sv(&ctx->driver->intern, date);
    ctx->date = sv_new(date_data, date.size);

    char timebuf[100];
    strftime(timebuf, sizeof(timebuf), "\"%H:%M:%S\"", &tm);

    struct sv time_of_day = sv_from(timebuf);
    const char *time_data = intern_sv(&ctx->driver->intern, time_of_day);
    ctx->time = sv_new(time_data, time_of_day.size);
}

static void pp_parser_init_macro(struct pp_parser *ctx)
{
    hash_init(ctx->macros);

    builtin_macro(ctx, sv("__BASE_FILE__"));
    builtin_macro(ctx, sv("__COUNTER__"));
    builtin_macro(ctx, sv("__DATE__"));
    builtin_macro(ctx, sv("__FILE__"));
    builtin_macro(ctx, sv("__FILE_NAME__"));
    builtin_macro(ctx, sv("__INCLUDE_LEVEL__"));
    builtin_macro(ctx, sv("__LINE__"));
    builtin_macro(ctx, sv("__TIME__"));
    builtin_macro(ctx, sv("__TIMESTAMP__"));

    builtin_macro(ctx, sv("__has_builtin"));
    builtin_macro(ctx, sv("__has_c_attribute"));
    builtin_macro(ctx, sv("__has_constexpr_builtin"));
    builtin_macro(ctx, sv("__has_extension"));

    builtin_keyword_macro(ctx, sv("__has_embed"));
    builtin_keyword_macro(ctx, sv("__has_include_next"));
    builtin_keyword_macro(ctx, sv("__has_include"));

    predefine_macro(ctx, sv("__STDC__"), sv("1"), true);
    predefine_macro(ctx, sv("__STDC_EMBED_EMPTY__"), sv("2"), true);
    predefine_macro(ctx, sv("__STDC_EMBED_FOUND__"), sv("1"), true);
    predefine_macro(ctx, sv("__STDC_EMBED_NOT_FOUND__"), sv("0"), true);
    predefine_macro(ctx, sv("__STDC_HOSTED__"), sv("1"), true);
    predefine_macro(ctx, sv("__STDC_NO_THREADS__"), sv("1"), true);
    predefine_macro(ctx, sv("__STDC_NO_VLA__"), sv("1"), true);
    predefine_macro(ctx, sv("__STDC_UTF_16__"), sv("1"), true);
    predefine_macro(ctx, sv("__STDC_UTF_32__"), sv("1"), true);
    predefine_macro(ctx, sv("__STDC_VERSION__"), sv("202311L"), true);

    predefine_macro(ctx, sv("__ATOMIC_RELAXED"), sv("0"), true);
    predefine_macro(ctx, sv("__ATOMIC_CONSUME"), sv("1"), true);
    predefine_macro(ctx, sv("__ATOMIC_ACQUIRE"), sv("2"), true);
    predefine_macro(ctx, sv("__ATOMIC_RELEASE"), sv("3"), true);
    predefine_macro(ctx, sv("__ATOMIC_ACQ_REL"), sv("4"), true);
    predefine_macro(ctx, sv("__ATOMIC_SEQ_CST"), sv("5"), true);

    predefine_macro(ctx, sv("__CLANG_ATOMIC_BOOL_LOCK_FREE"), sv("2"), true);
    predefine_macro(ctx, sv("__CLANG_ATOMIC_CHAR_LOCK_FREE"), sv("2"), true);
    predefine_macro(ctx, sv("__CLANG_ATOMIC_CHAR8_T_LOCK_FREE"), sv("2"), true);
    predefine_macro(ctx, sv("__CLANG_ATOMIC_CHAR16_T_LOCK_FREE"), sv("2"), true);
    predefine_macro(ctx, sv("__CLANG_ATOMIC_CHAR32_T_LOCK_FREE"), sv("2"), true);
    predefine_macro(ctx, sv("__CLANG_ATOMIC_WCHAR_T_LOCK_FREE"), sv("2"), true);
    predefine_macro(ctx, sv("__CLANG_ATOMIC_SHORT_LOCK_FREE"), sv("2"), true);
    predefine_macro(ctx, sv("__CLANG_ATOMIC_INT_LOCK_FREE"), sv("2"), true);
    predefine_macro(ctx, sv("__CLANG_ATOMIC_LONG_LOCK_FREE"), sv("2"), true);
    predefine_macro(ctx, sv("__CLANG_ATOMIC_LLONG_LOCK_FREE"), sv("2"), true);
    predefine_macro(ctx, sv("__CLANG_ATOMIC_POINTER_LOCK_FREE"), sv("2"), true);

    predefine_macro(ctx, sv("__MEMORY_SCOPE_SYSTEM"), sv("0"), true);
    predefine_macro(ctx, sv("__MEMORY_SCOPE_DEVICE"), sv("1"), true);
    predefine_macro(ctx, sv("__MEMORY_SCOPE_WRKGRP"), sv("2"), true);
    predefine_macro(ctx, sv("__MEMORY_SCOPE_WVFRNT"), sv("3"), true);
    predefine_macro(ctx, sv("__MEMORY_SCOPE_SINGLE"), sv("4"), true);
    predefine_macro(ctx, sv("__MEMORY_SCOPE_CLUSTR"), sv("5"), true);

    predefine_macro(ctx, sv("__OPENCL_MEMORY_SCOPE_WORK_ITEM"), sv("0"), true);
    predefine_macro(ctx, sv("__OPENCL_MEMORY_SCOPE_WORK_GROUP"), sv("1"), true);
    predefine_macro(ctx, sv("__OPENCL_MEMORY_SCOPE_DEVICE"), sv("2"), true);
    predefine_macro(ctx, sv("__OPENCL_MEMORY_SCOPE_ALL_SVM_DEVICES"), sv("3"), true);
    predefine_macro(ctx, sv("__OPENCL_MEMORY_SCOPE_SUB_GROUP"), sv("4"), true);

    predefine_macro(ctx, sv("__clang__"), sv("1"), true);
    predefine_macro(ctx, sv("__clang_major__"), sv("23"), true);
    predefine_macro(ctx, sv("__clang_minor__"), sv("1"), true);
    predefine_macro(ctx, sv("__clang_patchlevel__"), sv("0"), true);
    predefine_macro(ctx, sv("__extension__"), sv(""), true);
    predefine_macro(ctx, sv("__FINITE_MATH_ONLY__"), sv("0"), true);
    predefine_macro(ctx, sv("__GNUC__"), sv("4"), true);
    predefine_macro(ctx, sv("__GNUC_MINOR__"), sv("2"), true);
    predefine_macro(ctx, sv("__GNUC_STDC_INLINE__"), sv("1"), true);
    predefine_macro(ctx, sv("__llvm__"), sv("1"), true);
    predefine_macro(ctx, sv("__LP64__"), sv("1"), true);
    predefine_macro(ctx, sv("__PRETTY_FUNCTION__"), sv("__func__"), true);
    predefine_macro(ctx, sv("_LP64"), sv("1"), true);

    // note: all currently supported targets are little-endian
    predefine_macro(ctx, sv("__BYTE_ORDER__"), sv("__ORDER_LITTLE_ENDIAN__"), true);
    predefine_macro(ctx, sv("__ORDER_BIG_ENDIAN__"), sv("4321"), true);
    predefine_macro(ctx, sv("__ORDER_LITTLE_ENDIAN__"), sv("1234"), true);
    predefine_macro(ctx, sv("__ORDER_PDP_ENDIAN__"), sv("3412"), true);

    predefine_macro(ctx, sv("__BITINT_MAXWIDTH__"), sv("128"), true);
    predefine_macro(ctx, sv("__BOOL_WIDTH__"), sv("1"), true);
    predefine_macro(ctx, sv("__CHAR_BIT__"), sv("8"), true);
    predefine_macro(ctx, sv("__INT_MAX__"), sv("2147483647"), true);
    predefine_macro(ctx, sv("__INT_WIDTH__"), sv("32"), true);
    predefine_macro(ctx, sv("__LLONG_WIDTH__"), sv("64"), true);
    predefine_macro(ctx, sv("__LONG_LONG_MAX__"), sv("9223372036854775807LL"), true);
    predefine_macro(ctx, sv("__LONG_MAX__"), sv("9223372036854775807L"), true);
    predefine_macro(ctx, sv("__LONG_WIDTH__"), sv("64"), true);
    predefine_macro(ctx, sv("__SCHAR_MAX__"), sv("127"), true);
    predefine_macro(ctx, sv("__SHRT_MAX__"), sv("32767"), true);
    predefine_macro(ctx, sv("__SHRT_WIDTH__"), sv("16"), true);

    predefine_macro(ctx, sv("__DECIMAL_DIG__"), sv("__LDBL_DECIMAL_DIG__"), true);
    predefine_macro(ctx, sv("__FLT_EVAL_METHOD__"), sv("0"), true);
    predefine_macro(ctx, sv("__FLT_RADIX__"), sv("2"), true);

    predefine_macro(ctx, sv("__FLT_DECIMAL_DIG__"), sv("9"), true);
    predefine_macro(ctx, sv("__FLT_DENORM_MIN__"), sv("1.40129846e-45F"), true);
    predefine_macro(ctx, sv("__FLT_DIG__"), sv("6"), true);
    predefine_macro(ctx, sv("__FLT_EPSILON__"), sv("1.19209290e-7F"), true);
    predefine_macro(ctx, sv("__FLT_HAS_DENORM__"), sv("1"), true);
    predefine_macro(ctx, sv("__FLT_HAS_INFINITY__"), sv("1"), true);
    predefine_macro(ctx, sv("__FLT_HAS_QUIET_NAN__"), sv("1"), true);
    predefine_macro(ctx, sv("__FLT_MANT_DIG__"), sv("24"), true);
    predefine_macro(ctx, sv("__FLT_MAX__"), sv("3.40282347e+38F"), true);
    predefine_macro(ctx, sv("__FLT_MAX_10_EXP__"), sv("38"), true);
    predefine_macro(ctx, sv("__FLT_MAX_EXP__"), sv("128"), true);
    predefine_macro(ctx, sv("__FLT_MIN__"), sv("1.17549435e-38F"), true);
    predefine_macro(ctx, sv("__FLT_MIN_10_EXP__"), sv("(-37)"), true);
    predefine_macro(ctx, sv("__FLT_MIN_EXP__"), sv("(-125)"), true);
    predefine_macro(ctx, sv("__FLT_NORM_MAX__"), sv("3.40282347e+38F"), true);

    predefine_macro(ctx, sv("__DBL_DECIMAL_DIG__"), sv("17"), true);
    predefine_macro(ctx, sv("__DBL_DENORM_MIN__"), sv("4.9406564584124654e-324"), true);
    predefine_macro(ctx, sv("__DBL_DIG__"), sv("15"), true);
    predefine_macro(ctx, sv("__DBL_EPSILON__"), sv("2.2204460492503131e-16"), true);
    predefine_macro(ctx, sv("__DBL_HAS_DENORM__"), sv("1"), true);
    predefine_macro(ctx, sv("__DBL_HAS_INFINITY__"), sv("1"), true);
    predefine_macro(ctx, sv("__DBL_HAS_QUIET_NAN__"), sv("1"), true);
    predefine_macro(ctx, sv("__DBL_MANT_DIG__"), sv("53"), true);
    predefine_macro(ctx, sv("__DBL_MAX__"), sv("1.7976931348623157e+308"), true);
    predefine_macro(ctx, sv("__DBL_MAX_10_EXP__"), sv("308"), true);
    predefine_macro(ctx, sv("__DBL_MAX_EXP__"), sv("1024"), true);
    predefine_macro(ctx, sv("__DBL_MIN__"), sv("2.2250738585072014e-308"), true);
    predefine_macro(ctx, sv("__DBL_MIN_10_EXP__"), sv("(-307)"), true);
    predefine_macro(ctx, sv("__DBL_MIN_EXP__"), sv("(-1021)"), true);
    predefine_macro(ctx, sv("__DBL_NORM_MAX__"), sv("1.7976931348623157e+308"), true);

    predefine_macro(ctx, sv("__FLT16_DECIMAL_DIG__"), sv("5"), true);
    predefine_macro(ctx, sv("__FLT16_DENORM_MIN__"), sv("5.9604644775390625e-8F16"), true);
    predefine_macro(ctx, sv("__FLT16_DIG__"), sv("3"), true);
    predefine_macro(ctx, sv("__FLT16_EPSILON__"), sv("9.765625e-4F16"), true);
    predefine_macro(ctx, sv("__FLT16_HAS_DENORM__"), sv("1"), true);
    predefine_macro(ctx, sv("__FLT16_HAS_INFINITY__"), sv("1"), true);
    predefine_macro(ctx, sv("__FLT16_HAS_QUIET_NAN__"), sv("1"), true);
    predefine_macro(ctx, sv("__FLT16_MANT_DIG__"), sv("11"), true);
    predefine_macro(ctx, sv("__FLT16_MAX__"), sv("6.5504e+4F16"), true);
    predefine_macro(ctx, sv("__FLT16_MAX_10_EXP__"), sv("4"), true);
    predefine_macro(ctx, sv("__FLT16_MAX_EXP__"), sv("16"), true);
    predefine_macro(ctx, sv("__FLT16_MIN__"), sv("6.103515625e-5F16"), true);
    predefine_macro(ctx, sv("__FLT16_MIN_10_EXP__"), sv("(-4)"), true);
    predefine_macro(ctx, sv("__FLT16_MIN_EXP__"), sv("(-13)"), true);
    predefine_macro(ctx, sv("__FLT16_NORM_MAX__"), sv("6.5504e+4F16"), true);

    if (!ctx->driver->math_errno)
        predefine_macro(ctx, sv("__NO_MATH_ERRNO__"), sv("1"), true);

    if (ctx->driver->char_unsigned)
        predefine_macro(ctx, sv("__CHAR_UNSIGNED__"), sv("1"), true);

    struct target *target = &ctx->driver->target;
    if (target_x86_64(target)) {
        predefine_macro(ctx, sv("__amd64__"), sv("1"), true);
        predefine_macro(ctx, sv("__amd64"), sv("1"), true);
        predefine_macro(ctx, sv("__CHAR16_TYPE__"), sv("unsigned short"), true);
        predefine_macro(ctx, sv("__CHAR32_TYPE__"), sv("unsigned int"), true);
        predefine_macro(ctx, sv("__PTRDIFF_TYPE__"), sv("long int"), true);
        predefine_macro(ctx, sv("__SIZE_TYPE__"), sv("long unsigned int"), true);
        predefine_macro(ctx, sv("__x86_64__"), sv("1"), true);
        predefine_macro(ctx, sv("__x86_64"), sv("1"), true);
    } else if (target_aarch64(target)) {
        predefine_macro(ctx, sv("__aarch64__"), sv("1"), true);
        predefine_macro(ctx, sv("__arm64__"), sv("1"), true);
        predefine_macro(ctx, sv("__arm64"), sv("1"), true);
        predefine_macro(ctx, sv("__CHAR16_TYPE__"), sv("unsigned short"), true);
        predefine_macro(ctx, sv("__CHAR32_TYPE__"), sv("unsigned int"), true);
        predefine_macro(ctx, sv("__PTRDIFF_TYPE__"), sv("long int"), true);
        predefine_macro(ctx, sv("__SIZE_TYPE__"), sv("long unsigned int"), true);
    } else {
        unreachable();
    }

    if (target_linux(target)) {
        predefine_macro(ctx, sv("__linux__"), sv("1"), true);
        predefine_macro(ctx, sv("__linux"), sv("1"), true);
        predefine_macro(ctx, sv("__STRICT_ANSI__"), sv("1"), true);
        predefine_macro(ctx, sv("__unix__"), sv("1"), true);
        predefine_macro(ctx, sv("__unix"), sv("1"), true);
        predefine_macro(ctx, sv("__USER_LABEL_PREFIX__"), sv(""), true);
        predefine_macro(ctx, sv("__WINT_TYPE__"), sv("unsigned int"), true);
        predefine_macro(ctx, sv("_DEFAULT_SOURCE"), sv("1"), true);
    } else if (target_darwin(target)) {
        predefine_macro(ctx, sv("__APPLE__"), sv("1"), true);
        predefine_macro(ctx, sv("__APPLE_CC__"), sv("6000"), true);
        predefine_macro(ctx, sv("__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__"), sv("260000"), true);
        predefine_macro(ctx, sv("__ENVIRONMENT_OS_VERSION_MIN_REQUIRED__"), sv("260000"), true);
        predefine_macro(ctx, sv("__MAC_OS_X_VERSION_MIN_REQUIRED"), sv("__ENVIRONMENT_OS_VERSION_MIN_REQUIRED__"),
                        true);
        predefine_macro(ctx, sv("__MACH__"), sv("1"), true);
        predefine_macro(ctx, sv("__USER_LABEL_PREFIX__"), sv("_"), true);
        predefine_macro(ctx, sv("__WINT_TYPE__"), sv("int"), true);
    } else {
        unreachable();
    }

    if (target_abi_aapcs64(target)) {
        predefine_macro(ctx, sv("__WCHAR_TYPE__"), sv("unsigned int"), true);
        predefine_macro(ctx, sv("__WCHAR_UNSIGNED__"), sv("1"), true);
    } else {
        predefine_macro(ctx, sv("__WCHAR_TYPE__"), sv("int"), true);
    }

    if (target_has_float128(target))
        predefine_macro(ctx, sv("__SIZEOF_FLOAT128__"), sv("16"), true);

    switch (target->bits_long_double) {
    case 64:
        predefine_macro(ctx, sv("__LDBL_DECIMAL_DIG__"), sv("17"), true);
        predefine_macro(ctx, sv("__LDBL_DENORM_MIN__"), sv("4.9406564584124654e-324L"), true);
        predefine_macro(ctx, sv("__LDBL_DIG__"), sv("15"), true);
        predefine_macro(ctx, sv("__LDBL_EPSILON__"), sv("2.2204460492503131e-16L"), true);
        predefine_macro(ctx, sv("__LDBL_HAS_DENORM__"), sv("1"), true);
        predefine_macro(ctx, sv("__LDBL_HAS_INFINITY__"), sv("1"), true);
        predefine_macro(ctx, sv("__LDBL_HAS_QUIET_NAN__"), sv("1"), true);
        predefine_macro(ctx, sv("__LDBL_MANT_DIG__"), sv("53"), true);
        predefine_macro(ctx, sv("__LDBL_MAX__"), sv("1.7976931348623157e+308L"), true);
        predefine_macro(ctx, sv("__LDBL_MAX_10_EXP__"), sv("308"), true);
        predefine_macro(ctx, sv("__LDBL_MAX_EXP__"), sv("1024"), true);
        predefine_macro(ctx, sv("__LDBL_MIN__"), sv("2.2250738585072014e-308L"), true);
        predefine_macro(ctx, sv("__LDBL_MIN_10_EXP__"), sv("(-307)"), true);
        predefine_macro(ctx, sv("__LDBL_MIN_EXP__"), sv("(-1021)"), true);
        predefine_macro(ctx, sv("__LDBL_NORM_MAX__"), sv("1.7976931348623157e+308L"), true);
        break;
    case 80:
        predefine_macro(ctx, sv("__LDBL_DECIMAL_DIG__"), sv("21"), true);
        predefine_macro(ctx, sv("__LDBL_DENORM_MIN__"), sv("3.64519953188247460253e-4951L"), true);
        predefine_macro(ctx, sv("__LDBL_DIG__"), sv("18"), true);
        predefine_macro(ctx, sv("__LDBL_EPSILON__"), sv("1.08420217248550443401e-19L"), true);
        predefine_macro(ctx, sv("__LDBL_HAS_DENORM__"), sv("1"), true);
        predefine_macro(ctx, sv("__LDBL_HAS_INFINITY__"), sv("1"), true);
        predefine_macro(ctx, sv("__LDBL_HAS_QUIET_NAN__"), sv("1"), true);
        predefine_macro(ctx, sv("__LDBL_MANT_DIG__"), sv("64"), true);
        predefine_macro(ctx, sv("__LDBL_MAX__"), sv("1.18973149535723176502e+4932L"), true);
        predefine_macro(ctx, sv("__LDBL_MAX_10_EXP__"), sv("4932"), true);
        predefine_macro(ctx, sv("__LDBL_MAX_EXP__"), sv("16384"), true);
        predefine_macro(ctx, sv("__LDBL_MIN__"), sv("3.36210314311209350626e-4932L"), true);
        predefine_macro(ctx, sv("__LDBL_MIN_10_EXP__"), sv("(-4931)"), true);
        predefine_macro(ctx, sv("__LDBL_MIN_EXP__"), sv("(-16381)"), true);
        predefine_macro(ctx, sv("__LDBL_NORM_MAX__"), sv("1.18973149535723176502e+4932L"), true);
        break;
    case 128:
        predefine_macro(ctx, sv("__LDBL_DECIMAL_DIG__"), sv("36"), true);
        predefine_macro(ctx, sv("__LDBL_DENORM_MIN__"), sv("6.47517511943802511092443895822764655e-4966L"), true);
        predefine_macro(ctx, sv("__LDBL_DIG__"), sv("33"), true);
        predefine_macro(ctx, sv("__LDBL_EPSILON__"), sv("1.92592994438723585305597794258492732e-34L"), true);
        predefine_macro(ctx, sv("__LDBL_HAS_DENORM__"), sv("1"), true);
        predefine_macro(ctx, sv("__LDBL_HAS_INFINITY__"), sv("1"), true);
        predefine_macro(ctx, sv("__LDBL_HAS_QUIET_NAN__"), sv("1"), true);
        predefine_macro(ctx, sv("__LDBL_MANT_DIG__"), sv("113"), true);
        predefine_macro(ctx, sv("__LDBL_MAX__"), sv("1.18973149535723176508575932662800702e+4932L"), true);
        predefine_macro(ctx, sv("__LDBL_MAX_10_EXP__"), sv("4932"), true);
        predefine_macro(ctx, sv("__LDBL_MAX_EXP__"), sv("16384"), true);
        predefine_macro(ctx, sv("__LDBL_MIN__"), sv("3.36210314311209350626267781732175260e-4932L"), true);
        predefine_macro(ctx, sv("__LDBL_MIN_10_EXP__"), sv("(-4931)"), true);
        predefine_macro(ctx, sv("__LDBL_MIN_EXP__"), sv("(-16381)"), true);
        predefine_macro(ctx, sv("__LDBL_NORM_MAX__"), sv("1.18973149535723176508575932662800702e+4932L"), true);
        break;
    default:
        unreachable();
    }

    predefine_fn_macro(ctx, sv("__has_attribute"), sv("0"));
    predefine_fn_macro(ctx, sv("__has_feature"), sv("0"));

    struct driver_define *it;
    list_for_each_entry (it, &ctx->driver->defines, node) {
        predefine_macro(ctx, it->name, it->value, false);
    }
}

void pp_parser_init(struct pp_parser *ctx, struct driver *driver, struct pp_lexer *lexer)
{
    ctx->date = sv("");
    ctx->time = sv("");
    ctx->counter = 0;
    ctx->alignment = 0;
    ctx->cond = nullptr;
    ctx->pack = nullptr;
    ctx->include_level = 0;
    ctx->include_stack = nullptr;
    ctx->in_macro_argument = false;

    ctx->lexer = lexer;
    ctx->driver = driver;
    ctx->stream = &lexer->stream;
    ctx->base_file = lexer->Loc.path;
    ctx->report = &driver->report;
    ctx->source_map = &driver->source_map;

    arena_init(&ctx->arena);
    pp_parser_init_time(ctx);
    pp_parser_init_macro(ctx);
}

struct pp_cond_frame *pp_parser_push_conditional(struct pp_parser *ctx, struct SrcLoc Loc)
{
    // note: a top-level conditional invalidates the include guard of its file.
    //       only the #ifndef that begins the file sets the guard again after this push.
    struct pp_include_frame *frame = ctx->include_stack;
    if (frame && !ctx->cond) {
        frame->guard = nullptr;
    }

    struct pp_cond_frame *new = arena_bump(&ctx->arena, sizeof *new);
    new->Loc = Loc;
    new->prev = ctx->cond;
    new->cond_taken = false;
    new->elif_exist = false;
    new->else_exist = false;
    ctx->cond = new;
    return new;
}

void pp_parser_push_alignment(struct pp_parser *ctx, struct SrcLoc Loc, const char *name, size_t alignment)
{
    struct pp_pack_frame *new = arena_bump(&ctx->arena, sizeof *new);
    new->prev = ctx->pack;
    new->Loc = Loc;
    new->name = name;
    new->alignment = alignment;
    ctx->pack = new;
}

void pp_parser_pop_alignment(struct pp_parser *ctx, struct SrcLoc Loc, const char *name)
{
    if (!ctx->pack) {
        report_warning(ctx->report, Loc, "#pragma pack(pop, ...) failed: stack empty");
        return;
    }

    if (!name) {
        ctx->pack = ctx->pack->prev;
        return;
    }

    struct pp_pack_frame *pack = ctx->pack;
    while (pack) {
        if (pack->name == name) {
            ctx->pack = pack->prev;
            return;
        }

        pack = pack->prev;
    }
}

size_t pp_parser_alignment(struct pp_parser *ctx)
{
    return ctx->pack ? ctx->pack->alignment : ctx->alignment;
}

void pp_parser_set_alignment(struct pp_parser *ctx, size_t alignment)
{
    if (!ctx->pack) {
        ctx->alignment = alignment;
        return;
    }

    ctx->pack->alignment = alignment;
}

void pp_parser_pop_conditional(struct pp_parser *ctx)
{
    ctx->cond = ctx->cond->prev;
}

void pp_parser_discard(struct pp_parser *ctx)
{
    struct pp_token item;
    while (pp_parser_next(ctx, &item))
        ;
}

void pp_parser_preprocess(struct pp_parser *ctx, FILE *output)
{
    bool first = true;

    struct pp_token item;
    while (pp_parser_next(ctx, &item)) {
        if (!first) {
            if (item.newline) {
                fputc('\n', output);
            } else if (item.space) {
                fputc(' ', output);
            }
        }

        first = false;
        fcc_fprintf(output, "%S", item.lexeme);
    }

    fputc('\n', output);
}

void pp_parser_skip(struct pp_parser *ctx, struct pp_token *token)
{
    while (!pp_token_is(token, PP_EOL)) {
        if (!pp_parser_lex(ctx, token))
            break;
    }
}

void pp_parser_pragma_op(struct pp_parser *ctx, struct pp_token *token)
{
    if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_L_PAREN)) {
        report_error(ctx->report, token->Loc, "_Pragma takes a parenthesized string literal");
        return;
    }

    if (!pp_parser_expand(ctx, token) || !pp_token_is(token, PP_STRING)) {
        report_error(ctx->report, token->Loc, "_Pragma takes a parenthesized string literal");
        return;
    }

    if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_R_PAREN)) {
        report_error(ctx->report, token->Loc, "_Pragma takes a parenthesized string literal");
        return;
    }
}

bool pp_parser_read_tokens(struct pp_parser *ctx)
{
    struct pp_include_frame *top = ctx->include_stack;
    if (!top)
        return true;

    bool has_tokens = top->has_tokens;
    top->has_tokens = true;
    return has_tokens;
}

static bool pp_parser_next_unexpanded(struct pp_parser *ctx, struct pp_token *token)
{
    while (pp_parser_lex(ctx, token)) {
        if (token->newline && pp_token_is(token, PP_HASH)) {
            pp_parser_directive(ctx);
            continue;
        }

        if (pp_token_is(token, PP_EOL))
            continue;

        pp_parser_read_tokens(ctx);
        return true;
    }

    return false;
}

static bool pp_parser_next_expanded(struct pp_parser *ctx, struct pp_token *token)
{
    while (pp_parser_next_unexpanded(ctx, token)) {
        if (!pp_parser_expand_token(ctx, token))
            return false;

        if (pp_token_is(token, PP_MACRO_PRAGMA)) {
            pp_parser_pragma_op(ctx, token);
            continue;
        }

        if (pp_token_is(token, PP_EOL))
            continue;

        return true;
    }

    return false;
}

static void pp_parser_pop_conditionals(struct pp_parser *ctx)
{
    while (ctx->cond) {
        report_error(ctx->report, ctx->cond->Loc, "unterminated conditional directive");
        pp_parser_pop_conditional(ctx);
    }
}

bool pp_parser_next(struct pp_parser *ctx, struct pp_token *token)
{
    if (pp_parser_next_expanded(ctx, token))
        return true;

    pp_parser_pop_conditionals(ctx);

    while (ctx->pack) {
        report_warning(ctx->report, ctx->pack->Loc, "unterminated '#pragma pack (push, ...)' at end of file");
        pp_parser_pop_alignment(ctx, ctx->pack->Loc, nullptr);
    }

    arena_dispose(&ctx->arena);
    return false;
}

void pp_parser_push_stream(struct pp_parser *ctx, struct pp_stream *new)
{
    new->prev = ctx->stream;
    ctx->stream = new;
}

void pp_parser_push_include_stream(struct pp_parser *ctx, struct pp_lexer *new, struct include_path *dir,
                                   struct source *source)
{
    pp_parser_push_stream(ctx, &new->stream);

    struct pp_include_frame *frame = arena_bump(&ctx->arena, sizeof *frame);
    frame->cond = ctx->cond;
    frame->dir = dir;
    frame->guard = nullptr;
    frame->has_tokens = false;
    frame->lexer = ctx->lexer;
    frame->prev = ctx->include_stack;
    frame->source = source;

    ctx->cond = nullptr;
    ctx->lexer = new;
    ctx->include_level++;
    ctx->include_stack = frame;
}

struct include_path *pp_parser_include_next_start(struct pp_parser *ctx, struct SrcLoc Loc)
{
    struct pp_include_frame *top = ctx->include_stack;
    if (!top) {
        report_warning(ctx->report, Loc,
                       "#include_next in primary source file; will search from start of include path");
        return nullptr;
    }

    if (!top->dir) {
        report_warning(
            ctx->report, Loc,
            "#include_next in file found relative to primary source file or found by absolute path; will search from start of include path");
    }

    return top->dir;
}

static void pp_parser_pop(struct pp_parser *ctx)
{
    struct pp_include_frame *top = ctx->include_stack;
    if (top && &ctx->lexer->stream == ctx->stream) {
        pp_parser_pop_conditionals(ctx);
        if (!top->has_tokens) {
            top->source->guard = top->guard;
        }

        ctx->cond = top->cond;
        ctx->lexer = top->lexer;
        ctx->include_level--;
        ctx->include_stack = top->prev;
    }

    ctx->stream = ctx->stream->prev;
}

static bool pp_next_token_is(struct pp_token *token, struct list_head *head, enum pp_token_kind kind)
{
    if (list_is_last(&token->node, head))
        return false;

    return pp_token_is(list_next_entry(token, node), kind);
}

static bool pp_prev_token_is(struct pp_token *token, struct list_head *head, enum pp_token_kind kind)
{
    if (list_is_first(&token->node, head))
        return false;

    return pp_token_is(list_prev_entry(token, node), kind);
}

static void pp_tokens_apply(struct list_head *tokens, struct pp_token *template)
{
    if (!list_empty(tokens)) {
        auto front = list_first_entry(tokens, struct pp_token, node);
        front->space = template->space;
        front->newline = template->newline;
    }
}

static void expand_argument(struct pp_parser *ctx, struct macro_arg *arg)
{
    if (arg->is_expanded)
        return;

    LIST_HEAD(unexpand);
    arg->is_expanded = true;

    struct pp_token *it;
    list_for_each_entry (it, &arg->unexpand, node) {
        struct pp_token *dup = pp_token_dup(&ctx->arena, it);
        list_add_tail(&dup->node, &unexpand);
    }

    struct pp_buffer buffer;
    pp_buffer_init(&buffer, &unexpand);

    struct pp_stream *stream = ctx->stream;
    ctx->stream = &buffer.stream;

    struct pp_token token;
    while (pp_parser_next_expanded(ctx, &token)) {
        struct pp_token *dup = pp_token_dup(&ctx->arena, &token);
        list_add_tail(&dup->node, &arg->expanded);
    }

    assert(ctx->stream == nullptr);
    ctx->stream = stream;
}

static struct pp_token *substitute_token(struct pp_parser *ctx, struct list_head *tokens, struct pp_token *it,
                                         struct fn_macro *fn, struct list_head *args, struct SrcLoc origin);

static struct pp_token *handle_empty_expansion(struct pp_parser *ctx, struct list_head *tokens, struct fn_macro *fn,
                                               struct pp_token *start, struct pp_token *end)
{
    bool paste_prev = pp_prev_token_is(start, &fn->tokens, PP_HASH_HASH);
    bool paste_next = pp_next_token_is(end, &fn->tokens, PP_HASH_HASH);

    if (paste_prev && !list_empty(tokens)) {
        struct pp_token *last = list_last_entry(tokens, struct pp_token, node);
        if (pp_token_is(last, PP_HASH_HASH)) {
            list_del(&last->node);
        }
    }

    if (paste_next) {
        return list_next_entry(end, node);
    }

    auto next = list_next_entry(end, node);
    if (!list_entry_is_head(next, &fn->tokens, node)) {
        next->space |= start->space;
        next->newline |= start->newline;
    }

    return end;
}

static struct pp_token *handle_stringize(struct pp_parser *ctx, struct list_head *tokens, struct pp_token *tt,
                                         struct fn_macro *fn, struct list_head *args, struct SrcLoc origin)
{
    struct pp_token *next = list_next_entry(tt, node);

    struct macro_arg *arg = macro_args_get(args, next->lexeme.data);
    assert(arg != nullptr);

    struct pp_token *dup = pp_token_dup(&ctx->arena, tt);
    list_add_tail(&dup->node, tokens);

    dup->Loc = origin;
    dup->kind = PP_STRING;

    struct sv literal = pp_tokens_stringfy(&ctx->arena, &arg->unexpand);
    const char *data = intern_sv(&ctx->driver->intern, literal);
    dup->lexeme = sv_new(data, literal.size);

    return next;
}

static struct pp_token *handle_identifier(struct pp_parser *ctx, struct list_head *tokens, struct pp_token *tt,
                                          struct fn_macro *fn, struct list_head *args, struct SrcLoc origin)
{
    if (!fn_macro_exist(fn, tt->lexeme.data)) {
        struct pp_token *dup = pp_token_dup(&ctx->arena, tt);
        list_add_tail(&dup->node, tokens);

        dup->Loc = origin;
        return tt;
    }

    struct macro_arg *arg = macro_args_get(args, tt->lexeme.data);
    if (!arg) {
        struct pp_token *dup = pp_token_dup(&ctx->arena, tt);
        list_add_tail(&dup->node, tokens);

        dup->Loc = origin;
        return tt;
    }

    bool paste_prev = pp_prev_token_is(tt, &fn->tokens, PP_HASH_HASH);
    bool paste_next = pp_next_token_is(tt, &fn->tokens, PP_HASH_HASH);

    struct list_head *source = nullptr;
    if (paste_prev || paste_next) {
        source = &arg->unexpand;
    } else {
        expand_argument(ctx, arg);
        source = &arg->expanded;
    }

    if (list_empty(source)) {
        return handle_empty_expansion(ctx, tokens, fn, tt, tt);
    }

    auto it = list_first_entry(source, struct pp_token, node);

    auto dup = pp_token_dup(&ctx->arena, it);
    list_add_tail(&dup->node, tokens);

    dup->space = tt->space;
    dup->newline = tt->newline;

    list_for_each_entry_continue (it, source, node) {
        auto dup = pp_token_dup(&ctx->arena, it);
        list_add_tail(&dup->node, tokens);
    }

    return tt;
}

static struct pp_token *handle_va_opt(struct pp_parser *ctx, struct list_head *tokens, struct pp_token *tt,
                                      struct fn_macro *fn, struct list_head *args, struct SrcLoc origin)
{
    int depth = 1;
    struct pp_token *lparen = list_next_entry(tt, node);
    struct pp_token *rparen = list_next_entry(lparen, node);

    while (!list_entry_is_head(rparen, &fn->tokens, node)) {
        if (pp_token_is(rparen, PP_L_PAREN))
            depth++;

        if (pp_token_is(rparen, PP_R_PAREN)) {
            depth--;
            if (depth == 0)
                break;
        }

        rparen = list_next_entry(rparen, node);
    }

    struct macro_arg *va = macro_args_get(args, fn->va_args);
    if (list_empty(&va->unexpand)) {
        return handle_empty_expansion(ctx, tokens, fn, tt, rparen);
    }

    LIST_HEAD(local);
    struct pp_token *it = list_next_entry(lparen, node);
    while (it != rparen) {
        it = substitute_token(ctx, &local, it, fn, args, origin);
        it = list_next_entry(it, node);
    }

    pp_tokens_apply(&local, tt);
    list_splice_tail_init(&local, tokens);

    return rparen;
}

static struct pp_token *substitute_token(struct pp_parser *ctx, struct list_head *tokens, struct pp_token *it,
                                         struct fn_macro *fn, struct list_head *args, struct SrcLoc origin)
{
    if (pp_token_is(it, PP_HASH))
        return handle_stringize(ctx, tokens, it, fn, args, origin);

    if (pp_token_is(it, PP_VA_OPT) && fn->va_args)
        return handle_va_opt(ctx, tokens, it, fn, args, origin);

    if (pp_token_is(it, PP_IDENT) || pp_token_is(it, PP_VA_ARGS))
        return handle_identifier(ctx, tokens, it, fn, args, origin);

    struct pp_token *dup = pp_token_dup(&ctx->arena, it);
    list_add_tail(&dup->node, tokens);

    dup->Loc = origin;
    dup->pasting = true;
    return it;
}

void pp_parser_substitute(struct pp_parser *ctx, struct macro *m, struct list_head *args, struct list_head *tokens,
                          struct SrcLoc origin)
{
    struct pp_token *it;
    if (m->kind == MACRO_FUNCTION) {
        auto fn = container_of(m, struct fn_macro, macro);
        it = list_first_entry(&m->tokens, struct pp_token, node);

        while (!list_entry_is_head(it, &m->tokens, node)) {
            it = substitute_token(ctx, tokens, it, fn, args, origin);
            it = list_next_entry(it, node);
        }
    } else {
        list_for_each_entry (it, &m->tokens, node) {
            struct pp_token *dup = pp_token_dup(&ctx->arena, it);
            list_add_tail(&dup->node, tokens);
            dup->Loc = origin;
            dup->pasting = true;
        }
    }
}

bool pp_parser_lex(struct pp_parser *ctx, struct pp_token *token)
{
    while (ctx->stream) {
        if (pp_stream_next(ctx->stream, token))
            return true;

        pp_parser_pop(ctx);
    }

    return false;
}

void pp_parser_unwind(struct pp_parser *ctx, struct pp_token *token)
{
    LIST_HEAD(tokens);

    struct pp_token *dup = pp_token_dup(&ctx->arena, token);
    list_add_tail(&dup->node, &tokens);

    struct pp_buffer *new = arena_bump(&ctx->arena, sizeof *new);
    pp_buffer_init(new, &tokens);

    pp_parser_push_stream(ctx, &new->stream);
}

static const char *fn_params_next(struct fn_macro *fn, struct list_head **it)
{
    if (*it == nullptr)
        return nullptr;

    if (*it == &fn->params) {
        *it = nullptr;
        return fn->va_args;
    }

    auto param = list_entry(*it, struct pp_token, node);
    *it = (*it)->next;

    return param->lexeme.data;
}

static struct macro_arg *macro_arg_next(struct pp_parser *ctx, struct fn_macro *fn, struct list_head *args,
                                        struct list_head **it)
{
    const char *name = fn_params_next(fn, it);
    if (name) {
        struct macro_arg *arg = macro_arg_new(&ctx->arena, name);
        list_add_tail(&arg->node, args);
        return arg;
    }

    return nullptr;
}

static bool pp_parser_arguments(struct pp_parser *ctx, struct pp_token *ident, struct fn_macro *fn,
                                struct list_head *args)
{
    int depth = 1;
    struct pp_token token;

    struct list_head *it = fn->params.next;
    struct macro_arg *arg = macro_arg_next(ctx, fn, args, &it);

    while (pp_parser_next_unexpanded(ctx, &token)) {
        if (pp_token_is(&token, PP_L_PAREN)) {
            depth++;
        } else if (pp_token_is(&token, PP_R_PAREN)) {
            depth--;
            if (depth == 0) {
                if (it == &fn->params) {
                    macro_arg_next(ctx, fn, args, &it);
                }

                if (it != nullptr) {
                    report_error(ctx->report, ident->Loc,
                                 "too few arguments provided to function-like macro invocation");
                    return false;
                }

                return true;
            }
        } else if (pp_token_is(&token, PP_COMMA) && depth == 1) {
            if (it != nullptr) {
                arg = macro_arg_next(ctx, fn, args, &it);
                continue;
            }
        }

        if (!arg) {
            report_error(ctx->report, ident->Loc, "too many arguments provided to function-like macro invocation");
            pp_parser_skip(ctx, &token);
            return false;
        }

        struct pp_token *dup = pp_token_dup(&ctx->arena, &token);
        list_add_tail(&dup->node, &arg->unexpand);
    }

    report_error(ctx->report, ident->Loc, "unterminated function-like macro invocation");
    return false;
}

static struct sv sv_itoa(struct pp_parser *ctx, int num)
{
    char digits[sizeof "-2147483648"];
    fcc_snprintf(digits, sizeof digits, "%d", num);

    struct sv number = sv_from(digits);
    const char *data = intern_sv(&ctx->driver->intern, number);
    return sv_new(data, number.size);
}

static struct sv sv_quote(struct pp_parser *ctx, const char *path)
{
    const char *str = fcc_aprintf(&ctx->arena, "\"%s\"", path);
    struct sv quoted = sv_from(str);
    const char *data = intern_sv(&ctx->driver->intern, quoted);
    return sv_new(data, quoted.size);
}

static struct sv sv_timestamp(struct pp_parser *ctx, time_t *time)
{
    static const char *weekdays[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char *months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

    struct tm tm;
    localtime_r(time, &tm);

    const char *month = months[tm.tm_mon];
    const char *weekday = weekdays[tm.tm_wday];

    const char *str = fcc_aprintf(&ctx->arena, "\"%s %s %2d %02d:%02d:%02d %d\"", weekday, month, tm.tm_mday,
                                  tm.tm_hour, tm.tm_min, tm.tm_sec, tm.tm_year + 1900);

    struct sv timestamp = sv_from(str);
    const char *data = intern_sv(&ctx->driver->intern, timestamp);
    return sv_new(data, timestamp.size);
}

struct sv pp_parser_has_constexpr_builtin(struct sv name)
{
#define BUILTIN(NAME)

#define CONSTEXPR_BUILTIN(NAME)                                                                                        \
    if (!sv_strcmp(name, sv(#NAME)))                                                                                   \
        return sv("1");

#include "builtins.h"

    return sv("0");
}

struct sv pp_parser_has_builtin(struct sv name)
{
#define BUILTIN(NAME)                                                                                                  \
    if (!sv_strcmp(name, sv(#NAME)))                                                                                   \
        return sv("1");

#define CONSTEXPR_BUILTIN(NAME)

#include "builtins.h"

    return pp_parser_has_constexpr_builtin(name);
}

struct sv pp_parser_has_extension(struct sv name)
{
    if (!sv_strcmp(name, sv("c_atomic")))
        return sv("1");

    return sv("0");
}

struct sv pp_parser_has_c_attribute(struct sv name)
{
    if (!sv_strcmp(name, sv("deprecated")) || !sv_strcmp(name, sv("__deprecated__")))
        return sv("202311L");

    if (!sv_strcmp(name, sv("fallthrough")) || !sv_strcmp(name, sv("__fallthrough__")))
        return sv("202311L");

    if (!sv_strcmp(name, sv("maybe_unused")) || !sv_strcmp(name, sv("__maybe_unused__")))
        return sv("202311L");

    if (!sv_strcmp(name, sv("nodiscard")) || !sv_strcmp(name, sv("__nodiscard__")))
        return sv("202311L");

    if (!sv_strcmp(name, sv("noreturn")) || !sv_strcmp(name, sv("__noreturn__")))
        return sv("202311L");

    if (!sv_strcmp(name, sv("_Noreturn")) || !sv_strcmp(name, sv("___Noreturn__")))
        return sv("202311L");

    if (!sv_strcmp(name, sv("reproducible")) || !sv_strcmp(name, sv("__reproducible__")))
        return sv("202311L");

    if (!sv_strcmp(name, sv("unsequenced")) || !sv_strcmp(name, sv("__unsequenced__")))
        return sv("202311L");

    return sv("0");
}

static bool pp_parser_expand_builtin(struct pp_parser *ctx, struct pp_token *token)
{
    struct pp_token macro = *token;
    switch (token->kind) {
    case PP_MACRO_BASE_FILE: {
        struct sv quoted = sv_quote(ctx, ctx->base_file);
        pp_token_init(token, PP_STRING, macro.Loc, quoted, false, false);
        return true;
    }

    case PP_MACRO_COUNTER: {
        struct sv number = sv_itoa(ctx, ctx->counter++);
        pp_token_init(token, PP_NUMBER, macro.Loc, number, false, false);
        return true;
    }

    case PP_MACRO_DATE:
        pp_parser_init_time(ctx);
        pp_token_init(token, PP_STRING, macro.Loc, ctx->date, false, false);
        return true;

    case PP_MACRO_FILE: {
        struct sv quoted = sv_quote(ctx, macro.Loc.path);
        pp_token_init(token, PP_STRING, macro.Loc, quoted, false, false);
        return true;
    }

    case PP_MACRO_FILE_NAME: {
        const char *path = strrchr(macro.Loc.path, '/');
        struct sv quoted = sv_quote(ctx, path ? path + 1 : path);
        pp_token_init(token, PP_STRING, macro.Loc, quoted, false, false);
        return true;
    }

    case PP_MACRO_INCLUDE_LEVEL: {
        struct sv number = sv_itoa(ctx, ctx->include_level);
        pp_token_init(token, PP_NUMBER, macro.Loc, number, false, false);
        return true;
    }

    case PP_MACRO_LINE: {
        struct sv number = sv_itoa(ctx, macro.Loc.line);
        pp_token_init(token, PP_NUMBER, macro.Loc, number, false, false);
        return true;
    }

    case PP_MACRO_TIME:
        pp_parser_init_time(ctx);
        pp_token_init(token, PP_STRING, macro.Loc, ctx->time, false, false);
        return true;

    case PP_MACRO_TIMESTAMP: {
        // note: a source without a file on disk, such as <stdin>, has modification time 0.
        time_t time = 0;

        struct stat st;
        if (!stat(macro.Loc.path, &st))
            time = st.st_mtime;

        struct sv quoted = sv_timestamp(ctx, &time);
        pp_token_init(token, PP_STRING, macro.Loc, quoted, false, false);
        return true;
    }

    case PP_MACRO_HAS_BUILTIN: {
        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_L_PAREN)) {
            report_error(ctx->report, token->Loc, "missing '(' after '__has_builtin'");
            pp_parser_skip(ctx, token);
            return false;
        }

        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_IDENT)) {
            report_error(ctx->report, token->Loc, "builtin feature check macro requires a parenthesized identifier");
            pp_parser_skip(ctx, token);
            return false;
        }

        struct pp_token ident = *token;
        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_R_PAREN)) {
            report_error(ctx->report, token->Loc, "missing ')' after '%S'", token->lexeme);
            pp_parser_skip(ctx, token);
            return false;
        }

        struct sv number = pp_parser_has_builtin(ident.lexeme);
        pp_token_init(token, PP_NUMBER, macro.Loc, number, macro.space, macro.newline);
        return true;
    }

    case PP_MACRO_HAS_C_ATTRIBUTE: {
        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_L_PAREN)) {
            report_error(ctx->report, token->Loc, "missing '(' after '__has_c_attribute'");
            pp_parser_skip(ctx, token);
            return false;
        }

        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_IDENT)) {
            report_error(ctx->report, token->Loc, "builtin feature check macro requires a parenthesized identifier");
            pp_parser_skip(ctx, token);
            return false;
        }

        struct pp_token ident = *token;
        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_R_PAREN)) {
            report_error(ctx->report, token->Loc, "missing ')' after '%S'", token->lexeme);
            pp_parser_skip(ctx, token);
            return false;
        }

        struct sv number = pp_parser_has_c_attribute(ident.lexeme);
        pp_token_init(token, PP_NUMBER, macro.Loc, number, macro.space, macro.newline);
        return true;
    }

    case PP_MACRO_HAS_CONSTEXPR_BUILTIN: {
        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_L_PAREN)) {
            report_error(ctx->report, token->Loc, "missing '(' after '__has_constexpr_builtin'");
            pp_parser_skip(ctx, token);
            return false;
        }

        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_IDENT)) {
            report_error(ctx->report, token->Loc, "builtin feature check macro requires a parenthesized identifier");
            pp_parser_skip(ctx, token);
            return false;
        }

        struct pp_token ident = *token;
        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_R_PAREN)) {
            report_error(ctx->report, token->Loc, "missing ')' after '%S'", token->lexeme);
            pp_parser_skip(ctx, token);
            return false;
        }

        struct sv number = pp_parser_has_constexpr_builtin(ident.lexeme);
        pp_token_init(token, PP_NUMBER, macro.Loc, number, macro.space, macro.newline);
        return true;
    }

    case PP_MACRO_HAS_EXTENSION: {
        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_L_PAREN)) {
            report_error(ctx->report, token->Loc, "missing '(' after '__has_extension'");
            pp_parser_skip(ctx, token);
            return false;
        }

        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_IDENT)) {
            report_error(ctx->report, token->Loc, "extension feature check macro requires a parenthesized identifier");
            pp_parser_skip(ctx, token);
            return false;
        }

        struct pp_token ident = *token;
        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_R_PAREN)) {
            report_error(ctx->report, token->Loc, "missing ')' after '%S'", token->lexeme);
            pp_parser_skip(ctx, token);
            return false;
        }

        struct sv number = pp_parser_has_extension(ident.lexeme);
        pp_token_init(token, PP_NUMBER, macro.Loc, number, macro.space, macro.newline);
        return true;
    }

    default:
        unreachable();
    }
}

bool pp_parser_expand(struct pp_parser *ctx, struct pp_token *token)
{
    return pp_parser_lex(ctx, token) && pp_parser_expand_token(ctx, token);
}

bool pp_parser_expand_token(struct pp_parser *ctx, struct pp_token *token)
{
    while (true) {
        if (!pp_token_is(token, PP_IDENT))
            return true;

        struct macro *m = macro_get(ctx, token->lexeme.data);
        if (!m || !m->usable)
            return true;

        struct SrcLoc Loc = token->Loc;
        switch (m->kind) {
        case MACRO_BUILTIN:
            return pp_parser_expand_builtin(ctx, token);

        case MACRO_OBJECT: {
            LIST_HEAD(args);
            LIST_HEAD(expanded);

            pp_parser_substitute(ctx, m, &args, &expanded, Loc);
            pp_tokens_apply(&expanded, token);

            struct pp_macro *new = pp_macro_new(&ctx->arena, ctx->driver, m, &expanded);
            pp_parser_push_stream(ctx, &new->stream);
            break;
        }

        case MACRO_FUNCTION: {
            struct pp_token paren;
            if (!pp_parser_lex(ctx, &paren))
                return true;

            if (!pp_token_is(&paren, PP_L_PAREN)) {
                pp_parser_unwind(ctx, &paren);
                return true;
            }

            LIST_HEAD(args);
            auto fn = container_of(m, struct fn_macro, macro);

            ctx->in_macro_argument = true;
            if (pp_parser_arguments(ctx, token, fn, &args)) {
                LIST_HEAD(expanded);

                pp_parser_substitute(ctx, m, &args, &expanded, Loc);
                pp_tokens_apply(&expanded, token);

                struct pp_macro *new = pp_macro_new(&ctx->arena, ctx->driver, m, &expanded);
                pp_parser_push_stream(ctx, &new->stream);
            }

            ctx->in_macro_argument = false;
            break;
        }
        }

        if (!pp_parser_lex(ctx, token))
            return false;
    }
}
