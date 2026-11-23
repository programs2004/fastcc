// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

void c11_atomic_init_too_few_arguments(_Atomic int *ptr)
{
    // CHECK: error: too few arguments to function call, expected 2, have 1
    __c11_atomic_init(ptr);
}

void c11_atomic_load_too_many_arguments(_Atomic int *ptr)
{
    // CHECK: error: too many arguments to function call, expected 2, have 3
    __c11_atomic_load(ptr, 0, 0);
}

void c11_atomic_compare_exchange_too_many_arguments(_Atomic int *ptr, int *expected)
{
    // CHECK: error: too many arguments to function call, expected 5, have 6
    __c11_atomic_compare_exchange_strong(ptr, expected, 1, 0, 0, 0);
}

void c11_atomic_fetch_too_few_arguments(_Atomic int *ptr)
{
    // CHECK: error: too few arguments to function call, expected 3, have 2
    __c11_atomic_fetch_add(ptr, 1);
}

void c11_atomic_invalid_scalar_address(_Atomic int value)
{
    // CHECK: error: address argument to atomic builtin must be a pointer ('int' invalid)
    __c11_atomic_load(value, 0);
}

void c11_atomic_non_atomic_address(int *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to _Atomic type ('int *' invalid)
    __c11_atomic_load(ptr, 0);
}

void c11_atomic_function_address(void)
{
    // CHECK: error: address argument to atomic operation must be a pointer to _Atomic type ('void (*)(void)' invalid)
    __c11_atomic_load(c11_atomic_function_address, 0);
}

void c11_atomic_const_init_address(const _Atomic int *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to non-const _Atomic type ('const _Atomic(int) *' invalid)
    __c11_atomic_init(ptr, 1);
}

void c11_atomic_const_store_address(const _Atomic int *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to non-const _Atomic type ('const _Atomic(int) *' invalid)
    __c11_atomic_store(ptr, 1, 0);
}

typedef const _Atomic int C11ConstAtomic;

void c11_atomic_const_typedef_address(C11ConstAtomic *ptr, int *expected)
{
    // CHECK: error: address argument to atomic operation must be a pointer to non-const _Atomic type ('C11ConstAtomic *' invalid)
    __c11_atomic_compare_exchange_weak(ptr, expected, 1, 0, 0);
}

void c11_atomic_const_fetch_address(const _Atomic int *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to non-const _Atomic type ('const _Atomic(int) *' invalid)
    __c11_atomic_fetch_or(ptr, 1, 0);
}

struct C11Record {
    int value;
};

void c11_atomic_record_fetch_address(_Atomic struct C11Record *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to atomic integer, pointer or supported floating point type ('_Atomic(struct C11Record) *' invalid)
    __c11_atomic_fetch_add(ptr, 1, 0);
}

void c11_atomic_bitwise_floating_address(_Atomic float *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to atomic integer ('_Atomic(float) *' invalid)
    __c11_atomic_fetch_and(ptr, 1, 0);
}

void c11_atomic_bitwise_pointer_address(_Atomic(int *) *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to atomic integer ('_Atomic(int *) *' invalid)
    __c11_atomic_fetch_xor(ptr, 1, 0);
}

void c11_atomic_min_max_pointer_address(_Atomic(int *) *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to atomic integer or supported floating point type ('_Atomic(int *) *' invalid)
    __c11_atomic_fetch_max(ptr, 1, 0);
}

void c11_atomic_void_pointer_fetch(_Atomic(void *) *ptr)
{
    // CHECK: error: incomplete type 'void' where a complete type is required
    __c11_atomic_fetch_add(ptr, 1, 0);
}

struct C11Incomplete;

void c11_atomic_incomplete_pointer_fetch(_Atomic(struct C11Incomplete *) *ptr)
{
    // CHECK: error: incomplete type 'struct C11Incomplete' where a complete type is required
    __c11_atomic_fetch_sub(ptr, 1, 0);
}

void c11_atomic_invalid_init_value(_Atomic int *ptr, int *value)
{
    // CHECK: error: incompatible pointer to integer conversion passing 'int *' to parameter of type 'int'
    __c11_atomic_init(ptr, value);
}

void c11_atomic_invalid_store_value(_Atomic struct C11Record *ptr)
{
    // CHECK: error: passing 'int' to parameter of incompatible type 'struct C11Record'
    __c11_atomic_store(ptr, 1, 0);
}

void c11_atomic_invalid_expected(_Atomic int *ptr, int expected)
{
    // CHECK: error: incompatible integer to pointer conversion passing 'int' to parameter of type 'int *'
    __c11_atomic_compare_exchange_strong(ptr, expected, 1, 0, 0);
}

void c11_atomic_const_expected(_Atomic int *ptr, const int *expected)
{
    // CHECK: warning: passing 'const int *' to parameter of type 'int *' discards qualifiers
    __c11_atomic_compare_exchange_strong(ptr, expected, 1, 0, 0);
}

void c11_atomic_invalid_order_type(_Atomic int *ptr, struct C11Record order)
{
    // CHECK: error: passing 'struct C11Record' to parameter of incompatible type 'int'
    __c11_atomic_exchange(ptr, 1, order);
}

void c11_atomic_invalid_load_order(_Atomic int *ptr)
{
    // CHECK: warning: memory order argument to atomic operation is invalid
    __c11_atomic_load(ptr, __ATOMIC_RELEASE);
    // CHECK: warning: memory order argument to atomic operation is invalid
    __c11_atomic_load(ptr, __ATOMIC_ACQ_REL);
}

void c11_atomic_invalid_store_order(_Atomic int *ptr)
{
    // CHECK: warning: memory order argument to atomic operation is invalid
    __c11_atomic_store(ptr, 1, __ATOMIC_CONSUME);
    // CHECK: warning: memory order argument to atomic operation is invalid
    __c11_atomic_store(ptr, 1, __ATOMIC_ACQUIRE);
    // CHECK: warning: memory order argument to atomic operation is invalid
    __c11_atomic_store(ptr, 1, __ATOMIC_ACQ_REL);
}

void c11_atomic_out_of_range_order(_Atomic int *ptr)
{
    // CHECK: warning: memory order argument to atomic operation is invalid
    __c11_atomic_fetch_add(ptr, 1, 6);
    // CHECK: warning: memory order argument to atomic operation is invalid
    __c11_atomic_exchange(ptr, 1, -1);
}

void c11_atomic_invalid_compare_exchange_order(_Atomic int *ptr, int *expected)
{
    // CHECK: warning: success memory order argument to atomic operation is invalid
    // CHECK: warning: failure memory order argument to atomic operation is invalid
    __c11_atomic_compare_exchange_strong(ptr, expected, 1, 7, __ATOMIC_RELEASE);
    // CHECK: warning: failure memory order argument to atomic operation is invalid
    __c11_atomic_compare_exchange_weak(ptr, expected, 1, __ATOMIC_SEQ_CST, __ATOMIC_ACQ_REL);
}
