// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: expected expression
int a = alignof;

// CHECK: error: expected expression
int b = alignof(;

// CHECK: error: expected ')'
int c = alignof(int;

// CHECK: warning: 'alignof' applied to an expression is a GNU extension
int d = alignof(0);

// CHECK: warning: 'alignof' applied to an expression is a GNU extension
int k = alignof d;

// CHECK: warning: invalid application of 'alignof' to a void type
int e = alignof(void);

// CHECK: warning: invalid application of 'alignof' to a function type
int f = alignof(int());

// CHECK: warning: 'alignof' on an incomplete array type is a C2y extension
int g = alignof(int[]);

// CHECK: error: invalid application of 'alignof' to an incomplete type 'struct T'
int h = alignof(struct T);

// CHECK: error: invalid application of 'alignof' to bit-field
struct { int a : 1; } i;
int j = alignof(i.a);
