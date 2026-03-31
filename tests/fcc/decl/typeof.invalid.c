// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: expected '(' after 'typeof'
typeof #;

// CHECK: error: expected expression
typeof(#;

// CHECK: error: expected ')'
typeof(int #;

struct { int a : 1; } g;

// CHECK: error: invalid application of 'typeof' to bit-field
typeof(g.a) a;

// CHECK: error: invalid application of 'typeof_unqual' to bit-field
typeof_unqual(g.a) b;
