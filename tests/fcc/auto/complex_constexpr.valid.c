// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=DIAG --allow-empty
// RUN: %cc -ast-dump -fno-color-diagnostics %s | FileCheck --strict-whitespace %s

constexpr _Complex int ia = {3, 4};
constexpr _Complex int ib = {1, -2};
constexpr _Complex int iz = {};
constexpr _Complex int isingle = {7};
constexpr _Complex int iproduct = ia * ib;
constexpr _Complex int iquotient = ia / ib;
static_assert(iz == 0);
static_assert(isingle == 7);
static_assert(+ia == ia);
static_assert(-ia == (_Complex int){-3, -4});
static_assert(~ia == (_Complex int){3, -4});
static_assert(ia + ib == (_Complex int){4, 2});
static_assert(ia - ib == (_Complex int){2, 6});
static_assert(iproduct == (_Complex int){11, -2});
static_assert(iquotient == (_Complex int){-1, 2});
static_assert(ia / 2 == (_Complex int){1, 2});
static_assert(ia != ib);
static_assert((int)ia == 3);
static_assert((bool)(_Complex int){0, 1});
static_assert(!(bool)iz);
static_assert(!iz);
static_assert(ia && ib);
static_assert(iz || ia);
static_assert(!(iz && ia));
static_assert(ia ? 1 : 0);
static_assert(iz ? 0 : 1);
static_assert(ia || ia / iz);
static_assert(!(iz && ia / iz));

constexpr _Complex unsigned char narrow = {255, 128};
static_assert(narrow + narrow == (_Complex unsigned char){254, 0});
static_assert((_Complex signed char)narrow == (_Complex signed char){-1, -128});
constexpr _Complex unsigned long long wide = {1ULL << 60, 5};
static_assert(wide + wide == (_Complex unsigned long long){1ULL << 61, 10});

constexpr _Complex double fa = {3.0, 4.0};
constexpr _Complex double fb = {1.0, -2.0};
constexpr _Complex double fz = {};
constexpr _Complex double fsingle = {7.0};
constexpr _Complex double fproduct = fa * fb;
constexpr _Complex double fquotient = fa / fb;
static_assert(fz == 0.0);
static_assert(fsingle == 7.0);
static_assert(+fa == fa);
static_assert(-fa == (_Complex double){-3.0, -4.0});
static_assert(~fa == (_Complex double){3.0, -4.0});
static_assert(fa + fb == (_Complex double){4.0, 2.0});
static_assert(fa - fb == (_Complex double){2.0, 6.0});
static_assert(fproduct == (_Complex double){11.0, -2.0});
static_assert(fquotient == (_Complex double){-1.0, 2.0});
static_assert(fa != fb);
static_assert(fa + 2.0 == (_Complex double){5.0, 4.0});
static_assert(2.0 + fa == (_Complex double){5.0, 4.0});
static_assert(fa - 2.0 == (_Complex double){1.0, 4.0});
static_assert(2.0 - fa == (_Complex double){-1.0, -4.0});
static_assert(fa * 2.0 == (_Complex double){6.0, 8.0});
static_assert(2.0 * fa == (_Complex double){6.0, 8.0});
static_assert(fa / 2.0 == (_Complex double){1.5, 2.0});
static_assert(5.0 / fb == (_Complex double){1.0, 2.0});
static_assert((int)fa == 3);
static_assert((double)ia == 3.0);
static_assert((_Complex double)ia == fa);
static_assert((_Complex int)fa == ia);
static_assert((_Complex int)(_Complex double){3.75, -4.75} == (_Complex int){3, -4});
static_assert((_Complex double)(_Complex float)fa == fa);
static_assert((_Complex int)(_Complex _Float16)fa == ia);
static_assert((_Complex int)(_Complex long double)fa == ia);
static_assert((bool)(_Complex double){0.0, 1.0});
static_assert(!(bool)fz);
static_assert(!fz);
static_assert(fa && fb);
static_assert(fz || fa);
static_assert(fa ? 1 : 0);
static_assert(fz ? 0 : 1);
static_assert((fa ? fa : fb) == fa);

constexpr _Complex double signed_zero = {-0.0, -0.0};
constexpr _Complex double zero_added = 0.0 + signed_zero;
static_assert(signed_zero == fz);
static_assert(__builtin_signbit((double)signed_zero));
static_assert(!__builtin_signbit((double)-signed_zero));

constexpr _Complex double large_division = (_Complex double)1.0 / (_Complex double){0x1p1023, 0x1p1023};
static_assert(large_division == (_Complex double){0x1p-1024, -0x1p-1024});
constexpr _Complex double small_division = (_Complex double)1.0 / (_Complex double){0x1p-1000, 0x1p-1000};
static_assert(small_division == (_Complex double){0x1p999, -0x1p999});
constexpr _Complex double subnormal = {0x1p-1074, 0.0};
static_assert(subnormal / subnormal == 1.0);
constexpr _Complex _Float16 half_subnormal = {0x1p-24f16, 0.0f16};
static_assert(half_subnormal / half_subnormal == 1);

