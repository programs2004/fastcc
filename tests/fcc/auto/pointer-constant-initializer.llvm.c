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

typedef int (*function)(int);

struct entry {
    int kind;
    void *data;
    function call;
};

union value {
    void *pointer;
    long integer;
};

void *object_null = (void *)0;
void *object_one = (void *)1;
void *object_minus_one = (void *)-1;
int *object_unsigned = (int *)0xffffffffu;
char *object_bool = (char *)(void *)true;
function function_one = (function)1;
_Atomic(void *) atomic_one = (void *)1;

void *array[4] = {(void *)1, nullptr, (void *)-1};
struct entry entries[] = {
    {1, (void *)1, (function)-1},
    {2, &object_one, nullptr},
};
union value member = {.pointer = (void *)8};

void *load_object(void)
{
    return object_one;
}

void *load_element(int index)
{
    return array[index];
}

int call_entry(int index, int argument)
{
    return entries[index].call(argument);
}

void *load_static(void)
{
    static void *local = (void *)-1;
    return local;
}
