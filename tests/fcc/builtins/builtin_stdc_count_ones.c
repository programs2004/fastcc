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

extern unsigned int stdc_count_ones_uc(unsigned char);
extern unsigned int stdc_count_ones_us(unsigned short);
extern unsigned int stdc_count_ones_ui(unsigned int);
extern unsigned int stdc_count_ones_ul(unsigned long);
extern unsigned int stdc_count_ones_ull(unsigned long long);

static_assert(__builtin_stdc_count_ones((unsigned char)0x55) == 4);
static_assert(stdc_count_ones_uc(0x55) == 4);

unsigned int stdc_count_ones_generic(unsigned int value)
{
    return __builtin_stdc_count_ones(value);
}

unsigned int stdc_count_ones_suffixed(unsigned char uc, unsigned short us, unsigned int ui, unsigned long ul,
                                      unsigned long long ull)
{
    return stdc_count_ones_uc(uc) + stdc_count_ones_us(us) + stdc_count_ones_ui(ui) + stdc_count_ones_ul(ul) +
           stdc_count_ones_ull(ull);
}
