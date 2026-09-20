// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

void addressof_too_few(void)
{
    // CHECK: error: too few arguments to function call, expected 1, have 0
    __builtin_addressof();
}

void addressof_too_many(int value)
{
    // CHECK: error: too many arguments to function call, expected 1, have 2
    __builtin_addressof(value, value);
}

void addressof_rvalue(void)
{
    // CHECK: error: cannot take the address of an rvalue of type 'int'
    __builtin_addressof(1);
}

struct Bitfield {
    unsigned value : 1;
};

void addressof_bitfield(struct Bitfield value)
{
    // CHECK: error: address of bit-field requested
    __builtin_addressof(value.value);
}

void addressof_register(void)
{
    register int value;
    // CHECK: error: address of register variable requested
    __builtin_addressof(value);
}
