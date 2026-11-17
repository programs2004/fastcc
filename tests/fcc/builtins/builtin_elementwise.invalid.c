// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

void elementwise_abs_too_few_arguments(void)
{
    // CHECK: error: too few arguments to function call, expected 1, have 0
    __builtin_elementwise_abs();
}

void elementwise_abs_too_many_arguments(int value)
{
    // CHECK: error: too many arguments to function call, expected 1, have 2
    __builtin_elementwise_abs(value, value);
}

void elementwise_max_too_few_arguments(int value)
{
    // CHECK: error: too few arguments to function call, expected 2, have 1
    __builtin_elementwise_max(value);
}

void elementwise_max_too_many_arguments(int value)
{
    // CHECK: error: too many arguments to function call, expected 2, have 3
    __builtin_elementwise_max(value, value, value);
}

void elementwise_add_sat_too_few_arguments(int value)
{
    // CHECK: error: too few arguments to function call, expected 2, have 1
    __builtin_elementwise_add_sat(value);
}

void elementwise_sub_sat_too_many_arguments(int value)
{
    // CHECK: error: too many arguments to function call, expected 2, have 3
    __builtin_elementwise_sub_sat(value, value, value);
}

void elementwise_fshl_too_few_arguments(unsigned value)
{
    // CHECK: error: too few arguments to function call, expected 3, have 2
    __builtin_elementwise_fshl(value, value);
}

void elementwise_fshr_too_many_arguments(unsigned value)
{
    // CHECK: error: too many arguments to function call, expected 3, have 4
    __builtin_elementwise_fshr(value, value, value, value);
}

void elementwise_clmul_too_many_arguments(unsigned value)
{
    // CHECK: error: too many arguments to function call, expected 2, have 3
    __builtin_elementwise_clmul(value, value, value);
}

void elementwise_pext_too_few_arguments(unsigned value)
{
    // CHECK: error: too few arguments to function call, expected 2, have 1
    __builtin_elementwise_pext(value);
}

void elementwise_pdep_too_many_arguments(unsigned value)
{
    // CHECK: error: too many arguments to function call, expected 2, have 3
    __builtin_elementwise_pdep(value, value, value);
}

void elementwise_clzg_too_few_arguments(void)
{
    // CHECK: error: too few arguments to function call, expected 1, have 0
    __builtin_elementwise_clzg();
}

void elementwise_clzg_too_many_arguments(unsigned value)
{
    // CHECK: error: too many arguments to function call, expected 2, have 3
    __builtin_elementwise_clzg(value, value, value);
}

void elementwise_fma_too_few_arguments(double value)
{
    // CHECK: error: too few arguments to function call, expected 3, have 2
    __builtin_elementwise_fma(value, value);
}

void elementwise_fma_too_many_arguments(double value)
{
    // CHECK: error: too many arguments to function call, expected 3, have 4
    __builtin_elementwise_fma(value, value, value, value);
}

void elementwise_sin_too_few_arguments(void)
{
    // CHECK: error: too few arguments to function call, expected 1, have 0
    __builtin_elementwise_sin();
}

void elementwise_canonicalize_too_many_arguments(double value)
{
    // CHECK: error: too many arguments to function call, expected 1, have 2
    __builtin_elementwise_canonicalize(value, value);
}

void elementwise_pow_too_few_arguments(double value)
{
    // CHECK: error: too few arguments to function call, expected 2, have 1
    __builtin_elementwise_pow(value);
}

void elementwise_maximum_too_many_arguments(double value)
{
    // CHECK: error: too many arguments to function call, expected 2, have 3
    __builtin_elementwise_maximum(value, value, value);
}

void elementwise_ldexp_too_few_arguments(double value)
{
    // CHECK: error: too few arguments to function call, expected 2, have 1
    __builtin_elementwise_ldexp(value);
}

void elementwise_abs_invalid_first_argument(unsigned value)
{
    // CHECK: error: 1st argument must be a scalar or vector of signed integer or floating-point types (was 'unsigned int')
    __builtin_elementwise_abs(value);
}

void elementwise_bitreverse_invalid_first_argument(double value)
{
    // CHECK: error: 1st argument must be a scalar or vector of integer types (was 'double')
    __builtin_elementwise_bitreverse(value);
}

void elementwise_popcount_invalid_first_argument(float value)
{
    // CHECK: error: 1st argument must be a scalar or vector of integer types (was 'float')
    __builtin_elementwise_popcount(value);
}

