// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: declaration of anonymous struct must be a definition
struct ;

// CHECK: warning: empty struct is a GNU extension
struct {};

// CHECK: warning: extra ';' inside a struct
struct { ; };

// CHECK: error: type name requires a specifier or qualifier
struct { # };

// CHECK: error: expected member name or ';' after declaration specifiers
struct { int # };

// CHECK: error: expected ';' at end of declaration list
struct { int a # };

// CHECK: error: expected expression
struct { int a : # };

// CHECK: error: expected ';' at end of declaration list
struct { int a : 1 # };

// CHECK: warning: declaration does not declare anything
struct { int; };

// CHECK: error: duplicate member 'a'
struct { int a, a; };

// CHECK: warning: struct without named members is a GNU extension
struct { int : 1; };

// CHECK: error: expression is not an integer constant expression
int n;
struct { int a : n; };

// CHECK: error: bit-field 'a' has negative width (-1)
struct { int a : -1; } g_negative_width;

// CHECK: error: anonymous bit-field has negative width (-1)
struct { int : -1; } g_negative_anonymous_width;

// CHECK: error: bit-field 'a' is too wide (18446744073709551616 bits)
struct { unsigned _BitInt(128) a : ((unsigned __int128)1 << 64); } g_wide_bit_field;

// CHECK: error: anonymous bit-field is too wide (18446744073709551616 bits)
struct { unsigned _BitInt(128) : ((unsigned __int128)1 << 64); } g_wide_anonymous_bit_field;

// CHECK: error: named bit-field 'a' has zero width
struct { int a : 0; };

// CHECK: error: width of anonymous bit-field (10 bits) exceeds the width of its type (1 bit)
struct { bool : 10; };

// CHECK: error: width of bit-field 'a' (10 bits) exceeds the width of its type (1 bit)
struct { bool a : 10; };

// CHECK: error: bit-field 'a' has non-integral type 'float'
struct { float a : 1; };

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: fields must have a constant size: 'variable length array in structure' extension will never be supported
struct { int a[n]; };

// CHECK: error: field has incomplete type 'struct A'
struct A { struct A a; };

// CHECK: warning: flexible array member 'a' in otherwise empty struct is a Microsoft extension
struct B { int a[]; };

// CHECK: warning: flexible array member 'a' in otherwise empty struct is a Microsoft extension
struct C { int : 1, a[]; };

// CHECK: error: flexible array member 'a' with type 'int[]' is not at the end of struct
struct D { int a[], b; };

// CHECK: warning: 'struct E' may not be used as an array element due to flexible array member
struct E { int a, b[]; };
struct E a[10];

// CHECK: warning: 'a' may not be nested in a struct due to flexible array member
struct { struct E a; };

// CHECK: error: an attribute list cannot appear here
struct [[deprecated]] A b;
