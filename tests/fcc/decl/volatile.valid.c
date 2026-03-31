// RUN: %cc -ast-dump -fno-color-diagnostics %s | FileCheck --strict-whitespace %s

volatile int g;
volatile int *p = &g;

struct S { int m; };

void f(volatile struct S *s)
{
    volatile int *mp = &s->m;
}

// CHECK: |-VarDecl {{.+}} g 'volatile int'
// CHECK: |-VarDecl {{.+}} p 'volatile int *' cinit
// CHECK: | `-UnaryOperator {{.+}} 'volatile int *' prefix '&'
// CHECK: `-FunctionDecl {{.+}} f 'void (volatile struct S *)'
// CHECK:   |-ParmVarDecl {{.+}} s 'volatile struct S *'
// CHECK:   `-CompoundStmt {{.+}}
// CHECK:     `-DeclStmt {{.+}}
// CHECK:       `-VarDecl {{.+}} mp 'volatile int *' cinit
// CHECK-NEXT:         `-UnaryOperator {{.+}} 'volatile int *' prefix '&'
// CHECK-NEXT:           `-MemberExpr {{.+}} 'volatile int' lvalue ->m
