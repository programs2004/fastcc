// RUN: %cc -fllvm -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.clang.ll %s
// RUN: llvm-diff %t.aarch64-linux.fcc.ll %t.aarch64-linux.clang.ll
// RUN: %cc -fllvm -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.clang.ll %s
// RUN: llvm-diff %t.aarch64-darwin.fcc.ll %t.aarch64-darwin.clang.ll
// RUN: %cc -fllvm -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.clang.ll %s
// RUN: llvm-diff %t.x86_64-linux.fcc.ll %t.x86_64-linux.clang.ll
// RUN: %cc -fllvm -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.fcc.ll %s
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

unsigned int elementwise_clzg_u32_zero_fallback(unsigned int fallback)
{
    return __builtin_elementwise_clzg(0u, fallback);
}

unsigned int elementwise_ctzg_u32(unsigned int value)
{
    return __builtin_elementwise_ctzg(value);
}

unsigned int elementwise_ctzg_u32_fallback(unsigned int value, unsigned int fallback)
{
    return __builtin_elementwise_ctzg(value, fallback);
}

typedef int int4 __attribute__((vector_size(16)));
typedef unsigned int uint4 __attribute__((vector_size(16)));
typedef unsigned int uint8 __attribute__((vector_size(32)));
typedef unsigned char uchar4 __attribute__((vector_size(4)));
typedef float float4 __attribute__((vector_size(16)));
typedef double double2 __attribute__((vector_size(16)));
typedef int ext_int3 __attribute__((ext_vector_type(3)));
typedef int ext_int4 __attribute__((ext_vector_type(4)));
typedef float ext_float3 __attribute__((ext_vector_type(3)));
typedef float ext_float4 __attribute__((ext_vector_type(4)));
typedef short short2 __attribute__((vector_size(4)));
typedef short short8 __attribute__((vector_size(16)));
typedef float float8 __attribute__((vector_size(32)));
typedef bool ext_bool8 __attribute__((ext_vector_type(8)));

constexpr int4 int4_value = {-1, 2, -2147483647 - 1, 2147483647};
constexpr uint4 uint4_value = {0u, 1u, 0x80u, 0xf0f0u};
constexpr uint4 uint4_mask = {6u, 6u, 0xf0u, 0xff00u};
constexpr uchar4 uchar4_value = {0x12, 0x80, 1, 0};
constexpr float4 float4_value = {-1.5f, 2.0f, -0.0f, 3.0f};
constexpr ext_int3 ext_int3_value = {-3, 4, -5};
constexpr ext_bool8 ext_bool8_value = {true, false, true, true, false, false, true, false};

constexpr int4 int4_abs = __builtin_elementwise_abs(int4_value);
static_assert(int4_abs[0] == 1 && int4_abs[1] == 2 && int4_abs[2] == -2147483647 - 1 && int4_abs[3] == 2147483647);

constexpr float4 float4_abs = __builtin_elementwise_abs(float4_value);
static_assert(float4_abs[0] == 1.5f && float4_abs[1] == 2.0f && float4_abs[2] == 0.0f && float4_abs[3] == 3.0f);

constexpr ext_int3 ext_int3_abs = __builtin_elementwise_abs(ext_int3_value);
static_assert(ext_int3_abs[0] == 3 && ext_int3_abs[1] == 4 && ext_int3_abs[2] == 5);

constexpr int4 int4_add_sat = __builtin_elementwise_add_sat(int4_value, int4_value);
static_assert(int4_add_sat[0] == -2 && int4_add_sat[2] == -2147483647 - 1 && int4_add_sat[3] == 2147483647);

constexpr uint4 uint4_sub_sat = __builtin_elementwise_sub_sat(uint4_value, (uint4){1u, 1u, 1u, 1u});
static_assert(uint4_sub_sat[0] == 0u && uint4_sub_sat[1] == 0u && uint4_sub_sat[2] == 0x7fu);

