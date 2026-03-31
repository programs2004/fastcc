// RUN: %cc -E -P %s | FileCheck %s

#define A a

// CHECK: a
A

#define B A b

// CHECK: a b
B

#define C A B C

// CHECK: a a b C 
C

#define D() a

// CHECK: a
D()

#define E(a) a b

// CHECK: a b c b
E(a b c)
