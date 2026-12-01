#ifndef INTERN_H
#define INTERN_H

#include "arena.h"
#include "sv.h"

#include "linux/hashtable.h"

struct intern {
    struct arena arena;
    DECLARE_HASHTABLE(strings, 14);
};

void intern_init(struct intern *ctx);

void intern_dispose(struct intern *ctx);

const char *intern_sv(struct intern *ctx, struct sv s);

#endif
