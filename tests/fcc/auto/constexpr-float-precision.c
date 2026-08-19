// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty

constexpr float a = 1.0f / 10.0f;
constexpr float b = 1.0f / 3.0f;

static_assert(a != 0.1);
static_assert(b != (1.0 / 3.0));

// CHECK-NOT: error: static assertion failed
