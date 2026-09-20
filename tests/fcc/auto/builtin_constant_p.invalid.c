// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: too few arguments to function call, expected 1, have 0
void constant_p_too_few(void)
{
    __builtin_constant_p();
}

// CHECK: error: too many arguments to function call, expected 1, have 2
void constant_p_too_many(void)
{
    __builtin_constant_p(1, 2);
}
