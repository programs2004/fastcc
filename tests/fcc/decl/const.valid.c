// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

const int *p;

struct S { int m; };
typedef int A[2][3];
const A a = {{1, 2, 3}, {4, 5, 6}};

void g(void)
{
    const struct S cs = {1};
    struct S ncs = {0};
    const int *mp = &cs.m;
    const int *ap = a[0];
    ncs = cs;
    static_assert(_Generic(&cs.m, const int *: 1, default: 0));
}

static_assert(_Generic(p, const int *: 1, default: 0));
static_assert(_Generic(&a[0][0], const int *: 1, default: 0));
static_assert(sizeof(a) == 6 * sizeof(int));
