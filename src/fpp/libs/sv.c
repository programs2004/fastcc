#include "sv.h"

#include <stdlib.h>
#include <string.h>

extern char *realpath(const char *restrict name, char *restrict resolved);

struct sv sv_from(const char *str)
{
    size_t len = strlen(str);
    return sv_new(len, str);
}

struct sv sv_new(size_t size, const char *data)
{
    return (struct sv){.data = data, .size = size};
}

void sv_format(FFILE *ctx, va_list *arg)
{
    auto s = va_arg(*arg, struct sv);
    for (size_t i = 0; i < s.size; i++) {
        fcc_putc(ctx, s.data[i]);
    }
}

int sv_strcmp(struct sv s1, struct sv s2)
{
    if (s1.size != s2.size)
        return s1.size - s2.size;

    return strncmp(s1.data, s2.data, s1.size);
}

char *sv_strcpy(char *restrict s1, struct sv s2)
{
    memcpy(s1, s2.data, s2.size);
    s1[s2.size] = '\0';
    return s1;
}

char *sv_cstr(struct arena *arena, struct sv s)
{
    char *new = arena_bump(arena, s.size + 1);
    return sv_strcpy(new, s);
}

struct sv sv_strdup(struct arena *arena, struct sv s)
{
    char *new = arena_bump(arena, s.size);
    memcpy(new, s.data, s.size);
    return sv_new(s.size, new);
}

bool sv_empty(struct sv s)
{
    return s.size == 0;
}

bool sv_starts_with(struct sv s1, struct sv s2)
{
    if (s2.size > s1.size)
        return false;

    return !strncmp(s1.data, s2.data, s2.size);
}

bool sv_ends_with(struct sv s1, struct sv s2)
{
    if (s2.size > s1.size)
        return false;

    size_t diff = s1.size - s2.size;
    return !strncmp(s1.data + diff, s2.data, s2.size);
}

static struct sv sv_rstrip(struct sv s1, struct sv s2);

struct sv sv_substr(struct sv s, size_t pos, size_t count)
{
    return sv_new(count, &s.data[pos]);
}

struct sv sv_strip(struct sv s1, struct sv s2)
{
    s1 = sv_lstrip(s1, s2);
    s1 = sv_rstrip(s1, s2);
    return s1;
}

struct sv sv_lstrip(struct sv s1, struct sv s2)
{
    if (!sv_starts_with(s1, s2))
        return s1;

    return sv_substr(s1, s2.size, s1.size - s2.size);
}

static struct sv sv_rstrip(struct sv s1, struct sv s2)
{
    if (!sv_ends_with(s1, s2))
        return s1;

    return sv_substr(s1, 0, s1.size - s2.size);
}

struct sv sv_strcat(struct arena *arena, struct sv s1, struct sv s2)
{
    char *str = fcc_aprintf(arena, "%S%S", s1, s2);
    return sv_new(s1.size + s2.size, str);
}

i64 sv_strtoi64(struct sv s)
{
    static char buf[100];
    sv_strcpy(buf, s);
    return strtoll(buf, nullptr, 0);
}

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

int sv_strtoc(struct sv s)
{
    s = sv_lstrip(s, sv("u8"));
    s = sv_lstrip(s, sv("u"));
    s = sv_lstrip(s, sv("U"));
    s = sv_lstrip(s, sv("L"));
    s = sv_strip(s, sv("\""));
    s = sv_strip(s, sv("\'"));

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

struct sv sv_realpath(struct arena *arena, const char *path)
{
    char *real = realpath(path, nullptr);
    if (!real)
        return sv("");

    size_t len = strlen(real);
    char *dup = arena_bump(arena, len + 1);
    if (!dup) {
        free(real);
        return sv("");
    }

    strcpy(dup, real);
    free(real);

    return sv_new(len, dup);
}
