// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

void hip_atomic_too_few_arguments(int *ptr)
{
    // CHECK: error: too few arguments to function call, expected 3, have 2
    __hip_atomic_load(ptr, __ATOMIC_SEQ_CST);
}

void hip_atomic_too_many_arguments(int *ptr)
{
    // CHECK: error: too many arguments to function call, expected 3, have 4
    __hip_atomic_load(ptr, __ATOMIC_SEQ_CST, 1, 0);
}

void hip_atomic_compare_exchange_too_few_arguments(int *ptr)
{
    // CHECK: error: too few arguments to function call, expected 6, have 5
    __hip_atomic_compare_exchange_strong(ptr, ptr, 1, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

void hip_atomic_fetch_too_many_arguments(int *ptr)
{
    // CHECK: error: too many arguments to function call, expected 4, have 5
    __hip_atomic_fetch_add(ptr, 1, __ATOMIC_SEQ_CST, 1, 0);
}

void hip_atomic_non_pointer(int value)
{
    // CHECK: error: address argument to atomic builtin must be a pointer ('int' invalid)
    __hip_atomic_load(value, __ATOMIC_SEQ_CST, 1);
}

void hip_atomic_void_pointer(void *ptr)
{
    // CHECK: error: incomplete type 'void' where a complete type is required
    __hip_atomic_load(ptr, __ATOMIC_SEQ_CST, 1);
}

int hip_atomic_const_load(const int *ptr)
{
    return __hip_atomic_load(ptr, __ATOMIC_SEQ_CST, 1);
}

void hip_atomic_const_store(const int *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to non-const type ('const int *' invalid)
    __hip_atomic_store(ptr, 1, __ATOMIC_SEQ_CST, 1);
}

void hip_atomic_const_compare_exchange(const int *ptr, int *expected)
{
    // CHECK: error: address argument to atomic operation must be a pointer to non-const type ('const int *' invalid)
    __hip_atomic_compare_exchange_weak(ptr, expected, 1, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST, 1);
}

void hip_atomic_bitwise_floating_address(float *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to integer ('float *' invalid)
    __hip_atomic_fetch_and(ptr, 1, __ATOMIC_SEQ_CST, 1);
}

void hip_atomic_min_pointer_address(int **ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to integer or supported floating point type ('int **' invalid)
    __hip_atomic_fetch_min(ptr, 0, __ATOMIC_SEQ_CST, 1);
}

struct AtomicScope {
    int value;
};

void hip_atomic_invalid_scope_type(int *ptr, struct AtomicScope scope)
{
    // CHECK: error: passing 'struct AtomicScope' to parameter of incompatible type 'int'
    __hip_atomic_load(ptr, __ATOMIC_SEQ_CST, scope);
}

void hip_atomic_invalid_value_type(int **ptr, double value)
{
    // CHECK: error: passing 'double' to parameter of incompatible type 'int *'
    __hip_atomic_store(ptr, value, __ATOMIC_SEQ_CST, 1);
}

void hip_atomic_invalid_zero_scope(int *ptr)
{
    // CHECK: error: synchronization scope argument to atomic operation is invalid
    __hip_atomic_load(ptr, __ATOMIC_SEQ_CST, 0);
}

void hip_atomic_invalid_scope(int *ptr)
{
    // CHECK: error: synchronization scope argument to atomic operation is invalid
    __hip_atomic_store(ptr, 1, __ATOMIC_SEQ_CST, 7);
}

void hip_atomic_invalid_negative_scope(int *ptr)
{
    // CHECK: error: synchronization scope argument to atomic operation is invalid
    __hip_atomic_exchange(ptr, 1, __ATOMIC_SEQ_CST, -1);
}

void hip_atomic_invalid_fetch_scope(int *ptr)
{
    // CHECK: error: synchronization scope argument to atomic operation is invalid
    __hip_atomic_fetch_or(ptr, 1, __ATOMIC_SEQ_CST, 100);
}

void hip_atomic_invalid_order_and_scope(int *ptr)
{
    // CHECK: warning: memory order argument to atomic operation is invalid
    // CHECK: error: synchronization scope argument to atomic operation is invalid
    __hip_atomic_load(ptr, __ATOMIC_RELEASE, 0);
}

void hip_atomic_invalid_store_order(int *ptr)
{
    // CHECK: warning: memory order argument to atomic operation is invalid
    __hip_atomic_store(ptr, 1, __ATOMIC_ACQUIRE, 1);
}

void hip_atomic_invalid_failure_order_and_scope(int *ptr, int *expected)
{
    // CHECK: warning: failure memory order argument to atomic operation is invalid
    // CHECK: error: synchronization scope argument to atomic operation is invalid
    __hip_atomic_compare_exchange_strong(ptr, expected, 1, __ATOMIC_SEQ_CST, __ATOMIC_ACQ_REL, 7);
}

void hip_atomic_bit_int_scope(_BitInt(32) *ptr)
{
    // CHECK: error: synchronization scope argument to atomic operation is invalid
    // CHECK: error: argument to atomic builtin of type '_BitInt' is not supported
    __hip_atomic_fetch_add(ptr, 1, __ATOMIC_SEQ_CST, 0);
}

void hip_atomic_bit_int_load(_BitInt(32) *ptr)
{
    // CHECK: error: argument to atomic builtin of type '_BitInt' is not supported
    __hip_atomic_load(ptr, __ATOMIC_SEQ_CST, 1);
}
