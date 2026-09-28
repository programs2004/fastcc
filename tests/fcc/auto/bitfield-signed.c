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

enum Sign {
    Negative = -1,
    Positive = 1,
};

struct Fields {
    long head;
    int low : 3;
    int high : 5;
    signed char narrow : 3;
    long wide : 12;
    enum Sign sign : 2;
    unsigned plain : 4;
};

struct Widened {
    long head;
    int full : 32;
    signed char byte : 8;
    short half : 5;
};

union Overlay {
    int value : 3;
    unsigned bits : 4;
};

int read_low(struct Fields *fields)
{
    return fields->low;
}

int read_high(struct Fields *fields)
{
    return fields->high;
}

int read_narrow(struct Fields *fields)
{
    return fields->narrow;
}

long read_wide(struct Fields *fields)
{
    return fields->wide;
}

enum Sign read_sign(struct Fields *fields)
{
    return fields->sign;
}

unsigned read_plain(struct Fields *fields)
{
    return fields->plain;
}

int assign_low(struct Fields *fields, int value)
{
    return fields->low = value;
}

long assign_wide(struct Fields *fields, long value)
{
    return fields->wide = value;
}

int compound_high(struct Fields *fields)
{
    return fields->high += 3;
}

int post_increment_low(struct Fields *fields)
{
    return fields->low++;
}

int read_overlay(union Overlay *overlay)
{
    return overlay->value;
}

int assign_overlay(union Overlay *overlay, int value)
{
    return overlay->value = value;
}

int assign_full(struct Widened *widened, int value)
{
    return widened->full = value;
}

int assign_byte(struct Widened *widened, int value)
{
    return widened->byte = value;
}

int assign_half(struct Widened *widened, short value)
{
    return widened->half = value;
}
