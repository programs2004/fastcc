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

#include <stddef.h>

float fabsf(float);
double fabs(double);
long double fabsl(long double);
void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);
size_t strlen(const char *);
float acosf(float);
double acos(double);
long double acosl(long double);
float asinf(float);
double asin(double);
long double asinl(long double);
float atanf(float);
double atan(double);
long double atanl(long double);
float atan2f(float, float);
double atan2(double, double);
long double atan2l(long double, long double);
float ceilf(float);
double ceil(double);
long double ceill(long double);
float cimagf(_Complex float);
double cimag(_Complex double);
long double cimagl(_Complex long double);
_Complex float conjf(_Complex float);
_Complex double conj(_Complex double);
_Complex long double conjl(_Complex long double);
float copysignf(float, float);
double copysign(double, double);
long double copysignl(long double, long double);
float cosf(float);
double cos(double);
long double cosl(long double);
float coshf(float);
double cosh(double);
long double coshl(long double);
float crealf(_Complex float);
double creal(_Complex double);
long double creall(_Complex long double);
int __finitef(float);
int __finite(double);
int __finitel(long double);
float floorf(float);
double floor(double);
long double floorl(long double);
float fmaf(float, float, float);
double fma(double, double, double);
long double fmal(long double, long double, long double);
float fmaxf(float, float);
double fmax(double, double);
long double fmaxl(long double, long double);
float fmaximum_numf(float, float);
double fmaximum_num(double, double);
long double fmaximum_numl(long double, long double);
float fminf(float, float);
double fmin(double, double);
long double fminl(long double, long double);
float fminimum_numf(float, float);
double fminimum_num(double, double);
long double fminimum_numl(long double, long double);
float sinf(float);
double sin(double);
long double sinl(long double);
float sinhf(float);
double sinh(double);
long double sinhl(long double);
float tanf(float);
double tan(double);
long double tanl(long double);
float tanhf(float);
double tanh(double);
long double tanhl(long double);
float expf(float);
double exp(double);
long double expl(long double);
float exp2f(float);
double exp2(double);
long double exp2l(long double);
float fmodf(float, float);
double fmod(double, double);
long double fmodl(long double, long double);
long long llrintf(float);
long long llrint(double);
long long llrintl(long double);
long long llroundf(float);
long long llround(double);
long long llroundl(long double);
float logf(float);
double log(double);
long double logl(long double);
float log10f(float);
double log10(double);
long double log10l(long double);
float log2f(float);
double log2(double);
long double log2l(long double);
long lrintf(float);
long lrint(double);
long lrintl(long double);
long lroundf(float);
long lround(double);
long lroundl(long double);
float modff(float, float *);
double modf(double, double *);
long double modfl(long double, long double *);
float nearbyintf(float);
double nearbyint(double);
long double nearbyintl(long double);
float powf(float, float);
double pow(double, double);
long double powl(long double, long double);
float rintf(float);
double rint(double);
long double rintl(long double);
float roundf(float);
double round(double);
long double roundl(long double);
float roundevenf(float);
double roundeven(double);
long double roundevenl(long double);
float sqrtf(float);
double sqrt(double);
long double sqrtl(long double);
float truncf(float);
double trunc(double);
long double truncl(long double);

static_assert(strlen("fastcc") == 6);
static_assert(memcpy(nullptr, nullptr, 0) == nullptr);

float fabsf_builtin(float value)
{
    return fabsf(value);
}

double fabs_builtin(double value)
{
    return fabs(value);
}

long double fabsl_builtin(long double value)
{
    return fabsl(value);
}

void *memcpy_builtin(void *dst, const void *src, size_t size)
{
    return memcpy(dst, src, size);
}

void *memset_builtin(void *dst, int value, size_t size)
{
    return memset(dst, value, size);
}

size_t strlen_builtin(void)
{
    return strlen("fastcc");
}

float expf_builtin(float value)
{
    return expf(value);
}

double exp_builtin(double value)
{
    return exp(value);
}

long double expl_builtin(long double value)
{
    return expl(value);
}

float exp2f_builtin(float value)
{
    return exp2f(value);
}

double exp2_builtin(double value)
{
    return exp2(value);
}

long double exp2l_builtin(long double value)
{
    return exp2l(value);
}

float fmodf_builtin(float value, float arg)
{
    return fmodf(value, arg);
}

