#include "mps.h"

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

    struct mps num = mps_signed(mps_resize(value, 128), false);
    struct mpi base_bits = mpi_new(0, 1000000000000000000, 128);
    struct mps base = mps_new(base_bits, false);

    struct mps a, b, c, d;
    a = mps_div(num, base);
    b = mps_rem(num, base);
    c = mps_div(a, base);
    d = mps_rem(a, base);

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

struct mps svtomps(struct sv string, struct sv *endptr, int base)
{
    struct mpi value = svtompi(string, endptr, base);
    return mps_new(value, false);
}

struct mps mps_new(struct mpi value, u1 sign)
{
    struct mps new = {
        .base = value,
        .sign = sign,
    };

    return new;
}

i64 mps_i64(struct mps value)
{
    value = mps_resize(value, 64);
    return value.lo;
}

u64 mps_u64(struct mps value)
{
    return value.lo;
}

int mps_bits(struct mps value)
{
    int sign = mps_sign(value);
    if (!sign)
        return 0;

    if (sign > 0)
        return mpi_bits(value.base);

    struct mps not = mps_not(value);
    return mpi_bits(not.base) + 1;
}

int mps_sign(struct mps value)
{
    return value.sign ? mpi_ssign(value.base) : mpi_usign(value.base);
}

int mps_cmp(struct mps lhs, struct mps rhs)
{
    mps_assert(lhs, rhs);
    return lhs.sign ? mpi_scmp(lhs.base, rhs.base) : mpi_ucmp(lhs.base, rhs.base);
}

struct mps mps_abs(struct mps value)
{
    return mps_sign(value) < 0 ? mps_neg(value) : value;
}

struct mps mps_neg(struct mps value)
{
    return mps_new(mpi_neg(value.base), value.sign);
}

struct mps mps_not(struct mps value)
{
    return mps_new(mpi_not(value.base), value.sign);
}

struct mps mps_inc(struct mps value)
{
    return mps_new(mpi_inc(value.base), value.sign);
}

struct mps mps_dec(struct mps value)
{
    return mps_new(mpi_dec(value.base), value.sign);
}

struct mps mps_signed(struct mps value, u1 sign)
{
    value.sign = sign;
    return value;
}

struct mps mps_resize(struct mps value, u8 bits)
{
    struct mpi result;
    if (bits < value.bits) {
        result = mpi_trunc(value.base, bits);
    } else if (value.sign) {
        result = mpi_sext(value.base, bits);
    } else {
        result = mpi_zext(value.base, bits);
    }

    return mps_new(result, value.sign);
}

struct mps mps_add(struct mps lhs, struct mps rhs)
{
    mps_assert(lhs, rhs);
    return mps_new(mpi_add(lhs.base, rhs.base), lhs.sign);
}

struct mps mps_sub(struct mps lhs, struct mps rhs)
{
    mps_assert(lhs, rhs);
    return mps_new(mpi_sub(lhs.base, rhs.base), lhs.sign);
}

struct mps mps_mul(struct mps lhs, struct mps rhs)
{
    mps_assert(lhs, rhs);
    return mps_new(mpi_mul(lhs.base, rhs.base), lhs.sign);
}

struct mps mps_div(struct mps lhs, struct mps rhs)
{
    mps_assert(lhs, rhs);
    struct mpi result = lhs.sign ? mpi_sdiv(lhs.base, rhs.base) : mpi_udiv(lhs.base, rhs.base);
    return mps_new(result, lhs.sign);
}

struct mps mps_rem(struct mps lhs, struct mps rhs)
{
    mps_assert(lhs, rhs);
    struct mpi result = lhs.sign ? mpi_srem(lhs.base, rhs.base) : mpi_urem(lhs.base, rhs.base);
    return mps_new(result, lhs.sign);
}

struct mps mps_and(struct mps lhs, struct mps rhs)
{
    mps_assert(lhs, rhs);
    return mps_new(mpi_and(lhs.base, rhs.base), lhs.sign);
}

struct mps mps_xor(struct mps lhs, struct mps rhs)
{
    mps_assert(lhs, rhs);
    return mps_new(mpi_xor(lhs.base, rhs.base), lhs.sign);
}

struct mps mps_or(struct mps lhs, struct mps rhs)
{
    mps_assert(lhs, rhs);
    return mps_new(mpi_or(lhs.base, rhs.base), lhs.sign);
}

struct mps mps_shl(struct mps lhs, struct mps rhs)
{
    return mps_new(mpi_shl(lhs.base, rhs.base), lhs.sign);
}

struct mps mps_shr(struct mps lhs, struct mps rhs)
{
    struct mpi result = lhs.sign ? mpi_sshr(lhs.base, rhs.base) : mpi_ushr(lhs.base, rhs.base);
    return mps_new(result, lhs.sign);
}
