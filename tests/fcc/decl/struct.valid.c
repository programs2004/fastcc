// RUN: %cc -ast-dump -fno-color-diagnostics %s | FileCheck --strict-whitespace %s

struct A { int a, b[]; };
struct A a;

struct [[deprecated]] B;
struct [[deprecated]] B { int a, b; } b;

struct T {
    struct {
        int a;
        int b : 10;
    };
    int c;
    int d : 10;
    int e[];
};

// CHECK: |-RecordDecl {{.+}} struct A definition
// CHECK-NEXT: | |-FieldDecl {{.+}} a 'int'
// CHECK-NEXT: | `-FieldDecl {{.+}} b 'int[]'
// CHECK-NEXT: |-VarDecl {{.+}} a 'struct A'
// CHECK-NEXT: |-RecordDecl {{.+}} struct B
// CHECK-NEXT: | `-DeprecatedAttr {{.+}} "" ""
// CHECK-NEXT: |-RecordDecl {{.+}} prev {{.+}} struct B definition
// CHECK-NEXT: | |-DeprecatedAttr {{.+}} "" ""
// CHECK-NEXT: | |-FieldDecl {{.+}} a 'int'
// CHECK-NEXT: | `-FieldDecl {{.+}} b 'int'
// CHECK-NEXT: |-VarDecl {{.+}} b 'struct B'
// CHECK-NEXT: `-RecordDecl {{.+}} struct T definition
// CHECK-NEXT:   |-RecordDecl {{.+}} struct definition
// CHECK-NEXT:   | |-FieldDecl {{.+}} a 'int'
// CHECK-NEXT:   | `-FieldDecl {{.+}} b 'int'
// CHECK-NEXT:   |   `-ConstantExpr {{.+}} 'int'
// CHECK-NEXT:   |     |-value: Int 10
// CHECK-NEXT:   |     `-IntegerLiteral {{.+}} 'int' 10
// CHECK-NEXT:   |-FieldDecl {{.+}} implicit 'struct T::(anonymous at {{.+}}/tests/fcc/decl/struct.valid.c:10:5)'
// CHECK-NEXT:   |-IndirectFieldDecl {{.+}} implicit a 'int'
// CHECK-NEXT:   | |-Field {{.+}} field_index 0 'struct T::(anonymous at {{.+}}/tests/fcc/decl/struct.valid.c:10:5)'
// CHECK-NEXT:   | `-Field {{.+}} 'a' 'int'
// CHECK-NEXT:   |-IndirectFieldDecl {{.+}} implicit b 'int'
// CHECK-NEXT:   | |-Field {{.+}} field_index 0 'struct T::(anonymous at {{.+}}/tests/fcc/decl/struct.valid.c:10:5)'
// CHECK-NEXT:   | `-Field {{.+}} 'b' 'int'
// CHECK-NEXT:   |-FieldDecl {{.+}} c 'int'
// CHECK-NEXT:   |-FieldDecl {{.+}} d 'int'
// CHECK-NEXT:   | `-ConstantExpr {{.+}} 'int'
// CHECK-NEXT:   |   |-value: Int 10
// CHECK-NEXT:   |   `-IntegerLiteral {{.+}} 'int' 10
// CHECK-NEXT:   `-FieldDecl {{.+}} e 'int[]'