void elementwise_ctzg_invalid_first_argument(long double value)
{
    // CHECK: error: 1st argument must be a scalar or vector of integer types (was 'long double')
    __builtin_elementwise_ctzg(value);
}

void elementwise_fma_invalid_first_argument(int value)
{
    // CHECK: error: 1st argument must be a scalar or vector of floating-point types (was 'int')
    __builtin_elementwise_fma(value, value, value);
}

void elementwise_add_sat_invalid_first_argument(double value)
{
    // CHECK: error: 1st argument must be a scalar or vector of integer types (was 'double')
    __builtin_elementwise_add_sat(value, value);
}

void elementwise_fshl_invalid_first_argument(double value)
{
    // CHECK: error: 1st argument must be a scalar or vector of integer types (was 'double')
    __builtin_elementwise_fshl(value, value, value);
}

void elementwise_clmul_invalid_first_argument(float value)
{
    // CHECK: error: 1st argument must be a scalar or vector of integer types (was 'float')
    __builtin_elementwise_clmul(value, value);
}

void elementwise_pext_invalid_first_argument(double value)
{
    // CHECK: error: 1st argument must be a scalar or vector of integer types (was 'double')
    __builtin_elementwise_pext(value, value);
}

void elementwise_min_invalid_first_argument(_Bool value)
{
    // CHECK: error: 1st argument must be a vector, integer or floating-point type (was 'bool')
    __builtin_elementwise_min(value, value);
}

void elementwise_max_mismatched_arguments(int lhs, long rhs)
{
    // CHECK: error: arguments are of different types ('int' vs 'long')
    __builtin_elementwise_max(lhs, rhs);
}

void elementwise_fma_mismatched_arguments(double value, float other)
{
    // CHECK: error: arguments are of different types ('double' vs 'float')
    __builtin_elementwise_fma(value, other, value);
}

void elementwise_fma_mismatched_addend(double value, float other)
{
    // CHECK: error: arguments are of different types ('double' vs 'float')
    __builtin_elementwise_fma(value, value, other);
}

void elementwise_sub_sat_mismatched_arguments(int lhs, unsigned rhs)
{
    // CHECK: error: arguments are of different types ('int' vs 'unsigned int')
    __builtin_elementwise_sub_sat(lhs, rhs);
}

void elementwise_fshr_mismatched_amount(unsigned value, long amount)
{
    // CHECK: error: arguments are of different types ('unsigned int' vs 'long')
    __builtin_elementwise_fshr(value, value, amount);
}

void elementwise_clmul_mismatched_arguments(unsigned lhs, unsigned long rhs)
{
    // CHECK: error: arguments are of different types ('unsigned int' vs 'unsigned long')
    __builtin_elementwise_clmul(lhs, rhs);
}

void elementwise_pdep_mismatched_arguments(unsigned value, int mask)
{
    // CHECK: error: arguments are of different types ('unsigned int' vs 'int')
    __builtin_elementwise_pdep(value, mask);
}

void elementwise_clzg_mismatched_fallback(unsigned value)
{
    // CHECK: error: arguments are of different types ('unsigned int' vs 'int')
    __builtin_elementwise_clzg(value, 32);
}

void elementwise_sin_invalid_first_argument(int value)
{
    // CHECK: error: 1st argument must be a scalar or vector of floating-point types (was 'int')
    __builtin_elementwise_sin(value);
}

void elementwise_canonicalize_invalid_complex_argument(_Complex float value)
{
    // CHECK: error: 1st argument must be a scalar or vector of floating-point types (was '_Complex float')
    __builtin_elementwise_canonicalize(value);
}

void elementwise_sqrt_invalid_array_argument(float value[4])
{
    // CHECK: error: 1st argument must be a scalar or vector of floating-point types (was 'float *')
    __builtin_elementwise_sqrt(value);
}

void elementwise_pow_invalid_first_argument(int lhs, float rhs)
{
    // CHECK: error: 1st argument must be a scalar or vector of floating-point types (was 'int')
    __builtin_elementwise_pow(lhs, rhs);
}

void elementwise_minimum_invalid_first_argument(int value)
{
    // CHECK: error: 1st argument must be a scalar or vector of floating-point types (was 'int')
    __builtin_elementwise_minimum(value, value);
}

