#include "pp_parser_stmt.h"

#include <assert.h>
#include <string.h>

static inline int octval(int c)
{
    if ('0' <= c && c <= '7')
        return c - '0';

    return -1;
}

static inline int hexval(int c)
{
    if ('0' <= c && c <= '9')
        return c - '0';

    if ('a' <= c && c <= 'f')
        return (c - 'a') + 10;

    if ('A' <= c && c <= 'F')
        return (c - 'A') + 10;

    return -1;
}

static inline struct sv sv_string_prefix(struct sv s)
{
    if (s.size >= 2 && s.data[0] == 'u' && s.data[1] == '8')
        return sv_slice(s, 2, s.size);

    if (s.size >= 1 && (s.data[0] == 'u' || s.data[0] == 'U' || s.data[0] == 'L'))
        return sv_slice(s, 1, s.size);

    return s;
}

static inline struct sv sv_strip(struct sv s, char c)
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

static inline struct sv sv_character_literal(struct sv s)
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

struct pp_include_frame {
    struct pp_stream *stream;
    struct pp_include_frame *prev;
};

void macro_init(struct macro *ctx, struct sv name)
{
    ctx->kind = MACRO_OBJECT;
    ctx->name = name;
    ctx->usable = true;
    ctx->is_builtin = false;
    INIT_LIST_HEAD(&ctx->tokens);
}

void fn_macro_init(struct fn_macro *ctx, struct sv name)
{
    ctx->kind = MACRO_FUNCTION;
    ctx->name = name;
    ctx->usable = true;
    ctx->is_builtin = false;
    ctx->va_args = sv("");

    INIT_LIST_HEAD(&ctx->tokens);
    INIT_LIST_HEAD(&ctx->params);
}

bool fn_macro_exist(struct fn_macro *fn, struct sv name)
{
    struct pp_token *it;
    list_for_each_entry (it, &fn->params, node) {
        if (!sv_strcmp(it->lexeme, name))
            return true;
    }

    if (!sv_strcmp(name, fn->va_args))
        return true;

    return false;
}

struct macro *macro_put(struct rb_root *map, struct macro *m)
{
    struct rb_node **new = &map->rb_node;
    struct rb_node *parent = nullptr;

    while (*new) {
        struct macro *current = rb_entry(*new, struct macro, rb_node);
        parent = *new;

        int cmp = sv_strcmp(m->name, current->name);
        if (cmp < 0)
            new = &(*new)->rb_left;
        else if (cmp > 0)
            new = &(*new)->rb_right;
        else
            return current;
    }

    rb_link_node(&m->rb_node, parent, new);
    rb_insert_color(&m->rb_node, map);

    return nullptr;
}

struct macro *macro_get(struct rb_root *map, struct sv name)
{
    struct rb_node *node = map->rb_node;
    while (node) {
        struct macro *m = rb_entry(node, struct macro, rb_node);
        int cmp = sv_strcmp(name, m->name);
        if (cmp < 0)
            node = node->rb_left;
        else if (cmp > 0)
            node = node->rb_right;
        else
            return m;
    }

    return nullptr;
}

static int fn_macro_indexof(struct fn_macro *fn, struct sv name)
{
    size_t i = 0;
    struct pp_token *it;

    list_for_each_entry (it, &fn->params, node) {
        if (!sv_strcmp(it->lexeme, name))
            return i;

        i++;
    }

    return i;
}

