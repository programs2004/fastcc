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
typedef short short4 __attribute__((vector_size(8)));
typedef unsigned char uchar4 __attribute__((vector_size(4)));
typedef float float4 __attribute__((vector_size(16)));
typedef double double4 __attribute__((vector_size(32)));
typedef _Float16 half4 __attribute__((vector_size(8)));
typedef int ext_int3 __attribute__((ext_vector_type(3)));
typedef float ext_float3 __attribute__((ext_vector_type(3)));

constexpr int4 int4_value = {256, 257, -1, 3};
constexpr float4 float4_value = {1.5f, -2.5f, 3.9f, 0.0f};

constexpr float4 int4_to_float4 = __builtin_convertvector(int4_value, float4);
static_assert(int4_to_float4[0] == 256.0f && int4_to_float4[2] == -1.0f);

constexpr uchar4 int4_to_uchar4 = __builtin_convertvector(int4_value, uchar4);
static_assert(int4_to_uchar4[0] == 0 && int4_to_uchar4[1] == 1 && int4_to_uchar4[2] == 255 && int4_to_uchar4[3] == 3);

constexpr int4 uchar4_to_int4 = __builtin_convertvector(int4_to_uchar4, int4);
static_assert(uchar4_to_int4[2] == 255);

constexpr int4 float4_to_int4 = __builtin_convertvector(float4_value, int4);
static_assert(float4_to_int4[0] == 1 && float4_to_int4[1] == -2 && float4_to_int4[2] == 3 && float4_to_int4[3] == 0);

constexpr double4 float4_to_double4 = __builtin_convertvector(float4_value, double4);
static_assert(float4_to_double4[1] == -2.5);

float4 convertvector_int4_to_float4(int4 value)
{
    return __builtin_convertvector(value, float4);
}

float4 convertvector_uint4_to_float4(uint4 value)
{
    return __builtin_convertvector(value, float4);
}

int4 convertvector_float4_to_int4(float4 value)
{
    return __builtin_convertvector(value, int4);
}

uchar4 convertvector_float4_to_uchar4(float4 value)
{
    return __builtin_convertvector(value, uchar4);
}

double4 convertvector_float4_to_double4(float4 value)
{
    return __builtin_convertvector(value, double4);
}

float4 convertvector_double4_to_float4(double4 value)
{
    return __builtin_convertvector(value, float4);
}

half4 convertvector_float4_to_half4(float4 value)
{
    return __builtin_convertvector(value, half4);
}

short4 convertvector_int4_to_short4(int4 value)
{
    return __builtin_convertvector(value, short4);
}

int4 convertvector_uchar4_to_int4(uchar4 value)
{
    return __builtin_convertvector(value, int4);
}

uint4 convertvector_int4_to_uint4(int4 value)
{
    return __builtin_convertvector(value, uint4);
}

ext_float3 convertvector_ext_int3_to_ext_float3(ext_int3 value)
{
    return __builtin_convertvector(value, ext_float3);
}
