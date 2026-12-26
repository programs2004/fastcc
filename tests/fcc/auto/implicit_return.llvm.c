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

void work(void);
[[noreturn]] void stop(void);

void empty(void)
{
}

void explicit_only(void)
{
    return;
}

void implicit_empty_block(int c)
{
    if (c)
        return;
}

void explicit_empty_block(int c)
{
    if (c)
        return;

    return;
}

void implicit_after_call(int c)
{
    if (c)
        return;

    work();
}

void explicit_after_call(int c)
{
    if (c)
        return;

    work();
    return;
}

void implicit_only_exit(int c)
{
    if (c)
        work();
}

void explicit_only_exit(int c)
{
    if (c)
        work();

    return;
}

void implicit_after_loop(int c)
{
    while (c--) {
        if (c == 3)
            return;

        if (c == 5)
            return;
    }
}

void never(void)
{
    stop();
}

void endless(void)
{
    for (;;)
        work();
}

void endless_with_return(int c)
{
    for (;;) {
        if (c)
            return;
    }
}

int missing_value(int c)
{
    if (c)
        return 1;
}

struct pair {
    long a, b, c;
};

struct pair missing_aggregate(int c)
{
    if (c)
        return (struct pair){1, 2, 3};
}
