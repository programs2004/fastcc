#include "report.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static enum report_color_mode g_color_mode = REPORT_COLOR_AUTO;

void report_color(enum report_color_mode mode)
{
    g_color_mode = mode;
}

static bool report_should_use_color(FILE *stream)
{
    if (g_color_mode == REPORT_COLOR_ON)
        return true;

    if (g_color_mode == REPORT_COLOR_OFF)
        return false;

    if (!isatty(fileno(stream)) || getenv("NO_COLOR"))
        return false;

    const char *term = getenv("TERM");
    return term && strcmp(term, "dumb");
}

int report_fprintf(FILE *stream, const char *restrict color, const char *restrict fmt, ...)
{
    va_list ap;
    va_start(ap);

    int len = report_vfprintf(stream, color, fmt, &ap);
    va_end(ap);

    return len;
}

int report_vfprintf(FILE *stream, const char *restrict color, const char *restrict fmt, va_list *arg)
{
    bool use_color = report_should_use_color(stream);

    int len = 0;
    if (use_color)
        len += fcc_fprintf(stream, color);

    len += fcc_vfprintf(stream, fmt, arg);

    if (use_color)
        len += fcc_fprintf(stream, AEC_RESET);

    return len;
}

static bool token_is_keyword(struct sv tt)
{
    switch (tt.data[0]) {
    case 'a':
        if (!sv_strcmp(tt, sv("auto")))
            return true;
        if (!sv_strcmp(tt, sv("alignas")))
            return true;
        if (!sv_strcmp(tt, sv("alignof")))
            return true;
        if (!sv_strcmp(tt, sv("asm")))
            return true;
        break;

    case 'b':
        if (!sv_strcmp(tt, sv("break")))
            return true;
        if (!sv_strcmp(tt, sv("bool")))
            return true;
        break;

    case 'c':
        if (!sv_strcmp(tt, sv("case")))
            return true;
        if (!sv_strcmp(tt, sv("char")))
            return true;
        if (!sv_strcmp(tt, sv("const")))
            return true;
        if (!sv_strcmp(tt, sv("constexpr")))
            return true;
        if (!sv_strcmp(tt, sv("continue")))
            return true;
        break;

    case 'd':
        if (!sv_strcmp(tt, sv("default")))
            return true;
        if (!sv_strcmp(tt, sv("do")))
            return true;
        if (!sv_strcmp(tt, sv("double")))
            return true;
        break;

    case 'e':
        if (!sv_strcmp(tt, sv("else")))
            return true;
        if (!sv_strcmp(tt, sv("enum")))
            return true;
        if (!sv_strcmp(tt, sv("extern")))
            return true;
        break;

    case 'f':
        if (!sv_strcmp(tt, sv("float")))
            return true;
        if (!sv_strcmp(tt, sv("for")))
            return true;
        if (!sv_strcmp(tt, sv("false")))
            return true;
        break;

    case 'g':
        if (!sv_strcmp(tt, sv("goto")))
            return true;
        break;

    case 'i':
        if (!sv_strcmp(tt, sv("if")))
            return true;
        if (!sv_strcmp(tt, sv("inline")))
            return true;
        if (!sv_strcmp(tt, sv("int")))
            return true;
        break;

    case 'l':
        if (!sv_strcmp(tt, sv("long")))
            return true;
        break;

    case 'n':
        if (!sv_strcmp(tt, sv("nullptr")))
            return true;
        break;

    case 'r':
        if (!sv_strcmp(tt, sv("register")))
            return true;
        if (!sv_strcmp(tt, sv("restrict")))
            return true;
        if (!sv_strcmp(tt, sv("return")))
            return true;
        break;

    case 's':
        if (!sv_strcmp(tt, sv("short")))
            return true;
        if (!sv_strcmp(tt, sv("signed")))
            return true;
        if (!sv_strcmp(tt, sv("sizeof")))
            return true;
        if (!sv_strcmp(tt, sv("static")))
            return true;
        if (!sv_strcmp(tt, sv("struct")))
            return true;
        if (!sv_strcmp(tt, sv("switch")))
            return true;
        if (!sv_strcmp(tt, sv("static_assert")))
            return true;
        break;

    case 't':
        if (!sv_strcmp(tt, sv("typedef")))
            return true;
        if (!sv_strcmp(tt, sv("typeof")))
            return true;
        if (!sv_strcmp(tt, sv("typeof_unqual")))
            return true;
        if (!sv_strcmp(tt, sv("true")))
            return true;
        if (!sv_strcmp(tt, sv("thread_local")))
            return true;
        break;

    case 'u':
        if (!sv_strcmp(tt, sv("union")))
            return true;
        if (!sv_strcmp(tt, sv("unsigned")))
            return true;
        break;

    case 'v':
        if (!sv_strcmp(tt, sv("void")))
            return true;
        if (!sv_strcmp(tt, sv("volatile")))
            return true;
        break;

    case 'w':
        if (!sv_strcmp(tt, sv("while")))
            return true;
        break;

    case '_':
        if (!sv_strcmp(tt, sv("_Alignof")))
            return true;
        if (!sv_strcmp(tt, sv("_Alignas")))
            return true;
        if (!sv_strcmp(tt, sv("_Atomic")))
            return true;
        if (!sv_strcmp(tt, sv("_BitInt")))
            return true;
        if (!sv_strcmp(tt, sv("_Bool")))
            return true;
        if (!sv_strcmp(tt, sv("_Complex")))
            return true;
        if (!sv_strcmp(tt, sv("_Decimal32")))
            return true;
        if (!sv_strcmp(tt, sv("_Decimal64")))
            return true;
        if (!sv_strcmp(tt, sv("_Decimal128")))
            return true;
        if (!sv_strcmp(tt, sv("_Float16")))
            return true;
        if (!sv_strcmp(tt, sv("_Generic")))
            return true;
        if (!sv_strcmp(tt, sv("_Imaginary")))
            return true;
        if (!sv_strcmp(tt, sv("_Noreturn")))
            return true;
        if (!sv_strcmp(tt, sv("_Static_assert")))
            return true;
        if (!sv_strcmp(tt, sv("_Thread_local")))
            return true;
        if (!sv_strcmp(tt, sv("__asm")) || !sv_strcmp(tt, sv("__asm__")))
            return true;
        if (!sv_strcmp(tt, sv("__attribute")) || !sv_strcmp(tt, sv("__attribute__")))
            return true;
        if (!sv_strcmp(tt, sv("__builtin_offsetof")))
            return true;
        if (!sv_strcmp(tt, sv("__complex")) || !sv_strcmp(tt, sv("__complex__")))
            return true;
        if (!sv_strcmp(tt, sv("__const")) || !sv_strcmp(tt, sv("__const__")))
            return true;
        if (!sv_strcmp(tt, sv("__float128")))
            return true;
        if (!sv_strcmp(tt, sv("__inline")) || !sv_strcmp(tt, sv("__inline__")))
            return true;
        if (!sv_strcmp(tt, sv("__int128")))
            return true;
        if (!sv_strcmp(tt, sv("__nullptr")))
            return true;
        if (!sv_strcmp(tt, sv("__restrict")) || !sv_strcmp(tt, sv("__restrict__")))
            return true;
        if (!sv_strcmp(tt, sv("__signed")) || !sv_strcmp(tt, sv("__signed__")))
            return true;
        if (!sv_strcmp(tt, sv("__typeof")) || !sv_strcmp(tt, sv("__typeof__")))
            return true;
        if (!sv_strcmp(tt, sv("__typeof_unqual")) || !sv_strcmp(tt, sv("__typeof_unqual__")))
            return true;
        if (!sv_strcmp(tt, sv("__volatile")) || !sv_strcmp(tt, sv("__volatile__")))
            return true;
        break;
    }

    return false;
}

