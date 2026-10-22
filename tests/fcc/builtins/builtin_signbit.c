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

static_assert(__builtin_signbit(-0.0));
static_assert(__builtin_signbitf(-0.0f));
static_assert(__builtin_signbitl(-0.0L));
static_assert(__builtin_signbitf(-1));
static_assert(__builtin_signbitl(-1));
static_assert(__builtin_signbit(-0.0f16));
static_assert(__builtin_signbit(-__builtin_inf()));
static_assert(__builtin_signbit(-__builtin_nan("")));
static_assert(!__builtin_signbit(0.0));
static_assert(!__builtin_signbit(__builtin_nan("")));
static_assert(!__builtin_signbitf(1.0f));
static_assert(!__builtin_signbitl(1.0L));

int signbit_value(double value)
{
    return __builtin_signbit(value);
}

int signbitf_value(float value)
{
    return __builtin_signbitf(value);
}

int signbitl_value(long double value)
{
    return __builtin_signbitl(value);
}

int signbitf16_value(_Float16 value)
{
    return __builtin_signbit(value);
}

int signbitf_from_integer(int value)
{
    return __builtin_signbitf(value);
}

int signbitl_from_integer(int value)
{
    return __builtin_signbitl(value);
}
