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

// CHECK: warning: ISO C forbids forward references to 'enum' types
enum A;

// CHECK: error: use of empty enum
enum { };

// CHECK: error: integer constant expression must have integer type, not 'double'
enum { G = 1.0 };

// CHECK: error: non-integral type 'float' is an invalid underlying type
enum : float { H };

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
enum { O = x };
