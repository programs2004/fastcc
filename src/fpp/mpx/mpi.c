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

static inline void mpi_udivrem(struct mpi a, struct mpi b, struct mpi *q, struct mpi *r)
{
    mpi_assert(a, b);
    assert(mpi_usign(b));

    u8 bits = a.bits;
    *q = mpi_new(0, 0, bits);
    *r = mpi_new(0, 0, bits);

    struct mpi bit = mpi_new(0, 1, bits);
    for (u8 i = bits; i > 0; i--) {
        *r = mpi_shl_imm(*r, 1);
        *r = mpi_or_imm(*r, mpi_to_u64(mpi_ushr_imm(a, i - 1)) & 1);

        if (mpi_uge(*r, b)) {
            *r = mpi_sub(*r, b);
            *q = mpi_or(*q, mpi_shl_imm(bit, i - 1));
        }
    }
}

static inline void mpi_sdivrem(struct mpi a, struct mpi b, struct mpi *q, struct mpi *r)
{
    mpi_assert(a, b);
    assert(mpi_usign(b));

    struct mpi m = mpi_abs(a);
    struct mpi n = mpi_abs(b);
    mpi_udivrem(m, n, q, r);

    if ((mpi_ssign(a) < 0) != (mpi_ssign(b) < 0)) {
        *q = mpi_neg(*q);
    }

    if (mpi_ssign(a) < 0) {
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

struct mpi mpi_new(u64 hi, u64 lo, u8 bits)
{
    assert(0 < bits && bits <= 128);

    struct mpi new = {
        .bits = bits,
        .lo = lo,
        .hi = hi,
    };

    if (bits < 64) {
        new.hi = 0;
        new.lo &= (u64(1) << bits) - 1;
    } else if (bits < 128) {
        new.hi &= (u64(1) << (bits - 64)) - 1;
    }

    return new;
}

struct mpi mpi_one(u8 bits)
{
    return mpi_new(0, 1, bits);
}

struct mpi mpi_zero(u8 bits)
{
    return mpi_new(0, 0, bits);
}

struct mpi mpi_smax_value(u8 bits)
{
    return mpi_not(mpi_smin_value(bits));
}

struct mpi mpi_smin_value(u8 bits)
{
    return mpi_shl_imm(mpi_one(bits), bits - 1);
}

struct mpi mpi_umax_value(u8 bits)
{
    return mpi_not(mpi_umin_value(bits));
}

struct mpi mpi_umin_value(u8 bits)
{
    return mpi_zero(bits);
}

u64 mpi_to_u64(struct mpi n)
{
    return n.lo;
}

int mpi_bits(struct mpi n)
{
    return n.bits - mpi_to_u64(mpi_clz(n));
}

static inline bool mpi_signbit(struct mpi n)
{
    u8 bit = n.bits - 1;
    if (bit < 64)
        return n.lo >> bit & 1;
    else
        return n.hi >> (bit - 64) & 1;
}

int mpi_usign(struct mpi n)
{
    return n.lo || n.hi ? 1 : 0;
}

int mpi_ssign(struct mpi n)
{
    if (!mpi_usign(n))
        return 0;

    return mpi_signbit(n) ? -1 : 1;
}

int mpi_ucmp(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);

    if (a.hi != b.hi)
        return a.hi < b.hi ? -1 : 1;

    if (a.lo != b.lo)
        return a.lo < b.lo ? -1 : 1;

    return 0;
}

int mpi_scmp(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);

    int s1 = mpi_ssign(a);
    int s2 = mpi_ssign(b);

    if (s1 != s2)
        return s1 - s2;

    return mpi_ucmp(a, b);
}

bool mpi_ueq(struct mpi a, struct mpi b)
{
    return mpi_ucmp(a, b) == 0;
}

bool mpi_une(struct mpi a, struct mpi b)
{
    return mpi_ucmp(a, b) != 0;
}

bool mpi_seq(struct mpi a, struct mpi b)
{
    return mpi_scmp(a, b) == 0;
}

bool mpi_sne(struct mpi a, struct mpi b)
{
    return mpi_scmp(a, b) != 0;
}

