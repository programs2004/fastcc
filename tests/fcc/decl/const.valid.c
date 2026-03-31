// RUN: %cc -ast-dump -fno-color-diagnostics %s | FileCheck --strict-whitespace %s

const int *p;

struct S { int m; };
typedef int A[2][3];
const A a = {{1, 2, 3}, {4, 5, 6}};

void g(void)
{
    const struct S cs = {1};
    struct S ncs = {0};
    const int *mp = &cs.m;
    const int *ap = a[0];
    ncs = cs;
}

// CHECK: |-VarDecl {{.+}} p 'const int *'
// CHECK: |-VarDecl {{.+}} a 'const A'{{.*}} cinit
// CHECK: | `-InitListExpr {{.+}} 'const A'
// CHECK: |   |-InitListExpr {{.+}} 'const int[3]'
// CHECK: |   `-InitListExpr {{.+}} 'const int[3]'
// CHECK: `-FunctionDecl {{.+}} g 'void (void)'
// CHECK:   |-DeclStmt {{.+}}
// CHECK:   | `-VarDecl {{.+}} cs 'const struct S' cinit
// CHECK:   |-DeclStmt {{.+}}
// CHECK:   | `-VarDecl {{.+}} ncs 'struct S' cinit
// CHECK:   |-DeclStmt {{.+}}
// CHECK:   | `-VarDecl {{.+}} mp 'const int *' cinit
// CHECK:   |   `-UnaryOperator {{.+}} 'const int *' prefix '&'
// CHECK:   |-DeclStmt {{.+}}
// CHECK:   | `-VarDecl {{.+}} ap 'const int *' cinit
// CHECK:   `-ExprStmt {{.+}}
// CHECK:     `-BinaryOperator {{.+}} 'struct S' '='
