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

_Bool add_overflow(int x, int y, int *result)
{
    return __builtin_add_overflow(x, y, result);
}

_Bool sub_overflow(unsigned x, unsigned y, unsigned *result)
{
    return __builtin_sub_overflow(x, y, result);
}

_Bool mul_overflow(long x, long y, long *result)
{
    return __builtin_mul_overflow(x, y, result);
}

void overflow_unused(int x, int y, int *result)
{
    __builtin_add_overflow(x, y, result);
    __builtin_sub_overflow(x, y, result);
    __builtin_mul_overflow(x, y, result);
}

_Bool uadd_overflow(unsigned x, unsigned y, unsigned *result)
{
    return __builtin_uadd_overflow(x, y, result);
}

_Bool uaddl_overflow(unsigned long x, unsigned long y, unsigned long *result)
{
    return __builtin_uaddl_overflow(x, y, result);
}

_Bool uaddll_overflow(unsigned long long x, unsigned long long y, unsigned long long *result)
{
    return __builtin_uaddll_overflow(x, y, result);
}

_Bool usub_overflow(unsigned x, unsigned y, unsigned *result)
{
    return __builtin_usub_overflow(x, y, result);
}

_Bool usubl_overflow(unsigned long x, unsigned long y, unsigned long *result)
{
    return __builtin_usubl_overflow(x, y, result);
}

_Bool usubll_overflow(unsigned long long x, unsigned long long y, unsigned long long *result)
{
    return __builtin_usubll_overflow(x, y, result);
}

_Bool umul_overflow(unsigned x, unsigned y, unsigned *result)
{
    return __builtin_umul_overflow(x, y, result);
}

_Bool umull_overflow(unsigned long x, unsigned long y, unsigned long *result)
{
    return __builtin_umull_overflow(x, y, result);
}

_Bool umulll_overflow(unsigned long long x, unsigned long long y, unsigned long long *result)
{
    return __builtin_umulll_overflow(x, y, result);
}

_Bool sadd_overflow(int x, int y, int *result)
{
    return __builtin_sadd_overflow(x, y, result);
}

_Bool saddl_overflow(long x, long y, long *result)
{
    return __builtin_saddl_overflow(x, y, result);
}

_Bool saddll_overflow(long long x, long long y, long long *result)
{
    return __builtin_saddll_overflow(x, y, result);
}

_Bool ssub_overflow(int x, int y, int *result)
{
    return __builtin_ssub_overflow(x, y, result);
}

_Bool ssubl_overflow(long x, long y, long *result)
{
    return __builtin_ssubl_overflow(x, y, result);
}

_Bool ssubll_overflow(long long x, long long y, long long *result)
{
    return __builtin_ssubll_overflow(x, y, result);
}

_Bool smul_overflow(int x, int y, int *result)
{
    return __builtin_smul_overflow(x, y, result);
}

_Bool smull_overflow(long x, long y, long *result)
{
    return __builtin_smull_overflow(x, y, result);
}

_Bool smulll_overflow(long long x, long long y, long long *result)
{
    return __builtin_smulll_overflow(x, y, result);
}

_Bool saddl_overflow_converted(double x, short y, long *result)
{
    return __builtin_saddl_overflow(x, y, result);
}

_Bool usubll_overflow_converted(unsigned char x, int y, unsigned long long *result)
{
    return __builtin_usubll_overflow(x, y, result);
}

_Bool smul_overflow_converted(float x, int y, int *result)
{
    return __builtin_smul_overflow(x, y, result);
}

_Bool add_overflow_bool(_Bool x, _Bool y, _Bool *result)
{
    return __builtin_add_overflow(x, y, result);
}

_Bool sub_overflow_bool(_Bool x, _Bool y, _Bool *result)
{
    return __builtin_sub_overflow(x, y, result);
}

_Bool mul_overflow_bool(_Bool x, _Bool y, _Bool *result)
{
    return __builtin_mul_overflow(x, y, result);
}
