#include "mpf.h"

#include "mps.h"

#include "linux/minmax.h"

#include <assert.h>
#include <string.h>

#define mpf_assert(a, b) assert((a).exponent.size == (b).exponent.size && (a).mantissa.size == (b).mantissa.size)

static struct mpf mpf_unbiased(struct mpf n)
{
    size_t shift = mpi_to_u64(mpi_clz(n.mantissa));

    struct mpi exponent = mpi_umax(mpi_uextend(n.exponent, 64), u64_to_mpi(1));
    exponent = mpi_isub(exponent, mpi_uextend(mpi_smax_new(n.exponent.size), 64));
    exponent = mpi_isub_imm_u(exponent, shift);

    return (struct mpf){.sign = n.sign, .exponent = exponent, .mantissa = mpi_ishl_imm_u(n.mantissa, shift)};
}

static struct mpi mpf_jam(struct mpi n, size_t shift)
{
    struct mpi shifted = mpi_ushr_imm_u(n, shift);
    return mpi_bor_imm_u(shifted, mpi_ne(mpi_ishl_imm_u(shifted, shift), n));
}

static struct mpf mpf_biased(bool sign, struct mpi exponent, struct mpi mantissa, struct mpf_type type)
{
    exponent = mpi_iadd_imm_u(exponent, mpi_to_u64(mpi_smax_new(type.exponents)));
    struct mpf n = mpf_new(sign, exponent, mantissa);

    size_t M = type.mantissas;
    size_t N = n.mantissa.size;

    if (N <= M + 2) {
        n.mantissa = mpi_ishl_imm_u(mpi_uextend(n.mantissa, M + 2), M + 2 - N);
    } else {
        n.mantissa = mpi_ireduce(mpf_jam(n.mantissa, N - M - 2), M + 2);
    }

    if (mpi_slt_imm_u(n.exponent, 1)) {
        n.mantissa = mpf_jam(n.mantissa, min(zu(1 - mpi_to_u64(n.exponent)), M + 2));
        n.exponent = u64_to_mpi(1);
    }

    return n;
}

static struct mpf mpf_rounding(struct mpf n, struct mpf_type type)
{
    size_t E = type.exponents;
    size_t M = type.mantissas;

    struct mpi exponent = n.exponent;
    struct mpi mantissa = n.mantissa;

    bool guard = mpi_to_u64(mantissa) & 2;
    bool sticky = mpi_to_u64(mantissa) & 1;

    mantissa = mpi_ireduce(mpi_ushr_imm_u(mantissa, 2), M);
    bool odd = mpi_to_u64(mantissa) & 1;

    if (guard && (odd || sticky)) {
        mantissa = mpi_iadd_imm_u(mantissa, 1);
        if (!mpi_usign(mantissa)) {
            mantissa = mpi_smin_new(M);
            exponent = mpi_iadd_imm_u(exponent, 1);
        }
    }

    if (mpi_ult(mantissa, mpi_smin_new(M)))
        return mpf_new(n.sign, mpi_umin_new(E), mantissa);

    if (mpi_sge(exponent, mpi_uextend(mpi_umax_new(E), 64)))
        return mpf_inf(n.sign, type);

    return mpf_new(n.sign, mpi_ireduce(exponent, E), mantissa);
}

static struct mpi mpf_quiet_bit(struct mpf_type type)
{
    return mpi_uextend(mpi_smin_new(type.mantissas - 1), type.mantissas);
}

static struct mpf mpf_quiet(struct mpf n)
{
    struct mpi mantissa = mpi_bor(n.mantissa, mpf_quiet_bit(mpf_typeof(n)));
    return mpf_new(n.sign, n.exponent, mantissa);
}

static struct mpf mpf_unit(bool sign, struct mpf_type type)
{
    return mpf_new(sign, mpi_smax_new(type.exponents), mpi_smin_new(type.mantissas));
}

static struct mpf mpf_nan_payload(bool sign, bool signaling, struct mpf_type type, struct mpi payload)
{
    size_t M = type.mantissas;
    if (payload.size > M - 2)
        payload = mpi_ireduce(payload, M - 2);

