// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty

constexpr float a = 1.0f / 10.0f;
constexpr float b = 1.0f / 3.0f;

static_assert(a != 0.1);
static_assert(b != (1.0 / 3.0));

static_assert(0x1p0 + 0x1p-53 == 0x1p0);
static_assert(0x1p0 + 0x1.8p-53 == 0x1.0000000000001p0);
static_assert(0x1p0 + 0x1.000001p-53 == 0x1.0000000000001p0);
static_assert(0x1.0000000000001p0 + 0x1p-53 == 0x1.0000000000002p0);
static_assert(0x1p0f + 0x1p-24f == 0x1p0f);
static_assert(0x1.000002p0f + 0x1p-24f == 0x1.000004p0f);

static_assert(0x1p0 - 0x1.fffffffffffffp-1 == 0x1p-53);
static_assert(0x1.0000000000001p0 - 0x1.fffffffffffffp-1 == 0x1.8p-52);
static_assert(0x1.fffffffffffffp1023 - 0x1p970 == 0x1.ffffffffffffep1023);

static_assert(2.0 * 3.0 == 6.0);
static_assert(0x1.0000000000001p0 * 0x1.0000000000001p0 == 0x1.0000000000002p0);
static_assert(0x1.ff667p0 * 0x1.fe8d1fe1dbp0 == 0x1.fdf3ff1e230a9p1);
static_assert(0x1.c20bbp0 * 0x1.833acb6267p0 == 0x1.545f83a1110e1p1);

static_assert(1.0 / 3.0 == 0x1.5555555555555p-2);
static_assert(2.0 / 3.0 == 0x1.5555555555555p-1);
static_assert(2.0f / 3.0f == 0x1.555556p-1f);
static_assert(0x1.8a7p0 / 0x1.000000000000ap0 == 0x1.8a6fffffffff1p0);
static_assert(0x1.882p0 / 0x1.000000000002cp0 == 0x1.881ffffffffbdp0);

static_assert(0x1p1023 + 0x1p1023 == __builtin_inf());
static_assert(0x1p1023 * 2.0 == __builtin_inf());
static_assert(0x1p-1022 / 0x1p52 == 0x1p-1074);
static_assert(0x1p-1074 * 0.5 == 0.0);
static_assert(0x1p-1074 + 0x1p-1074 == 0x1p-1073);
static_assert(0x1.8p-1074 == 0x1p-1073);

static_assert((float)0x1.fffffffffffffp127 == __builtin_inff());
static_assert((float)0x1.000001p0 == 0x1p0f);
static_assert((float)0x1.0000011p0 == 0x1.000002p0f);
static_assert((float)0x1.000003p0 == 0x1.000004p0f);

static_assert((double)(char)5 == 5.0);
static_assert((double)(_Bool)1 == 1.0);
static_assert((double)(unsigned _BitInt(3))5 == 5.0);
static_assert((float)16777217 == 16777216.0f);
static_assert((float)16777219 == 16777220.0f);
static_assert((float)0x100000100000001ULL == 0x1.000002p56f);
static_assert((float)0xffffffffffffffffULL == 0x1p64f);

static_assert((int)-2.9 == -2);
static_assert((unsigned)-0.5 == 0);
static_assert((int)0x1p40 == 2147483647);
static_assert((int)-0x1p40 == -2147483647 - 1);
static_assert((int)1e300 == 2147483647);
static_assert((unsigned)-1.0 == 0);
static_assert((unsigned)0x1p32 == 4294967295u);
static_assert((unsigned char)300.0 == 255);
static_assert((signed char)-300.0 == -128);
static_assert((_BitInt(7))100.0 == 63);
static_assert((int)__builtin_inf() == 2147483647);
static_assert((int)-__builtin_inf() == -2147483647 - 1);
static_assert((int)__builtin_nan("") == 0);
static_assert((long)-0x1p63 == -9223372036854775807L - 1);
static_assert((__int128)-0x1p127 < 0);
static_assert((unsigned __int128)0x1p200 == ~(unsigned __int128)0);

// CHECK-NOT: error: static assertion failed
