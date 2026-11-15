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

int assume_int(int n)
{
    __builtin_assume(n);
    return n;
}

int assume_bool(int n)
{
    __builtin_assume(n != 0);
    return n;
}

void *assume_aligned_pointer(void *ptr)
{
    return __builtin_assume_aligned(ptr, 16);
}

void *assume_aligned_offset(void *ptr, long offset)
{
    return __builtin_assume_aligned(ptr, 32, offset);
}

int *assume_aligned_integer_pointer(int *ptr)
{
    return __builtin_assume_aligned(ptr, 64);
}

void assume_separate_storage(void *lhs, void *rhs)
{
    __builtin_assume_separate_storage(lhs, rhs);
}

void assume_separate_storage_typed(int *lhs, const double *rhs)
{
    __builtin_assume_separate_storage(lhs, rhs);
}
