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

struct IntegerInteger {
    long a;
    long b;
};

struct IntegerInteger make_integer_integer(long a, long b)
{
    return (struct IntegerInteger){a, b};
}

long call_integer_integer(long a, long b)
{
    struct IntegerInteger value = make_integer_integer(a, b);
    return value.a + value.b;
}

struct SseSse {
    double a;
    double b;
};

struct SseSse make_sse_sse(double a, double b)
{
    return (struct SseSse){a, b};
}

double call_sse_sse(double a, double b)
{
    struct SseSse value = make_sse_sse(a, b);
    return value.a + value.b;
}

struct IntegerSse {
    long a;
    double b;
};

struct IntegerSse make_integer_sse(long a, double b)
{
    return (struct IntegerSse){a, b};
}

double call_integer_sse(long a, double b)
{
    struct IntegerSse value = make_integer_sse(a, b);
    return value.a + value.b;
}

struct SseInteger {
    double a;
    long b;
};

struct SseInteger make_sse_integer(double a, long b)
{
    return (struct SseInteger){a, b};
}

double call_sse_integer(double a, long b)
{
    struct SseInteger value = make_sse_integer(a, b);
    return value.a + value.b;
}

struct FourFloats {
    float a;
    float b;
    float c;
    float d;
};

struct FourFloats make_four_floats(float a, float b, float c, float d)
{
    return (struct FourFloats){a, b, c, d};
}

float call_four_floats(float a, float b, float c, float d)
{
    struct FourFloats value = make_four_floats(a, b, c, d);
    return value.a + value.b + value.c + value.d;
}
