// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

void scoped_atomic_too_few_arguments(int *ptr)
{
    // CHECK: error: too few arguments to function call, expected 3, have 2
    __scoped_atomic_load_n(ptr, __ATOMIC_SEQ_CST);
}

void scoped_atomic_too_many_arguments(int *ptr)
{
    // CHECK: error: too many arguments to function call, expected 3, have 4
    __scoped_atomic_load_n(ptr, __ATOMIC_SEQ_CST, __MEMORY_SCOPE_SYSTEM, 0);
}

void scoped_atomic_exchange_too_few_arguments(int *ptr)
{
    // CHECK: error: too few arguments to function call, expected 5, have 4
    __scoped_atomic_exchange(ptr, ptr, ptr, __ATOMIC_SEQ_CST);
}

void scoped_atomic_compare_exchange_too_few_arguments(int *ptr)
{
    // CHECK: error: too few arguments to function call, expected 7, have 6
    __scoped_atomic_compare_exchange_n(ptr, ptr, 1, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

void scoped_atomic_fetch_too_many_arguments(int *ptr)
{
    // CHECK: error: too many arguments to function call, expected 4, have 5
    __scoped_atomic_fetch_add(ptr, 1, __ATOMIC_SEQ_CST, __MEMORY_SCOPE_SYSTEM, 0);
}

void scoped_atomic_const_store_address(const int *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to non-const type ('const int *' invalid)
    __scoped_atomic_store_n(ptr, 1, __ATOMIC_SEQ_CST, __MEMORY_SCOPE_SYSTEM);
}

void scoped_atomic_bitwise_floating_address(float *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to integer ('float *' invalid)
    __scoped_atomic_fetch_and(ptr, 1, __ATOMIC_SEQ_CST, __MEMORY_SCOPE_SYSTEM);
}

void scoped_atomic_wrap_floating_address(float *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to integer ('float *' invalid)
    __scoped_atomic_fetch_udec(ptr, 1, __ATOMIC_SEQ_CST, __MEMORY_SCOPE_SYSTEM);
}

void scoped_atomic_fminimum_integer_address(int *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to floating point type ('int *' invalid)
    __scoped_atomic_fetch_fminimum(ptr, 1, __ATOMIC_SEQ_CST, __MEMORY_SCOPE_SYSTEM);
}

void scoped_atomic_compare_exchange_floating_address(float *ptr, float *expected)
{
    // CHECK: error: address argument to atomic operation must be a pointer to integer or pointer ('float *' invalid)
    __scoped_atomic_compare_exchange_n(ptr, expected, 1.0f, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST,
                                       __MEMORY_SCOPE_SYSTEM);
}

struct AtomicScope {
    int value;
};

void scoped_atomic_invalid_scope_type(int *ptr, struct AtomicScope scope)
{
    // CHECK: error: passing 'struct AtomicScope' to parameter of incompatible type 'int'
    __scoped_atomic_load_n(ptr, __ATOMIC_SEQ_CST, scope);
}

void scoped_atomic_invalid_scope_pointer(int *ptr, void *scope)
{
    // CHECK: error: incompatible pointer to integer conversion passing 'void *' to parameter of type 'int'
    __scoped_atomic_fetch_add(ptr, 1, __ATOMIC_SEQ_CST, scope);
}

void scoped_atomic_invalid_scope_type_order(int *ptr, struct AtomicScope scope)
{
    // CHECK: error: passing 'struct AtomicScope' to parameter of incompatible type 'int'
    __scoped_atomic_load_n(ptr, __ATOMIC_RELEASE, scope);
}

void scoped_atomic_invalid_negative_scope(int *ptr)
{
    // CHECK: error: synchronization scope argument to atomic operation is invalid
    __scoped_atomic_load_n(ptr, __ATOMIC_SEQ_CST, -1);
}

void scoped_atomic_invalid_scope(int *ptr)
{
    // CHECK: error: synchronization scope argument to atomic operation is invalid
    __scoped_atomic_store_n(ptr, 1, __ATOMIC_SEQ_CST, 6);
}

void scoped_atomic_invalid_char_scope(int *ptr)
{
    // CHECK: error: synchronization scope argument to atomic operation is invalid
    __scoped_atomic_exchange_n(ptr, 1, __ATOMIC_SEQ_CST, (char)-1);
}

void scoped_atomic_invalid_fetch_scope(int *ptr)
{
    // CHECK: error: synchronization scope argument to atomic operation is invalid
    __scoped_atomic_fetch_or(ptr, 1, __ATOMIC_SEQ_CST, 100);
}

void scoped_atomic_invalid_order_and_scope(int *ptr)
{
    // CHECK: warning: memory order argument to atomic operation is invalid
    // CHECK: error: synchronization scope argument to atomic operation is invalid
    __scoped_atomic_load_n(ptr, __ATOMIC_RELEASE, 6);
}

void scoped_atomic_invalid_failure_order_and_scope(int *ptr)
{
    // CHECK: warning: failure memory order argument to atomic operation is invalid
    // CHECK: error: synchronization scope argument to atomic operation is invalid
    __scoped_atomic_compare_exchange(ptr, ptr, ptr, 0, __ATOMIC_SEQ_CST, __ATOMIC_RELEASE, 8);
}

void scoped_atomic_bit_int_scope(_BitInt(32) *ptr)
{
    // CHECK: error: synchronization scope argument to atomic operation is invalid
    // CHECK: error: argument to atomic builtin of type '_BitInt' is not supported
    __scoped_atomic_fetch_add(ptr, 1, __ATOMIC_SEQ_CST, 6);
}
