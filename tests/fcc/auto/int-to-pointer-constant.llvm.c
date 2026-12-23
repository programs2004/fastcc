// RUN: %cc -fllvm -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.clang.ll %s
// RUN: llvm-diff %t.aarch64-linux.fcc.ll %t.aarch64-linux.clang.ll

int *int_minus_one(void)
{
    return (int *)(-1);
}

int *int_one(void)
{
    return (int *)1;
}

int *unsigned_one(void)
{
    return (int *)(unsigned)1;
}

int *int_value(int value)
{
    return (int *)value;
}

int *unsigned_value(unsigned value)
{
    return (int *)value;
}

typedef int (*function)(int);

function function_value(long value)
{
    return (function)value;
}

int call_function_value(long value)
{
    return ((function)value)(1);
}

function function_select(int cond, long value, function other)
{
    return cond ? (function)value : other;
}
