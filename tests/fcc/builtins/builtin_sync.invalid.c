// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

void sync_no_arguments(void)
{
    // CHECK: error: too few arguments to function call, expected at least 1, have 0
    __sync_fetch_and_add();
}

void sync_lock_release_no_arguments(void)
{
    // CHECK: error: too few arguments to function call, expected at least 1, have 0
    __sync_lock_release();
}

void sync_too_few_arguments(int *ptr)
{
    // CHECK: error: too few arguments to function call, expected at least 2, have 1
    __sync_fetch_and_add(ptr);
}

void sync_sized_too_few_arguments(int *ptr)
{
    // CHECK: error: too few arguments to function call, expected at least 2, have 1
    __sync_fetch_and_add_4(ptr);
}

void sync_compare_and_swap_too_few_arguments(int *ptr)
{
    // CHECK: error: too few arguments to function call, expected at least 3, have 2
    __sync_val_compare_and_swap(ptr, 1);
    // CHECK: error: too few arguments to function call, expected at least 3, have 2
    __sync_bool_compare_and_swap(ptr, 1);
}

void sync_nand_too_few_arguments(int *ptr)
{
    // CHECK: error: too few arguments to function call, expected at least 2, have 1
    __sync_fetch_and_nand(ptr);
}

void sync_invalid_scalar_address(int value)
{
    // CHECK: error: address argument to atomic builtin must be a pointer ('int' invalid)
    __sync_fetch_and_add(value, 1);
}

void sync_invalid_floating_address(float *ptr)
{
    // CHECK: error: address argument to atomic builtin must be a pointer to integer or pointer ('float *' invalid)
    __sync_fetch_and_add(ptr, 1);
}

struct SyncRecord {
    int value;
};

void sync_invalid_record_address(struct SyncRecord *ptr)
{
    // CHECK: error: address argument to atomic builtin must be a pointer to integer or pointer ('struct SyncRecord *' invalid)
    __sync_lock_release(ptr);
}

void sync_invalid_void_address(void *ptr)
{
    // CHECK: error: address argument to atomic builtin must be a pointer to integer or pointer ('void *' invalid)
    __sync_fetch_and_add(ptr, 1);
}

void sync_invalid_atomic_address(_Atomic int *ptr)
{
    // CHECK: error: address argument to atomic builtin must be a pointer to integer or pointer ('_Atomic(int) *' invalid)
    __sync_fetch_and_add(ptr, 1);
}

void sync_invalid_sized_address(float *ptr)
{
    // CHECK: error: address argument to atomic builtin must be a pointer to integer or pointer ('float *' invalid)
    __sync_fetch_and_add_4(ptr, 1);
}

void sync_invalid_const_address(const int *ptr)
{
    // CHECK: error: address argument to atomic builtin cannot be const-qualified ('const int *' invalid)
    __sync_fetch_and_add(ptr, 1);
}

void sync_invalid_bit_int_size(_BitInt(63) *ptr)
{
    // CHECK: error: atomic memory operand must have a power-of-two size
    __sync_fetch_and_add(ptr, 1);
}

void sync_invalid_pointer_value(int **ptr)
{
    // CHECK: error: passing 'double' to parameter of incompatible type 'int *'
    __sync_fetch_and_add(ptr, 1.0);
}

void sync_invalid_record_value(int *ptr, struct SyncRecord value)
{
    // CHECK: error: passing 'struct SyncRecord' to parameter of incompatible type 'int'
    __sync_val_compare_and_swap(ptr, 0, value);
}

void sync_nand_semantics_change(int *ptr)
{
    // CHECK: warning: the semantics of this intrinsic changed with GCC version 4.4 - the newer semantics are provided here
    __sync_fetch_and_nand(ptr, 1);
    // CHECK: warning: the semantics of this intrinsic changed with GCC version 4.4 - the newer semantics are provided here
    __sync_nand_and_fetch_4(ptr, 1);
}

void sync_nand_invalid_value(int *ptr, struct SyncRecord value)
{
    // CHECK: warning: the semantics of this intrinsic changed with GCC version 4.4 - the newer semantics are provided here
    // CHECK: error: passing 'struct SyncRecord' to parameter of incompatible type 'int'
    __sync_fetch_and_nand(ptr, value);
}
