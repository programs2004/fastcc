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

#include <stdarg.h>

struct vararg_empty {};

struct vararg_float2 {
    float a;
    float b;
};

struct vararg_float3 {
    float a;
    float b;
    float c;
};

struct vararg_float4 {
    float a;
    float b;
    float c;
    float d;
};

struct vararg_float_int {
    float f;
    int i;
};

struct vararg_float_int_float_int {
    float a;
    int tag;
    float b;
    int tail;
};

struct vararg_nested_float2 {
    float values[2];
};

union vararg_float2_union {
    struct {
        float a;
        float b;
    } pair;
    float array[2];
};

struct vararg_double_float {
    double d;
    float f;
};

struct vararg_double_int {
    double d;
    int i;
};

struct vararg_double2 {
    double a;
    double b;
};

struct vararg_double5 {
    double a;
    double b;
    double c;
    double d;
    double e;
};

struct vararg_long2 {
    long a;
    long b;
};

struct vararg_long3 {
    long a;
    long b;
    long c;
};

struct vararg_long4 {
    long a;
    long b;
    long c;
    long d;
};

struct vararg_leading_pad {
    unsigned long : 64;
    long value;
};

struct vararg_x87 {
    long double value;
};

struct vararg_pointer2 {
    void *a;
    void *b;
};

union vararg_long_double {
    long i;
    double d;
};

#define VA_ARG_FN(type, name)           \
    type name(va_list *ap)              \
    {                                   \
        type value = va_arg(*ap, type); \
        return value;                   \
    }

VA_ARG_FN(int, vararg_int)
VA_ARG_FN(long, vararg_long)
VA_ARG_FN(double, vararg_double)
VA_ARG_FN(long double, vararg_long_double)
VA_ARG_FN(__int128, vararg_int128)
VA_ARG_FN(void *, vararg_pointer)

VA_ARG_FN(struct vararg_float2, vararg_struct_float2)
VA_ARG_FN(struct vararg_float3, vararg_struct_float3)
VA_ARG_FN(struct vararg_float4, vararg_struct_float4)
VA_ARG_FN(struct vararg_float_int, vararg_struct_float_int)
VA_ARG_FN(struct vararg_float_int_float_int, vararg_struct_float_int_float_int)
VA_ARG_FN(struct vararg_nested_float2, vararg_struct_nested_float2)
VA_ARG_FN(union vararg_float2_union, vararg_union_float2)

VA_ARG_FN(struct vararg_double_float, vararg_struct_double_float)
VA_ARG_FN(struct vararg_double_int, vararg_struct_double_int)
VA_ARG_FN(struct vararg_double2, vararg_struct_double2)
VA_ARG_FN(struct vararg_double5, vararg_struct_double5)

VA_ARG_FN(struct vararg_long2, vararg_struct_long2)
VA_ARG_FN(struct vararg_long3, vararg_struct_long3)
VA_ARG_FN(struct vararg_long4, vararg_struct_long4)
VA_ARG_FN(struct vararg_leading_pad, vararg_struct_leading_pad)
VA_ARG_FN(struct vararg_x87, vararg_struct_x87)

VA_ARG_FN(struct vararg_pointer2, vararg_struct_pointer2)

long vararg_union_long_double(va_list *ap)
{
    union vararg_long_double value = va_arg(*ap, union vararg_long_double);
    return value.i;
}

void vararg_struct_empty(int unused, ...)
{
    va_list ap;
    va_arg(ap, struct vararg_empty);
}
