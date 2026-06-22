#ifndef SV_H
#define SV_H

#include "printf.h"

#define sv(str) (struct sv){.data = str, .size = sizeof(str) - 1}

struct sv {
    size_t size;
    const char *data;
};

struct sv sv_new(size_t size, const char *data);

struct sv sv_from(const char *str);

void sv_format(FFILE *ctx, va_list *arg);

int sv_strcmp(struct sv s1, struct sv s2);

char *sv_strcpy(char *restrict s1, struct sv s2);

char *sv_cstr(struct arena *arena, struct sv s);

struct sv sv_strdup(struct arena *arena, struct sv s);

bool sv_empty(struct sv s);

bool sv_starts_with(struct sv s1, struct sv s2);

bool sv_ends_with(struct sv s1, struct sv s2);

struct sv sv_substr(struct sv s, size_t pos, size_t count);

struct sv sv_strip(struct sv s1, struct sv s2);

struct sv sv_lstrip(struct sv s1, struct sv s2);

struct sv sv_strcat(struct arena *arena, struct sv s1, struct sv s2);

i64 sv_strtoi64(struct sv sv);

int sv_strtoc(struct sv s);

struct sv sv_realpath(struct arena *arena, const char *path);

#endif
