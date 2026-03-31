#include "mpi.h"

#include <assert.h>
#include <inttypes.h>
#include <string.h>

#define mpi_assert(a, b) assert((a).width == (b).width && (a).is_signed == (b).is_signed)

static inline u64 add(u64 lhs, u64 rhs, bool *carry)
{
    u64 result = lhs + rhs;
    *carry = result < lhs;
    return result;
}

static inline void mul(u64 lhs, u64 rhs, u64 *hi, u64 *lo)
{
    u64 a1 = lhs >> 32, a2 = (u32)lhs;
    u64 b1 = rhs >> 32, b2 = (u32)rhs;

    bool carry;
    u64 a = a1 * b1, b = a1 * b2;
    u64 c = a2 * b1, d = a2 * b2;

    *lo = add(d, c << 32, &carry);
    *hi = (c >> 32) + carry;

    *lo = add(*lo, b << 32, &carry);
    *hi += (b >> 32) + carry + a;
}

static inline u64 shl(u64 lhs, i64 rhs)
{
    if (rhs > 0)
        return rhs < 64 ? lhs << rhs : 0;
    else
        return -rhs < 64 ? lhs >> -rhs : 0;
}

static inline u64 shr(u64 lhs, i64 rhs)
{
    return shl(lhs, -rhs);
}

static inline struct mpi mpi_shl_imm(struct mpi lhs, u64 rhs)
{
    return mpi_new(lhs.width, lhs.is_signed, shl(lhs.hi, rhs) | shl(lhs.lo, rhs - 64), shl(lhs.lo, rhs));
}

static inline struct mpi mpi_shr_imm(struct mpi lhs, u64 rhs)
{
    struct mpi result = mpi_new(lhs.width, lhs.is_signed, shr(lhs.hi, rhs), shr(lhs.lo, rhs) | shr(lhs.hi, rhs - 64));
    if (mpi_sign(lhs) < 0) {
        result = mpi_from(lhs.width - rhs, true, result);
        result = mpi_from(lhs.width, true, result);
    }

    return result;
}

static inline void mpi_udivrem(struct mpi lhs, struct mpi rhs, struct mpi *q, struct mpi *r)
{
    u8 width = lhs.width;
    u1 is_signed = lhs.is_signed;

    *q = mpi_new(width, is_signed, 0, 0);
    *r = mpi_new(width, is_signed, 0, 0);

    struct mpi bit = mpi_new(width, is_signed, 0, 1);
    for (u8 i = width; i > 0; i--) {
        *r = mpi_shl_imm(*r, 1);
        r->lo |= mpi_shr_imm(lhs, i - 1).lo & 1;

        if (mpi_cmp(*r, rhs) >= 0) {
            *r = mpi_sub(*r, rhs);
            *q = mpi_or(*q, mpi_shl_imm(bit, i - 1));
        }
    }
}

static inline void mpi_divrem(struct mpi lhs, struct mpi rhs, struct mpi *q, struct mpi *r)
{
    mpi_assert(lhs, rhs);
    assert(mpi_sign(rhs));

    struct mpi a = mpi_abs(lhs);
    struct mpi b = mpi_abs(rhs);
    mpi_udivrem(a, b, q, r);

    if ((mpi_sign(lhs) < 0) != (mpi_sign(rhs) < 0)) {
        *q = mpi_neg(*q);
    }

    if (mpi_sign(lhs) < 0) {
        *r = mpi_neg(*r);
    }
}

void mpi_format(FFILE *ctx, va_list *arg)
{
    struct mpi value = va_arg(*arg, struct mpi);
    if (mpi_sign(value) < 0) {
        fcc_putc(ctx, '-');
        value = mpi_abs(value);
    }

    struct mpi num = mpi_from(128, false, value);
    struct mpi base = mpi_new(128, false, 0, 1000000000000000000);

    struct mpi a, b, c, d;
    mpi_divrem(num, base, &a, &b);
    mpi_divrem(a, base, &c, &d);

    if (!mpi_sign(a)) {
        fcc_putf(ctx, "%" PRIu64, b.lo);
    } else if (!mpi_sign(c)) {
        fcc_putf(ctx, "%" PRIu64, d.lo);
        fcc_putf(ctx, "%018" PRIu64, b.lo);
    } else {
        fcc_putf(ctx, "%" PRIu64, c.lo);
        fcc_putf(ctx, "%018" PRIu64, d.lo);
        fcc_putf(ctx, "%018" PRIu64, b.lo);
    }
}

