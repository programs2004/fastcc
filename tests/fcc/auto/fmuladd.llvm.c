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

float add_left(float a, float b, float c)
{
    return a * b + c;
}

float add_right(float a, float b, float c)
{
    return c + a * b;
}

float sub_left(float a, float b, float c)
{
    return a * b - c;
}

float sub_right(float a, float b, float c)
{
    return c - a * b;
}

float add_neg_left(float a, float b, float c)
{
    return -(a * b) + c;
}

float add_neg_right(float a, float b, float c)
{
    return c + -(a * b);
}

float sub_neg_left(float a, float b, float c)
{
    return -(a * b) - c;
}

float sub_neg_right(float a, float b, float c)
{
    return c - -(a * b);
}

float add_two_muls(float a, float b, float c, float d)
{
    return a * b + c * d;
}

float add_assign(float *value, float a, float b)
{
    return *value += a * b;
}

float sub_assign(float *value, float a, float b)
{
    return *value -= a * b;
}

float add_double_neg(float a, float b, float c)
{
    return -(-(a * b)) + c;
}

float add_fence(float a, float b, float c)
{
    return __arithmetic_fence(a * b) + c;
}

float add_neg_fence(float a, float b, float c)
{
    return -__arithmetic_fence(a * b) + c;
}

float add_comma(float *value, float a, float b, float c)
{
    return (*value = c, a * b) + c;
}

float add_same_type_cast(float a, float b, float c)
{
    return (float)(a * b) + c;
}

double add_extended(float a, float b, double c)
{
    return a * b + c;
}

float add_assigned_mul(float *value, float a, float b, float c)
{
    return (*value = a * b) + c;
}

float add_constant_mul(float c)
{
    return 2.0f * 3.0f + c;
}

float add_const_variable_mul(float c)
{
    const float scale = 2.0f;
    return scale * -(float)3 + c;
}

float add_half_constant_mul(float a, float c)
{
    return 2.0f * a + c;
}

_Float16 add_float16(_Float16 a, _Float16 b, _Float16 c)
{
    return a * b + c;
}

_Complex float add_complex(_Complex float a, float b, float c)
{
    return a + b * c;
}

_Complex float sub_complex(_Complex float a, float b, float c)
{
    return b * c - a;
}

typedef float v4sf __attribute__((vector_size(16)));

v4sf add_vector(v4sf a, v4sf b, v4sf c)
{
    return a * b + c;
}

v4sf sub_neg_vector(v4sf a, v4sf b, v4sf c)
{
    return c - -(a * b);
}

v4sf add_vector_constant_mul(v4sf c)
{
    return (v4sf){1, 2, 3, 4} * (v4sf){5, 6, 7, 8} + c;
}

void atomic_add_assign(_Atomic float *value, float a, float b)
{
    *value += a * b;
}

void atomic_sub_assign(_Atomic double *value, float a, float b)
{
    *value -= a * b;
}
