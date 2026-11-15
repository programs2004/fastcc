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

static_assert(__builtin_fpclassify(1, 2, 3, 4, 5, __builtin_nans("")) == 1);
static_assert(__builtin_fpclassify(1, 2, 3, 4, 5, __builtin_inf()) == 2);
static_assert(__builtin_fpclassify(1, 2, 3, 4, 5, 1.0) == 3);
static_assert(__builtin_fpclassify(1, 2, 3, 4, 5, 0x1p-1074) == 4);
static_assert(__builtin_fpclassify(1, 2, 3, 4, 5, -0.0) == 5);

static_assert(__builtin_isfinite(1.0));
static_assert(!__builtin_isfinite(__builtin_inf()));
static_assert(!__builtin_isfinite(__builtin_nan("")));
static_assert(__builtin_isinf(__builtin_inf()));
static_assert(!__builtin_isinf(1.0));
static_assert(__builtin_isinf_sign(-__builtin_inf()) == -1);
static_assert(__builtin_isinf_sign(__builtin_inf()) == 1);
static_assert(__builtin_isinf_sign(1.0) == 0);
static_assert(__builtin_isnan(__builtin_nan("")));
static_assert(!__builtin_isnan(1.0));
static_assert(__builtin_isnormal(1.0));
static_assert(!__builtin_isnormal(0.0));
static_assert(__builtin_issubnormal(0x1p-1074));
static_assert(!__builtin_issubnormal(0.0));
static_assert(__builtin_iszero(0.0));
static_assert(__builtin_iszero(-0.0));
static_assert(!__builtin_iszero(1.0));
static_assert(__builtin_issignaling(__builtin_nans("")));
static_assert(!__builtin_issignaling(__builtin_nan("")));

static_assert(__builtin_isfpclass(__builtin_nans(""), 1));
static_assert(__builtin_isfpclass(__builtin_nan(""), 2));
static_assert(__builtin_isfpclass(-__builtin_inf(), 4));
static_assert(__builtin_isfpclass(-1.0, 8));
static_assert(__builtin_isfpclass(-0x1p-1074, 16));
static_assert(__builtin_isfpclass(-0.0, 32));
static_assert(__builtin_isfpclass(0.0, 64));
static_assert(__builtin_isfpclass(0x1p-1074, 128));
static_assert(__builtin_isfpclass(1.0, 256));
static_assert(__builtin_isfpclass(__builtin_inf(), 512));

static_assert(__builtin_isnormal(1.0f16));
static_assert(__builtin_issubnormal(0x1p-24f16));
static_assert(__builtin_iszero(-0.0f16));
static_assert(__builtin_isnormal(0x1p-1022));
static_assert(__builtin_issubnormal(0x0.fffffffffffffp-1022));
static_assert(__builtin_isnormal(0x1p-14f16));
static_assert(__builtin_issubnormal(0x0.ffcp-14f16));
static_assert(__builtin_isfinite(1.0L));
static_assert(__builtin_isinf(__builtin_infl()));
static_assert(__builtin_isinf_sign(-__builtin_infl()) == -1);
static_assert(__builtin_isnan(__builtin_nanl("")));
static_assert(__builtin_isnormal(1.0L));
static_assert(__builtin_iszero(-0.0L));
static_assert(__builtin_issignaling(__builtin_nansl("")));
static_assert(__builtin_isfpclass(__builtin_nansl(""), 1));

int isfinite_value(double value)
{
    return __builtin_isfinite(value);
}

int isinf_value(double value)
{
    return __builtin_isinf(value);
}

int isinf_sign_value(double value)
{
    return __builtin_isinf_sign(value);
}

int isnan_value(double value)
{
    return __builtin_isnan(value);
}

int isnormal_value(double value)
{
    return __builtin_isnormal(value);
}

int issubnormal_value(double value)
{
    return __builtin_issubnormal(value);
}

int iszero_value(double value)
{
    return __builtin_iszero(value);
}

int issignaling_value(double value)
{
    return __builtin_issignaling(value);
}

int isfpclass_value(double value)
{
    return __builtin_isfpclass(value, 3);
}

int isfinitef16_value(_Float16 value)
{
    return __builtin_isfinite(value);
}

int isfinite_long_double_value(long double value)
{
    return __builtin_isfinite(value);
}

int isinf_sign_long_double_value(long double value)
{
    return __builtin_isinf_sign(value);
}

int isfpclass_long_double_value(long double value)
{
    return __builtin_isfpclass(value, 3);
}

_Float16 subnormalf16_value(void)
{
    return 0x1p-24f16;
}

double subnormal_value(void)
{
    return 0x1p-1074;
}

typedef float float4 __attribute__((vector_size(16)));
typedef double double2 __attribute__((vector_size(16)));
typedef double double4 __attribute__((vector_size(32)));
typedef float ext_float3 __attribute__((ext_vector_type(3)));
typedef double ext_double2 __attribute__((ext_vector_type(2)));
typedef int int4 __attribute__((vector_size(16)));
typedef long long long2 __attribute__((vector_size(16)));
typedef long long long4 __attribute__((vector_size(32)));
typedef int ext_int3 __attribute__((ext_vector_type(3)));
typedef long ext_long2 __attribute__((ext_vector_type(2)));

int4 isfpclass_float4_nan(float4 value)
{
    return __builtin_isfpclass(value, 3);
}

int4 isfpclass_float4_normal(float4 value)
{
    return __builtin_isfpclass(value, 0x108);
}

long2 isfpclass_double2_zero(double2 value)
{
    return __builtin_isfpclass(value, 0x60);
}

long4 isfpclass_double4_finite(double4 value)
{
    return __builtin_isfpclass(value, 0x1f8);
}

ext_int3 isfpclass_ext_float3_infinity(ext_float3 value)
{
    return __builtin_isfpclass(value, 0x204);
}

ext_long2 isfpclass_ext_double2_subnormal(ext_double2 value)
{
    return __builtin_isfpclass(value, 0x90);
}
