// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

void overflow_too_few(void)
{
    // CHECK: error: too few arguments to function call, expected 3, have 2
    __builtin_add_overflow(1, 2);
}

void overflow_too_many(void)
{
    // CHECK: error: too many arguments to function call, expected 3, have 4
    __builtin_sub_overflow(1, 2, (int *)0, 4);
}

void overflow_invalid_operand(float value, int other, int *result)
{
    // CHECK: error: operand argument to overflow builtin must be an integer type ('float' invalid)
    __builtin_mul_overflow(value, other, result);
}

void overflow_invalid_result(int lhs, int rhs, float *result)
{
    // CHECK: error: result argument to overflow builtin must be a pointer to a non-const integer type ('float *' invalid)
    __builtin_add_overflow(lhs, rhs, result);
}

void overflow_const_result(int lhs, int rhs, const int *result)
{
    // CHECK: error: result argument to overflow builtin must be a pointer to a non-const integer type ('const int *' invalid)
    __builtin_add_overflow(lhs, rhs, result);
}
