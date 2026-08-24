#include "mpf.h"

#include "minmax.h"

#include <assert.h>
#include <limits.h>
#include <math.h>

#define mpf_assert(a, b) assert((a).exponent.bits == (b).exponent.bits && (a).mantissa.bits == (b).mantissa.bits)

static struct mpi mpf_special_exponent(u8 bits)
{
    return mpi_ushr_imm(mpi_not(mpi_zero(bits)), 1);
}

static bool mpf_is_zero(struct mpf n)
{
    return !mpi_usign(n.mantissa);
}

static bool mpf_is_special(struct mpi exponent)
{
    return mpi_ueq(exponent, mpf_special_exponent(exponent.bits));
}

struct mpf mpf_new(u1 sign, struct mpi exponent, struct mpi mantissa)
{
    if (mpf_is_special(exponent))
        return (struct mpf){.sign = sign, .exponent = exponent, .mantissa = mantissa};

    if (!mpi_usign(mantissa))
        return (struct mpf){.sign = sign, .exponent = exponent, .mantissa = mantissa};

    u8 shift = mantissa.bits - mpi_bits(mantissa);
    mantissa = mpi_shl_imm(mantissa, shift);
    exponent = mpi_sub(exponent, mpi_new(0, shift, exponent.bits));

    if (mpi_sge(exponent, mpf_special_exponent(exponent.bits)))
        return mpf_inf(sign, exponent.bits, mantissa.bits);

    if (mpi_slt(exponent, mpi_shl_imm(mpi_one(exponent.bits), exponent.bits - 1)))
        return mpf_zero(sign, exponent.bits, mantissa.bits);

    return (struct mpf){.sign = sign, .exponent = exponent, .mantissa = mantissa};
}

struct mpf mpf_from(f64 n)
{
    u64 bits;
    memcpy(&bits, &n, sizeof(bits));

    u1 sign = bits >> 63;
    u64 exponent = bits >> 52 & 0x7ff;
    u64 mantissa = bits & 0xfffffffffffff;

    if (exponent == 0x7ff)
        return mantissa ? mpf_nan(64, 64) : mpf_inf(sign, 64, 64);

    if (!exponent && !mantissa)
        return mpf_zero(sign, 64, 64);

    mantissa |= u64(!!exponent) << 52;
    exponent += !exponent;

    return mpf_new(sign, mpi(i64(exponent) - 1075), mpi(mantissa));
}

f64 mpf_f64(struct mpf n)
{
    n = mpf_convert(n, 64, 64);
    struct mpi exponent = n.exponent;
    exponent = mpi_smin(exponent, mpi(INT_MAX));
    exponent = mpi_smax(exponent, mpi(INT_MIN));

    if (mpf_isnan(n)) {
        f64 result = NAN;
        return n.sign ? -result : result;
    }

    if (mpf_isinf(n)) {
        f64 result = INFINITY;
        return n.sign ? -result : result;
    }

    f64 result = ldexp(ldexp(n.mantissa.hi, 64) + n.mantissa.lo, mpi_u64(exponent));
    return n.sign ? -result : result;
}

struct mpf mpf_convert(struct mpf n, u8 exponents, u8 mantissas)
{
    if (mpf_isnan(n))
        return mpf_nan(exponents, mantissas);

    if (mpf_isinf(n))
        return mpf_inf(n.sign, exponents, mantissas);

    if (mpf_is_zero(n))
        return mpf_zero(n.sign, exponents, mantissas);

    u8 max_exponents = max(n.exponent.bits, exponents);
    struct mpi exponent = mpi_sext(n.exponent, max_exponents);
    struct mpi mantissa = n.mantissa;

