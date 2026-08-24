#include "mpf.h"

#include "minmax.h"

#include <assert.h>

#define mpf_assert(a, b) assert((a).exponent.bits == (b).exponent.bits && (a).mantissa.bits == (b).mantissa.bits)

static struct mpi mpf_payload(struct mpf n, u8 mantissa)
{
    u8 payload = n.mantissa.bits - 2;
    return mpi_zext(mpi_trunc(n.mantissa, min(payload, mantissa)), mantissa);
}

static struct mpi mpf_special_exponent(u8 exponent)
{
    return mpi_ushr_imm(mpi_not(mpi_zero(exponent)), 1);
}

static bool mpf_is_zero(struct mpf n)
{
    return !mpi_usign(n.mantissa);
}

static bool mpf_is_special(struct mpi exponent)
{
    return mpi_ueq(exponent, mpf_special_exponent(exponent.bits));
}

struct mpf mpf_new(bool sign, struct mpi exponent, struct mpi mantissa)
{
    if (mpf_is_special(exponent))
        return (struct mpf){.sign = sign, .exponent = exponent, .mantissa = mantissa};

    if (!mpi_usign(mantissa))
        return (struct mpf){.sign = sign, .exponent = exponent, .mantissa = mantissa};

    u8 E = exponent.bits;
    u8 M = mantissa.bits;
    struct mpf_type type = {E, M};

    u8 shift = M - mpi_bits(mantissa);
    mantissa = mpi_shl_imm(mantissa, shift);
    exponent = mpi_sub(exponent, mpi_new(0, shift, E));

    if (mpi_sge(exponent, mpf_special_exponent(E)))
        return mpf_inf(sign, type);

    if (mpi_slt(exponent, mpi_shl_imm(mpi_one(E), E - 1)))
        return mpf_zero(sign, type);

    return (struct mpf){.sign = sign, .exponent = exponent, .mantissa = mantissa};
}

struct mpf mpf_from(f64 n)
{
    u64 bits;
    memcpy(&bits, &n, sizeof(bits));

    bool sign = bits >> 63;
    u64 exponent = bits >> 52 & 0x7ff;
    u64 mantissa = bits & 0xfffffffffffff;

    if (exponent == 0x7ff)
        return mantissa ? mpf_nan(sign, mpf_f64, mpi_zero(64)) : mpf_inf(sign, mpf_f64);

    if (!exponent && !mantissa)
        return mpf_zero(sign, mpf_f64);

    mantissa |= u64(!!exponent) << 52;
    exponent += !exponent;

    return mpf_new(sign, mpi(i64(exponent) - 1075), mpi(mantissa));
}

f64 mpf_to_f64(struct mpf n)
{
    n = mpf_convert(n, mpf_f64);

    f64 result;
    mpf_memcpy(&result, n);

    return result;
}

struct mpf mpf_convert(struct mpf n, struct mpf_type type)
{
    u8 E = type.exponents;
    u8 M = type.mantissas;

    if (mpf_isnan(n)) {
        struct mpi payload = mpf_payload(n, M);
        bool signaling = !mpi_usign(mpi_ushr_imm(n.mantissa, n.mantissa.bits - 2));
        return signaling ? mpf_nans(n.sign, type, payload) : mpf_nan(n.sign, type, payload);
    }

    if (mpf_isinf(n))
        return mpf_inf(n.sign, type);

    if (mpf_is_zero(n))
        return mpf_zero(n.sign, type);

    u8 max_exponents = max(n.exponent.bits, E);
    struct mpi exponent = mpi_sext(n.exponent, max_exponents);
    struct mpi mantissa = n.mantissa;

    if (mantissa.bits > M) {
        u8 shift = mantissa.bits - M;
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
        u8 shift = M - mantissa.bits;
        mantissa = mpi_shl_imm(mpi_zext(mantissa, M), shift);
        exponent = mpi_sub(exponent, mpi_new(0, shift, max_exponents));
    }

    if (mpi_sge(exponent, mpi_zext(mpf_special_exponent(E), max_exponents)))
        return mpf_inf(n.sign, type);

    if (mpi_slt(exponent, mpi_sext(mpi_shl_imm(mpi_one(E), E - 1), max_exponents)))
        return mpf_zero(n.sign, type);

    return mpf_new(n.sign, mpi_trunc(exponent, E), mpi_trunc(mantissa, M));
}

struct mpf mpf_one(struct mpf_type type)
{
    return mpf_new(false, mpi_zero(type.exponents), mpi_one(type.mantissas));
}

struct mpf mpf_zero(bool sign, struct mpf_type type)
{
    return mpf_new(sign, mpi_zero(type.exponents), mpi_zero(type.mantissas));
}

struct mpf mpf_inf(bool sign, struct mpf_type type)
{
    return mpf_new(sign, mpf_special_exponent(type.exponents), mpi_zero(type.mantissas));
}

static struct mpf mpf_nan_payload(bool sign, bool signaling, struct mpf_type type, struct mpi payload)
{
    u8 M = type.mantissas;
    assert(M > 2);

    payload = payload.bits > M ? mpi_trunc(payload, M) : mpi_zext(payload, M);

    struct mpi result = mpi_zext(mpi_trunc(payload, M - 2), M);
    if (!signaling) {
        result = mpi_or(result, mpi_shl_imm(mpi_one(M), M - 2));
    }

    if (!mpi_usign(result)) {
        result = mpi_shl_imm(mpi_one(M), M - 3);
    }

    return mpf_new(sign, mpf_special_exponent(type.exponents), result);
}

struct mpf mpf_nan(bool sign, struct mpf_type type, struct mpi payload)
{
    return mpf_nan_payload(sign, false, type, payload);
}

