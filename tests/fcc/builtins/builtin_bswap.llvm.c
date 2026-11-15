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

static_assert(__builtin_bswap16(0x1234) == 0x3412);
static_assert(__builtin_bswap32(0x12345678u) == 0x78563412);
static_assert(__builtin_bswap32(0x0123456789abcdefULL) == 0xefcdab89);
static_assert(__builtin_bswap64(0x0123456789abcdefULL) == 0xefcdab8967452301ULL);

typedef unsigned _BitInt(48) uint48_t;

static_assert(__builtin_bswapg((unsigned char)0x12) == 0x12);
static_assert(__builtin_bswapg((_Bool)1) == 1);
static_assert(__builtin_bswapg((short)0x0080) == (short)0x8000);
static_assert(__builtin_bswapg((uint48_t)0x123456789abc) == (uint48_t)0xbc9a78563412);

unsigned short bswap16(unsigned short value)
{
    return __builtin_bswap16(value);
}

unsigned int bswap32(unsigned int value)
{
    return __builtin_bswap32(value);
}

unsigned long long bswap64(unsigned long long value)
{
    return __builtin_bswap64(value);
}
