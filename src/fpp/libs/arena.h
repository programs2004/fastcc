#ifndef ARENA_H
#define ARENA_H

#include "linux/align.h"
#include "linux/types.h"

#include <stddef.h>

#define ARENA_BLOCK_SIZE (64 * 1024 - sizeof(struct block))

struct arena {
    struct block *head;
    size_t offset;
};

struct block {
    struct block *next;
    alignas(max_align_t) u8 data[];
};

void arena_init(struct arena *ctx);

void arena_dispose(struct arena *ctx);

void *arena_grow(struct arena *ctx, size_t size);

char *arena_strdup(struct arena *ctx, const char *str);

static inline void *arena_bump(struct arena *ctx, size_t size)
{
    size_t offset = ALIGN(ctx->offset, alignof(max_align_t));
    if (!ctx->head || size > ARENA_BLOCK_SIZE - offset)
        return arena_grow(ctx, size);

    ctx->offset = offset + size;
    return &ctx->head->data[offset];
}

#endif
