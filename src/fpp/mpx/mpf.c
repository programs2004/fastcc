#include "mpf.h"
#include "mps.h"

#include "minmax.h"

#include <assert.h>
#include <ctype.h>
#include <string.h>

#define mpf_assert(a, b) assert((a).exponent.bits == (b).exponent.bits && (a).mantissa.bits == (b).mantissa.bits)

static struct mpi mpf_payload(struct mpf n, u8 mantissa)
{
    u8 payload = n.mantissa.bits - 2;
    return mpi_zext(mpi_trunc(n.mantissa, min(payload, mantissa)), mantissa);
}

static struct mpi mpf_special_exponent(struct mpf_type type)
{
    return mpi_smin_value(type.exponents);
}

static struct mpi mpf_subnormal_exponent(struct mpf_type type)
{
    return mpi_add_imm(mpf_special_exponent(type), 2);
}

static bool mpf_is_special(struct mpf n)
{
    struct mpf_type type = {n.exponent.bits, n.mantissa.bits};
    return mpi_ueq(n.exponent, mpf_special_exponent(type));
}

struct mpf mpf_new(bool sign, struct mpi exponent, struct mpi mantissa)
{
    struct mpf n = {.sign = sign, .exponent = exponent, .mantissa = mantissa};

    if (mpf_is_special(n))
        return n;

    struct mpf_type type = {exponent.bits, mantissa.bits};
    struct mpi minimum = mpf_subnormal_exponent(type);

    if (mpi_slt(exponent, minimum)) {
        struct mpi shift = mpi_sub(minimum, exponent);
        n.exponent = minimum;
        n.mantissa = mpi_ushr(mantissa, shift);
    }

    if (mpi_sgt(exponent, minimum)) {
        struct mpi shift = mpi_trunc(mpi_clz(mantissa), type.exponents);
        shift = mpi_umin(shift, mpi_sub(exponent, minimum));

        n.exponent = mpi_sub(exponent, shift);
        n.mantissa = mpi_shl(mantissa, shift);
    }

    if (!mpi_usign(n.mantissa)) {
        n.exponent = mpi_zero(type.exponents);
    }

    return n;
}

f64 mpf_to_f64(struct mpf n)
{
    n = mpf_convert(n, mpf_f64);

    f64 result;
    mpf_memcpy(&result, n);

    return result;
}

struct mps mpf_to_mps(struct mpf n)
{
    struct mpi value = n.mantissa;

    i64 exponent = mpi_to_u64(mpi_sext(n.exponent, 64));
    exponent -= value.bits - 1;

    if (exponent > 0) {
        value = mpi_zext(value, value.bits + exponent);
        value = mpi_shl_imm(value, exponent);
    } else {
        value = mpi_ushr_imm(value, -exponent);
    }

    if (n.sign) {
        value = mpi_zext(value, value.bits + 1);
        value = mpi_neg(value);
    }

    return mps_new(value, n.sign);
}

struct mpf mpf_convert(struct mpf n, struct mpf_type type)
{
    if (mpf_isnan(n)) {
        struct mpi payload = mpf_payload(n, type.mantissas);
        return mpf_issignaling(n) ? mpf_nans(n.sign, type, payload) : mpf_nan(n.sign, type, payload);
    }

    if (mpf_isinf(n))
        return mpf_inf(n.sign, type);

    if (mpf_iszero(n))
        return mpf_zero(n.sign, type);

    struct mpi exponent = n.exponent;
    struct mpi mantissa = n.mantissa;

    if (mantissa.bits < type.mantissas) {
        mantissa = mpi_zext(mantissa, type.mantissas);
        mantissa = mpi_shl_imm(mantissa, type.mantissas - n.mantissa.bits);
    }