constexpr uchar4 uchar4_bitreverse = __builtin_elementwise_bitreverse(uchar4_value);
static_assert(uchar4_bitreverse[0] == 0x48 && uchar4_bitreverse[1] == 1 && uchar4_bitreverse[2] == 0x80);

constexpr uint4 uint4_clmul = __builtin_elementwise_clmul(uint4_value, (uint4){3u, 3u, 3u, 1u});
static_assert(uint4_clmul[0] == 0u && uint4_clmul[1] == 3u && uint4_clmul[2] == 0x180u && uint4_clmul[3] == 0xf0f0u);

constexpr uint4 uint4_clzg = __builtin_elementwise_clzg(uint4_value, (uint4){7u, 7u, 7u, 7u});
static_assert(uint4_clzg[0] == 7u && uint4_clzg[1] == 31u && uint4_clzg[2] == 24u && uint4_clzg[3] == 16u);

constexpr uint4 uint4_ctzg = __builtin_elementwise_ctzg(uint4_value, (uint4){7u, 7u, 7u, 7u});
static_assert(uint4_ctzg[0] == 7u && uint4_ctzg[1] == 0u && uint4_ctzg[2] == 7u && uint4_ctzg[3] == 4u);

constexpr float4 float4_fma = __builtin_elementwise_fma(float4_value, float4_value, (float4){1.0f, 1.0f, 1.0f, 1.0f});
static_assert(float4_fma[0] == 3.25f && float4_fma[1] == 5.0f && float4_fma[2] == 1.0f && float4_fma[3] == 10.0f);

constexpr uint4 uint4_fshl = __builtin_elementwise_fshl(uint4_value, uint4_value, (uint4){1u, 1u, 1u, 36u});
static_assert(uint4_fshl[0] == 0u && uint4_fshl[1] == 2u && uint4_fshl[2] == 0x100u && uint4_fshl[3] == 0xf0f00u);

constexpr uint4 uint4_fshr = __builtin_elementwise_fshr(uint4_value, uint4_value, (uint4){1u, 1u, 1u, 4u});
static_assert(uint4_fshr[1] == 0x80000000u && uint4_fshr[2] == 0x40u && uint4_fshr[3] == 0xf0fu);

constexpr int4 int4_max = __builtin_elementwise_max(int4_value, (int4){0, 0, 0, 0});
static_assert(int4_max[0] == 0 && int4_max[1] == 2 && int4_max[2] == 0 && int4_max[3] == 2147483647);

constexpr int4 int4_min = __builtin_elementwise_min(int4_value, (int4){0, 0, 0, 0});
static_assert(int4_min[0] == -1 && int4_min[1] == 0 && int4_min[2] == -2147483647 - 1 && int4_min[3] == 0);

constexpr uint4 uint4_pdep = __builtin_elementwise_pdep(uint4_value, uint4_mask);
static_assert(uint4_pdep[0] == 0u && uint4_pdep[1] == 2u && uint4_pdep[2] == 0u && uint4_pdep[3] == 0xf000u);

constexpr uint4 uint4_pext = __builtin_elementwise_pext(uint4_value, uint4_mask);
static_assert(uint4_pext[0] == 0u && uint4_pext[1] == 0u && uint4_pext[2] == 8u && uint4_pext[3] == 0xf0u);

constexpr uint4 uint4_popcount = __builtin_elementwise_popcount(uint4_value);
static_assert(uint4_popcount[0] == 0u && uint4_popcount[1] == 1u && uint4_popcount[2] == 1u && uint4_popcount[3] == 8u);

constexpr ext_bool8 ext_bool8_popcount = __builtin_elementwise_popcount(ext_bool8_value);
static_assert(ext_bool8_popcount[0] && !ext_bool8_popcount[1] && ext_bool8_popcount[6]);

int4 elementwise_abs_int4(int4 value)
{
    return __builtin_elementwise_abs(value);
}

float4 elementwise_abs_float4(float4 value)
{
    return __builtin_elementwise_abs(value);
}

ext_float3 elementwise_abs_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_abs(value);
}

