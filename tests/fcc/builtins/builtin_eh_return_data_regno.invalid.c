// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

void eh_return_data_regno_too_few(void)
{
    // CHECK: error: too few arguments to function call, expected 1, have 0
    __builtin_eh_return_data_regno();
}

void eh_return_data_regno_too_many(void)
{
    // CHECK: error: too many arguments to function call, expected 1, have 2
    __builtin_eh_return_data_regno(0, 1);
}

void eh_return_data_regno_nonconstant(int value)
{
    // CHECK: error: argument to '__builtin_eh_return_data_regno' must be a constant integer
    __builtin_eh_return_data_regno(value);
}

void eh_return_data_regno_floating(void)
{
    // CHECK: error: argument to '__builtin_eh_return_data_regno' must be a constant integer
    __builtin_eh_return_data_regno(1.0);
}
