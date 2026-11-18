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

unsigned char *next(void);

void memreverse8_runtime(size_t size, unsigned char *ptr)
{
    __builtin_stdc_memreverse8(size, ptr);
}

void memreverse8_empty(unsigned char *ptr)
{
    __builtin_stdc_memreverse8(0, ptr);
    __builtin_stdc_memreverse8(1, next());
}

void memreverse8_bswap(unsigned char *ptr)
{
    __builtin_stdc_memreverse8(2, ptr);
    __builtin_stdc_memreverse8(sizeof(int), ptr);
    __builtin_stdc_memreverse8(8, ptr);
}

void memreverse8_library(unsigned char *ptr)
{
    __builtin_stdc_memreverse8(3, ptr);
    __builtin_stdc_memreverse8(16, ptr);
}
