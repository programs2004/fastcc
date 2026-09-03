// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

void popcountg_too_few_arguments(void)
{
    // CHECK: error: too few arguments to function call, expected 1, have 0
    __builtin_popcountg();
}

void popcountg_too_many_arguments(unsigned value)
{
    // CHECK: error: too many arguments to function call, expected 1, have 2
    __builtin_popcountg(value, 1);
}

void popcountg_invalid_first_argument(int value)
{
    // CHECK: error: 1st argument must be a scalar unsigned integer type (was 'int')
    __builtin_popcountg(value);
}
