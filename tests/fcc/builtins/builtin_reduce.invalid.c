// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

typedef int int4 __attribute__((vector_size(16)));
typedef int int2 __attribute__((vector_size(8)));
typedef float float4 __attribute__((vector_size(16)));
typedef int ext_int4 __attribute__((ext_vector_type(4)));
typedef bool ext_bool4 __attribute__((ext_vector_type(4)));

void reduce_add_too_few_arguments(void)
{
    // CHECK: error: too few arguments to function call, expected 1, have 0
    __builtin_reduce_add();
}

void reduce_max_too_many_arguments(int4 value)
{
    // CHECK: error: too many arguments to function call, expected 1, have 2
    __builtin_reduce_max(value, value);
}

void reduce_maximum_too_few_arguments(void)
{
    // CHECK: error: too few arguments to function call, expected 1, have 0
    __builtin_reduce_maximum();
}

void reduce_in_order_fadd_too_few_arguments(float4 value)
{
    // CHECK: error: too few arguments to function call, expected 2, have 1
    __builtin_reduce_in_order_fadd(value);
}

void reduce_in_order_fadd_too_many_arguments(float4 value)
{
    // CHECK: error: too many arguments to function call, expected 2, have 3
    __builtin_reduce_in_order_fadd(value, 1.0f, 2.0f);
}

void reduce_assoc_fadd_too_many_arguments(float4 value)
{
    // CHECK: error: too many arguments to function call, expected at most 2, have 3
    __builtin_reduce_assoc_fadd(value, 1.0f, 2.0f);
}

void reduce_add_invalid_scalar(int value)
{
    // CHECK: error: 1st argument must be a vector of integer types (was 'int')
    __builtin_reduce_add(value);
}

void reduce_mul_invalid_floating_vector(float4 value)
{
    // CHECK: error: 1st argument must be a vector of integer types (was 'float4')
    __builtin_reduce_mul(value);
}

void reduce_and_invalid_complex(_Complex float value)
{
    // CHECK: error: 1st argument must be a vector of integer types (was '_Complex float')
    __builtin_reduce_and(value);
}

void reduce_or_invalid_scalar(unsigned value)
{
    // CHECK: error: 1st argument must be a vector of integer types (was 'unsigned int')
    __builtin_reduce_or(value);
}

void reduce_xor_invalid_floating_vector(float4 value)
{
    // CHECK: error: 1st argument must be a vector of integer types (was 'float4')
    __builtin_reduce_xor(value);
}

void reduce_max_invalid_scalar(int value)
{
    // CHECK: error: 1st argument must be a vector type (was 'int')
    __builtin_reduce_max(value);
}

void reduce_min_invalid_pointer(int *value)
{
    // CHECK: error: 1st argument must be a vector type (was 'int *')
    __builtin_reduce_min(value);
}

void reduce_maximum_invalid_integer_vector(int4 value)
{
    // CHECK: error: 1st argument must be a vector of floating-point types (was 'int4')
    __builtin_reduce_maximum(value);
}

void reduce_minimum_invalid_bool_vector(ext_bool4 value)
{
    // CHECK: error: 1st argument must be a vector of floating-point types (was 'ext_bool4')
    __builtin_reduce_minimum(value);
}

void reduce_in_order_fadd_invalid_scalar(float value)
{
    // CHECK: error: 1st argument must be a vector of floating-point types (was 'float')
    __builtin_reduce_in_order_fadd(value, 1.0f);
}

void reduce_in_order_fadd_invalid_start(float4 value)
{
    // CHECK: error: 2nd argument must be a scalar floating-point type (was 'int')
    __builtin_reduce_in_order_fadd(value, 1);
}

void reduce_assoc_fadd_invalid_integer_vector(int4 value)
{
    // CHECK: error: 1st argument must be a vector of floating-point types (was 'int4')
    __builtin_reduce_assoc_fadd(value);
}

void reduce_assoc_fadd_invalid_start(float4 value, _Complex float start)
{
    // CHECK: error: 2nd argument must be a scalar floating-point type (was '_Complex float')
    __builtin_reduce_assoc_fadd(value, start);
}
