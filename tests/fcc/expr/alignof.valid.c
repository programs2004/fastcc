// RUN: %cc -fsyntax-only %s

int a = alignof(int);

static_assert(alignof(int) > 0);
static_assert(alignof(int[3]) == alignof(int));
