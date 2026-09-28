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

static_assert(__builtin_nansf16("0x123") != __builtin_nansf16("0x123"));
static_assert(__builtin_nans("0x123") != __builtin_nans("0x123"));
static_assert(__builtin_nansf("0x123") != __builtin_nansf("0x123"));
static_assert(__builtin_nansl("0x123") != __builtin_nansl("0x123"));

_Float16 nansf16_builtin(void)
{
    return __builtin_nansf16("0x123");
}

double nans_builtin(void)
{
    return __builtin_nans("0x123");
}

float nansf_builtin(void)
{
    return __builtin_nansf("0x123");
}

long double nansl_builtin(void)
{
    return __builtin_nansl("0x123");
}

_Float16 nansf16_runtime(const char *payload)
{
    return __builtin_nansf16(payload);
}

double nans_runtime(const char *payload)
{
    return __builtin_nans(payload);
}

float nansf_runtime(const char *payload)
{
    return __builtin_nansf(payload);
}

long double nansl_runtime(const char *payload)
{
    return __builtin_nansl(payload);
}

_Float16 nansf16_empty(void)
{
    return __builtin_nansf16("");
}

double nans_empty(void)
{
    return __builtin_nans("");
}

float nansf_empty(void)
{
    return __builtin_nansf("");
}

long double nansl_empty(void)
{
    return __builtin_nansl("");
}

double nans_constant(void)
{
    return __builtin_nans("0x7");
}

double nans_widen(void)
{
    return (double)__builtin_nansf("0x1");
}

float nans_narrow(void)
{
    return (float)__builtin_nans("0x8000000000");
}

double nans_add_negative_zero(void)
{
    return __builtin_nans("0x3") + -0.0;
}

double negative_zero_add_nans(void)
{
    return -0.0 + __builtin_nans("0x3");
}

double nans_add_zero(void)
{
    return __builtin_nans("0x3") + 0.0;
}

double nans_sub_zero(void)
{
    return __builtin_nans("0x3") - 0.0;
}

double nans_mul_one(void)
{
    return __builtin_nans("0x3") * 1.0;
}

double one_mul_nans(void)
{
    return 1.0 * __builtin_nans("0x3");
}

double nans_div_one(void)
{
    return __builtin_nans("0x3") / 1.0;
}
