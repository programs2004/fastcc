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

struct Large {
    long a, b, c;
};

struct Small {
    long a, b;
};

struct Outer {
    struct Large large;
    struct Small small;
    long scalar;
    int array[4];
    struct {
        struct Large inner;
    } nested;
};

extern struct Outer make(struct Outer value);
extern long take_large(struct Large value);
extern long take_small(struct Small value);

long call_large_member(struct Outer value)
{
    return take_large(make(value).large);
}

long call_small_member(struct Outer value)
{
    return take_small(make(value).small);
}

long call_nested_member(struct Outer value)
{
    return take_large(make(value).nested.inner);
}

long call_paren_member(struct Outer value)
{
    return take_large((make(value).large));
}

long call_conditional_member(struct Outer value, int cond)
{
    return take_large((cond ? value : value).large);
}

long call_assign_member(struct Outer value)
{
    return take_large((value = value).large);
}

long call_comma_member(struct Outer value)
{
    return take_large((0, value).large);
}

struct Large return_member(struct Outer value)
{
    return make(value).large;
}

long scalar_member(struct Outer value)
{
    return make(value).scalar;
}

int array_member(struct Outer value)
{
    return make(value).array[2];
}

long init_member(struct Outer value)
{
    struct Large large = make(value).large;
    large = make(value).large;
    return large.a;
}

void ignored_member(struct Outer value)
{
    make(value).scalar;
    make(value).large;
}
