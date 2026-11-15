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

#include <stdarg.h>

typedef int int1 __attribute__((vector_size(4)));
typedef int int3 __attribute__((vector_size(12)));
typedef int int4 __attribute__((vector_size(16)));
typedef int int8 __attribute__((vector_size(32)));
typedef unsigned uint4 __attribute__((vector_size(16)));
typedef char char4 __attribute__((vector_size(4)));
typedef short short8 __attribute__((vector_size(16)));
typedef float float4 __attribute__((vector_size(16)));
typedef double double2 __attribute__((vector_size(16)));
typedef _Float16 half4 __attribute__((vector_size(8)));
typedef _BitInt(2) bitint2x4 __attribute__((vector_size(4)));
typedef long double longdouble2 __attribute__((vector_size(2 * sizeof(long double))));

struct S {
    int x;
    float4 v;
    int3 w;
    char4 c;
};

struct S global_struct = {1, {1, 2, 3, 4}, {5, 6, 7}, {1, 2}};
float4 global_array[2] = {{1}, {2, 3}};
int3 global_int3 = {1, 2, 3};
int4 global_partial = {1, 2};

int4 add(int4 a, int4 b) { return a + b; }

int4 arithmetic(int4 a, int4 b) { return (a * b - a / b) % b; }

uint4 unsigned_arithmetic(uint4 a, uint4 b) { return a / b + a % b; }

int4 bitwise(int4 a, int4 b) { return (a & b) | (a ^ ~b); }

void compare_signed(int4 a, int4 b, int4 *out)
{
    out[0] = a == b;
    out[1] = a != b;
    out[2] = a < b;
    out[3] = a <= b;
    out[4] = a > b;
    out[5] = a >= b;
}

void compare_unsigned(uint4 a, uint4 b, int4 *out)
{
    out[0] = a == b;
    out[1] = a != b;
    out[2] = a < b;
    out[3] = a <= b;
    out[4] = a > b;
    out[5] = a >= b;
}

void compare_float(float4 a, float4 b, int4 *out)
{
    out[0] = a == b;
    out[1] = a != b;
    out[2] = a < b;
    out[3] = a <= b;
    out[4] = a > b;
    out[5] = a >= b;
}

int4 compare_bitwise(int4 a, int4 b, int4 c, int4 d) { return (a < b) & (c < d); }

short8 compare_narrow(short8 a, short8 b) { return a < b; }

int3 compare_vec3(int3 a, int3 b) { return a != b; }

int4 negate(int4 a) { return -a; }

float4 floating(float4 a, float4 b) { return -a * b + a / b - b; }

float4 fused(float4 a, float4 b, float4 c) { return a * b + c; }

int4 splat(int4 a, int i) { return a * i + 1 - i; }

double2 splat_double(double d, int i) { return d + (double2){1.0, 2.0} * i; }

int4 shift(int4 a, uint4 b, int i) { return (a << 3) + (a >> i) + (b >> 2) + (i << a); }

char4 shift_narrow(char4 c, int i) { return c << i; }

int get(int4 a, int i) { return a[i]; }

void set(int4 *a, int i) { (*a)[i] = 3; }

void update(int4 a, long i) { a[i] += 3; }

int get3(int3 a, int i) { return a[i]; }

int3 set3(int3 a, int i)
{
    a[i] = 42;
    return a;
}

int4 cast(float4 a) { return (int4)a; }

float4 lax(int4 a, float4 f) { return a + f; }

int scalar(int1 a) { return a; }

float scalar_float(int1 a) { return a; }

int4 init(int x) { return (int4){x, x + 1} + (int4){1, 2, 3, 4}; }

int4 init_vector(float4 x)
{
    int4 v = {x};
    return v;
}

int4 ternary(int c, int4 a, int4 b) { return c ? a : b; }

float4 ternary_constant(int c) { return c ? (float4){1, 2, 3, 4} : (float4){4, 3, 2, 1}; }

int3 vec3(int3 a) { return a + 1; }

int3 vec3_return(int c, int3 a)
{
    if (c)
        return a;
    return a * 2;
}

int8 wide(int8 a, int8 b) { return a * b - a; }

half4 half(half4 a, half4 b) { return a + b; }

bitint2x4 bitint(bitint2x4 a) { return a + a; }

longdouble2 long_double(longdouble2 a, longdouble2 b) { return a * b; }

float4 field(struct S *s) { return s->v * 2; }

void set_field(struct S *s, int i)
{
    s->v[i] = 1;
    s->w[1] += 2;
    s->c[i]++;
}

int3 field3(struct S s) { return s.w; }

float subscript(float4 *p, long i) { return p[i][i]; }

float4 array(int i) { return global_array[i] + global_array[1 - i]; }

int4 constants(void) { return -(int4){1, 2, 3, 4} + ~(int4){1}; }

int4 statics(void)
{
    static int4 s = {1, 2, 3, 4};
    const int4 c = {4, 3, 2, 1};
    s += c;
    return s + c;
}

float va(int n, ...)
{
    va_list ap;
    va_start(ap, n);
    float4 v = va_arg(ap, float4);
    va_end(ap);
    return v[0];
}

int3 va_vec3(int n, ...)
{
    va_list ap;
    va_start(ap, n);
    int3 v = va_arg(ap, int3);
    va_end(ap);
    return v;
}

int3 extern_int3(int3);

int3 call_int3(int3 a) { return extern_int3(a); }

int8 extern_int8(int8);

int8 call_int8(int8 a) { return extern_int8(a); }
