// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

void ctzg_too_few_arguments(void)
{
    // CHECK: error: too few arguments to function call, expected 1, have 0
    __builtin_ctzg();
}

void ctzg_too_many_arguments(unsigned value)
{
    // CHECK: error: too many arguments to function call, expected at most 2, have 3
    __builtin_ctzg(value, 32, 64);
}

void ctzg_invalid_first_argument(int value)
{
    // CHECK: error: 1st argument must be a scalar unsigned integer type (was 'int')
    __builtin_ctzg(value);
}

void ctzg_invalid_second_argument(unsigned value)
{
    // CHECK: error: 2nd argument must be a scalar 'int' type (was 'long')
    __builtin_ctzg(value, 32L);
}