constexpr double infinity = __builtin_inf();
constexpr double quiet_nan = __builtin_nan("");
constexpr _Complex double infinite = {infinity, quiet_nan};
constexpr _Complex double nan_value = {quiet_nan, 0.0};
constexpr _Complex double infinite_product = infinite * (_Complex double){1.0, 1.0};
constexpr _Complex double infinite_quotient = (_Complex double){1.0, 2.0} / (_Complex double){0.0, 0.0};
constexpr _Complex double finite_quotient = fa / infinite;
static_assert(infinite_product == (_Complex double){infinity, infinity});
static_assert(infinite_quotient == (_Complex double){infinity, infinity});
static_assert(finite_quotient == 0.0);
static_assert(nan_value != nan_value);
static_assert(!(nan_value == nan_value));
static_assert((bool)nan_value);
static_assert(__builtin_isnan((double)nan_value));

struct ComplexRecord { _Complex int integer; _Complex double floating; };
constexpr struct ComplexRecord record = {{3, 4}, {1.0, -2.0}};
static_assert(record.integer == ia);
static_assert(record.floating == fb);
constexpr struct ComplexRecord empty_record = {};
static_assert(empty_record.integer == 0);
static_assert(empty_record.floating == 0.0);

constexpr _Complex double negative_zero = {-0.0, -0.0};
constexpr _Complex double add_real = negative_zero + 0.0;
constexpr _Complex double real_add = 0.0 + negative_zero;
constexpr _Complex double subtract_real = negative_zero - 0.0;
constexpr _Complex double real_subtract = 0.0 - negative_zero;
constexpr _Complex double add_complex = negative_zero + (_Complex double)0.0;

constexpr _Complex double infinite_imaginary = {1.0, __builtin_inf()};
constexpr _Complex double multiply_real = infinite_imaginary * 2.0;
constexpr _Complex double real_multiply = 2.0 * infinite_imaginary;
constexpr _Complex double multiply_complex = infinite_imaginary * (_Complex double)2.0;
constexpr _Complex double divide_real = (_Complex double){__builtin_inf(), 2.0} / 2.0;

static_assert(multiply_real == (_Complex double){2.0, __builtin_inf()});
static_assert(real_multiply == multiply_real);
static_assert(__builtin_isnan((double)multiply_complex));
static_assert(divide_real == (_Complex double){__builtin_inf(), 1.0});
static_assert((_Complex float){0x1p24f, 4.0f} + 1.0 == (_Complex double){16777217.0, 4.0});
static_assert(1.0 + (_Complex float){0x1p24f, 4.0f} == (_Complex double){16777217.0, 4.0});
static_assert((_Complex float){0x1p24f, 4.0f} + 1 == (_Complex float){0x1p24f, 4.0f});
static_assert(1 + (_Complex float){0x1p24f, 4.0f} == (_Complex float){0x1p24f, 4.0f});
static_assert((_Complex double){3.0, 4.0} / 2 == (_Complex double){1.5, 2.0});
static_assert(5 / (_Complex double){1.0, -2.0} == (_Complex double){1.0, 2.0});
static_assert((_Complex double){3.0, 0.0} == 3);
static_assert(3 == (_Complex double){3.0, -0.0});
static_assert((_Complex double){3.0, 1.0} != 3);
static_assert(3 != (_Complex double){3.0, __builtin_nan("")});

constexpr double mixed_float = 0x1p24f + 1.0;
constexpr float mixed_integer = 16777217 + 0.0f;
constexpr long mixed_signedness = 4294967295U + -1L;

static_assert(mixed_float == 16777217.0);
static_assert(mixed_integer == 16777216.0f);
static_assert(mixed_signedness == 4294967294L);

static_assert(1 + 0x1p24f == 0x1p24f);
static_assert(0x1p24f + 1 == 0x1p24f);
static_assert(0x1p24f + 1.0 == 16777217.0);
static_assert(1.0 + 0x1p24f == 16777217.0);
static_assert(3 * 0.5f == 1.5f);
static_assert(0.5f * 3 == 1.5f);
static_assert(3 / 2.0 == 1.5);
static_assert(3.0 / 2 == 1.5);
static_assert(3 - 0.5f == 2.5f);
static_assert(3.0f - 1 == 2.0f);
static_assert(16777217 == 16777216.0f);
static_assert(16777216.0f == 16777217);
static_assert(16777217 != 16777216.0);
static_assert(16777216.0 != 16777217);
static_assert(3 < 3.5f);
static_assert(3.5f > 3);
static_assert(3 <= 3.0);
static_assert(3.0 >= 3);

