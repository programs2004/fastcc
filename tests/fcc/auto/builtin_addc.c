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

unsigned char addcb(unsigned char lhs, unsigned char rhs, unsigned char carryin, unsigned char *carryout)
{
    return __builtin_addcb(lhs, rhs, carryin, carryout);
}

unsigned short addcs(unsigned short lhs, unsigned short rhs, unsigned short carryin, unsigned short *carryout)
{
    return __builtin_addcs(lhs, rhs, carryin, carryout);
}

unsigned int addc(unsigned int lhs, unsigned int rhs, unsigned int carryin, unsigned int *carryout)
{
    return __builtin_addc(lhs, rhs, carryin, carryout);
}

unsigned long addcl(unsigned long lhs, unsigned long rhs, unsigned long carryin, unsigned long *carryout)
{
    return __builtin_addcl(lhs, rhs, carryin, carryout);
}

unsigned long long addcll(unsigned long long lhs, unsigned long long rhs, unsigned long long carryin,
                          unsigned long long *carryout)
{
    return __builtin_addcll(lhs, rhs, carryin, carryout);
}
