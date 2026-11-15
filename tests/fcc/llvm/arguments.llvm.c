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

_Bool argument_bool(_Bool value)
{
    return value;
}

_Bool argument_bool_call(_Bool value)
{
    return argument_bool(value);
}

struct argument_float_int {
    float f;
    int i;
};

struct argument_float_int argument_struct_float_int(struct argument_float_int value)
{
    return value;
}

struct argument_nested_float2 {
    float values[2];
};

struct argument_nested_float2 argument_struct_nested_float2(float a, float b)
{
    return (struct argument_nested_float2){{a, b}};
}

union argument_float2 {
    struct {
        float a;
        float b;
    } pair;
    float array[2];
};

union argument_float2 argument_union_float2(float a, float b)
{
    union argument_float2 value;
    value.array[0] = a;
    value.array[1] = b;
    return value;
}

struct argument_float_int_float_int {
    float a;
    int tag;
    float b;
    int tail;
};

struct argument_float_int_float_int argument_struct_float_int_float_int(
    struct argument_float_int_float_int value)
{
    return value;
}

struct argument_double_float {
    double d;
    float f;
};

struct argument_double_float argument_struct_double_float(double d, float f)
{
    return (struct argument_double_float){d, f};
}

struct argument_double_int {
    double d;
    int i;
};

struct argument_double_int argument_struct_double_int(double d, int i)
{
    return (struct argument_double_int){d, i};
}

struct argument_double2 {
    double a;
    double b;
};

struct argument_double2 argument_struct_double2(struct argument_double2 value)
{
    return value;
}

struct argument_double4 {
    double values[4];
};

struct argument_double4 argument_struct_double4(double a, double b, double c, double d)
{
    return (struct argument_double4){{a, b, c, d}};
}

struct argument_double5 {
    double values[5];
};

struct argument_double5 argument_struct_double5(struct argument_double5 value)
{
    return value;
}

struct argument_long_double {
    long double value;
};

struct argument_long_double argument_struct_long_double(long double value)
{
    return (struct argument_long_double){value};
}

struct argument_long2 {
    long a;
    long b;
};

struct argument_long2 argument_struct_long2(struct argument_long2 value)
{
    return value;
}

struct argument_long4 {
    long a;
    long b;
    long c;
    long d;
};

struct argument_long4 argument_struct_long4_value(struct argument_long4 value)
{
    return value;
}

struct argument_long4 argument_struct_long4_scalars(long a, long b, long c, long d)
{
    return (struct argument_long4){a, b, c, d};
}

struct argument_pointer2 {
    void *a;
    void *b;
};

struct argument_pointer2 argument_struct_pointer2_value(struct argument_pointer2 value)
{
    return value;
}

struct argument_pointer2 argument_struct_pointer2_scalars(void *a, void *b)
{
    return (struct argument_pointer2){a, b};
}

struct argument_leading_pad {
    unsigned long : 64;
    long value;
};

struct argument_leading_pad argument_struct_leading_pad(struct argument_leading_pad value)
{
    return value;
}