static inline bool fn_macro_equals(struct fn_macro *a, struct fn_macro *b)
{
    if (list_count_nodes(&a->params) != list_count_nodes(&b->params))
        return false;

    auto i = list_first_entry(&a->tokens, struct pp_token, node);
    auto j = list_first_entry(&b->tokens, struct pp_token, node);

    while (!list_entry_is_head(i, &a->tokens, node) && !list_entry_is_head(j, &b->tokens, node)) {
        if (fn_macro_indexof(a, i->lexeme) != fn_macro_indexof(b, j->lexeme))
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

struct macro_arg *macro_arg_new(struct arena *arena, struct sv name)
{
    struct macro_arg *ctx = arena_bump(arena, sizeof *ctx);
    ctx->name = name;
    ctx->is_expanded = false;
    INIT_LIST_HEAD(&ctx->unexpand);
    INIT_LIST_HEAD(&ctx->expanded);
    return ctx;
}

struct macro_arg *macro_args_get(struct list_head *args, struct sv name)
{
    struct macro_arg *it;
    list_for_each_entry (it, args, node) {
        if (!sv_strcmp(it->name, name))
            return it;
    }

    return nullptr;
}

static void pp_token_concat(struct arena *arena, struct report *report, struct pp_token *token, struct pp_token *append)
{
    struct sv lhs = token->lexeme;
    struct sv rhs = append->lexeme;

    size_t len = lhs.size + rhs.size;
    char *concat = arena_bump(arena, len + 1);

    sv_strcpy(concat, lhs);
    sv_strcpy(concat + lhs.size, rhs);

    struct pp_lexer lexer = {
        .report = report,
        .source = concat,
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
    new->report = &driver->report;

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
        pp_token_concat(&ctx->driver->arena, ctx->report, token, &append);
    }

    return true;
}

static inline struct macro *builtin_macro(struct pp_parser *ctx, struct sv macro)
{
    struct macro *new = arena_bump(&ctx->arena, sizeof *new);
    macro_init(new, macro);
    new->kind = MACRO_BUILTIN;
    new->is_builtin = true;
    macro_put(&ctx->macros, new);
    return new;
}

static inline void builtin_keyword_macro(struct pp_parser *ctx, struct sv macro)
{
    struct macro *new = builtin_macro(ctx, macro);
    new->usable = false;
}

static void predefine_tokens(struct pp_parser *ctx, struct list_head *tokens, struct sv text)
{
    struct pp_lexer lexer = {
        .space = false,
        .newline = false,
        .Loc = BuiltinLoc,
        .report = ctx->report,
        .source = sv_cstr(&ctx->arena, text),
    };

    struct pp_token token;
    while (pp_lexer_next(&lexer, &token)) {
        if (pp_token_is(&token, PP_EOL))
            break;

        struct pp_token *new = pp_token_dup(&ctx->driver->arena, &token);
        list_add_tail(&new->node, tokens);
    }
}

static void predefine_macro(struct pp_parser *ctx, struct sv name, struct sv value, bool is_builtin)
{
    struct macro *new = arena_bump(&ctx->arena, sizeof *new);
    macro_init(new, name);
    new->is_builtin = is_builtin;

    predefine_tokens(ctx, &new->tokens, value);
    macro_put(&ctx->macros, new);
}

static void predefine_fn_macro(struct pp_parser *ctx, struct sv name, struct sv value)
{
    struct fn_macro *new = arena_bump(&ctx->arena, sizeof *new);
    fn_macro_init(new, name);

    new->is_builtin = true;
    new->va_args = sv("__VA_ARGS__");

    predefine_tokens(ctx, &new->tokens, value);
    macro_put(&ctx->macros, &new->macro);
}

static inline void pp_parser_init_time(struct pp_parser *ctx)
{
    time_t now = time(nullptr);

    struct tm tm;
    localtime_r(&now, &tm);

    char datebuf[100];
    strftime(datebuf, sizeof(datebuf), "\"%b %e %Y\"", &tm);
    ctx->date = sv_strdup(&ctx->driver->arena, sv_from(datebuf));

    char timebuf[100];
    strftime(timebuf, sizeof(timebuf), "\"%H:%M:%S\"", &tm);
    ctx->time = sv_strdup(&ctx->driver->arena, sv_from(timebuf));
}

static inline void pp_parser_init_macro(struct pp_parser *ctx)
{
    ctx->macros = RB_ROOT;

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
    predefine_macro(ctx, sv("__STDC_NO_ATOMICS__"), sv("1"), true);
    predefine_macro(ctx, sv("__STDC_NO_COMPLEX__"), sv("1"), true);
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
    predefine_macro(ctx, sv("__DBL_MIN__"), sv("2.2250738585072014e-308"), true);
    predefine_macro(ctx, sv("__FLT_MIN__"), sv("1.17549435e-38F"), true);
    predefine_macro(ctx, sv("__ORDER_BIG_ENDIAN__"), sv("4321"), true);
    predefine_macro(ctx, sv("__ORDER_LITTLE_ENDIAN__"), sv("1234"), true);
    predefine_macro(ctx, sv("__ORDER_PDP_ENDIAN__"), sv("3412"), true);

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
        predefine_macro(ctx, sv("__WCHAR_TYPE__"), sv("int"), true);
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
        predefine_macro(ctx, sv("__WCHAR_TYPE__"), sv("unsigned int"), true);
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

    if (target_x86_64(target)) {
        if (target_linux(target)) {
            predefine_macro(ctx, sv("__LDBL_MIN__"), sv("3.36210314311209350626e-4932L"), true);
            predefine_macro(ctx, sv("__SIZEOF_FLOAT128__"), sv("16"), true);
        } else {
            predefine_macro(ctx, sv("__LDBL_MIN__"), sv("3.36210314311209350626267781732175260e-4932L"), true);
        }
    } else {
        if (target_linux(target)) {
            predefine_macro(ctx, sv("__LDBL_MIN__"), sv("3.36210314311209350626267781732175260e-4932L"), true);
        } else {
            predefine_macro(ctx, sv("__LDBL_MIN__"), sv("2.2250738585072014e-308L"), true);
        }
    }

    predefine_fn_macro(ctx, sv("__has_attribute"), sv("0"));
    predefine_fn_macro(ctx, sv("__has_feature"), sv("0"));

    struct driver_define *it;
    list_for_each_entry (it, &ctx->driver->defines, node) {
        predefine_macro(ctx, it->name, it->value, false);
    }
}

void pp_parser_init(struct pp_parser *ctx, struct driver *driver, struct pp_stream *stream, const char *base_file)
{
    ctx->counter = 0;
    ctx->alignment = 0;
    ctx->cond = nullptr;
    ctx->pack = nullptr;
    ctx->include_level = 0;
    ctx->include_stack = nullptr;
    ctx->in_macro_argument = false;

    ctx->driver = driver;
    ctx->stream = stream;
    ctx->base_file = base_file;
    ctx->report = &driver->report;
    ctx->source_map = &driver->source_map;

    arena_init(&ctx->arena);
    pp_parser_init_time(ctx);
    pp_parser_init_macro(ctx);
}

struct pp_cond *pp_parser_push_conditional(struct pp_parser *ctx, struct SrcLoc Loc)
{
    struct pp_cond *new = arena_bump(&ctx->arena, sizeof *new);
    new->Loc = Loc;
    new->prev = ctx->cond;
    new->cond_taken = false;
    new->elif_exist = false;
    new->else_exist = false;
    ctx->cond = new;
    return new;
}

void pp_parser_push_alignment(struct pp_parser *ctx, struct SrcLoc Loc, struct sv name, size_t alignment)
{
    struct pp_pack *new = arena_bump(&ctx->arena, sizeof *new);
    new->prev = ctx->pack;
    new->Loc = Loc;
    new->name = name;
    new->alignment = alignment;
    ctx->pack = new;
}

void pp_parser_pop_alignment(struct pp_parser *ctx, struct SrcLoc Loc, struct sv name)
{
    if (!ctx->pack) {
        report_warning(ctx->report, Loc, "#pragma pack(pop, ...) failed: stack empty");
        return;
    }

    if (sv_empty(name)) {
        ctx->pack = ctx->pack->prev;
        return;
    }

    struct pp_pack *pack = ctx->pack;
    while (pack) {
        if (!sv_strcmp(pack->name, name)) {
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

bool pp_parser_pop_conditional(struct pp_parser *ctx)
{
    struct pp_cond *top = ctx->cond;
    if (top) {
        ctx->cond = top->prev;
        return true;
    }

    return false;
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

static bool pp_parser_next_unexpanded(struct pp_parser *ctx, struct pp_token *token)
{
    while (pp_parser_lex(ctx, token)) {
        if (token->newline && pp_token_is(token, PP_HASH)) {
            pp_parser_directive(ctx);
            continue;
        }

        if (pp_token_is(token, PP_EOL))
            continue;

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

bool pp_parser_next(struct pp_parser *ctx, struct pp_token *token)
{
    if (pp_parser_next_expanded(ctx, token))
        return true;

    while (ctx->cond) {
        report_error(ctx->report, ctx->cond->Loc, "unterminated conditional directive");
        pp_parser_pop_conditional(ctx);
    }

    while (ctx->pack) {
        report_warning(ctx->report, ctx->pack->Loc, "unterminated '#pragma pack (push, ...)' at end of file");
        pp_parser_pop_alignment(ctx, ctx->pack->Loc, sv(""));
    }

    arena_dispose(&ctx->arena);
    return false;
}

void pp_parser_push_stream(struct pp_parser *ctx, struct pp_stream *new)
{
    new->prev = ctx->stream;
    ctx->stream = new;
}

void pp_parser_push_include_stream(struct pp_parser *ctx, struct pp_stream *new)
{
    pp_parser_push_stream(ctx, new);

    struct pp_include_frame *frame = arena_bump(&ctx->arena, sizeof *frame);
    frame->stream = new;
    frame->prev = ctx->include_stack;

    ctx->include_level++;
    ctx->include_stack = frame;
}

static inline void pp_parser_pop(struct pp_parser *ctx)
{
    struct pp_include_frame *top = ctx->include_stack;
    if (top && top->stream == ctx->stream) {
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
        dup->lexeme = sv_strdup(&ctx->driver->arena, token.lexeme);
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

    struct macro_arg *arg = macro_args_get(args, next->lexeme);
    assert(arg != nullptr);

    struct pp_token *dup = pp_token_dup(&ctx->arena, tt);
    list_add_tail(&dup->node, tokens);

    dup->Loc = origin;
    pp_tokens_stringfy(&ctx->driver->arena, dup, &arg->unexpand);

    return next;
}

static struct pp_token *handle_identifier(struct pp_parser *ctx, struct list_head *tokens, struct pp_token *tt,
                                          struct fn_macro *fn, struct list_head *args, struct SrcLoc origin)
{
    if (!fn_macro_exist(fn, tt->lexeme)) {
        struct pp_token *dup = pp_token_dup(&ctx->arena, tt);
        list_add_tail(&dup->node, tokens);

        dup->Loc = origin;
        return tt;
    }

    struct macro_arg *arg = macro_args_get(args, tt->lexeme);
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

    if (pp_token_is(it, PP_VA_OPT) && !sv_empty(fn->va_args))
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

static struct sv fn_params_next(struct fn_macro *fn, struct list_head **it)
{
    if (*it == nullptr)
        return sv("");

    if (*it == &fn->params) {
        *it = nullptr;
        return fn->va_args;
    }

    auto param = list_entry(*it, struct pp_token, node);
    *it = (*it)->next;

    return param->lexeme;
}

static struct macro_arg *macro_arg_next(struct pp_parser *ctx, struct fn_macro *fn, struct list_head *args,
                                        struct list_head **it)
{
    struct sv name = fn_params_next(fn, it);
    if (!sv_empty(name)) {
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

static inline struct sv sv_itoa(struct arena *ctx, int num)
{
    const char *str = fcc_aprintf(ctx, "%d", num);
    return sv_from(str);
}

static inline struct sv sv_quote(struct arena *ctx, const char *path)
{
    const char *str = fcc_aprintf(ctx, "\"%s\"", path);
    return sv_from(str);
}

static inline struct sv sv_timestamp(struct arena *ctx, time_t *time)
{
    static const char *weekdays[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char *months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

    struct tm tm;
    localtime_r(time, &tm);

    const char *month = months[tm.tm_mon];
    const char *weekday = weekdays[tm.tm_wday];

    const char *str = fcc_aprintf(ctx, "\"%s %s %2d %02d:%02d:%02d %d\"", weekday, month, tm.tm_mday, tm.tm_hour,
                                  tm.tm_min, tm.tm_sec, tm.tm_year + 1900);
    return sv_from(str);
}

struct sv pp_parser_has_constexpr_builtin(struct sv name)
{
    if (!sv_strcmp(name, sv("__arithmetic_fence")))
        return sv("1");

    if (!sv_strcmp(name, sv("__atomic_always_lock_free")) || !sv_strcmp(name, sv("__atomic_is_lock_free")) ||
        !sv_strcmp(name, sv("__c11_atomic_is_lock_free")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_abs")) || !sv_strcmp(name, sv("__builtin_labs")) ||
        !sv_strcmp(name, sv("__builtin_llabs")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_addcb")) || !sv_strcmp(name, sv("__builtin_addcs")) ||
        !sv_strcmp(name, sv("__builtin_addc")) || !sv_strcmp(name, sv("__builtin_addcl")) ||
        !sv_strcmp(name, sv("__builtin_addcll")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_add_overflow")) || !sv_strcmp(name, sv("__builtin_mul_overflow")) ||
        !sv_strcmp(name, sv("__builtin_sub_overflow")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_addressof")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_align_down")) || !sv_strcmp(name, sv("__builtin_align_up")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_assume")) || !sv_strcmp(name, sv("__builtin_assume_aligned")) ||
        !sv_strcmp(name, sv("__builtin_assume_separate_storage")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_bcmp")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_bitreverse8")) || !sv_strcmp(name, sv("__builtin_bitreverse16")) ||
        !sv_strcmp(name, sv("__builtin_bitreverse32")) || !sv_strcmp(name, sv("__builtin_bitreverse64")) ||
        !sv_strcmp(name, sv("__builtin_bitreverseg")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_bswap16")) || !sv_strcmp(name, sv("__builtin_bswap32")) ||
        !sv_strcmp(name, sv("__builtin_bswap64")) || !sv_strcmp(name, sv("__builtin_bswapg")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_classify_type")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_clrsb")) || !sv_strcmp(name, sv("__builtin_clrsbl")) ||
        !sv_strcmp(name, sv("__builtin_clrsbll")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_char_memchr")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_clzs")) || !sv_strcmp(name, sv("__builtin_clz")) ||
        !sv_strcmp(name, sv("__builtin_clzl")) || !sv_strcmp(name, sv("__builtin_clzll")) ||
        !sv_strcmp(name, sv("__builtin_clzg")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_complex")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_constant_p")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_ctzs")) || !sv_strcmp(name, sv("__builtin_ctz")) ||
        !sv_strcmp(name, sv("__builtin_ctzl")) || !sv_strcmp(name, sv("__builtin_ctzll")) ||
        !sv_strcmp(name, sv("__builtin_ctzg")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_dynamic_object_size")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_eh_return_data_regno")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_elementwise_abs")) || !sv_strcmp(name, sv("__builtin_elementwise_bitreverse")) ||
        !sv_strcmp(name, sv("__builtin_elementwise_max")) || !sv_strcmp(name, sv("__builtin_elementwise_min")) ||
        !sv_strcmp(name, sv("__builtin_elementwise_fma")) || !sv_strcmp(name, sv("__builtin_elementwise_popcount")) ||
        !sv_strcmp(name, sv("__builtin_elementwise_add_sat")) ||
        !sv_strcmp(name, sv("__builtin_elementwise_sub_sat")) || !sv_strcmp(name, sv("__builtin_elementwise_fshl")) ||
        !sv_strcmp(name, sv("__builtin_elementwise_fshr")) || !sv_strcmp(name, sv("__builtin_elementwise_clmul")) ||
        !sv_strcmp(name, sv("__builtin_elementwise_pext")) || !sv_strcmp(name, sv("__builtin_elementwise_pdep")) ||
        !sv_strcmp(name, sv("__builtin_elementwise_clzg")) || !sv_strcmp(name, sv("__builtin_elementwise_ctzg")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_expect")) || !sv_strcmp(name, sv("__builtin_expect_with_probability")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_copysignf")) || !sv_strcmp(name, sv("__builtin_copysign")) ||
        !sv_strcmp(name, sv("__builtin_copysignl")) || !sv_strcmp(name, sv("__builtin_copysignf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_fabsf")) || !sv_strcmp(name, sv("__builtin_fabs")) ||
        !sv_strcmp(name, sv("__builtin_fabsl")) || !sv_strcmp(name, sv("__builtin_fabsf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_ffs")) || !sv_strcmp(name, sv("__builtin_ffsl")) ||
        !sv_strcmp(name, sv("__builtin_ffsll")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_fmaxf")) || !sv_strcmp(name, sv("__builtin_fmax")) ||
        !sv_strcmp(name, sv("__builtin_fmaxl")) || !sv_strcmp(name, sv("__builtin_fmaxf16")) ||
        !sv_strcmp(name, sv("__builtin_fmaxf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_fmaximum_numf")) || !sv_strcmp(name, sv("__builtin_fmaximum_num")) ||
        !sv_strcmp(name, sv("__builtin_fmaximum_numl")) || !sv_strcmp(name, sv("__builtin_fmaximum_numf16")) ||
        !sv_strcmp(name, sv("__builtin_fmaximum_numf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_fminf")) || !sv_strcmp(name, sv("__builtin_fmin")) ||
        !sv_strcmp(name, sv("__builtin_fminl")) || !sv_strcmp(name, sv("__builtin_fminf16")) ||
        !sv_strcmp(name, sv("__builtin_fminf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_fminimum_numf")) || !sv_strcmp(name, sv("__builtin_fminimum_num")) ||
        !sv_strcmp(name, sv("__builtin_fminimum_numl")) || !sv_strcmp(name, sv("__builtin_fminimum_numf16")) ||
        !sv_strcmp(name, sv("__builtin_fminimum_numf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_fpclassify")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_huge_valf")) || !sv_strcmp(name, sv("__builtin_huge_val")) ||
        !sv_strcmp(name, sv("__builtin_huge_vall")) || !sv_strcmp(name, sv("__builtin_huge_valf16")) ||
        !sv_strcmp(name, sv("__builtin_huge_valf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_inff")) || !sv_strcmp(name, sv("__builtin_inf")) ||
        !sv_strcmp(name, sv("__builtin_infl")) || !sv_strcmp(name, sv("__builtin_inff16")) ||
        !sv_strcmp(name, sv("__builtin_inff128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_invoke")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_is_aligned")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_isfinite")) || !sv_strcmp(name, sv("__builtin_isinf")) ||
        !sv_strcmp(name, sv("__builtin_isinf_sign")) || !sv_strcmp(name, sv("__builtin_isnan")) ||
        !sv_strcmp(name, sv("__builtin_isnormal")) || !sv_strcmp(name, sv("__builtin_isfpclass")) ||
        !sv_strcmp(name, sv("__builtin_issignaling")) || !sv_strcmp(name, sv("__builtin_issubnormal")) ||
        !sv_strcmp(name, sv("__builtin_iszero")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_isgreater")) || !sv_strcmp(name, sv("__builtin_isgreaterequal")) ||
        !sv_strcmp(name, sv("__builtin_isless")) || !sv_strcmp(name, sv("__builtin_islessequal")) ||
        !sv_strcmp(name, sv("__builtin_islessgreater")) || !sv_strcmp(name, sv("__builtin_isunordered")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_launder")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_signbitf")) || !sv_strcmp(name, sv("__builtin_signbit")) ||
        !sv_strcmp(name, sv("__builtin_signbitl")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_memchr")) || !sv_strcmp(name, sv("memchr")) ||
        !sv_strcmp(name, sv("__builtin_memcmp")) || !sv_strcmp(name, sv("memcmp")) ||
        !sv_strcmp(name, sv("__builtin_memcpy")) || !sv_strcmp(name, sv("memcpy")) ||
        !sv_strcmp(name, sv("__builtin_memmove")) || !sv_strcmp(name, sv("memmove")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_strchr")) || !sv_strcmp(name, sv("strchr")) ||
        !sv_strcmp(name, sv("__builtin_strcmp")) || !sv_strcmp(name, sv("strcmp")) ||
        !sv_strcmp(name, sv("__builtin_strlen")) || !sv_strcmp(name, sv("strlen")) ||
        !sv_strcmp(name, sv("__builtin_strncmp")) || !sv_strcmp(name, sv("strncmp")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_nanf")) || !sv_strcmp(name, sv("__builtin_nan")) ||
        !sv_strcmp(name, sv("__builtin_nanl")) || !sv_strcmp(name, sv("__builtin_nanf16")) ||
        !sv_strcmp(name, sv("__builtin_nanf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_nansf")) || !sv_strcmp(name, sv("__builtin_nans")) ||
        !sv_strcmp(name, sv("__builtin_nansl")) || !sv_strcmp(name, sv("__builtin_nansf16")) ||
        !sv_strcmp(name, sv("__builtin_nansf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_object_size")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_operator_new")) || !sv_strcmp(name, sv("__builtin_operator_delete")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_parity")) || !sv_strcmp(name, sv("__builtin_parityl")) ||
        !sv_strcmp(name, sv("__builtin_parityll")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_popcount")) || !sv_strcmp(name, sv("__builtin_popcountl")) ||
        !sv_strcmp(name, sv("__builtin_popcountll")) || !sv_strcmp(name, sv("__builtin_popcountg")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_rotateleft8")) || !sv_strcmp(name, sv("__builtin_rotateleft16")) ||
        !sv_strcmp(name, sv("__builtin_rotateleft32")) || !sv_strcmp(name, sv("__builtin_rotateleft64")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_rotateright8")) || !sv_strcmp(name, sv("__builtin_rotateright16")) ||
        !sv_strcmp(name, sv("__builtin_rotateright32")) || !sv_strcmp(name, sv("__builtin_rotateright64")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_sadd_overflow")) || !sv_strcmp(name, sv("__builtin_saddl_overflow")) ||
        !sv_strcmp(name, sv("__builtin_saddll_overflow")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_smul_overflow")) || !sv_strcmp(name, sv("__builtin_smull_overflow")) ||
        !sv_strcmp(name, sv("__builtin_smulll_overflow")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_ssub_overflow")) || !sv_strcmp(name, sv("__builtin_ssubl_overflow")) ||
        !sv_strcmp(name, sv("__builtin_ssubll_overflow")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_stdc_bit_ceil")) || !sv_strcmp(name, sv("stdc_bit_ceil_uc")) ||
        !sv_strcmp(name, sv("stdc_bit_ceil_us")) || !sv_strcmp(name, sv("stdc_bit_ceil_ui")) ||
        !sv_strcmp(name, sv("stdc_bit_ceil_ul")) || !sv_strcmp(name, sv("stdc_bit_ceil_ull")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_stdc_bit_floor")) || !sv_strcmp(name, sv("stdc_bit_floor_uc")) ||
        !sv_strcmp(name, sv("stdc_bit_floor_us")) || !sv_strcmp(name, sv("stdc_bit_floor_ui")) ||
        !sv_strcmp(name, sv("stdc_bit_floor_ul")) || !sv_strcmp(name, sv("stdc_bit_floor_ull")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_stdc_bit_width")) || !sv_strcmp(name, sv("stdc_bit_width_uc")) ||
        !sv_strcmp(name, sv("stdc_bit_width_us")) || !sv_strcmp(name, sv("stdc_bit_width_ui")) ||
        !sv_strcmp(name, sv("stdc_bit_width_ul")) || !sv_strcmp(name, sv("stdc_bit_width_ull")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_stdc_count_ones")) || !sv_strcmp(name, sv("stdc_count_ones_uc")) ||
        !sv_strcmp(name, sv("stdc_count_ones_us")) || !sv_strcmp(name, sv("stdc_count_ones_ui")) ||
        !sv_strcmp(name, sv("stdc_count_ones_ul")) || !sv_strcmp(name, sv("stdc_count_ones_ull")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_stdc_count_zeros")) || !sv_strcmp(name, sv("stdc_count_zeros_uc")) ||
        !sv_strcmp(name, sv("stdc_count_zeros_us")) || !sv_strcmp(name, sv("stdc_count_zeros_ui")) ||
        !sv_strcmp(name, sv("stdc_count_zeros_ul")) || !sv_strcmp(name, sv("stdc_count_zeros_ull")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_stdc_first_leading_one")) || !sv_strcmp(name, sv("stdc_first_leading_one_uc")) ||
        !sv_strcmp(name, sv("stdc_first_leading_one_us")) || !sv_strcmp(name, sv("stdc_first_leading_one_ui")) ||
        !sv_strcmp(name, sv("stdc_first_leading_one_ul")) || !sv_strcmp(name, sv("stdc_first_leading_one_ull")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_stdc_first_leading_zero")) ||
        !sv_strcmp(name, sv("stdc_first_leading_zero_uc")) || !sv_strcmp(name, sv("stdc_first_leading_zero_us")) ||
        !sv_strcmp(name, sv("stdc_first_leading_zero_ui")) || !sv_strcmp(name, sv("stdc_first_leading_zero_ul")) ||
        !sv_strcmp(name, sv("stdc_first_leading_zero_ull")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_stdc_first_trailing_one")) ||
        !sv_strcmp(name, sv("stdc_first_trailing_one_uc")) || !sv_strcmp(name, sv("stdc_first_trailing_one_us")) ||
        !sv_strcmp(name, sv("stdc_first_trailing_one_ui")) || !sv_strcmp(name, sv("stdc_first_trailing_one_ul")) ||
        !sv_strcmp(name, sv("stdc_first_trailing_one_ull")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_stdc_first_trailing_zero")) ||
        !sv_strcmp(name, sv("stdc_first_trailing_zero_uc")) || !sv_strcmp(name, sv("stdc_first_trailing_zero_us")) ||
        !sv_strcmp(name, sv("stdc_first_trailing_zero_ui")) || !sv_strcmp(name, sv("stdc_first_trailing_zero_ul")) ||
        !sv_strcmp(name, sv("stdc_first_trailing_zero_ull")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_stdc_has_single_bit")) || !sv_strcmp(name, sv("stdc_has_single_bit_uc")) ||
        !sv_strcmp(name, sv("stdc_has_single_bit_us")) || !sv_strcmp(name, sv("stdc_has_single_bit_ui")) ||
        !sv_strcmp(name, sv("stdc_has_single_bit_ul")) || !sv_strcmp(name, sv("stdc_has_single_bit_ull")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_stdc_leading_ones")) || !sv_strcmp(name, sv("stdc_leading_ones_uc")) ||
        !sv_strcmp(name, sv("stdc_leading_ones_us")) || !sv_strcmp(name, sv("stdc_leading_ones_ui")) ||
        !sv_strcmp(name, sv("stdc_leading_ones_ul")) || !sv_strcmp(name, sv("stdc_leading_ones_ull")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_stdc_leading_zeros")) || !sv_strcmp(name, sv("stdc_leading_zeros_uc")) ||
        !sv_strcmp(name, sv("stdc_leading_zeros_us")) || !sv_strcmp(name, sv("stdc_leading_zeros_ui")) ||
        !sv_strcmp(name, sv("stdc_leading_zeros_ul")) || !sv_strcmp(name, sv("stdc_leading_zeros_ull")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_stdc_rotate_left")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_stdc_rotate_right")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_stdc_trailing_ones")) || !sv_strcmp(name, sv("stdc_trailing_ones_uc")) ||
        !sv_strcmp(name, sv("stdc_trailing_ones_us")) || !sv_strcmp(name, sv("stdc_trailing_ones_ui")) ||
        !sv_strcmp(name, sv("stdc_trailing_ones_ul")) || !sv_strcmp(name, sv("stdc_trailing_ones_ull")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_stdc_trailing_zeros")) || !sv_strcmp(name, sv("stdc_trailing_zeros_uc")) ||
        !sv_strcmp(name, sv("stdc_trailing_zeros_us")) || !sv_strcmp(name, sv("stdc_trailing_zeros_ui")) ||
        !sv_strcmp(name, sv("stdc_trailing_zeros_ul")) || !sv_strcmp(name, sv("stdc_trailing_zeros_ull")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_subcb")) || !sv_strcmp(name, sv("__builtin_subcs")) ||
        !sv_strcmp(name, sv("__builtin_subc")) || !sv_strcmp(name, sv("__builtin_subcl")) ||
        !sv_strcmp(name, sv("__builtin_subcll")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_uadd_overflow")) || !sv_strcmp(name, sv("__builtin_uaddl_overflow")) ||
        !sv_strcmp(name, sv("__builtin_uaddll_overflow")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_umul_overflow")) || !sv_strcmp(name, sv("__builtin_umull_overflow")) ||
        !sv_strcmp(name, sv("__builtin_umulll_overflow")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_usub_overflow")) || !sv_strcmp(name, sv("__builtin_usubl_overflow")) ||
        !sv_strcmp(name, sv("__builtin_usubll_overflow")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_wcschr")) || !sv_strcmp(name, sv("wcschr")) ||
        !sv_strcmp(name, sv("__builtin_wcscmp")) || !sv_strcmp(name, sv("wcscmp")) ||
        !sv_strcmp(name, sv("__builtin_wcslen")) || !sv_strcmp(name, sv("wcslen")) ||
        !sv_strcmp(name, sv("__builtin_wcsncmp")) || !sv_strcmp(name, sv("wcsncmp")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_wmemchr")) || !sv_strcmp(name, sv("wmemchr")) ||
        !sv_strcmp(name, sv("__builtin_wmemcmp")) || !sv_strcmp(name, sv("wmemcmp")) ||
        !sv_strcmp(name, sv("__builtin_wmemcpy")) || !sv_strcmp(name, sv("wmemcpy")) ||
        !sv_strcmp(name, sv("__builtin_wmemmove")) || !sv_strcmp(name, sv("wmemmove")))
        return sv("1");

    return sv("0");
}

struct sv pp_parser_has_builtin(struct sv name)
{
    if (!sv_strcmp(name, sv("__atomic_load_n")) || !sv_strcmp(name, sv("__atomic_store_n")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin___memccpy_chk")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin___memcpy_chk")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin___memmove_chk")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin___memset_chk")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin___snprintf_chk")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin___sprintf_chk")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin___stpcpy_chk")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin___stpncpy_chk")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin___strcat_chk")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin___strcpy_chk")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin___strlcat_chk")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin___strlcpy_chk")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin___strncat_chk")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin___strncpy_chk")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin___vsnprintf_chk")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin___vsprintf_chk")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_acosf")) || !sv_strcmp(name, sv("__builtin_acos")) ||
        !sv_strcmp(name, sv("__builtin_acosl")) || !sv_strcmp(name, sv("__builtin_acosf16")) ||
        !sv_strcmp(name, sv("__builtin_acosf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_acoshf")) || !sv_strcmp(name, sv("__builtin_acosh")) ||
        !sv_strcmp(name, sv("__builtin_acoshl")) || !sv_strcmp(name, sv("__builtin_acoshf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_asinf")) || !sv_strcmp(name, sv("__builtin_asin")) ||
        !sv_strcmp(name, sv("__builtin_asinl")) || !sv_strcmp(name, sv("__builtin_asinf16")) ||
        !sv_strcmp(name, sv("__builtin_asinf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_asinhf")) || !sv_strcmp(name, sv("__builtin_asinh")) ||
        !sv_strcmp(name, sv("__builtin_asinhl")) || !sv_strcmp(name, sv("__builtin_asinhf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_atanf")) || !sv_strcmp(name, sv("__builtin_atan")) ||
        !sv_strcmp(name, sv("__builtin_atanl")) || !sv_strcmp(name, sv("__builtin_atanf16")) ||
        !sv_strcmp(name, sv("__builtin_atanf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_atan2f")) || !sv_strcmp(name, sv("__builtin_atan2")) ||
        !sv_strcmp(name, sv("__builtin_atan2l")) || !sv_strcmp(name, sv("__builtin_atan2f16")) ||
        !sv_strcmp(name, sv("__builtin_atan2f128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_atanhf")) || !sv_strcmp(name, sv("__builtin_atanh")) ||
        !sv_strcmp(name, sv("__builtin_atanhl")) || !sv_strcmp(name, sv("__builtin_atanhf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_c23_va_start")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_cosf")) || !sv_strcmp(name, sv("__builtin_cos")) ||
        !sv_strcmp(name, sv("__builtin_cosl")) || !sv_strcmp(name, sv("__builtin_cosf16")) ||
        !sv_strcmp(name, sv("__builtin_cosf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_coshf")) || !sv_strcmp(name, sv("__builtin_cosh")) ||
        !sv_strcmp(name, sv("__builtin_coshl")) || !sv_strcmp(name, sv("__builtin_coshf16")) ||
        !sv_strcmp(name, sv("__builtin_coshf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_ceil")) || !sv_strcmp(name, sv("__builtin_ceilf16")) ||
        !sv_strcmp(name, sv("__builtin_ceilf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_copysignf16")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_fabsf16")) || !sv_strcmp(name, sv("__builtin_fabsf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_floorf")) || !sv_strcmp(name, sv("__builtin_floor")) ||
        !sv_strcmp(name, sv("__builtin_floorl")) || !sv_strcmp(name, sv("__builtin_floorf16")) ||
        !sv_strcmp(name, sv("__builtin_floorf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_memset")) || !sv_strcmp(name, sv("memset")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_offsetof")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_sinf")) || !sv_strcmp(name, sv("__builtin_sin")) ||
        !sv_strcmp(name, sv("__builtin_sinl")) || !sv_strcmp(name, sv("__builtin_sinf16")) ||
        !sv_strcmp(name, sv("__builtin_sinf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_sincosf")) || !sv_strcmp(name, sv("__builtin_sincos")) ||
        !sv_strcmp(name, sv("__builtin_sincosl")) || !sv_strcmp(name, sv("__builtin_sincosf16")) ||
        !sv_strcmp(name, sv("__builtin_sincosf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_sincospif")) || !sv_strcmp(name, sv("__builtin_sincospi")) ||
        !sv_strcmp(name, sv("__builtin_sincospil")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_sinhf")) || !sv_strcmp(name, sv("__builtin_sinh")) ||
        !sv_strcmp(name, sv("__builtin_sinhl")) || !sv_strcmp(name, sv("__builtin_sinhf16")) ||
        !sv_strcmp(name, sv("__builtin_sinhf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_tanf")) || !sv_strcmp(name, sv("__builtin_tan")) ||
        !sv_strcmp(name, sv("__builtin_tanl")) || !sv_strcmp(name, sv("__builtin_tanf16")) ||
        !sv_strcmp(name, sv("__builtin_tanf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_tanhf")) || !sv_strcmp(name, sv("__builtin_tanh")) ||
        !sv_strcmp(name, sv("__builtin_tanhl")) || !sv_strcmp(name, sv("__builtin_tanhf16")) ||
        !sv_strcmp(name, sv("__builtin_tanhf128")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_unreachable")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_va_arg")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_va_copy")))
        return sv("1");

    if (!sv_strcmp(name, sv("__builtin_va_end")))
        return sv("1");

    if (!sv_strcmp(name, sv("__sync_synchronize")))
        return sv("1");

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
        struct sv quoted = sv_quote(&ctx->driver->arena, ctx->base_file);
        pp_token_init(token, PP_STRING, macro.Loc, quoted, false, false);
        return true;
    }

    case PP_MACRO_COUNTER: {
        struct sv number = sv_itoa(&ctx->driver->arena, ctx->counter++);
        pp_token_init(token, PP_NUMBER, macro.Loc, number, false, false);
        return true;
    }

    case PP_MACRO_DATE:
        pp_token_init(token, PP_STRING, macro.Loc, ctx->date, false, false);
        return true;

    case PP_MACRO_FILE: {
        struct sv quoted = sv_quote(&ctx->driver->arena, macro.Loc.path);
        pp_token_init(token, PP_STRING, macro.Loc, quoted, false, false);
        return true;
    }

    case PP_MACRO_FILE_NAME: {
        const char *path = strrchr(macro.Loc.path, '/');
        struct sv quoted = sv_quote(&ctx->driver->arena, path ? path + 1 : path);
        pp_token_init(token, PP_STRING, macro.Loc, quoted, false, false);
        return true;
    }

    case PP_MACRO_INCLUDE_LEVEL: {
        struct sv number = sv_itoa(&ctx->driver->arena, ctx->include_level);
        pp_token_init(token, PP_NUMBER, macro.Loc, number, false, false);
        return true;
    }

    case PP_MACRO_LINE: {
        struct sv number = sv_itoa(&ctx->driver->arena, macro.Loc.line);
        pp_token_init(token, PP_NUMBER, macro.Loc, number, false, false);
        return true;
    }

    case PP_MACRO_TIME:
        pp_token_init(token, PP_STRING, macro.Loc, ctx->time, false, false);
        return true;

    case PP_MACRO_TIMESTAMP: {
        struct sv real = sv_realpath(&ctx->arena, macro.Loc.path);
        time_t time = source_mtime(&ctx->arena, real);

        struct sv quoted = sv_timestamp(&ctx->driver->arena, &time);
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

        struct macro *m = macro_get(&ctx->macros, token->lexeme);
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
