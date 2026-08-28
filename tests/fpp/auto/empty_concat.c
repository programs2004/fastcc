// RUN: %cpp %s | FileCheck %s

#define EMPTY(a, b) a ## b
#define SUFFIX(a, b) a ## b ## suffix
#define THREE(a, b, c) a ## b ## c
#define DUPLICATE(a) a ## a

EMPTY(,) marker_empty
// CHECK: marker_empty

SUFFIX(,) marker_suffix
// CHECK: suffix marker_suffix

THREE(,,) marker_three
// CHECK: marker_three

DUPLICATE() marker_duplicate
// CHECK: marker_duplicate
