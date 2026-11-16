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

float fmaf_value(float value, float mul, float add)
{
    return __builtin_fmaf(value, mul, add);
}

float fmaf_constant(void)
{
    return __builtin_fmaf(1.5f, 1.5f, 1.5f);
}

double fma_value(double value, double mul, double add)
{
    return __builtin_fma(value, mul, add);
}

double fma_constant(void)
{
    return __builtin_fma(1.5, 1.5, 1.5);
}

long double fmal_value(long double value, long double mul, long double add)
{
    return __builtin_fmal(value, mul, add);
}

long double fmal_constant(void)
{
    return __builtin_fmal(1.5L, 1.5L, 1.5L);
}

_Float16 fmaf16_value(_Float16 value, _Float16 mul, _Float16 add)
{
    return __builtin_fmaf16(value, mul, add);
}

_Float16 fmaf16_constant(void)
{
    return __builtin_fmaf16(1.5f16, 1.5f16, 1.5f16);
}
