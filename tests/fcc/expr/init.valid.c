// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

int x = {10};

int g[3] = {[1] = 1, 2};

struct A {
    int a, b;
};

struct B {
    struct A a;
    int b;
};

struct B a = {.a.a = 1, 2};

struct B b = {.a.b = 1, 2};

struct C {
    int a;
    int b[3];
};

struct C c = {10, 20, 30, 40};

union D {
    int a;
    int b[3];
};

union D d = {.b[1] = 10};

struct tmp {
    struct {
        int x;
    };
    int a;
    struct {
        int a, b;
    } b[10];
    int c;
};

struct tmp t = {.c = 10, .x = 20, .a = 30, .b[9] = {.a = 10, .b = 20}};

static_assert(sizeof(g) == 3 * sizeof(int));
static_assert(sizeof(c.b) == 3 * sizeof(int));
static_assert(sizeof(t.b) == 10 * sizeof(t.b[0]));

static_assert(_Generic(&x, int *: 1, default: 0));
static_assert(_Generic(&a, struct B *: 1, default: 0));
static_assert(_Generic(&b, struct B *: 1, default: 0));
static_assert(_Generic(&d, union D *: 1, default: 0));