bool mpi_ult(struct mpi a, struct mpi b)
{
    return mpi_ucmp(a, b) < 0;
}

bool mpi_ule(struct mpi a, struct mpi b)
{
    return mpi_ucmp(a, b) <= 0;
}

bool mpi_ugt(struct mpi a, struct mpi b)
{
    return mpi_ucmp(a, b) > 0;
}

bool mpi_uge(struct mpi a, struct mpi b)
{
    return mpi_ucmp(a, b) >= 0;
}

bool mpi_slt(struct mpi a, struct mpi b)
{
    return mpi_scmp(a, b) < 0;
}

bool mpi_sle(struct mpi a, struct mpi b)
{
    return mpi_scmp(a, b) <= 0;
}

bool mpi_sgt(struct mpi a, struct mpi b)
{
    return mpi_scmp(a, b) > 0;
}

bool mpi_sge(struct mpi a, struct mpi b)
{
    return mpi_scmp(a, b) >= 0;
}

struct mpi mpi_abs(struct mpi n)
{
    return mpi_ssign(n) < 0 ? mpi_neg(n) : n;
}

struct mpi mpi_clz(struct mpi n)
{
    if (n.hi)
        return mpi_new(0, __builtin_clzll(n.hi) + n.bits - 128, n.bits);

    if (n.lo)
        return mpi_new(0, __builtin_clzll(n.lo) + n.bits - 64, n.bits);

    return mpi_new(0, n.bits, n.bits);
}

struct mpi mpi_ctz(struct mpi n)
{
    if (n.lo)
        return mpi_new(0, __builtin_ctzll(n.lo), n.bits);

    if (n.hi)
        return mpi_new(0, __builtin_ctzll(n.hi) + 64, n.bits);

    return mpi_new(0, n.bits, n.bits);
}

struct mpi mpi_clrsb(struct mpi n)
{
    if (mpi_ssign(n) < 0)
        n = mpi_not(n);

    if (!mpi_usign(n))
        return mpi_new(0, n.bits - 1, n.bits);

    return mpi_sub_imm(mpi_clz(n), 1);
}

struct mpi mpi_neg(struct mpi n)
{
    u64 lo = ~n.lo + 1;
    u64 hi = ~n.hi + !lo;
    return mpi_new(hi, lo, n.bits);
}

struct mpi mpi_not(struct mpi n)
{
    if (n.bits <= 64)
        return mpi_xor_imm(n, u64(-1));

    return mpi_new(~n.hi, ~n.lo, n.bits);
}

struct mpi mpi_inc(struct mpi n)
{
    bool carry;
    u64 lo = add(n.lo, 1, &carry);
    u64 hi = n.hi + carry;
    return mpi_new(hi, lo, n.bits);
}

struct mpi mpi_dec(struct mpi n)
{
    bool borrow = (n.lo == 0);
    u64 lo = n.lo - 1;
    u64 hi = n.hi - borrow;
    return mpi_new(hi, lo, n.bits);
}

struct mpi mpi_sqrt(struct mpi n)
{
    struct mpi root = mpi_zero(n.bits);
    struct mpi bit = mpi_shl_imm(mpi_one(n.bits), (n.bits - 1) & ~1);

    while (mpi_usign(bit)) {
        struct mpi trial = mpi_add(root, bit);
        if (mpi_uge(n, trial)) {
            n = mpi_sub(n, trial);
            root = mpi_add(mpi_ushr_imm(root, 1), bit);
        } else {
            root = mpi_ushr_imm(root, 1);
        }

        bit = mpi_ushr_imm(bit, 2);
    }

    return root;
}

struct mpi mpi_bswap(struct mpi n)
{
    if (n.bits < 8)
        return n;

    struct mpi result = mpi_zero(n.bits);
    for (u8 i = 0; i < n.bits; i += 8) {
        struct mpi byte = mpi_and_imm(mpi_ushr_imm(n, i), 0xff);
        result = mpi_or(result, mpi_shl_imm(byte, n.bits - i - 8));
    }

    return result;
}

