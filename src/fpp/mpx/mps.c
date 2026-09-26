#include "mps.h"

#include <assert.h>

#define mps_assert(a, b) assert((a).sign == (b).sign && (a).size == (b).size)

struct mps mps_new(struct mpi n, bool sign)
{
    return (struct mps){.mpi = n, .sign = sign};
}

struct mps mps_max_new(size_t size, bool sign)
{
    return mps_new(sign ? mpi_smax_new(size) : mpi_umax_new(size), sign);
}

struct mps mps_min_new(size_t size, bool sign)
{
    return mps_new(sign ? mpi_smin_new(size) : mpi_umin_new(size), sign);
}

s64 mps_to_s64(struct mps n)
{
    if (n.size < 64)
        n = mps_extend(n, 64);

    return n.lo;
}

struct mps s64_to_mps(s64 n)
{
    return mps_new(u64_to_mpi(n), true);
}

u64 mps_to_u64(struct mps n)
{
    return n.lo;
}

struct mps u64_to_mps(u64 n)
{
    return mps_new(u64_to_mpi(n), false);
}

int mps_log2(struct mps n)
{
    assert(mps_sign(n) >= 0);
    return mpi_ilog2(n.mpi);
}

int mps_sign(struct mps n)
{
    return n.sign ? mpi_ssign(n.mpi) : mpi_usign(n.mpi);
}

struct mps mps_abs(struct mps n)
{
    return mps_new(n.sign ? mpi_iabs(n.mpi) : n.mpi, n.sign);
}

struct mps mps_neg(struct mps n)
{
    return mps_new(mpi_ineg(n.mpi), n.sign);
}

struct mps mps_not(struct mps n)
{
    return mps_new(mpi_bnot(n.mpi), n.sign);
}

struct mps mps_signed(struct mps n, bool sign)
{
    return mps_new(n.mpi, sign);
}

struct mps mps_extend(struct mps n, size_t size)
{
    return mps_new(n.sign ? mpi_sextend(n.mpi, size) : mpi_uextend(n.mpi, size), n.sign);
}

struct mps mps_reduce(struct mps n, size_t size)
{
    return mps_new(mpi_ireduce(n.mpi, size), n.sign);
}

struct mps mps_max(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mps_new(a.sign ? mpi_smax(a.mpi, b.mpi) : mpi_umax(a.mpi, b.mpi), a.sign);
}

struct mps mps_min(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mps_new(a.sign ? mpi_smin(a.mpi, b.mpi) : mpi_umin(a.mpi, b.mpi), a.sign);
}

struct mps mps_add_sat(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mps_new(a.sign ? mpi_sadd_sat(a.mpi, b.mpi) : mpi_uadd_sat(a.mpi, b.mpi), a.sign);
}

struct mps mps_sub_sat(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mps_new(a.sign ? mpi_ssub_sat(a.mpi, b.mpi) : mpi_usub_sat(a.mpi, b.mpi), a.sign);
}

int mps_cmp(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return a.sign ? mpi_scmp(a.mpi, b.mpi) : mpi_ucmp(a.mpi, b.mpi);
}

int mps_cmp_imm_s(struct mps n, s64 imm)
{
    return n.sign ? mpi_scmp_imm_s(n.mpi, imm) : mpi_ucmp_imm_s(n.mpi, imm);
}

int mps_cmp_imm_u(struct mps n, u64 imm)
{
    return n.sign ? mpi_scmp_imm_u(n.mpi, imm) : mpi_ucmp_imm_u(n.mpi, imm);
}

bool mps_eq(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mpi_eq(a.mpi, b.mpi);
}

bool mps_eq_imm_s(struct mps n, s64 imm)
{
    return mpi_eq_imm_s(n.mpi, imm);
}

bool mps_eq_imm_u(struct mps n, u64 imm)
{
    return mpi_eq_imm_u(n.mpi, imm);
}

bool mps_ne(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mpi_ne(a.mpi, b.mpi);
}

bool mps_ne_imm_s(struct mps n, s64 imm)
{
    return mpi_ne_imm_s(n.mpi, imm);
}

bool mps_ne_imm_u(struct mps n, u64 imm)
{
    return mpi_ne_imm_u(n.mpi, imm);
}

bool mps_lt(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return a.sign ? mpi_slt(a.mpi, b.mpi) : mpi_ult(a.mpi, b.mpi);
}

bool mps_lt_imm_s(struct mps n, s64 imm)
{
    return n.sign ? mpi_slt_imm_s(n.mpi, imm) : mpi_ult_imm_s(n.mpi, imm);
}

bool mps_lt_imm_u(struct mps n, u64 imm)
{
    return n.sign ? mpi_slt_imm_u(n.mpi, imm) : mpi_ult_imm_u(n.mpi, imm);
}

bool mps_ge(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return a.sign ? mpi_sge(a.mpi, b.mpi) : mpi_uge(a.mpi, b.mpi);
}