int4 elementwise_add_sat_int4(int4 lhs, int4 rhs)
{
    return __builtin_elementwise_add_sat(lhs, rhs);
}

uint8 elementwise_add_sat_uint8(uint8 lhs, uint8 rhs)
{
    return __builtin_elementwise_add_sat(lhs, rhs);
}

ext_bool8 elementwise_add_sat_ext_bool8(ext_bool8 lhs, ext_bool8 rhs)
{
    return __builtin_elementwise_add_sat(lhs, rhs);
}

int4 elementwise_sub_sat_int4(int4 lhs, int4 rhs)
{
    return __builtin_elementwise_sub_sat(lhs, rhs);
}

uchar4 elementwise_sub_sat_uchar4(uchar4 lhs, uchar4 rhs)
{
    return __builtin_elementwise_sub_sat(lhs, rhs);
}

uint4 elementwise_bitreverse_uint4(uint4 value)
{
    return __builtin_elementwise_bitreverse(value);
}

uchar4 elementwise_bitreverse_uchar4(uchar4 value)
{
    return __builtin_elementwise_bitreverse(value);
}

uint4 elementwise_clmul_uint4(uint4 lhs, uint4 rhs)
{
    return __builtin_elementwise_clmul(lhs, rhs);
}

uint4 elementwise_clzg_uint4(uint4 value)
{
    return __builtin_elementwise_clzg(value);
}

uint4 elementwise_clzg_uint4_fallback(uint4 value, uint4 fallback)
{
    return __builtin_elementwise_clzg(value, fallback);
}

uint4 elementwise_clzg_uint4_zero_fallback(uint4 fallback)
{
    return __builtin_elementwise_clzg((uint4){0u, 0u, 0u, 0u}, fallback);
}

ext_int3 elementwise_ctzg_ext_int3(ext_int3 value)
{
    return __builtin_elementwise_ctzg(value);
}

uint8 elementwise_ctzg_uint8_fallback(uint8 value, uint8 fallback)
{
    return __builtin_elementwise_ctzg(value, fallback);
}

float4 elementwise_fma_float4(float4 value, float4 mul, float4 add)
{
    return __builtin_elementwise_fma(value, mul, add);
}

double2 elementwise_fma_double2(double2 value, double2 mul, double2 add)
{
    return __builtin_elementwise_fma(value, mul, add);
}

uint4 elementwise_fshl_uint4(uint4 lhs, uint4 rhs, uint4 amount)
{
    return __builtin_elementwise_fshl(lhs, rhs, amount);
}

uchar4 elementwise_fshr_uchar4(uchar4 lhs, uchar4 rhs, uchar4 amount)
{
    return __builtin_elementwise_fshr(lhs, rhs, amount);
}

int4 elementwise_max_int4(int4 lhs, int4 rhs)
{
    return __builtin_elementwise_max(lhs, rhs);
}

float4 elementwise_max_float4(float4 lhs, float4 rhs)
{
    return __builtin_elementwise_max(lhs, rhs);
}

uint4 elementwise_min_uint4(uint4 lhs, uint4 rhs)
{
    return __builtin_elementwise_min(lhs, rhs);
}

double2 elementwise_min_double2(double2 lhs, double2 rhs)
{
    return __builtin_elementwise_min(lhs, rhs);
}

uint4 elementwise_pdep_uint4(uint4 value, uint4 mask)
{
    return __builtin_elementwise_pdep(value, mask);
}

uint4 elementwise_pext_uint4(uint4 value, uint4 mask)
{
    return __builtin_elementwise_pext(value, mask);
}

uint4 elementwise_popcount_uint4(uint4 value)
{
    return __builtin_elementwise_popcount(value);
}

ext_bool8 elementwise_popcount_ext_bool8(ext_bool8 value)
{
    return __builtin_elementwise_popcount(value);
}

int4 elementwise_max_int4_ext_int4(int4 lhs, ext_int4 rhs)
{
    return __builtin_elementwise_max(lhs, rhs);
}