struct mpi mpi_popcount(struct mpi n)
{
    int count = 0;
    while (n.lo > 0) {
        n.lo &= n.lo - 1;
        count++;
    }

    while (n.hi > 0) {
        n.hi &= n.hi - 1;
        count++;
    }

    return mpi_new(0, count, n.bits);
}

struct mpi mpi_bitreverse(struct mpi n)
{
    struct mpi result = mpi_zero(n.bits);
    for (u8 i = 0; i < n.bits; i++) {
        struct mpi bit = mpi_and_imm(mpi_ushr_imm(n, i), 1);
        result = mpi_or(result, mpi_shl_imm(bit, n.bits - i - 1));
    }

    return result;
}

struct mpi mpi_sext(struct mpi n, u8 bits)
{
    assert(n.bits <= bits);

    if (mpi_ssign(n) < 0) {
        u64 lo = n.lo;
        u64 hi = n.hi;

        if (n.bits < 64) {
            hi = u64(-1);
            lo |= u64(-1) << n.bits;
        } else if (n.bits < 128) {
            hi |= u64(-1) << (n.bits - 64);
        }

        return mpi_new(hi, lo, bits);
    }

    return mpi_new(n.hi, n.lo, bits);
}

struct mpi mpi_zext(struct mpi n, u8 bits)
{
    assert(n.bits <= bits);
    return mpi_new(n.hi, n.lo, bits);
}

struct mpi mpi_trunc(struct mpi n, u8 bits)
{
    assert(bits <= n.bits);
    return mpi_new(n.hi, n.lo, bits);
}

struct mpi mpi_add(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);

    bool carry;
    u64 lo = add(a.lo, b.lo, &carry);
    u64 hi = a.hi + b.hi + carry;

    return mpi_new(hi, lo, a.bits);
}

struct mpi mpi_add_imm(struct mpi a, u64 imm)
{
    return mpi_add(a, mpi_new(0, imm, a.bits));
}

struct mpi mpi_sub(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);

    bool borrow = a.lo < b.lo;
    u64 lo = a.lo - b.lo;
    u64 hi = a.hi - b.hi - borrow;

    return mpi_new(hi, lo, a.bits);
}

struct mpi mpi_sub_imm(struct mpi a, u64 imm)
{
    return mpi_sub(a, mpi_new(0, imm, a.bits));
}

struct mpi mpi_mul(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);

    u64 p, q, r, s, t;
    mul(a.lo, b.hi, &t, &p);
    mul(a.hi, b.lo, &t, &q);
    mul(a.lo, b.lo, &r, &s);

    return mpi_new(p + q + r, s, a.bits);
}

struct mpi mpi_mul_imm(struct mpi a, u64 imm)
{
    return mpi_mul(a, mpi_new(0, imm, a.bits));
}

struct mpi mpi_udiv(struct mpi a, struct mpi b)
{
    struct mpi q, r;
    mpi_udivrem(a, b, &q, &r);
    return q;
}

struct mpi mpi_udiv_imm(struct mpi a, u64 imm)
{
    return mpi_udiv(a, mpi_new(0, imm, a.bits));
}

struct mpi mpi_sdiv(struct mpi a, struct mpi b)
{
    struct mpi q, r;
    mpi_sdivrem(a, b, &q, &r);
    return q;
}

struct mpi mpi_sdiv_imm(struct mpi a, u64 imm)
{
    return mpi_sdiv(a, mpi_new(0, imm, a.bits));
}

struct mpi mpi_urem(struct mpi a, struct mpi b)
{
    struct mpi q, r;
    mpi_udivrem(a, b, &q, &r);
    return r;
}

struct mpi mpi_urem_imm(struct mpi a, u64 imm)
{
    return mpi_urem(a, mpi_new(0, imm, a.bits));
}

struct mpi mpi_srem(struct mpi a, struct mpi b)
{
    struct mpi q, r;
    mpi_sdivrem(a, b, &q, &r);
    return r;
}

struct mpi mpi_srem_imm(struct mpi a, u64 imm)
{
    return mpi_srem(a, mpi_new(0, imm, a.bits));
}

