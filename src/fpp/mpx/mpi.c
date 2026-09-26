#include "mpi.h"

#include <assert.h>
#include <string.h>

#define mpi_assert(a, b) assert((a).size == (b).size)

static u64 clz64(u64 n)
{
    u64 count = 0;
    for (u64 shift = 32; shift > 0; shift >>= 1) {
        if (!(n >> (64 - shift))) {
            n <<= shift;
            count += shift;
        }
    }

    return count;
}

static u64 ctz64(u64 n)
{
    u64 count = 0;
    for (u64 shift = 32; shift > 0; shift >>= 1) {
        if (!(n << (64 - shift))) {
            n >>= shift;
            count += shift;
        }
    }

    return count;
}

static u64 bswap64(u64 n)
{
    n = (n >> 8 & 0x00ff00ff00ff00ff) | (n & 0x00ff00ff00ff00ff) << 8;
    n = (n >> 16 & 0x0000ffff0000ffff) | (n & 0x0000ffff0000ffff) << 16;
    return n >> 32 | n << 32;
}

static u64 bitrev64(u64 n)
{
    n = (n >> 1 & 0x5555555555555555) | (n & 0x5555555555555555) << 1;
    n = (n >> 2 & 0x3333333333333333) | (n & 0x3333333333333333) << 2;
    n = (n >> 4 & 0x0f0f0f0f0f0f0f0f) | (n & 0x0f0f0f0f0f0f0f0f) << 4;
    return bswap64(n);
}

static u64 popcnt64(u64 n)
{
    n = (n >> 1 & 0x5555555555555555) + (n & 0x5555555555555555);
    n = (n >> 2 & 0x3333333333333333) + (n & 0x3333333333333333);
    n = (n >> 4 & 0x0f0f0f0f0f0f0f0f) + (n & 0x0f0f0f0f0f0f0f0f);
    return n * 0x0101010101010101 >> 56;
}

static u64 ishl64(u64 a, s64 b)
{
    if (b <= -64 || b >= 64)
        return 0;

    return b < 0 ? a >> -b : a << b;
}

static u64 ushr64(u64 a, s64 b)
{
    if (b <= -64 || b >= 64)
        return 0;

    return b < 0 ? a << -b : a >> b;
}

static u64 uadd64(u64 a, u64 b, u1 *carry)
{
    u64 result = a + b;
    *carry = result < a;
    return result;
}

static void imul64(u64 a, u64 b, u64 *lo, u64 *hi)
{
    u64 a1 = a >> 32, a2 = u32(a);
    u64 b1 = b >> 32, b2 = u32(b);

    u1 carry;
    u64 p = a1 * b1, q = a1 * b2;
    u64 r = a2 * b1, s = a2 * b2;

    *lo = uadd64(s, r << 32, &carry);
    *hi = (r >> 32) + carry;

    *lo = uadd64(*lo, q << 32, &carry);
    *hi += (q >> 32) + carry + p;
}

static void umul128(struct mpi a, struct mpi b, struct mpi *lo, struct mpi *hi)
{
    u1 carry;
    u64 p, q, r, s, t, u;

    imul64(a.lo, b.lo, &p, &q);
    imul64(a.hi, b.hi, &r, &s);

    imul64(a.lo, b.hi, &t, &u);
    q = uadd64(q, t, &carry);
    r = uadd64(r, u + carry, &carry);
    s += carry;

    imul64(a.hi, b.lo, &t, &u);
    q = uadd64(q, t, &carry);
    r = uadd64(r, u + carry, &carry);
    s += carry;

    *lo = mpi_new(128, p, q);
    *hi = mpi_new(128, r, s);
}

static u32 udiv96(u32 lo, u64 hi, u64 d, u64 *r)
{
    u32 d1 = d >> 32, d0 = d;
    constexpr u64 word = u64(1) << 32;

    u64 q = hi / d1, rem = hi - q * d1;
    while (q >= word || q * d0 > (rem << 32 | lo)) {
        q--;
        rem += d1;

        if (rem >= word)
            break;
    }

    *r = (hi << 32 | lo) - q * d;
    return q;
}

