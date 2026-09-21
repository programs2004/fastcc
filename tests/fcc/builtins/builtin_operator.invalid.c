// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

void operator_new_no_argument(void)
{
    // CHECK: error: '__builtin_operator_new' is only available in C++
    __builtin_operator_new();
}

void operator_new_call(void)
{
    // CHECK: error: '__builtin_operator_new' is only available in C++
    __builtin_operator_new(4);
}

void operator_delete_no_argument(void)
{
    // CHECK: error: '__builtin_operator_delete' is only available in C++
    __builtin_operator_delete();
}

void operator_delete_call(void *ptr)
{
    // CHECK: error: '__builtin_operator_delete' is only available in C++
    __builtin_operator_delete(ptr);
}
