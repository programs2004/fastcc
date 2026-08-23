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

static_assert(__builtin_rotateleft8(0x12, 4) == 0x21);
static_assert(__builtin_rotateleft16(0x1234, 4) == 0x2341);
static_assert(__builtin_rotateleft32(0x12345678u, 4) == 0x23456781u);
static_assert(__builtin_rotateleft64(0x0123456789abcdefULL, 4) == 0x123456789abcdef0ULL);

unsigned char rotateleft8(unsigned char value, unsigned char amount)
{
    return __builtin_rotateleft8(value, amount);
}

unsigned char rotateleft8_zero(void)
{
    return __builtin_rotateleft8(0, 0);
}

unsigned short rotateleft16(unsigned short value, unsigned short amount)
{
    return __builtin_rotateleft16(value, amount);
}

unsigned short rotateleft16_zero(void)
{
    return __builtin_rotateleft16(0, 0);
}

unsigned int rotateleft32(unsigned int value, unsigned int amount)
{
    return __builtin_rotateleft32(value, amount);
}

unsigned int rotateleft32_zero(void)
{
    return __builtin_rotateleft32(0, 0);
}

unsigned long long rotateleft64(unsigned long long value, unsigned long long amount)
{
    return __builtin_rotateleft64(value, amount);
}

unsigned long long rotateleft64_zero(void)
{
    return __builtin_rotateleft64(0, 0);
}
