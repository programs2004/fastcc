// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: too few arguments to function call, expected 2, have 1
void assume_aligned_too_few(void *ptr)
{
    __builtin_assume_aligned(ptr);
}

// CHECK: error: too many arguments to function call, expected at most 3, have 4
void assume_aligned_too_many(void *ptr)
{
    __builtin_assume_aligned(ptr, 16, 0, 0);
}

// CHECK: error: non-pointer argument to '__builtin_assume_aligned' is not allowed
void assume_aligned_non_pointer(void)
{
    __builtin_assume_aligned(0, 16);
}

// CHECK: error: argument to '__builtin_assume_aligned' must be a constant integer
void assume_aligned_non_constant(void *ptr, long alignment)
{
    __builtin_assume_aligned(ptr, alignment);
}

// CHECK: error: requested alignment is not a power of 2
void assume_aligned_non_power_of_two(void *ptr)
{
    __builtin_assume_aligned(ptr, 3);
}

// CHECK: error: incompatible pointer to integer conversion passing 'void *' to parameter of type 'unsigned long'
void assume_aligned_invalid_offset(void *ptr)
{
    __builtin_assume_aligned(ptr, 16, (void *)1);
}

// CHECK: error: passing 'void' to parameter of incompatible type 'unsigned long'
void assume_aligned_invalid_void(void *ptr)
{
    __builtin_assume_aligned(ptr, 16, (void)1);
}

// CHECK: error: too few arguments to function call, expected 2, have 1
void assume_separate_storage_too_few(void *ptr)
{
    __builtin_assume_separate_storage(ptr);
}

// CHECK: error: too many arguments to function call, expected 2, have 3
void assume_separate_storage_too_many(void *lhs, void *rhs)
{
    __builtin_assume_separate_storage(lhs, rhs, rhs);
}

// CHECK: error: incompatible integer to pointer conversion passing 'int' to parameter of type 'const volatile void *'
void assume_separate_storage_non_pointer(int lhs, void *rhs)
{
    __builtin_assume_separate_storage(lhs, rhs);
}

// CHECK: error: passing 'void' to parameter of incompatible type 'const volatile void *'
void assume_separate_storage_void(void *ptr)
{
    __builtin_assume_separate_storage((void)1, ptr);
}
