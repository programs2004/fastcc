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
// RUN: %cc -std=c23 -fno-llvm -DCOMPLEX_CRANELIFT -c %s -o %t.cranelift.o

static_assert(__builtin_complex(1.0f, -2.0f) == (_Complex float){1.0f, -2.0f});
static_assert(__builtin_complex(1.0, -2.0) == (_Complex double){1.0, -2.0});
static_assert(__builtin_complex(1.0L, -2.0L) == (_Complex long double){1.0L, -2.0L});
static_assert(__builtin_complex((_Float16)1.0f, (_Float16)-2.0f) == (_Complex _Float16){1.0f, -2.0f});
static_assert(_Generic(__builtin_complex(1.0f, 2.0f), _Complex float: 1, default: 0));
static_assert(_Generic(__builtin_complex(1.0, 2.0), _Complex double: 1, default: 0));
static_assert(_Generic(__builtin_complex(1.0L, 2.0L), _Complex long double: 1, default: 0));
static_assert(_Generic(__builtin_complex((_Float16)1.0f, (_Float16)2.0f), _Complex _Float16: 1, default: 0));
static_assert(__builtin_signbit((double)__builtin_complex(-0.0, 0.0)));
static_assert((double)__builtin_complex(3.0, __builtin_inf()) == 3.0);
static_assert(__builtin_isnan((double)__builtin_complex(__builtin_nan("0x123"), 1.0)));

constexpr _Complex double complex_constant = __builtin_complex(1.0, -2.0);
static_assert(complex_constant == (_Complex double){1.0, -2.0});

_Complex float complex_float(float real, float imag)
{
    return __builtin_complex(real, imag);
}

_Complex double complex_double(double real, double imag)
{
    return __builtin_complex(real, imag);
}

#ifndef COMPLEX_CRANELIFT
_Complex long double complex_long_double(long double real, long double imag)
{
    return __builtin_complex(real, imag);
}

_Complex _Float16 complex_float16(_Float16 real, _Float16 imag)
{
    return __builtin_complex(real, imag);
}

_Complex _Float16 complex_float16_arithmetic(_Float16 real, _Float16 imag, _Float16 other)
{
    return __builtin_complex(real + other, imag - other);
}
#endif

typedef float ComplexElement;

_Complex float complex_qualified(const ComplexElement real, volatile float imag)
{
    return __builtin_complex(real, imag);
}

_Complex double complex_side_effects(double *real, double *imag)
{
    return __builtin_complex((*real)++, (*imag)++);
}

void complex_discard(double *real, double *imag)
{
    (void)__builtin_complex((*real)++, (*imag)++);
}

_Complex double complex_signed_zero(void)
{
    return __builtin_complex(-0.0, -0.0);
}

_Complex double complex_infinite_imaginary(void)
{
    return __builtin_complex(1.0, __builtin_inf());
}

_Complex double complex_nan(void)
{
    return __builtin_complex(__builtin_nan("0x123"), __builtin_nans("0x456"));
}

_Complex double complex_nested(void)
{
    return __builtin_complex((double)__builtin_complex(1.0, 2.0), 3.0);
}