    if (mantissa.bits > mantissas) {
        u8 shift = mantissa.bits - mantissas;
        struct mpi remain = mpi_trunc(mantissa, shift);
        struct mpi half = mpi_shl_imm(mpi_one(shift), shift - 1);

        mantissa = mpi_ushr_imm(mantissa, shift);
        bool round =
            mpi_ugt(remain, half) || (mpi_ueq(remain, half) && mpi_usign(mpi_and(mantissa, mpi_one(mantissa.bits))));

        bool overflow;
        mantissa = mpi_uadd_ov(mantissa, mpi_new(0, round, mantissa.bits), &overflow);

        mantissa = mpi_ushr_imm(mantissa, overflow);
        exponent = mpi_add(exponent, mpi_new(0, shift + overflow, max_exponents));
    } else {
        u8 shift = mantissas - mantissa.bits;
        mantissa = mpi_shl_imm(mpi_zext(mantissa, mantissas), shift);
        exponent = mpi_sub(exponent, mpi_new(0, shift, max_exponents));
    }

    if (mpi_sge(exponent, mpi_zext(mpf_special_exponent(exponents), max_exponents)))
        return mpf_inf(n.sign, exponents, mantissas);

    if (mpi_slt(exponent, mpi_sext(mpi_shl_imm(mpi_one(exponents), exponents - 1), max_exponents)))
        return mpf_zero(n.sign, exponents, mantissas);

    return mpf_new(n.sign, mpi_trunc(exponent, exponents), mpi_trunc(mantissa, mantissas));
}

struct mpf mpf_one(u8 exponent, u8 mantissa)
{
    return mpf_new(false, mpi_zero(exponent), mpi_one(mantissa));
}

struct mpf mpf_zero(u1 sign, u8 exponent, u8 mantissa)
{
    return mpf_new(sign, mpi_zero(exponent), mpi_zero(mantissa));
}

struct mpf mpf_inf(u1 sign, u8 exponent, u8 mantissa)
{
    return mpf_new(sign, mpf_special_exponent(exponent), mpi_zero(mantissa));
}

struct mpf mpf_nan(u8 exponent, u8 mantissa)
{
    return mpf_new(false, mpf_special_exponent(exponent), mpi_one(mantissa));
}

int mpf_sign(struct mpf n)
{
    if (!mpi_usign(n.mantissa))
        return 0;

    return n.sign ? -1 : 1;
}

struct mpf mpf_neg(struct mpf n)
{
    n.sign = !n.sign;
    return n;
}

struct mpf mpf_abs(struct mpf n)
{
    n.sign = false;
    return n;
}

struct mpf mpf_sqrt(struct mpf n)
{
    const u8 E = n.exponent.bits;
    const u8 M = n.mantissa.bits;

    if (mpf_isinf(n) || mpf_is_zero(n))
        return n;

    if (mpf_isnan(n) || n.sign)
        return mpf_nan(E, M);

    struct mpi exponent = n.exponent;
    struct mpi mantissa = n.mantissa;

    if (mpi_u64(exponent) & 1) {
        exponent = mpi_dec(exponent);
        mantissa = mpi_shl_imm(mpi_zext(mantissa, M + 1), 1);
    }

    exponent = mpi_sshr_imm(exponent, 1);
    mantissa = mpi_trunc(mpi_sqrt(mantissa), M);

    return mpf_new(false, exponent, mantissa);
}

struct mpf mpf_add(struct mpf a, struct mpf b)
{
    mpf_assert(a, b);

    const u8 E = a.exponent.bits;
    const u8 M = a.mantissa.bits;

    if (mpf_isnan(a) || mpf_isnan(b))
        return mpf_nan(E, M);

    if (mpf_isinf(a) && mpf_isinf(b))
        return a.sign != b.sign ? mpf_nan(E, M) : a;

    if (mpf_isinf(a))
        return a;

    if (mpf_isinf(b))
        return b;

    if (mpf_is_zero(a) && mpf_is_zero(b))
        return mpf_zero(a.sign && b.sign, E, M);

    if (mpf_is_zero(a))
        return b;

    if (mpf_is_zero(b))
        return a;

