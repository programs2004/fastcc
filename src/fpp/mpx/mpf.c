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

static struct mpi mpf_special_exponent(u8 exponent)
{
    return mpi_ushr_imm(mpi_not(mpi_zero(exponent)), 1);
}

static bool mpf_is_zero(struct mpf n)
{
    return !mpf_isinf(n) && !mpi_usign(n.mantissa);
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
    exponent = mpi_sub_imm(exponent, shift);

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

struct mps mpf_to_mps(struct mpf n)
{
    struct mpi value = n.mantissa;

    i64 exponent = mpi_to_u64(n.exponent);
    if (exponent > 0) {
        value = mpi_zext(value, value.bits + exponent);
        value = mpi_shl_imm(value, exponent);
    } else {
        value = mpi_ushr_imm(value, -exponent);
        value = mpi_trunc(value, value.bits - exponent);
    }

    if (n.sign) {
        value = mpi_zext(value, value.bits + 1);
        value = mpi_neg(value);
    }

    return mps_new(value, n.sign);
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
        bool round = mpi_ugt(remain, half) || (mpi_ueq(remain, half) && mpi_usign(mpi_and_imm(mantissa, 1)));

        bool overflow;
        mantissa = mpi_uadd_ov_imm(mantissa, round, &overflow);

        mantissa = mpi_ushr_imm(mantissa, overflow);
        exponent = mpi_add_imm(exponent, shift + overflow);
    } else {
        u8 shift = M - mantissa.bits;
        mantissa = mpi_shl_imm(mpi_zext(mantissa, M), shift);
        exponent = mpi_sub_imm(exponent, shift);
    }

    if (mpi_sge(exponent, mpi_zext(mpf_special_exponent(E), max_exponents)))
        return mpf_inf(n.sign, type);

    if (mpi_slt(exponent, mpi_sext(mpi_shl_imm(mpi_one(E), E - 1), max_exponents)))
        return mpf_zero(n.sign, type);

    return mpf_new(n.sign, mpi_trunc(exponent, E), mpi_trunc(mantissa, M));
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
    exponent = mpi_sub_imm(exponent, M - shift);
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

bool mpf_signbit(struct mpf n)
{
    return n.sign;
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

bool mpf_one(struct mpf a, struct mpf b)
{
    if (mpf_isnan(a) || mpf_isnan(b))
        return false;

    return mpf_cmp(a, b) != 0;
}

bool mpf_uno(struct mpf a, struct mpf b)
{
    return mpf_isnan(a) || mpf_isnan(b);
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

    if (mpf_gt(a, b))
        return a;

    if (mpf_lt(a, b))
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

    if (mpf_lt(a, b))
        return a;

    if (mpf_gt(a, b))
        return b;

    return a.sign ? a : b;
}

struct mpf mpf_copysign(struct mpf a, struct mpf b)
{
    a.sign = b.sign;
    return a;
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

    u8 E = n.exponent.bits;
    u8 M = n.mantissa.bits;

    struct mpf one = mpf_new(false, mpi_zero(E), mpi_one(M));
    return mpf_sub(trunc, one);
}

struct mpf mpf_ceil(struct mpf n)
{
    struct mpf trunc = mpf_trunc(n);
    if (n.sign || mpf_eq(n, trunc))
        return trunc;

    u8 E = n.exponent.bits;
    u8 M = n.mantissa.bits;

    struct mpf one = mpf_new(false, mpi_zero(E), mpi_one(M));
    return mpf_add(trunc, one);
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

    struct mpf one = mpf_new(false, mpi_zero(E), mpi_one(M));
    return n.sign ? mpf_sub(trunc, one) : mpf_add(trunc, one);
}

void mpf_memcpy(void *dst, struct mpf src)
{
    u8 E = src.exponent.bits - 1;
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

static struct mpf mpd_to_mpf(bool sign, struct mpi exponent, struct mpi mantissa)
{
    struct mpf_type type = {exponent.bits, mantissa.bits};

    if (!mpi_usign(mantissa))
        return mpf_zero(sign, type);

    exponent = mpi_sext(exponent, 128);
    mantissa = mpi_zext(mantissa, 128);

    struct mpi numerator = mantissa;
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

    exponent = mpi_sub_imm(exponent, shift);
    exponent = mpi_add_imm(exponent, carry);

    struct mpi special = mpi_sub_imm(mpi_shl_imm(mpi_one(128), type.exponents - 1), 1);
    if (mpi_sge(exponent, special))
        return mpf_inf(sign, type);

    struct mpi minimum = mpi_neg(mpi_shl_imm(mpi_one(128), type.exponents - 1));
    if (mpi_slt(exponent, minimum))
        return mpf_zero(sign, type);

    exponent = mpi_trunc(exponent, type.exponents);
    return mpf_new(sign, exponent, mantissa);
}

static struct mpf dec_to_mpf(struct sv string, struct sv *endptr, struct mpf_type type)
{
    const char *p = string.data;
    const char *end = p + string.size;

    bool fraction = false;
    struct mpi mantissa = mpi_zero(type.mantissas);
    struct mpi exponent = mpi_zero(type.exponents);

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
            num = mpi_trunc(num, type.exponents);
            exponent = mpi_add(exponent, negative ? mpi_neg(num) : num);
        }
    }

    return mpd_to_mpf(false, exponent, mantissa);
}

static struct mpf hex_to_mpf(struct sv string, struct sv *endptr, struct mpf_type type)
{
    const char *p = string.data;
    const char *end = p + string.size;

    bool fraction = false;
    struct mpi mantissa = mpi_zero(type.mantissas);
    struct mpi exponent = mpi_zero(type.exponents);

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
        num = mpi_trunc(num, type.exponents);
        exponent = mpi_add(exponent, negative ? mpi_neg(num) : num);
    }

    return mpf_new(false, exponent, mantissa);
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
