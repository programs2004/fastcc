// RUN: %cc -E -P %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: warning: __VA_ARGS__ can only appear in the expansion of a C99 variadic macro
#define A __VA_ARGS__

// CHECK: warning: __VA_ARGS__ can only appear in the expansion of a C99 variadic macro
#define B() __VA_ARGS__
