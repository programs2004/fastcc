// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

double probability;

// CHECK: error: probability argument to __builtin_expect_with_probability must be constant floating-point expression
void expect_with_probability_nonconstant(long value, long expected)
{
    __builtin_expect_with_probability(value, expected, probability);
}

// CHECK: error: probability argument to __builtin_expect_with_probability is outside the range [0.0, 1.0]
void expect_with_probability_negative(long value, long expected)
{
    __builtin_expect_with_probability(value, expected, -0.1);
}

// CHECK: error: probability argument to __builtin_expect_with_probability is outside the range [0.0, 1.0]
void expect_with_probability_greater_than_one(long value, long expected)
{
    __builtin_expect_with_probability(value, expected, 1.1);
}

void expect_with_probability_integer_out_of_range(long value, long expected)
{
    // CHECK: error: probability argument to __builtin_expect_with_probability is outside the range [0.0, 1.0]
    __builtin_expect_with_probability(value, expected, 2);
}
