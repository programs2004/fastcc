// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: declaration of anonymous union must be a definition
union ;

// CHECK: warning: empty union is a GNU extension
union {};

// CHECK: warning: extra ';' inside a union
union { ; };

// CHECK: error: type name requires a specifier or qualifier
union { # };

// CHECK: error: expected member name or ';' after declaration specifiers
union { int # };

// CHECK: error: expected ';' at end of declaration list
union { int a # };

// CHECK: error: expected expression
union { int a : # };

// CHECK: error: expected ';' at end of declaration list
union { int a : 1 # };

// CHECK: warning: declaration does not declare anything
union { int; };

// CHECK: error: duplicate member 'a'
union { int a, a; };

// CHECK: warning: union without named members is a GNU extension
union { int : 1; };

// CHECK: error: expression is not an integer constant expression
int n;
union { int a : n; };

// CHECK: error: named bit-field 'a' has zero width
union { int a : 0; };

// CHECK: error: width of anonymous bit-field (10 bits) exceeds the width of its type (1 bit)
union { bool : 10; };

// CHECK: error: width of bit-field 'a' (10 bits) exceeds the width of its type (1 bit)
union { bool a : 10; };

// CHECK: error: bit-field 'a' has non-integral type 'float'
union { float a : 1; };

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: fields must have a constant size: 'variable length array in structure' extension will never be supported
union { int a[n]; };

// CHECK: error: field has incomplete type 'union A'
union A { union A a; };

// CHECK: warning: flexible array member 'a' in a union is a Microsoft extension
union B { int a[]; };

// CHECK: warning: 'union B' may not be used as an array element due to flexible array member
union B a[10];

// CHECK: error: an attribute list cannot appear here
union [[deprecated]] A b;
