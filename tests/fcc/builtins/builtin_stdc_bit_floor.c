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

extern unsigned char stdc_bit_floor_uc(unsigned char);
extern unsigned short stdc_bit_floor_us(unsigned short);
extern unsigned int stdc_bit_floor_ui(unsigned int);
extern unsigned long stdc_bit_floor_ul(unsigned long);
extern unsigned long long stdc_bit_floor_ull(unsigned long long);

static_assert(__builtin_stdc_bit_floor((unsigned char)0x83) == (unsigned char)0x80);
static_assert(stdc_bit_floor_uc(0x83) == 0x80);

unsigned int stdc_bit_floor_generic(unsigned int value)
{
    return __builtin_stdc_bit_floor(value);
}

unsigned long long stdc_bit_floor_suffixed(unsigned char uc, unsigned short us, unsigned int ui, unsigned long ul,
                                           unsigned long long ull)
{
    return stdc_bit_floor_uc(uc) + stdc_bit_floor_us(us) + stdc_bit_floor_ui(ui) + stdc_bit_floor_ul(ul) +
           stdc_bit_floor_ull(ull);
}