float elementwise_acos_f32(float value)
{
    return __builtin_elementwise_acos(value);
}

double elementwise_acos_f64(double value)
{
    return __builtin_elementwise_acos(value);
}

_Float16 elementwise_acos_f16(_Float16 value)
{
    return __builtin_elementwise_acos(value);
}

float4 elementwise_acos_float4(float4 value)
{
    return __builtin_elementwise_acos(value);
}

ext_float3 elementwise_acos_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_acos(value);
}

float elementwise_asin_f32(float value)
{
    return __builtin_elementwise_asin(value);
}

double elementwise_asin_f64(double value)
{
    return __builtin_elementwise_asin(value);
}

_Float16 elementwise_asin_f16(_Float16 value)
{
    return __builtin_elementwise_asin(value);
}

float4 elementwise_asin_float4(float4 value)
{
    return __builtin_elementwise_asin(value);
}

ext_float3 elementwise_asin_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_asin(value);
}

float elementwise_atan_f32(float value)
{
    return __builtin_elementwise_atan(value);
}

double elementwise_atan_f64(double value)
{
    return __builtin_elementwise_atan(value);
}

_Float16 elementwise_atan_f16(_Float16 value)
{
    return __builtin_elementwise_atan(value);
}

float4 elementwise_atan_float4(float4 value)
{
    return __builtin_elementwise_atan(value);
}

ext_float3 elementwise_atan_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_atan(value);
}

float elementwise_canonicalize_f32(float value)
{
    return __builtin_elementwise_canonicalize(value);
}

double elementwise_canonicalize_f64(double value)
{
    return __builtin_elementwise_canonicalize(value);
}

_Float16 elementwise_canonicalize_f16(_Float16 value)
{
    return __builtin_elementwise_canonicalize(value);
}

float4 elementwise_canonicalize_float4(float4 value)
{
    return __builtin_elementwise_canonicalize(value);
}

ext_float3 elementwise_canonicalize_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_canonicalize(value);
}

float elementwise_ceil_f32(float value)
{
    return __builtin_elementwise_ceil(value);
}

double elementwise_ceil_f64(double value)
{
    return __builtin_elementwise_ceil(value);
}

_Float16 elementwise_ceil_f16(_Float16 value)
{
    return __builtin_elementwise_ceil(value);
}

float4 elementwise_ceil_float4(float4 value)
{
    return __builtin_elementwise_ceil(value);
}

ext_float3 elementwise_ceil_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_ceil(value);
}

float elementwise_cos_f32(float value)
{
    return __builtin_elementwise_cos(value);
}

double elementwise_cos_f64(double value)
{
    return __builtin_elementwise_cos(value);
}

_Float16 elementwise_cos_f16(_Float16 value)
{
    return __builtin_elementwise_cos(value);
}

float4 elementwise_cos_float4(float4 value)
{
    return __builtin_elementwise_cos(value);
}

ext_float3 elementwise_cos_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_cos(value);
}

float elementwise_cosh_f32(float value)
{
    return __builtin_elementwise_cosh(value);
}

double elementwise_cosh_f64(double value)
{
    return __builtin_elementwise_cosh(value);
}

_Float16 elementwise_cosh_f16(_Float16 value)
{
    return __builtin_elementwise_cosh(value);
}

float4 elementwise_cosh_float4(float4 value)
{
    return __builtin_elementwise_cosh(value);
}

ext_float3 elementwise_cosh_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_cosh(value);
}

float elementwise_exp_f32(float value)
{
    return __builtin_elementwise_exp(value);
}

double elementwise_exp_f64(double value)
{
    return __builtin_elementwise_exp(value);
}

_Float16 elementwise_exp_f16(_Float16 value)
{
    return __builtin_elementwise_exp(value);
}

float4 elementwise_exp_float4(float4 value)
{
    return __builtin_elementwise_exp(value);
}

ext_float3 elementwise_exp_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_exp(value);
}

float elementwise_exp10_f32(float value)
{
    return __builtin_elementwise_exp10(value);
}

