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

extern unsigned int stdc_first_trailing_zero_uc(unsigned char);
extern unsigned int stdc_first_trailing_zero_us(unsigned short);
extern unsigned int stdc_first_trailing_zero_ui(unsigned int);
extern unsigned int stdc_first_trailing_zero_ul(unsigned long);
extern unsigned int stdc_first_trailing_zero_ull(unsigned long long);

static_assert(__builtin_stdc_first_trailing_zero((unsigned char)0x7f) == 8);
static_assert(stdc_first_trailing_zero_uc(0xff) == 0);

unsigned int stdc_first_trailing_zero_generic(unsigned int value)
{
    return __builtin_stdc_first_trailing_zero(value);
}

unsigned int stdc_first_trailing_zero_suffixed(unsigned char uc, unsigned short us, unsigned int ui,
                                               unsigned long ul, unsigned long long ull)
{
    return stdc_first_trailing_zero_uc(uc) + stdc_first_trailing_zero_us(us) + stdc_first_trailing_zero_ui(ui) +
           stdc_first_trailing_zero_ul(ul) + stdc_first_trailing_zero_ull(ull);
}
