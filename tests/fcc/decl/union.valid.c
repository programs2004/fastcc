// RUN: %cc -ast-dump -fno-color-diagnostics %s | FileCheck --strict-whitespace %s

union T {
    union {
        int a;
        int b : 10;
    };

    int c;
    int d : 10;
};

// CHECK: `-RecordDecl {{.+}} union T definition
// CHECK-NEXT:   |-RecordDecl {{.+}} union definition
// CHECK-NEXT:   | |-FieldDecl {{.+}} a 'int'
// CHECK-NEXT:   | `-FieldDecl {{.+}} b 'int'
// CHECK-NEXT:   |   `-ConstantExpr {{.+}} 'int'
// CHECK-NEXT:   |     |-value: Int 10
// CHECK-NEXT:   |     `-IntegerLiteral {{.+}} 'int' 10
// CHECK-NEXT:   |-FieldDecl {{.+}} implicit 'union T::(anonymous at {{.+}}/tests/fcc/decl/union.valid.c:4:5)'
// CHECK-NEXT:   |-IndirectFieldDecl {{.+}} implicit a 'int'
// CHECK-NEXT:   | |-Field {{.+}} field_index 0 'union T::(anonymous at {{.+}}/tests/fcc/decl/union.valid.c:4:5)'
// CHECK-NEXT:   | `-Field {{.+}} 'a' 'int'
// CHECK-NEXT:   |-IndirectFieldDecl {{.+}} implicit b 'int'
// CHECK-NEXT:   | |-Field {{.+}} field_index 0 'union T::(anonymous at {{.+}}/tests/fcc/decl/union.valid.c:4:5)'
// CHECK-NEXT:   | `-Field {{.+}} 'b' 'int'
// CHECK-NEXT:   |-FieldDecl {{.+}} c 'int'
// CHECK-NEXT:   `-FieldDecl {{.+}} d 'int'
// CHECK-NEXT:     `-ConstantExpr {{.+}} 'int'
// CHECK-NEXT:       |-value: Int 10
// CHECK-NEXT:       `-IntegerLiteral {{.+}} 'int' 10
