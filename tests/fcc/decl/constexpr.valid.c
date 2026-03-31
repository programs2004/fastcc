// RUN: %cc -ast-dump -fno-color-diagnostics %s | FileCheck --strict-whitespace %s

constexpr int a = 10;

constexpr float b = 12.3f;

constexpr int c[3] = {1, 2, 3};

struct S { int a, b, c; };

constexpr struct S s = {1, 2, 3};

union U { int a; float b; };

constexpr union U u = {a};

// CHECK: |-VarDecl {{.+}} referenced a 'const int' constexpr cinit
// CHECK-NEXT: | |-value: Int 10
// CHECK-NEXT: | `-IntegerLiteral {{.+}} 'int' 10
// CHECK-NEXT: |-VarDecl {{.+}} b 'const float' constexpr cinit
// CHECK-NEXT: | |-value: Float 1.230000e+01
// CHECK-NEXT: | `-FloatingLiteral {{.+}} 'float' 1.230000e+01
// CHECK-NEXT: |-VarDecl {{.+}} c 'const int[3]' constexpr cinit
// CHECK-NEXT: | |-value: Array size=3
// COM: CHECK-NEXT: | | `-elements: Int 1, Int 2, Int 3
// CHECK-NEXT: | `-InitListExpr {{.+}} 'const int[3]'
// CHECK-NEXT: |   |-IntegerLiteral {{.+}} 'int' 1
// CHECK-NEXT: |   |-IntegerLiteral {{.+}} 'int' 2
// CHECK-NEXT: |   `-IntegerLiteral {{.+}} 'int' 3
// CHECK-NEXT: |-RecordDecl {{.+}} struct S definition
// CHECK-NEXT: | |-FieldDecl {{.+}} a 'int'
// CHECK-NEXT: | |-FieldDecl {{.+}} b 'int'
// CHECK-NEXT: | `-FieldDecl {{.+}} c 'int'
// CHECK-NEXT: |-VarDecl {{.+}} s 'const struct S' constexpr cinit
// CHECK-NEXT: | |-value: Struct
// COM: CHECK-NEXT: | | `-fields: Int 1, Int 2, Int 3
// CHECK-NEXT: | `-InitListExpr {{.+}} 'struct S'
// CHECK-NEXT: |   |-IntegerLiteral {{.+}} 'int' 1
// CHECK-NEXT: |   |-IntegerLiteral {{.+}} 'int' 2
// CHECK-NEXT: |   `-IntegerLiteral {{.+}} 'int' 3
// CHECK-NEXT: |-RecordDecl {{.+}} union U definition
// CHECK-NEXT: | |-FieldDecl {{.+}} a 'int'
// CHECK-NEXT: | `-FieldDecl {{.+}} b 'float'
// CHECK-NEXT: `-VarDecl {{.+}} u 'const union U' constexpr cinit
// CHECK-NEXT:   |-value: Union .a Int 10
// CHECK-NEXT:   `-InitListExpr {{.+}} 'union U' field Field {{.+}} 'a' 'int'
// CHECK-NEXT:     `-ImplicitCastExpr {{.+}}
// CHECK-NEXT:       `-DeclRefExpr {{.+}} 'const int' lvalue Var {{.+}} 'a' 'const int'
