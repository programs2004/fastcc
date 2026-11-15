// RUN: %cc -fllvm -std=gnu23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.fcc.ll %s
// RUN: clang -std=gnu23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.clang.ll %s
// RUN: llvm-diff %t.aarch64-linux.fcc.ll %t.aarch64-linux.clang.ll
// RUN: %cc -fllvm -std=gnu23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.fcc.ll %s
// RUN: clang -std=gnu23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.clang.ll %s
// RUN: llvm-diff %t.aarch64-darwin.fcc.ll %t.aarch64-darwin.clang.ll
// RUN: %cc -fllvm -std=gnu23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.fcc.ll %s
// RUN: clang -std=gnu23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.clang.ll %s
// RUN: llvm-diff %t.x86_64-linux.fcc.ll %t.x86_64-linux.clang.ll
// RUN: %cc -fllvm -std=gnu23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.fcc.ll %s
// RUN: clang -std=gnu23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.clang.ll %s
// RUN: llvm-diff %t.x86_64-darwin.fcc.ll %t.x86_64-darwin.clang.ll

typedef float float2 __attribute__((ext_vector_type(2)));
typedef float float3 __attribute__((ext_vector_type(3)));
typedef float float4 __attribute__((ext_vector_type(4)));
typedef double double3 __attribute__((ext_vector_type(3)));
typedef long long long3 __attribute__((ext_vector_type(3)));
typedef int int4 __attribute__((ext_vector_type(4)));
typedef unsigned uint4 __attribute__((ext_vector_type(4)));
typedef short short4 __attribute__((ext_vector_type(4)));
typedef bool bool4 __attribute__((ext_vector_type(4)));
typedef bool bool8 __attribute__((ext_vector_type(8)));
typedef bool bool17 __attribute__((ext_vector_type(17)));
typedef bool bool33 __attribute__((ext_vector_type(33)));
typedef int GV __attribute__((vector_size(16)));
typedef float GF __attribute__((vector_size(16)));

float4 global = {1, 2, 3, 4};
bool4 global_bool = {1, 0, 1, 1};
bool17 global_bool17;

float4 conditional(int4 c, float4 a, float4 b) { return c ? a : b; }

float4 conditional_splat(int4 c, float a) { return c ? a : 1.0f; }

uint4 conditional_unsigned(uint4 c, uint4 a) { return c ? a : 2; }

float4 conditional_bool(bool4 c, float4 a) { return c ? a : 1; }

int4 compare_conditional(int4 a, int4 b) { return (a < b) ? a : b; }

float4 compare_float_conditional(float4 a, float4 b) { return (a < b) ? a : b; }

void compare_signed(int4 a, int4 b, int4 *out)
{
    out[0] = a == b;
    out[1] = a != b;
    out[2] = a < b;
    out[3] = a <= b;
    out[4] = a > b;
    out[5] = a >= b;
}

void compare_unsigned(uint4 a, uint4 b, int4 *out)
{
    out[0] = a == b;
    out[1] = a != b;
    out[2] = a < b;
    out[3] = a <= b;
    out[4] = a > b;
    out[5] = a >= b;
}

void compare_float(float4 a, float4 b, int4 *out)
{
    out[0] = a == b;
    out[1] = a != b;
    out[2] = a < b;
    out[3] = a <= b;
    out[4] = a > b;
    out[5] = a >= b;
}

int4 logical_not_signed(int4 a) { return !a; }

int4 logical_not_unsigned(uint4 a) { return !a; }

int4 logical_not_float(float4 a) { return !a; }

int4 compare_bitwise(int4 a, int4 b, int4 c, int4 d) { return (a < b) & (c < d); }

short4 compare_narrow(short4 a, short4 b) { return a >= b; }

short4 shift(short4 a, int i) { return (a << 1) + (i << a) + (a >> 2); }

float4 splat(float x, int i)
{
    float4 v = x;
    return v + i + (float4){1, 2, 3, 4};
}

float4 init(float x)
{
    float4 v = {x, 1, 2};
    return v;
}

float4 init_vector(GF g)
{
    float4 v = {g};
    return v;
}

float4 mixed(GF g, GV v) { return (g + global) - (float4)v; }

float2 compound(float2 a, float2 b)
{
    float2 r = {};
    r += a;
    r -= b;
    r *= 2;
    r /= a;
    return r;
}

float3 vec3(float3 a, float3 b)
{
    float3 r = a + b;
    r[2] = 7;
    return r * 2.0f;
}

bool4 bool_compare(bool4 a, bool4 b) { return a == b; }

void bool_compare_all(bool4 a, bool4 b, bool4 *out)
{
    out[0] = a != b;
    out[1] = a < b;
    out[2] = a <= b;
    out[3] = a > b;
    out[4] = a >= b;
}

bool4 bool_not(bool4 a) { return ~a; }

bool4 bool_negate(bool4 a) { return -a; }

bool4 bool_logical_not(bool4 a) { return !a; }

bool4 bool_bitwise(bool4 a, bool4 b) { return (a & b) | (a ^ 1); }

bool4 bool_convert(int4 a) { return a; }

bool4 bool_conditional(bool4 c, bool4 a, bool4 b) { return c ? a : b; }

bool4 bool_load(bool4 *p) { return *p; }

void bool_store(bool4 *p, bool4 v) { *p = v; }

int bool_get(bool4 v, int i) { return v[i]; }

void bool_set(bool4 *v, int i) { (*v)[i] = 1; }

bool8 bool8_ops(int4 a, int4 b, bool8 x)
{
    bool8 y = x;
    y[3] = a[0] > 2;
    return y ^ x;
}

bool17 bool17_not(bool17 x) { return ~x; }

bool4 extern_bool4(bool4);

bool4 call_bool4(bool4 a)
{
    bool4 r = extern_bool4(a);
    return r;
}

void extern_bool33(bool33);

void call_bool33(bool33 a) { extern_bool33(a); }

bool4 bool_return(int c, bool4 a)
{
    if (c)
        return a;
    return ~a;
}

long3 vec3_indirect_return(long3 a, long3 *p)
{
    *p = a;
    a[1] = 2;
    return *p;
}

double3 vec3_indirect_add(double3 a, double3 b)
{
    return a + b;
}

long3 extern_long3(long3);

long3 vec3_indirect_call(long3 a)
{
    return extern_long3(a);
}

bool4 bool_array_short[3] = {{1, 1}};
bool4 bool_array_trailing[12] = {{1}};

struct bool_member {
    bool4 v;
    int x;
};

struct bool_member bool_member_init = {{1, 1}, 3};

int bool_member_get(struct bool_member *p, bool4 *a, int i)
{
    p->v[i] = 1;
    a[1] = p->v;
    return p->v[0] + a[2][i];
}

void vec3_element_store(float3 *p, int i)
{
    (*p)[i] = 1;
}

float vec3_element_compound(float3 *p, int i)
{
    return (*p)[i] += 1;
}

void vector_after_return(float3 *p, bool4 *q, float3 x)
{
    return;
    *p = x;
    *q = *q;
}