static inline int digit_value(char c)
{
    if ('0' <= c && c <= '9')
        return c - '0';

    if ('a' <= c && c <= 'f')
        return (c - 'a') + 10;

    if ('A' <= c && c <= 'F')
        return (c - 'A') + 10;

    return -1;
}

struct mpi svtompi(struct sv string, struct sv *endptr, int base)
{
    const char *p = string.data;
    const char *end = &string.data[string.size];

    if (!base) {
        if (p < end && *p == '0') {
            p++;
            if (p < end && (*p == 'x' || *p == 'X')) {
                p++;
                base = 16;
            } else if (p < end && (*p == 'b' || *p == 'B')) {
                p++;
                base = 2;
            } else {
                base = 8;
            }
        } else {
            base = 10;
        }
    }

    struct mpi result = mpi_new(128, false, 0, 0);
    struct mpi mpi_base = mpi_new(128, false, 0, base);

    while (p < end) {
        if (*p == '\'') {
            p++;
            continue;
        }

        int digit = digit_value(*p);
        if (digit < 0 || digit >= base)
            break;

        result = mpi_mul(result, mpi_base);
        result = mpi_add(result, mpi_new(128, false, 0, digit));
        p++;
    }

    *endptr = sv_substr(string, p - string.data, end - p);
    return result;
}

struct mpi mpi_new(u8 width, u1 is_signed, u64 hi, u64 lo)
{
    assert(0 < width && width <= 128);

    struct mpi new = {
        .width = width,
        .is_signed = is_signed,
        .lo = lo,
        .hi = hi,
    };

    if (new.width < 64) {
        new.lo &= (u64(1) << new.width) - 1;
        new.hi = 0;
    } else if (new.width < 128) {
        new.hi &= (u64(1) << (new.width - 64)) - 1;
    }

    return new;
}

struct mpi mpi_from(u8 width, u1 is_signed, struct mpi value)
{
    if (mpi_sign(value) < 0 && value.width < width) {
        u64 lo = value.lo;
        u64 hi = value.hi;

        if (value.width < 64) {
            lo |= u64(-1) << value.width;
            hi = u64(-1);
        } else if (value.width < 128) {
            hi |= u64(-1) << (value.width - 64);
        }

        return mpi_new(width, is_signed, hi, lo);
    }

    return mpi_new(width, is_signed, value.hi, value.lo);
}

i64 mpi_i64(struct mpi value)
{
    value = mpi_from(64, value.is_signed, value);
    return value.lo;
}

u64 mpi_u64(struct mpi value)
{
    return value.lo;
}

f64 mpi_f64(struct mpi value)
{
    constexpr f64 pad = f64(-1) + f64(1);

    if (mpi_sign(value) < 0) {
        value = mpi_abs(value);
        return -(value.hi * pad + value.lo);
    }

    return value.hi * pad + value.lo;
}

u8 mpi_ilog(struct mpi value)
{
    u8 i = 0;
    u64 num = value.hi ? value.hi : value.lo;

    while (num) {
        i++;
        num >>= 1;
    }

    return value.hi ? i + 64 : i;
}

static inline bool mpi_signbit(struct mpi value)
{
    u8 bit = value.width - 1;
    if (bit < 64)
        return value.lo >> bit & 1;
    else
        return value.hi >> (bit - 64) & 1;
}

int mpi_sign(struct mpi value)
{
    if (!value.lo && !value.hi)
        return 0;

    return value.is_signed && mpi_signbit(value) ? -1 : 1;
}