bool mps_ge_imm_s(struct mps n, s64 imm)
{
    return n.sign ? mpi_sge_imm_s(n.mpi, imm) : mpi_uge_imm_s(n.mpi, imm);
}

bool mps_ge_imm_u(struct mps n, u64 imm)
{
    return n.sign ? mpi_sge_imm_u(n.mpi, imm) : mpi_uge_imm_u(n.mpi, imm);
}

bool mps_gt(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return a.sign ? mpi_sgt(a.mpi, b.mpi) : mpi_ugt(a.mpi, b.mpi);
}

bool mps_gt_imm_s(struct mps n, s64 imm)
{
    return n.sign ? mpi_sgt_imm_s(n.mpi, imm) : mpi_ugt_imm_s(n.mpi, imm);
}

bool mps_gt_imm_u(struct mps n, u64 imm)
{
    return n.sign ? mpi_sgt_imm_u(n.mpi, imm) : mpi_ugt_imm_u(n.mpi, imm);
}

bool mps_le(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return a.sign ? mpi_sle(a.mpi, b.mpi) : mpi_ule(a.mpi, b.mpi);
}

bool mps_le_imm_s(struct mps n, s64 imm)
{
    return n.sign ? mpi_sle_imm_s(n.mpi, imm) : mpi_ule_imm_s(n.mpi, imm);
}

bool mps_le_imm_u(struct mps n, u64 imm)
{
    return n.sign ? mpi_sle_imm_u(n.mpi, imm) : mpi_ule_imm_u(n.mpi, imm);
}

struct mps mps_add(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mps_new(mpi_iadd(a.mpi, b.mpi), a.sign);
}

struct mps mps_add_imm_s(struct mps a, s64 imm)
{
    return mps_new(mpi_iadd_imm_s(a.mpi, imm), a.sign);
}

struct mps mps_add_imm_u(struct mps a, u64 imm)
{
    return mps_new(mpi_iadd_imm_u(a.mpi, imm), a.sign);
}

struct mps mps_sub(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mps_new(mpi_isub(a.mpi, b.mpi), a.sign);
}

struct mps mps_sub_imm_s(struct mps a, s64 imm)
{
    return mps_new(mpi_isub_imm_s(a.mpi, imm), a.sign);
}

struct mps mps_sub_imm_u(struct mps a, u64 imm)
{
    return mps_new(mpi_isub_imm_u(a.mpi, imm), a.sign);
}

struct mps mps_mul(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mps_new(mpi_imul(a.mpi, b.mpi), a.sign);
}

struct mps mps_mul_imm_s(struct mps a, s64 imm)
{
    return mps_new(mpi_imul_imm_s(a.mpi, imm), a.sign);
}

struct mps mps_mul_imm_u(struct mps a, u64 imm)
{
    return mps_new(mpi_imul_imm_u(a.mpi, imm), a.sign);
}

struct mps mps_mulhi(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mps_new(a.sign ? mpi_smulhi(a.mpi, b.mpi) : mpi_umulhi(a.mpi, b.mpi), a.sign);
}

struct mps mps_div(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mps_new(a.sign ? mpi_sdiv(a.mpi, b.mpi) : mpi_udiv(a.mpi, b.mpi), a.sign);
}

struct mps mps_div_imm_s(struct mps a, s64 imm)
{
    return mps_new(a.sign ? mpi_sdiv_imm_s(a.mpi, imm) : mpi_udiv_imm_s(a.mpi, imm), a.sign);
}

struct mps mps_div_imm_u(struct mps a, u64 imm)
{
    return mps_new(a.sign ? mpi_sdiv_imm_u(a.mpi, imm) : mpi_udiv_imm_u(a.mpi, imm), a.sign);
}

struct mps mps_rem(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mps_new(a.sign ? mpi_srem(a.mpi, b.mpi) : mpi_urem(a.mpi, b.mpi), a.sign);
}

struct mps mps_rem_imm_s(struct mps a, s64 imm)
{
    return mps_new(a.sign ? mpi_srem_imm_s(a.mpi, imm) : mpi_urem_imm_s(a.mpi, imm), a.sign);
}

struct mps mps_rem_imm_u(struct mps a, u64 imm)
{
    return mps_new(a.sign ? mpi_srem_imm_u(a.mpi, imm) : mpi_urem_imm_u(a.mpi, imm), a.sign);
}

struct mps mps_and(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mps_new(mpi_band(a.mpi, b.mpi), a.sign);
}

struct mps mps_and_imm_s(struct mps a, s64 imm)
{
    return mps_new(mpi_band_imm_s(a.mpi, imm), a.sign);
}

struct mps mps_and_imm_u(struct mps a, u64 imm)
{
    return mps_new(mpi_band_imm_u(a.mpi, imm), a.sign);
}

struct mps mps_or(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mps_new(mpi_bor(a.mpi, b.mpi), a.sign);
}

struct mps mps_or_imm_s(struct mps a, s64 imm)
{
    return mps_new(mpi_bor_imm_s(a.mpi, imm), a.sign);
}

