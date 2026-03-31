// RUN: %cc -fno-llvm %s -o %t && %t | FileCheck %s

#include <stdarg.h>
#include <stdio.h>

struct small {
    int a;
    int b;
};

struct medium {
    long a;
    long b;
};

struct large {
    long a;
    long b;
    long c;
    long d;
};

void variadic_primitive(...)
{
    va_list ap;
    va_start(ap);

    // CHECK: -1
    printf("%d\n", va_arg(ap, int));

    // CHECK: 2
    printf("%u\n", va_arg(ap, unsigned int));

    // CHECK: -3
    printf("%ld\n", va_arg(ap, long));

    // CHECK: 4
    printf("%lu\n", va_arg(ap, unsigned long));

    // CHECK: -5
    printf("%lld\n", va_arg(ap, long long));

    // CHECK: 6
    printf("%llu\n", va_arg(ap, unsigned long long));
    va_end(ap);
}

void variadic_small_struct(...)
{
    va_list ap;
    va_start(ap);

    auto x = va_arg(ap, struct small);

    // CHECK: 1
    printf("%d\n", x.a);

    // CHECK: 2
    printf("%d\n", x.b);
    va_end(ap);
}

void variadic_medium_struct(...)
{
    va_list ap;
    va_start(ap);

    auto x = va_arg(ap, struct medium);

    // CHECK: 1
    printf("%ld\n", x.a);

    // CHECK: 2
    printf("%ld\n", x.b);
    va_end(ap);
}

void variadic_large_struct(...)
{
    va_list ap;
    va_start(ap);

    auto x = va_arg(ap, struct large);

    // CHECK: 1
    printf("%ld\n", x.a);

    // CHECK: 2
    printf("%ld\n", x.b);

    // CHECK: 3
    printf("%ld\n", x.c);

    // CHECK: 4
    printf("%ld\n", x.d);
    va_end(ap);
}

int main(void)
{
    struct small a = {.a = 1, .b = 2};
    struct medium m = {.a = 1, .b = 2};
    struct large b = {.a = 1, .b = 2, .c = 3, .d = 4};

    variadic_primitive(-1, 2, -3L, 4UL, -5LL, 6ULL);
    variadic_small_struct(a);
    variadic_medium_struct(m);
    variadic_large_struct(b);
}
