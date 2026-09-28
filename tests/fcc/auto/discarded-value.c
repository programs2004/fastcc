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

struct Record {
    long scalar;
    int array[2];
    struct {
        long a, b, c;
    } large;
};

extern long global;
extern struct Record make(void);
extern void function(void);

void discard_scalar(long value, const long constant, volatile long qualified)
{
    value;
    constant;
    qualified;
    global;
}

void discard_member(struct Record record, struct Record *pointer)
{
    record.scalar;
    pointer->scalar;
    make().scalar;
}

void discard_aggregate(struct Record record)
{
    record;
    record.large;
    make().large;
}

void discard_decay(struct Record record, void *pointer, const void *constant)
{
    record.array;
    function;
    *pointer;
    *constant;
}

void discard_for_increment(long value)
{
    for (long i = 0; i < 4; value) {
        i++;
    }
}

long discard_comma(long value, long other)
{
    return (value, other);
}

void discard_void_cast(long value, struct Record record)
{
    (void)value;
    (void)record.scalar;
    (void)record;
}