static u64 udiv128(u64 lo, u64 hi, u64 d, u64 *r)
{
    u64 s = clz64(d);
    u64 n = ishl64(hi, s) | ushr64(lo, 64 - s);

    d <<= s;
    lo <<= s;

    u64 rem;
    u64 q1 = udiv96(lo >> 32, n, d, &rem);
    u64 q0 = udiv96(lo, rem, d, &rem);

    *r = rem >> s;
    return q1 << 32 | q0;
}

static struct mpi imm_s(struct mpi n, s64 imm)
{
    return mpi_new(n.size, imm, imm < 0 ? u64(-1) : 0);
}

static struct mpi imm_u(struct mpi n, u64 imm)
{
    return mpi_new(n.size, imm, 0);
}

struct mpi mpi_new(size_t size, u64 lo, u64 hi)
{
    assert(1 <= size && size <= 128);

    lo &= ~ishl64(u64(-1), size);
    hi &= ushr64(u64(-1), 128 - size);

    return (struct mpi){.size = size, .lo = lo, .hi = hi};
}

struct mpi mpi_smax_new(size_t size)
{
    return mpi_bnot(mpi_smin_new(size));
}

struct mpi mpi_smin_new(size_t size)
{
    s64 bit = size - 1;
    return mpi_new(size, ishl64(1, bit), ishl64(1, bit - 64));
}

struct mpi mpi_umax_new(size_t size)
{
    return mpi_bnot(mpi_umin_new(size));
}

struct mpi mpi_umin_new(size_t size)
{
    return mpi_new(size, 0, 0);
}

u64 mpi_to_u64(struct mpi n)
{
    return n.lo;
}

struct mpi u64_to_mpi(u64 n)
{
    return mpi_new(64, n, 0);
}

int mpi_ilog2(struct mpi n)
{
    if (!mpi_usign(n))
        return 0;

    return n.size - mpi_to_u64(mpi_clz(n)) - 1;
}

static bool mpi_signbit(struct mpi n)
{
    return (ushr64(n.lo, n.size - 1) | ushr64(n.hi, n.size - 65)) & 1;
}

int mpi_ssign(struct mpi n)
{
    if (!mpi_usign(n))
        return 0;

    return mpi_signbit(n) ? -1 : 1;
}

int mpi_usign(struct mpi n)
{
    return n.lo || n.hi ? 1 : 0;
}

struct mpi mpi_clz(struct mpi n)
{
    if (n.hi)
        return mpi_new(n.size, clz64(n.hi) + n.size - 128, 0);

    if (n.lo)
        return mpi_new(n.size, clz64(n.lo) + n.size - 64, 0);

    return mpi_new(n.size, n.size, 0);
}

struct mpi mpi_ctz(struct mpi n)
{
    if (n.lo)
        return mpi_new(n.size, ctz64(n.lo), 0);

    if (n.hi)
        return mpi_new(n.size, ctz64(n.hi) + 64, 0);

    return mpi_new(n.size, n.size, 0);
}

struct mpi mpi_cls(struct mpi n)
{
    if (mpi_ssign(n) < 0)
        n = mpi_bnot(n);

    return mpi_isub_imm_u(mpi_clz(n), 1);
}

struct mpi mpi_bnot(struct mpi n)
{
    return mpi_new(n.size, ~n.lo, ~n.hi);
}

struct mpi mpi_iabs(struct mpi n)
{
    return mpi_ssign(n) < 0 ? mpi_ineg(n) : n;
}

struct mpi mpi_ineg(struct mpi n)
{
    u64 lo = ~n.lo + 1;
    u64 hi = ~n.hi + !lo;
    return mpi_new(n.size, lo, hi);
}

struct mpi mpi_bswap(struct mpi n)
{
    if (n.size < 8)
        return n;

    u64 lo = bswap64(n.hi);
    u64 hi = bswap64(n.lo);

