// RUN: %cc -std=c23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.clang.ll %s
// RUN: llvm-diff %t.aarch64-linux.fcc.ll %t.aarch64-linux.clang.ll
// RUN: %cc -std=c23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.clang.ll %s
// RUN: llvm-diff %t.aarch64-darwin.fcc.ll %t.aarch64-darwin.clang.ll
// RUN: %cc -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.clang.ll %s
// RUN: llvm-diff %t.x86_64-linux.fcc.ll %t.x86_64-linux.clang.ll
// RUN: %cc -std=c23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.clang.ll %s
// RUN: llvm-diff %t.x86_64-darwin.fcc.ll %t.x86_64-darwin.clang.ll

typedef unsigned _BitInt(24) uint24_t;

enum SignedEnum { SignedEnumNegative = -1 };
static_assert(__builtin_elementwise_abs((enum SignedEnum)-1) == 1);

static_assert(__builtin_elementwise_abs((signed char)-0x12) == 0x12);
static_assert(__builtin_elementwise_abs((signed char)-0x80) == (signed char)-0x80);
static_assert(__builtin_elementwise_abs(-0x12345678) == 0x12345678);
static_assert(__builtin_elementwise_abs(-3.5f) == 3.5f);
static_assert(__builtin_elementwise_abs(-3.5) == 3.5);
static_assert(__builtin_elementwise_abs(-3.5L) == 3.5L);

static_assert(__builtin_elementwise_add_sat(1, 2) == 3);
static_assert(__builtin_elementwise_add_sat(2147483647, 1) == 2147483647);
static_assert(__builtin_elementwise_add_sat(-2147483647 - 1, -1) == -2147483647 - 1);
static_assert(__builtin_elementwise_add_sat(4294967295u, 1u) == 4294967295u);
static_assert(__builtin_elementwise_add_sat((unsigned char)255, (unsigned char)1) == (unsigned char)255);

static_assert(__builtin_elementwise_sub_sat(3, 1) == 2);
static_assert(__builtin_elementwise_sub_sat(-2147483647 - 1, 1) == -2147483647 - 1);
static_assert(__builtin_elementwise_sub_sat(2147483647, -1) == 2147483647);
static_assert(__builtin_elementwise_sub_sat(0u, 1u) == 0u);
static_assert(__builtin_elementwise_sub_sat((signed char)-128, (signed char)1) == (signed char)-128);

static_assert(__builtin_elementwise_bitreverse((_Bool)1) == 1);
static_assert(__builtin_elementwise_bitreverse((unsigned char)0x12) == 0x48);
static_assert(__builtin_elementwise_bitreverse((signed char)0x01) == (signed char)0x80);
static_assert(__builtin_elementwise_bitreverse(0x12345678u) == 0x1e6a2c48u);
static_assert(__builtin_elementwise_bitreverse((uint24_t)0x123456) == (uint24_t)0x6a2c48);

static_assert(__builtin_elementwise_fma(2.0f, 3.0f, 4.0f) == 10.0f);
static_assert(__builtin_elementwise_fma(2.0, 3.0, 4.0) == 10.0);
static_assert(__builtin_elementwise_fma(-2.5, 4.0, 1.25) == -8.75);
static_assert(__builtin_elementwise_fma(1.0, 1.0, -1.0) == 0.0);
static_assert(__builtin_elementwise_fma(0x1.0000001p0, 0x1.0000001p0, -1.0) == 0x1.00000008p-27);
static_assert(__builtin_elementwise_fma(0x1.0000000000001p0, 0x1.0000000000001p0, -0x1.0000000000002p0) == 0x1p-104);
static_assert(__builtin_elementwise_fma(1.5, 1.5, -2.25) == 0.0);
static_assert(__builtin_elementwise_fma(1.0, 1.0, 0x1.000001p-53) == 0x1.0000000000001p0);

static_assert(__builtin_elementwise_fshl(0x12345678u, 0x9abcdef0u, 8u) == 0x3456789au);
static_assert(__builtin_elementwise_fshl(0x12345678u, 0x9abcdef0u, 0u) == 0x12345678u);
static_assert(__builtin_elementwise_fshl(0x12345678u, 0x9abcdef0u, 36u) == 0x23456789u);
static_assert(__builtin_elementwise_fshl((unsigned char)0x12, (unsigned char)0x34, (unsigned char)4) == 0x23);
static_assert(__builtin_elementwise_fshl(-1, 0, 4) == -16);

