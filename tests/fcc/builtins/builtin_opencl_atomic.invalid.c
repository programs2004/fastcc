// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

struct OpenCLIncomplete;

struct OpenCLScope {
    int value;
};

void opencl_atomic_too_few_arguments(_Atomic int *ptr)
{
    // CHECK: error: too few arguments to function call, expected 3, have 2
    __opencl_atomic_load(ptr, __ATOMIC_SEQ_CST);
}

void opencl_atomic_too_many_arguments(_Atomic int *ptr)
{
    // CHECK: error: too many arguments to function call, expected 3, have 4
    __opencl_atomic_load(ptr, __ATOMIC_SEQ_CST, 1, 0);
}

void opencl_atomic_init_too_many_arguments(_Atomic int *ptr)
{
    // CHECK: error: too many arguments to function call, expected 2, have 3
    __opencl_atomic_init(ptr, 1, 2);
}

void opencl_atomic_compare_exchange_too_few_arguments(_Atomic int *ptr, int *expected)
{
    // CHECK: error: too few arguments to function call, expected 6, have 5
    __opencl_atomic_compare_exchange_strong(ptr, expected, 1, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

void opencl_atomic_fetch_too_many_arguments(_Atomic int *ptr)
{
    // CHECK: error: too many arguments to function call, expected 4, have 5
    __opencl_atomic_fetch_add(ptr, 1, __ATOMIC_SEQ_CST, 1, 0);
}

void opencl_atomic_non_pointer(int value)
{
    // CHECK: error: address argument to atomic builtin must be a pointer ('int' invalid)
    __opencl_atomic_load(value, __ATOMIC_SEQ_CST, 1);
}

void opencl_atomic_non_atomic(int *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to _Atomic type ('int *' invalid)
    __opencl_atomic_load(ptr, __ATOMIC_SEQ_CST, 1);
}

void opencl_atomic_init_non_atomic(int *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to _Atomic type ('int *' invalid)
    __opencl_atomic_init(ptr, 1);
}

void opencl_atomic_store_const(const _Atomic int *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to non-const _Atomic type ('const _Atomic(int) *' invalid)
    __opencl_atomic_store(ptr, 1, __ATOMIC_SEQ_CST, 1);
}

void opencl_atomic_init_const(const _Atomic int *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to non-const _Atomic type ('const _Atomic(int) *' invalid)
    __opencl_atomic_init(ptr, 1);
}

void opencl_atomic_compare_exchange_const(const _Atomic int *ptr, int *expected)
{
    // CHECK: error: address argument to atomic operation must be a pointer to non-const _Atomic type ('const _Atomic(int) *' invalid)
    __opencl_atomic_compare_exchange_weak(ptr, expected, 1, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST, 1);
}

void opencl_atomic_fetch_and_float(_Atomic float *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to atomic integer ('_Atomic(float) *' invalid)
    __opencl_atomic_fetch_and(ptr, 1, __ATOMIC_SEQ_CST, 1);
}

void opencl_atomic_fetch_min_pointer(_Atomic(int *) *ptr)
{
    // CHECK: error: address argument to atomic operation must be a pointer to atomic integer or supported floating point type ('_Atomic(int *) *' invalid)
    __opencl_atomic_fetch_min(ptr, 0, __ATOMIC_SEQ_CST, 1);
}

void opencl_atomic_fetch_add_incomplete_pointer(_Atomic(struct OpenCLIncomplete *) *ptr)
{
    // CHECK: error: incomplete type 'struct OpenCLIncomplete' where a complete type is required
    __opencl_atomic_fetch_add(ptr, 1, __ATOMIC_SEQ_CST, 1);
}

void opencl_atomic_scope_struct(_Atomic int *ptr, struct OpenCLScope scope)
{
    // CHECK: error: passing 'struct OpenCLScope' to parameter of incompatible type 'int'
    __opencl_atomic_load(ptr, __ATOMIC_SEQ_CST, scope);
}

void opencl_atomic_scope_work_item(_Atomic int *ptr)
{
    // CHECK: error: synchronization scope argument to atomic operation is invalid
    __opencl_atomic_load(ptr, __ATOMIC_SEQ_CST, __OPENCL_MEMORY_SCOPE_WORK_ITEM);
}

void opencl_atomic_scope_too_large(_Atomic int *ptr)
{
    // CHECK: error: synchronization scope argument to atomic operation is invalid
    __opencl_atomic_load(ptr, __ATOMIC_SEQ_CST, 5);
}

void opencl_atomic_scope_negative(_Atomic int *ptr)
{
    // CHECK: error: synchronization scope argument to atomic operation is invalid
    __opencl_atomic_load(ptr, __ATOMIC_SEQ_CST, -1);
}

void opencl_atomic_store_scope(_Atomic int *ptr)
{
    // CHECK: error: synchronization scope argument to atomic operation is invalid
    __opencl_atomic_store(ptr, 1, __ATOMIC_SEQ_CST, 100);
}

void opencl_atomic_load_order_and_scope(_Atomic int *ptr)
{
    // CHECK: warning: memory order argument to atomic operation is invalid
    // CHECK: error: synchronization scope argument to atomic operation is invalid
    __opencl_atomic_load(ptr, __ATOMIC_RELEASE, 0);
}

void opencl_atomic_store_order(_Atomic int *ptr)
{
    // CHECK: warning: memory order argument to atomic operation is invalid
    __opencl_atomic_store(ptr, 1, __ATOMIC_ACQUIRE, 2);
}

void opencl_atomic_compare_exchange_order_and_scope(_Atomic int *ptr, int *expected)
{
    // CHECK: warning: success memory order argument to atomic operation is invalid
    // CHECK: warning: failure memory order argument to atomic operation is invalid
    // CHECK: error: synchronization scope argument to atomic operation is invalid
    __opencl_atomic_compare_exchange_strong(ptr, expected, 1, 6, __ATOMIC_RELEASE, 7);
}

void opencl_atomic_fetch_order_and_scope(_Atomic int *ptr)
{
    // CHECK: warning: memory order argument to atomic operation is invalid
    // CHECK: error: synchronization scope argument to atomic operation is invalid
    __opencl_atomic_fetch_xor(ptr, 1, 9, 8);
}
