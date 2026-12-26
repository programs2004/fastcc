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

float expf_builtin(float value)
{
    return __builtin_expf(value);
}

double exp_builtin(double value)
{
    return __builtin_exp(value);
}

long double expl_builtin(long double value)
{
    return __builtin_expl(value);
}

_Float16 expf16_builtin(_Float16 value)
{
    return __builtin_expf16(value);
}

float exp10f_builtin(float value)
{
    return __builtin_exp10f(value);
}

double exp10_builtin(double value)
{
    return __builtin_exp10(value);
}

long double exp10l_builtin(long double value)
{
    return __builtin_exp10l(value);
}

_Float16 exp10f16_builtin(_Float16 value)
{
    return __builtin_exp10f16(value);
}

float exp2f_builtin(float value)
{
    return __builtin_exp2f(value);
}

double exp2_builtin(double value)
{
    return __builtin_exp2(value);
}

long double exp2l_builtin(long double value)
{
    return __builtin_exp2l(value);
}

_Float16 exp2f16_builtin(_Float16 value)
{
    return __builtin_exp2f16(value);
}

float fmodf_builtin(float lhs, float rhs)
{
    return __builtin_fmodf(lhs, rhs);
}

double fmod_builtin(double lhs, double rhs)
{
    return __builtin_fmod(lhs, rhs);
}

long double fmodl_builtin(long double lhs, long double rhs)
{
    return __builtin_fmodl(lhs, rhs);
}

_Float16 fmodf16_builtin(_Float16 lhs, _Float16 rhs)
{
    return __builtin_fmodf16(lhs, rhs);
}

double fmod_constant(void)
{
    return __builtin_fmod(5.0, 3.0);
}

float frexpf_builtin(float value, int *exp)
{
    return __builtin_frexpf(value, exp);
}

double frexp_builtin(double value, int *exp)
{
    return __builtin_frexp(value, exp);
}

long double frexpl_builtin(long double value, int *exp)
{
    return __builtin_frexpl(value, exp);
}

_Float16 frexpf16_builtin(_Float16 value, int *exp)
{
    return __builtin_frexpf16(value, exp);
}

void frexp_unused(double value, int *exp)
{
    __builtin_frexp(value, exp);
}

double frexp_load(double value, int *exp)
{
    return __builtin_frexp(value, exp) + *exp;
}

float ldexpf_builtin(float value, int exp)
{
    return __builtin_ldexpf(value, exp);
}

double ldexp_builtin(double value, int exp)
{
    return __builtin_ldexp(value, exp);
}

long double ldexpl_builtin(long double value, int exp)
{
    return __builtin_ldexpl(value, exp);
}

_Float16 ldexpf16_builtin(_Float16 value, int exp)
{
    return __builtin_ldexpf16(value, exp);
}

float logf_builtin(float value)
{
    return __builtin_logf(value);
}

double log_builtin(double value)
{
    return __builtin_log(value);
}

long double logl_builtin(long double value)
{
    return __builtin_logl(value);
}

_Float16 logf16_builtin(_Float16 value)
{
    return __builtin_logf16(value);
}

float log10f_builtin(float value)
{
    return __builtin_log10f(value);
}

double log10_builtin(double value)
{
    return __builtin_log10(value);
}

long double log10l_builtin(long double value)
{
    return __builtin_log10l(value);
}

_Float16 log10f16_builtin(_Float16 value)
{
    return __builtin_log10f16(value);
}

float log2f_builtin(float value)
{
    return __builtin_log2f(value);
}

double log2_builtin(double value)
{
    return __builtin_log2(value);
}

long double log2l_builtin(long double value)
{
    return __builtin_log2l(value);
}

_Float16 log2f16_builtin(_Float16 value)
{
    return __builtin_log2f16(value);
}

float modff_builtin(float value, float *integral)
{
    return __builtin_modff(value, integral);
}

double modf_builtin(double value, double *integral)
{
    return __builtin_modf(value, integral);
}

long double modfl_builtin(long double value, long double *integral)
{
    return __builtin_modfl(value, integral);
}

void modf_unused(double value, double *integral)
{
    __builtin_modf(value, integral);
}

double modf_load(double value, double *integral)
{
    return __builtin_modf(value, integral) - *integral;
}

float powf_builtin(float lhs, float rhs)
{
    return __builtin_powf(lhs, rhs);
}

double pow_builtin(double lhs, double rhs)
{
    return __builtin_pow(lhs, rhs);
}

long double powl_builtin(long double lhs, long double rhs)
{
    return __builtin_powl(lhs, rhs);
}

_Float16 powf16_builtin(_Float16 lhs, _Float16 rhs)
{
    return __builtin_powf16(lhs, rhs);
}

float sqrtf_builtin(float value)
{
    return __builtin_sqrtf(value);
}

double sqrt_builtin(double value)
{
    return __builtin_sqrt(value);
}

long double sqrtl_builtin(long double value)
{
    return __builtin_sqrtl(value);
}

_Float16 sqrtf16_builtin(_Float16 value)
{
    return __builtin_sqrtf16(value);
}
