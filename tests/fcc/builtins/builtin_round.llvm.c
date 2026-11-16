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

float truncf_builtin(float value)
{
    return __builtin_truncf(value);
}

double trunc_builtin(double value)
{
    return __builtin_trunc(value);
}

long double truncl_builtin(long double value)
{
    return __builtin_truncl(value);
}

_Float16 truncf16_builtin(_Float16 value)
{
    return __builtin_truncf16(value);
}

double trunc_constant(void)
{
    return __builtin_trunc(1.5);
}

float roundf_builtin(float value)
{
    return __builtin_roundf(value);
}

double round_builtin(double value)
{
    return __builtin_round(value);
}

long double roundl_builtin(long double value)
{
    return __builtin_roundl(value);
}

_Float16 roundf16_builtin(_Float16 value)
{
    return __builtin_roundf16(value);
}

float roundevenf_builtin(float value)
{
    return __builtin_roundevenf(value);
}

double roundeven_builtin(double value)
{
    return __builtin_roundeven(value);
}

long double roundevenl_builtin(long double value)
{
    return __builtin_roundevenl(value);
}

_Float16 roundevenf16_builtin(_Float16 value)
{
    return __builtin_roundevenf16(value);
}

float rintf_builtin(float value)
{
    return __builtin_rintf(value);
}

double rint_builtin(double value)
{
    return __builtin_rint(value);
}

long double rintl_builtin(long double value)
{
    return __builtin_rintl(value);
}

_Float16 rintf16_builtin(_Float16 value)
{
    return __builtin_rintf16(value);
}

float nearbyintf_builtin(float value)
{
    return __builtin_nearbyintf(value);
}

double nearbyint_builtin(double value)
{
    return __builtin_nearbyint(value);
}

long double nearbyintl_builtin(long double value)
{
    return __builtin_nearbyintl(value);
}

long lroundf_builtin(float value)
{
    return __builtin_lroundf(value);
}

long lround_builtin(double value)
{
    return __builtin_lround(value);
}

long lroundl_builtin(long double value)
{
    return __builtin_lroundl(value);
}

long long llroundf_builtin(float value)
{
    return __builtin_llroundf(value);
}

long long llround_builtin(double value)
{
    return __builtin_llround(value);
}

long long llroundl_builtin(long double value)
{
    return __builtin_llroundl(value);
}

long lrintf_builtin(float value)
{
    return __builtin_lrintf(value);
}

long lrint_builtin(double value)
{
    return __builtin_lrint(value);
}

long lrintl_builtin(long double value)
{
    return __builtin_lrintl(value);
}

long long llrintf_builtin(float value)
{
    return __builtin_llrintf(value);
}

long long llrint_builtin(double value)
{
    return __builtin_llrint(value);
}

long long llrintl_builtin(long double value)
{
    return __builtin_llrintl(value);
}
