// RUN: %cc -std=gnu23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.fcc.ll %s
// RUN: clang -std=gnu23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.clang.ll %s
// RUN: llvm-diff %t.fcc.ll %t.clang.ll

static_assert(sizeof(__float128) == 16);
static_assert(_Alignof(__float128) == 16);
static_assert(1.0q + 0x1p-14q != 1.0q);
static_assert(1.0q + 1.0q == 2.0q);
static_assert(2.0q - 1.0q == 1.0q);
static_assert(0x1.0000000000001p0q != 1.0q);
static_assert((__float128)9007199254740993ULL == 0x1.00000000000008p53q);
static_assert(0x1p-16494q != 0.0q);

__float128 add(__float128 a, __float128 b)
{
    return a + b;
}

__float128 subtract(__float128 a, __float128 b)
{
    return a - b;
}

__float128 multiply(__float128 a, __float128 b)
{
    return a * b;
}

__float128 divide(__float128 a, __float128 b)
{
    return a / b;
}

__float128 extend(long double value)
{
    return value;
}

long double truncate(__float128 value)
{
    return value;
}

__float128 from_int(long long value)
{
    return value;
}

unsigned long long to_int(__float128 value)
{
    return value;
}
