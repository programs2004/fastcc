// RUN: not %cpp %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: '##' cannot appear at end of __VA_OPT__ argument
#define END(...) __VA_OPT__(a ##)
END(x)

// CHECK: error: '##' cannot appear at start of __VA_OPT__ argument
#define START(...) __VA_OPT__(## a)
START(x)

// CHECK: error: '##' cannot appear at start of __VA_OPT__ argument
#define EMPTY(...) __VA_OPT__(##)
EMPTY(x)
