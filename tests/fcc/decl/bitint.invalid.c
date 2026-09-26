// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

int x;

// CHECK: error: expected '('
_BitInt 0) g1;

// CHECK: error: expected expression
_BitInt () g2;

// CHECK: error: expected ')'
_BitInt (0 g3;

// CHECK: error: signed _BitInt must have a bit size of at least 2
_BitInt(0) g4;

// CHECK: error: signed _BitInt must have a bit size of at least 2
_BitInt(1) g5;

// CHECK: error: unsigned _BitInt must have a bit size of at least 1
unsigned _BitInt(0) g6;

// CHECK: error: integer constant expression must have integer type, not 'double'
_BitInt(2.0) g7;

// CHECK: error: expression is not an integer constant expression
_BitInt(x) g8;

// CHECK: error: signed _BitInt of bit sizes greater than 128 not supported
_BitInt(-8) g9;

// CHECK: error: signed _BitInt must have a bit size of at least 2
_BitInt((unsigned __int128)1 << 64) g10;
