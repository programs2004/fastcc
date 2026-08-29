// RUN: not %cpp %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

#define F(x) x

// CHECK: warning: embedding a directive within macro arguments has undefined behavior
F(
#define G
)

// CHECK: error: embedding a #embed directive within macro arguments is not supported
F(
#embed
)

// CHECK: error: embedding a #pragma directive within macro arguments is not supported
F(
#pragma
)

// CHECK: error: embedding a #include directive within macro arguments is not supported
F(
#include
)

// CHECK: error: embedding a #include_next directive within macro arguments is not supported
F(
#include_next
)
