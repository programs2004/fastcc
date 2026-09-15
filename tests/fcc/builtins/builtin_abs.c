// RUN: %cc -std=c23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.clang.ll %s
// RUN: llvm-diff %t.aarch64-linux.fcc.ll %t.aarch64-linux.clang.ll
// RUN: %cc -std=c23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.clang.ll %s
// RUN: llvm-diff %t.aarch64-darwin.fcc.ll %t.aarch64-darwin.clang.ll
// RUN: %cc -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.clang.ll %s
// RUN: llvm-diff %t.x86_64-linux.fcc.ll %t.x86_64-linux.clang.ll
// RUN: %cc -std=c23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.clang.ll %s
// RUN: llvm-diff %t.x86_64-darwin.fcc.ll %t.x86_64-darwin.clang.ll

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
