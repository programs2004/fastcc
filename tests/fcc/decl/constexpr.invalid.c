// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

int a = 10;

// CHECK: error: constexpr variable 'b' must be initialized by a constant expression
constexpr int b = a;

// CHECK: warning: initializing 'int *const' with an expression of type 'const int *' discards qualifiers
// CHECK: error: constexpr pointer initializer is not null
constexpr int *c = &b;

// CHECK: error: variable length arrays are not supported for the current target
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

// CHECK: error: static assertion expression is not an integral constant expression
static_assert(a);

int runtime_value(void);

// CHECK: error: constexpr variable 'array' must be initialized by a constant expression
constexpr int array[] = {1, runtime_value()};

// CHECK: error: constexpr variable 'nested_array' must be initialized by a constant expression
constexpr int nested_array[2][2] = {{1, 2}, {3, runtime_value()}};

// CHECK: error: constexpr variable 'float_division' must be initialized by a constant expression
constexpr float float_division = 1.0f / 0.0f;

// CHECK: error: constexpr variable 'double_division' must be initialized by a constant expression
constexpr double double_division = 0.0 / -0.0;