void report_init(struct report *ctx, struct source_map *source_map)
{
    ctx->num_error = 0;
    ctx->num_warning = 0;
    ctx->source_map = source_map;
}

void report_print(struct report *ctx)
{
    int num_error = ctx->num_error;
    int num_warning = ctx->num_warning;

    if (num_error > 0 && num_warning > 0)
        fcc_fprintf(stderr, "%d warning and %d error generated.\n", num_warning, num_error);
    else if (num_error > 0)
        fcc_fprintf(stderr, "%d error generated.\n", num_error);
    else if (num_warning > 0)
        fcc_fprintf(stderr, "%d warning generated.\n", num_warning);
}

static void report_location(struct SrcLoc Loc)
{
    size_t len_pwd = 0;
    char pwd[4096];

    if (getcwd(pwd, sizeof pwd)) {
        len_pwd = strlen(pwd);
    }

    const char *path = Loc.path;
    if (!strncmp(path, pwd, len_pwd)) {
        path += len_pwd + 1;
    }

    report_fprintf(stderr, AEC_BOLD, "%s:%zu:%zu: ", path, Loc.line, Loc.column);
}

static struct sv scan_ident(const char *str)
{
    const char *end = str + 1;
    while (isalnum(*end) || (*end == '_'))
        end++;

    return sv_new(str, end - str);
}

