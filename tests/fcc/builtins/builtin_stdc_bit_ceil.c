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

extern unsigned char stdc_bit_ceil_uc(unsigned char);
extern unsigned short stdc_bit_ceil_us(unsigned short);
extern unsigned int stdc_bit_ceil_ui(unsigned int);
extern unsigned long stdc_bit_ceil_ul(unsigned long);
extern unsigned long long stdc_bit_ceil_ull(unsigned long long);

static_assert(__builtin_stdc_bit_ceil((unsigned char)0) == (unsigned char)1);
static_assert(__builtin_stdc_bit_ceil((unsigned char)1) == (unsigned char)1);
static_assert(__builtin_stdc_bit_ceil((unsigned char)3) == (unsigned char)4);
static_assert(__builtin_stdc_bit_ceil((unsigned char)0xff) == (unsigned char)0);
static_assert(stdc_bit_ceil_uc(3) == 4);
static_assert(_Generic(stdc_bit_ceil_uc(3), unsigned char: 1, default: 0));

unsigned int stdc_bit_ceil_generic(unsigned int value)
{
    return __builtin_stdc_bit_ceil(value);
}

unsigned char stdc_bit_ceil_uc_from_signed(int value)
{
    return stdc_bit_ceil_uc(value);
}

unsigned long long stdc_bit_ceil_suffixed(unsigned char uc, unsigned short us, unsigned int ui, unsigned long ul,
                                          unsigned long long ull)
{
    return stdc_bit_ceil_uc(uc) + stdc_bit_ceil_us(us) + stdc_bit_ceil_ui(ui) + stdc_bit_ceil_ul(ul) +
           stdc_bit_ceil_ull(ull);
}
