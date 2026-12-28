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

#include <stdarg.h>

union Payload {
    int word;
    unsigned char bytes[4];
};

struct Object {
    int prefix;
    union Payload payload;
    int suffix;
};

struct Pair {
    long first;
    long second;
};

static int values[4];
static struct Object objects[2];
static struct Pair pair;
static struct Pair pairs[3];
static _Complex double number;
static _Complex float numbers[4];
static va_list list;

static_assert(values + 1 && 1);
static_assert(values + 3 ? 1 : 0);
static_assert((bool)(values + 2));
static_assert(values + 1 != nullptr);
static_assert(&values[1] == values + 1);
static_assert(&values[2] != values + 1);
static_assert(&objects[1].suffix == &objects[1].suffix);

int *array_element_address(void)
{
    return &values[2];
}

int *pointer_stride_address(void)
{
    return values + 3;
}

int *negative_stride_address(void)
{
    return values + 2 - 1;
}

int *struct_member_address(void)
{
    return &objects[1].suffix;
}

int *union_member_address(void)
{
    return &objects[1].payload.word;
}

unsigned char *union_array_element_address(void)
{
    return &objects[1].payload.bytes[2];
}

char *string_element_address(void)
{
    return &"constant global address"[9];
}

long *fixed_member_address(void)
{
    return &((struct Pair *)16)[1].second;
}

int take_pair(struct Pair pair);

int global_struct_argument(void)
{
    return take_pair(pair) + take_pair(pairs[2]);
}

int variable_element_argument(int index)
{
    return take_pair(pairs[index]);
}

_Complex double global_complex_load(void)
{
    return number;
}

void global_complex_store(_Complex double value)
{
    number = value;
    numbers[2] = numbers[1];
}

int global_va_list_int(void)
{
    return va_arg(list, int);
}

double global_va_list_double(void)
{
    return va_arg(list, double);
}

struct Pair global_va_list_struct(void)
{
    return va_arg(list, struct Pair);
}