    struct mpi mantissa = mpi_uextend(payload, M);
    if (!signaling) {
        mantissa = mpi_bor(mantissa, mpf_quiet_bit(type));
    }

    if (!mpi_usign(mantissa)) {
        mantissa = mpi_uextend(mpi_smin_new(M - 2), M);
    }

    mantissa = mpi_bor(mantissa, mpi_smin_new(M));
    return mpf_new(sign, mpi_umax_new(type.exponents), mantissa);
}

static struct mpi mpf_quotient(struct mpi quotient, struct mpi remainder, struct mpi divisor)
{
    int half = mpi_ucmp(remainder, mpi_isub(divisor, remainder));
    bool sticky = half != 0 && mpi_usign(remainder);
    return mpi_bor_imm_u(mpi_ishl_imm_u(quotient, 2), (half >= 0) << 1 | sticky);
}

static struct mpf mpf_add_unbiased(struct mpf a, struct mpf b, struct mpf_type type)
{
    if (mpi_slt(a.exponent, b.exponent))
        swap(a, b);

    size_t M = a.mantissa.size;
    struct mpi lhs = mpi_ishl_imm_u(mpi_uextend(a.mantissa, M + 4), 3);
    struct mpi rhs = mpi_ishl_imm_u(mpi_uextend(b.mantissa, M + 4), 3);
    struct mpi aligned = mpf_jam(rhs, mpi_to_u64(mpi_isub(a.exponent, b.exponent)));

    bool sign = a.sign;
    struct mpi mantissa;

    if (a.sign == b.sign) {
        mantissa = mpi_iadd(lhs, aligned);
    } else if (mpi_uge(lhs, aligned)) {
        mantissa = mpi_isub(lhs, aligned);
    } else {
        sign = b.sign;
        mantissa = mpi_isub(aligned, lhs);
    }

    if (!mpi_usign(mantissa))
        return f64_to_mpf(0.0, type);

    struct mpi exponent = mpi_iadd_imm_u(a.exponent, 1);
    return mpf_rounding(mpf_biased(sign, exponent, mantissa, type), type);
}

struct mpf_type mpf_typeof(struct mpf n)
{
    return (struct mpf_type){n.exponent.size, n.mantissa.size};
}

struct mpf mpf_new(bool sign, struct mpi exponent, struct mpi mantissa)
{
    if (mpi_sgt_imm_u(exponent, 1)) {
        size_t shift = min(mpi_to_u64(mpi_clz(mantissa)), mpi_to_u64(mpi_isub_imm_u(exponent, 1)));
        exponent = mpi_isub_imm_u(exponent, shift);
        mantissa = mpi_ishl_imm_u(mantissa, shift);
    }

    return (struct mpf){.sign = sign, .exponent = exponent, .mantissa = mantissa};
}

struct mpf mpf_inf(bool sign, struct mpf_type type)
{
    return mpf_new(sign, mpi_umax_new(type.exponents), mpi_smin_new(type.mantissas));
}

struct mpf mpf_min_normal(struct mpf_type type)
{
    return mpf_new(false, mpi_new(type.exponents, 1, 0), mpi_smin_new(type.mantissas));
}

struct mpf mpf_nan(bool sign, struct mpf_type type, struct mpi payload)
{
    return mpf_nan_payload(sign, false, type, payload);
}

struct mpf mpf_nans(bool sign, struct mpf_type type, struct mpi payload)
{
    return mpf_nan_payload(sign, true, type, payload);
}

f32 mpf_to_f32(struct mpf n)
{
    n = mpf_convert(n, mpf_f32);

    f32 result;
    mpf_memcpy(&result, n);

    return result;
}

f64 mpf_to_f64(struct mpf n)
{
    n = mpf_convert(n, mpf_f64);

    f64 result;
    mpf_memcpy(&result, n);

    return result;
}

struct mpf f64_to_mpf(f64 n, struct mpf_type type)
{
    u64 bits;
    memcpy(&bits, &n, sizeof(bits));

    struct mpf value = mpi_to_mpf(u64_to_mpi(bits), mpf_f64);
    return mpf_convert(value, type);
}

