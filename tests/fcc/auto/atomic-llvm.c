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

int atomic_load_dynamic(int *ptr, int order)
{
    return __atomic_load_n(ptr, order);
}

void atomic_store_dynamic(int *ptr, int order)
{
    __atomic_store_n(ptr, 1, order);
}

int atomic_load_acquire(int *ptr)
{
    return __atomic_load_n(ptr, __ATOMIC_ACQUIRE);
}

int atomic_load_relaxed(int *ptr)
{
    return __atomic_load_n(ptr, __ATOMIC_RELAXED);
}

int atomic_load_consume(int *ptr)
{
    return __atomic_load_n(ptr, __ATOMIC_CONSUME);
}

int atomic_load_seq_cst(int *ptr)
{
    return __atomic_load_n(ptr, __ATOMIC_SEQ_CST);
}

void atomic_store_release(int *ptr, int value)
{
    __atomic_store_n(ptr, value, __ATOMIC_RELEASE);
}

void atomic_store_relaxed(int *ptr, int value)
{
    __atomic_store_n(ptr, value, __ATOMIC_RELAXED);
}

void atomic_store_seq_cst(int *ptr, int value)
{
    __atomic_store_n(ptr, value, __ATOMIC_SEQ_CST);
}
