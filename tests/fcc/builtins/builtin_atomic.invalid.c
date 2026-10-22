// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

void atomic_too_few_arguments(int *ptr)
{
    // CHECK: error: too few arguments to function call, expected 2, have 1
    __atomic_load_n(ptr);
}

void atomic_too_many_arguments(int *ptr)
{
    // CHECK: error: too many arguments to function call, expected 2, have 3
    __atomic_load_n(ptr, 0, 0);
}

void atomic_too_few_store_arguments(int *ptr, int value)
{
    // CHECK: error: too few arguments to function call, expected 3, have 2
    __atomic_store_n(ptr, value);
}

void atomic_invalid_scalar_address(int value)
{
    // CHECK: error: address argument to atomic builtin must be a pointer ('int' invalid)
    __atomic_load_n(value, 0);
}

struct AtomicIncomplete;

void atomic_incomplete_address(struct AtomicIncomplete *ptr)
{
    // CHECK: error: incomplete type 'struct AtomicIncomplete' where a complete type is required
    __atomic_load_n(ptr, 0);
}

void atomic_function_address(void (*ptr)(void))
{
    // CHECK: error: address argument to atomic builtin must be a pointer to a non-zero-sized object ('void (*)(void)' invalid)
    __atomic_load_n(ptr, 0);
}

void atomic_invalid_address(_Complex int *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to integer, pointer or supported floating point type ('_Complex int *' invalid)
    __atomic_load_n(ptr, 0);
}

void atomic_invalid_store_address(_Complex int *ptr, _Complex int value)
{
    // CHECK: error: address argument to atomic operation must be a pointer to integer, pointer or supported floating point type ('_Complex int *' invalid)
    __atomic_store_n(ptr, value, 0);
}

void atomic_const_complex_store(const _Complex double *ptr, _Complex double value)
{
    // CHECK: error: address argument to atomic operation must be a pointer to non-const type ('const _Complex double *' invalid)
    __atomic_store_n(ptr, value, 0);
}

struct AtomicOrder {
    int value;
};

void atomic_invalid_order_type(int *ptr, struct AtomicOrder order)
{
    // CHECK: error: passing 'struct AtomicOrder' to parameter of incompatible type 'int'
    __atomic_load_n(ptr, order);
}

void atomic_invalid_value(int *ptr, void *value)
{
    // CHECK: error: incompatible pointer to integer conversion passing 'void *' to parameter of type 'int'
    __atomic_store_n(ptr, value, 0);
}

void atomic_invalid_pointer_value(int **ptr, int value)
{
    // CHECK: error: incompatible integer to pointer conversion passing 'int' to parameter of type 'int *'
    __atomic_store_n(ptr, value, 0);
}

void atomic_invalid_load_order(int *ptr)
{
    // CHECK: warning: memory order argument to atomic operation is invalid
    __atomic_load_n(ptr, 3);
}

void atomic_invalid_store_order(int *ptr, int value)
{
    // CHECK: warning: memory order argument to atomic operation is invalid
    __atomic_store_n(ptr, value, 2);
}
