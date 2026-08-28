// RUN: %cpp %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: warning: __VA_OPT__ can only appear in the expansion of a variadic macro
#define A() __VA_OPT__(x)
A()
// CHECK: __VA_OPT__(x)

// CHECK: warning: __VA_OPT__ can only appear in the expansion of a variadic macro
#define B() prefix __VA_OPT__(x) suffix
B()
// CHECK: prefix __VA_OPT__(x) suffix
