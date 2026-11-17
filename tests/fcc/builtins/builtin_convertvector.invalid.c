// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

typedef int int4 __attribute__((vector_size(16)));
typedef int int2 __attribute__((vector_size(8)));
typedef float float4 __attribute__((vector_size(16)));
typedef int ext_int4 __attribute__((ext_vector_type(4)));
typedef bool ext_bool4 __attribute__((ext_vector_type(4)));

void convertvector_missing_type(int4 value)
{
    // CHECK: error: expected ','
    __builtin_convertvector(value);
}

void convertvector_too_many_arguments(int4 value)
{
    // CHECK: error: expected ')'
    __builtin_convertvector(value, float4, 1);
}

void convertvector_invalid_source(int value)
{
    // CHECK: error: first argument to __builtin_convertvector must be a vector
    __builtin_convertvector(value, int4);
}

void convertvector_invalid_destination(int4 value)
{
    // CHECK: error: second argument to __builtin_convertvector must be of vector type
    __builtin_convertvector(value, int);
}

void convertvector_mismatched_lanes(int4 value)
{
    // CHECK: error: first two arguments to __builtin_convertvector must have the same number of elements
    __builtin_convertvector(value, int2);
}
