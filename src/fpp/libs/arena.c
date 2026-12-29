#include "arena.h"

#include "linux/overflow.h"

#include <stdlib.h>
#include <string.h>

void arena_init(struct arena *ctx)
{
    ctx->head = nullptr;
    ctx->offset = 0;
}

void arena_dispose(struct arena *ctx)
{
    struct block *item, *next;
    for (item = ctx->head; item; item = next) {
        next = item->next;
        free(item);
    }

    arena_init(ctx);
}

static void *arena_large(struct arena *ctx, size_t size)
{
    struct block *new = malloc(struct_size(new, data, size));
    if (!new)
        exit(1);

    if (!ctx->head) {
        new->next = nullptr;
        ctx->head = new;
        ctx->offset = ARENA_BLOCK_SIZE;
        return new->data;
    }

    struct block *cur = ctx->head;
    new->next = cur->next;
    cur->next = new;

    return new->data;
}

void *arena_grow(struct arena *ctx, size_t size)
{
    if (size >= ARENA_BLOCK_SIZE)
        return arena_large(ctx, size);

    struct block *new = malloc(struct_size(new, data, ARENA_BLOCK_SIZE));
    if (!new)
        exit(1);

    new->next = ctx->head;
    ctx->head = new;
    ctx->offset = size;

    return new->data;
}

char *arena_strdup(struct arena *ctx, const char *str)
{
    size_t len = strlen(str);
    char *new = arena_bump(ctx, len + 1);
    memcpy(new, str, len + 1);
    return new;
}