    struct mpi exponent = mpi_smax(a.exponent, b.exponent);
    struct mpi lhs = mpi_ushr(a.mantissa, mpi_sub(exponent, a.exponent));
    struct mpi rhs = mpi_ushr(b.mantissa, mpi_sub(exponent, b.exponent));

    if (a.sign == b.sign) {
        bool carry;
        struct mpi mantissa = mpi_uadd_ov(lhs, rhs, &carry);

        if (carry) {
            struct mpi one = mpi_one(mantissa.bits);
            struct mpi top = mpi_shl_imm(one, mantissa.bits - 1);
            mantissa = mpi_or(top, mpi_ushr_imm(mantissa, 1));
            exponent = mpi_inc(exponent);
        }

        return mpf_new(a.sign, exponent, mantissa);
    }

    int cmp = mpi_ucmp(lhs, rhs);
    if (cmp > 0)
        return mpf_new(a.sign, exponent, mpi_sub(lhs, rhs));

    if (cmp < 0)
        return mpf_new(b.sign, exponent, mpi_sub(rhs, lhs));

    return mpf_zero(false, E, M);
}

struct mpf mpf_sub(struct mpf a, struct mpf b)
{
    return mpf_add(a, mpf_neg(b));
}

struct mpf mpf_mul(struct mpf a, struct mpf b)
{
    mpf_assert(a, b);

    const u8 E = a.exponent.bits;
    const u8 M = a.mantissa.bits;

    if (mpf_isnan(a) || mpf_isnan(b))
        return mpf_nan(E, M);

    u1 sign = a.sign ^ b.sign;
    if (mpf_isinf(a))
        return mpf_is_zero(b) ? mpf_nan(E, M) : mpf_inf(sign, E, M);

    if (mpf_isinf(b))
        return mpf_is_zero(a) ? mpf_nan(E, M) : mpf_inf(sign, E, M);

    if (mpf_is_zero(a) || mpf_is_zero(b))
        return mpf_zero(sign, E, M);

    struct mpi mantissa = mpi_mul(a.mantissa, b.mantissa);
    struct mpi exponent = mpi_add(a.exponent, b.exponent);
    return mpf_new(sign, exponent, mantissa);
}

struct mpf mpf_div(struct mpf a, struct mpf b)
{
    mpf_assert(a, b);

    const u8 E = a.exponent.bits;
    const u8 M = a.mantissa.bits;

    if (mpf_isnan(a) || mpf_isnan(b))
        return mpf_nan(E, M);

    u1 sign = a.sign ^ b.sign;
    if (mpf_isinf(a) && mpf_isinf(b))
        return mpf_nan(E, M);

    if (mpf_isinf(a))
        return mpf_inf(sign, E, M);

    if (mpf_isinf(b))
        return mpf_zero(sign, E, M);

    if (mpf_is_zero(a) && mpf_is_zero(b))
        return mpf_nan(E, M);

    if (mpf_is_zero(a))
        return mpf_zero(sign, E, M);

    if (mpf_is_zero(b))
        return mpf_inf(sign, E, M);

    struct mpi mantissa = mpi_udiv(mpi_shl_imm(mpi_zext(a.mantissa, M * 2), M), mpi_zext(b.mantissa, M * 2));
    struct mpi exponent = mpi_sub(a.exponent, b.exponent);

    u8 shift = mpi_bits(mantissa) - M;
    exponent = mpi_sub(exponent, mpi_new(0, M - shift, E));
    mantissa = mpi_trunc(mpi_ushr_imm(mantissa, shift), M);
    return mpf_new(sign, exponent, mantissa);
}

static int mpf_cmp(struct mpf a, struct mpf b)
{
    int s1 = mpf_sign(a);
    int s2 = mpf_sign(b);

    if (s1 != s2)
        return s1 - s2;

    int cmp = mpi_scmp(a.exponent, b.exponent) ?: mpi_ucmp(a.mantissa, b.mantissa);
    return a.sign ? -cmp : cmp;
}

bool mpf_isinf(struct mpf n)
{
    return mpf_is_special(n.exponent) && !mpi_usign(n.mantissa);
}

