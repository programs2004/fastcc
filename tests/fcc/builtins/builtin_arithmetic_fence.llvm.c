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

static_assert(__arithmetic_fence(1.0f) == 1.0f);
static_assert(__arithmetic_fence(1.0) == 1.0);
static_assert(__arithmetic_fence(1.0L) == 1.0L);
static_assert(__arithmetic_fence((_Float16)1.0f) == (_Float16)1.0f);
static_assert(__builtin_constant_p(__arithmetic_fence(1.0)));
static_assert(!__builtin_constant_p(__arithmetic_fence(__builtin_complex(1.0, 2.0))));

float arithmetic_fence_float(float value, float other)
{
    return __arithmetic_fence(value + other);
}

double arithmetic_fence_double(double value)
{
    return __arithmetic_fence(value);
}

long double arithmetic_fence_long_double(long double value)
{
    return __arithmetic_fence(value);
}

_Float16 arithmetic_fence_float16(_Float16 value)
{
    return __arithmetic_fence(value);
}

_Complex float arithmetic_fence_complex_float(_Complex float value)
{
    return __arithmetic_fence(value);
}

_Complex double arithmetic_fence_complex_double(_Complex double value)
{
    return __arithmetic_fence(value);
}

_Complex long double arithmetic_fence_complex_long_double(_Complex long double value)
{
    return __arithmetic_fence(value);
}

_Complex _Float16 arithmetic_fence_complex_float16(_Complex _Float16 value)
{
    return __arithmetic_fence(value);
}

_Complex double arithmetic_fence_complex_constant(void)
{
    return __arithmetic_fence((_Complex double){1.0, 2.0});
}

typedef float float4 __attribute__((vector_size(16)));
typedef double ext_double3 __attribute__((ext_vector_type(3)));

float4 arithmetic_fence_float4(float4 value, float4 other)
{
    return __arithmetic_fence(value + other);
}

ext_double3 arithmetic_fence_ext_double3(ext_double3 value)
{
    return __arithmetic_fence(value);
}
