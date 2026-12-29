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

struct Packed {
    unsigned kind : 16;
    unsigned size : 8;
    unsigned alignment : 8;
};

struct Packed return_constant(void)
{
    return (struct Packed){3, 2, 1};
}

void sink_packed(struct Packed *);

void initialize_value(unsigned value)
{
    struct Packed packed = {value, 2, value};
    sink_packed(&packed);
}

void initialize_implicit(unsigned value)
{
    struct Packed packed = {.size = value};
    sink_packed(&packed);
}

struct Padded {
    char first;
    int low : 3;
    int high : 5;
    long last;
};

void sink_padded(struct Padded *);

void initialize_padding(long value)
{
    struct Padded padded = {1, 1, 2, value};
    sink_padded(&padded);
}

void initialize_designated(char value)
{
    struct Padded padded = {.high = 2, .first = value};
    sink_padded(&padded);
}

struct Tail {
    int first;
    int bits : 4;
};

void sink_tail(struct Tail *);

void initialize_tail(int value)
{
    struct Tail tail = {value, 1};
    sink_tail(&tail);
}

struct Leading {
    unsigned bits : 8;
    int last;
};

void sink_leading(struct Leading *);

void initialize_leading(int value)
{
    struct Leading leading = {1, value};
    sink_leading(&leading);
}

struct Outer {
    char first;
    struct Tail tail;
    _Bool flag : 1;
};

void sink_outer(struct Outer *);

void initialize_nested(int value)
{
    struct Outer outer = {1, {value, 1}, 1};
    sink_outer(&outer);
}

struct Large {
    long values[8];
    int bits : 4;
};

void sink_large(struct Large *);

void initialize_zeroed(long value)
{
    struct Large large = {{value}, 1};
    sink_large(&large);
}
