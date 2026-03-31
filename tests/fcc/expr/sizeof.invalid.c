// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: expected expression
int a = sizeof;

// CHECK: error: expected expression
int b = sizeof(;

// CHECK: error: expected ')'
int c = sizeof(int;

// CHECK: warning: invalid application of 'sizeof' to a void type
int d = sizeof(void);

// CHECK: warning: invalid application of 'sizeof' to a function type
int e = sizeof(int());

// CHECK: error: invalid application of 'sizeof' to an incomplete type 'int[]'
int f = sizeof(int[]);

// CHECK: error: invalid application of 'sizeof' to an incomplete type 'struct T'
int g = sizeof(struct T);

// CHECK: error: invalid application of 'sizeof' to bit-field
struct { int a : 1; } h;
int i = sizeof h.a;
