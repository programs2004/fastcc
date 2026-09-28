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

static_assert(__builtin_fmin(1.0, 2.0) == 1.0);
static_assert(__builtin_fminf(1.0f, 2.0f) == 1.0f);
static_assert(__builtin_fminl(1.0L, 2.0L) == 1.0L);
static_assert(__builtin_fminf16(1.0f16, 2.0f16) == 1.0f16);

double fmin_value(double lhs, double rhs)
{
    return __builtin_fmin(lhs, rhs);
}

double fmin_constant(void)
{
    return __builtin_fmin(1.0, 2.0);
}

float fminf_value(float lhs, float rhs)
{
    return __builtin_fminf(lhs, rhs);
}

float fminf_constant(void)
{
    return __builtin_fminf(1.0f, 2.0f);
}

long double fminl_value(long double lhs, long double rhs)
{
    return __builtin_fminl(lhs, rhs);
}

long double fminl_constant(void)
{
    return __builtin_fminl(1.0L, 2.0L);
}

_Float16 fminf16_value(_Float16 lhs, _Float16 rhs)
{
    return __builtin_fminf16(lhs, rhs);
}

_Float16 fminf16_constant(void)
{
    return __builtin_fminf16(1.0f16, 2.0f16);
}

double fmin_signaling(void)
{
    return __builtin_fmin(1.0, __builtin_nans("0x5"));
}

double fmin_negative_zero(void)
{
    return __builtin_fmin(-0.0, 0.0);
}

double fmin_positive_zero(void)
{
    return __builtin_fmin(0.0, -0.0);
}
