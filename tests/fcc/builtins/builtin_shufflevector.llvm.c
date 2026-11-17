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

typedef int int2 __attribute__((vector_size(8)));
typedef int int4 __attribute__((vector_size(16)));
typedef int int8 __attribute__((vector_size(32)));
typedef unsigned char uchar4 __attribute__((vector_size(4)));
typedef float float4 __attribute__((vector_size(16)));
typedef int ext_int3 __attribute__((ext_vector_type(3)));
typedef int ext_int4 __attribute__((ext_vector_type(4)));
typedef bool ext_bool4 __attribute__((ext_vector_type(4)));

constexpr int4 int4_lhs = {1, 2, 3, 4};
constexpr int4 int4_rhs = {5, 6, 7, 8};
constexpr ext_int4 ext_int4_value = {10, 20, 30, 40};
constexpr ext_bool4 ext_bool4_value = {true, false, false, true};

constexpr int4 int4_shuffle = __builtin_shufflevector(int4_lhs, int4_rhs, 7, 0, 5, 2);
static_assert(int4_shuffle[0] == 8 && int4_shuffle[1] == 1 && int4_shuffle[2] == 6 && int4_shuffle[3] == 3);

constexpr int2 int2_shuffle = __builtin_shufflevector(int4_lhs, int4_rhs, 1, 6);
static_assert(int2_shuffle[0] == 2 && int2_shuffle[1] == 7);

constexpr int8 int8_shuffle = __builtin_shufflevector(int4_lhs, int4_rhs, 0, 1, 2, 3, 4, 5, 6, 7);
static_assert(int8_shuffle[3] == 4 && int8_shuffle[4] == 5 && int8_shuffle[7] == 8);

constexpr ext_int4 ext_int4_shuffle = __builtin_shufflevector(ext_int4_value, ext_int4_value, 3, 2, 1, 0);
static_assert(ext_int4_shuffle[0] == 40 && ext_int4_shuffle[3] == 10);

constexpr ext_bool4 ext_bool4_shuffle = __builtin_shufflevector(ext_bool4_value, ext_bool4_value, 1, 0, 3, 2);
static_assert(!ext_bool4_shuffle[0] && ext_bool4_shuffle[1] && ext_bool4_shuffle[2] && !ext_bool4_shuffle[3]);

int4 shufflevector_int4(int4 lhs, int4 rhs)
{
    return __builtin_shufflevector(lhs, rhs, 0, 4, 1, 5);
}

int2 shufflevector_int2_poison(int4 value)
{
    return __builtin_shufflevector(value, value, 3, -1);
}

int8 shufflevector_int8(int4 lhs, int4 rhs)
{
    return __builtin_shufflevector(lhs, rhs, 0, 1, 2, 3, 4, 5, 6, 7);
}

ext_int3 shufflevector_ext_int3(ext_int3 value)
{
    return __builtin_shufflevector(value, value, 2, 1, 0);
}

ext_bool4 shufflevector_ext_bool4(ext_bool4 lhs, ext_bool4 rhs)
{
    return __builtin_shufflevector(lhs, rhs, 0, 5, 2, 7);
}

int shufflevector_subscript(int4 value)
{
    return __builtin_shufflevector(value, value, 1, 2)[0];
}

float4 shufflevector_mask_int4(float4 value, int4 mask)
{
    return __builtin_shufflevector(value, mask);
}

float4 shufflevector_mask_uchar4(float4 value, uchar4 mask)
{
    return __builtin_shufflevector(value, mask);
}

ext_int3 shufflevector_mask_ext_int3(ext_int3 value, ext_int3 mask)
{
    return __builtin_shufflevector(value, mask);
}
