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

static_assert(__builtin_bitreverse8(0x12) == 0x48);
static_assert(__builtin_bitreverse16(0x1234) == 0x2c48);
static_assert(__builtin_bitreverse32(0x12345678) == 0x1e6a2c48);
static_assert(__builtin_bitreverse64(0x0123456789abcdefULL) == 0xf7b3d591e6a2c480ULL);

typedef unsigned _BitInt(24) uint24_t;

static_assert(__builtin_bitreverseg((unsigned char)0x12) == 0x48);
static_assert(__builtin_bitreverseg((_Bool)1) == 1);
static_assert(__builtin_bitreverseg((signed char)0x01) == (signed char)0x80);
static_assert(__builtin_bitreverseg((uint24_t)0x123456) == (uint24_t)0x6a2c48);

unsigned char bitreverse8(unsigned char value)
{
    return __builtin_bitreverse8(value);
}

unsigned short bitreverse16(unsigned short value)
{
    return __builtin_bitreverse16(value);
}

unsigned int bitreverse32(unsigned int value)
{
    return __builtin_bitreverse32(value);
}

unsigned long long bitreverse64(unsigned long long value)
{
    return __builtin_bitreverse64(value);
}
