// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

volatile int g;
volatile int *p = &g;

struct S { int m; };

void f(volatile struct S *s)
{
    volatile int *mp = &s->m;
    static_assert(_Generic(&s->m, volatile int *: 1, default: 0));
}

static_assert(_Generic(&g, volatile int *: 1, default: 0));
static_assert(_Generic(p, volatile int *: 1, default: 0));
