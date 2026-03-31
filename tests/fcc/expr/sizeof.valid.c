// RUN: %cc -ast-dump -fno-color-diagnostics %s | FileCheck --strict-whitespace %s

int g;

int a = sizeof g;

int b = sizeof(int);

// CHECK: |-VarDecl {{.+}} referenced g 'int'
// CHECK-NEXT: |-VarDecl {{.+}} a 'int' cinit
// CHECK-NEXT: | `-ImplicitCastExpr {{.+}} 'int' <IntegralCast>
// CHECK-NEXT: |   `-UnaryExprOrTypeTraitExpr {{.+}} '__size_t':'unsigned long' sizeof
// CHECK-NEXT: |     `-DeclRefExpr {{.+}} 'int' lvalue Var {{.+}} 'g' 'int'
// CHECK-NEXT: `-VarDecl {{.+}} b 'int' cinit
// CHECK-NEXT:   `-ImplicitCastExpr {{.+}} 'int' <IntegralCast>
// CHECK-NEXT:     `-UnaryExprOrTypeTraitExpr {{.+}} '__size_t':'unsigned long' sizeof 'int'
