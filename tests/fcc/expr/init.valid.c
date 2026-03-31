// RUN: %cc -ast-dump -fno-color-diagnostics %s | FileCheck --strict-whitespace %s

int x = {10};

int g[3] = {[1] = 1, 2};

struct A {
    int a, b;
};

struct B {
    struct A a;
    int b;
};

struct B a = {.a.a = 1, 2};

struct B b = {.a.b = 1, 2};

struct C {
    int a;
    int b[3];
};

struct C c = {10, 20, 30, 40};

union D {
    int a;
    int b[3];
};

union D d = {.b[1] = 10};

struct tmp {
    struct {
        int x;
    };
    int a;
    struct {
        int a, b;
    } b[10];
    int c;
};

struct tmp t = {.c = 10, .x = 20, .a = 30, .b[9] = {.a = 10, .b = 20}};

// CHECK: |-VarDecl {{.+}} x 'int' cinit
// CHECK-NEXT: | `-InitListExpr {{.+}} 'int'
// CHECK-NEXT: |   `-IntegerLiteral {{.+}} 'int' 10
// CHECK-NEXT: |-VarDecl {{.+}} g 'int[3]' cinit
// CHECK-NEXT: | `-InitListExpr {{.+}} 'int[3]'
// COM: CHECK-NEXT: |   |-array_filler: ImplicitValueInitExpr {{.+}} 'int'
// CHECK-NEXT: |   |-ImplicitValueInitExpr {{.+}} 'int'
// CHECK-NEXT: |   |-IntegerLiteral {{.+}} 'int' 1
// CHECK-NEXT: |   `-IntegerLiteral {{.+}} 'int' 2
// CHECK-NEXT: |-RecordDecl {{.+}} struct A definition
// CHECK-NEXT: | |-FieldDecl {{.+}} a 'int'
// CHECK-NEXT: | `-FieldDecl {{.+}} b 'int'
// CHECK-NEXT: |-RecordDecl {{.+}} struct B definition
// CHECK-NEXT: | |-FieldDecl {{.+}} a 'struct A'
// CHECK-NEXT: | `-FieldDecl {{.+}} b 'int'
// CHECK-NEXT: |-VarDecl {{.+}} a 'struct B' cinit
// CHECK-NEXT: | `-InitListExpr {{.+}} 'struct B'
// CHECK-NEXT: |   |-InitListExpr {{.+}} 'struct A'
// CHECK-NEXT: |   | |-IntegerLiteral {{.+}} 'int' 1
// CHECK-NEXT: |   | `-IntegerLiteral {{.+}} 'int' 2
// CHECK-NEXT: |   `-ImplicitValueInitExpr {{.+}} 'int'
// CHECK-NEXT: |-VarDecl {{.+}} b 'struct B' cinit
// CHECK-NEXT: | `-InitListExpr {{.+}} 'struct B'
// CHECK-NEXT: |   |-InitListExpr {{.+}} 'struct A'
// CHECK-NEXT: |   | |-ImplicitValueInitExpr {{.+}} 'int'
// CHECK-NEXT: |   | `-IntegerLiteral {{.+}} 'int' 1
// CHECK-NEXT: |   `-IntegerLiteral {{.+}} 'int' 2
// CHECK-NEXT: |-RecordDecl {{.+}} struct C definition
// CHECK-NEXT: | |-FieldDecl {{.+}} a 'int'
// CHECK-NEXT: | `-FieldDecl {{.+}} b 'int[3]'
// CHECK-NEXT: |-VarDecl {{.+}} c 'struct C' cinit
// CHECK-NEXT: | `-InitListExpr {{.+}} 'struct C'
// CHECK-NEXT: |   |-IntegerLiteral {{.+}} 'int' 10
// CHECK-NEXT: |   `-InitListExpr {{.+}} 'int[3]'
// CHECK-NEXT: |     |-IntegerLiteral {{.+}} 'int' 20
// CHECK-NEXT: |     |-IntegerLiteral {{.+}} 'int' 30
// CHECK-NEXT: |     `-IntegerLiteral {{.+}} 'int' 40
// CHECK-NEXT: |-RecordDecl {{.+}} union D definition
// CHECK-NEXT: | |-FieldDecl {{.+}} a 'int'
// CHECK-NEXT: | `-FieldDecl {{.+}} b 'int[3]'
// CHECK-NEXT: |-VarDecl {{.+}} d 'union D' cinit
// CHECK-NEXT: | `-InitListExpr {{.+}} 'union D' field Field {{.+}} 'b' 'int[3]'
// CHECK-NEXT: |   `-InitListExpr {{.+}} 'int[3]'
// COM: CHECK-NEXT: |     |-array_filler: ImplicitValueInitExpr {{.+}} 'int'
// CHECK-NEXT: |     |-ImplicitValueInitExpr {{.+}} 'int'
// CHECK-NEXT: |     `-IntegerLiteral {{.+}} 'int' 10
// CHECK-NEXT: |-RecordDecl {{.+}} struct tmp definition
// CHECK-NEXT: | |-RecordDecl {{.+}} struct definition
// CHECK-NEXT: | | `-FieldDecl {{.+}} x 'int'
// CHECK-NEXT: | |-FieldDecl {{.+}} implicit 'struct tmp::(anonymous at {{.+}}/init.valid.c:35:5)'
// CHECK-NEXT: | |-IndirectFieldDecl {{.+}} implicit x 'int'
// CHECK-NEXT: | | |-Field {{.+}} field_index 0 'struct tmp::(anonymous at {{.+}}/init.valid.c:35:5)'
// CHECK-NEXT: | | `-Field {{.+}} 'x' 'int'
// CHECK-NEXT: | |-FieldDecl {{.+}} a 'int'
// CHECK-NEXT: | |-RecordDecl {{.+}} struct definition
// CHECK-NEXT: | | |-FieldDecl {{.+}} a 'int'
// CHECK-NEXT: | | `-FieldDecl {{.+}} b 'int'
// CHECK-NEXT: | |-FieldDecl {{.+}} b 'struct tmp::(anonymous at {{.+}}/init.valid.c:39:5)[10]'
// CHECK-NEXT: | `-FieldDecl {{.+}} c 'int'
// CHECK-NEXT: `-VarDecl {{.+}} t 'struct tmp' cinit
// CHECK-NEXT:   `-InitListExpr {{.+}} 'struct tmp'
// CHECK-NEXT:     |-InitListExpr {{.+}} 'struct tmp::(anonymous at {{.+}}/init.valid.c:35:5)'
// CHECK-NEXT:     | `-IntegerLiteral {{.+}} 'int' 20
// CHECK-NEXT:     |-IntegerLiteral {{.+}} 'int' 30
// CHECK-NEXT:     |-InitListExpr {{.+}} 'struct tmp::(anonymous at {{.+}}/init.valid.c:39:5)[10]'
// COM: CHECK-NEXT:     | |-array_filler: ImplicitValueInitExpr {{.+}} 'struct tmp::(anonymous at {{.+}}/init.valid.c:39:5)'
// CHECK-NEXT:     | |-ImplicitValueInitExpr {{.+}} 'struct tmp::(anonymous at {{.+}}/init.valid.c:39:5)'
// CHECK-NEXT:     | |-ImplicitValueInitExpr {{.+}} 'struct tmp::(anonymous at {{.+}}/init.valid.c:39:5)'
// CHECK-NEXT:     | |-ImplicitValueInitExpr {{.+}} 'struct tmp::(anonymous at {{.+}}/init.valid.c:39:5)'
// CHECK-NEXT:     | |-ImplicitValueInitExpr {{.+}} 'struct tmp::(anonymous at {{.+}}/init.valid.c:39:5)'
// CHECK-NEXT:     | |-ImplicitValueInitExpr {{.+}} 'struct tmp::(anonymous at {{.+}}/init.valid.c:39:5)'
// CHECK-NEXT:     | |-ImplicitValueInitExpr {{.+}} 'struct tmp::(anonymous at {{.+}}/init.valid.c:39:5)'
// CHECK-NEXT:     | |-ImplicitValueInitExpr {{.+}} 'struct tmp::(anonymous at {{.+}}/init.valid.c:39:5)'
// CHECK-NEXT:     | |-ImplicitValueInitExpr {{.+}} 'struct tmp::(anonymous at {{.+}}/init.valid.c:39:5)'
// CHECK-NEXT:     | |-ImplicitValueInitExpr {{.+}} 'struct tmp::(anonymous at {{.+}}/init.valid.c:39:5)'
// CHECK-NEXT:     | `-InitListExpr {{.+}} 'struct tmp::(anonymous at {{.+}}/init.valid.c:39:5)'
// CHECK-NEXT:     |   |-IntegerLiteral {{.+}} 'int' 10
// CHECK-NEXT:     |   `-IntegerLiteral {{.+}} 'int' 20
// CHECK-NEXT:     `-IntegerLiteral {{.+}} 'int' 10