static struct mpi mpf_to_mpu(struct mpf n, size_t size)
{
    if (mpf_isnan(n) || n.sign)
        return mpi_umin_new(size);

    if (mpf_isinf(n))
        return mpi_umax_new(size);

    size_t M = n.mantissa.size;
    n = mpf_unbiased(n);

    s64 exponent = mps_to_s64(mps_new(n.exponent, true));
    if (exponent >= s64(size))
        return mpi_umax_new(size);

    s64 shift = exponent - s64(M - 1);
    struct mpi value = mpi_uextend(n.mantissa, max(M, size));

    if (shift > 0) {
        value = mpi_ishl_imm_u(value, shift);
    } else {
        value = mpi_ushr_imm_u(value, -shift);
    }

    return mpi_ireduce(value, size);
}

struct mpi mpf_to_mpi(struct mpf n)
{
    size_t E = n.exponent.size;
    size_t M = n.mantissa.size;
    bool fp80 = (E == 15 && M == 64);

    size_t fraction = M - !fp80;
    size_t bits = 1 + E + fraction;

    struct mpi result = mpi_uextend(mpi_ireduce(n.mantissa, fraction), bits);
    result = mpi_bor(result, mpi_ishl_imm_u(mpi_uextend(n.exponent, bits), fraction));

    if (n.sign)
        result = mpi_bor(result, mpi_smin_new(bits));

    return result;
}

struct mpf mpi_to_mpf(struct mpi n, struct mpf_type type)
{
    bool fp80 = (type.exponents == 15 && type.mantissas == 64);
    size_t fraction = type.mantissas - !fp80;
    assert(n.size == 1 + type.exponents + fraction);

    struct mpi exponent = mpi_ireduce(mpi_ushr_imm_u(n, fraction), type.exponents);
    struct mpi mantissa = mpi_uextend(mpi_ireduce(n, fraction), type.mantissas);

    if (!fp80 && mpi_usign(exponent))
        mantissa = mpi_bor(mantissa, mpi_smin_new(type.mantissas));

    bool sign = mpi_to_u64(mpi_ushr_imm_u(n, n.size - 1));
    return mpf_new(sign, exponent, mantissa);
}

struct mps mpf_to_mps(struct mpf n, size_t size, bool sign)
{
    if (!sign)
        return mps_new(mpf_to_mpu(n, size), false);

    struct mpi value = mpf_to_mpu(mpf_abs(n), size);
    if (n.sign)
        return mps_new(mpi_ineg(mpi_umin(value, mpi_smin_new(size))), true);

    return mps_new(mpi_umin(value, mpi_smax_new(size)), true);
}

struct mpf mps_to_mpf(struct mps n, struct mpf_type type)
{
    struct mpi magnitude = mps_abs(n).mpi;
    struct mpi exponent = u64_to_mpi(magnitude.size - 1);
    struct mpf result = mpf_rounding(mpf_biased(false, exponent, magnitude, type), type);
    return mps_sign(n) < 0 ? mpf_neg(result) : result;
}

int mpf_sign(struct mpf n)
{
    if (mpf_iszero(n))
        return 0;

    return n.sign ? -1 : 1;
}

bool mpf_signbit(struct mpf n)
{
    return n.sign;
}

bool mpf_isinf(struct mpf n)
{
    return mpi_eq(n.exponent, mpi_umax_new(n.exponent.size)) && mpi_eq(n.mantissa, mpi_smin_new(n.mantissa.size));
}

bool mpf_isnan(struct mpf n)
{
    return mpi_eq(n.exponent, mpi_umax_new(n.exponent.size)) && mpi_ne(n.mantissa, mpi_smin_new(n.mantissa.size));
}

bool mpf_isfinite(struct mpf n)
{
    return mpi_ne(n.exponent, mpi_umax_new(n.exponent.size));
}

bool mpf_isnormal(struct mpf n)
{
    return mpi_usign(n.exponent) && mpf_isfinite(n);
}

bool mpf_issubnormal(struct mpf n)
{
    return !mpi_usign(n.exponent) && mpi_usign(n.mantissa);
}

bool mpf_iszero(struct mpf n)
{
    return !mpi_usign(n.exponent) && !mpi_usign(n.mantissa);
}

