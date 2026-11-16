// RUN: %cc -fllvm -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.clang.ll %s
// RUN: llvm-diff %t.x86_64-linux.fcc.ll %t.x86_64-linux.clang.ll

static_assert(__builtin_huge_valf128() > 0.0q);
static_assert(__builtin_inff128() > 0.0q);
static_assert(__builtin_nanf128("0x123") != __builtin_nanf128("0x123"));
static_assert(__builtin_nansf128("0x123") != __builtin_nansf128("0x123"));
static_assert(__builtin_fabsf128(-1.0q) == 1.0q);
static_assert(__builtin_fmaxf128(1.0q, 2.0q) == 2.0q);
static_assert(__builtin_fminf128(1.0q, 2.0q) == 1.0q);
static_assert(__builtin_fmaximum_numf128(1.0q, 2.0q) == 2.0q);
static_assert(__builtin_fminimum_numf128(1.0q, 2.0q) == 1.0q);
static_assert(__builtin_copysignf128(-1.0q, 2.0q) == 1.0q);
static_assert(__builtin_isgreater(2.0q, 1.0q));
static_assert(__builtin_isgreaterequal(2.0q, 2.0q));
static_assert(__builtin_isless(1.0q, 2.0q));
static_assert(__builtin_islessequal(2.0q, 2.0q));
static_assert(__builtin_islessgreater(1.0q, 2.0q));
static_assert(__builtin_isunordered(__builtin_nanf128(""), 1.0q));
static_assert(__builtin_fpclassify(1, 2, 3, 4, 5, __builtin_nansf128("")) == 1);
static_assert(__builtin_isfinite(1.0q));
static_assert(!__builtin_isfinite(__builtin_inff128()));
static_assert(__builtin_isinf(__builtin_inff128()));
static_assert(__builtin_isinf_sign(-__builtin_inff128()) == -1);
static_assert(__builtin_isnan(__builtin_nanf128("")));
static_assert(__builtin_isnormal(1.0q));
static_assert(__builtin_issubnormal(0x1p-16494q));
static_assert(__builtin_iszero(-0.0q));
static_assert(__builtin_issignaling(__builtin_nansf128("")));
static_assert(__builtin_isfpclass(__builtin_nansf128(""), 1));
static_assert(__builtin_signbit(-0.0q));
static_assert(__builtin_signbit(-__builtin_nanf128("")));
static_assert(__builtin_signbitf(-0.0q));
static_assert(__builtin_signbitl(-0.0q));

__float128 ceilf128_value(__float128 value)
{
    return __builtin_ceilf128(value);
}

__float128 fabsf128_value(__float128 value)
{
    return __builtin_fabsf128(value);
}

__float128 floorf128_value(__float128 value)
{
    return __builtin_floorf128(value);
}

__float128 floorf128_constant(void)
{
    return __builtin_floorf128(1.5q);
}

__float128 frexpf128_value(__float128 value, int *exp)
{
    return __builtin_frexpf128(value, exp);
}

__float128 fmaf128_value(__float128 value, __float128 mul, __float128 add)
{
    return __builtin_fmaf128(value, mul, add);
}

__float128 fmaxf128_value(__float128 lhs, __float128 rhs)
{
    return __builtin_fmaxf128(lhs, rhs);
}

__float128 fmaxf128_constant(void)
{
    return __builtin_fmaxf128(1.0q, 2.0q);
}

__float128 fminf128_value(__float128 lhs, __float128 rhs)
{
    return __builtin_fminf128(lhs, rhs);
}

__float128 fminf128_constant(void)
{
    return __builtin_fminf128(1.0q, 2.0q);
}

__float128 fmaximum_numf128_value(__float128 lhs, __float128 rhs)
{
    return __builtin_fmaximum_numf128(lhs, rhs);
}

__float128 fmaximum_numf128_constant(void)
{
    return __builtin_fmaximum_numf128(1.0q, 2.0q);
}

__float128 fminimum_numf128_value(__float128 lhs, __float128 rhs)
{
    return __builtin_fminimum_numf128(lhs, rhs);
}

