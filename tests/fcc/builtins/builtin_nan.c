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

static_assert(__builtin_nanf16("0x123") != __builtin_nanf16("0x123"));
static_assert(__builtin_nan("0x123") != __builtin_nan("0x123"));
static_assert(__builtin_nanf("0x123") != __builtin_nanf("0x123"));
static_assert(__builtin_nanl("0x123") != __builtin_nanl("0x123"));

_Float16 nanf16_builtin(void)
{
    return __builtin_nanf16("0x123");
}

double nan_builtin(void)
{
    return __builtin_nan("0x123");
}

float nanf_builtin(void)
{
    return __builtin_nanf("0x123");
}

long double nanl_builtin(void)
{
    return __builtin_nanl("0x123");
}

_Float16 nanf16_runtime(const char *payload)
{
    return __builtin_nanf16(payload);
}

double nan_runtime(const char *payload)
{
    return __builtin_nan(payload);
}

float nanf_runtime(const char *payload)
{
    return __builtin_nanf(payload);
}

long double nanl_runtime(const char *payload)
{
    return __builtin_nanl(payload);
}

_Float16 nanf16_empty(void)
{
    return __builtin_nanf16("");
}

double nan_empty(void)
{
    return __builtin_nan("");
}

float nanf_empty(void)
{
    return __builtin_nanf("");
}

long double nanl_empty(void)
{
    return __builtin_nanl("");
}