    if (mantissa.bits > type.mantissas) {
        u8 shift = mantissa.bits - type.mantissas;
        struct mpi quotient = mpi_ushr_imm(mantissa, shift);
        struct mpi remainder = mpi_trunc(mantissa, shift);
        mantissa = mpi_trunc(quotient, type.mantissas);

        struct mpi half = mpi_shl_imm(mpi_one(shift), shift - 1);
        bool round = mpi_ugt(remainder, half) || (mpi_ueq(remainder, half) && mpi_usign(mpi_and_imm(mantissa, 1)));

        bool overflow;
        mantissa = mpi_uadd_ov_imm(mantissa, round, &overflow);

        if (overflow) {
            mantissa = mpi_shl_imm(mpi_one(type.mantissas), type.mantissas - 1);
            exponent = mpi_inc(exponent);
        }
    }

    if (exponent.bits < type.exponents) {
        exponent = mpi_sext(exponent, type.exponents);
    }

    if (exponent.bits > type.exponents) {
        struct mpi maximum = mpi_sext(mpi_smax_value(type.exponents), exponent.bits);
        struct mpi minimum = mpi_sext(mpf_subnormal_exponent(type), exponent.bits);

        if (mpi_sgt(exponent, maximum))
            return mpf_inf(n.sign, type);

        if (mpi_slt(exponent, minimum)) {
            struct mpi shift = mpi_sub(minimum, exponent);
            exponent = minimum;
            mantissa = mpi_ushr(mantissa, shift);
        }

        exponent = mpi_trunc(exponent, type.exponents);
    }

    return mpf_new(n.sign, exponent, mantissa);
}

struct mpf mpf_inf(bool sign, struct mpf_type type)
{
    return mpf_new(sign, mpf_special_exponent(type), mpi_zero(type.mantissas));
}

struct mpf mpf_zero(bool sign, struct mpf_type type)
{
    return mpf_new(sign, mpi_zero(type.exponents), mpi_zero(type.mantissas));
}

struct mpf mpf_min_normal(struct mpf_type type)
{
    struct mpi exponent = mpf_subnormal_exponent(type);
    struct mpi mantissa = mpi_shl_imm(mpi_one(type.mantissas), type.mantissas - 1);
    return mpf_new(false, exponent, mantissa);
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

    return mpf_new(sign, mpf_special_exponent(type), result);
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
    if (mpf_iszero(n))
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

    if (mpf_isnan(n) || mpf_signbit(n))
        return mpf_nan(false, type, mpi_zero(M));

    if (mpf_isinf(n) || mpf_iszero(n))
        return n;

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

    if (mpf_iszero(a) && mpf_iszero(b))
        return mpf_zero(a.sign && b.sign, type);

    if (mpf_iszero(a))
        return b;

    if (mpf_iszero(b))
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
        return mpf_iszero(b) ? mpf_nan(false, type, mpi_zero(M)) : mpf_inf(sign, type);

    if (mpf_isinf(b))
        return mpf_iszero(a) ? mpf_nan(false, type, mpi_zero(M)) : mpf_inf(sign, type);

    if (mpf_iszero(a) || mpf_iszero(b))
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

    if (mpf_iszero(a) && mpf_iszero(b))
        return mpf_nan(false, type, mpi_zero(M));

    if (mpf_iszero(a))
        return mpf_zero(sign, type);

    if (mpf_iszero(b))
        return mpf_inf(sign, type);

    struct mpi mantissa = mpi_udiv(mpi_shl_imm(mpi_zext(a.mantissa, M * 2), M), mpi_zext(b.mantissa, M * 2));
    struct mpi exponent = mpi_sub(a.exponent, b.exponent);

    u8 shift = mpi_bits(mantissa) - M;
    exponent = mpi_add_imm(exponent, shift - 1);
    mantissa = mpi_trunc(mpi_ushr_imm(mantissa, shift), M);
    return mpf_new(sign, exponent, mantissa);
}

static int mpf_cmp(struct mpf a, struct mpf b)
{
    int s1 = mpf_sign(a);
    int s2 = mpf_sign(b);

    if (s1 != s2)
        return s1 - s2;

    if (mpf_isinf(a) && mpf_isinf(b))
        return 0;

    if (mpf_isinf(a))
        return s1;

    if (mpf_isinf(b))
        return -s2;

    int cmp = mpi_scmp(a.exponent, b.exponent) ?: mpi_ucmp(a.mantissa, b.mantissa);
    return a.sign ? -cmp : cmp;
}

