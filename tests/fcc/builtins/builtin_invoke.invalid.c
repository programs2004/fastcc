// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

static int add(int value)
{
    return value + 1;
}

void invoke_too_few(void)
{
    // CHECK: error: too few arguments to function call, expected at least 1, have 0
    __builtin_invoke();
}

void invoke_non_callable(void)
{
    // CHECK: error: called object type 'int' is not a function or function pointer
    __builtin_invoke(1, 2);
}

void invoke_missing_argument(void)
{
    // CHECK: error: too few arguments to function call, expected 1, have 0
    __builtin_invoke(add);
}

void invoke_too_many_arguments(void)
{
    // CHECK: error: too many arguments to function call, expected 1, have 2
    __builtin_invoke(add, 1, 2);
}
