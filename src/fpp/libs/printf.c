#include "printf.h"

#include <ctype.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static fcc_format_fn g_formats[256];

void fcc_printf_format(unsigned char specifier, fcc_format_fn callback)
{
    g_formats[specifier] = callback;
}

struct IO_FFILE {
    int count;
    void *data;
    void (*putc_fn)(void *ctx, char c);
};

void fcc_putc(FFILE *ctx, char c)
{
    ctx->count++;
    ctx->putc_fn(ctx->data, c);
}

void fcc_puts(FFILE *ctx, const char *restrict s)
{
    while (*s) {
        fcc_putc(ctx, *s++);
    }
}

void fcc_putf(FFILE *ctx, const char *restrict format, ...)
{
    va_list ap;
    va_start(ap);
    fcc_vputf(ctx, format, &ap);
    va_end(ap);
}

static inline void put_padding(FFILE *ctx, int count, char c)
{
    while (count-- > 0) {
        fcc_putc(ctx, c);
    }
}

void fcc_vputf(FFILE *ctx, const char *restrict format, va_list *arg)
{
    static char buf[4096];
    enum { LEN_NONE, LEN_hh, LEN_h, LEN_l, LEN_ll, LEN_j, LEN_z, LEN_t, LEN_L };

    for (const char *p = format; *p;) {
        if (*p != '%') {
            fcc_putc(ctx, *p++);
            continue;
        }

        p++;

        bool left = false;
        bool zero = false;

        int width = 0;
        int prec = -1;
        int mode = LEN_NONE;

        while (strchr("-+ #0", *p)) {
            if (*p == '-')
                left = true;
            else if (*p == '0')
                zero = true;

            p++;
        }

        char *end;
        if (*p == '*') {
            width = va_arg(*arg, int);
            p++;
        } else if (isdigit(*p)) {
            width = strtol(p, &end, 10);
            p = end;
        }

        if (*p == '.') {
            p++;
            prec = 0;
            if (*p == '*') {
                prec = va_arg(*arg, int);
                p++;
            } else if (isdigit(*p)) {
                prec = strtol(p, &end, 10);
                p = end;
            }
        }

        if (*p == 'h') {
            p++;
            if (*p == 'h') {
                mode = LEN_hh;
                p++;
            } else {
                mode = LEN_h;
            }
        } else if (*p == 'l') {
            p++;
            if (*p == 'l') {
                mode = LEN_ll;
                p++;
            } else {
                mode = LEN_l;
            }
        } else if (*p == 'j') {
            mode = LEN_j;
            p++;
        } else if (*p == 'z') {
            mode = LEN_z;
            p++;
        } else if (*p == 't') {
            mode = LEN_t;
            p++;
        } else if (*p == 'L') {
            mode = LEN_L;
            p++;
        }

        unsigned char spec = *p++;
        switch (spec) {
        case 'd':
        case 'i': {
            intmax_t val;
            if (mode == LEN_hh)
                val = (signed char)va_arg(*arg, int);
            else if (mode == LEN_h)
                val = (short)va_arg(*arg, int);
            else if (mode == LEN_l)
                val = va_arg(*arg, long);
            else if (mode == LEN_ll)
                val = va_arg(*arg, long long);
            else if (mode == LEN_j)
                val = va_arg(*arg, intmax_t);
            else if (mode == LEN_z)
                val = va_arg(*arg, ssize_t);
            else if (mode == LEN_t)
                val = va_arg(*arg, ptrdiff_t);
            else
                val = va_arg(*arg, int);

            snprintf(buf, sizeof(buf), "%" PRIdMAX, val);
            break;
        }

        case 'u':
        case 'o':
        case 'x':
        case 'X': {
            unsigned long long val;
            if (mode == LEN_hh)
                val = (unsigned char)va_arg(*arg, unsigned);
            else if (mode == LEN_h)
                val = (unsigned short)va_arg(*arg, unsigned);
            else if (mode == LEN_l)
                val = va_arg(*arg, unsigned long);
            else if (mode == LEN_ll)
                val = va_arg(*arg, unsigned long long);
            else if (mode == LEN_j)
                val = va_arg(*arg, uintmax_t);
            else if (mode == LEN_z)
                val = va_arg(*arg, size_t);
            else if (mode == LEN_t)
                val = va_arg(*arg, ptrdiff_t);
            else
                val = va_arg(*arg, unsigned);

            const char *fmt;
            if (spec == 'u')
                fmt = "%llu";
            else if (spec == 'o')
                fmt = "%llo";
            else if (spec == 'x')
                fmt = "%llx";
            else
                fmt = "%llX";

            snprintf(buf, sizeof(buf), fmt, val);
            break;
        }

        case 'f':
        case 'F':
        case 'e':
        case 'g':
        case 'G': {
            const char *fmt;
            if (spec == 'f')
                fmt = (mode == LEN_L) ? "%Lf" : "%f";
            else if (spec == 'F')
                fmt = (mode == LEN_L) ? "%LF" : "%F";
            else if (spec == 'e')
                fmt = (mode == LEN_L) ? "%Le" : "%e";
            else if (spec == 'g')
                fmt = (mode == LEN_L) ? "%Lg" : "%g";
            else
                fmt = (mode == LEN_L) ? "%LG" : "%G";

            if (mode == LEN_L) {
                long double v = va_arg(*arg, long double);
                snprintf(buf, sizeof(buf), fmt, v);
            } else {
                double v = va_arg(*arg, double);
                snprintf(buf, sizeof(buf), fmt, v);
            }

            break;
        }

        case 'c':
            snprintf(buf, sizeof(buf), "%c", va_arg(*arg, int));
            break;

        case 's': {
            const char *s = va_arg(*arg, const char *);
            if (prec >= 0)
                snprintf(buf, sizeof(buf), "%.*s", prec, s);
            else
                snprintf(buf, sizeof(buf), "%s", s);

            break;
        }

        case 'p':
            snprintf(buf, sizeof(buf), "%p", va_arg(*arg, void *));
            break;

        case 'n':
            continue;

        case '%':
            snprintf(buf, sizeof(buf), "%%");
            break;

        default:
            if (g_formats[spec]) {
                g_formats[spec](ctx, arg);
                continue;
            }

            snprintf(buf, sizeof(buf), "%%%c", spec);
        }

        int len = strlen(buf);
        int pad = width - len;

        if (left) {
            fcc_puts(ctx, buf);
            put_padding(ctx, pad, ' ');
        } else {
            put_padding(ctx, pad, zero ? '0' : ' ');
            fcc_puts(ctx, buf);
        }
    }
}

