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
// RUN: %cc -fno-llvm -c %s -o %t.cranelift.o

float crealf_builtin(_Complex float value)
{
    return __builtin_crealf(value);
}

double creal_builtin(_Complex double value)
{
    return __builtin_creal(value);
}

long double creall_builtin(_Complex long double value)
{
    return __builtin_creall(value);
}

double creal_from_real(double value)
{
    return __builtin_creal(value);
}

float cimagf_builtin(_Complex float value)
{
    return __builtin_cimagf(value);
}

double cimag_builtin(_Complex double value)
{
    return __builtin_cimag(value);
}

long double cimagl_builtin(_Complex long double value)
{
    return __builtin_cimagl(value);
}

_Complex float conjf_builtin(_Complex float value)
{
    return __builtin_conjf(value);
}

_Complex double conj_builtin(_Complex double value)
{
    return __builtin_conj(value);
}

_Complex long double conjl_builtin(_Complex long double value)
{
    return __builtin_conjl(value);
}

_Complex double conj_from_real(double value)
{
    return __builtin_conj(value);
}