struct mpf mpf_nans(bool sign, struct mpf_type type, struct mpi payload)
{
    return mpf_nan_payload(sign, true, type, payload);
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
    u8 E = n.exponent.bits;
    u8 M = n.mantissa.bits;
    struct mpf_type type = {E, M};

    if (mpf_isinf(n) || mpf_is_zero(n))
        return n;

    if (mpf_isnan(n) || n.sign)
        return mpf_nan(false, type, mpi_zero(M));

    struct mpi exponent = n.exponent;
    struct mpi mantissa = n.mantissa;

    if (mpi_to_u64(exponent) & 1) {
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

    u8 E = a.exponent.bits;
    u8 M = a.mantissa.bits;
    struct mpf_type type = {E, M};

    if (mpf_isnan(a) || mpf_isnan(b))
        return mpf_nan(false, type, mpi_zero(M));

    if (mpf_isinf(a) && mpf_isinf(b))
        return a.sign != b.sign ? mpf_nan(false, type, mpi_zero(M)) : a;

    if (mpf_isinf(a))
        return a;

    if (mpf_isinf(b))
        return b;

    if (mpf_is_zero(a) && mpf_is_zero(b))
        return mpf_zero(a.sign && b.sign, type);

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

    return mpf_zero(false, type);
}

struct mpf mpf_sub(struct mpf a, struct mpf b)
{
    return mpf_add(a, mpf_neg(b));
}

struct mpf mpf_mul(struct mpf a, struct mpf b)
{
    mpf_assert(a, b);

    u8 E = a.exponent.bits;
    u8 M = a.mantissa.bits;
    struct mpf_type type = {E, M};

    if (mpf_isnan(a) || mpf_isnan(b))
        return mpf_nan(false, type, mpi_zero(M));

    bool sign = a.sign ^ b.sign;
    if (mpf_isinf(a))
        return mpf_is_zero(b) ? mpf_nan(false, type, mpi_zero(M)) : mpf_inf(sign, type);

    if (mpf_isinf(b))
        return mpf_is_zero(a) ? mpf_nan(false, type, mpi_zero(M)) : mpf_inf(sign, type);

    if (mpf_is_zero(a) || mpf_is_zero(b))
        return mpf_zero(sign, type);

    struct mpi mantissa = mpi_mul(a.mantissa, b.mantissa);
    struct mpi exponent = mpi_add(a.exponent, b.exponent);
    return mpf_new(sign, exponent, mantissa);
}

struct mpf mpf_div(struct mpf a, struct mpf b)
{
    mpf_assert(a, b);

    u8 E = a.exponent.bits;
    u8 M = a.mantissa.bits;
    struct mpf_type type = {E, M};

    if (mpf_isnan(a) || mpf_isnan(b))
        return mpf_nan(false, type, mpi_zero(M));

    bool sign = a.sign ^ b.sign;
    if (mpf_isinf(a) && mpf_isinf(b))
        return mpf_nan(false, type, mpi_zero(M));

    if (mpf_isinf(a))
        return mpf_inf(sign, type);

    if (mpf_isinf(b))
        return mpf_zero(sign, type);

    if (mpf_is_zero(a) && mpf_is_zero(b))
        return mpf_nan(false, type, mpi_zero(M));

    if (mpf_is_zero(a))
        return mpf_zero(sign, type);

    if (mpf_is_zero(b))
        return mpf_inf(sign, type);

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

    struct mpf_type type = {n.exponent.bits, n.mantissa.bits};
    return mpf_sub(trunc, mpf_one(type));
}

struct mpf mpf_ceil(struct mpf n)
{
    struct mpf trunc = mpf_trunc(n);
    if (n.sign || mpf_eq(n, trunc))
        return trunc;

    struct mpf_type type = {n.exponent.bits, n.mantissa.bits};
    return mpf_add(trunc, mpf_one(type));
}

struct mpf mpf_round(struct mpf n)
{
    struct mpf trunc = mpf_trunc(n);
    if (mpf_eq(n, trunc))
        return trunc;

    u8 E = n.exponent.bits;
    u8 M = n.mantissa.bits;

    struct mpi exponent = mpi_neg(mpi_one(E));
    struct mpi mantissa = mpi_one(M);
    struct mpf half = mpf_new(false, exponent, mantissa);

    struct mpf diff = mpf_sub(mpf_abs(n), mpf_abs(trunc));
    if (mpf_lt(diff, half))
        return trunc;

    struct mpf one = mpf_one((struct mpf_type){E, M});
    return n.sign ? mpf_sub(trunc, one) : mpf_add(trunc, one);
}

void mpf_memcpy(void *dst, struct mpf src)
{
    u8 E = src.exponent.bits;
    u8 M = src.mantissa.bits;
    bool fp80 = (E == 15 && M == 64);

    u8 fraction = M - !fp80;
    u8 bits = 1 + E + fraction;

    struct mpi result = mpi_zext(mpi_trunc(src.mantissa, fraction), bits);
    if (fp80 && mpf_is_special(src.exponent)) {
        result = mpi_or(result, mpi_shl_imm(mpi_one(bits), M - 1));
    }

    u64 mask = (u64(1) << E) - 1;
    u64 exponent = (mpi_to_u64(src.exponent) + (mask >> 1) + M - 1) & mask;

    if (mpf_is_special(src.exponent))
        exponent = mask;
    else if (mpf_is_zero(src))
        exponent = 0;

    result = mpi_or(result, mpi_shl_imm(mpi_new(0, exponent, bits), fraction));
    if (src.sign) {
        result = mpi_or(result, mpi_shl_imm(mpi_one(bits), bits - 1));
    }

    mpi_memcpy(dst, result);
}
