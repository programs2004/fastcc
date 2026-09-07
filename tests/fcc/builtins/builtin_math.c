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

double sin_value(double value)
{
    return __builtin_sin(value);
}

double sin_constant(void)
{
    return __builtin_sin(0.5);
}

_Float16 ceilf16_value(_Float16 value)
{
    return __builtin_ceilf16(value);
}

_Float16 fabsf16_value(_Float16 value)
{
    return __builtin_fabsf16(value);
}

_Float16 acosf16_value(_Float16 value)
{
    return __builtin_acosf16(value);
}

float acosf_value(float value)
{
    return __builtin_acosf(value);
}

double acos_value(double value)
{
    return __builtin_acos(value);
}

long double acosl_value(long double value)
{
    return __builtin_acosl(value);
}

float acoshf_value(float value)
{
    return __builtin_acoshf(value);
}

double acosh_value(double value)
{
    return __builtin_acosh(value);
}

long double acoshl_value(long double value)
{
    return __builtin_acoshl(value);
}

float asinf_value(float value)
{
    return __builtin_asinf(value);
}

double asin_value(double value)
{
    return __builtin_asin(value);
}

long double asinl_value(long double value)
{
    return __builtin_asinl(value);
}

_Float16 asinf16_value(_Float16 value)
{
    return __builtin_asinf16(value);
}

float asinhf_value(float value)
{
    return __builtin_asinhf(value);
}

double asinh_value(double value)
{
    return __builtin_asinh(value);
}

long double asinhl_value(long double value)
{
    return __builtin_asinhl(value);
}

float atanf_value(float value)
{
    return __builtin_atanf(value);
}

double atan_value(double value)
{
    return __builtin_atan(value);
}

long double atanl_value(long double value)
{
    return __builtin_atanl(value);
}

_Float16 atanf16_value(_Float16 value)
{
    return __builtin_atanf16(value);
}

_Float16 atan2f16_value(_Float16 lhs, _Float16 rhs)
{
    return __builtin_atan2f16(lhs, rhs);
}

float atan2f_value(float lhs, float rhs)
{
    return __builtin_atan2f(lhs, rhs);
}

double atan2_value(double lhs, double rhs)
{
    return __builtin_atan2(lhs, rhs);
}

long double atan2l_value(long double lhs, long double rhs)
{
    return __builtin_atan2l(lhs, rhs);
}

float atanhf_value(float value)
{
    return __builtin_atanhf(value);
}

double atanh_value(double value)
{
    return __builtin_atanh(value);
}

long double atanhl_value(long double value)
{
    return __builtin_atanhl(value);
}

float cosf_value(float value)
{
    return __builtin_cosf(value);
}

double cos_value(double value)
{
    return __builtin_cos(value);
}

long double cosl_value(long double value)
{
    return __builtin_cosl(value);
}

_Float16 cosf16_value(_Float16 value)
{
    return __builtin_cosf16(value);
}

float coshf_value(float value)
{
    return __builtin_coshf(value);
}

double cosh_value(double value)
{
    return __builtin_cosh(value);
}

long double coshl_value(long double value)
{
    return __builtin_coshl(value);
}

_Float16 coshf16_value(_Float16 value)
{
    return __builtin_coshf16(value);
}

_Float16 sinf16_value(_Float16 value)
{
    return __builtin_sinf16(value);
}

float sinf_value(float value)
{
    return __builtin_sinf(value);
}

long double sinl_value(long double value)
{
    return __builtin_sinl(value);
}

void sincosf_value(float value, float *sine, float *cosine)
{
    __builtin_sincosf(value, sine, cosine);
}

void sincos_value(double value, double *sine, double *cosine)
{
    __builtin_sincos(value, sine, cosine);
}

void sincosl_value(long double value, long double *sine, long double *cosine)
{
    __builtin_sincosl(value, sine, cosine);
}

void sincosf16_value(_Float16 value, _Float16 *sine, _Float16 *cosine)
{
    __builtin_sincosf16(value, (void *)sine, (void *)cosine);
}

void sincospif_value(float value, float *sine, float *cosine)
{
    __builtin_sincospif(value, sine, cosine);
}

void sincospi_value(double value, double *sine, double *cosine)
{
    __builtin_sincospi(value, sine, cosine);
}

void sincospil_value(long double value, long double *sine, long double *cosine)
{
    __builtin_sincospil(value, sine, cosine);
}

_Float16 sinhf16_value(_Float16 value)
{
    return __builtin_sinhf16(value);
}

float sinhf_value(float value)
{
    return __builtin_sinhf(value);
}

double sinh_value(double value)
{
    return __builtin_sinh(value);
}

long double sinhl_value(long double value)
{
    return __builtin_sinhl(value);
}

_Float16 tanf16_value(_Float16 value)
{
    return __builtin_tanf16(value);
}

float tanf_value(float value)
{
    return __builtin_tanf(value);
}

double tan_value(double value)
{
    return __builtin_tan(value);
}

long double tanl_value(long double value)
{
    return __builtin_tanl(value);
}

_Float16 tanhf16_value(_Float16 value)
{
    return __builtin_tanhf16(value);
}

float tanhf_value(float value)
{
    return __builtin_tanhf(value);
}

double tanh_value(double value)
{
    return __builtin_tanh(value);
}

long double tanhl_value(long double value)
{
    return __builtin_tanhl(value);
}
