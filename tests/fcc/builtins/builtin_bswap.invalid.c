// RUN: not %cc -std=c23 -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

typedef unsigned _BitInt(24) uint24_t;

void bswapg_too_few_arguments(void)
{
    // CHECK: error: too few arguments to function call, expected 1, have 0
    __builtin_bswapg();
}

void bswapg_too_many_arguments(unsigned value)
{
    // CHECK: error: too many arguments to function call, expected 1, have 2
    __builtin_bswapg(value, 1);
}

void bswapg_invalid_first_argument(float value)
{
    // CHECK: error: 1st argument must be a scalar integer type (was 'float')
    __builtin_bswapg(value);
}

void bswapg_invalid_bitint_width(uint24_t value)
{
    // CHECK: error: _BitInt type 'uint24_t' (24 bits) must be a multiple of 16 bits for byte swapping
    __builtin_bswapg(value);
}