static void fstream_putc(void *stream, char c)
{
    fputc(c, stream);
}

static void fstream_init(struct IO_FFILE *file, FILE *stream)
{
    file->count = 0;
    file->data = stream;
    file->putc_fn = fstream_putc;
}

static void sstream_putc(void *stream, char c)
{
    char **buf = stream;
    if (*buf) {
        *(*buf)++ = c;
    }
}

static void sstream_init(struct IO_FFILE *file, char *restrict *stream)
{
    file->count = 0;
    file->data = (void *)stream;
    file->putc_fn = sstream_putc;
}

int fcc_printf(const char *restrict format, ...)
{
    va_list ap;
    va_start(ap);

    int len = fcc_vprintf(format, &ap);
    va_end(ap);

    return len;
}

int fcc_vprintf(const char *restrict format, va_list *arg)
{
    return fcc_vfprintf(stdout, format, arg);
}

int fcc_fprintf(FILE *stream, const char *restrict format, ...)
{
    va_list ap;
    va_start(ap);

    int len = fcc_vfprintf(stream, format, &ap);
    va_end(ap);

    return len;
}

int fcc_vfprintf(FILE *stream, const char *restrict format, va_list *arg)
{
    struct IO_FFILE ctx;
    fstream_init(&ctx, stream);
    fcc_vputf(&ctx, format, arg);
    return ctx.count;
}

int fcc_sprintf(char *restrict s, const char *restrict format, ...)
{
    va_list ap;
    va_start(ap);

    int len = fcc_vsprintf(s, format, &ap);
    va_end(ap);

    return len;
}

int fcc_vsprintf(char *restrict s, const char *restrict format, va_list *arg)
{
    return fcc_vsnprintf(s, -1, format, arg);
}

int fcc_snprintf(char *restrict s, size_t n, const char *restrict format, ...)
{
    va_list ap;
    va_start(ap);

    int len = fcc_vsnprintf(s, n, format, &ap);
    va_end(ap);

    return len;
}

int fcc_vsnprintf(char *restrict s, size_t n, const char *restrict format, va_list *arg)
{
    struct IO_FFILE ctx;
    sstream_init(&ctx, &s);

    fcc_vputf(&ctx, format, arg);
    fcc_putc(&ctx, '\0');

    return ctx.count - 1;
}

char *fcc_aprintf(struct arena *ctx, const char *restrict format, ...)
{
    va_list args;
    va_start(args);

    char *str = fcc_vaprintf(ctx, format, &args);
    va_end(args);

    return str;
}

char *fcc_vaprintf(struct arena *ctx, const char *restrict format, va_list *args)
{
    va_list copy;
    va_copy(copy, *args);

    int len = fcc_vsnprintf(nullptr, 0, format, &copy);
    va_end(copy);

    char *str = arena_bump(ctx, len + 1);
    fcc_vsnprintf(str, len + 1, format, args);
    return str;
}
