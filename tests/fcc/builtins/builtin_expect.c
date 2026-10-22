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

long side(void);

static_assert(__builtin_expect(1, side()) == 1);
static_assert(__builtin_expect(0, side()) == 0);
static_assert(__builtin_expect_with_probability(1, side(), 0.75) == 1);
static_assert(__builtin_expect_with_probability(0, side(), 1) == 0);
static_assert(__builtin_expect_with_probability(1, side(), 0.5f) == 1);

long expect_long(long value, long expected)
{
    return __builtin_expect(value, expected);
}

int expect_int(int value, int expected)
{
    return __builtin_expect(value, expected);
}

long expect_side_effect(long value)
{
    return __builtin_expect(value, side());
}

long expect_with_probability(long value, long expected)
{
    return __builtin_expect_with_probability(value, expected, 0.75);
}

int expect_with_probability_int(int value, int expected)
{
    return __builtin_expect_with_probability(value, expected, 1);
}

long expect_with_probability_float(long value, long expected)
{
    return __builtin_expect_with_probability(value, expected, 0.5f);
}

long expect_with_probability_side_effect(long value)
{
    return __builtin_expect_with_probability(value, side(), 0.75);
}
