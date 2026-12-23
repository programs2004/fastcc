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

int *advance(int *pointer, long offset)
{
    pointer += offset;
    return pointer;
}

int *retreat(int *pointer, unsigned offset)
{
    return pointer -= offset;
}

bool add_pointer_to_bool(bool flag, int *pointer)
{
    flag += pointer;
    return flag;
}

bool add_byte_pointer_to_bool(bool flag, char *pointer)
{
    return flag += pointer;
}

typedef int (*function)(int);

void *add_void(void *pointer, int offset)
{
    return pointer + offset;
}

void *sub_void(void *pointer, long offset)
{
    return pointer - offset;
}

void *compound_void(void *pointer, int offset)
{
    pointer += offset;
    pointer -= offset;
    pointer++;
    return --pointer;
}

function add_function(function pointer, int offset)
{
    return pointer + offset;
}

int call_next_function(function pointer)
{
    pointer++;
    return pointer(1);
}

void *atomic_void(_Atomic(void *) *pointer)
{
    return (*pointer)++;
}
