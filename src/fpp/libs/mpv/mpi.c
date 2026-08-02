#include "mpi.h"

#include <assert.h>
#include <inttypes.h>
#include <string.h>

#define mpi_assert(a, b) assert((a).bits == (b).bits)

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
    return mpi_new(shl(lhs.hi, rhs) | shl(lhs.lo, rhs - 64), shl(lhs.lo, rhs), lhs.bits);
}

static inline struct mpi mpi_ushr_imm(struct mpi lhs, u64 rhs)
{
    return mpi_new(shr(lhs.hi, rhs), shr(lhs.lo, rhs) | shr(lhs.hi, rhs - 64), lhs.bits);
}

static inline void mpi_udivrem(struct mpi lhs, struct mpi rhs, struct mpi *q, struct mpi *r)
{
    mpi_assert(lhs, rhs);
    assert(mpi_usign(rhs));

    u8 bits = lhs.bits;
    *q = mpi_new(0, 0, bits);
    *r = mpi_new(0, 0, bits);

    struct mpi bit = mpi_new(0, 1, bits);
    for (u8 i = bits; i > 0; i--) {
        *r = mpi_shl_imm(*r, 1);
        r->lo |= mpi_ushr_imm(lhs, i - 1).lo & 1;

        if (mpi_ucmp(*r, rhs) >= 0) {
            *r = mpi_sub(*r, rhs);
            *q = mpi_or(*q, mpi_shl_imm(bit, i - 1));
        }
    }
}

static inline void mpi_sdivrem(struct mpi lhs, struct mpi rhs, struct mpi *q, struct mpi *r)
{
    mpi_assert(lhs, rhs);
    assert(mpi_usign(rhs));

    struct mpi a = mpi_abs(lhs);
    struct mpi b = mpi_abs(rhs);
    mpi_udivrem(a, b, q, r);

    if ((mpi_ssign(lhs) < 0) != (mpi_ssign(rhs) < 0)) {
        *q = mpi_neg(*q);
    }

    if (mpi_ssign(lhs) < 0) {
        *r = mpi_neg(*r);
    }
}

