// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: expected identifier or '{'
enum ;

// CHECK: error: expected identifier
enum { # };

// CHECK: error: expected expression
enum { A = };

// CHECK: error: expected '= constant-expression' or end of enumerator definition
enum { B # };

// CHECK: error: expected '}' or ','
enum { C = 1 # };

// CHECK: error: missing ',' between enumerators
enum { D E };

// CHECK: error: expected a type
enum : { F };

// CHECK: error: unnamed enumeration must be a definition
enum : int ;

// CHECK: error: unnamed enumeration must be a definition
enum : float ;

// CHECK: error: expected a type
// CHECK: error: unnamed enumeration must be a definition
enum : ;

// CHECK: warning: ISO C forbids forward references to 'enum' types
enum A;

// CHECK: error: use of empty enum
enum { };

// CHECK: error: integer constant expression must have integer type, not 'double'
enum { G = 1.0 };

// CHECK: error: non-integral type 'float' is an invalid underlying type
enum : float { H, AE = H + 1 };
static_assert(AE == 1);

// CHECK: error: '_BitInt(8)' is an invalid underlying type
enum : _BitInt(8) { AF };

// CHECK: warning: 'const' qualifier in enumeration underlying type ignored
enum : const int { AG };

// CHECK: warning: 'volatile' qualifier in enumeration underlying type ignored
enum : volatile int { AH };

// CHECK: warning: 'const' and 'volatile' qualifiers in enumeration underlying type ignored
enum : const volatile int { AI };

// CHECK: error: '_Atomic' qualifier ignored; operations involving the enumeration type will be non-atomic
enum : _Atomic(unsigned char) { AJ = 255, AK = _Generic(AJ, unsigned char: 1, default: 0) };
static_assert(AK == 1);

// CHECK: error: redefinition of enumerator 'I'
enum { I };
enum { I };

// CHECK: error: type 'enum A' has incompatible definitions
enum A { J };
enum A { K };

// CHECK: error: enumeration previously declared with fixed underlying type
enum B : unsigned { L };
enum B { L };

// CHECK: error: enumeration previously declared with nonfixed underlying type
enum C { M };
enum C : unsigned { M };

// CHECK: error: enumeration redeclared with different underlying type 'unsigned int' (was 'int')
enum D : int { N };
enum D : unsigned { N };

// CHECK: error: expression is not an integer constant expression
int x;
enum { O = x, P, Q = P + 1 };
static_assert(P == 1 && Q == 2);

// CHECK: error: enumerator value is not representable in the underlying type 'unsigned char'
enum : unsigned char { R = 256 };

// CHECK: error: enumerator value is not representable in the underlying type 'unsigned char'
enum : unsigned char { S = -129 };

// CHECK: error: enumerator value is not representable in the underlying type 'bool'
enum : bool { T = 2 };

// CHECK: error: enumerator value 128 is not representable in the underlying type 'signed char'
enum : signed char { U = 127, V };

// CHECK: error: enumerator value 256 is not representable in the underlying type 'unsigned char'
enum : unsigned char { W = 255, X };

// CHECK: error: enumerator value 2 is not representable in the underlying type 'bool'
enum : bool { Y = 1, Z };

// CHECK: warning: incremented enumerator value 9223372036854775808 is not representable in the largest integer type
enum { AA = 0x7FFFFFFFFFFFFFFFLL, AB };

// CHECK: warning: incremented enumerator value 18446744073709551616 is not representable in the largest integer type
enum { AC = 0xFFFFFFFFFFFFFFFFULL, AD };

// CHECK: warning: enumeration values exceed range of largest integer
enum { AL = (__int128)1 << 100 };

// CHECK: warning: enumeration values exceed range of largest integer
enum { AM = 0xFFFFFFFFFFFFFFFFULL, AN = -1 };
