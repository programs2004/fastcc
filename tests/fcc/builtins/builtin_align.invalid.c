// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

enum E { E0 };

int function(void)
{
    return 0;
}

void align_too_few(void)
{
    // CHECK: error: too few arguments to function call, expected 2, have 1
    __builtin_align_up(1);
}

void align_too_many(void)
{
    // CHECK: error: too many arguments to function call, expected 2, have 3
    __builtin_align_down(1, 2, 3);
}

void align_non_integer_first(double value)
{
    // CHECK: error: operand of type 'double' where arithmetic or pointer type is required
    __builtin_align_up(value, 4);
}

void align_bool_first(_Bool value)
{
    // CHECK: error: operand of type 'bool' where arithmetic or pointer type is required
    __builtin_is_aligned(value, 4);
}

void align_enum_first(enum E value)
{
    // CHECK: error: operand of type 'enum E' where arithmetic or pointer type is required
    __builtin_align_down(value, 4);
}

void align_function_first(void)
{
    // CHECK: error: operand of type 'int (void)' where arithmetic or pointer type is required
    __builtin_is_aligned(function, 4);
}

void align_non_integer_alignment(void)
{
    // CHECK: error: used type 'double' where integer is required
    __builtin_align_up(1, 1.0);
}

void align_bool_alignment(_Bool value)
{
    // CHECK: error: used type 'bool' where integer is required
    __builtin_align_down(1, value);
}

void align_enum_alignment(enum E value)
{
    // CHECK: error: used type 'enum E' where integer is required
    __builtin_is_aligned(1, value);
}

void align_zero(void)
{
    // CHECK: error: requested alignment must be 1 or greater
    __builtin_align_up(1, 0);
}

void align_negative(void)
{
    // CHECK: error: requested alignment must be 1 or greater
    __builtin_align_down(1, -1);
}

void align_not_power_of_two(void)
{
    // CHECK: error: requested alignment is not a power of 2
    __builtin_is_aligned(1, 3);
}

void align_unsigned_max(void)
{
    // CHECK: error: requested alignment must be 2147483648 or smaller
    __builtin_align_up(1, (unsigned)-1);
}