bool mpf_isnan(struct mpf n)
{
    return mpf_is_special(n.exponent) && mpi_usign(n.mantissa);
}

bool mpf_eq(struct mpf a, struct mpf b)
{
    if (mpf_isnan(a) || mpf_isnan(b))
        return false;

    return mpf_cmp(a, b) == 0;
}

bool mpf_ne(struct mpf a, struct mpf b)
{
    if (mpf_isnan(a) || mpf_isnan(b))
        return true;

    return mpf_cmp(a, b) != 0;
}

bool mpf_lt(struct mpf a, struct mpf b)
{
    if (mpf_isnan(a) || mpf_isnan(b))
        return false;

    return mpf_cmp(a, b) < 0;
}

bool mpf_le(struct mpf a, struct mpf b)
{
    if (mpf_isnan(a) || mpf_isnan(b))
        return false;

    return mpf_cmp(a, b) <= 0;
}

bool mpf_gt(struct mpf a, struct mpf b)
{
    if (mpf_isnan(a) || mpf_isnan(b))
        return false;

    return mpf_cmp(a, b) > 0;
}

bool mpf_ge(struct mpf a, struct mpf b)
{
    if (mpf_isnan(a) || mpf_isnan(b))
        return false;

    return mpf_cmp(a, b) >= 0;
}

struct mpf mpf_max(struct mpf a, struct mpf b)
{
    if (mpf_isnan(a))
        return b;

    if (mpf_isnan(b))
        return a;

    if (mpf_isinf(a))
        return a.sign ? b : a;

    if (mpf_isinf(b))
        return b.sign ? a : b;

    if (mpf_gt(a, b))
        return a;

    if (mpf_lt(a, b))
        return b;

    return !a.sign ? a : b;
}

struct mpf mpf_min(struct mpf a, struct mpf b)
{
    if (mpf_isnan(a))
        return b;

    if (mpf_isnan(b))
        return a;

    if (mpf_isinf(a))
        return a.sign ? a : b;

    if (mpf_isinf(b))
        return b.sign ? b : a;

    if (mpf_lt(a, b))
        return a;

    if (mpf_gt(a, b))
        return b;

    return a.sign ? a : b;
}

struct mpf mpf_trunc(struct mpf n)
{
    if (mpf_isnan(n) || mpf_isinf(n) || mpf_is_zero(n))
        return n;

    if (mpi_ssign(n.exponent) >= 0)
        return n;

    struct mpi exponent = mpi_zero(n.exponent.bits);
    struct mpi mantissa = mpi_ushr(n.mantissa, mpi_neg(n.exponent));
    return mpf_new(n.sign, exponent, mantissa);
}

struct mpf mpf_floor(struct mpf n)
{
    struct mpf trunc = mpf_trunc(n);
    if (!n.sign || mpf_eq(n, trunc))
        return trunc;

    return mpf_sub(trunc, mpf_one(n.exponent.bits, n.mantissa.bits));
}

struct mpf mpf_ceil(struct mpf n)
{
    struct mpf trunc = mpf_trunc(n);
    if (n.sign || mpf_eq(n, trunc))
        return trunc;

    return mpf_add(trunc, mpf_one(n.exponent.bits, n.mantissa.bits));
}

struct mpf mpf_round(struct mpf n)
{
    struct mpf trunc = mpf_trunc(n);
    if (mpf_eq(n, trunc))
        return trunc;

    const u8 E = n.exponent.bits;
    const u8 M = n.mantissa.bits;

    struct mpi exponent = mpi_neg(mpi_one(E));
    struct mpi mantissa = mpi_one(M);
    struct mpf half = mpf_new(false, exponent, mantissa);

    struct mpf diff = mpf_sub(mpf_abs(n), mpf_abs(trunc));
    if (mpf_lt(diff, half))
        return trunc;

    struct mpf one = mpf_one(E, M);
    return n.sign ? mpf_sub(trunc, one) : mpf_add(trunc, one);
}
