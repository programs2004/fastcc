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

static_assert(__builtin_clz(1u) == 31);
static_assert(__builtin_clzl(1UL) == 63);
static_assert(__builtin_clzll(1ULL) == 63);
static_assert(__builtin_clzs((unsigned short)1) == 15);

static_assert(__builtin_clzg(1u) == 31);
static_assert(__builtin_clzg(0u, 32) == 32);
static_assert(__builtin_clzg(1UL) == 63);
static_assert(__builtin_clzg(0UL, 64) == 64);
static_assert(__builtin_clzg(1ULL) == 63);
static_assert(__builtin_clzg(0ULL, 64) == 64);
static_assert(__builtin_clzg((unsigned short)1) == 15);
static_assert(__builtin_clzg((unsigned short)0, 16) == 16);

int clz(unsigned int value)
{
    return __builtin_clz(value);
}

int clzl(unsigned long value)
{
    return __builtin_clzl(value);
}

int clzll(unsigned long long value)
{
    return __builtin_clzll(value);
}

int clzs(unsigned short value)
{
    return __builtin_clzs(value);
}

int clzg_u(unsigned int value)
{
    return __builtin_clzg(value);
}

int clzg_u_fallback(unsigned int value)
{
    return __builtin_clzg(value, 32);
}

int clzg_u_zero_fallback(int fallback)
{
    return __builtin_clzg(0u, fallback);
}

int clzg_ul(unsigned long value)
{
    return __builtin_clzg(value);
}

int clzg_ul_fallback(unsigned long value)
{
    return __builtin_clzg(value, 64);
}

int clzg_ull(unsigned long long value)
{
    return __builtin_clzg(value);
}

int clzg_ull_fallback(unsigned long long value)
{
    return __builtin_clzg(value, 64);
}

int clzg_us(unsigned short value)
{
    return __builtin_clzg(value);
}

int clzg_us_fallback(unsigned short value)
{
    return __builtin_clzg(value, 16);
}