bool mpf_issignaling(struct mpf n)
{
    return mpf_isnan(n) && !mpi_usign(mpi_band(n.mantissa, mpf_quiet_bit(mpf_typeof(n))));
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

struct mps mpf_ilogb(struct mpf n)
{
    return mps_new(mpf_unbiased(n).exponent, true);
}

struct mpf mpf_scalbn(struct mpf n, struct mps exponent)
{
    if (mpf_isnan(n))
        return mpf_quiet(n);

    if (mpf_isinf(n) || mpf_iszero(n))
        return n;

    struct mpf_type type = mpf_typeof(n);
    n = mpf_unbiased(n);
    n.exponent = mpi_iadd(n.exponent, exponent.mpi);
    return mpf_rounding(mpf_biased(n.sign, n.exponent, n.mantissa, type), type);
}

struct mpf mpf_abs(struct mpf n)
{
    return mpf_new(false, n.exponent, n.mantissa);
}

struct mpf mpf_neg(struct mpf n)
{
    return mpf_new(!n.sign, n.exponent, n.mantissa);
}

struct mpf mpf_ceil(struct mpf n)
{
    struct mpf trunc = mpf_trunc(n);
    if (n.sign || !mpf_isfinite(n) || mpf_oeq(n, trunc))
        return trunc;

    return mpf_add(trunc, mpf_unit(false, mpf_typeof(n)));
}

struct mpf mpf_floor(struct mpf n)
{
    struct mpf trunc = mpf_trunc(n);
    if (!n.sign || !mpf_isfinite(n) || mpf_oeq(n, trunc))
        return trunc;

    return mpf_add(trunc, mpf_unit(true, mpf_typeof(n)));
}

struct mpf mpf_round(struct mpf n)
{
    struct mpf trunc = mpf_trunc(n);

    s64 M = n.mantissa.size;
    s64 exponent = mps_to_s64(mpf_ilogb(n));

    if (!mpf_isfinite(n) || exponent < -1 || exponent >= M - 1)
        return trunc;

    struct mpi half = mpi_ushr_imm_u(n.mantissa, M - 2 - exponent);
    if (!(mpi_to_u64(half) & 1))
        return trunc;

    return mpf_add(trunc, mpf_unit(n.sign, mpf_typeof(n)));
}

struct mpf mpf_trunc(struct mpf n)
{
    if (mpf_isnan(n))
        return mpf_quiet(n);

    s64 M = n.mantissa.size;
    s64 exponent = mps_to_s64(mpf_ilogb(n));

    if (mpf_isinf(n) || exponent >= M - 1)
        return n;

    if (exponent < 0)
        return f64_to_mpf(n.sign ? -0.0 : 0.0, mpf_typeof(n));

    size_t bits = M - 1 - exponent;
    n.mantissa = mpi_ishl_imm_u(mpi_ushr_imm_u(n.mantissa, bits), bits);
    return n;
}

struct mpf mpf_convert(struct mpf n, struct mpf_type type)
{
    size_t M = type.mantissas;
    if (n.exponent.size == type.exponents && n.mantissa.size == M)
        return n;

    if (mpf_isinf(n))
        return mpf_inf(n.sign, type);

    if (mpf_isnan(n)) {
        struct mpi mantissa;
        if (M < n.mantissa.size) {
            mantissa = mpi_ireduce(mpi_ushr_imm_u(n.mantissa, n.mantissa.size - M), M);
        } else {
            mantissa = mpi_ishl_imm_u(mpi_uextend(n.mantissa, M), M - n.mantissa.size);
        }

        return mpf_quiet(mpf_new(n.sign, mpi_umax_new(type.exponents), mantissa));
    }

    n = mpf_unbiased(n);
    return mpf_rounding(mpf_biased(n.sign, n.exponent, n.mantissa, type), type);
}

static struct mpf mpf_greater(struct mpf a, struct mpf b)
{
    if (mpf_iszero(a) && mpf_iszero(b))
        return !a.sign ? a : b;

    return mpf_ogt(a, b) ? a : b;
}

static struct mpf mpf_lesser(struct mpf a, struct mpf b)
{
    if (mpf_iszero(a) && mpf_iszero(b))
        return a.sign ? a : b;

    return mpf_olt(a, b) ? a : b;
}

struct mpf mpf_maxnum(struct mpf a, struct mpf b)
{
    if (mpf_issignaling(a))
        return mpf_quiet(a);

    if (mpf_issignaling(b))
        return mpf_quiet(b);

    if (mpf_isnan(a))
        return b;

    if (mpf_isnan(b))
        return a;

    return mpf_greater(a, b);
}

struct mpf mpf_minnum(struct mpf a, struct mpf b)
{
    if (mpf_issignaling(a))
        return mpf_quiet(a);

    if (mpf_issignaling(b))
        return mpf_quiet(b);

    if (mpf_isnan(a))
        return b;

    if (mpf_isnan(b))
        return a;

    return mpf_lesser(a, b);
}

struct mpf mpf_maximum(struct mpf a, struct mpf b)
{
    if (mpf_isnan(a))
        return mpf_quiet(a);

    if (mpf_isnan(b))
        return mpf_quiet(b);

    return mpf_greater(a, b);
}

struct mpf mpf_minimum(struct mpf a, struct mpf b)
{
    if (mpf_isnan(a))
        return mpf_quiet(a);

    if (mpf_isnan(b))
        return mpf_quiet(b);

    return mpf_lesser(a, b);
}

struct mpf mpf_maximumnum(struct mpf a, struct mpf b)
{
    if (mpf_isnan(a) && mpf_isnan(b))
        return mpf_quiet(b);

    if (mpf_isnan(a))
        return b;

    if (mpf_isnan(b))
        return a;

    return mpf_greater(a, b);
}

struct mpf mpf_minimumnum(struct mpf a, struct mpf b)
{
    if (mpf_isnan(a) && mpf_isnan(b))
        return mpf_quiet(b);

    if (mpf_isnan(a))
        return b;

    if (mpf_isnan(b))
        return a;

    return mpf_lesser(a, b);
}

struct mpf mpf_copysign(struct mpf a, struct mpf b)
{
    return mpf_new(b.sign, a.exponent, a.mantissa);
}

int mpf_cmp(struct mpf a, struct mpf b)
{
    if (mpf_iszero(a) && mpf_iszero(b))
        return 0;

    if (a.sign != b.sign)
        return a.sign ? -1 : 1;

    int cmp = mpi_ucmp(a.exponent, b.exponent) ?: mpi_ucmp(a.mantissa, b.mantissa);
    return a.sign ? -cmp : cmp;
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
    return !mpf_one(a, b);
}

bool mpf_une(struct mpf a, struct mpf b)
{
    return !mpf_oeq(a, b);
}

bool mpf_ugt(struct mpf a, struct mpf b)
{
    return !mpf_ole(a, b);
}

bool mpf_uge(struct mpf a, struct mpf b)
{
    return !mpf_olt(a, b);
}

bool mpf_ult(struct mpf a, struct mpf b)
{
    return !mpf_oge(a, b);
}

bool mpf_ule(struct mpf a, struct mpf b)
{
    return !mpf_ogt(a, b);
}

bool mpf_uno(struct mpf a, struct mpf b)
{
    return !mpf_ord(a, b);
}

struct mpf mpf_add(struct mpf a, struct mpf b)
{
    mpf_assert(a, b);

    size_t M = a.mantissa.size;
    struct mpf_type type = mpf_typeof(a);

    if (mpf_isnan(a) || mpf_isnan(b))
        return mpf_quiet(mpf_isnan(a) ? a : b);

    if (mpf_isinf(a) && mpf_isinf(b) && a.sign != b.sign)
        return mpf_nan(false, type, mpi_umin_new(M));

    if (mpf_isinf(a) || mpf_isinf(b))
        return mpf_isinf(a) ? a : b;

    if (mpf_iszero(a) && mpf_iszero(b))
        return !a.sign ? a : b;

    if (mpf_iszero(a))
        return b;

    if (mpf_iszero(b))
        return a;

    return mpf_add_unbiased(mpf_unbiased(a), mpf_unbiased(b), type);
}

struct mpf mpf_sub(struct mpf a, struct mpf b)
{
    if (mpf_isnan(b))
        return mpf_add(a, b);

    return mpf_add(a, mpf_neg(b));
}

struct mpf mpf_mul(struct mpf a, struct mpf b)
{
    mpf_assert(a, b);

    size_t M = a.mantissa.size;
    struct mpf_type type = mpf_typeof(a);

    if (mpf_isnan(a) || mpf_isnan(b))
        return mpf_quiet(mpf_isnan(a) ? a : b);

    if (mpf_isinf(a) && mpf_iszero(b))
        return mpf_nan(false, type, mpi_umin_new(M));

    if (mpf_iszero(a) && mpf_isinf(b))
        return mpf_nan(false, type, mpi_umin_new(M));

    if (mpf_isinf(a) || mpf_isinf(b))
        return mpf_inf(a.sign ^ b.sign, type);

    if (mpf_iszero(a) || mpf_iszero(b))
        return f64_to_mpf(a.sign ^ b.sign ? -0.0 : 0.0, type);

    a = mpf_unbiased(a);
    b = mpf_unbiased(b);

    struct mpi lo = mpi_imul(a.mantissa, b.mantissa);
    struct mpi hi = mpi_umulhi(a.mantissa, b.mantissa);

    struct mpi mantissa = mpi_ishl_imm_u(mpi_uextend(hi, M + 3), 3);
    mantissa = mpi_bor(mantissa, mpi_uextend(mpf_jam(lo, M - 3), M + 3));

    struct mpi exponent = mpi_iadd_imm_u(mpi_iadd(a.exponent, b.exponent), 1);
    return mpf_rounding(mpf_biased(a.sign ^ b.sign, exponent, mantissa, type), type);
}

struct mpf mpf_div(struct mpf a, struct mpf b)
{
    mpf_assert(a, b);

    size_t M = a.mantissa.size;
    struct mpf_type type = mpf_typeof(a);

    if (mpf_isnan(a) || mpf_isnan(b))
        return mpf_quiet(mpf_isnan(a) ? a : b);

    if (mpf_isinf(a) && mpf_isinf(b))
        return mpf_nan(false, type, mpi_umin_new(M));

    if (mpf_iszero(a) && mpf_iszero(b))
        return mpf_nan(false, type, mpi_umin_new(M));

    if (mpf_isinf(a) || mpf_iszero(b))
        return mpf_inf(a.sign ^ b.sign, type);

    if (mpf_isinf(b) || mpf_iszero(a))
        return f64_to_mpf(a.sign ^ b.sign ? -0.0 : 0.0, type);

    a = mpf_unbiased(a);
    b = mpf_unbiased(b);

    struct mpi dividend = mpi_ishl_imm_u(mpi_uextend(a.mantissa, M * 2), M);
    struct mpi divisor = mpi_uextend(b.mantissa, M * 2);

    struct mpi quotient, remainder;
    mpi_udivrem(dividend, divisor, &quotient, &remainder);

    struct mpi exponent = mpi_isub(a.exponent, b.exponent);
    struct mpi mantissa = mpi_ireduce(mpf_quotient(quotient, remainder, divisor), M + 3);
    return mpf_rounding(mpf_biased(a.sign ^ b.sign, exponent, mantissa, type), type);
}

struct mpf mpf_fma(struct mpf a, struct mpf b, struct mpf c)
{
    mpf_assert(a, b);
    mpf_assert(b, c);

    size_t M = a.mantissa.size;
    struct mpf_type type = mpf_typeof(a);

    if (mpf_iszero(a) || mpf_iszero(b))
        return mpf_add(mpf_mul(a, b), c);

    if (!mpf_isfinite(a) || !mpf_isfinite(b))
        return mpf_add(mpf_mul(a, b), c);

    if (!mpf_isfinite(c))
        return mpf_isnan(c) ? mpf_quiet(c) : c;

    if (mpf_iszero(c))
        return mpf_mul(a, b);

    a = mpf_unbiased(a);
    b = mpf_unbiased(b);
    c = mpf_unbiased(c);

    struct mpf product = {
        .sign = a.sign ^ b.sign,
        .exponent = mpi_iadd_imm_u(mpi_iadd(a.exponent, b.exponent), 1),
        .mantissa = mpi_imul(mpi_uextend(a.mantissa, M * 2), mpi_uextend(b.mantissa, M * 2)),
    };

    c.mantissa = mpi_ishl_imm_u(mpi_uextend(c.mantissa, M * 2), M);
    return mpf_add_unbiased(product, c, type);
}

void mpf_memcpy(void *dst, struct mpf src)
{
    struct mpi bits = mpf_to_mpi(src);
    mpi_memcpy(dst, bits);
}

// note: 10 * 2^60 fits in u64, so a decimal carry or remainder never overflows.
#define MPD_SHIFT 60

// note: a halfway point between two binary128 subnormals has -emin + p + floor((emin + 1) * log10(2)) = 11563 significant digits,
//       so the digits beyond them only decide the sticky bit.
#define MPD_DIGITS 11563

struct mpd {
    bool sticky;
    s64 exponent;
    size_t count;
    u8 digits[MPD_DIGITS];
};

static void mpd_trim(struct mpd *n)
{
    while (n->count && !n->digits[n->count - 1])
        n->count--;
}

static u64 mpd_digit(struct mpd *n, size_t index)
{
    return index < n->count ? n->digits[index] : 0;
}

static void mpd_shl(struct mpd *n, size_t shift)
{
    while (shift) {
        size_t rhs = min(shift, zu(MPD_SHIFT));
        shift -= rhs;

        u64 carry = 0;
        for (size_t i = n->count; i > 0; i--) {
            u64 value = (u64(n->digits[i - 1]) << rhs) + carry;
            n->digits[i - 1] = value % 10;
            carry = value / 10;
        }

        size_t extra = 0;
        for (u64 i = carry; i > 0; i /= 10)
            extra++;

        size_t count = min(n->count + extra, zu(MPD_DIGITS));
        for (size_t i = count - extra; i < n->count; i++) {
            n->sticky |= n->digits[i] != 0;
        }

        memmove(&n->digits[extra], n->digits, count - extra);
        for (size_t i = extra; i > 0; i--) {
            n->digits[i - 1] = carry % 10;
            carry /= 10;
        }

        n->count = count;
        n->exponent += s64(extra);
        mpd_trim(n);
    }
}

static void mpd_shr(struct mpd *n, size_t shift)
{
    while (shift) {
        size_t rhs = min(shift, zu(MPD_SHIFT));
        shift -= rhs;

        size_t i = 0;
        u64 mask = (u64(1) << rhs) - 1;

        u64 borrow = 0;
        while (!(borrow >> rhs)) {
            borrow = borrow * 10 + mpd_digit(n, i++);
        }

        size_t count = 0;
        n->exponent -= s64(i) - 1;

        while (borrow || i < n->count) {
            u8 digit = borrow >> rhs;
            borrow &= mask;

            if (count < MPD_DIGITS) {
                n->digits[count++] = digit;
            } else {
                n->sticky |= digit != 0;
            }

            borrow = borrow * 10 + mpd_digit(n, i++);
        }

        n->count = count;
        mpd_trim(n);
    }
}

static s64 mpd_frexp(struct mpd *n)
{
    s64 exponent = 0;
    while (n->exponent > 0) {
        size_t shift = zu(n->exponent) * 3;
        mpd_shr(n, shift);
        exponent += s64(shift);
    }

    while (n->exponent < 0 || n->digits[0] < 5) {
        size_t shift = 1;
        if (n->exponent < 0) {
            shift = zu(-n->exponent) * 3;
        }

        mpd_shl(n, shift);
        exponent -= s64(shift);
    }

    return exponent;
}

static s64 str_to_exponent(struct sv string)
{
    const char *p = string.data;
    const char *end = p + string.size;

    bool negative = *p == '-';
    if (*p == '+' || *p == '-')
        p++;

    s64 exponent = 0;
    while (p < end) {
        if (*p != '\'') {
            int digit = *p - '0';
            exponent = min(exponent * 10 + digit, s64(INT32_MAX));
        }

        p++;
    }

    return negative ? -exponent : exponent;
}

static struct mpd str_to_mpd(struct sv string)
{
    const char *p = string.data;
    const char *end = p + string.size;

    struct mpd n;
    n.sticky = false;
    n.count = 0;
    n.exponent = 0;

    bool fraction = false;
    while (p < end) {
        if (*p == '\'') {
            p++;
            continue;
        }

        if (*p == '.') {
            p++;
            fraction = true;
            continue;
        }

        if (*p < '0' || *p > '9')
            break;

        u8 digit = *p++ - '0';
        if (!n.count && !digit) {
            if (fraction)
                n.exponent--;

            continue;
        }

        if (n.count < MPD_DIGITS) {
            n.digits[n.count++] = digit;
        } else {
            n.sticky |= digit != 0;
        }

        if (!fraction)
            n.exponent++;
    }

    if (p < end) {
        p++;
        n.exponent += str_to_exponent(sv_new(p, end - p));
    }

    mpd_trim(&n);
    return n;
}

static struct mpf mpd_to_mpf(struct mpd *n, struct mpf_type type)
{
    if (!n->count)
        return f64_to_mpf(0.0, type);

    s64 limit = s64(mpi_to_u64(mpi_umax_new(type.exponents)) + type.mantissas);
    s64 k = n->exponent - 1;

    if (k * 3 >= limit)
        return mpf_inf(false, type);

    if (k * 3 + 3 <= -limit)
        return f64_to_mpf(0.0, type);

    s64 exponent = mpd_frexp(n);
    mpd_shl(n, type.mantissas + 1);

    struct mpi mantissa = mpi_umin_new(type.mantissas + 2);
    for (size_t i = 0; i < zu(n->exponent); i++) {
        mantissa = mpi_imul_imm_u(mantissa, 10);
        mantissa = mpi_iadd_imm_u(mantissa, mpd_digit(n, i));
    }

    bool sticky = n->sticky || n->count > zu(n->exponent);
    mantissa = mpi_bor_imm_u(mpi_ishl_imm_u(mantissa, 1), sticky);
    return mpf_rounding(mpf_biased(false, u64_to_mpi(exponent - 1), mantissa, type), type);
}

static struct mpf hex_to_mpf(struct sv string, struct mpf_type type)
{
    const char *p = string.data;
    const char *end = p + string.size;

    bool sticky = false;
    bool fraction = false;

    s64 exponent = 0;
    struct mpi mantissa = mpi_umin_new(type.mantissas + 5);

    while (p < end) {
        if (*p == '\'') {
            p++;
            continue;
        }

        if (*p == '.') {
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

        if (mpi_ilog2(mantissa) < s32(type.mantissas)) {
            mantissa = mpi_ishl_imm_u(mantissa, 4);
            mantissa = mpi_bor_imm_u(mantissa, digit);
            if (fraction)
                exponent -= 4;
        } else {
            sticky |= digit != 0;
            if (!fraction)
                exponent += 4;
        }

        p++;
    }

    if (p < end) {
        p++;
        exponent += str_to_exponent(sv_new(p, end - p));
    }

    if (!mpi_usign(mantissa))
        return f64_to_mpf(0.0, type);

    mantissa = mpi_bor_imm_u(mpi_ishl_imm_u(mantissa, 1), sticky);
    exponent += mantissa.size - 2;
    return mpf_rounding(mpf_biased(false, u64_to_mpi(exponent), mantissa, type), type);
}

struct mpf str_to_mpf(struct sv string, struct mpf_type type)
{
    const char *p = string.data;
    const char *end = p + string.size;

    bool sign = p < end && *p == '-';
    if (p < end && (*p == '+' || *p == '-'))
        p++;

    if (end - p >= 2 && p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        p += 2;
        struct mpf result = hex_to_mpf(sv_new(p, end - p), type);
        return sign ? mpf_neg(result) : result;
    }

    struct mpd decimal = str_to_mpd(sv_new(p, end - p));
    struct mpf result = mpd_to_mpf(&decimal, type);
    return sign ? mpf_neg(result) : result;
}
