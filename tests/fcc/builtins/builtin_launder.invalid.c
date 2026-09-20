// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

struct Incomplete;

static int function(int value)
{
    return value;
}

void launder_too_few(void)
{
    // CHECK: error: too few arguments to function call, expected 1, have 0
    __builtin_launder();
}

void launder_too_many(int *ptr)
{
    // CHECK: error: too many arguments to function call, expected 1, have 2
    __builtin_launder(ptr, ptr);
}

void launder_non_pointer(void)
{
    // CHECK: error: non-pointer argument to '__builtin_launder' is not allowed
    __builtin_launder(1);
}

void launder_void_pointer(void *ptr)
{
    // CHECK: error: void pointer argument to '__builtin_launder' is not allowed
    __builtin_launder(ptr);
}

void launder_function_pointer(void)
{
    // CHECK: error: function pointer argument to '__builtin_launder' is not allowed
    __builtin_launder(function);
}

void launder_incomplete(struct Incomplete *ptr)
{
    // CHECK: error: incomplete type 'struct Incomplete' where a complete type is required
    __builtin_launder(ptr);
}
