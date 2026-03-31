// RUN: not %cc -E -P %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: warning: __VA_OPT__ can only appear in the expansion of a variadic macro
#define A __VA_OPT__

// CHECK: warning: __VA_OPT__ can only appear in the expansion of a variadic macro
// CHECK: error: missing '(' following __VA_OPT__
#define B() __VA_OPT__

// CHECK: error: missing '(' following __VA_OPT__
#define C(...) __VA_OPT__

// CHECK: error: missing ')' after identifier
#define D(...) __VA_OPT__(x

// CHECK: error: __VA_OPT__ cannot be nested within its own replacement tokens
#define E(...) __VA_OPT__(__VA_OPT__)
