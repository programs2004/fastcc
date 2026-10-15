// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: constexpr variable 'division_by_zero' must be initialized by a constant expression
constexpr _Complex int division_by_zero = (_Complex int){1, 2} / (_Complex int){0, 0};