    s64 shift = 128 - n.size;
    return mpi_new(n.size, ushr64(lo, shift) | ushr64(hi, shift - 64), ushr64(hi, shift));
}

struct mpi mpi_isqrt(struct mpi n)
{
    if (!mpi_usign(n))
        return n;

    int k = mpi_ilog2(n) / 2 + 1;
    struct mpi x = mpi_ushr_imm_u(mpi_umax_new(n.size), n.size - k);

    while (true) {
        struct mpi q = mpi_udiv(n, x);
        if (mpi_uge(q, x))
            return x;

        x = mpi_iadd(q, mpi_ushr_imm_u(mpi_isub(x, q), 1));
    }
}

struct mpi mpi_bitrev(struct mpi n)
{
    u64 lo = bitrev64(n.hi);
    u64 hi = bitrev64(n.lo);

    s64 shift = 128 - n.size;
    return mpi_new(n.size, ushr64(lo, shift) | ushr64(hi, shift - 64), ushr64(hi, shift));
}

struct mpi mpi_popcnt(struct mpi n)
{
    return mpi_new(n.size, popcnt64(n.lo) + popcnt64(n.hi), 0);
}

struct mpi mpi_ireduce(struct mpi n, size_t size)
{
    assert(size <= n.size);
    return mpi_new(size, n.lo, n.hi);
}

struct mpi mpi_sextend(struct mpi n, size_t size)
{
    assert(n.size <= size);

    if (mpi_ssign(n) < 0) {
        u64 lo = n.lo | ishl64(u64(-1), n.size);
        u64 hi = n.hi | ~ushr64(u64(-1), 128 - n.size);
        return mpi_new(size, lo, hi);
    }

    return mpi_new(size, n.lo, n.hi);
}

struct mpi mpi_uextend(struct mpi n, size_t size)
{
    assert(n.size <= size);
    return mpi_new(size, n.lo, n.hi);
}

struct mpi mpi_smin(struct mpi a, struct mpi b)
{
    return mpi_slt(a, b) ? a : b;
}

struct mpi mpi_umin(struct mpi a, struct mpi b)
{
    return mpi_ult(a, b) ? a : b;
}

struct mpi mpi_smax(struct mpi a, struct mpi b)
{
    return mpi_sgt(a, b) ? a : b;
}

struct mpi mpi_umax(struct mpi a, struct mpi b)
{
    return mpi_ugt(a, b) ? a : b;
}

struct mpi mpi_pext(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);

    struct mpi bit = mpi_new(a.size, 1, 0);
    struct mpi result = mpi_umin_new(a.size);

    while (mpi_usign(b)) {
        struct mpi low = mpi_band(b, mpi_ineg(b));
        if (mpi_usign(mpi_band(a, low)))
            result = mpi_bor(result, bit);

        b = mpi_bxor(b, low);
        bit = mpi_ishl_imm_u(bit, 1);
    }

    return result;
}

struct mpi mpi_pdep(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);

    struct mpi result = mpi_umin_new(a.size);
    while (mpi_usign(b)) {
        struct mpi low = mpi_band(b, mpi_ineg(b));
        if (mpi_usign(mpi_band_imm_u(a, 1)))
            result = mpi_bor(result, low);

        b = mpi_bxor(b, low);
        a = mpi_ushr_imm_u(a, 1);
    }

    return result;
}

struct mpi mpi_clmul(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);

    struct mpi result = mpi_umin_new(a.size);
    while (mpi_usign(b)) {
        result = mpi_bxor(result, mpi_ishl(a, mpi_ctz(b)));
        b = mpi_band(b, mpi_isub_imm_u(b, 1));
    }

    return result;
}

struct mpi mpi_umulhi(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);

    struct mpi lo, hi;
    umul128(a, b, &lo, &hi);

    return mpi_ireduce(mpi_bor(mpi_ushr_imm_u(lo, a.size), mpi_ishl_imm_u(hi, 128 - a.size)), a.size);
}

struct mpi mpi_smulhi(struct mpi a, struct mpi b)
{
    struct mpi result = mpi_umulhi(a, b);
    if (mpi_ssign(a) < 0)
        result = mpi_isub(result, b);

