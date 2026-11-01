// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

int a = 10;

// CHECK: error: constexpr variable 'b' must be initialized by a constant expression
constexpr int b = a;

// CHECK: warning: initializing 'int *const' with an expression of type 'const int *' discards qualifiers
// CHECK: error: constexpr pointer initializer is not null
constexpr int *c = &b;

// CHECK: error: variable length array declaration not allowed at file scope
int arr[b];

// CHECK: error: expression is not an integer constant expression
enum { A = b };

// CHECK: error: static assertion expression is not an integral constant expression
static_assert(b);

// CHECK: error: constexpr variable 'quotient' must be initialized by a constant expression
constexpr int quotient = 1 / 0;

// CHECK: error: constexpr variable 'modulo' must be initialized by a constant expression
constexpr int modulo = 1 % 0;

// CHECK: error: expression is not an integer constant expression
enum { C = 1 / 0 };

// CHECK: error: static assertion expression is not an integral constant expression
static_assert(1 % 0);
