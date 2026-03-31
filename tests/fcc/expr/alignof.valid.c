// RUN: %cc -ast-dump -fno-color-diagnostics %s | FileCheck --strict-whitespace %s

int a = alignof(int);

// CHECK: `-VarDecl {{.+}} a 'int' cinit
// CHECK-NEXT:   `-ImplicitCastExpr {{.+}} 'int' <IntegralCast>
// CHECK-NEXT:     `-UnaryExprOrTypeTraitExpr {{.+}} '__size_t':'unsigned long' alignof 'int'