bool mpf_isinf(struct mpf n)
{
    return mpf_is_special(n) && !mpi_usign(n.mantissa);
}

bool mpf_isnan(struct mpf n)
{
    return mpf_is_special(n) && mpi_usign(n.mantissa);
}

bool mpf_isfinite(struct mpf n)
{
    return !mpf_isinf(n) && !mpf_isnan(n);
}

bool mpf_isnormal(struct mpf n)
{
    if (mpf_isinf(n) || mpf_isnan(n) || mpf_iszero(n))
        return false;

    return !mpf_issubnormal(n);
}

bool mpf_issubnormal(struct mpf n)
{
    if (mpf_isinf(n) || mpf_isnan(n) || mpf_iszero(n))
        return false;

    struct mpf_type type = {n.exponent.bits, n.mantissa.bits};
    struct mpi exponent = mpf_subnormal_exponent(type);

    return mpi_ueq(n.exponent, exponent) && mpi_usign(mpi_clz(n.mantissa));
}

bool mpf_iszero(struct mpf n)
{
    return !mpf_isinf(n) && !mpi_usign(n.mantissa);
}

bool mpf_issignaling(struct mpf n)
{
    if (!mpf_isnan(n))
        return false;

    struct mpi mantissa = mpi_ushr_imm(n.mantissa, n.mantissa.bits - 2);
    return !mpi_usign(mantissa);
}

bool mpf_isfpclass(struct mpf n, enum mpf_fpclass mask)
{
    if (mpf_issignaling(n))
        return mask & MPF_FPCLASS_SNAN;

    if (mpf_isnan(n))
        return mask & MPF_FPCLASS_QNAN;

    if (mpf_isinf(n))
        return mask & (n.sign ? MPF_FPCLASS_NINF : MPF_FPCLASS_PINF);

    if (mpf_isnormal(n))
        return mask & (n.sign ? MPF_FPCLASS_NNORMAL : MPF_FPCLASS_PNORMAL);

    if (mpf_issubnormal(n))
        return mask & (n.sign ? MPF_FPCLASS_NSUBNORMAL : MPF_FPCLASS_PSUBNORMAL);

    return mask & (n.sign ? MPF_FPCLASS_NZERO : MPF_FPCLASS_PZERO);
}

bool mpf_signbit(struct mpf n)
{
    return n.sign;
}

bool mpf_oeq(struct mpf a, struct mpf b)
{
    return mpf_ord(a, b) && mpf_cmp(a, b) == 0;
}

bool mpf_one(struct mpf a, struct mpf b)
{
    return mpf_ord(a, b) && mpf_cmp(a, b) != 0;
}

bool mpf_ogt(struct mpf a, struct mpf b)
{
    return mpf_ord(a, b) && mpf_cmp(a, b) > 0;
}

bool mpf_oge(struct mpf a, struct mpf b)
{
    return mpf_ord(a, b) && mpf_cmp(a, b) >= 0;
}

bool mpf_olt(struct mpf a, struct mpf b)
{
    return mpf_ord(a, b) && mpf_cmp(a, b) < 0;
}

bool mpf_ole(struct mpf a, struct mpf b)
{
    return mpf_ord(a, b) && mpf_cmp(a, b) <= 0;
}

bool mpf_ord(struct mpf a, struct mpf b)
{
    return !mpf_isnan(a) && !mpf_isnan(b);
}

bool mpf_ueq(struct mpf a, struct mpf b)
{
    return mpf_uno(a, b) || mpf_oeq(a, b);
}

bool mpf_une(struct mpf a, struct mpf b)
{
    return mpf_uno(a, b) || mpf_one(a, b);
}

bool mpf_ugt(struct mpf a, struct mpf b)
{
    return mpf_uno(a, b) || mpf_ogt(a, b);
}

bool mpf_uge(struct mpf a, struct mpf b)
{
    return mpf_uno(a, b) || mpf_oge(a, b);
}

bool mpf_ult(struct mpf a, struct mpf b)
{
    return mpf_uno(a, b) || mpf_olt(a, b);
}

