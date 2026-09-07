// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

struct T {
    int a;
    int b : 1;
};

// CHECK: error: expected '(' after '__builtin_offsetof'
int g1 = __builtin_offsetof;

// CHECK: error: expected ','
int g2 = __builtin_offsetof(struct T);

// CHECK: error: expected identifier
int g3 = __builtin_offsetof(struct T, );

// CHECK: error: offsetof requires struct, union, or class type, 'int' invalid
int g4 = __builtin_offsetof(int, a);

// CHECK: error: cannot compute offset of bit-field 'b'
int g5 = __builtin_offsetof(struct T, b);

// CHECK: error: no member named 'c' in 'T'
int g6 = __builtin_offsetof(struct T, c);