double elementwise_exp10_f64(double value)
{
    return __builtin_elementwise_exp10(value);
}

_Float16 elementwise_exp10_f16(_Float16 value)
{
    return __builtin_elementwise_exp10(value);
}

float4 elementwise_exp10_float4(float4 value)
{
    return __builtin_elementwise_exp10(value);
}

ext_float3 elementwise_exp10_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_exp10(value);
}

float elementwise_exp2_f32(float value)
{
    return __builtin_elementwise_exp2(value);
}

double elementwise_exp2_f64(double value)
{
    return __builtin_elementwise_exp2(value);
}

_Float16 elementwise_exp2_f16(_Float16 value)
{
    return __builtin_elementwise_exp2(value);
}

float4 elementwise_exp2_float4(float4 value)
{
    return __builtin_elementwise_exp2(value);
}

ext_float3 elementwise_exp2_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_exp2(value);
}

float elementwise_floor_f32(float value)
{
    return __builtin_elementwise_floor(value);
}

double elementwise_floor_f64(double value)
{
    return __builtin_elementwise_floor(value);
}

_Float16 elementwise_floor_f16(_Float16 value)
{
    return __builtin_elementwise_floor(value);
}

float4 elementwise_floor_float4(float4 value)
{
    return __builtin_elementwise_floor(value);
}

ext_float3 elementwise_floor_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_floor(value);
}

float elementwise_log_f32(float value)
{
    return __builtin_elementwise_log(value);
}

double elementwise_log_f64(double value)
{
    return __builtin_elementwise_log(value);
}

_Float16 elementwise_log_f16(_Float16 value)
{
    return __builtin_elementwise_log(value);
}

float4 elementwise_log_float4(float4 value)
{
    return __builtin_elementwise_log(value);
}

ext_float3 elementwise_log_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_log(value);
}

float elementwise_log10_f32(float value)
{
    return __builtin_elementwise_log10(value);
}

double elementwise_log10_f64(double value)
{
    return __builtin_elementwise_log10(value);
}

_Float16 elementwise_log10_f16(_Float16 value)
{
    return __builtin_elementwise_log10(value);
}

float4 elementwise_log10_float4(float4 value)
{
    return __builtin_elementwise_log10(value);
}

ext_float3 elementwise_log10_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_log10(value);
}

float elementwise_log2_f32(float value)
{
    return __builtin_elementwise_log2(value);
}

double elementwise_log2_f64(double value)
{
    return __builtin_elementwise_log2(value);
}

_Float16 elementwise_log2_f16(_Float16 value)
{
    return __builtin_elementwise_log2(value);
}

float4 elementwise_log2_float4(float4 value)
{
    return __builtin_elementwise_log2(value);
}

ext_float3 elementwise_log2_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_log2(value);
}

float elementwise_nearbyint_f32(float value)
{
    return __builtin_elementwise_nearbyint(value);
}

double elementwise_nearbyint_f64(double value)
{
    return __builtin_elementwise_nearbyint(value);
}

_Float16 elementwise_nearbyint_f16(_Float16 value)
{
    return __builtin_elementwise_nearbyint(value);
}

float4 elementwise_nearbyint_float4(float4 value)
{
    return __builtin_elementwise_nearbyint(value);
}

ext_float3 elementwise_nearbyint_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_nearbyint(value);
}

float elementwise_rint_f32(float value)
{
    return __builtin_elementwise_rint(value);
}

double elementwise_rint_f64(double value)
{
    return __builtin_elementwise_rint(value);
}

_Float16 elementwise_rint_f16(_Float16 value)
{
    return __builtin_elementwise_rint(value);
}

float4 elementwise_rint_float4(float4 value)
{
    return __builtin_elementwise_rint(value);
}

ext_float3 elementwise_rint_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_rint(value);
}

float elementwise_round_f32(float value)
{
    return __builtin_elementwise_round(value);
}

double elementwise_round_f64(double value)
{
    return __builtin_elementwise_round(value);
}

