// RUN: %cc -fllvm -std=gnu23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.fcc.ll %s
// RUN: clang -std=gnu23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.clang.ll %s
// RUN: llvm-diff %t.aarch64-linux.fcc.ll %t.aarch64-linux.clang.ll
// RUN: %cc -fllvm -std=gnu23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.fcc.ll %s
// RUN: clang -std=gnu23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.clang.ll %s
// RUN: llvm-diff %t.aarch64-darwin.fcc.ll %t.aarch64-darwin.clang.ll
// RUN: %cc -fllvm -std=gnu23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.fcc.ll %s
// RUN: clang -std=gnu23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.clang.ll %s
// RUN: llvm-diff %t.x86_64-linux.fcc.ll %t.x86_64-linux.clang.ll
// RUN: %cc -fllvm -std=gnu23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.fcc.ll %s
// RUN: clang -std=gnu23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.clang.ll %s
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

struct Empty {};

void use_storage(void *storage);

struct Empty make_empty(void)
{
    return (struct Empty){};
}

struct Empty make_empty_nrvo(void)
{
    struct Empty value;
    use_storage(&value);
    return value;
}

struct Empty forward_empty(void)
{
    return make_empty();
}

struct Small {
    int a;
    int b;
};

struct Large {
    long a[8];
};

struct Small make_small(void);

struct Large make_large(void);

struct Small make_small_nrvo(int c)
{
    struct Small value = {c, c};
    use_storage(&value);
    if (c)
        return value;
    return value;
}

struct Large make_large_nrvo(int c)
{
    struct Large value = {};
    use_storage(&value);
    if (c)
        return value;
    return value;
}

struct Small make_small_scoped(int c)
{
    if (c) {
        struct Small first = {c, 1};
        use_storage(&first);
        return first;
    }

    struct Small second = {c, 2};
    use_storage(&second);
    return second;
}

struct Large make_large_unreachable(void)
{
    struct Large value = {};
    use_storage(&value);
    for (;;) {
    }
    return value;
}

struct Small make_small_unreachable(void)
{
    struct Small value = {};
    use_storage(&value);
    for (;;) {
    }
    return value;
}

struct Small select_small(int c, struct Small *other)
{
    return c ? make_small() : *other;
}

struct Large select_large(int c, struct Large *other)
{
    return c ? make_large() : *other;
}

struct Large copy_large(int c)
{
    struct Large first = {}, second = {};
    use_storage(&first);
    use_storage(&second);
    if (c)
        return first;
    return second;
}

int main(void)
{
    struct Small value = make_small();
    if (value.a)
        return value.b;
}