__float128 fminimum_numf128_constant(void)
{
    return __builtin_fminimum_numf128(1.0q, 2.0q);
}

__float128 copysignf128_value(__float128 value, __float128 sign)
{
    return __builtin_copysignf128(value, sign);
}

__float128 copysignf128_constant(void)
{
    return __builtin_copysignf128(1.0q, 2.0q);
}

__float128 nearbyintf128_value(__float128 value)
{
    return __builtin_nearbyintf128(value);
}

__float128 rintf128_value(__float128 value)
{
    return __builtin_rintf128(value);
}

__float128 roundf128_value(__float128 value)
{
    return __builtin_roundf128(value);
}

__float128 roundevenf128_value(__float128 value)
{
    return __builtin_roundevenf128(value);
}

__float128 truncf128_value(__float128 value)
{
    return __builtin_truncf128(value);
}

int isgreaterf128_value(__float128 lhs, __float128 rhs)
{
    return __builtin_isgreater(lhs, rhs);
}

int isgreaterequalf128_value(__float128 lhs, __float128 rhs)
{
    return __builtin_isgreaterequal(lhs, rhs);
}

int islessf128_value(__float128 lhs, __float128 rhs)
{
    return __builtin_isless(lhs, rhs);
}

int islessequalf128_value(__float128 lhs, __float128 rhs)
{
    return __builtin_islessequal(lhs, rhs);
}

int islessgreaterf128_value(__float128 lhs, __float128 rhs)
{
    return __builtin_islessgreater(lhs, rhs);
}

int isunorderedf128_value(__float128 lhs, __float128 rhs)
{
    return __builtin_isunordered(lhs, rhs);
}

int signbitf128_value(__float128 value)
{
    return __builtin_signbit(value);
}

int signbitf_from_f128(__float128 value)
{
    return __builtin_signbitf(value);
}

int signbitl_from_f128(__float128 value)
{
    return __builtin_signbitl(value);
}

__float128 huge_valf128_builtin(void)
{
    return __builtin_huge_valf128();
}

__float128 inff128_builtin(void)
{
    return __builtin_inff128();
}

__float128 nanf128_builtin(void)
{
    return __builtin_nanf128("0x123");
}

__float128 nanf128_runtime(const char *payload)
{
    return __builtin_nanf128(payload);
}

__float128 nanf128_empty(void)
{
    return __builtin_nanf128("");
}

__float128 nansf128_builtin(void)
{
    return __builtin_nansf128("0x123");
}

__float128 nansf128_runtime(const char *payload)
{
    return __builtin_nansf128(payload);
}

__float128 nansf128_empty(void)
{
    return __builtin_nansf128("");
}

static_assert(__builtin_classify_type((__float128 _Complex){0}) == 9);

__float128 _Complex arithmetic_fence_complex_f128(__float128 _Complex value)
{
    return __arithmetic_fence(value);
}

__float128 _Complex atomic_load_complex_f128(__float128 _Complex *ptr)
{
    return __atomic_load_n(ptr, __ATOMIC_ACQUIRE);
}

__float128 _Complex atomic_load_complex_f128_dynamic(__float128 _Complex *ptr, int order)
{
    return __atomic_load_n(ptr, order);
}

void atomic_store_complex_f128(__float128 _Complex *ptr, __float128 _Complex value)
{
    __atomic_store_n(ptr, value, __ATOMIC_RELEASE);
}

void atomic_store_complex_f128_dynamic(__float128 _Complex *ptr, __float128 _Complex value, int order)
{
    __atomic_store_n(ptr, value, order);
}

constexpr __float128 _Complex complex_f128_constant = __builtin_complex(1.0q, -2.0q);
static_assert(complex_f128_constant == (__float128 _Complex){1.0q, -2.0q});
static_assert(_Generic(__builtin_complex(1.0q, 2.0q), __float128 _Complex: 1, default: 0));

__float128 _Complex complex_f128(__float128 real, __float128 imag)
{
    return __builtin_complex(real, imag);
}

__float128 _Complex complex_f128_signed_zero(void)
{
    return __builtin_complex(-0.0q, -0.0q);
}