static struct sv scan_number(const char *str)
{
    const char *end = str;
    while (isalnum(*end) || *end == '.') {
        bool exp = *end == 'e' || *end == 'E' || *end == 'p' || *end == 'P';
        end++;

        if (exp && (*end == '+' || *end == '-'))
            end++;
    }

    return sv_new(str, end - str);
}

static void report_source_line(const char *p)
{
    while (*p && *p != '\n') {
        if (isalpha(*p) || (*p == '_')) {
            struct sv sv = scan_ident(p);
            if (token_is_keyword(sv)) {
                report_fprintf(stderr, AEC_BLUE, "%S", sv);
            } else {
                fcc_fprintf(stderr, "%S", sv);
            }
            p += sv.size;
        } else if (isdigit(*p)) {
            struct sv sv = scan_number(p);
            report_fprintf(stderr, AEC_GREEN, "%S", sv);
            p += sv.size;
        } else {
            fputc(*p++, stderr);
        }
    }
}

static void report_source(struct report *ctx, struct SrcLoc Loc)
{
    if (!source_get(ctx->source_map, Loc.path))
        return;

    fcc_fprintf(stderr, "    %zu | ", Loc.line);
    report_source_line(Loc.start);
    fcc_fprintf(stderr, "\n");

    int len_lineno = fcc_snprintf(nullptr, 0, "%zu", Loc.line);
    fcc_fprintf(stderr, "    %*s | ", len_lineno, "");

    for (size_t i = 1; i < Loc.column; i++)
        fputc(' ', stderr);

    report_fprintf(stderr, AEC_GREEN_BOLD, "^\n");
}

void report_verror(struct report *ctx, struct SrcLoc Loc, const char *fmt, va_list *args)
{
    ctx->num_error++;
    report_location(Loc);

    report_fprintf(stderr, AEC_RED_BOLD, "error: ");
    report_vfprintf(stderr, AEC_BOLD, fmt, args);
    fcc_fprintf(stderr, "\n");

    report_source(ctx, Loc);
}

void report_error(struct report *ctx, struct SrcLoc Loc, const char *fmt, ...)
{
    va_list args;
    va_start(args);

    report_verror(ctx, Loc, fmt, &args);
    va_end(args);
}

void report_vwarning(struct report *ctx, struct SrcLoc Loc, const char *fmt, va_list *args)
{
    if (source_is_system(ctx->source_map, Loc.path))
        return;

    ctx->num_warning++;
    report_location(Loc);

    report_fprintf(stderr, AEC_MAGENTA_BOLD, "warning: ");
    report_vfprintf(stderr, AEC_BOLD, fmt, args);
    fcc_fprintf(stderr, "\n");

    report_source(ctx, Loc);
}

void report_warning(struct report *ctx, struct SrcLoc Loc, const char *fmt, ...)
{
    va_list args;
    va_start(args);

    report_vwarning(ctx, Loc, fmt, &args);
    va_end(args);
}

void report_note(struct report *ctx, struct SrcLoc Loc, const char *fmt, ...)
{
    report_location(Loc);
    report_fprintf(stderr, AEC_CYAN_BOLD, "note: ");

    va_list args;
    va_start(args);
    fcc_vfprintf(stderr, fmt, &args);
    va_end(args);

    fcc_fprintf(stderr, "\n");
    report_source(ctx, Loc);
}

void report_cli_error(struct report *ctx, const char *exec, const char *fmt, ...)
{
    ctx->num_error++;

    fcc_fprintf(stderr, "%s: ", exec);
    report_fprintf(stderr, AEC_RED_BOLD, "error: ");

    va_list ap;
    va_start(ap);
    report_vfprintf(stderr, AEC_BOLD, fmt, &ap);
    va_end(ap);

    fcc_fprintf(stderr, "\n");
}

void report_cli_warning(struct report *ctx, const char *exec, const char *fmt, ...)
{
    ctx->num_warning++;

    fcc_fprintf(stderr, "%s: ", exec);
    report_fprintf(stderr, AEC_MAGENTA_BOLD, "warning: ");

    va_list ap;
    va_start(ap);
    report_vfprintf(stderr, AEC_BOLD, fmt, &ap);
    va_end(ap);

    fcc_fprintf(stderr, "\n");
}

[[noreturn]] void report_fatal_error(const char *fmt, ...)
{
    va_list ap;
    va_start(ap);

    report_fprintf(stderr, AEC_RED_BOLD, "fatal error: ");
    report_vfprintf(stderr, AEC_BOLD, fmt, &ap);
    fcc_fprintf(stderr, "\n");

    va_end(ap);
    exit(1);
}