bool mpf_ule(struct mpf a, struct mpf b)
{
    return mpf_uno(a, b) || mpf_ole(a, b);
}

bool mpf_uno(struct mpf a, struct mpf b)
{
    return !mpf_ord(a, b);
}

struct mpf mpf_maxnum(struct mpf a, struct mpf b)
{
    if (mpf_isnan(a))
        return b;

    if (mpf_isnan(b))
        return a;

    return mpf_maximum(a, b);
}

struct mpf mpf_minnum(struct mpf a, struct mpf b)
{
    if (mpf_isnan(a))
        return b;

    if (mpf_isnan(b))
        return a;

    return mpf_minimum(a, b);
}

struct mpf mpf_maximum(struct mpf a, struct mpf b)
{
    if (mpf_isnan(a))
        return b;

    if (mpf_isnan(b))
        return a;

    if (mpf_isinf(a))
        return a.sign ? b : a;

    if (mpf_isinf(b))
        return b.sign ? a : b;

    if (mpf_ogt(a, b))
        return a;

    if (mpf_olt(a, b))
        return b;

    return !a.sign ? a : b;
}

struct mpf mpf_minimum(struct mpf a, struct mpf b)
{
    if (mpf_isnan(a))
        return b;

    if (mpf_isnan(b))
        return a;

    if (mpf_isinf(a))
        return a.sign ? a : b;

    if (mpf_isinf(b))
        return b.sign ? b : a;

    if (mpf_olt(a, b))
        return a;

    if (mpf_ogt(a, b))
        return b;

    return a.sign ? a : b;
}

struct mpf mpf_copysign(struct mpf a, struct mpf b)
{
    a.sign = b.sign;
    return a;
}

struct mpf mpf_fma(struct mpf a, struct mpf b, struct mpf c)
{
    mpf_assert(a, b);
    mpf_assert(a, c);

    u8 E = a.exponent.bits;
    u8 M = a.mantissa.bits;
    struct mpf_type type = {E, M};

    if (mpf_isnan(a) || mpf_isnan(b) || mpf_isnan(c))
        return mpf_nan(false, type, mpi_zero(M));

    bool sign = a.sign ^ b.sign;
    if (mpf_isinf(a) || mpf_isinf(b)) {
        if (mpf_iszero(a) || mpf_iszero(b))
            return mpf_nan(false, type, mpi_zero(M));

        if (mpf_isinf(c) && c.sign != sign)
            return mpf_nan(false, type, mpi_zero(M));

        return mpf_inf(sign, type);
    }

    if (mpf_isinf(c))
        return c;

    if (mpf_iszero(a) || mpf_iszero(b))
        return mpf_iszero(c) ? mpf_zero(sign & c.sign, type) : c;

    struct mpf_type wide = {E + 2, M * 2};
    struct mpi mantissa = mpi_mul(mpi_zext(a.mantissa, wide.mantissas), mpi_zext(b.mantissa, wide.mantissas));
    struct mpi exponent = mpi_add(mpi_sext(a.exponent, wide.exponents), mpi_sext(b.exponent, wide.exponents));

    struct mpf product = mpf_new(sign, mpi_inc(exponent), mantissa);
    return mpf_convert(mpf_add(product, mpf_convert(c, wide)), type);
}

struct mpf mpf_trunc(struct mpf n)
{
    if (mpf_isnan(n) || mpf_isinf(n) || mpf_iszero(n))
        return n;

    u8 E = n.exponent.bits;
    u8 M = n.mantissa.bits;

    struct mpi exponent = mpi_sext(n.exponent, E + 1);
    if (mpi_ssign(exponent) < 0)
        return mpf_zero(n.sign, (struct mpf_type){E, M});

    struct mpi shift = mpi_add_imm(mpi_neg(exponent), M - 1);
    if (mpi_ssign(shift) <= 0)
        return n;

    struct mpi mantissa = mpi_shl(mpi_ushr(n.mantissa, shift), shift);
    return mpf_new(n.sign, n.exponent, mantissa);
}

struct mpf mpf_floor(struct mpf n)
{
    struct mpf trunc = mpf_trunc(n);
    if (!n.sign || mpf_oeq(n, trunc))
        return trunc;

