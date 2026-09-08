// RUN: %cc -std=c23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.clang.ll %s
// RUN: llvm-diff %t.aarch64-linux.fcc.ll %t.aarch64-linux.clang.ll
// RUN: %cc -std=c23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.clang.ll %s
// RUN: llvm-diff %t.aarch64-darwin.fcc.ll %t.aarch64-darwin.clang.ll
// RUN: %cc -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.clang.ll %s
// RUN: llvm-diff %t.x86_64-linux.fcc.ll %t.x86_64-linux.clang.ll
// RUN: %cc -std=c23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.clang.ll %s
// RUN: llvm-diff %t.x86_64-darwin.fcc.ll %t.x86_64-darwin.clang.ll

static_assert(__builtin_copysignf(-1.0f, 2.0f) == 1.0f);
static_assert(__builtin_copysign(1.0, -2.0) == -1.0);
static_assert(__builtin_copysignl(-1.0L, 2.0L) == 1.0L);

float copysignf_value(float value, float sign)
{
    return __builtin_copysignf(value, sign);
}

float copysignf_constant(void)
{
    return __builtin_copysignf(1.0f, 2.0f);
}

double copysign_value(double value, double sign)
{
    return __builtin_copysign(value, sign);
}

double copysign_constant(void)
{
    return __builtin_copysign(1.0, 2.0);
}

long double copysignl_value(long double value, long double sign)
{
    return __builtin_copysignl(value, sign);
}

long double copysignl_constant(void)
{
    return __builtin_copysignl(1.0L, 2.0L);
}

_Float16 copysignf16_value(_Float16 value, _Float16 sign)
{
    return __builtin_copysignf16(value, sign);
}

_Float16 copysignf16_constant(void)
{
    return __builtin_copysignf16(1.0f16, 2.0f16);
}