_Float16 elementwise_round_f16(_Float16 value)
{
    return __builtin_elementwise_round(value);
}

float4 elementwise_round_float4(float4 value)
{
    return __builtin_elementwise_round(value);
}

ext_float3 elementwise_round_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_round(value);
}

float elementwise_roundeven_f32(float value)
{
    return __builtin_elementwise_roundeven(value);
}

double elementwise_roundeven_f64(double value)
{
    return __builtin_elementwise_roundeven(value);
}

_Float16 elementwise_roundeven_f16(_Float16 value)
{
    return __builtin_elementwise_roundeven(value);
}

float4 elementwise_roundeven_float4(float4 value)
{
    return __builtin_elementwise_roundeven(value);
}

ext_float3 elementwise_roundeven_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_roundeven(value);
}

float elementwise_sin_f32(float value)
{
    return __builtin_elementwise_sin(value);
}

double elementwise_sin_f64(double value)
{
    return __builtin_elementwise_sin(value);
}

_Float16 elementwise_sin_f16(_Float16 value)
{
    return __builtin_elementwise_sin(value);
}

float4 elementwise_sin_float4(float4 value)
{
    return __builtin_elementwise_sin(value);
}

ext_float3 elementwise_sin_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_sin(value);
}

float elementwise_sinh_f32(float value)
{
    return __builtin_elementwise_sinh(value);
}

double elementwise_sinh_f64(double value)
{
    return __builtin_elementwise_sinh(value);
}

_Float16 elementwise_sinh_f16(_Float16 value)
{
    return __builtin_elementwise_sinh(value);
}

float4 elementwise_sinh_float4(float4 value)
{
    return __builtin_elementwise_sinh(value);
}

ext_float3 elementwise_sinh_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_sinh(value);
}

float elementwise_sqrt_f32(float value)
{
    return __builtin_elementwise_sqrt(value);
}

double elementwise_sqrt_f64(double value)
{
    return __builtin_elementwise_sqrt(value);
}

_Float16 elementwise_sqrt_f16(_Float16 value)
{
    return __builtin_elementwise_sqrt(value);
}

float4 elementwise_sqrt_float4(float4 value)
{
    return __builtin_elementwise_sqrt(value);
}

ext_float3 elementwise_sqrt_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_sqrt(value);
}

float elementwise_tan_f32(float value)
{
    return __builtin_elementwise_tan(value);
}

double elementwise_tan_f64(double value)
{
    return __builtin_elementwise_tan(value);
}

_Float16 elementwise_tan_f16(_Float16 value)
{
    return __builtin_elementwise_tan(value);
}

float4 elementwise_tan_float4(float4 value)
{
    return __builtin_elementwise_tan(value);
}

ext_float3 elementwise_tan_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_tan(value);
}

float elementwise_tanh_f32(float value)
{
    return __builtin_elementwise_tanh(value);
}

double elementwise_tanh_f64(double value)
{
    return __builtin_elementwise_tanh(value);
}

_Float16 elementwise_tanh_f16(_Float16 value)
{
    return __builtin_elementwise_tanh(value);
}

float4 elementwise_tanh_float4(float4 value)
{
    return __builtin_elementwise_tanh(value);
}

ext_float3 elementwise_tanh_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_tanh(value);
}

float elementwise_trunc_f32(float value)
{
    return __builtin_elementwise_trunc(value);
}

double elementwise_trunc_f64(double value)
{
    return __builtin_elementwise_trunc(value);
}

_Float16 elementwise_trunc_f16(_Float16 value)
{
    return __builtin_elementwise_trunc(value);
}

float4 elementwise_trunc_float4(float4 value)
{
    return __builtin_elementwise_trunc(value);
}

ext_float3 elementwise_trunc_ext_float3(ext_float3 value)
{
    return __builtin_elementwise_trunc(value);
}

float elementwise_atan2_f32(float lhs, float rhs)
{
    return __builtin_elementwise_atan2(lhs, rhs);
}

