#include "intern.h"

#include "linux/overflow.h"
#include "linux/stringhash.h"

#include <string.h>

struct intern_entry {
    struct hlist_node node;
    size_t size;
    char data[];
};

void intern_init(struct intern *ctx)
{
    arena_init(&ctx->arena);
    hash_init(ctx->strings);
}

void intern_dispose(struct intern *ctx)
{
    arena_dispose(&ctx->arena);
}

const char *intern_sv(struct intern *ctx, struct sv s)
{
    u32 hash = full_name_hash(nullptr, s.data, s.size);

    struct intern_entry *it;
    hash_for_each_possible (ctx->strings, it, node, hash) {
        if (it->size == s.size && !memcmp(it->data, s.data, s.size))
            return it->data;
    }

    struct intern_entry *new = arena_bump(&ctx->arena, struct_size(new, data, s.size + 1));
    new->size = s.size;
    sv_strcpy(new->data, s);

    hash_add(ctx->strings, &new->node, hash);
    return new->data;
}
