#ifndef SV_H
#define SV_H

#include "printf.h"

#include "linux/array_size.h"

#include <string.h>

#define sv(str) sv_new(str, ARRAY_SIZE(str) - 1)

struct sv {
    size_t size;
    const char *data;
};

static inline struct sv sv_new(const char *data, size_t size)
{
    return (struct sv){.data = data, .size = size};
}

static inline struct sv sv_from(const char *s)
{
    return sv_new(s, strlen(s));
}

static inline bool sv_empty(struct sv s)
{
    return s.size == 0;
}

static inline int sv_strcmp(struct sv a, struct sv b)
{
    if (a.size != b.size)
        return a.size - b.size;

    return memcmp(a.data, b.data, a.size);
}

static inline int sv_strncmp(const char *str, struct sv s)
{
    return strncmp(str, s.data, s.size);
}

static inline char *sv_strcpy(char *restrict a, struct sv b)
{
    memcpy(a, b.data, b.size);
    a[b.size] = '\0';
    return a;
}

static inline struct sv sv_slice(struct sv s, size_t lo, size_t hi)
{
    return sv_new(&s.data[lo], hi - lo);
}

static inline char *sv_cstr(struct arena *arena, struct sv s)
{
    char *new = arena_bump(arena, s.size + 1);
    return sv_strcpy(new, s);
}

static inline struct sv sv_strdup(struct arena *arena, struct sv s)
{
    char *new = arena_bump(arena, s.size);
    memcpy(new, s.data, s.size);
    return sv_new(new, s.size);
}

static inline struct sv sv_strcat(struct arena *arena, struct sv a, struct sv b)
{
    char *new = fcc_aprintf(arena, "%S%S", a, b);
    return sv_new(new, a.size + b.size);
}

static inline void sv_format(FFILE *ctx, va_list *arg)
{
    auto s = va_arg(*arg, struct sv);
    for (size_t i = 0; i < s.size; i++) {
        fcc_putc(ctx, s.data[i]);
    }
}

#endif
