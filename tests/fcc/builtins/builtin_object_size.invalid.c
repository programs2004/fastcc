// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

#include <stddef.h>

// CHECK: error: too few arguments to function call, expected 2, have 1
void dynamic_object_size_too_few(void *ptr)
{
    __builtin_dynamic_object_size(ptr);
}

// CHECK: error: too many arguments to function call, expected 2, have 3
void dynamic_object_size_too_many(void *ptr)
{
    __builtin_dynamic_object_size(ptr, 0, 0);
}

// CHECK: error: argument to '__builtin_dynamic_object_size' must be a constant integer
void dynamic_object_size_nonconstant(void *ptr, int mode)
{
    __builtin_dynamic_object_size(ptr, mode);
}

// CHECK: error: argument value -1 is outside the valid range [0, 3]
void dynamic_object_size_negative(void *ptr)
{
    __builtin_dynamic_object_size(ptr, -1);
}

// CHECK: error: argument value 4 is outside the valid range [0, 3]
void dynamic_object_size_too_large(void *ptr)
{
    __builtin_dynamic_object_size(ptr, 4);
}
