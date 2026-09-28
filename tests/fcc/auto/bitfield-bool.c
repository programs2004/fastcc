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

struct Flags {
    long head;
    bool first : 1;
    bool second : 1;
    int number : 9;
    bool wide : 1;
};

union Overlay {
    bool flag : 1;
    unsigned char raw;
};

bool read_first(struct Flags *flags)
{
    return flags->first;
}

bool read_second(struct Flags *flags)
{
    return flags->second;
}

bool read_wide(struct Flags *flags)
{
    return flags->wide;
}

int branch_second(struct Flags *flags)
{
    if (flags->second)
        return 1;

    return 0;
}

void write_first(struct Flags *flags, bool value)
{
    flags->first = value;
}

bool assign_second(struct Flags *flags, bool value)
{
    return flags->second = value;
}

int assign_wide(struct Flags *flags, int value)
{
    return flags->wide = value;
}

bool compound_second(struct Flags *flags)
{
    return flags->second |= 1;
}

bool read_overlay(union Overlay *overlay)
{
    return overlay->flag;
}

bool assign_overlay(union Overlay *overlay, bool value)
{
    return overlay->flag = value;
}
