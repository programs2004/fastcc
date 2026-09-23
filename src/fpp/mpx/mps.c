#include "mps.h"
#include "mpf.h"

#include <assert.h>
#include <inttypes.h>

#define mps_assert(a, b) assert((a).sign == (b).sign && (a).bits == (b).bits)

void mps_format(FFILE *ctx, va_list *arg)
{
    struct mps value = va_arg(*arg, struct mps);
    if (mps_sign(value) < 0) {
        fcc_putc(ctx, '-');
        value = mps_abs(value);
    }

    constexpr u64 base = 1000000000000000000;
    struct mps num = mps_signed(mps_resize(value, 128), false);

    struct mps a, b, c, d;
    a = mps_div_imm(num, base);
    b = mps_rem_imm(num, base);
    c = mps_div_imm(a, base);
    d = mps_rem_imm(a, base);

    if (!mps_sign(a)) {
        fcc_putf(ctx, "%" PRIu64, b.lo);
    } else if (!mps_sign(c)) {
        fcc_putf(ctx, "%" PRIu64, d.lo);
        fcc_putf(ctx, "%018" PRIu64, b.lo);
    } else {
        fcc_putf(ctx, "%" PRIu64, c.lo);
        fcc_putf(ctx, "%018" PRIu64, d.lo);
        fcc_putf(ctx, "%018" PRIu64, b.lo);
    }
}

struct mps mps_new(struct mpi n, bool sign)
{
    struct mps new = {
        .base = n,
        .sign = sign,
    };

    return new;
}

struct mps mps_one(u8 bits)
{
    return mps_new(mpi_one(bits), false);
}

struct mps mps_zero(u8 bits)
{
    return mps_new(mpi_zero(bits), false);
}

i64 mps_to_i64(struct mps n)
{
    n = mps_resize(n, 64);
    return n.lo;
}

struct mpf mps_to_mpf(struct mps n, struct mpf_type type)
{
    bool sign = mps_sign(n) < 0;
    struct mpi mantissa = mps_abs(n).base;
    struct mpi exponent = mpi_new(0, mantissa.bits - 1, type.exponents);
    return mpf_convert(mpf_new(sign, exponent, mantissa), type);
}

int mps_bits(struct mps n)
{
    int sign = mps_sign(n);
    if (!sign)
        return 1;

    if (sign > 0)
        return mpi_bits(n.base);

    struct mps not = mps_not(n);
    return mpi_bits(not.base) + 1;
}

int mps_sign(struct mps n)
{
    return n.sign ? mpi_ssign(n.base) : mpi_usign(n.base);
}

int mps_cmp(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return a.sign ? mpi_scmp(a.base, b.base) : mpi_ucmp(a.base, b.base);
}

bool mps_eq(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return a.sign ? mpi_seq(a.base, b.base) : mpi_ueq(a.base, b.base);
}

bool mps_ne(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return a.sign ? mpi_sne(a.base, b.base) : mpi_une(a.base, b.base);
}

bool mps_lt(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return a.sign ? mpi_slt(a.base, b.base) : mpi_ult(a.base, b.base);
}

bool mps_le(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return a.sign ? mpi_sle(a.base, b.base) : mpi_ule(a.base, b.base);
}

bool mps_gt(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return a.sign ? mpi_sgt(a.base, b.base) : mpi_ugt(a.base, b.base);
}

bool mps_ge(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return a.sign ? mpi_sge(a.base, b.base) : mpi_uge(a.base, b.base);
}

struct mps mps_abs(struct mps n)
{
    return mps_sign(n) < 0 ? mps_neg(n) : n;
}

struct mps mps_neg(struct mps n)
{
    return mps_new(mpi_neg(n.base), n.sign);
}

struct mps mps_not(struct mps n)
{
    return mps_new(mpi_not(n.base), n.sign);
}

struct mps mps_inc(struct mps n)
{
    return mps_new(mpi_inc(n.base), n.sign);
}

struct mps mps_dec(struct mps n)
{
    return mps_new(mpi_dec(n.base), n.sign);
}

struct mps mps_signed(struct mps n, bool sign)
{
    n.sign = sign;
    return n;
}

struct mps mps_resize(struct mps n, u8 bits)
{
    struct mpi result;
    if (bits < n.bits) {
        result = mpi_trunc(n.base, bits);
    } else if (n.sign) {
        result = mpi_sext(n.base, bits);
    } else {
        result = mpi_zext(n.base, bits);
    }

    return mps_new(result, n.sign);
}

struct mps mps_add(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mps_new(mpi_add(a.base, b.base), a.sign);
}

struct mps mps_add_imm(struct mps a, u64 imm)
{
    return mps_new(mpi_add_imm(a.base, imm), a.sign);
}

struct mps mps_sub(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mps_new(mpi_sub(a.base, b.base), a.sign);
}

struct mps mps_sub_imm(struct mps a, u64 imm)
{
    return mps_new(mpi_sub_imm(a.base, imm), a.sign);
}

struct mps mps_mul(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mps_new(mpi_mul(a.base, b.base), a.sign);
}

struct mps mps_mul_imm(struct mps a, u64 imm)
{
    return mps_new(mpi_mul_imm(a.base, imm), a.sign);
}

struct mps mps_div(struct mps a, struct mps b)
{
    mps_assert(a, b);
    struct mpi result = a.sign ? mpi_sdiv(a.base, b.base) : mpi_udiv(a.base, b.base);
    return mps_new(result, a.sign);
}