void elementwise_ldexp_invalid_first_argument(int value)
{
    // CHECK: error: 1st argument must be a scalar or vector of floating-point types (was 'int')
    __builtin_elementwise_ldexp(value, value);
}

void elementwise_ldexp_invalid_second_argument(float value)
{
    // CHECK: error: 2nd argument must be a scalar or vector of integer types (was 'float')
    __builtin_elementwise_ldexp(value, value);
}

void elementwise_copysign_mismatched_arguments(float lhs, double rhs)
{
    // CHECK: error: arguments are of different types ('float' vs 'double')
    __builtin_elementwise_copysign(lhs, rhs);
}

void elementwise_atan2_mismatched_arguments(float lhs, int rhs)
{
    // CHECK: error: arguments are of different types ('float' vs 'int')
    __builtin_elementwise_atan2(lhs, rhs);
}

typedef int int4 __attribute__((vector_size(16)));
typedef unsigned int uint4 __attribute__((vector_size(16)));
typedef float float4 __attribute__((vector_size(16)));
typedef long long2 __attribute__((vector_size(16)));
typedef bool ext_bool4 __attribute__((ext_vector_type(4)));

void elementwise_abs_invalid_unsigned_vector(uint4 value)
{
    // CHECK: error: 1st argument must be a scalar or vector of signed integer or floating-point types (was 'uint4')
    __builtin_elementwise_abs(value);
}

void elementwise_abs_invalid_bool_vector(ext_bool4 value)
{
    // CHECK: error: 1st argument must be a scalar or vector of signed integer or floating-point types (was 'ext_bool4')
    __builtin_elementwise_abs(value);
}

void elementwise_popcount_invalid_floating_vector(float4 value)
{
    // CHECK: error: 1st argument must be a scalar or vector of integer types (was 'float4')
    __builtin_elementwise_popcount(value);
}

void elementwise_fma_invalid_integer_vector(int4 value)
{
    // CHECK: error: 1st argument must be a scalar or vector of floating-point types (was 'int4')
    __builtin_elementwise_fma(value, value, value);
}

void elementwise_max_mismatched_vector_scalar(int4 lhs, int rhs)
{
    // CHECK: error: arguments are of different types ('int4' vs 'int')
    __builtin_elementwise_max(lhs, rhs);
}

void elementwise_add_sat_mismatched_vector_lanes(int4 lhs, long2 rhs)
{
    // CHECK: error: arguments are of different types ('int4' vs 'long2')
    __builtin_elementwise_add_sat(lhs, rhs);
}

void elementwise_clzg_mismatched_vector_fallback(uint4 value, int4 fallback)
{
    // CHECK: error: arguments are of different types ('uint4' vs 'int4')
    __builtin_elementwise_clzg(value, fallback);
}

void elementwise_cos_invalid_integer_vector(int4 value)
{
    // CHECK: error: 1st argument must be a scalar or vector of floating-point types (was 'int4')
    __builtin_elementwise_cos(value);
}

void elementwise_trunc_invalid_bool_vector(ext_bool4 value)
{
    // CHECK: error: 1st argument must be a scalar or vector of floating-point types (was 'ext_bool4')
    __builtin_elementwise_trunc(value);
}

void elementwise_fmod_mismatched_vector_lanes(float4 lhs, int4 rhs)
{
    // CHECK: error: arguments are of different types ('float4' vs 'int4')
    __builtin_elementwise_fmod(lhs, rhs);
}

void elementwise_maxnum_mismatched_vector_scalar(float4 lhs, float rhs)
{
    // CHECK: error: arguments are of different types ('float4' vs 'float')
    __builtin_elementwise_maxnum(lhs, rhs);
}

void elementwise_ldexp_mismatched_scalar_exponent(float4 value, int exp)
{
    // CHECK: error: vector operands do not have the same number of elements ('float4' and 'int')
    __builtin_elementwise_ldexp(value, exp);
}

void elementwise_ldexp_mismatched_vector_exponent(float value, int4 exp)
{
    // CHECK: error: vector operands do not have the same number of elements ('float' and 'int4')
    __builtin_elementwise_ldexp(value, exp);
}

void elementwise_ldexp_mismatched_vector_lanes(float4 value, long2 exp)
{
    // CHECK: error: vector operands do not have the same number of elements ('float4' and 'long2')
    __builtin_elementwise_ldexp(value, exp);
}
