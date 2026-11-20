// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

typedef int int4 __attribute__((vector_size(16)));
typedef unsigned uint4 __attribute__((__vector_size__(16)));
typedef unsigned char uchar4 __attribute__((vector_size(4)));
typedef short short4 __attribute__((vector_size(8)));
typedef float float4 __attribute__((vector_size(16)));
typedef double double2 __attribute__((vector_size(16)));
typedef _Float16 half4 __attribute__((vector_size(8)));
typedef int int8 __attribute__((vector_size(32)));
typedef int int1 __attribute__((vector_size(4)));
typedef _BitInt(32) bitint4 __attribute__((vector_size(16)));
typedef long long longlong2 __attribute__((vector_size(16)));

constexpr int4 a = {1, 2, 3, 4};
constexpr int4 copy = {a};
constexpr int4 zero = {};
constexpr int4 partial = {7, 8};
static_assert(copy[2] == 3);
static_assert(zero[0] == 0 && zero[3] == 0);
static_assert(partial[0] == 7 && partial[1] == 8 && partial[2] == 0 && partial[3] == 0);
constexpr auto positive = (+a);
constexpr auto negative = (-a);
constexpr auto complement = (~a);
static_assert(positive[1] == 2 && negative[2] == -3 && complement[3] == -5);

constexpr auto literal = (uchar4){1, 2, 3, 4};
static_assert(literal[3] == 4);

constexpr float4 fa = {1.0f, -2.0f, 3.5f, -0.0f};
constexpr float4 fpartial = {1.0f};
static_assert(fpartial[1] == 0.0f && fpartial[3] == 0.0f);
constexpr auto float_negative = (-fa);
constexpr auto float_positive = (+fa);
static_assert(float_negative[2] == -3.5f && float_positive[0] == 1.0f);

constexpr int4 float_bits = {1065353216, -1073741824, 1080033280, -2147483647 - 1};
constexpr float4 reinterpreted = (float4)float_bits;
constexpr int4 roundtrip = (int4)reinterpreted;
static_assert(reinterpreted[0] == 1.0f && reinterpreted[1] == -2.0f && reinterpreted[2] == 3.5f);
static_assert(roundtrip[0] == float_bits[0] && roundtrip[3] == float_bits[3]);
constexpr int4 implicit_bitcast = fa;
static_assert(implicit_bitcast[0] == float_bits[0] && implicit_bitcast[3] == float_bits[3]);
constexpr bitint4 bitint_values = {-1, 2, 3, 4};
constexpr uint4 from_bitint = (uint4)bitint_values;
static_assert(from_bitint[0] == 0xffffffffU && from_bitint[3] == 4);
constexpr short4 shorts = {0x1234, 0x5678, 0x1234, 0x5678};
typedef int int2 __attribute__((vector_size(8)));
constexpr int2 repacked = (int2)shorts;
static_assert(repacked[0] == 0x56781234 && repacked[1] == 0x56781234);

typedef long long longlong4 __attribute__((vector_size(32)));
constexpr int8 wide_values = {1, 2, 3, 4, 5, 6, 7, 8};
constexpr longlong4 wide_repacked = (longlong4)wide_values;
constexpr int8 wide_roundtrip = (int8)wide_repacked;
static_assert(wide_repacked[0] == 0x200000001LL && wide_repacked[3] == 0x800000007LL);
static_assert(wide_roundtrip[0] == 1 && wide_roundtrip[7] == 8);

constexpr short4 half_bits = {1, 0x3c00, -32768, 0x7bff};
constexpr half4 half_reinterpreted = (half4)half_bits;
constexpr short4 half_roundtrip = (short4)half_reinterpreted;
static_assert(half_reinterpreted[0] == 0x1p-24f16 && half_reinterpreted[1] == 1.0f16);
static_assert(half_roundtrip[0] == 1 && half_roundtrip[2] == -32768 && half_roundtrip[3] == 0x7bff);

constexpr longlong2 double_bits = {1, -9223372036854775807LL - 1};
constexpr double2 double_reinterpreted = (double2)double_bits;
constexpr longlong2 double_roundtrip = (longlong2)double_reinterpreted;
static_assert(double_reinterpreted[0] == 0x1p-1074 && double_reinterpreted[1] == 0.0);
static_assert(double_roundtrip[0] == 1 && double_roundtrip[1] == double_bits[1]);

constexpr short4 unpacked = (short4)0x5678123456781234LL;
static_assert(unpacked[0] == 0x1234 && unpacked[3] == 0x5678);
constexpr int1 singleton = (int1)42;
static_assert(singleton[0] == 42);
constexpr unsigned __int128 packed_scalar = (unsigned __int128)0x400000003ULL << 64 | 0x200000001ULL;
constexpr int4 scalar_lanes = (int4)packed_scalar;
static_assert(scalar_lanes[0] == 1 && scalar_lanes[3] == 4);

struct VectorRecord { int4 v; float4 f; };
constexpr struct VectorRecord record = {{1, 2, 3}, {2.0f}};
constexpr struct VectorRecord empty_record = {};
static_assert(record.v[0] == 1 && record.v[3] == 0 && record.f[1] == 0.0f);
static_assert(empty_record.v[3] == 0 && empty_record.f[2] == 0.0f);

constexpr int4 lhs = {1, 2, 3, 4};
constexpr int4 rhs = {4, 3, 2, 1};
constexpr float4 floats = {1.0f, 2.0f, 3.0f, 4.0f};
typedef char char16 __attribute__((vector_size(16)));

constexpr int4 sum = lhs + rhs;
constexpr int4 splat_right = lhs * 2;
constexpr int4 splat_left = 10 - lhs;
constexpr int4 modulo = lhs % 3;
constexpr int4 masked = lhs & 1;
constexpr int4 shifted = lhs << 1;
constexpr int4 scalar_shift = 1 << lhs;
constexpr int4 vector_shift = rhs >> (int4){0, 1, 1, 0};
constexpr float4 scaled = floats * 0.5;
constexpr float4 offset = floats + 1;
constexpr int4 less = lhs < rhs;
constexpr longlong2 double_less = (double2){1.0, 2.0} < 1.5;
constexpr int4 lax = lhs + (uint4){1, 1, 1, 1};
constexpr int4 picked = 1 ? lhs : 0;
constexpr char16 bytes = (char16){1, 2} + 'a';

static_assert(sum[0] == 5 && sum[3] == 5);
static_assert(splat_right[2] == 6 && splat_left[3] == 6);
static_assert(modulo[2] == 0 && masked[1] == 0);
static_assert(shifted[3] == 8 && scalar_shift[3] == 16 && vector_shift[1] == 1);
static_assert(scaled[1] == 1.0f && offset[0] == 2.0f);
static_assert(less[0] == -1 && less[3] == 0);
static_assert(double_less[0] == -1 && double_less[1] == 0);
static_assert(lax[0] == 2 && picked[3] == 4 && bytes[0] == 98 && bytes[2] == 97);

constexpr int4 arithmetic_shift = -lhs >> 1;
static_assert(arithmetic_shift[0] == -1 && arithmetic_shift[3] == -2);
