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

typedef int int4 __attribute__((vector_size(16)));
typedef unsigned int uint4 __attribute__((vector_size(16)));
typedef signed char char4 __attribute__((vector_size(4)));
typedef unsigned char uchar8 __attribute__((vector_size(8)));
typedef short short8 __attribute__((vector_size(16)));
typedef long long longlong2 __attribute__((vector_size(16)));
typedef float float4 __attribute__((vector_size(16)));
typedef double double2 __attribute__((vector_size(16)));
typedef int ext_int3 __attribute__((ext_vector_type(3)));
typedef float ext_float3 __attribute__((ext_vector_type(3)));
typedef bool ext_bool3 __attribute__((ext_vector_type(3)));
typedef bool ext_bool8 __attribute__((ext_vector_type(8)));

constexpr int4 int4_value = {1, -2, 3, 0x7fffffff};
constexpr uint4 uint4_value = {1u, 2u, 3u, 0xffffffffu};
constexpr char4 char4_value = {100, 100, 100, 100};
constexpr ext_int3 ext_int3_value = {-3, 4, -5};
constexpr ext_bool8 ext_bool8_value = {true, false, true, true, false, false, false, false};
constexpr ext_bool3 ext_bool3_value = {true, true, true};

static_assert(__builtin_reduce_add(int4_value) == (int)(1u - 2u + 3u + 0x7fffffffu));
static_assert(__builtin_reduce_add(uint4_value) == 5u);
static_assert(__builtin_reduce_add(char4_value) == (signed char)400);
static_assert(__builtin_reduce_add(ext_int3_value) == -4);
static_assert(__builtin_reduce_add(ext_bool8_value) == true);

static_assert(__builtin_reduce_mul(int4_value) == (int)(-6u * 0x7fffffffu));
static_assert(__builtin_reduce_mul(uint4_value) == 0xfffffffau);
static_assert(__builtin_reduce_mul(char4_value) == 0);
static_assert(__builtin_reduce_mul(ext_int3_value) == 60);

static_assert(__builtin_reduce_and(int4_value) == 0);
static_assert(__builtin_reduce_and(uint4_value) == 0u);
static_assert(__builtin_reduce_and(ext_bool8_value) == false);
static_assert(__builtin_reduce_and(ext_bool3_value) == true);

static_assert(__builtin_reduce_or(int4_value) == -1);
static_assert(__builtin_reduce_or(char4_value) == 100);
static_assert(__builtin_reduce_or(ext_bool8_value) == true);

static_assert(__builtin_reduce_xor(uint4_value) == (1u ^ 2u ^ 3u ^ 0xffffffffu));
static_assert(__builtin_reduce_xor(char4_value) == 0);
static_assert(__builtin_reduce_xor(ext_bool8_value) == true);
static_assert(__builtin_reduce_xor(ext_bool3_value) == true);

static_assert(__builtin_reduce_max(int4_value) == 0x7fffffff);
static_assert(__builtin_reduce_max(uint4_value) == 0xffffffffu);
static_assert(__builtin_reduce_max(ext_int3_value) == 4);
static_assert(__builtin_reduce_max(ext_bool8_value) == true);

static_assert(__builtin_reduce_min(int4_value) == -2);
static_assert(__builtin_reduce_min(uint4_value) == 1u);
static_assert(__builtin_reduce_min(ext_int3_value) == -5);
static_assert(__builtin_reduce_min(ext_bool8_value) == false);

int reduce_add_int4(int4 value)
{
    return __builtin_reduce_add(value);
}

short reduce_add_short8(short8 value)
{
    return __builtin_reduce_add(value);
}

int reduce_add_ext_int3(ext_int3 value)
{
    return __builtin_reduce_add(value);
}

bool reduce_add_ext_bool8(ext_bool8 value)
{
    return __builtin_reduce_add(value);
}

unsigned int reduce_mul_uint4(uint4 value)
{
    return __builtin_reduce_mul(value);
}

long long reduce_mul_longlong2(longlong2 value)
{
    return __builtin_reduce_mul(value);
}

int reduce_and_int4(int4 value)
{
    return __builtin_reduce_and(value);
}

bool reduce_and_ext_bool8(ext_bool8 value)
{
    return __builtin_reduce_and(value);
}

unsigned char reduce_or_uchar8(uchar8 value)
{
    return __builtin_reduce_or(value);
}

bool reduce_or_ext_bool3(ext_bool3 value)
{
    return __builtin_reduce_or(value);
}

int reduce_xor_int4(int4 value)
{
    return __builtin_reduce_xor(value);
}

bool reduce_xor_ext_bool8(ext_bool8 value)
{
    return __builtin_reduce_xor(value);
}

int reduce_max_int4(int4 value)
{
    return __builtin_reduce_max(value);
}

unsigned int reduce_max_uint4(uint4 value)
{
    return __builtin_reduce_max(value);
}

signed char reduce_max_char4(char4 value)
{
    return __builtin_reduce_max(value);
}

float reduce_max_float4(float4 value)
{
    return __builtin_reduce_max(value);
}

bool reduce_max_ext_bool8(ext_bool8 value)
{
    return __builtin_reduce_max(value);
}

int reduce_min_ext_int3(ext_int3 value)
{
    return __builtin_reduce_min(value);
}

unsigned char reduce_min_uchar8(uchar8 value)
{
    return __builtin_reduce_min(value);
}

double reduce_min_double2(double2 value)
{
    return __builtin_reduce_min(value);
}

float reduce_maximum_float4(float4 value)
{
    return __builtin_reduce_maximum(value);
}

float reduce_maximum_ext_float3(ext_float3 value)
{
    return __builtin_reduce_maximum(value);
}

double reduce_minimum_double2(double2 value)
{
    return __builtin_reduce_minimum(value);
}

float reduce_in_order_fadd_float4(float4 value, float start)
{
    return __builtin_reduce_in_order_fadd(value, start);
}

float reduce_in_order_fadd_float4_double(float4 value, double start)
{
    return __builtin_reduce_in_order_fadd(value, start);
}

float reduce_in_order_fadd_float4_constant(float4 value)
{
    return __builtin_reduce_in_order_fadd(value, 1.0f);
}

float reduce_assoc_fadd_float4(float4 value)
{
    return __builtin_reduce_assoc_fadd(value);
}

double reduce_assoc_fadd_double2(double2 value, float start)
{
    return __builtin_reduce_assoc_fadd(value, start);
}
