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

struct Large {
    long values[3];
};

struct Holder {
    int tag;
    struct Large value;
};

struct Large global_large;

long consume(struct Large value)
{
    value.values[0] += value.values[1];
    return value.values[0] + value.values[2];
}

long pass_local(long a, long b, long c)
{
    struct Large value = {{a, b, c}};
    return consume(value);
}

long pass_member(struct Holder *holder)
{
    return consume(holder->value);
}

long pass_global(void)
{
    return consume(global_large);
}

long pass_conditional(int cond, struct Large *lhs, struct Large *rhs)
{
    return consume(cond ? *lhs : *rhs);
}

struct Large make_large(long a, long b, long c)
{
    return (struct Large){{a, b, c}};
}

long pass_call(long a, long b, long c)
{
    return consume(make_large(a, b, c));
}

long pass_comma(struct Large *value)
{
    return consume((0, *value));
}

int consume_variadic(int tag, ...)
{
    return tag;
}

int pass_variadic(struct Large *value)
{
    return consume_variadic(0, *value);
}

long preserve_source(void)
{
    struct Large value = {{1, 2, 3}};
    consume(value);
    return value.values[0];
}