struct mpi mpi_clmul(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);

    struct mpi result = mpi_zero(a.bits);
    for (int i = 0; i < a.bits; i++) {
        if (mpi_usign(mpi_and_imm(mpi_ushr_imm(b, i), 1))) {
            result = mpi_xor(result, mpi_shl_imm(a, i));
        }
    }

    return result;
}

struct mpi mpi_clmul_imm(struct mpi a, u64 imm)
{
    return mpi_clmul(a, mpi_new(0, imm, a.bits));
}

struct mpi mpi_pext(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);

    struct mpi result = mpi_zero(a.bits);
    for (u8 i = 0, j = 0; i < a.bits; i++) {
        if (!mpi_usign(mpi_and_imm(mpi_ushr_imm(b, i), 1)))
            continue;

        result = mpi_or(result, mpi_shl_imm(mpi_and_imm(mpi_ushr_imm(a, i), 1), j++));
    }

    return result;
}

struct mpi mpi_pext_imm(struct mpi a, u64 imm)
{
    return mpi_pext(a, mpi_new(0, imm, a.bits));
}

struct mpi mpi_pdep(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);

    struct mpi result = mpi_zero(a.bits);
    for (u8 i = 0, j = 0; i < a.bits; i++) {
        if (!mpi_usign(mpi_and_imm(mpi_ushr_imm(b, i), 1)))
            continue;

        result = mpi_or(result, mpi_shl_imm(mpi_and_imm(mpi_ushr_imm(a, j++), 1), i));
    }

    return result;
}

struct mpi mpi_pdep_imm(struct mpi a, u64 imm)
{
    return mpi_pdep(a, mpi_new(0, imm, a.bits));
}

struct mpi mpi_and(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);
    return mpi_new(a.hi & b.hi, a.lo & b.lo, a.bits);
}

struct mpi mpi_and_imm(struct mpi a, u64 imm)
{
    return mpi_and(a, mpi_new(0, imm, a.bits));
}

struct mpi mpi_xor(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);
    return mpi_new(a.hi ^ b.hi, a.lo ^ b.lo, a.bits);
}

struct mpi mpi_xor_imm(struct mpi a, u64 imm)
{
    return mpi_xor(a, mpi_new(0, imm, a.bits));
}

struct mpi mpi_or(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);
    return mpi_new(a.hi | b.hi, a.lo | b.lo, a.bits);
}

struct mpi mpi_or_imm(struct mpi a, u64 imm)
{
    return mpi_or(a, mpi_new(0, imm, a.bits));
}

struct mpi mpi_rotl(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);

    b = mpi_urem_imm(b, a.bits);
    struct mpi inverse = mpi_neg(mpi_sub_imm(b, a.bits));
    return mpi_or(mpi_shl(a, b), mpi_ushr(a, inverse));
}

struct mpi mpi_rotl_imm(struct mpi n, u8 imm)
{
    return mpi_rotl(n, mpi_new(0, imm, n.bits));
}

struct mpi mpi_rotr(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);

    b = mpi_urem_imm(b, a.bits);
    struct mpi inverse = mpi_neg(mpi_sub_imm(b, a.bits));
    return mpi_or(mpi_ushr(a, b), mpi_shl(a, inverse));
}

struct mpi mpi_rotr_imm(struct mpi n, u8 imm)
{
    return mpi_rotr(n, mpi_new(0, imm, n.bits));
}

struct mpi mpi_shl(struct mpi a, struct mpi b)
{
    return mpi_shl_imm(a, b.hi ? a.bits : b.lo);
}

struct mpi mpi_shl_imm(struct mpi n, u8 imm)
{
    return mpi_new(shl(n.hi, imm) | shl(n.lo, imm - 64), shl(n.lo, imm), n.bits);
}

struct mpi mpi_ushr(struct mpi a, struct mpi b)
{
    return mpi_ushr_imm(a, b.hi ? a.bits : b.lo);
}

struct mpi mpi_ushr_imm(struct mpi n, u8 imm)
{
    return mpi_new(shr(n.hi, imm), shr(n.lo, imm) | shr(n.hi, imm - 64), n.bits);
}

