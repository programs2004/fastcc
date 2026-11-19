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

#include <stddef.h>

void use(void *);

void *alloca_size(size_t size)
{
    return __builtin_alloca(size);
}

void *alloca_int(int size)
{
    return __builtin_alloca(size);
}

void alloca_constant(void)
{
    use(__builtin_alloca(0));
    use(__builtin_alloca(16));
}

void alloca_loop(int count)
{
    for (int i = 0; i < count; i++) {
        char *buffer = __builtin_alloca(i + 1);
        buffer[i] = 0;
        use(buffer);
    }
}

void alloca_uninitialized(int size)
{
    use(__builtin_alloca_uninitialized(size));
}

void alloca_with_align(size_t size)
{
    use(__builtin_alloca_with_align(size, 64));
    use(__builtin_alloca_with_align(size, 8));
    use(__builtin_alloca_with_align(16, 256));
    use(__builtin_alloca_with_align_uninitialized(size, 128));
}
