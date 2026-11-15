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

struct pair {
    long a;
    long b;
};

struct mixed {
    long i;
    double d;
};

struct pair_double {
    double a;
    double b;
};

struct large {
    long a;
    long b;
    long c;
};

long gp5(long a, long b, long c, long d, long e, struct pair value, long tail)
{
    return a + b + c + d + e + value.a + value.b + tail;
}

long gp7(long a, long b, long c, long d, long e, long f, long g, struct pair value, long tail)
{
    return a + b + c + d + e + f + g + value.a + value.b + tail;
}

double fp7(double a, double b, double c, double d, double e, double f, double g, struct pair_double value,
           double tail)
{
    return a + b + c + d + e + f + g + value.a + value.b + tail;
}

double mixed_gp6(long a, long b, long c, long d, long e, long f, struct mixed value, double tail)
{
    return a + b + c + d + e + f + value.i + value.d + tail;
}

long mixed_fp8(long a, long b, long c, long d, long e,
               double f0, double f1, double f2, double f3, double f4, double f5, double f6, double f7,
               struct mixed value, long tail)
{
    return a + b + c + d + e + (long)(f0 + f1 + f2 + f3 + f4 + f5 + f6 + f7) +
           value.i + (long)value.d + tail;
}

struct large sret_gp4(long a, long b, long c, long d, struct pair value, long tail)
{
    return (struct large){a + b, c + d, value.a + value.b + tail};
}
