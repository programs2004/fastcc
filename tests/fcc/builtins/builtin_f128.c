// RUN: %cc -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.clang.ll %s
// RUN: llvm-diff %t.x86_64-linux.fcc.ll %t.x86_64-linux.clang.ll

static_assert(__builtin_huge_valf128() > 0.0q);
static_assert(__builtin_inff128() > 0.0q);
static_assert(__builtin_nanf128("0x123") != __builtin_nanf128("0x123"));
static_assert(__builtin_nansf128("0x123") != __builtin_nansf128("0x123"));
static_assert(__builtin_fmaxf128(1.0q, 2.0q) == 2.0q);
static_assert(__builtin_fminf128(1.0q, 2.0q) == 1.0q);

__float128 acosf128_value(__float128 value)
{
    return __builtin_acosf128(value);
}

__float128 acoshf128_value(__float128 value)
{
    return __builtin_acoshf128(value);
}

__float128 asinf128_value(__float128 value)
{
    return __builtin_asinf128(value);
}

__float128 asinhf128_value(__float128 value)
{
    return __builtin_asinhf128(value);
}

__float128 cosf128_value(__float128 value)
{
    return __builtin_cosf128(value);
}

__float128 coshf128_value(__float128 value)
{
    return __builtin_coshf128(value);
}

__float128 atanf128_value(__float128 value)
{
    return __builtin_atanf128(value);
}

__float128 atan2f128_value(__float128 lhs, __float128 rhs)
{
    return __builtin_atan2f128(lhs, rhs);
}

__float128 atanhf128_value(__float128 value)
{
    return __builtin_atanhf128(value);
}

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

__float128 sinf128_value(__float128 value)
{
    return __builtin_sinf128(value);
}

void sincosf128_value(__float128 value, __float128 *sine, __float128 *cosine)
{
    __builtin_sincosf128(value, sine, cosine);
}

__float128 sinhf128_value(__float128 value)
{
    return __builtin_sinhf128(value);
}

__float128 tanf128_value(__float128 value)
{
    return __builtin_tanf128(value);
}

__float128 tanhf128_value(__float128 value)
{
    return __builtin_tanhf128(value);
}
