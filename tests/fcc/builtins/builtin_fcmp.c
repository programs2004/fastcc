// RUN: %cc -std=c23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.clang.ll %s
// RUN: llvm-diff %t.aarch64-linux.fcc.ll %t.aarch64-linux.clang.ll
// RUN: %cc -std=c23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.clang.ll %s
// RUN: llvm-diff %t.aarch64-darwin.fcc.ll %t.aarch64-darwin.clang.ll
// RUN: %cc -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.clang.ll %s
// RUN: llvm-diff %t.x86_64-linux.fcc.ll %t.x86_64-linux.clang.ll
// RUN: %cc -std=c23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.clang.ll %s
// RUN: llvm-diff %t.x86_64-darwin.fcc.ll %t.x86_64-darwin.clang.ll

static_assert(__builtin_isgreater(2.0, 1.0));
static_assert(__builtin_isgreaterequal(2.0, 2.0));
static_assert(__builtin_isless(1.0, 2.0));
static_assert(__builtin_islessequal(2.0, 2.0));
static_assert(__builtin_islessgreater(1.0, 2.0));
static_assert(__builtin_isunordered(__builtin_nan(""), 1.0));
static_assert(__builtin_isunordered(1, __builtin_nan("")));

static_assert(__builtin_isgreater(2.0f, 1.0f));
static_assert(__builtin_isgreaterequal(2.0L, 2.0L));
static_assert(__builtin_isless(1.0f16, 2.0f16));
static_assert(__builtin_isunordered(__builtin_nanf16(""), 1.0f16));
static_assert(__builtin_islessequal(2, 2.0));
static_assert(__builtin_islessgreater(1, 2.0f));

static_assert(!__builtin_isgreater(1.0, 1.0));
static_assert(__builtin_isgreaterequal(1.0, 1.0));
static_assert(!__builtin_isless(1.0, 1.0));
static_assert(__builtin_islessequal(1.0, 1.0));
static_assert(!__builtin_islessgreater(1.0, 1.0));

static_assert(!__builtin_isgreater(__builtin_nan(""), 1.0));
static_assert(!__builtin_isgreaterequal(__builtin_nan(""), 1.0));
static_assert(!__builtin_isless(__builtin_nan(""), 1.0));
static_assert(!__builtin_islessequal(__builtin_nan(""), 1.0));
static_assert(!__builtin_islessgreater(__builtin_nan(""), 1.0));
static_assert(!__builtin_isunordered(1.0, 2.0));
static_assert(!__builtin_isunordered(1.0, 1.0));

int isgreater_value(double lhs, double rhs)
{
    return __builtin_isgreater(lhs, rhs);
}

int isgreaterequal_value(double lhs, double rhs)
{
    return __builtin_isgreaterequal(lhs, rhs);
}

int isless_value(double lhs, double rhs)
{
    return __builtin_isless(lhs, rhs);
}

int islessequal_value(double lhs, double rhs)
{
    return __builtin_islessequal(lhs, rhs);
}

int islessgreater_value(double lhs, double rhs)
{
    return __builtin_islessgreater(lhs, rhs);
}

int isunordered_value(double lhs, double rhs)
{
    return __builtin_isunordered(lhs, rhs);
}

int isgreater_mixed(int lhs, float rhs)
{
    return __builtin_isgreater(lhs, rhs);
}

int less_subnormal(void)
{
    return 0x1p-1074 < 1.0;
}

int equal_subnormal(void)
{
    return 0x1p-1074 == 0.0;
}

_Bool bool_subnormal(void)
{
    return 0x1p-1074;
}

int isless_subnormal(void)
{
    return __builtin_isless(0x1p-1074, 1.0);
}

int if_subnormal(void)
{
    if (0x1p-1074 < 1.0)
        return 1;

    return 2;
}