long double elementwise_atan2_f80(long double lhs, long double rhs)
{
    return __builtin_elementwise_atan2(lhs, rhs);
}

_Float16 elementwise_atan2_f16(_Float16 lhs, _Float16 rhs)
{
    return __builtin_elementwise_atan2(lhs, rhs);
}

double2 elementwise_atan2_double2(double2 lhs, double2 rhs)
{
    return __builtin_elementwise_atan2(lhs, rhs);
}

float elementwise_copysign_f32(float lhs, float rhs)
{
    return __builtin_elementwise_copysign(lhs, rhs);
}

long double elementwise_copysign_f80(long double lhs, long double rhs)
{
    return __builtin_elementwise_copysign(lhs, rhs);
}

_Float16 elementwise_copysign_f16(_Float16 lhs, _Float16 rhs)
{
    return __builtin_elementwise_copysign(lhs, rhs);
}

double2 elementwise_copysign_double2(double2 lhs, double2 rhs)
{
    return __builtin_elementwise_copysign(lhs, rhs);
}

float elementwise_fmod_f32(float lhs, float rhs)
{
    return __builtin_elementwise_fmod(lhs, rhs);
}

long double elementwise_fmod_f80(long double lhs, long double rhs)
{
    return __builtin_elementwise_fmod(lhs, rhs);
}

_Float16 elementwise_fmod_f16(_Float16 lhs, _Float16 rhs)
{
    return __builtin_elementwise_fmod(lhs, rhs);
}

double2 elementwise_fmod_double2(double2 lhs, double2 rhs)
{
    return __builtin_elementwise_fmod(lhs, rhs);
}

float elementwise_maximum_f32(float lhs, float rhs)
{
    return __builtin_elementwise_maximum(lhs, rhs);
}

long double elementwise_maximum_f80(long double lhs, long double rhs)
{
    return __builtin_elementwise_maximum(lhs, rhs);
}

_Float16 elementwise_maximum_f16(_Float16 lhs, _Float16 rhs)
{
    return __builtin_elementwise_maximum(lhs, rhs);
}

double2 elementwise_maximum_double2(double2 lhs, double2 rhs)
{
    return __builtin_elementwise_maximum(lhs, rhs);
}

float elementwise_maximumnum_f32(float lhs, float rhs)
{
    return __builtin_elementwise_maximumnum(lhs, rhs);
}

long double elementwise_maximumnum_f80(long double lhs, long double rhs)
{
    return __builtin_elementwise_maximumnum(lhs, rhs);
}

_Float16 elementwise_maximumnum_f16(_Float16 lhs, _Float16 rhs)
{
    return __builtin_elementwise_maximumnum(lhs, rhs);
}

double2 elementwise_maximumnum_double2(double2 lhs, double2 rhs)
{
    return __builtin_elementwise_maximumnum(lhs, rhs);
}

float elementwise_maxnum_f32(float lhs, float rhs)
{
    return __builtin_elementwise_maxnum(lhs, rhs);
}

long double elementwise_maxnum_f80(long double lhs, long double rhs)
{
    return __builtin_elementwise_maxnum(lhs, rhs);
}

_Float16 elementwise_maxnum_f16(_Float16 lhs, _Float16 rhs)
{
    return __builtin_elementwise_maxnum(lhs, rhs);
}

double2 elementwise_maxnum_double2(double2 lhs, double2 rhs)
{
    return __builtin_elementwise_maxnum(lhs, rhs);
}

float elementwise_minimum_f32(float lhs, float rhs)
{
    return __builtin_elementwise_minimum(lhs, rhs);
}

long double elementwise_minimum_f80(long double lhs, long double rhs)
{
    return __builtin_elementwise_minimum(lhs, rhs);
}

_Float16 elementwise_minimum_f16(_Float16 lhs, _Float16 rhs)
{
    return __builtin_elementwise_minimum(lhs, rhs);
}

double2 elementwise_minimum_double2(double2 lhs, double2 rhs)
{
    return __builtin_elementwise_minimum(lhs, rhs);
}

