// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

void bitreverseg_too_few_arguments(void)
{
    // CHECK: error: too few arguments to function call, expected 1, have 0
    __builtin_bitreverseg();
}

void bitreverseg_too_many_arguments(unsigned value)
{
    // CHECK: error: too many arguments to function call, expected 1, have 2
    __builtin_bitreverseg(value, 1);
}

void bitreverseg_invalid_first_argument(float value)
{
    // CHECK: error: 1st argument must be a scalar integer type (was 'float')
    __builtin_bitreverseg(value);
}