    if (mpi_ssign(b) < 0)
        result = mpi_isub(result, a);

    return result;
}

struct mpi mpi_uadd_sat(struct mpi a, struct mpi b)
{
    bool overflow;
    struct mpi result = mpi_uadd_overflow(a, b, &overflow);

    return overflow ? mpi_umax_new(a.size) : result;
}

struct mpi mpi_sadd_sat(struct mpi a, struct mpi b)
{
    bool overflow;
    struct mpi result = mpi_sadd_overflow(a, b, &overflow);

    if (!overflow)
        return result;

    return mpi_ssign(a) < 0 ? mpi_smin_new(a.size) : mpi_smax_new(a.size);
}

struct mpi mpi_usub_sat(struct mpi a, struct mpi b)
{
    bool overflow;
    struct mpi result = mpi_usub_overflow(a, b, &overflow);

    return overflow ? mpi_umin_new(a.size) : result;
}

struct mpi mpi_ssub_sat(struct mpi a, struct mpi b)
{
    bool overflow;
    struct mpi result = mpi_ssub_overflow(a, b, &overflow);

    if (!overflow)
        return result;

    return mpi_ssign(a) < 0 ? mpi_smin_new(a.size) : mpi_smax_new(a.size);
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

int mpi_ucmp_imm_s(struct mpi n, s64 imm)
{
    return mpi_ucmp(n, imm_s(n, imm));
}

int mpi_ucmp_imm_u(struct mpi n, u64 imm)
{
    return mpi_ucmp(n, imm_u(n, imm));
}

int mpi_scmp(struct mpi a, struct mpi b)
{
    struct mpi smin = mpi_smin_new(a.size);
    return mpi_ucmp(mpi_bxor(a, smin), mpi_bxor(b, smin));
}

int mpi_scmp_imm_s(struct mpi n, s64 imm)
{
    return mpi_scmp(n, imm_s(n, imm));
}

int mpi_scmp_imm_u(struct mpi n, u64 imm)
{
    return mpi_scmp(n, imm_u(n, imm));
}

bool mpi_eq(struct mpi a, struct mpi b)
{
    return mpi_ucmp(a, b) == 0;
}

bool mpi_eq_imm_s(struct mpi n, s64 imm)
{
    return mpi_eq(n, imm_s(n, imm));
}

bool mpi_eq_imm_u(struct mpi n, u64 imm)
{
    return mpi_eq(n, imm_u(n, imm));
}

bool mpi_ne(struct mpi a, struct mpi b)
{
    return mpi_ucmp(a, b) != 0;
}

bool mpi_ne_imm_s(struct mpi n, s64 imm)
{
    return mpi_ne(n, imm_s(n, imm));
}

bool mpi_ne_imm_u(struct mpi n, u64 imm)
{
    return mpi_ne(n, imm_u(n, imm));
}

bool mpi_slt(struct mpi a, struct mpi b)
{
    return mpi_scmp(a, b) < 0;
}

bool mpi_slt_imm_s(struct mpi n, s64 imm)
{
    return mpi_slt(n, imm_s(n, imm));
}

bool mpi_slt_imm_u(struct mpi n, u64 imm)
{
    return mpi_slt(n, imm_u(n, imm));
}

bool mpi_ult(struct mpi a, struct mpi b)
{
    return mpi_ucmp(a, b) < 0;
}

bool mpi_ult_imm_s(struct mpi n, s64 imm)
{
    return mpi_ult(n, imm_s(n, imm));
}

bool mpi_ult_imm_u(struct mpi n, u64 imm)
{
    return mpi_ult(n, imm_u(n, imm));
}

bool mpi_sge(struct mpi a, struct mpi b)
{
    return mpi_scmp(a, b) >= 0;
}

bool mpi_sge_imm_s(struct mpi n, s64 imm)
{
    return mpi_sge(n, imm_s(n, imm));
}

bool mpi_sge_imm_u(struct mpi n, u64 imm)
{
    return mpi_sge(n, imm_u(n, imm));
}

bool mpi_uge(struct mpi a, struct mpi b)
{
    return mpi_ucmp(a, b) >= 0;
}

bool mpi_uge_imm_s(struct mpi n, s64 imm)
{
    return mpi_uge(n, imm_s(n, imm));
}

bool mpi_uge_imm_u(struct mpi n, u64 imm)
{
    return mpi_uge(n, imm_u(n, imm));
}

bool mpi_sgt(struct mpi a, struct mpi b)
{
    return mpi_scmp(a, b) > 0;
}

bool mpi_sgt_imm_s(struct mpi n, s64 imm)
{
    return mpi_sgt(n, imm_s(n, imm));
}

bool mpi_sgt_imm_u(struct mpi n, u64 imm)
{
    return mpi_sgt(n, imm_u(n, imm));
}

bool mpi_ugt(struct mpi a, struct mpi b)
{
    return mpi_ucmp(a, b) > 0;
}

bool mpi_ugt_imm_s(struct mpi n, s64 imm)
{
    return mpi_ugt(n, imm_s(n, imm));
}

bool mpi_ugt_imm_u(struct mpi n, u64 imm)
{
    return mpi_ugt(n, imm_u(n, imm));
}

bool mpi_sle(struct mpi a, struct mpi b)
{
    return mpi_scmp(a, b) <= 0;
}

bool mpi_sle_imm_s(struct mpi n, s64 imm)
{
    return mpi_sle(n, imm_s(n, imm));
}

bool mpi_sle_imm_u(struct mpi n, u64 imm)
{
    return mpi_sle(n, imm_u(n, imm));
}

bool mpi_ule(struct mpi a, struct mpi b)
{
    return mpi_ucmp(a, b) <= 0;
}

bool mpi_ule_imm_s(struct mpi n, s64 imm)
{
    return mpi_ule(n, imm_s(n, imm));
}

bool mpi_ule_imm_u(struct mpi n, u64 imm)
{
    return mpi_ule(n, imm_u(n, imm));
}

struct mpi mpi_iadd(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);

