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

extern unsigned int stdc_leading_zeros_uc(unsigned char);
extern unsigned int stdc_leading_zeros_us(unsigned short);
extern unsigned int stdc_leading_zeros_ui(unsigned int);
extern unsigned int stdc_leading_zeros_ul(unsigned long);
extern unsigned int stdc_leading_zeros_ull(unsigned long long);

static_assert(__builtin_stdc_leading_zeros((unsigned char)1) == 7);
static_assert(stdc_leading_zeros_uc(0) == 8);

unsigned int stdc_leading_zeros_generic(unsigned int value)
{
    return __builtin_stdc_leading_zeros(value);
}

unsigned int stdc_leading_zeros_suffixed(unsigned char uc, unsigned short us, unsigned int ui, unsigned long ul,
                                         unsigned long long ull)
{
    return stdc_leading_zeros_uc(uc) + stdc_leading_zeros_us(us) + stdc_leading_zeros_ui(ui) +
           stdc_leading_zeros_ul(ul) + stdc_leading_zeros_ull(ull);
}
