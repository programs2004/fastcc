// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

typedef float float4 __attribute__((ext_vector_type(4)));
typedef float float3 __attribute__((ext_vector_type(3)));
typedef float float2 __attribute__((ext_vector_type(2)));
typedef double double2 __attribute__((ext_vector_type(2)));
typedef int int4 __attribute__((ext_vector_type(4)));
typedef int int2 __attribute__((ext_vector_type(2)));
typedef int int1 __attribute__((ext_vector_type(1)));
typedef unsigned uint4 __attribute__((__ext_vector_type__(4)));
typedef char char4 __attribute__((ext_vector_type(4)));
typedef short short4 __attribute__((ext_vector_type(4)));
typedef long long2 __attribute__((ext_vector_type(2)));
typedef bool bool4 __attribute__((ext_vector_type(4)));
typedef bool bool17 __attribute__((ext_vector_type(17)));
typedef _BitInt(4) bitint4 __attribute__((ext_vector_type(4)));
enum E { E0, E1 };
typedef enum E enum4 __attribute__((ext_vector_type(4)));
typedef __attribute__((ext_vector_type(16))) float float16;
typedef int GV __attribute__((vector_size(16)));
typedef float GF __attribute__((vector_size(16)));

static_assert(sizeof(float4) == 16 && alignof(float4) == 16);
static_assert(sizeof(float3) == 16 && alignof(float3) == 16);
static_assert(sizeof(int2) == 8 && alignof(int2) == 8);
static_assert(sizeof(char4) == 4 && sizeof(enum4) == 16 && sizeof(bitint4) == 4);
static_assert(sizeof(bool4) == 1 && alignof(bool4) == 1);
static_assert(sizeof(bool17) == 4 && alignof(bool17) == 4);
static_assert(sizeof(float16) == 64);

typedef float __attribute__((ext_vector_type(4))) *vector_pointer;
float declarator_vector __attribute__((ext_vector_type(2)));
static_assert(sizeof(*((vector_pointer)0)) == 16);
static_assert(_Generic(declarator_vector, float2: 1, default: 0));

float4 f4;
static_assert(_Generic(f4 < f4, int4: 1, default: 0));
static_assert(_Generic((double2){} == 1, long2: 1, default: 0));
static_assert(_Generic((char4){} > 'a', char4: 1, default: 0));
static_assert(_Generic(!f4, int4: 1, default: 0));
static_assert(_Generic(!(bool4){}, bool4: 1, default: 0));
static_assert(_Generic((bool4){} != (bool4){}, bool4: 1, default: 0));
static_assert(_Generic(f4 && 1, int4: 1, default: 0));
static_assert(_Generic(1 << (char4){}, char4: 1, default: 0));
static_assert(_Generic((int4){} ? 1.0f : 2.0f, float4: 1, default: 0));
static_assert(_Generic((GF){} + f4, float4: 1, default: 0));
static_assert(_Generic((GV){} + f4, GV: 1, default: 0));

void assignments(float2 f2, double2 d2, int4 i4, uint4 u4, bool4 b4, GV g, GF gf, int1 i1, double d, bool b)
{
    f4 = 1;
    f4 = d;
    f4 = b;
    i4 = d;
    i1 = 1;
    f4 = g;
    g = f4;
    f4 = gf;
    b4 = i4;
    b4 = u4;

    float4 init = 2;
    int4 list = {1, 2, 3, 4};
    int4 partial = {1};
    float4 from_vector = {gf};
    bool4 bools = {1, 0, 1, 0};
}

void operations(float2 f2, double2 d2, int4 i4, uint4 u4, char4 c4, short4 s4, long2 l2, bool4 b4, GV g, GF gf,
                int i, double d, long long wide)
{
    f4 = f4 + 1;
    f4 = 2 * f4;
    f4 = f4 / d;
    i4 = i4 - wide;
    c4 = c4 + i;
    i4 = i4 % 3;
    i4 = i4 & u4;
    f4 = f4 + i4;
    f4 = f4 - g;
    g = g + f4;
    f4 = gf * f4;
    i4 = -i4 + ~i4;
    i4 = i4 << 1;
    i4 = 1 << i4;
    i4 = i4 >> u4;
    c4 = c4 << i;
    i4 = f4 < 1;
    l2 = d2 == 1.0;
    c4 = c4 != 'a';
    s4 = s4 <= (short)i;
    i4 = !f4;
    i4 = i4 && f4;
    i4 = f4 || 1;
    b4 = !b4;
    b4 = b4 == (bool4){};
    b4 = b4 & b4;
    b4 = b4 | 1;
    b4 = ~b4;
    b4 = -b4;
    f4 += 1;
    f4 *= i4;
    i4 <<= 1;
    b4 ^= b4;
}

void conditionals(int4 i4, char4 c4, bool4 b4, GV g, int i)
{
    f4 = i4 ? f4 : f4;
    f4 = i4 ? f4 : 1;
    f4 = i4 ? 1.0f : 2;
    i4 = i4 ? 1 : 2;
    c4 = c4 ? c4 : 'a';
    f4 = b4 ? f4 : 1;
    b4 = b4 ? b4 : b4;
    f4 = i ? f4 : 1;
    f4 = i ? f4 : g;
}

void casts(double2 d2, int4 i4, char4 c4, GV g, bool b, _Complex float complex)
{
    f4 = (float4)1;
    f4 = (float4)b;
    i4 = (int4)2.5;
    i4 = (int4)complex;
    f4 = (float4)i4;
    f4 = (float4)d2;
    f4 = (float4)g;
    g = (GV)f4;
    (void)(bool4)c4;
    (void)(int1)1LL;
}
