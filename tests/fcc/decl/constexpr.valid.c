// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

constexpr int a = 10;

constexpr float b = 12.3f;

constexpr int c[3] = {1, 2, 3};

struct S { int a, b, c; };

constexpr struct S s = {1, 2, 3};

union U { int a; float b; };

constexpr union U u = {a};

static_assert(a == 10);
static_assert(b == 12.3f);
static_assert(s.a == 1);
static_assert(s.b == 2);
static_assert(s.c == 3);
static_assert(u.a == 10);
static_assert(_Generic(&a, const int *: 1, default: 0));
static_assert(sizeof(c) == 3 * sizeof(int));

int array[8];

static_assert(&array[5] - 1u == &array[4]);
static_assert(&array[5] + 1u == &array[6]);
static_assert(1u + &array[5] == &array[6]);
