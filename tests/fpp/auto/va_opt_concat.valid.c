// RUN: %cpp %s | FileCheck %s

#define PASTE(...) __VA_OPT__(a ## b)
PASTE(x)
// CHECK: ab

#define NESTED(...) __VA_OPT__((a ## b))
NESTED(x)
// CHECK: (ab)
