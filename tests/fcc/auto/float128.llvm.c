// RUN: %cc -fllvm -std=gnu23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.fcc.ll %s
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

extern _Complex __float128 take_quad(_Complex __float128 a);
_Complex __float128 call_quad(_Complex __float128 a) { return take_quad(a); }

#define ARITHMETIC(T, N) \
    T add_##N(T a, T b) { return a + b; } \
    T sub_##N(T a, T b) { return a - b; } \
    T mul_##N(T a, T b) { return a * b; } \
    T div_##N(T a, T b) { return a / b; } \
    T plus_##N(T a) { return +a; } \
    T minus_##N(T a) { return -a; } \
    T conjugate_##N(T a) { return ~a; } \
    int equal_##N(T a, T b) { return a == b; } \
    int unequal_##N(T a, T b) { return a != b; } \
    bool truth_##N(T a) { return a; } \
    int logical_not_##N(T a) { return !a; } \
    T add_assign_##N(T *a, T b) { return *a += b; } \
    T sub_assign_##N(T *a, T b) { return *a -= b; } \
    T mul_assign_##N(T *a, T b) { return *a *= b; } \
    T div_assign_##N(T *a, T b) { return *a /= b; } \
    T pre_inc_##N(T *a) { return ++*a; } \
    T pre_dec_##N(T *a) { return --*a; } \
    T post_inc_##N(T *a) { return (*a)++; } \
    T post_dec_##N(T *a) { return (*a)--; }

ARITHMETIC(_Complex __float128, quad)