static_assert(__builtin_elementwise_fshr(0x12345678u, 0x9abcdef0u, 8u) == 0x789abcdeu);
static_assert(__builtin_elementwise_fshr(0x12345678u, 0x9abcdef0u, 0u) == 0x9abcdef0u);
static_assert(__builtin_elementwise_fshr(0x12345678u, 0x9abcdef0u, 36u) == 0x89abcdefu);
static_assert(__builtin_elementwise_fshr((signed char)0x12, (signed char)0x34, (signed char)4) == (signed char)0x23);
static_assert(__builtin_elementwise_fshr(1, 0, -1) == 2);

static_assert(__builtin_elementwise_max(-1, 2) == 2);
static_assert(__builtin_elementwise_max(-1u, 2u) == -1u);
static_assert(__builtin_elementwise_max((signed char)-1, (signed char)-2) == (signed char)-1);

static_assert(__builtin_elementwise_min(-1, 2) == -1);
static_assert(__builtin_elementwise_min(-1u, 2u) == 2u);
static_assert(__builtin_elementwise_min((signed char)-1, (signed char)-2) == (signed char)-2);

static_assert(__builtin_elementwise_pext(0x12345678u, 0xff00ff00u) == 0x1256u);
static_assert(__builtin_elementwise_pext(0xffffffffu, 0x0f0f0f0fu) == 0xffffu);
static_assert(__builtin_elementwise_pext((unsigned char)0xff, (unsigned char)0xaa) == 0x0f);
static_assert(__builtin_elementwise_pext(0x12345678u, 0u) == 0u);
static_assert(__builtin_elementwise_pext(7u, 0xffffffffu) == 7u);

static_assert(__builtin_elementwise_pdep(0x12345678u, 0xff00ff00u) == 0x56007800u);
static_assert(__builtin_elementwise_pdep(0xffffffffu, 0x0f0f0f0fu) == 0x0f0f0f0fu);
static_assert(__builtin_elementwise_pdep((unsigned char)0xff, (unsigned char)0xaa) == (unsigned char)0xaa);
static_assert(__builtin_elementwise_pdep(0x12345678u, 0u) == 0u);
static_assert(__builtin_elementwise_pdep(-1, -1) == -1);

static_assert(__builtin_elementwise_popcount((unsigned char)0xff) == 8);
static_assert(__builtin_elementwise_popcount(-1) == 32);
static_assert(__builtin_elementwise_popcount(0x12345678u) == 13);

static_assert(__builtin_elementwise_clmul(1u, 12345u) == 12345u);
static_assert(__builtin_elementwise_clmul(0u, 12345u) == 0u);
static_assert(__builtin_elementwise_clmul(3u, 3u) == 5u);
static_assert(__builtin_elementwise_clmul(0x12345678u, 0x9abcdef0u) == 0x5cd25a80u);
static_assert(__builtin_elementwise_clmul(0xffffffffu, 0xffffffffu) == 0x55555555u);
static_assert(__builtin_elementwise_clmul((unsigned char)0x12, (unsigned char)0x34) == 0x28);
static_assert(__builtin_elementwise_clmul(-1, -1) == 0x55555555);

static_assert(__builtin_elementwise_clzg((unsigned char)1) == 7);
static_assert(__builtin_elementwise_clzg(0x00345678u) == 10);
static_assert(__builtin_elementwise_clzg(0u, 32u) == 32);

static_assert(__builtin_elementwise_ctzg((unsigned char)8) == 3);
static_assert(__builtin_elementwise_ctzg(0x12345000u) == 12);
static_assert(__builtin_elementwise_ctzg(0u, 32u) == 32);

signed char elementwise_abs_i8(signed char value)
{
    return __builtin_elementwise_abs(value);
}

int elementwise_abs_i32(int value)
{
    return __builtin_elementwise_abs(value);
}

float elementwise_abs_f32(float value)
{
    return __builtin_elementwise_abs(value);
}

double elementwise_abs_f64(double value)
{
    return __builtin_elementwise_abs(value);
}

long double elementwise_abs_f80(long double value)
{
    return __builtin_elementwise_abs(value);
}

_Float16 elementwise_abs_f16(_Float16 value)
{
    return __builtin_elementwise_abs(value);
}

float elementwise_fma_f32(float value, float mul, float add)
{
    return __builtin_elementwise_fma(value, mul, add);
}

double elementwise_fma_f64(double value, double mul, double add)
{
    return __builtin_elementwise_fma(value, mul, add);
}

_Float16 elementwise_fma_f16(_Float16 value, _Float16 mul, _Float16 add)
{
    return __builtin_elementwise_fma(value, mul, add);
}

int elementwise_add_sat_i32(int lhs, int rhs)
{
    return __builtin_elementwise_add_sat(lhs, rhs);
}

unsigned int elementwise_add_sat_u32(unsigned int lhs, unsigned int rhs)
{
    return __builtin_elementwise_add_sat(lhs, rhs);
}

