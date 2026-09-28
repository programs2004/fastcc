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

static_assert(__builtin_fpclassify(1, 2, 3, 4, 5, __builtin_nans("")) == 1);
static_assert(__builtin_fpclassify(1, 2, 3, 4, 5, __builtin_inf()) == 2);
static_assert(__builtin_fpclassify(1, 2, 3, 4, 5, 1.0) == 3);
static_assert(__builtin_fpclassify(1, 2, 3, 4, 5, 0x1p-1074) == 4);
static_assert(__builtin_fpclassify(1, 2, 3, 4, 5, -0.0) == 5);

int fpclassify_value(double value)
{
    return __builtin_fpclassify(1, 2, 3, 4, 5, value);
}

int fpclassify_subnormal(void)
{
    return __builtin_fpclassify(1, 2, 3, 4, 5, 0x1p-1074);
}

int fpclassify_unselected(int nan)
{
    return __builtin_fpclassify(nan, 2, 3, 4, 5, 1.0);
}