double fmod_builtin(double value, double arg)
{
    return fmod(value, arg);
}

long double fmodl_builtin(long double value, long double arg)
{
    return fmodl(value, arg);
}

long long llrintf_builtin(float value)
{
    return llrintf(value);
}

long long llrint_builtin(double value)
{
    return llrint(value);
}

long long llrintl_builtin(long double value)
{
    return llrintl(value);
}

long long llroundf_builtin(float value)
{
    return llroundf(value);
}

long long llround_builtin(double value)
{
    return llround(value);
}

long long llroundl_builtin(long double value)
{
    return llroundl(value);
}

float logf_builtin(float value)
{
    return logf(value);
}

double log_builtin(double value)
{
    return log(value);
}

long double logl_builtin(long double value)
{
    return logl(value);
}

float log10f_builtin(float value)
{
    return log10f(value);
}

double log10_builtin(double value)
{
    return log10(value);
}

long double log10l_builtin(long double value)
{
    return log10l(value);
}

float log2f_builtin(float value)
{
    return log2f(value);
}

double log2_builtin(double value)
{
    return log2(value);
}

long double log2l_builtin(long double value)
{
    return log2l(value);
}

long lrintf_builtin(float value)
{
    return lrintf(value);
}

long lrint_builtin(double value)
{
    return lrint(value);
}

long lrintl_builtin(long double value)
{
    return lrintl(value);
}

long lroundf_builtin(float value)
{
    return lroundf(value);
}

long lround_builtin(double value)
{
    return lround(value);
}

long lroundl_builtin(long double value)
{
    return lroundl(value);
}

float modff_builtin(float value, float *arg)
{
    return modff(value, arg);
}

double modf_builtin(double value, double *arg)
{
    return modf(value, arg);
}

long double modfl_builtin(long double value, long double *arg)
{
    return modfl(value, arg);
}

float nearbyintf_builtin(float value)
{
    return nearbyintf(value);
}

double nearbyint_builtin(double value)
{
    return nearbyint(value);
}

long double nearbyintl_builtin(long double value)
{
    return nearbyintl(value);
}

float powf_builtin(float value, float arg)
{
    return powf(value, arg);
}

double pow_builtin(double value, double arg)
{
    return pow(value, arg);
}

long double powl_builtin(long double value, long double arg)
{
    return powl(value, arg);
}

float rintf_builtin(float value)
{
    return rintf(value);
}

double rint_builtin(double value)
{
    return rint(value);
}

long double rintl_builtin(long double value)
{
    return rintl(value);
}

float roundf_builtin(float value)
{
    return roundf(value);
}

double round_builtin(double value)
{
    return round(value);
}

long double roundl_builtin(long double value)
{
    return roundl(value);
}

float roundevenf_builtin(float value)
{
    return roundevenf(value);
}

double roundeven_builtin(double value)
{
    return roundeven(value);
}

long double roundevenl_builtin(long double value)
{
    return roundevenl(value);
}

float sqrtf_builtin(float value)
{
    return sqrtf(value);
}

double sqrt_builtin(double value)
{
    return sqrt(value);
}

long double sqrtl_builtin(long double value)
{
    return sqrtl(value);
}

float truncf_builtin(float value)
{
    return truncf(value);
}

double trunc_builtin(double value)
{
    return trunc(value);
}

long double truncl_builtin(long double value)
{
    return truncl(value);
}

float acosf_builtin(float value)
{
    return acosf(value);
}

double acos_builtin(double value)
{
    return acos(value);
}

long double acosl_builtin(long double value)
{
    return acosl(value);
}

float asinf_builtin(float value)
{
    return asinf(value);
}

double asin_builtin(double value)
{
    return asin(value);
}

long double asinl_builtin(long double value)
{
    return asinl(value);
}

float atanf_builtin(float value)
{
    return atanf(value);
}

double atan_builtin(double value)
{
    return atan(value);
}

long double atanl_builtin(long double value)
{
    return atanl(value);
}

float atan2f_builtin(float lhs, float rhs)
{
    return atan2f(lhs, rhs);
}

double atan2_builtin(double lhs, double rhs)
{
    return atan2(lhs, rhs);
}

long double atan2l_builtin(long double lhs, long double rhs)
{
    return atan2l(lhs, rhs);
}

float ceilf_builtin(float value)
{
    return ceilf(value);
}