    u1 carry;
    u64 lo = uadd64(a.lo, b.lo, &carry);
    u64 hi = a.hi + b.hi + carry;

    return mpi_new(a.size, lo, hi);
}

struct mpi mpi_iadd_imm_s(struct mpi n, s64 imm)
{
    return mpi_iadd(n, imm_s(n, imm));
}

struct mpi mpi_iadd_imm_u(struct mpi n, u64 imm)
{
    return mpi_iadd(n, imm_u(n, imm));
}

struct mpi mpi_isub(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);

    u1 borrow = a.lo < b.lo;
    u64 lo = a.lo - b.lo;
    u64 hi = a.hi - b.hi - borrow;

    return mpi_new(a.size, lo, hi);
}

struct mpi mpi_isub_imm_s(struct mpi n, s64 imm)
{
    return mpi_isub(n, imm_s(n, imm));
}

struct mpi mpi_isub_imm_u(struct mpi n, u64 imm)
{
    return mpi_isub(n, imm_u(n, imm));
}

struct mpi mpi_imul(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);

    u64 lo, hi;
    imul64(a.lo, b.lo, &lo, &hi);

    return mpi_new(a.size, lo, hi + a.lo * b.hi + a.hi * b.lo);
}

struct mpi mpi_imul_imm_s(struct mpi n, s64 imm)
{
    return mpi_imul(n, imm_s(n, imm));
}

struct mpi mpi_imul_imm_u(struct mpi n, u64 imm)
{
    return mpi_imul(n, imm_u(n, imm));
}

struct mpi mpi_udiv(struct mpi a, struct mpi b)
{
    struct mpi q, r;
    mpi_udivrem(a, b, &q, &r);
    return q;
}

struct mpi mpi_udiv_imm_s(struct mpi n, s64 imm)
{
    return mpi_udiv(n, imm_s(n, imm));
}

