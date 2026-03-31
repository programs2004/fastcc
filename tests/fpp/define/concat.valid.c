// RUN: %cc -E -P %s | FileCheck %s

#define A a ## b
#define B(a) a ## b
#define C(a, b) a ## b

// CHECK: ab
A

// CHECK: ab
B(a)

// CHECK: a
C(a, )

// CHECK: b
C(, b)

// CHECK: ab
C(a, b)
