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

static_assert(__builtin_fmax(1.0, 2.0) == 2.0);
static_assert(__builtin_fmaxf(1.0f, 2.0f) == 2.0f);
static_assert(__builtin_fmaxl(1.0L, 2.0L) == 2.0L);
static_assert(__builtin_fmaxf16(1.0f16, 2.0f16) == 2.0f16);

double fmax_value(double lhs, double rhs)
{
    return __builtin_fmax(lhs, rhs);
}

double fmax_constant(void)
{
    return __builtin_fmax(1.0, 2.0);
}

float fmaxf_value(float lhs, float rhs)
{
    return __builtin_fmaxf(lhs, rhs);
}

float fmaxf_constant(void)
{
    return __builtin_fmaxf(1.0f, 2.0f);
}

long double fmaxl_value(long double lhs, long double rhs)
{
    return __builtin_fmaxl(lhs, rhs);
}

long double fmaxl_constant(void)
{
    return __builtin_fmaxl(1.0L, 2.0L);
}

_Float16 fmaxf16_value(_Float16 lhs, _Float16 rhs)
{
    return __builtin_fmaxf16(lhs, rhs);
}

_Float16 fmaxf16_constant(void)
{
    return __builtin_fmaxf16(1.0f16, 2.0f16);
}

double fmax_signaling(void)
{
    return __builtin_fmax(__builtin_nans(""), 1.0);
}

double fmax_negative_zero(void)
{
    return __builtin_fmax(-0.0, 0.0);
}

double fmax_positive_zero(void)
{
    return __builtin_fmax(0.0, -0.0);
}