struct mpi mpi_udiv_imm_u(struct mpi n, u64 imm)
{
    return mpi_udiv(n, imm_u(n, imm));
}

struct mpi mpi_sdiv(struct mpi a, struct mpi b)
{
    struct mpi q, r;
    mpi_sdivrem(a, b, &q, &r);
    return q;
}

struct mpi mpi_sdiv_imm_s(struct mpi n, s64 imm)
{
    return mpi_sdiv(n, imm_s(n, imm));
}

struct mpi mpi_sdiv_imm_u(struct mpi n, u64 imm)
{
    return mpi_sdiv(n, imm_u(n, imm));
}

struct mpi mpi_urem(struct mpi a, struct mpi b)
{
    struct mpi q, r;
    mpi_udivrem(a, b, &q, &r);
    return r;
}

struct mpi mpi_urem_imm_s(struct mpi n, s64 imm)
{
    return mpi_urem(n, imm_s(n, imm));
}

struct mpi mpi_urem_imm_u(struct mpi n, u64 imm)
{
    return mpi_urem(n, imm_u(n, imm));
}

struct mpi mpi_srem(struct mpi a, struct mpi b)
{
    struct mpi q, r;
    mpi_sdivrem(a, b, &q, &r);
    return r;
}

struct mpi mpi_srem_imm_s(struct mpi n, s64 imm)
{
    return mpi_srem(n, imm_s(n, imm));
}

struct mpi mpi_srem_imm_u(struct mpi n, u64 imm)
{
    return mpi_srem(n, imm_u(n, imm));
}

struct mpi mpi_band(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);
    return mpi_new(a.size, a.lo & b.lo, a.hi & b.hi);
}

struct mpi mpi_band_imm_s(struct mpi n, s64 imm)
{
    return mpi_band(n, imm_s(n, imm));
}

struct mpi mpi_band_imm_u(struct mpi n, u64 imm)
{
    return mpi_band(n, imm_u(n, imm));
}

struct mpi mpi_bor(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);
    return mpi_new(a.size, a.lo | b.lo, a.hi | b.hi);
}

struct mpi mpi_bor_imm_s(struct mpi n, s64 imm)
{
    return mpi_bor(n, imm_s(n, imm));
}

struct mpi mpi_bor_imm_u(struct mpi n, u64 imm)
{
    return mpi_bor(n, imm_u(n, imm));
}

struct mpi mpi_bxor(struct mpi a, struct mpi b)
{
    mpi_assert(a, b);
    return mpi_new(a.size, a.lo ^ b.lo, a.hi ^ b.hi);
}

struct mpi mpi_bxor_imm_s(struct mpi n, s64 imm)
{
    return mpi_bxor(n, imm_s(n, imm));
}

struct mpi mpi_bxor_imm_u(struct mpi n, u64 imm)
{
    return mpi_bxor(n, imm_u(n, imm));
}

struct mpi mpi_rotl(struct mpi a, struct mpi b)
{
    return mpi_fshl(a, a, b);
}

struct mpi mpi_rotl_imm_s(struct mpi n, s64 imm)
{
    return mpi_rotl(n, imm_s(n, imm));
}

struct mpi mpi_rotl_imm_u(struct mpi n, u64 imm)
{
    return mpi_rotl(n, imm_u(n, imm));
}

struct mpi mpi_rotr(struct mpi a, struct mpi b)
{
    return mpi_fshr(a, a, b);
}

struct mpi mpi_rotr_imm_s(struct mpi n, s64 imm)
{
    return mpi_rotr(n, imm_s(n, imm));
}

struct mpi mpi_rotr_imm_u(struct mpi n, u64 imm)
{
    return mpi_rotr(n, imm_u(n, imm));
}

struct mpi mpi_ishl(struct mpi a, struct mpi b)
{
    if (b.hi || b.lo >= a.size)
        return mpi_umin_new(a.size);

    s64 imm = b.lo;
    return mpi_new(a.size, ishl64(a.lo, imm), ishl64(a.hi, imm) | ishl64(a.lo, imm - 64));
}

