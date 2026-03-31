// RUN: %cc -ast-dump -fno-color-diagnostics %s | FileCheck --strict-whitespace %s

struct T {
    int a;
    int b[1];
};

int g1 = __builtin_offsetof(struct T, a);
int g2 = __builtin_offsetof(struct T, b[0]);

// CHECK: |-RecordDecl {{.+}} struct T definition
// CHECK-NEXT: | |-FieldDecl {{.+}} a 'int'
// CHECK-NEXT: | `-FieldDecl {{.+}} b 'int[1]'
// CHECK-NEXT: |-VarDecl {{.+}} g1 'int' cinit
// CHECK-NEXT: | `-ImplicitCastExpr {{.+}} 'int' <IntegralCast>
// CHECK-NEXT: |   `-OffsetOfExpr {{.+}} '__size_t':'unsigned long'
// CHECK-NEXT: `-VarDecl {{.+}} g2 'int' cinit
// CHECK-NEXT:   `-ImplicitCastExpr {{.+}} 'int' <IntegralCast>
// CHECK-NEXT:     `-OffsetOfExpr {{.+}} '__size_t':'unsigned long'
// CHECK-NEXT:       `-IntegerLiteral {{.+}} 'int' 0