static_assert((signed char)-1 + (unsigned char)255 == 254);
static_assert(-1 + 1U == 0U);
static_assert(-1 > 1U);
static_assert(-1L < 1U);
static_assert((unsigned _BitInt(3))7 + 1 == 8);
static_assert((unsigned _BitInt(3))7 + (unsigned _BitInt(3))1 == 0);
static_assert((_BitInt(3))-1 + (_BitInt(5))2 == 1);
static_assert(1UL << (unsigned _BitInt(3))2 == 4UL);
static_assert((unsigned _BitInt(3))4 >> 1UL == 2);

// DIAG-NOT: error:
// DIAG-NOT: warning:

// CHECK:      |-VarDecl {{.+}} iproduct 'const _Complex int' constexpr cinit
// CHECK-NEXT: | |-value: ComplexInt 11 + -2i
// CHECK:      |-VarDecl {{.+}} iquotient 'const _Complex int' constexpr cinit
// CHECK-NEXT: | |-value: ComplexInt -1 + 2i
// CHECK:      |-VarDecl {{.+}} fproduct 'const _Complex double' constexpr cinit
// CHECK-NEXT: | |-value: ComplexFloat 1.100000e+01 + -2.000000e+00i
// CHECK:      |-VarDecl {{.+}} fquotient 'const _Complex double' constexpr cinit
// CHECK-NEXT: | |-value: ComplexFloat -1.000000e+00 + 2.000000e+00i
// CHECK:      |-VarDecl {{.+}} signed_zero 'const _Complex double' constexpr cinit
// CHECK-NEXT: | |-value: ComplexFloat -0.000000e+00 + -0.000000e+00i
// CHECK:      |-VarDecl {{.+}} zero_added 'const _Complex double' constexpr cinit
// CHECK-NEXT: | |-value: ComplexFloat 0.000000e+00 + -0.000000e+00i

// CHECK:      |-VarDecl {{.+}} add_real 'const _Complex double' constexpr cinit
// CHECK-NEXT: | |-value: ComplexFloat 0.000000e+00 + -0.000000e+00i
// CHECK:      |-VarDecl {{.+}} real_add 'const _Complex double' constexpr cinit
// CHECK-NEXT: | |-value: ComplexFloat 0.000000e+00 + -0.000000e+00i
// CHECK:      |-VarDecl {{.+}} subtract_real 'const _Complex double' constexpr cinit
// CHECK-NEXT: | |-value: ComplexFloat -0.000000e+00 + -0.000000e+00i
// CHECK:      |-VarDecl {{.+}} real_subtract 'const _Complex double' constexpr cinit
// CHECK-NEXT: | |-value: ComplexFloat 0.000000e+00 + 0.000000e+00i
// CHECK:      |-VarDecl {{.+}} add_complex 'const _Complex double' constexpr cinit
// CHECK-NEXT: | |-value: ComplexFloat 0.000000e+00 + 0.000000e+00i

// CHECK: |-VarDecl {{.+}} referenced mixed_float 'const double' constexpr cinit
// CHECK-NEXT: | |-value: Float 1.677722e+07
// CHECK-NEXT: | `-BinaryOperator {{.+}} 'double' '+'
// CHECK-NEXT: |   |-ImplicitCastExpr {{.+}} 'double' <FloatingCast>
// CHECK-NEXT: |   | `-FloatingLiteral {{.+}} 'float' 1.677722e+07
// CHECK-NEXT: |   `-FloatingLiteral {{.+}} 'double' 1.000000e+00
// CHECK-NEXT: |-VarDecl {{.+}} referenced mixed_integer 'const float' constexpr cinit
// CHECK-NEXT: | |-value: Float 1.677722e+07
// CHECK-NEXT: | `-BinaryOperator {{.+}} 'float' '+'
// CHECK-NEXT: |   |-ImplicitCastExpr {{.+}} 'float' <IntegralToFloating>
// CHECK-NEXT: |   | `-IntegerLiteral {{.+}} 'int' 16777217
// CHECK-NEXT: |   `-FloatingLiteral {{.+}} 'float' 0.000000e+00
// CHECK-NEXT: |-VarDecl {{.+}} referenced mixed_signedness 'const long' constexpr cinit
// CHECK-NEXT: | |-value: Int 4294967294
// CHECK-NEXT: | `-BinaryOperator {{.+}} 'long' '+'
// CHECK-NEXT: |   |-ImplicitCastExpr {{.+}} 'long' <IntegralCast>
// CHECK-NEXT: |   | `-IntegerLiteral {{.+}} 'unsigned int' 4294967295
// CHECK-NEXT: |   `-UnaryOperator {{.+}} 'long' prefix '-'
// CHECK-NEXT: |     `-IntegerLiteral {{.+}} 'long' 1
