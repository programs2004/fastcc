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

static_assert(__builtin_ffs(0) == 0);
static_assert(__builtin_ffs(1) == 1);
static_assert(__builtin_ffs(2) == 2);
static_assert(__builtin_ffs(0x10) == 5);
static_assert(__builtin_ffs(-4) == 3);
static_assert(__builtin_ffsl(0L) == 0);
static_assert(__builtin_ffsl(2L) == 2);
static_assert(__builtin_ffsll(0LL) == 0);
static_assert(__builtin_ffsll(2LL) == 2);

int ffs_value(int value)
{
    return __builtin_ffs(value);
}

int ffs_zero(void)
{
    return __builtin_ffs(0);
}

int ffsl_value(long value)
{
    return __builtin_ffsl(value);
}

int ffsl_zero(void)
{
    return __builtin_ffsl(0L);
}

int ffsll_value(long long value)
{
    return __builtin_ffsll(value);
}

int ffsll_zero(void)
{
    return __builtin_ffsll(0LL);
}
