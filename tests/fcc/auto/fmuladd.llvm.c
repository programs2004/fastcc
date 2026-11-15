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

float add_left(float a, float b, float c)
{
    return a * b + c;
}

float add_right(float a, float b, float c)
{
    return c + a * b;
}

float sub_left(float a, float b, float c)
{
    return a * b - c;
}

float sub_right(float a, float b, float c)
{
    return c - a * b;
}

float add_neg_left(float a, float b, float c)
{
    return -(a * b) + c;
}

float add_neg_right(float a, float b, float c)
{
    return c + -(a * b);
}

float sub_neg_left(float a, float b, float c)
{
    return -(a * b) - c;
}

float sub_neg_right(float a, float b, float c)
{
    return c - -(a * b);
}

float add_two_muls(float a, float b, float c, float d)
{
    return a * b + c * d;
}

float add_assign(float *value, float a, float b)
{
    return *value += a * b;
}

float sub_assign(float *value, float a, float b)
{
    return *value -= a * b;
}
