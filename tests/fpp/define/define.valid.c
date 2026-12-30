// RUN: %cpp %s | FileCheck %s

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

#define F(a, rest...) a: rest

// CHECK: a: b, c
F(a, b, c)

#define G(all...) all

// CHECK: a, b
G(a, b)

#define H+1

// CHECK: +1
H