struct mps mps_or_imm_u(struct mps a, u64 imm)
{
    return mps_new(mpi_bor_imm_u(a.mpi, imm), a.sign);
}

struct mps mps_xor(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mps_new(mpi_bxor(a.mpi, b.mpi), a.sign);
}

struct mps mps_xor_imm_s(struct mps a, s64 imm)
{
    return mps_new(mpi_bxor_imm_s(a.mpi, imm), a.sign);
}

struct mps mps_xor_imm_u(struct mps a, u64 imm)
{
    return mps_new(mpi_bxor_imm_u(a.mpi, imm), a.sign);
}

struct mps mps_shl(struct mps a, struct mps b)
{
    return mps_new(mpi_ishl(a.mpi, b.mpi), a.sign);
}

struct mps mps_shl_imm_s(struct mps n, s64 imm)
{
    return mps_new(mpi_ishl_imm_s(n.mpi, imm), n.sign);
}

struct mps mps_shl_imm_u(struct mps n, u64 imm)
{
    return mps_new(mpi_ishl_imm_u(n.mpi, imm), n.sign);
}

struct mps mps_shr(struct mps a, struct mps b)
{
    return mps_new(a.sign ? mpi_sshr(a.mpi, b.mpi) : mpi_ushr(a.mpi, b.mpi), a.sign);
}

struct mps mps_shr_imm_s(struct mps n, s64 imm)
{
    return mps_new(n.sign ? mpi_sshr_imm_s(n.mpi, imm) : mpi_ushr_imm_s(n.mpi, imm), n.sign);
}

struct mps mps_shr_imm_u(struct mps n, u64 imm)
{
    return mps_new(n.sign ? mpi_sshr_imm_u(n.mpi, imm) : mpi_ushr_imm_u(n.mpi, imm), n.sign);
}

struct mps mps_add_overflow(struct mps a, struct mps b, bool *overflow)
{
    mps_assert(a, b);
    return mps_new(a.sign ? mpi_sadd_overflow(a.mpi, b.mpi, overflow) : mpi_uadd_overflow(a.mpi, b.mpi, overflow),
                   a.sign);
}

struct mps mps_sub_overflow(struct mps a, struct mps b, bool *overflow)
{
    mps_assert(a, b);
    return mps_new(a.sign ? mpi_ssub_overflow(a.mpi, b.mpi, overflow) : mpi_usub_overflow(a.mpi, b.mpi, overflow),
                   a.sign);
}

struct mps mps_mul_overflow(struct mps a, struct mps b, bool *overflow)
{
    mps_assert(a, b);
    return mps_new(a.sign ? mpi_smul_overflow(a.mpi, b.mpi, overflow) : mpi_umul_overflow(a.mpi, b.mpi, overflow),
                   a.sign);
}

void mps_divrem(struct mps a, struct mps b, struct mps *q, struct mps *r)
{
    mps_assert(a, b);

    struct mpi quotient, remainder;
    if (a.sign)
        mpi_sdivrem(a.mpi, b.mpi, &quotient, &remainder);
    else
        mpi_udivrem(a.mpi, b.mpi, &quotient, &remainder);

    *q = mps_new(quotient, a.sign);
    *r = mps_new(remainder, a.sign);
}

static void mpi_put(FFILE *stream, struct mpi n)
{
    struct mpi q, r;
    mpi_udivrem(n, mpi_new(n.size, 10, 0), &q, &r);

    if (mpi_usign(q))
        mpi_put(stream, q);

    fcc_putc(stream, '0' + mpi_to_u64(r));
}

void mps_format(FFILE *stream, va_list *pvlist)
{
    auto n = va_arg(*pvlist, struct mps);
    if (mps_sign(n) < 0) {
        n = mps_neg(n);
        fcc_putc(stream, '-');
    }

    struct mpi value = n.mpi;
    if (value.size < 4)
        value = mpi_uextend(value, 4);

    mpi_put(stream, value);
}

struct mpf mps_to_mpf(struct mps n, struct mpf_type type)
{
    bool sign = mps_sign(n) < 0;
    struct mpi mantissa = mps_abs(n).mpi;
    struct mpi exponent = mpi_new(type.exponents, mantissa.size - 1, 0);
    return mpf_convert(mpf_new(sign, exponent, mantissa), type);
}

struct mps str_to_mps(struct sv string, struct sv *endptr, int base)
{
    if (!sv_empty(string)) {
        char c = string.data[0];
        if (c == '+') {
            struct mpi value = str_to_mpi(sv_slice(string, 1, string.size), endptr, base);
            return mps_new(value, true);
        }

        if (c == '-') {
            struct mpi value = str_to_mpi(sv_slice(string, 1, string.size), endptr, base);
            return mps_new(mpi_ineg(value), true);
        }
    }

    struct mpi value = str_to_mpi(string, endptr, base);
    return mps_new(value, false);
}
