// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

void complex_no_arguments(void)
{
    // CHECK: error: too few arguments to function call, expected 2, have 0
    __builtin_complex();
}

void complex_one_argument(void)
{
    // CHECK: error: too few arguments to function call, expected 2, have 1
    __builtin_complex(1.0);
}

void complex_three_arguments(void)
{
    // CHECK: error: too many arguments to function call, expected 2, have 3
    __builtin_complex(1.0, 2.0, 3.0);
}

void complex_integer_real(void)
{
    // CHECK: error: argument type 'int' is not a real floating point type
    __builtin_complex(1, 2.0);
}

void complex_integer_imag(void)
{
    // CHECK: error: argument type 'int' is not a real floating point type
    __builtin_complex(1.0, 2);
}

void complex_complex_real(_Complex double value)
{
    // CHECK: error: argument type '_Complex double' is not a real floating point type
    __builtin_complex(value, 2.0);
}

void complex_pointer_imag(void *value)
{
    // CHECK: error: argument type 'void *' is not a real floating point type
    __builtin_complex(1.0, value);
}

void complex_array_real(void)
{
    // CHECK: error: argument type 'char[2]' is not a real floating point type
    __builtin_complex("x", 2.0);
}

void complex_void_real(void)
{
    // CHECK: error: argument type 'void' is not a real floating point type
    __builtin_complex((void)0, 2.0);
}

void complex_const_integer(const int value)
{
    // CHECK: error: argument type 'const int' is not a real floating point type
    __builtin_complex(value, 2.0);
}

void complex_different_types(void)
{
    // CHECK: error: arguments are of different types ('float' vs 'double')
    __builtin_complex(1.0f, 2.0);
}