double ceil_builtin(double value)
{
    return ceil(value);
}

long double ceill_builtin(long double value)
{
    return ceill(value);
}

float cimagf_builtin(_Complex float value)
{
    return cimagf(value);
}

double cimag_builtin(_Complex double value)
{
    return cimag(value);
}

long double cimagl_builtin(_Complex long double value)
{
    return cimagl(value);
}

_Complex float conjf_builtin(_Complex float value)
{
    return conjf(value);
}

_Complex double conj_builtin(_Complex double value)
{
    return conj(value);
}

_Complex long double conjl_builtin(_Complex long double value)
{
    return conjl(value);
}

float copysignf_builtin(float value, float sign)
{
    return copysignf(value, sign);
}

double copysign_builtin(double value, double sign)
{
    return copysign(value, sign);
}

long double copysignl_builtin(long double value, long double sign)
{
    return copysignl(value, sign);
}

float cosf_builtin(float value)
{
    return cosf(value);
}

double cos_builtin(double value)
{
    return cos(value);
}

long double cosl_builtin(long double value)
{
    return cosl(value);
}

float coshf_builtin(float value)
{
    return coshf(value);
}

double cosh_builtin(double value)
{
    return cosh(value);
}

long double coshl_builtin(long double value)
{
    return coshl(value);
}

float crealf_builtin(_Complex float value)
{
    return crealf(value);
}

double creal_builtin(_Complex double value)
{
    return creal(value);
}

long double creall_builtin(_Complex long double value)
{
    return creall(value);
}

int finitef_builtin(float value)
{
    return __finitef(value);
}

int finite_builtin(double value)
{
    return __finite(value);
}

int finitel_builtin(long double value)
{
    return __finitel(value);
}

float floorf_libm(float value)
{
    return floorf(value);
}

double floor_libm(double value)
{
    return floor(value);
}

long double floorl_libm(long double value)
{
    return floorl(value);
}

float fmaf_builtin(float value, float mul, float add)
{
    return fmaf(value, mul, add);
}

double fma_builtin(double value, double mul, double add)
{
    return fma(value, mul, add);
}

long double fmal_builtin(long double value, long double mul, long double add)
{
    return fmal(value, mul, add);
}

float fmaxf_builtin(float lhs, float rhs)
{
    return fmaxf(lhs, rhs);
}

double fmax_builtin(double lhs, double rhs)
{
    return fmax(lhs, rhs);
}

long double fmaxl_builtin(long double lhs, long double rhs)
{
    return fmaxl(lhs, rhs);
}

float fmaximum_numf_builtin(float lhs, float rhs)
{
    return fmaximum_numf(lhs, rhs);
}

double fmaximum_num_builtin(double lhs, double rhs)
{
    return fmaximum_num(lhs, rhs);
}

long double fmaximum_numl_builtin(long double lhs, long double rhs)
{
    return fmaximum_numl(lhs, rhs);
}

float fminf_builtin(float lhs, float rhs)
{
    return fminf(lhs, rhs);
}

double fmin_builtin(double lhs, double rhs)
{
    return fmin(lhs, rhs);
}

long double fminl_builtin(long double lhs, long double rhs)
{
    return fminl(lhs, rhs);
}

float fminimum_numf_builtin(float lhs, float rhs)
{
    return fminimum_numf(lhs, rhs);
}

double fminimum_num_builtin(double lhs, double rhs)
{
    return fminimum_num(lhs, rhs);
}

long double fminimum_numl_builtin(long double lhs, long double rhs)
{
    return fminimum_numl(lhs, rhs);
}

float sinf_builtin(float value)
{
    return sinf(value);
}

double sin_builtin(double value)
{
    return sin(value);
}

long double sinl_builtin(long double value)
{
    return sinl(value);
}

float sinhf_builtin(float value)
{
    return sinhf(value);
}

double sinh_builtin(double value)
{
    return sinh(value);
}

long double sinhl_builtin(long double value)
{
    return sinhl(value);
}

float tanf_builtin(float value)
{
    return tanf(value);
}

double tan_builtin(double value)
{
    return tan(value);
}

long double tanl_builtin(long double value)
{
    return tanl(value);
}

float tanhf_builtin(float value)
{
    return tanhf(value);
}

double tanh_builtin(double value)
{
    return tanh(value);
}

long double tanhl_builtin(long double value)
{
    return tanhl(value);
}