struct mps mps_div_imm(struct mps a, u64 imm)
{
    struct mpi result = a.sign ? mpi_sdiv_imm(a.base, imm) : mpi_udiv_imm(a.base, imm);
    return mps_new(result, a.sign);
}

struct mps mps_rem(struct mps a, struct mps b)
{
    mps_assert(a, b);
    struct mpi result = a.sign ? mpi_srem(a.base, b.base) : mpi_urem(a.base, b.base);
    return mps_new(result, a.sign);
}

struct mps mps_rem_imm(struct mps a, u64 imm)
{
    struct mpi result = a.sign ? mpi_srem_imm(a.base, imm) : mpi_urem_imm(a.base, imm);
    return mps_new(result, a.sign);
}

struct mps mps_and(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mps_new(mpi_and(a.base, b.base), a.sign);
}

struct mps mps_and_imm(struct mps a, u64 imm)
{
    return mps_new(mpi_and_imm(a.base, imm), a.sign);
}

struct mps mps_xor(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mps_new(mpi_xor(a.base, b.base), a.sign);
}

struct mps mps_xor_imm(struct mps a, u64 imm)
{
    return mps_new(mpi_xor_imm(a.base, imm), a.sign);
}

struct mps mps_or(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mps_new(mpi_or(a.base, b.base), a.sign);
}

struct mps mps_or_imm(struct mps a, u64 imm)
{
    return mps_new(mpi_or_imm(a.base, imm), a.sign);
}

struct mps mps_shl(struct mps a, struct mps b)
{
    return mps_new(mpi_shl(a.base, b.base), a.sign);
}

struct mps mps_shl_imm(struct mps n, u8 imm)
{
    return mps_new(mpi_shl_imm(n.base, imm), n.sign);
}

struct mps mps_shr(struct mps a, struct mps b)
{
    struct mpi result = a.sign ? mpi_sshr(a.base, b.base) : mpi_ushr(a.base, b.base);
    return mps_new(result, a.sign);
}

struct mps mps_shr_imm(struct mps n, u8 imm)
{
    struct mpi result = n.sign ? mpi_sshr_imm(n.base, imm) : mpi_ushr_imm(n.base, imm);
    return mps_new(result, n.sign);
}

struct mps mps_min(struct mps a, struct mps b)
{
    return mps_lt(a, b) ? a : b;
}

struct mps mps_max(struct mps a, struct mps b)
{
    return mps_gt(a, b) ? a : b;
}

struct mps mps_add_sat(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mps_new(a.sign ? mpi_sadd_sat(a.base, b.base) : mpi_uadd_sat(a.base, b.base), a.sign);
}

struct mps mps_add_sat_imm(struct mps a, u64 imm)
{
    return mps_new(a.sign ? mpi_sadd_sat_imm(a.base, imm) : mpi_uadd_sat_imm(a.base, imm), a.sign);
}

struct mps mps_sub_sat(struct mps a, struct mps b)
{
    mps_assert(a, b);
    return mps_new(a.sign ? mpi_ssub_sat(a.base, b.base) : mpi_usub_sat(a.base, b.base), a.sign);
}

struct mps mps_sub_sat_imm(struct mps a, u64 imm)
{
    return mps_new(a.sign ? mpi_ssub_sat_imm(a.base, imm) : mpi_usub_sat_imm(a.base, imm), a.sign);
}

struct mps mps_add_ov(struct mps a, struct mps b, bool *overflow)
{
    mps_assert(a, b);
    struct mpi result = a.sign ? mpi_sadd_ov(a.base, b.base, overflow) : mpi_uadd_ov(a.base, b.base, overflow);
    return mps_new(result, a.sign);
}

struct mps mps_add_ov_imm(struct mps a, u64 imm, bool *overflow)
{
    struct mpi result = a.sign ? mpi_sadd_ov_imm(a.base, imm, overflow) : mpi_uadd_ov_imm(a.base, imm, overflow);
    return mps_new(result, a.sign);
}

struct mps mps_sub_ov(struct mps a, struct mps b, bool *overflow)
{
    mps_assert(a, b);
    struct mpi result = a.sign ? mpi_ssub_ov(a.base, b.base, overflow) : mpi_usub_ov(a.base, b.base, overflow);
    return mps_new(result, a.sign);
}

struct mps mps_sub_ov_imm(struct mps a, u64 imm, bool *overflow)
{
    struct mpi result = a.sign ? mpi_ssub_ov_imm(a.base, imm, overflow) : mpi_usub_ov_imm(a.base, imm, overflow);
    return mps_new(result, a.sign);
}

struct mps mps_mul_ov(struct mps a, struct mps b, bool *overflow)
{
    mps_assert(a, b);
    struct mpi result = a.sign ? mpi_smul_ov(a.base, b.base, overflow) : mpi_umul_ov(a.base, b.base, overflow);
    return mps_new(result, a.sign);
}

struct mps mps_mul_ov_imm(struct mps a, u64 imm, bool *overflow)
{
    struct mpi result = a.sign ? mpi_smul_ov_imm(a.base, imm, overflow) : mpi_umul_ov_imm(a.base, imm, overflow);
    return mps_new(result, a.sign);
}

struct mps str_to_mps(struct sv string, struct sv *endptr, int base)
{
    struct mpi value = str_to_mpi(string, endptr, base);
    return mps_new(value, false);
}
