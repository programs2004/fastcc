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

extern unsigned int stdc_bit_width_uc(unsigned char);
extern unsigned int stdc_bit_width_us(unsigned short);
extern unsigned int stdc_bit_width_ui(unsigned int);
extern unsigned int stdc_bit_width_ul(unsigned long);
extern unsigned int stdc_bit_width_ull(unsigned long long);

static_assert(__builtin_stdc_bit_width((unsigned char)0) == 0);
static_assert(__builtin_stdc_bit_width((unsigned char)0x80) == 8);
static_assert(stdc_bit_width_uc(0) == 0);

unsigned int stdc_bit_width_generic(unsigned int value)
{
    return __builtin_stdc_bit_width(value);
}

unsigned int stdc_bit_width_suffixed(unsigned char uc, unsigned short us, unsigned int ui, unsigned long ul,
                                     unsigned long long ull)
{
    return stdc_bit_width_uc(uc) + stdc_bit_width_us(us) + stdc_bit_width_ui(ui) + stdc_bit_width_ul(ul) +
           stdc_bit_width_ull(ull);
}
