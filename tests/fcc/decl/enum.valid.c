// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

enum A : unsigned { A, B = 3, C } a = A;
enum A : unsigned { A, B = 3, C } b = B;
enum A c = C;

static_assert(A == 0 && B == 3 && C == 4);
static_assert(sizeof(enum A) == sizeof(unsigned));
static_assert(_Generic(&a, enum A *: 1, default: 0));
