// RUN: %cc -fllvm -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.clang.ll %s
// RUN: llvm-diff %t.aarch64-linux.fcc.ll %t.aarch64-linux.clang.ll
// RUN: %cc -fllvm -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.clang.ll %s
// RUN: llvm-diff %t.aarch64-darwin.fcc.ll %t.aarch64-darwin.clang.ll
// RUN: %cc -fllvm -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.clang.ll %s
// RUN: llvm-diff %t.x86_64-linux.fcc.ll %t.x86_64-linux.clang.ll
// RUN: %cc -fllvm -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.clang.ll %s
// RUN: llvm-diff %t.x86_64-darwin.fcc.ll %t.x86_64-darwin.clang.ll

int abs(int);
long labs(long);
long long llabs(long long);

static_assert(__has_builtin(__builtin_abs));
static_assert(__has_builtin(__builtin_labs));
static_assert(__has_builtin(__builtin_llabs));
static_assert(__has_constexpr_builtin(__builtin_abs));
static_assert(__has_constexpr_builtin(__builtin_labs));
static_assert(__has_constexpr_builtin(__builtin_llabs));

static_assert(__builtin_abs(0) == 0);
static_assert(__builtin_abs(-42) == 42);
static_assert(__builtin_labs(0L) == 0L);
static_assert(__builtin_labs(-42L) == 42L);
static_assert(__builtin_llabs(0LL) == 0LL);
static_assert(__builtin_llabs(-42LL) == 42LL);

int abs_value(int value)
{
    return __builtin_abs(value);
}

long labs_value(long value)
{
    return __builtin_labs(value);
}

long long llabs_value(long long value)
{
    return __builtin_llabs(value);
}

int abs_min(void)
{
    return __builtin_abs(-2147483647 - 1);
}

long labs_min(void)
{
    return __builtin_labs(-9223372036854775807L - 1L);
}

long long llabs_min(void)
{
    return __builtin_llabs(-9223372036854775807LL - 1LL);
}

int abs_side_effect(void);

int abs_comma(void)
{
    return __builtin_abs((abs_side_effect(), -2));
}

int abs_array_initializer(void)
{
    return __builtin_abs(((int[]){-2, abs_side_effect()})[0]);
}

int abs_nested_initializer(void)
{
    return __builtin_abs(((int[2][2]){{-2, 1}, {abs_side_effect(), 3}})[0][0]);
}

constexpr int abs_values[2] = {-2, 3};
static_assert(!__builtin_constant_p(*(const volatile int *)abs_values));

int abs_volatile_element(void)
{
    return __builtin_abs(*(const volatile int *)abs_values);
}

int abs_implicit(int value)
{
    return abs(value);
}

long labs_implicit(long value)
{
    return labs(value);
}

long long llabs_implicit(long long value)
{
    return llabs(value);
}