signed char elementwise_add_sat_i8(signed char lhs, signed char rhs)
{
    return __builtin_elementwise_add_sat(lhs, rhs);
}

int elementwise_sub_sat_i32(int lhs, int rhs)
{
    return __builtin_elementwise_sub_sat(lhs, rhs);
}

unsigned int elementwise_sub_sat_u32(unsigned int lhs, unsigned int rhs)
{
    return __builtin_elementwise_sub_sat(lhs, rhs);
}

unsigned char elementwise_sub_sat_u8(unsigned char lhs, unsigned char rhs)
{
    return __builtin_elementwise_sub_sat(lhs, rhs);
}

unsigned char elementwise_bitreverse_u8(unsigned char value)
{
    return __builtin_elementwise_bitreverse(value);
}

unsigned int elementwise_bitreverse_u32(unsigned int value)
{
    return __builtin_elementwise_bitreverse(value);
}

unsigned int elementwise_fshl_u32(unsigned int lhs, unsigned int rhs, unsigned int amount)
{
    return __builtin_elementwise_fshl(lhs, rhs, amount);
}

int elementwise_fshl_i32(int lhs, int rhs, int amount)
{
    return __builtin_elementwise_fshl(lhs, rhs, amount);
}

unsigned char elementwise_fshl_u8(unsigned char lhs, unsigned char rhs, unsigned char amount)
{
    return __builtin_elementwise_fshl(lhs, rhs, amount);
}

unsigned int elementwise_fshr_u32(unsigned int lhs, unsigned int rhs, unsigned int amount)
{
    return __builtin_elementwise_fshr(lhs, rhs, amount);
}

signed char elementwise_fshr_i8(signed char lhs, signed char rhs, signed char amount)
{
    return __builtin_elementwise_fshr(lhs, rhs, amount);
}

unsigned long long elementwise_fshr_u64(unsigned long long lhs, unsigned long long rhs, unsigned long long amount)
{
    return __builtin_elementwise_fshr(lhs, rhs, amount);
}

int elementwise_max_i32(int lhs, int rhs)
{
    return __builtin_elementwise_max(lhs, rhs);
}

unsigned int elementwise_max_u32(unsigned int lhs, unsigned int rhs)
{
    return __builtin_elementwise_max(lhs, rhs);
}

double elementwise_max_f64(double lhs, double rhs)
{
    return __builtin_elementwise_max(lhs, rhs);
}

int elementwise_min_i32(int lhs, int rhs)
{
    return __builtin_elementwise_min(lhs, rhs);
}

unsigned int elementwise_min_u32(unsigned int lhs, unsigned int rhs)
{
    return __builtin_elementwise_min(lhs, rhs);
}

double elementwise_min_f64(double lhs, double rhs)
{
    return __builtin_elementwise_min(lhs, rhs);
}

unsigned int elementwise_pext_u32(unsigned int value, unsigned int mask)
{
    return __builtin_elementwise_pext(value, mask);
}

unsigned char elementwise_pext_u8(unsigned char value, unsigned char mask)
{
    return __builtin_elementwise_pext(value, mask);
}

unsigned int elementwise_pdep_u32(unsigned int value, unsigned int mask)
{
    return __builtin_elementwise_pdep(value, mask);
}

unsigned long long elementwise_pdep_u64(unsigned long long value, unsigned long long mask)
{
    return __builtin_elementwise_pdep(value, mask);
}

unsigned char elementwise_popcount_u8(unsigned char value)
{
    return __builtin_elementwise_popcount(value);
}

unsigned int elementwise_popcount_u32(unsigned int value)
{
    return __builtin_elementwise_popcount(value);
}

unsigned int elementwise_clmul_u32(unsigned int lhs, unsigned int rhs)
{
    return __builtin_elementwise_clmul(lhs, rhs);
}

unsigned char elementwise_clmul_u8(unsigned char lhs, unsigned char rhs)
{
    return __builtin_elementwise_clmul(lhs, rhs);
}

unsigned long long elementwise_clmul_u64(unsigned long long lhs, unsigned long long rhs)
{
    return __builtin_elementwise_clmul(lhs, rhs);
}

unsigned int elementwise_clzg_u32(unsigned int value)
{
    return __builtin_elementwise_clzg(value);
}

unsigned int elementwise_clzg_u32_fallback(unsigned int value, unsigned int fallback)
{
    return __builtin_elementwise_clzg(value, fallback);
}

unsigned int elementwise_ctzg_u32(unsigned int value)
{
    return __builtin_elementwise_ctzg(value);
}

unsigned int elementwise_ctzg_u32_fallback(unsigned int value, unsigned int fallback)
{
    return __builtin_elementwise_ctzg(value, fallback);
}