struct mpi mpi_ishl_imm_s(struct mpi n, s64 imm)
{
    return mpi_ishl(n, imm_s(n, imm));
}

struct mpi mpi_ishl_imm_u(struct mpi n, u64 imm)
{
    return mpi_ishl(n, imm_u(n, imm));
}

struct mpi mpi_sshr(struct mpi a, struct mpi b)
{
    if (mpi_ssign(a) < 0)
        return mpi_bnot(mpi_ushr(mpi_bnot(a), b));

    return mpi_ushr(a, b);
}

struct mpi mpi_sshr_imm_s(struct mpi n, s64 imm)
{
    return mpi_sshr(n, imm_s(n, imm));
}

struct mpi mpi_sshr_imm_u(struct mpi n, u64 imm)
{
    return mpi_sshr(n, imm_u(n, imm));
}

struct mpi mpi_ushr(struct mpi a, struct mpi b)
{
    if (b.hi || b.lo >= a.size)
        return mpi_umin_new(a.size);

    s64 imm = b.lo;
    return mpi_new(a.size, ushr64(a.lo, imm) | ushr64(a.hi, imm - 64), ushr64(a.hi, imm));
}

struct mpi mpi_ushr_imm_s(struct mpi n, s64 imm)
{
    return mpi_ushr(n, imm_s(n, imm));
}

struct mpi mpi_ushr_imm_u(struct mpi n, u64 imm)
{
    return mpi_ushr(n, imm_u(n, imm));
}

struct mpi mpi_fshl(struct mpi a, struct mpi b, struct mpi c)
{
    mpi_assert(a, b);
    mpi_assert(a, c);

    size_t shift = mpi_to_u64(mpi_urem_imm_u(c, a.size));
    return mpi_bor(mpi_ishl_imm_u(a, shift), mpi_ushr_imm_u(b, a.size - shift));
}

struct mpi mpi_fshr(struct mpi a, struct mpi b, struct mpi c)
{
    mpi_assert(a, b);
    mpi_assert(a, c);

    size_t shift = mpi_to_u64(mpi_urem_imm_u(c, a.size));
    return mpi_bor(mpi_ishl_imm_u(a, a.size - shift), mpi_ushr_imm_u(b, shift));
}

struct mpi mpi_uadd_overflow(struct mpi a, struct mpi b, bool *overflow)
{
    struct mpi result = mpi_iadd(a, b);
    *overflow = mpi_ult(result, a);
    return result;
}

struct mpi mpi_sadd_overflow(struct mpi a, struct mpi b, bool *overflow)
{
    struct mpi result = mpi_iadd(a, b);
    bool s1 = mpi_signbit(a);
    bool s2 = mpi_signbit(b);
    *overflow = (s1 == s2 && s1 != mpi_signbit(result));
    return result;
}

struct mpi mpi_usub_overflow(struct mpi a, struct mpi b, bool *overflow)
{
    struct mpi result = mpi_isub(a, b);
    *overflow = mpi_ult(a, b);
    return result;
}

struct mpi mpi_ssub_overflow(struct mpi a, struct mpi b, bool *overflow)
{
    struct mpi result = mpi_isub(a, b);
    bool s1 = mpi_signbit(a);
    bool s2 = mpi_signbit(b);
    *overflow = (s1 != s2 && s1 != mpi_signbit(result));
    return result;
}

struct mpi mpi_umul_overflow(struct mpi a, struct mpi b, bool *overflow)
{
    struct mpi result = mpi_imul(a, b);
    *overflow = mpi_usign(b) && mpi_ne(mpi_udiv(result, b), a);
    return result;
}

struct mpi mpi_smul_overflow(struct mpi a, struct mpi b, bool *overflow)
{
    struct mpi result = mpi_imul(a, b);

    struct mpi abs_a = mpi_iabs(a);
    struct mpi abs_b = mpi_iabs(b);

    bool unsigned_overflow;
    struct mpi magnitude = mpi_umul_overflow(abs_a, abs_b, &unsigned_overflow);

