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

#include <stddef.h>

static char dynamic_object_size_buffer[16];

static_assert(__builtin_dynamic_object_size(dynamic_object_size_buffer, 0) == 16);
static_assert(__builtin_dynamic_object_size(dynamic_object_size_buffer, 3) == 16);
static_assert(__builtin_object_size(dynamic_object_size_buffer, (int)0.0) == 16);
static_assert(__builtin_dynamic_object_size(dynamic_object_size_buffer, (int)0.0) == 16);

size_t object_size_local(void)
{
    char buffer[16];
    return __builtin_object_size(buffer, 0);
}

size_t object_size_unknown(const void *ptr)
{
    return __builtin_object_size(ptr, 0);
}

size_t dynamic_object_size_local(void)
{
    char buffer[16];
    return __builtin_dynamic_object_size(buffer, 0);
}

size_t dynamic_object_size_unknown(const void *ptr)
{
    return __builtin_dynamic_object_size(ptr, 0);
}

size_t dynamic_object_size_min(const void *ptr)
{
    return __builtin_dynamic_object_size(ptr, 2);
}
