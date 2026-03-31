// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: restrict requires a pointer or reference ('int' is invalid)
restrict int a;

// CHECK: error: type qualifier used in array declarator outside of function prototype
int b[restrict];

// CHECK: error: restrict requires a pointer or reference ('int' is invalid)
restrict int c(void);

// CHECK: error: restrict requires a pointer or reference ('int' is invalid)
void d(restrict int);
