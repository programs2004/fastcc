#include "arena.h"

#include "linux/align.h"
#include "linux/overflow.h"

#include <stdlib.h>
#include <string.h>

#define BLOCK_SIZE (64 * 1024 - sizeof(struct block))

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

static struct block *arena_push(struct arena *ctx)
{
    struct block *new = malloc(struct_size(new, data, BLOCK_SIZE));
    if (!new)
        exit(1);

    new->next = ctx->head;
    ctx->head = new;
    ctx->offset = 0;

    return new;
}

static void *arena_large(struct arena *ctx, size_t size)
{
    struct block *new = malloc(struct_size(new, data, size));
    if (!new)
        exit(1);

    if (!ctx->head) {
        new->next = nullptr;
        ctx->head = new;
        ctx->offset = BLOCK_SIZE;
        return new->data;
    }

    struct block *cur = ctx->head;
    new->next = cur->next;
    cur->next = new;

    return new->data;
}

void *arena_bump(struct arena *ctx, size_t size)
{
    if (size >= BLOCK_SIZE)
        return arena_large(ctx, size);

    size_t alignment = alignof(max_align_t);
    size_t offset = ALIGN(ctx->offset, alignment);

    if (!ctx->head || offset + size > BLOCK_SIZE) {
        offset = 0;
        arena_push(ctx);
    }

    void *ptr = &ctx->head->data[offset];
    ctx->offset = offset + size;

    return ptr;
}

char *arena_strdup(struct arena *ctx, const char *str)
{
    size_t len = strlen(str);
    char *new = arena_bump(ctx, len + 1);
    memcpy(new, str, len + 1);
    return new;
}
