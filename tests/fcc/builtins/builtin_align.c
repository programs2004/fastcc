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

static_assert(__builtin_align_up(5, 4) == 8);
static_assert(__builtin_align_down(7, 4) == 4);
static_assert(__builtin_align_up(-5, 4) == -4);
static_assert(__builtin_align_down(-5, 4) == -8);
static_assert(__builtin_is_aligned(16, 8));
static_assert(__builtin_align_up((_BitInt(16))5, (_BitInt(16))4) == 8);
static_assert(__builtin_align_down((unsigned _BitInt(16))7, 4) == 4);
static_assert(__builtin_is_aligned((_BitInt(16))16, 8));
static_assert(!__builtin_is_aligned(12, 8));
static_assert(_Generic(__builtin_align_up(5, 4), int: 1, default: 0));
static_assert(_Generic(__builtin_align_down(5u, 4), unsigned int: 1, default: 0));
static_assert(_Generic(__builtin_align_up((void *)0, 4), void *: 1, default: 0));

int align_up_constant(void)
{
    return __builtin_align_up(5, 4);
}

_Bool is_aligned_constant(void)
{
    return __builtin_is_aligned(8, 4);
}

int align_up_int(int value, unsigned long alignment)
{
    return __builtin_align_up(value, alignment);
}

int align_down_int(int value, unsigned long alignment)
{
    return __builtin_align_down(value, alignment);
}

unsigned long align_up_ulong(unsigned long value, unsigned long alignment)
{
    return __builtin_align_up(value, alignment);
}

void *align_up_pointer(void *value, unsigned long alignment)
{
    return __builtin_align_up(value, alignment);
}

int *align_down_pointer(int *value, unsigned long alignment)
{
    return __builtin_align_down(value, alignment);
}

_Bool is_aligned_int(int value, unsigned long alignment)
{
    return __builtin_is_aligned(value, alignment);
}

_Bool is_aligned_pointer(void *value, unsigned long alignment)
{
    return __builtin_is_aligned(value, alignment);
}
