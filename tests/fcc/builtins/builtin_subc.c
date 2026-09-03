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

unsigned char subcb(unsigned char lhs, unsigned char rhs, unsigned char borrowin, unsigned char *borrowout)
{
    return __builtin_subcb(lhs, rhs, borrowin, borrowout);
}

unsigned short subcs(unsigned short lhs, unsigned short rhs, unsigned short borrowin, unsigned short *borrowout)
{
    return __builtin_subcs(lhs, rhs, borrowin, borrowout);
}

unsigned int subc(unsigned int lhs, unsigned int rhs, unsigned int borrowin, unsigned int *borrowout)
{
    return __builtin_subc(lhs, rhs, borrowin, borrowout);
}

unsigned long subcl(unsigned long lhs, unsigned long rhs, unsigned long borrowin, unsigned long *borrowout)
{
    return __builtin_subcl(lhs, rhs, borrowin, borrowout);
}

unsigned long long subcll(unsigned long long lhs, unsigned long long rhs, unsigned long long borrowin,
                          unsigned long long *borrowout)
{
    return __builtin_subcll(lhs, rhs, borrowin, borrowout);
}
