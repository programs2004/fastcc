// RUN: not %cc -std=c23 -fsyntax-only -fno-color-diagnostics %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: too few arguments to function call, expected 6, have 5
void fpclassify_too_few(double value)
{
    __builtin_fpclassify(1, 2, 3, 4, 5);
}

// CHECK: error: too many arguments to function call, expected 6, have 7
void fpclassify_too_many(double value)
{
    __builtin_fpclassify(1, 2, 3, 4, 5, value, value);
}

// CHECK: error: floating point classification requires argument of floating point type (passed in 'int')
void fpclassify_wrong_type(double value)
{
    __builtin_fpclassify(1, 2, 3, 4, 5, 1);
}

// CHECK: error: too few arguments to function call, expected 2, have 1
void isfpclass_too_few(double value)
{
    __builtin_isfpclass(value);
}

// CHECK: error: argument to '__builtin_isfpclass' must be a constant integer
void isfpclass_non_integer(double value)
{
    __builtin_isfpclass(value, 3.0);
}

// CHECK: error: argument to '__builtin_isfpclass' must be a constant integer
void isfpclass_non_constant(double value, int mask)
{
    __builtin_isfpclass(value, mask);
}

// CHECK: error: argument value -1 is outside the valid range [0, 1023]
void isfpclass_negative(double value)
{
    __builtin_isfpclass(value, -1);
}

// CHECK: error: argument value 1024 is outside the valid range [0, 1023]
void isfpclass_too_large(double value)
{
    __builtin_isfpclass(value, 1024);
}

// CHECK: error: floating point classification requires argument of floating point type (passed in 'int')
void isfpclass_wrong_type(int value)
{
    __builtin_isfpclass(value, 3);
}

typedef int fpclass_int4 __attribute__((vector_size(16)));

// CHECK: error: floating point classification requires argument of floating point type (passed in 'fpclass_int4')
void isfpclass_integer_vector(fpclass_int4 value)
{
    __builtin_isfpclass(value, 3);
}

typedef float fpclass_float4 __attribute__((vector_size(16)));

// CHECK: error: floating point classification requires argument of floating point type (passed in 'fpclass_float4')
void isnan_vector(fpclass_float4 value)
{
    __builtin_isnan(value);
}

// CHECK: error: too few arguments to function call, expected 1, have 0
void isfinite_too_few(void)
{
    __builtin_isfinite();
}

// CHECK: error: too many arguments to function call, expected 1, have 2
void isnan_too_many(double value)
{
    __builtin_isnan(value, value);
}
