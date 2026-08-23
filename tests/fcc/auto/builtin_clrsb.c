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

static_assert(__builtin_clrsb(0) == 31);
static_assert(__builtin_clrsb(-1) == 31);
static_assert(__builtin_clrsb(1) == 30);
static_assert(__builtin_clrsb(-2) == 30);

static_assert(__builtin_clrsbl(0L) == 63);
static_assert(__builtin_clrsbl(-1L) == 63);
static_assert(__builtin_clrsbl(1L) == 62);
static_assert(__builtin_clrsbl(-2L) == 62);

static_assert(__builtin_clrsbll(0LL) == 63);
static_assert(__builtin_clrsbll(-1LL) == 63);
static_assert(__builtin_clrsbll(1LL) == 62);
static_assert(__builtin_clrsbll(-2LL) == 62);

int clrsb(int value)
{
    return __builtin_clrsb(value);
}

int clrsbl(long value)
{
    return __builtin_clrsbl(value);
}

int clrsbll(long long value)
{
    return __builtin_clrsbll(value);
}