int mpi_cmp(struct mpi lhs, struct mpi rhs)
{
    mpi_assert(lhs, rhs);

    int a = mpi_sign(lhs);
    int b = mpi_sign(rhs);

    if (a != b)
        return a - b;

    if (lhs.hi != rhs.hi)
        return lhs.hi < rhs.hi ? -1 : 1;

    if (lhs.lo != rhs.lo)
        return lhs.lo < rhs.lo ? -1 : 1;

    return 0;
}

struct mpi mpi_abs(struct mpi value)
{
    return mpi_sign(value) < 0 ? mpi_neg(value) : value;
}

struct mpi mpi_not(struct mpi value)
{
    return mpi_new(value.width, value.is_signed, ~value.hi, ~value.lo);
}

struct mpi mpi_neg(struct mpi value)
{
    u64 lo = ~value.lo + 1;
    u64 hi = ~value.hi + !lo;
    return mpi_new(value.width, value.is_signed, hi, lo);
}

struct mpi mpi_add(struct mpi lhs, struct mpi rhs)
{
    mpi_assert(lhs, rhs);

    bool carry;
    u64 lo = add(lhs.lo, rhs.lo, &carry);
    u64 hi = lhs.hi + rhs.hi + carry;

    return mpi_new(lhs.width, lhs.is_signed, hi, lo);
}

struct mpi mpi_sub(struct mpi lhs, struct mpi rhs)
{
    mpi_assert(lhs, rhs);

    bool borrow = lhs.lo < rhs.lo;
    u64 lo = lhs.lo - rhs.lo;
    u64 hi = lhs.hi - rhs.hi - borrow;

    return mpi_new(lhs.width, lhs.is_signed, hi, lo);
}

struct mpi mpi_mul(struct mpi lhs, struct mpi rhs)
{
    mpi_assert(lhs, rhs);

    u64 a, b, c, d, e;
    mul(lhs.lo, rhs.hi, &e, &a);
    mul(lhs.hi, rhs.lo, &e, &b);
    mul(lhs.lo, rhs.lo, &c, &d);

    return mpi_new(lhs.width, lhs.is_signed, a + b + c, d);
}

struct mpi mpi_div(struct mpi lhs, struct mpi rhs)
{
    struct mpi a, b;
    mpi_divrem(lhs, rhs, &a, &b);
    return a;
}

struct mpi mpi_rem(struct mpi lhs, struct mpi rhs)
{
    struct mpi a, b;
    mpi_divrem(lhs, rhs, &a, &b);
    return b;
}

struct mpi mpi_and(struct mpi lhs, struct mpi rhs)
{
    mpi_assert(lhs, rhs);
    return mpi_new(lhs.width, lhs.is_signed, lhs.hi & rhs.hi, lhs.lo & rhs.lo);
}

struct mpi mpi_xor(struct mpi lhs, struct mpi rhs)
{
    mpi_assert(lhs, rhs);
    return mpi_new(lhs.width, lhs.is_signed, lhs.hi ^ rhs.hi, lhs.lo ^ rhs.lo);
}

struct mpi mpi_or(struct mpi lhs, struct mpi rhs)
{
    mpi_assert(lhs, rhs);
    return mpi_new(lhs.width, lhs.is_signed, lhs.hi | rhs.hi, lhs.lo | rhs.lo);
}

struct mpi mpi_shl(struct mpi lhs, struct mpi rhs)
{
    u64 shift = mpi_u64(rhs);
    return mpi_shl_imm(lhs, shift);
}

struct mpi mpi_shr(struct mpi lhs, struct mpi rhs)
{
    u64 shift = mpi_u64(rhs);
    return mpi_shr_imm(lhs, shift);
}

void mpi_memcpy(void *dst, struct mpi src, size_t size)
{
    if (size > 16) {
        memcpy(dst, &src.lo, 8);
        memcpy((char *)dst + 8, &src.hi, 8);
    } else if (size > 8) {
        memcpy(dst, &src.lo, 8);
        memcpy((char *)dst + 8, &src.hi, size - 8);
    } else {
        memcpy(dst, &src.lo, size);
    }
}
