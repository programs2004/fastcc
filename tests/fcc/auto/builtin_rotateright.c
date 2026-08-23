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

static_assert(__builtin_rotateright8(0x12, 4) == 0x21);
static_assert(__builtin_rotateright16(0x1234, 4) == 0x4123);
static_assert(__builtin_rotateright32(0x12345678u, 4) == 0x81234567u);
static_assert(__builtin_rotateright64(0x0123456789abcdefULL, 4) == 0xf0123456789abcdeULL);

unsigned char rotateright8(unsigned char value, unsigned char amount)
{
    return __builtin_rotateright8(value, amount);
}

unsigned char rotateright8_zero(void)
{
    return __builtin_rotateright8(0, 0);
}

unsigned short rotateright16(unsigned short value, unsigned short amount)
{
    return __builtin_rotateright16(value, amount);
}

unsigned short rotateright16_zero(void)
{
    return __builtin_rotateright16(0, 0);
}

unsigned int rotateright32(unsigned int value, unsigned int amount)
{
    return __builtin_rotateright32(value, amount);
}

unsigned int rotateright32_zero(void)
{
    return __builtin_rotateright32(0, 0);
}

unsigned long long rotateright64(unsigned long long value, unsigned long long amount)
{
    return __builtin_rotateright64(value, amount);
}

unsigned long long rotateright64_zero(void)
{
    return __builtin_rotateright64(0, 0);
}
