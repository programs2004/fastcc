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

union Payload {
    int word;
    unsigned char bytes[4];
};

struct Object {
    int prefix;
    union Payload payload;
    int suffix;
};

static int values[4];
static struct Object objects[2];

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
