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

static_assert(__builtin_parity(0u) == 0);
static_assert(__builtin_parity(1u) == 1);
static_assert(__builtin_parity(3u) == 0);
static_assert(__builtin_parityl(0UL) == 0);
static_assert(__builtin_parityl(1UL) == 1);
static_assert(__builtin_parityl(3UL) == 0);
static_assert(__builtin_parityll(0ULL) == 0);
static_assert(__builtin_parityll(1ULL) == 1);
static_assert(__builtin_parityll(3ULL) == 0);

int parity(unsigned int value)
{
    return __builtin_parity(value);
}

int parity_zero(void)
{
    return __builtin_parity(0u);
}

int parityl(unsigned long value)
{
    return __builtin_parityl(value);
}

int parityl_zero(void)
{
    return __builtin_parityl(0UL);
}

int parityll(unsigned long long value)
{
    return __builtin_parityll(value);
}

int parityll_zero(void)
{
    return __builtin_parityll(0ULL);
}
