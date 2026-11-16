// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

void arithmetic_fence_too_few(void)
{
    // CHECK: error: too few arguments to function call, expected 1, have 0
    __arithmetic_fence();
}

void arithmetic_fence_too_many(float value)
{
    // CHECK: error: too many arguments to function call, expected 1, have 2
    __arithmetic_fence(value, value);
}

void arithmetic_fence_integer(int value)
{
    // CHECK: error: invalid operand of type 'int' where floating, complex or a vector of such types is required
    __arithmetic_fence(value);
}

void arithmetic_fence_pointer(void *value)
{
    // CHECK: error: invalid operand of type 'void *' where floating, complex or a vector of such types is required
    __arithmetic_fence(value);
}

void arithmetic_fence_complex_integer(_Complex int value)
{
    // CHECK: error: invalid operand of type '_Complex int' where floating, complex or a vector of such types is required
    __arithmetic_fence(value);
}

typedef int arithmetic_fence_int4 __attribute__((vector_size(16)));

void arithmetic_fence_integer_vector(arithmetic_fence_int4 value)
{
    // CHECK: error: invalid operand of type 'arithmetic_fence_int4' where floating, complex or a vector of such types is required
    __arithmetic_fence(value);
}

// CHECK: error: constexpr variable 'arithmetic_fence_complex_constant' must be initialized by a constant expression
constexpr _Complex double arithmetic_fence_complex_constant = __arithmetic_fence(__builtin_complex(1.0, 2.0));