struct mpi mpi_sshr(struct mpi a, struct mpi b)
{
    return mpi_sshr_imm(a, b.hi ? a.bits : b.lo);
}

struct mpi mpi_sshr_imm(struct mpi a, u8 imm)
{
    u64 bits = a.bits;
    if (imm >= bits) {
        if (mpi_ssign(a) >= 0)
            return mpi_new(0, 0, bits);

        return mpi_new(u64(-1), u64(-1), bits);
    }

    struct mpi result = mpi_ushr_imm(a, imm);
    if (mpi_ssign(a) < 0) {
        result = mpi_trunc(result, bits - imm);
        result = mpi_sext(result, bits);
    }

    return result;
}

struct mpi mpi_umin(struct mpi a, struct mpi b)
{
    return mpi_ult(a, b) ? a : b;
}

struct mpi mpi_smin(struct mpi a, struct mpi b)
{
    return mpi_slt(a, b) ? a : b;
}

struct mpi mpi_umax(struct mpi a, struct mpi b)
{
    return mpi_ugt(a, b) ? a : b;
}

struct mpi mpi_smax(struct mpi a, struct mpi b)
{
    return mpi_sgt(a, b) ? a : b;
}

struct mpi mpi_uadd_sat(struct mpi a, struct mpi b)
{
    bool overflow;
    struct mpi result = mpi_uadd_ov(a, b, &overflow);

    return overflow ? mpi_umax_value(a.bits) : result;
}

struct mpi mpi_uadd_sat_imm(struct mpi a, u64 imm)
{
    return mpi_uadd_sat(a, mpi_new(0, imm, a.bits));
}

struct mpi mpi_sadd_sat(struct mpi a, struct mpi b)
{
    bool overflow;
    struct mpi result = mpi_sadd_ov(a, b, &overflow);

    if (!overflow)
        return result;

    return mpi_ssign(a) < 0 ? mpi_smin_value(a.bits) : mpi_smax_value(a.bits);
}

struct mpi mpi_sadd_sat_imm(struct mpi a, u64 imm)
{
    return mpi_sadd_sat(a, mpi_new(0, imm, a.bits));
}

struct mpi mpi_usub_sat(struct mpi a, struct mpi b)
{
    bool overflow;
    struct mpi result = mpi_usub_ov(a, b, &overflow);

    return overflow ? mpi_umin_value(a.bits) : result;
}

struct mpi mpi_usub_sat_imm(struct mpi a, u64 imm)
{
    return mpi_usub_sat(a, mpi_new(0, imm, a.bits));
}

struct mpi mpi_ssub_sat(struct mpi a, struct mpi b)
{
    bool overflow;
    struct mpi result = mpi_ssub_ov(a, b, &overflow);

    if (!overflow)
        return result;

    return mpi_ssign(a) < 0 ? mpi_smin_value(a.bits) : mpi_smax_value(a.bits);
}

struct mpi mpi_ssub_sat_imm(struct mpi a, u64 imm)
{
    return mpi_ssub_sat(a, mpi_new(0, imm, a.bits));
}

struct mpi mpi_fshl(struct mpi a, struct mpi b, struct mpi c)
{
    mpi_assert(a, b);
    mpi_assert(a, c);
    return mpi_fshl_imm(a, b, mpi_to_u64(mpi_urem_imm(c, a.bits)));
}

struct mpi mpi_fshl_imm(struct mpi a, struct mpi b, u8 imm)
{
    mpi_assert(a, b);

    u8 shift = imm % a.bits;
    return shift > 0 ? mpi_or(mpi_shl_imm(a, shift), mpi_ushr_imm(b, a.bits - shift)) : a;
}

struct mpi mpi_fshr(struct mpi a, struct mpi b, struct mpi c)
{
    mpi_assert(a, b);
    mpi_assert(a, c);
    return mpi_fshr_imm(a, b, mpi_to_u64(mpi_urem_imm(c, a.bits)));
}

struct mpi mpi_fshr_imm(struct mpi a, struct mpi b, u8 imm)
{
    mpi_assert(a, b);

