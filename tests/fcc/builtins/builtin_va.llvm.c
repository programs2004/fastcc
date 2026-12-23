// RUN: %cc -fllvm -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.fcc.ll %s
// RUN: clang -w -std=c23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.clang.ll %s
// RUN: llvm-diff %t.aarch64-linux.fcc.ll %t.aarch64-linux.clang.ll
// RUN: %cc -fllvm -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.fcc.ll %s
// RUN: clang -w -std=c23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.clang.ll %s
// RUN: llvm-diff %t.aarch64-darwin.fcc.ll %t.aarch64-darwin.clang.ll
// RUN: %cc -fllvm -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.fcc.ll %s
// RUN: clang -w -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.clang.ll %s
// RUN: llvm-diff %t.x86_64-linux.fcc.ll %t.x86_64-linux.clang.ll
// RUN: %cc -fllvm -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.fcc.ll %s
// RUN: clang -w -std=c23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.clang.ll %s
// RUN: llvm-diff %t.x86_64-darwin.fcc.ll %t.x86_64-darwin.clang.ll

int va_arg_builtin(int count, ...)
{
    __builtin_va_list ap;
    __builtin_c23_va_start(ap);
    int value = __builtin_va_arg(ap, int);
    __builtin_va_end(ap);
    return count + value;
}

int va_copy_builtin(int count, ...)
{
    __builtin_va_list ap;
    __builtin_va_list copy;
    __builtin_c23_va_start(ap);
    __builtin_va_copy(copy, ap);
    int value = __builtin_va_arg(copy, int);
    __builtin_va_end(copy);
    __builtin_va_end(ap);
    return count + value;
}

int va_start_builtin(int count, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, count);
    int value = __builtin_va_arg(ap, int);
    __builtin_va_end(ap);
    return count + value;
}

int va_start_zero(int count, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, 0);
    int value = __builtin_va_arg(ap, int);
    __builtin_va_end(ap);
    return count + value;
}

int stdarg_start_builtin(int count, ...)
{
    __builtin_va_list ap;
    __builtin_stdarg_start(ap, count);
    int value = __builtin_va_arg(ap, int);
    __builtin_va_end(ap);
    return count + value;
}

int c23_va_start_named(int count, ...)
{
    __builtin_va_list ap;
    __builtin_c23_va_start(ap, count);
    int value = __builtin_va_arg(ap, int);
    __builtin_va_end(ap);
    return count + value;
}

struct floats {
    float x, y, z;
};

struct longs {
    long values[4];
};

int va_arg_parameter(__builtin_va_list ap)
{
    return __builtin_va_arg(ap, int);
}

struct floats va_arg_parameter_floats(__builtin_va_list ap)
{
    return __builtin_va_arg(ap, struct floats);
}

struct longs va_arg_parameter_longs(__builtin_va_list ap)
{
    return __builtin_va_arg(ap, struct longs);
}

double va_copy_parameter(__builtin_va_list ap)
{
    __builtin_va_list copy;
    __builtin_va_copy(copy, ap);
    double value = __builtin_va_arg(copy, double);
    __builtin_va_end(copy);
    __builtin_va_end(ap);
    return value;
}

long va_arg_pointer(__builtin_va_list *ap)
{
    return __builtin_va_arg(*ap, long);
}
