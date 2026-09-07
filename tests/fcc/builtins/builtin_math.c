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

float acosf_builtin(float value)
{
    return __builtin_acosf(value);
}

double acos_builtin(double value)
{
    return __builtin_acos(value);
}

long double acosl_builtin(long double value)
{
    return __builtin_acosl(value);
}

_Float16 acosf16_builtin(_Float16 value)
{
    return __builtin_acosf16(value);
}

float asinf_builtin(float value)
{
    return __builtin_asinf(value);
}

double asin_builtin(double value)
{
    return __builtin_asin(value);
}

long double asinl_builtin(long double value)
{
    return __builtin_asinl(value);
}

_Float16 asinf16_builtin(_Float16 value)
{
    return __builtin_asinf16(value);
}

float atanf_builtin(float value)
{
    return __builtin_atanf(value);
}

double atan_builtin(double value)
{
    return __builtin_atan(value);
}

long double atanl_builtin(long double value)
{
    return __builtin_atanl(value);
}

_Float16 atanf16_builtin(_Float16 value)
{
    return __builtin_atanf16(value);
}

float atan2f_builtin(float lhs, float rhs)
{
    return __builtin_atan2f(lhs, rhs);
}

double atan2_builtin(double lhs, double rhs)
{
    return __builtin_atan2(lhs, rhs);
}

long double atan2l_builtin(long double lhs, long double rhs)
{
    return __builtin_atan2l(lhs, rhs);
}

_Float16 atan2f16_builtin(_Float16 lhs, _Float16 rhs)
{
    return __builtin_atan2f16(lhs, rhs);
}

float cosf_builtin(float value)
{
    return __builtin_cosf(value);
}

double cos_builtin(double value)
{
    return __builtin_cos(value);
}

long double cosl_builtin(long double value)
{
    return __builtin_cosl(value);
}

_Float16 cosf16_builtin(_Float16 value)
{
    return __builtin_cosf16(value);
}

float coshf_builtin(float value)
{
    return __builtin_coshf(value);
}

double cosh_builtin(double value)
{
    return __builtin_cosh(value);
}

long double coshl_builtin(long double value)
{
    return __builtin_coshl(value);
}

_Float16 coshf16_builtin(_Float16 value)
{
    return __builtin_coshf16(value);
}

float sinf_builtin(float value)
{
    return __builtin_sinf(value);
}

double sin_builtin(double value)
{
    return __builtin_sin(value);
}

long double sinl_builtin(long double value)
{
    return __builtin_sinl(value);
}

_Float16 sinf16_builtin(_Float16 value)
{
    return __builtin_sinf16(value);
}

void sincosf_builtin(float value, float *sine, float *cosine)
{
    __builtin_sincosf(value, sine, cosine);
}

void sincos_builtin(double value, double *sine, double *cosine)
{
    __builtin_sincos(value, sine, cosine);
}

void sincosl_builtin(long double value, long double *sine, long double *cosine)
{
    __builtin_sincosl(value, sine, cosine);
}

void sincosf16_builtin(_Float16 value, _Float16 *sine, _Float16 *cosine)
{
    __builtin_sincosf16(value, (void *)sine, (void *)cosine);
}

void sincospif_builtin(float value, float *sine, float *cosine)
{
    __builtin_sincospif(value, sine, cosine);
}

void sincospi_builtin(double value, double *sine, double *cosine)
{
    __builtin_sincospi(value, sine, cosine);
}

void sincospil_builtin(long double value, long double *sine, long double *cosine)
{
    __builtin_sincospil(value, sine, cosine);
}

float sinhf_builtin(float value)
{
    return __builtin_sinhf(value);
}

double sinh_builtin(double value)
{
    return __builtin_sinh(value);
}

long double sinhl_builtin(long double value)
{
    return __builtin_sinhl(value);
}

_Float16 sinhf16_builtin(_Float16 value)
{
    return __builtin_sinhf16(value);
}

float tanf_builtin(float value)
{
    return __builtin_tanf(value);
}

double tan_builtin(double value)
{
    return __builtin_tan(value);
}

long double tanl_builtin(long double value)
{
    return __builtin_tanl(value);
}

_Float16 tanf16_builtin(_Float16 value)
{
    return __builtin_tanf16(value);
}

float tanhf_builtin(float value)
{
    return __builtin_tanhf(value);
}

double tanh_builtin(double value)
{
    return __builtin_tanh(value);
}

long double tanhl_builtin(long double value)
{
    return __builtin_tanhl(value);
}

_Float16 tanhf16_builtin(_Float16 value)
{
    return __builtin_tanhf16(value);
}
