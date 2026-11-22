// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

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

void atomic_fetch_too_few_arguments(int *ptr)
{
    // CHECK: error: too few arguments to function call, expected 3, have 2
    __atomic_fetch_add(ptr, 1);
}

void atomic_compare_exchange_too_many_arguments(int *ptr)
{
    // CHECK: error: too many arguments to function call, expected 6, have 7
    __atomic_compare_exchange(ptr, ptr, ptr, 0, 0, 0, 0);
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

void atomic_const_store_address(const int *ptr, int *value)
{
    // CHECK: error: address argument to atomic operation must be a pointer to non-const type ('const int *' invalid)
    __atomic_store(ptr, value, 0);
}

void atomic_const_clear_address(const char *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to non-const type ('const char *' invalid)
    __atomic_clear(ptr, 0);
}

void atomic_incomplete_load_address(const void *ptr)
{
    // CHECK: error: incomplete type 'const void' where a complete type is required
    __atomic_load(ptr, ptr, 0);
}

void atomic_bitwise_floating_address(float *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to integer ('float *' invalid)
    __atomic_fetch_and(ptr, 1, 0);
}

void atomic_bitwise_pointer_address(int **ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to integer ('int **' invalid)
    __atomic_nand_fetch(ptr, 1, 0);
}

void atomic_wrap_floating_address(float *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to integer ('float *' invalid)
    __atomic_fetch_uinc(ptr, 1, 0);
}

void atomic_add_complex_address(_Complex int *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to integer, pointer or supported floating point type ('_Complex int *' invalid)
    __atomic_fetch_add(ptr, 1, 0);
}

void atomic_min_pointer_address(int **ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to integer or supported floating point type ('int **' invalid)
    __atomic_min_fetch(ptr, 1, 0);
}

void atomic_fminimum_integer_address(int *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to floating point type ('int *' invalid)
    __atomic_fetch_fminimum(ptr, 1, 0);
}

void atomic_exchange_record_address(struct AtomicOrder *ptr, struct AtomicOrder value)
{
    // CHECK: error: address argument to atomic operation must be a pointer to integer, pointer or supported floating point type ('struct AtomicOrder *' invalid)
    __atomic_exchange_n(ptr, value, 0);
}

void atomic_compare_exchange_floating_address(float *ptr, float *expected)
{
    // CHECK: error: address argument to atomic operation must be a pointer to integer or pointer ('float *' invalid)
    __atomic_compare_exchange_n(ptr, expected, 1.0f, 0, 0, 0);
}

void atomic_bit_int_address(_BitInt(32) *ptr)
{
    // CHECK: error: argument to atomic builtin of type '_BitInt' is not supported
    __atomic_fetch_add(ptr, 1, 0);
}

void atomic_store_by_value(int *ptr)
{
    // CHECK: error: incompatible integer to pointer conversion passing 'int' to parameter of type 'int *'
    __atomic_store(ptr, 1, 0);
}

void atomic_exchange_discards_qualifiers(int *ptr, const int *ret)
{
    // CHECK: warning: passing 'const int *' to parameter of type 'int *' discards qualifiers
    __atomic_exchange(ptr, ptr, ret, 0);
}

void atomic_invalid_negative_order(int *ptr)
{
    // CHECK: warning: memory order argument to atomic operation is invalid
    __atomic_load_n(ptr, -1);
}

void atomic_invalid_arithmetic_order(int *ptr)
{
    // CHECK: warning: memory order argument to atomic operation is invalid
    __atomic_fetch_add(ptr, 1, 6);
}

void atomic_invalid_clear_order(int *ptr)
{
    // CHECK: warning: memory order argument to atomic operation is invalid
    __atomic_clear(ptr, 2);
}

void atomic_invalid_success_order(int *ptr)
{
    // CHECK: warning: success memory order argument to atomic operation is invalid
    __atomic_compare_exchange_n(ptr, ptr, 1, 0, 6, 0);
}

void atomic_invalid_failure_order(int *ptr)
{
    // CHECK: warning: failure memory order argument to atomic operation is invalid
    __atomic_compare_exchange(ptr, ptr, ptr, 0, 5, 4);
}
