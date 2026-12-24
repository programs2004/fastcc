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

static_assert(__builtin_ctz(1u) == 0);
static_assert(__builtin_ctzl(1UL) == 0);
static_assert(__builtin_ctzll(1ULL) == 0);
static_assert(__builtin_ctzs((unsigned short)1) == 0);

static_assert(__builtin_ctzg(1u) == 0);
static_assert(__builtin_ctzg(0u, 32) == 32);
static_assert(__builtin_ctzg(1UL) == 0);
static_assert(__builtin_ctzg(0UL, 64) == 64);
static_assert(__builtin_ctzg(1ULL) == 0);
static_assert(__builtin_ctzg(0ULL, 64) == 64);
static_assert(__builtin_ctzg((unsigned short)1) == 0);
static_assert(__builtin_ctzg((unsigned short)0, 16) == 16);

int ctz(unsigned int value)
{
    return __builtin_ctz(value);
}

int ctz_zero(void)
{
    return __builtin_ctz(0u);
}

int ctzl(unsigned long value)
{
    return __builtin_ctzl(value);
}

int ctzll(unsigned long long value)
{
    return __builtin_ctzll(value);
}

int ctzs(unsigned short value)
{
    return __builtin_ctzs(value);
}

int ctzg_u(unsigned int value)
{
    return __builtin_ctzg(value);
}

int ctzg_u_fallback(unsigned int value)
{
    return __builtin_ctzg(value, 32);
}

int ctzg_u_zero(void)
{
    return __builtin_ctzg(0u);
}

int ctzg_u_zero_fallback(void)
{
    return __builtin_ctzg(0u, 32);
}

int ctzg_u_zero_fallback_value(int fallback)
{
    return __builtin_ctzg(0u, fallback);
}

int ctzg_ul(unsigned long value)
{
    return __builtin_ctzg(value);
}

int ctzg_ul_fallback(unsigned long value)
{
    return __builtin_ctzg(value, 64);
}

int ctzg_ull(unsigned long long value)
{
    return __builtin_ctzg(value);
}

int ctzg_ull_fallback(unsigned long long value)
{
    return __builtin_ctzg(value, 64);
}

int ctzg_us(unsigned short value)
{
    return __builtin_ctzg(value);
}

int ctzg_us_fallback(unsigned short value)
{
    return __builtin_ctzg(value, 16);
}
