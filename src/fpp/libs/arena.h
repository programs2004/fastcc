#ifndef ARENA_H
#define ARENA_H

#include "types.h"

#include <stddef.h>

struct arena {
    struct block *head;
    size_t offset;
};

struct block {
    struct block *next;
    alignas(max_align_t) u8 data[];
};

static inline size_t aligned(size_t n, size_t alignment)
{
    size_t mask = alignment - 1;
    return (n + mask) & ~mask;
}

void arena_init(struct arena *ctx);

void arena_dispose(struct arena *ctx);

void *arena_bump(struct arena *ctx, size_t size);

char *arena_strdup(struct arena *ctx, const char *str);

#endif
