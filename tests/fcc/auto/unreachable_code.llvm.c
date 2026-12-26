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

struct Small {
    int a;
    int b;
};

struct Large {
    long a[8];
};

struct Small make_small(void);

struct Large make_large(void);

int live(void)
{
    struct Small small = make_small();
    struct Large large = make_large();
    return small.a + large.a[0];
}

int call_after_return(int c)
{
    return c;
    make_small();
    make_large();
}

int declaration_after_return(int c)
{
    return c;
    struct Small small = make_small();
    struct Large large = make_large();
}

int switch_after_return(int c)
{
    return c;
    switch (c) {
    case 1:
        c = 2;
        break;
    default:
        c = 3;
    }
}

int declaration_after_break(int c)
{
    while (c) {
        break;
        struct Small small = make_small();
        c = small.a;
    }

    return c;
}

int overflow_after_return(int c, int *p)
{
    return c;
    c = __builtin_add_overflow(c, c, p);
}

int compare_and_swap_after_return(int c, int *p)
{
    return c;
    c = __sync_val_compare_and_swap(p, c, 1);
    c = __sync_bool_compare_and_swap(p, c, 1);
}

double math_after_return(double value, double *p, int *exp)
{
    return value;
    value = __builtin_frexp(value, exp);
    value = __builtin_modf(value, p);
    __builtin_sincos(value, p, p);
}

int loop_after_continue(int c)
{
    for (int i = 0; i < c; i++) {
        continue;
        while (c) {
            c--;
        }
    }

    return c;
}
[[noreturn]] void stop(void);

double multiply_add_after_noreturn(double a, double b, double c)
{
    return a * b + (stop(), c);
}

int conditional_after_noreturn(int c, int a, int b)
{
    return (stop(), c) ? a : b;
}

int conditional_operand_after_noreturn(int c, int a, int b)
{
    return ((stop(), c) ? a : b) & 1;
}

int conditional_operand_after_return(int c, int a, int b)
{
    return c;
    c = (c ? a : b) & 1;
    c += c ? a : 3;
}

int noreturn_conditional_arms(int c, int a, int b)
{
    return (c ? (stop(), a) : (stop(), b)) & 1;
}

int increment_after_noreturn(int *p)
{
    return ++*(stop(), p);
}

int atomic_compound_after_noreturn(_Atomic int *p, int c)
{
    return *p += (stop(), c);
}

int atomic_increment_after_noreturn(_Atomic float *p)
{
    return (*(stop(), p))++;
}

int overflow_after_noreturn(int a, int b, int *p)
{
    return __builtin_mul_overflow(a, (stop(), b), p);
}

double modf_after_noreturn(double value, double *p)
{
    return __builtin_modf((stop(), value), p);
}

int exchange_after_noreturn(int *p, int *expected, int c)
{
    return __atomic_compare_exchange_n(p, expected, (stop(), c), 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

int initializer_after_noreturn(int c)
{
    struct Large large = { { (stop(), c), 1, 2 } };
    return large.a[1];
}

int member_after_noreturn(struct Small *p)
{
    return ({ stop(); p; })->b;
}