    bool negative = mpi_ssign(a) * mpi_ssign(b) < 0;
    struct mpi limit = mpi_smin_new(a.size);

    *overflow = unsigned_overflow || (negative ? mpi_ugt(magnitude, limit) : mpi_uge(magnitude, limit));
    return result;
}

void mpi_udivrem(struct mpi a, struct mpi b, struct mpi *q, struct mpi *r)
{
    mpi_assert(a, b);
    assert(mpi_usign(b));

    if (!a.hi && !b.hi) {
        *q = mpi_new(a.size, a.lo / b.lo, 0);
        *r = mpi_new(a.size, a.lo % b.lo, 0);
        return;
    }

    if (!b.hi) {
        u64 rem;
        u64 div = udiv128(a.lo, a.hi % b.lo, b.lo, &rem);
        *q = mpi_new(a.size, div, a.hi / b.lo);
        *r = mpi_new(a.size, rem, 0);
        return;
    }

    if (mpi_ult(a, b)) {
        *q = mpi_umin_new(a.size);
        *r = a;
        return;
    }

    struct mpi rest = mpi_isub(a, b);
    if (mpi_ult(rest, b)) {
        *q = mpi_new(a.size, 1, 0);
        *r = rest;
        return;
    }

    u64 s = clz64(b.hi);
    u64 d = ishl64(b.hi, s) | ushr64(b.lo, 64 - s);
    struct mpi n = mpi_ushr_imm_u(a, 1);

    u64 rem;
    u64 div = udiv128(n.lo, n.hi, d, &rem) >> (63 - s);

    *q = mpi_new(a.size, div - 1, 0);
    *r = mpi_isub(a, mpi_imul(*q, b));

    if (mpi_uge(*r, b)) {
        *q = mpi_iadd_imm_u(*q, 1);
        *r = mpi_isub(*r, b);
    }
}

void mpi_sdivrem(struct mpi a, struct mpi b, struct mpi *q, struct mpi *r)
{
    mpi_assert(a, b);
    assert(mpi_usign(b));

    struct mpi m = mpi_iabs(a);
    struct mpi n = mpi_iabs(b);
    mpi_udivrem(m, n, q, r);

    if ((mpi_ssign(a) < 0) != (mpi_ssign(b) < 0)) {
        *q = mpi_ineg(*q);
    }

    if (mpi_ssign(a) < 0) {
        *r = mpi_ineg(*r);
    }
}

void mpi_memcpy(void *dst, struct mpi src)
{
    size_t size = (src.size + 7) / 8;
    if (size > 8) {
        memcpy(dst, &src.lo, 8);
        memcpy((char *)dst + 8, &src.hi, size - 8);
    } else {
        memcpy(dst, &src.lo, size);
    }
}

static void mpi_put(FFILE *stream, struct mpi n)
{
    struct mpi q, r;
    mpi_udivrem(n, imm_u(n, 10), &q, &r);

    if (mpi_usign(q))
        mpi_put(stream, q);

    fcc_putc(stream, '0' + mpi_to_u64(r));
}

void mpi_format(FFILE *stream, va_list *pvlist)
{
    struct mpi n = va_arg(*pvlist, struct mpi);
    if (n.size < 4)
        n = mpi_uextend(n, 4);

    mpi_put(stream, n);
}

static int digit_value(char c)
{
    if ('0' <= c && c <= '9')
        return c - '0';

    if ('a' <= c && c <= 'f')
        return (c - 'a') + 10;

    if ('A' <= c && c <= 'F')
        return (c - 'A') + 10;

    return -1;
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

    struct mpi result = mpi_new(128, 0, 0);
    while (p < end) {
        if (*p == '\'') {
            p++;
            continue;
        }

        int digit = digit_value(*p);
        if (digit < 0 || digit >= base)
            break;

        result = mpi_imul_imm_u(result, base);
        result = mpi_iadd_imm_u(result, digit);
        p++;
    }

    *endptr = sv_slice(string, p - string.data, end - string.data);
    return result;
}
