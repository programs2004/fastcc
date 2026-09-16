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

extern _Bool stdc_has_single_bit_uc(unsigned char);
extern _Bool stdc_has_single_bit_us(unsigned short);
extern _Bool stdc_has_single_bit_ui(unsigned int);
extern _Bool stdc_has_single_bit_ul(unsigned long);
extern _Bool stdc_has_single_bit_ull(unsigned long long);

static_assert(!__builtin_stdc_has_single_bit((unsigned char)0));
static_assert(__builtin_stdc_has_single_bit((unsigned char)0x80));
static_assert(stdc_has_single_bit_uc(0x80));

_Bool stdc_has_single_bit_generic(unsigned int value)
{
    return __builtin_stdc_has_single_bit(value);
}

_Bool stdc_has_single_bit_suffixed(unsigned char uc, unsigned short us, unsigned int ui, unsigned long ul,
                                   unsigned long long ull)
{
    return stdc_has_single_bit_uc(uc) || stdc_has_single_bit_us(us) || stdc_has_single_bit_ui(ui) ||
           stdc_has_single_bit_ul(ul) || stdc_has_single_bit_ull(ull);
}