    u8 E = n.exponent.bits;
    u8 M = n.mantissa.bits;

    struct mpf one = mpf_new(false, mpi_zero(E), mpi_shl_imm(mpi_one(M), M - 1));
    return mpf_sub(trunc, one);
}

struct mpf mpf_ceil(struct mpf n)
{
    struct mpf trunc = mpf_trunc(n);
    if (n.sign || mpf_oeq(n, trunc))
        return trunc;

    u8 E = n.exponent.bits;
    u8 M = n.mantissa.bits;

    struct mpf one = mpf_new(false, mpi_zero(E), mpi_shl_imm(mpi_one(M), M - 1));
    return mpf_add(trunc, one);
}

struct mpf mpf_round(struct mpf n)
{
    struct mpf trunc = mpf_trunc(n);
    if (mpf_oeq(n, trunc))
        return trunc;

    u8 E = n.exponent.bits;
    u8 M = n.mantissa.bits;

    struct mpi exponent = mpi_neg(mpi_one(E));
    struct mpi mantissa = mpi_shl_imm(mpi_one(M), M - 1);
    struct mpf half = mpf_new(false, exponent, mantissa);

    struct mpf diff = mpf_sub(mpf_abs(n), mpf_abs(trunc));
    if (mpf_olt(diff, half))
        return trunc;

    struct mpf one = mpf_new(false, mpi_zero(E), mantissa);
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
    if (fp80 && mpf_is_special(src)) {
        result = mpi_or(result, mpi_shl_imm(mpi_one(bits), M - 1));
    }

    u64 mask = (u64(1) << E) - 1;
    u64 exponent = (mpi_to_u64(src.exponent) + (mask >> 1)) & mask;

    if (mpf_is_special(src))
        exponent = mask;
    else if (mpf_iszero(src) || mpf_issubnormal(src))
        exponent = 0;

    result = mpi_or(result, mpi_shl_imm(mpi_new(0, exponent, bits), fraction));
    if (src.sign) {
        result = mpi_or(result, mpi_shl_imm(mpi_one(bits), bits - 1));
    }

    mpi_memcpy(dst, result);
}

static struct mpi mpi_pow5(struct mpi n)
{
    struct mpi mul = mpi_one(128);
    struct mpi num = mpi_new(0, 5, 128);

    while (mpi_usign(n)) {
        if (mpi_usign(mpi_and_imm(n, 1))) {
            mul = mpi_mul(mul, num);
        }

        num = mpi_mul(num, num);
        n = mpi_ushr_imm(n, 1);
    }

    return mul;
}

static struct mpf mpd_to_mpf(bool sign, struct mpi exponent, struct mpi mantissa, struct mpf_type type)
{
    if (!mpi_usign(mantissa))
        return mpf_zero(sign, type);

    struct mpi numerator = mpi_zext(mantissa, 128);
    struct mpi denominator = mpi_one(128);

    struct mpi pow5 = mpi_pow5(mpi_abs(exponent));
    if (mpi_ssign(exponent) >= 0) {
        numerator = mpi_mul(numerator, pow5);
    } else {
        denominator = pow5;
    }

    int numerators = mpi_bits(numerator);
    int denominators = mpi_bits(denominator);

    int scale = numerators - denominators;
    if (scale >= 0) {
        scale -= mpi_ult(numerator, mpi_shl_imm(denominator, scale));
    } else {
        scale -= mpi_ult(mpi_shl_imm(numerator, -scale), denominator);
    }

    int shift = (type.mantissas - 1) - scale;
    if (shift >= 0) {
        numerator = mpi_shl_imm(numerator, shift);
    } else {
        denominator = mpi_shl_imm(denominator, -shift);
    }

    struct mpi quotient = mpi_udiv(numerator, denominator);
    struct mpi remainder = mpi_urem(numerator, denominator);
    mantissa = mpi_trunc(quotient, type.mantissas);

    int cmp = mpi_ucmp(remainder, mpi_sub(denominator, remainder));
    bool round = cmp > 0 || (cmp == 0 && mpi_usign(mpi_and_imm(mantissa, 1)));

