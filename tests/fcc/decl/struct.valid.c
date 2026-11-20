// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

struct A { int a, b[]; };
struct A a;

struct [[deprecated]] B;
struct [[deprecated]] B { int a, b; };

struct T {
    struct {
        int a;
        int b : 10;
    };
    int c;
    int d : 10;
    int e[];
};

static_assert(sizeof(a) >= sizeof(int));
static_assert(_Generic(a.a, int: 1, default: 0));

void members(struct T *p)
{
    int *anonymous = &p->a;
    int *direct = &p->c;
    int *flexible = p->e;
    p->b = 10;
    p->d = 10;
}
