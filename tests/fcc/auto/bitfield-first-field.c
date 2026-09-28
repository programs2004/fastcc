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

struct Leading {
    int low : 3;
    unsigned high : 5;
    bool flag : 1;
    long tail;
};

struct Plain {
    int first;
    int second;
};

struct Leading global;

int read_low(struct Leading *leading)
{
    return leading->low;
}

unsigned read_high(struct Leading *leading)
{
    return leading->high;
}

bool read_flag(struct Leading *leading)
{
    return leading->flag;
}

int assign_low(struct Leading *leading, int value)
{
    return leading->low = value;
}

void update_high(struct Leading *leading)
{
    leading->high += 2;
    leading->flag = true;
}

int read_global(void)
{
    return global.low;
}

int read_local(void)
{
    struct Leading local = {};
    local.low = -1;
    return local.low + local.high;
}

int read_plain(struct Plain *plain)
{
    return plain->first;
}