float elementwise_minimumnum_f32(float lhs, float rhs)
{
    return __builtin_elementwise_minimumnum(lhs, rhs);
}

long double elementwise_minimumnum_f80(long double lhs, long double rhs)
{
    return __builtin_elementwise_minimumnum(lhs, rhs);
}

_Float16 elementwise_minimumnum_f16(_Float16 lhs, _Float16 rhs)
{
    return __builtin_elementwise_minimumnum(lhs, rhs);
}

double2 elementwise_minimumnum_double2(double2 lhs, double2 rhs)
{
    return __builtin_elementwise_minimumnum(lhs, rhs);
}

float elementwise_minnum_f32(float lhs, float rhs)
{
    return __builtin_elementwise_minnum(lhs, rhs);
}

long double elementwise_minnum_f80(long double lhs, long double rhs)
{
    return __builtin_elementwise_minnum(lhs, rhs);
}

_Float16 elementwise_minnum_f16(_Float16 lhs, _Float16 rhs)
{
    return __builtin_elementwise_minnum(lhs, rhs);
}

double2 elementwise_minnum_double2(double2 lhs, double2 rhs)
{
    return __builtin_elementwise_minnum(lhs, rhs);
}

float elementwise_pow_f32(float lhs, float rhs)
{
    return __builtin_elementwise_pow(lhs, rhs);
}

long double elementwise_pow_f80(long double lhs, long double rhs)
{
    return __builtin_elementwise_pow(lhs, rhs);
}

_Float16 elementwise_pow_f16(_Float16 lhs, _Float16 rhs)
{
    return __builtin_elementwise_pow(lhs, rhs);
}

double2 elementwise_pow_double2(double2 lhs, double2 rhs)
{
    return __builtin_elementwise_pow(lhs, rhs);
}

float4 elementwise_maximum_float4_ext_float4(float4 lhs, ext_float4 rhs)
{
    return __builtin_elementwise_maximum(lhs, rhs);
}

float elementwise_ldexp_f32(float value, int exp)
{
    return __builtin_elementwise_ldexp(value, exp);
}

double elementwise_ldexp_f64_long(double value, long exp)
{
    return __builtin_elementwise_ldexp(value, exp);
}

float elementwise_ldexp_f32_char(float value, signed char exp)
{
    return __builtin_elementwise_ldexp(value, exp);
}

_Float16 elementwise_ldexp_f16(_Float16 value, int exp)
{
    return __builtin_elementwise_ldexp(value, exp);
}

float4 elementwise_ldexp_float4(float4 value, int4 exp)
{
    return __builtin_elementwise_ldexp(value, exp);
}

double2 elementwise_ldexp_double2_short2(double2 value, short2 exp)
{
    return __builtin_elementwise_ldexp(value, exp);
}

float8 elementwise_ldexp_float8_short8(float8 value, short8 exp)
{
    return __builtin_elementwise_ldexp(value, exp);
}

ext_bool8 negate_bool(ext_bool8 a)
{
    return -a;
}

ext_bool8 max_bool(ext_bool8 a, ext_bool8 b)
{
    return __builtin_elementwise_max(a, b);
}

ext_bool8 min_bool(ext_bool8 a, ext_bool8 b)
{
    return __builtin_elementwise_min(a, b);
}

ext_bool8 sub_sat_bool(ext_bool8 a, ext_bool8 b)
{
    return __builtin_elementwise_sub_sat(a, b);
}

ext_bool8 popcount_bool(ext_bool8 a)
{
    return __builtin_elementwise_popcount(a);
}

ext_bool8 bitreverse_bool(ext_bool8 a)
{
    return __builtin_elementwise_bitreverse(a);
}

ext_bool8 fshl_bool(ext_bool8 a, ext_bool8 b, ext_bool8 c)
{
    return __builtin_elementwise_fshl(a, b, c);
}

ext_bool8 fshr_bool(ext_bool8 a, ext_bool8 b, ext_bool8 c)
{
    return __builtin_elementwise_fshr(a, b, c);
}
