// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

void typecheck_call_too_few_args(void)
{
    // CHECK: error: too few arguments to function call, expected 1, have 0
    __builtin_signbit();
}

void typecheck_call_too_many_args(void)
{
    // CHECK: error: too many arguments to function call, expected 1, have 2
    __builtin_signbit(1.0, 2.0);
}

void typecheck_call_invalid_signbit(void)
{
    // CHECK: error: floating point classification requires argument of floating point type (passed in 'int')
    __builtin_signbit(1);
}
