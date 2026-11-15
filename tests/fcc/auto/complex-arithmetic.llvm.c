// RUN: %cc -fllvm -std=gnu23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.fcc.ll %s
// RUN: clang -std=gnu23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.clang.ll %s
// RUN: llvm-diff %t.aarch64-linux.fcc.ll %t.aarch64-linux.clang.ll
// RUN: %cc -fllvm -std=gnu23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.fcc.ll %s
// RUN: clang -std=gnu23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.clang.ll %s
// RUN: llvm-diff %t.aarch64-darwin.fcc.ll %t.aarch64-darwin.clang.ll
// RUN: %cc -fllvm -std=gnu23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.fcc.ll %s
// RUN: clang -std=gnu23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.clang.ll %s
// RUN: llvm-diff %t.x86_64-linux.fcc.ll %t.x86_64-linux.clang.ll
// RUN: %cc -fllvm -std=gnu23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.fcc.ll %s
// RUN: clang -std=gnu23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.clang.ll %s
// RUN: llvm-diff %t.x86_64-darwin.fcc.ll %t.x86_64-darwin.clang.ll

typedef _Complex int CI;
typedef _Complex unsigned CU;
typedef _Complex double CD;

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

ARITHMETIC(_Complex signed char, byte)
ARITHMETIC(_Complex short, short)
ARITHMETIC(CI, integer)
ARITHMETIC(_Complex long, long)
ARITHMETIC(CU, unsigned)
ARITHMETIC(_Complex _Float16, half)
ARITHMETIC(_Complex float, single)
ARITHMETIC(CD, double)
ARITHMETIC(_Complex long double, extended)

#define MIXED(T, R, N) \
    T add_cr_##N(T a, R b) { return a + b; } \
    T add_rc_##N(R a, T b) { return a + b; } \
    T sub_cr_##N(T a, R b) { return a - b; } \
    T sub_rc_##N(R a, T b) { return a - b; } \
    T mul_cr_##N(T a, R b) { return a * b; } \
    T mul_rc_##N(R a, T b) { return a * b; } \
    T div_cr_##N(T a, R b) { return a / b; } \
    T div_rc_##N(R a, T b) { return a / b; } \
    int equal_cr_##N(T a, R b) { return a == b; } \
    int equal_rc_##N(R a, T b) { return a == b; } \
    int unequal_cr_##N(T a, R b) { return a != b; } \
    int unequal_rc_##N(R a, T b) { return a != b; } \
    T add_assign_cr_##N(T *a, R b) { return *a += b; } \
    T sub_assign_cr_##N(T *a, R b) { return *a -= b; } \
    T mul_assign_cr_##N(T *a, R b) { return *a *= b; } \
    T div_assign_cr_##N(T *a, R b) { return *a /= b; } \
    R add_assign_rc_##N(R *a, T b) { return *a += b; } \
    R sub_assign_rc_##N(R *a, T b) { return *a -= b; } \
    R mul_assign_rc_##N(R *a, T b) { return *a *= b; } \
    R div_assign_rc_##N(R *a, T b) { return *a /= b; }

MIXED(CI, int, integer)
MIXED(_Complex _Float16, _Float16, half)
MIXED(_Complex float, float, single)
MIXED(CD, double, double)
MIXED(_Complex float, double, precision)
MIXED(CI, double, integer_float)


int logical_and(CD a, CD b) { return a && b; }
int logical_or(CI a, CI b) { return a || b; }
CD conditional(bool cond, CD a, CD b) { return cond ? a : b; }
CD conditional_constants(bool cond) { return cond ? 1.0 : (CD){2.0, 3.0}; }
CD binary_conditional(CD a, CD b) { return a ?: b; }
CD comma(CD *a, CD b) { return (*a += b, *a); }
CD chained(CD a, CD b, CD c) { return a * b + c; }
_Complex _Float16 chained_half(_Complex _Float16 a, _Complex _Float16 b, _Float16 c) { return a * b + c; }

CD unreachable_arithmetic(CD a, CD b)
{
    a + b;
    a - b;
    a * b;
    a / b;
    -a;
    ~a;
    a == b;
    a != b;
    !a;
    a *= b;
    mul_double(a, b) + mul_double(a, b);
    return a;
}

CD folded_negative_zero(void)
{
    constexpr CD negative = {-0.0, -0.0};
    constexpr CD value = negative;
    return value;
}

CD folded_add_real(void)
{
    constexpr CD negative = {-0.0, -0.0};
    constexpr CD value = negative + 0.0;
    return value;
}

CD folded_real_add(void)
{
    constexpr CD negative = {-0.0, -0.0};
    constexpr CD value = 0.0 + negative;
    return value;
}

CD folded_subtract_real(void)
{
    constexpr CD negative = {-0.0, -0.0};
    constexpr CD value = negative - 0.0;
    return value;
}

CD folded_real_subtract(void)
{
    constexpr CD negative = {-0.0, -0.0};
    constexpr CD value = 0.0 - negative;
    return value;
}

CD folded_add_complex(void)
{
    constexpr CD negative = {-0.0, -0.0};
    constexpr CD value = negative + (CD)0.0;
    return value;
}