    bool carry;
    mantissa = mpi_uadd_ov_imm(mantissa, round, &carry);

    if (carry) {
        mantissa = mpi_shl_imm(mpi_one(type.mantissas), type.mantissas - 1);
    }

    exponent = mpi_add_imm(exponent, scale + carry);
    return mpf_convert(mpf_new(sign, exponent, mantissa), type);
}

static struct mpf dec_to_mpf(struct sv string, struct sv *endptr, struct mpf_type type)
{
    const char *p = string.data;
    const char *end = p + string.size;

    bool fraction = false;
    struct mpi mantissa = mpi_zero(type.mantissas);
    struct mpi exponent = mpi_zero(type.exponents + 1);

    while (p < end) {
        if (*p == '\'') {
            p++;
            continue;
        }

        if (*p == '.' && !fraction) {
            p++;
            fraction = true;
            continue;
        }

        if ('0' <= *p && *p <= '9') {
            mantissa = mpi_mul_imm(mantissa, 10);
            mantissa = mpi_add_imm(mantissa, *p++ - '0');

            if (fraction) {
                exponent = mpi_dec(exponent);
            }

            continue;
        }

        break;
    }

    *endptr = sv_new(p, end - p);
    if (p < end && (*p == 'e' || *p == 'E')) {
        p++;

        bool negative = p < end && *p == '-';
        if (p < end && (*p == '+' || *p == '-'))
            p++;

        if (p < end && *p >= '0' && *p <= '9') {
            struct mpi num = str_to_mpi(sv_new(p, end - p), endptr, 10);
            num = mpi_trunc(num, exponent.bits);
            exponent = mpi_add(exponent, negative ? mpi_neg(num) : num);
        }
    }

    return mpd_to_mpf(false, exponent, mantissa, type);
}

static struct mpf hex_to_mpf(struct sv string, struct sv *endptr, struct mpf_type type)
{
    const char *p = string.data;
    const char *end = p + string.size;

    bool fraction = false;
    struct mpi mantissa = mpi_zero(type.mantissas);
    struct mpi exponent = mpi_zero(type.exponents + 1);

    while (p < end) {
        if (*p == '\'') {
            p++;
            continue;
        }

        if (*p == '.' && !fraction) {
            p++;
            fraction = true;
            continue;
        }

        int digit;
        if (*p >= '0' && *p <= '9')
            digit = *p - '0';
        else if (*p >= 'a' && *p <= 'f')
            digit = *p - 'a' + 10;
        else if (*p >= 'A' && *p <= 'F')
            digit = *p - 'A' + 10;
        else
            break;

        mantissa = mpi_shl_imm(mantissa, 4);
        mantissa = mpi_or_imm(mantissa, digit);

        if (fraction) {
            exponent = mpi_sub_imm(exponent, 4);
        }

        p++;
    }

    *endptr = sv_new(p, end - p);
    if (p < end && (*p == 'p' || *p == 'P')) {
        p++;

        bool negative = p < end && *p == '-';
        if (p < end && (*p == '+' || *p == '-'))
            p++;

        struct mpi num = str_to_mpi(sv_new(p, end - p), endptr, 10);
        num = mpi_trunc(num, exponent.bits);
        exponent = mpi_add(exponent, negative ? mpi_neg(num) : num);
    }

    exponent = mpi_add_imm(exponent, type.mantissas - 1);
    return mpf_convert(mpf_new(false, exponent, mantissa), type);
}

struct mpf str_to_mpf(struct sv string, struct sv *endptr, struct mpf_type type)
{
    const char *p = string.data;
    const char *end = p + string.size;

    bool sign = p < end && *p == '-';
    if (p < end && (*p == '+' || *p == '-'))
        p++;

    *endptr = sv_new(p, end - p);
    if (end - p >= 2 && p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        p += 2;
        struct mpf result = hex_to_mpf(sv_new(p, end - p), endptr, type);
        return sign ? mpf_neg(result) : result;
    }

    struct mpf result = dec_to_mpf(*endptr, endptr, type);
    return sign ? mpf_neg(result) : result;
}
