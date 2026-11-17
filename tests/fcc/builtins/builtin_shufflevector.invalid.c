// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

typedef int int4 __attribute__((vector_size(16)));
typedef int int2 __attribute__((vector_size(8)));
typedef float float4 __attribute__((vector_size(16)));
typedef int ext_int4 __attribute__((ext_vector_type(4)));
typedef bool ext_bool4 __attribute__((ext_vector_type(4)));

void shufflevector_too_few_arguments(void)
{
    // CHECK: error: too few arguments to function call, expected at least 2, have 0
    __builtin_shufflevector();
}

void shufflevector_one_argument(int4 value)
{
    // CHECK: error: too few arguments to function call, expected at least 2, have 1
    __builtin_shufflevector(value);
}

void shufflevector_invalid_first_argument(int4 vector, int value)
{
    // CHECK: error: first two arguments to '__builtin_shufflevector' must be vectors
    __builtin_shufflevector(value, vector, 0);
}

void shufflevector_invalid_second_argument(int4 vector, int value)
{
    // CHECK: error: first two arguments to '__builtin_shufflevector' must be vectors
    __builtin_shufflevector(vector, value, 0);
}

void shufflevector_mismatched_lanes(int4 lhs, int2 rhs)
{
    // CHECK: error: first two arguments to '__builtin_shufflevector' must have the same type
    __builtin_shufflevector(lhs, rhs, 0);
}

void shufflevector_mismatched_elements(int4 lhs, float4 rhs)
{
    // CHECK: error: first two arguments to '__builtin_shufflevector' must have the same type
    __builtin_shufflevector(lhs, rhs, 0);
}

void shufflevector_mismatched_vector_kinds(int4 lhs, ext_int4 rhs)
{
    // CHECK: error: first two arguments to '__builtin_shufflevector' must have the same type
    __builtin_shufflevector(lhs, rhs, 0);
}

void shufflevector_floating_mask(float4 value)
{
    // CHECK: error: first two arguments to '__builtin_shufflevector' must have the same type
    __builtin_shufflevector(value, value);
}

void shufflevector_mismatched_mask_lanes(float4 value, int2 mask)
{
    // CHECK: error: first two arguments to '__builtin_shufflevector' must have the same type
    __builtin_shufflevector(value, mask);
}

void shufflevector_nonconstant_index(int4 value, int index)
{
    // CHECK: error: index for __builtin_shufflevector must be a constant integer
    __builtin_shufflevector(value, value, index);
}

void shufflevector_floating_index(int4 value)
{
    // CHECK: error: index for __builtin_shufflevector must be a constant integer
    __builtin_shufflevector(value, value, 1.0);
}

void shufflevector_index_too_large(int4 value)
{
    // CHECK: error: index for __builtin_shufflevector must be less than the total number of vector elements
    __builtin_shufflevector(value, value, 8);
}

void shufflevector_negative_index(int4 value)
{
    // CHECK: error: index for __builtin_shufflevector must be less than the total number of vector elements
    __builtin_shufflevector(value, value, -2);
}

void shufflevector_unsigned_all_ones_index(int4 value)
{
    // CHECK: error: index for __builtin_shufflevector must be less than the total number of vector elements
    __builtin_shufflevector(value, value, 0xffffffffu);
}
