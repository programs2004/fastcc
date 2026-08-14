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

struct InternalPadding {
    int kind;
    long bits;
};

struct TailPadding {
    long bits;
    int kind;
};

static struct InternalPadding internal = {.kind = 4, .bits = 32};
static struct TailPadding tail = {.bits = 32, .kind = 4};
static const unsigned short short_prefix[16] = {1, 2};
static const unsigned short array_prefix[16] = {1, 2, 3, 4, 5, 6, 7, 8};

struct InternalPadding *internal_padding(void)
{
    return &internal;
}

struct TailPadding *tail_padding(void)
{
    return &tail;
}

unsigned short short_prefix_value(unsigned short index)
{
    return short_prefix[index];
}

unsigned short array_prefix_value(unsigned short index)
{
    return array_prefix[index];
}
