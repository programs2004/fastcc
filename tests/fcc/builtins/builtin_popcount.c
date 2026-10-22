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

static_assert(__builtin_popcount(0u) == 0);
static_assert(__builtin_popcount(1u) == 1);
static_assert(__builtin_popcount(3u) == 2);
static_assert(__builtin_popcountl(0UL) == 0);
static_assert(__builtin_popcountl(3UL) == 2);
static_assert(__builtin_popcountll(3ULL) == 2);
static_assert(__builtin_popcount(-1) == sizeof(unsigned int) * 8);
static_assert(__builtin_popcountl(-1) == sizeof(unsigned long) * 8);
static_assert(__builtin_popcountll(-1) == sizeof(unsigned long long) * 8);
static_assert(__builtin_popcountg((unsigned short)0) == 0);
static_assert(__builtin_popcountg((unsigned short)3) == 2);

int popcount(unsigned int value)
{
    return __builtin_popcount(value);
}

int popcount_zero(void)
{
    return __builtin_popcount(0u);
}

int popcountl(unsigned long value)
{
    return __builtin_popcountl(value);
}

int popcountl_zero(void)
{
    return __builtin_popcountl(0UL);
}

int popcountll(unsigned long long value)
{
    return __builtin_popcountll(value);
}

int popcountll_zero(void)
{
    return __builtin_popcountll(0ULL);
}

int popcountg(unsigned short value)
{
    return __builtin_popcountg(value);
}

int popcountg_zero(void)
{
    return __builtin_popcountg((unsigned short)0);
}

int popcount_from_wide(unsigned long long value)
{
    return __builtin_popcount(value);
}

int popcountl_from_signed(int value)
{
    return __builtin_popcountl(value);
}
