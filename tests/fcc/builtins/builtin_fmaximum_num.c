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

static_assert(__builtin_fmaximum_num(1.0, 2.0) == 2.0);
static_assert(__builtin_fmaximum_numf(1.0f, 2.0f) == 2.0f);
static_assert(__builtin_fmaximum_numl(1.0L, 2.0L) == 2.0L);
static_assert(__builtin_fmaximum_numf16(1.0f16, 2.0f16) == 2.0f16);
static_assert(__builtin_fmaximum_num(__builtin_nan(""), 2.0) == 2.0);
static_assert(__builtin_fmaximum_numf(__builtin_nanf(""), 2.0f) == 2.0f);

double fmaximum_num_value(double lhs, double rhs)
{
    return __builtin_fmaximum_num(lhs, rhs);
}

double fmaximum_num_constant(void)
{
    return __builtin_fmaximum_num(1.0, 2.0);
}

float fmaximum_numf_value(float lhs, float rhs)
{
    return __builtin_fmaximum_numf(lhs, rhs);
}

float fmaximum_numf_constant(void)
{
    return __builtin_fmaximum_numf(1.0f, 2.0f);
}

long double fmaximum_numl_value(long double lhs, long double rhs)
{
    return __builtin_fmaximum_numl(lhs, rhs);
}

long double fmaximum_numl_constant(void)
{
    return __builtin_fmaximum_numl(1.0L, 2.0L);
}

_Float16 fmaximum_numf16_value(_Float16 lhs, _Float16 rhs)
{
    return __builtin_fmaximum_numf16(lhs, rhs);
}

_Float16 fmaximum_numf16_constant(void)
{
    return __builtin_fmaximum_numf16(1.0f16, 2.0f16);
}

double fmaximum_num_signaling(void)
{
    return __builtin_fmaximum_num(__builtin_nans(""), 1.0);
}

double fmaximum_num_nan(void)
{
    return __builtin_fmaximum_num(__builtin_nan("0x1"), __builtin_nans("0x2"));
}

double fmaximum_num_negative_zero(void)
{
    return __builtin_fmaximum_num(-0.0, 0.0);
}

double fmaximum_num_positive_zero(void)
{
    return __builtin_fmaximum_num(0.0, -0.0);
}