    u8 shift = imm % a.bits;
    return shift > 0 ? mpi_or(mpi_shl_imm(a, a.bits - shift), mpi_ushr_imm(b, shift)) : b;
}

struct mpi mpi_uadd_ov(struct mpi a, struct mpi b, bool *overflow)
{
    struct mpi result = mpi_add(a, b);
    *overflow = mpi_ult(result, a);
    return result;
}

struct mpi mpi_uadd_ov_imm(struct mpi a, u64 imm, bool *overflow)
{
    return mpi_uadd_ov(a, mpi_new(0, imm, a.bits), overflow);
}

struct mpi mpi_sadd_ov(struct mpi a, struct mpi b, bool *overflow)
{
    struct mpi result = mpi_add(a, b);
    int s1 = mpi_ssign(a);
    int s2 = mpi_ssign(b);
    *overflow = (s1 == s2 && s1 != mpi_ssign(result));
    return result;
}

struct mpi mpi_sadd_ov_imm(struct mpi a, u64 imm, bool *overflow)
{
    return mpi_sadd_ov(a, mpi_new(0, imm, a.bits), overflow);
}

struct mpi mpi_usub_ov(struct mpi a, struct mpi b, bool *overflow)
{
    struct mpi result = mpi_sub(a, b);
    *overflow = mpi_ult(a, b);
    return result;
}

struct mpi mpi_usub_ov_imm(struct mpi a, u64 imm, bool *overflow)
{
    return mpi_usub_ov(a, mpi_new(0, imm, a.bits), overflow);
}

struct mpi mpi_ssub_ov(struct mpi a, struct mpi b, bool *overflow)
{
    struct mpi result = mpi_sub(a, b);
    int s1 = mpi_ssign(a);
    int s2 = mpi_ssign(b);
    *overflow = (s1 != s2 && s1 != mpi_ssign(result));
    return result;
}

struct mpi mpi_ssub_ov_imm(struct mpi a, u64 imm, bool *overflow)
{
    return mpi_ssub_ov(a, mpi_new(0, imm, a.bits), overflow);
}

struct mpi mpi_umul_ov(struct mpi a, struct mpi b, bool *overflow)
{
    struct mpi result = mpi_mul(a, b);
    *overflow = mpi_usign(b) && mpi_une(mpi_udiv(result, b), a);
    return result;
}

struct mpi mpi_umul_ov_imm(struct mpi a, u64 imm, bool *overflow)
{
    return mpi_umul_ov(a, mpi_new(0, imm, a.bits), overflow);
}

struct mpi mpi_smul_ov(struct mpi a, struct mpi b, bool *overflow)
{
    struct mpi result = mpi_mul(a, b);

    struct mpi abs_a = mpi_abs(a);
    struct mpi abs_b = mpi_abs(b);

    bool unsigned_overflow;
    struct mpi magnitude = mpi_umul_ov(abs_a, abs_b, &unsigned_overflow);

    bool negative = mpi_ssign(a) * mpi_ssign(b) < 0;
    struct mpi limit = mpi_smin_value(a.bits);

    *overflow = unsigned_overflow || (negative ? mpi_ugt(magnitude, limit) : mpi_uge(magnitude, limit));
    return result;
}

struct mpi mpi_smul_ov_imm(struct mpi a, u64 imm, bool *overflow)
{
    return mpi_smul_ov(a, mpi_new(0, imm, a.bits), overflow);
}

void mpi_memcpy(void *dst, struct mpi src)
{
    size_t size = (src.bits + 7) / 8;
    if (size > 8) {
        memcpy(dst, &src.lo, 8);
        memcpy((char *)dst + 8, &src.hi, size - 8);
    } else {
        memcpy(dst, &src.lo, size);
    }
}

struct mpi str_to_mpi(struct sv string, struct sv *endptr, int base)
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
    while (p < end) {
        if (*p == '\'') {
            p++;
            continue;
        }

        int digit = digit_value(*p);
        if (digit < 0 || digit >= base)
            break;

        result = mpi_mul_imm(result, base);
        result = mpi_add_imm(result, digit);
        p++;
    }

    *endptr = sv_slice(string, p - string.data, end - string.data);
    return result;
}
