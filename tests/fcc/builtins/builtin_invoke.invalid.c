// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

static int add(int value)
{
    return value + 1;
}

int variadic(int value, ...);

void invoke_too_few(void)
{
    // CHECK: error: too few arguments to function call, expected at least 1, have 0
    __builtin_invoke();
}

void invoke_pointer_missing_argument(int (*fn)(int))
{
    // CHECK: error: too few arguments to function call, expected 1, have 0
    __builtin_invoke(fn);
}

void invoke_pointer_too_many_arguments(int (*fn)(int))
{
    // CHECK: error: too many arguments to function call, expected 1, have 2
    __builtin_invoke(fn, 1, 2);
}

void invoke_non_callable(void)
{
    // CHECK: error: called object type 'int' is not a function or function pointer
    __builtin_invoke(1, 2);
}
