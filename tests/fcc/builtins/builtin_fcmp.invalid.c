// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

void typecheck_call_too_few_args(void)
{
    // CHECK: error: too few arguments to function call, expected 2, have 1
    __builtin_isgreater(1.0);
}

void typecheck_call_too_many_args(void)
{
    // CHECK: error: too many arguments to function call, expected 2, have 3
    __builtin_isgreater(1.0, 2.0, 3.0);
}

void typecheck_call_invalid_ordered_compare(void)
{
    // CHECK: error: ordered compare requires two args of floating point type ('int' and 'int')
    __builtin_isgreater(1, 2);
}
