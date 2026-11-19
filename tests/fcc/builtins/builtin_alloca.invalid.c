// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

#include <stddef.h>

// CHECK: error: too few arguments to function call, expected 2, have 1
void alloca_with_align_too_few(size_t size)
{
    __builtin_alloca_with_align(size);
}

// CHECK: error: too many arguments to function call, expected 2, have 3
void alloca_with_align_too_many(size_t size)
{
    __builtin_alloca_with_align(size, 64, 1);
}

// CHECK: error: argument to '__builtin_alloca_with_align' must be a constant integer
void alloca_with_align_nonconstant(size_t size, size_t alignment)
{
    __builtin_alloca_with_align(size, alignment);
}

// CHECK: error: argument to '__builtin_alloca_with_align_uninitialized' must be a constant integer
void alloca_with_align_uninitialized_floating(size_t size)
{
    __builtin_alloca_with_align_uninitialized(size, 64.0);
}

// CHECK: error: requested alignment is not a power of 2
void alloca_with_align_not_power(size_t size)
{
    __builtin_alloca_with_align(size, 24);
}

// CHECK: error: requested alignment is not a power of 2
void alloca_with_align_zero(size_t size)
{
    __builtin_alloca_with_align(size, 0);
}

// CHECK: error: requested alignment is not a power of 2
void alloca_with_align_negative(size_t size)
{
    __builtin_alloca_with_align(size, -8);
}

// CHECK: error: requested alignment must be 8 or greater
void alloca_with_align_too_small(size_t size)
{
    __builtin_alloca_with_align(size, 4);
}

// CHECK: error: requested alignment must be 2147483647 or smaller
void alloca_with_align_too_large(size_t size)
{
    __builtin_alloca_with_align(size, 1ULL << 31);
}

// CHECK: error: too many arguments to function call, expected 1, have 2
void alloca_uninitialized_too_many(size_t size)
{
    __builtin_alloca_uninitialized(size, 8);
}