void mpi_format(FFILE *ctx, va_list *arg)
{
    struct mpi value = va_arg(*arg, struct mpi);

    struct mpi num = mpi_zext(value, 128);
    struct mpi base = mpi_new(0, 1000000000000000000, 128);

    struct mpi a, b, c, d;
    mpi_udivrem(num, base, &a, &b);
    mpi_udivrem(a, base, &c, &d);

    if (!mpi_usign(a)) {
        fcc_putf(ctx, "%" PRIu64, b.lo);
    } else if (!mpi_usign(c)) {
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

    struct mpi result = mpi_new(0, 0, 128);
    struct mpi mpi_base = mpi_new(0, base, 128);

    while (p < end) {
        if (*p == '\'') {
            p++;
            continue;
        }

        int digit = digit_value(*p);
        if (digit < 0 || digit >= base)
            break;

        result = mpi_mul(result, mpi_base);
        result = mpi_add(result, mpi_new(0, digit, 128));
        p++;
    }

    *endptr = sv_slice(string, p - string.data, end - string.data);
    return result;
}

struct mpi mpi_new(u64 hi, u64 lo, u8 bits)
{
    assert(0 < bits && bits <= 128);

    struct mpi new = {
        .bits = bits,
        .lo = lo,
        .hi = hi,
    };

    if (bits < 64) {
        new.lo &= (u64(1) << bits) - 1;
    } else if (bits < 128) {
        new.hi &= (u64(1) << (bits - 64)) - 1;
    }

    return new;
}

u64 mpi_u64(struct mpi value)
{
    return value.lo;
}

int mpi_clz(struct mpi value)
{
    if (value.hi)
        return __builtin_clzll(value.hi) + value.bits - 128;

    if (value.lo)
        return __builtin_clzll(value.lo) + value.bits - 64;

    return 0;
}

int mpi_ctz(struct mpi value)
{
    if (value.lo)
        return __builtin_ctzll(value.lo);

    if (value.hi)
        return __builtin_ctzll(value.hi) + 64;

    return 0;
}

int mpi_bits(struct mpi value)
{
    return value.bits - mpi_clz(value);
}

static inline bool mpi_signbit(struct mpi value)
{
    u8 bit = value.bits - 1;
    if (bit < 64)
        return value.lo >> bit & 1;
    else
        return value.hi >> (bit - 64) & 1;
}

int mpi_usign(struct mpi value)
{
    return value.lo || value.hi ? 1 : 0;
}

int mpi_ssign(struct mpi value)
{
    if (!mpi_usign(value))
        return 0;

    return mpi_signbit(value) ? -1 : 1;
}

int mpi_ucmp(struct mpi lhs, struct mpi rhs)
{
    mpi_assert(lhs, rhs);

    if (lhs.hi != rhs.hi)
        return lhs.hi < rhs.hi ? -1 : 1;

    if (lhs.lo != rhs.lo)
        return lhs.lo < rhs.lo ? -1 : 1;

    return 0;
}

int mpi_scmp(struct mpi lhs, struct mpi rhs)
{
    mpi_assert(lhs, rhs);

    int a = mpi_ssign(lhs);
    int b = mpi_ssign(rhs);

    if (a != b)
        return a - b;

    return mpi_ucmp(lhs, rhs);
}

struct mpi mpi_abs(struct mpi value)
{
    return mpi_ssign(value) < 0 ? mpi_neg(value) : value;
}

struct mpi mpi_neg(struct mpi value)
{
    u64 lo = ~value.lo + 1;
    u64 hi = ~value.hi + !lo;
    return mpi_new(hi, lo, value.bits);
}

struct mpi mpi_not(struct mpi value)
{
    return mpi_new(~value.hi, ~value.lo, value.bits);
}

struct mpi mpi_inc(struct mpi value)
{
    bool carry;
    u64 lo = add(value.lo, 1, &carry);
    u64 hi = value.hi + carry;
    return mpi_new(hi, lo, value.bits);
}

struct mpi mpi_dec(struct mpi value)
{
    bool borrow = (value.lo == 0);
    u64 lo = value.lo - 1;
    u64 hi = value.hi - borrow;
    return mpi_new(hi, lo, value.bits);
}

struct mpi mpi_bswap(struct mpi value)
{
    if (value.bits == 32) {
        u64 lo = __builtin_bswap32(value.lo);
        return mpi_new(0, lo, 32);
    }

    if (value.bits == 64) {
        u64 lo = __builtin_bswap64(value.lo);
        return mpi_new(0, lo, 64);
    }

    unreachable();
}

struct mpi mpi_sext(struct mpi value, u8 bits)
{
    assert(value.bits <= bits);

    if (mpi_ssign(value) < 0) {
        u64 lo = value.lo;
        u64 hi = value.hi;

        if (value.bits < 64) {
            lo |= u64(-1) << value.bits;
        } else if (value.bits < 128) {
            hi |= u64(-1) << (value.bits - 64);
        }

        return mpi_new(hi, lo, bits);
    }

    return mpi_new(value.hi, value.lo, bits);
}

struct mpi mpi_zext(struct mpi value, u8 bits)
{
    assert(value.bits <= bits);
    return mpi_new(value.hi, value.lo, bits);
}

struct mpi mpi_trunc(struct mpi value, u8 bits)
{
    assert(bits <= value.bits);
    return mpi_new(value.hi, value.lo, bits);
}

struct mpi mpi_add(struct mpi lhs, struct mpi rhs)
{
    mpi_assert(lhs, rhs);

    bool carry;
    u64 lo = add(lhs.lo, rhs.lo, &carry);
    u64 hi = lhs.hi + rhs.hi + carry;

    return mpi_new(hi, lo, lhs.bits);
}

struct mpi mpi_sub(struct mpi lhs, struct mpi rhs)
{
    mpi_assert(lhs, rhs);

    bool borrow = lhs.lo < rhs.lo;
    u64 lo = lhs.lo - rhs.lo;
    u64 hi = lhs.hi - rhs.hi - borrow;

    return mpi_new(hi, lo, lhs.bits);
}

struct mpi mpi_mul(struct mpi lhs, struct mpi rhs)
{
    mpi_assert(lhs, rhs);

    u64 a, b, c, d, e;
    mul(lhs.lo, rhs.hi, &e, &a);
    mul(lhs.hi, rhs.lo, &e, &b);
    mul(lhs.lo, rhs.lo, &c, &d);

    return mpi_new(a + b + c, d, lhs.bits);
}

struct mpi mpi_udiv(struct mpi lhs, struct mpi rhs)
{
    struct mpi a, b;
    mpi_udivrem(lhs, rhs, &a, &b);
    return a;
}

struct mpi mpi_sdiv(struct mpi lhs, struct mpi rhs)
{
    struct mpi a, b;
    mpi_sdivrem(lhs, rhs, &a, &b);
    return a;
}

struct mpi mpi_urem(struct mpi lhs, struct mpi rhs)
{
    struct mpi a, b;
    mpi_udivrem(lhs, rhs, &a, &b);
    return b;
}

struct mpi mpi_srem(struct mpi lhs, struct mpi rhs)
{
    struct mpi a, b;
    mpi_sdivrem(lhs, rhs, &a, &b);
    return b;
}

struct mpi mpi_and(struct mpi lhs, struct mpi rhs)
{
    mpi_assert(lhs, rhs);
    return mpi_new(lhs.hi & rhs.hi, lhs.lo & rhs.lo, lhs.bits);
}

struct mpi mpi_xor(struct mpi lhs, struct mpi rhs)
{
    mpi_assert(lhs, rhs);
    return mpi_new(lhs.hi ^ rhs.hi, lhs.lo ^ rhs.lo, lhs.bits);
}

struct mpi mpi_or(struct mpi lhs, struct mpi rhs)
{
    mpi_assert(lhs, rhs);
    return mpi_new(lhs.hi | rhs.hi, lhs.lo | rhs.lo, lhs.bits);
}

struct mpi mpi_shl(struct mpi lhs, struct mpi rhs)
{
    u64 shift = mpi_u64(rhs);
    return mpi_shl_imm(lhs, shift);
}

struct mpi mpi_ushr(struct mpi lhs, struct mpi rhs)
{
    u64 shift = mpi_u64(rhs);
    return mpi_ushr_imm(lhs, shift);
}

struct mpi mpi_sshr(struct mpi lhs, struct mpi rhs)
{
    u64 bits = lhs.bits;
    u64 shift = mpi_u64(rhs);

    if (shift >= bits) {
        if (mpi_ssign(lhs) >= 0)
            return mpi_new(0, 0, bits);

        return mpi_new(u64(-1), u64(-1), bits);
    }

    struct mpi result = mpi_ushr_imm(lhs, shift);
    if (mpi_ssign(lhs) < 0) {
        result = mpi_trunc(result, bits - shift);
        result = mpi_sext(result, bits);
    }

    return result;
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
