// RUN: %cc -std=gnu23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.fcc.ll %s
// RUN: clang -std=gnu23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.clang.ll %s
// RUN: llvm-diff %t.aarch64-linux.fcc.ll %t.aarch64-linux.clang.ll
// RUN: %cc -std=gnu23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.fcc.ll %s
// RUN: clang -std=gnu23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.clang.ll %s
// RUN: llvm-diff %t.aarch64-darwin.fcc.ll %t.aarch64-darwin.clang.ll
// RUN: %cc -std=gnu23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.fcc.ll %s
// RUN: clang -std=gnu23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.clang.ll %s
// RUN: llvm-diff %t.x86_64-linux.fcc.ll %t.x86_64-linux.clang.ll
// RUN: %cc -std=gnu23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.fcc.ll %s
// RUN: clang -std=gnu23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.clang.ll %s
// RUN: llvm-diff %t.x86_64-darwin.fcc.ll %t.x86_64-darwin.clang.ll

static_assert(sizeof(_Float16) == 2);
static_assert(_Alignof(_Float16) == 2);
static_assert(1.0f16 + 1.0F16 == 2.0f16);
static_assert(1.0f16 / 2.0f16 == 0.5f16);
static_assert(1.5f16 - 0.5f16 == 1.0f16);
static_assert((_Float16)0x1.8p-15 == 0x1.8p-15f16);
static_assert((_Float16)0x1.8p-15q == 0x1.8p-15f16);

_Float16 add(_Float16 a, _Float16 b)
{
    return a + b;
}

_Float16 subtract(_Float16 a, _Float16 b)
{
    return a - b;
}

_Float16 multiply(_Float16 a, _Float16 b)
{
    return a * b;
}

_Float16 divide(_Float16 a, _Float16 b)
{
    return a / b;
}

_Float16 negate(_Float16 value)
{
    return -value;
}

_Float16 positive(_Float16 value)
{
    return +value;
}

_Float16 multiply_add(_Float16 a, _Float16 b, _Float16 c)
{
    return a * b + c;
}

_Float16 increment(_Float16 *value)
{
    return ++*value;
}

_Float16 add_assign(_Float16 *value, _Float16 rhs)
{
    return *value += rhs;
}

int compare(_Float16 a, _Float16 b)
{
    return a < b;
}

float extend(_Float16 value)
{
    return value;
}

_Float16 truncate(float value)
{
    return value;
}

_Float16 from_int(int value)
{
    return value;
}

int to_int(_Float16 value)
{
    return value;
}
