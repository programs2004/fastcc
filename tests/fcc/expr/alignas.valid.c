// RUN: %cc -ast-dump -fno-color-diagnostics %s | FileCheck --strict-whitespace %s

alignas(0) int a;
alignas(long) int b;

// CHECK: |-VarDecl {{.+}} a 'int'
// CHECK-NEXT: | `-AlignedAttr {{.+}} alignas
// CHECK-NEXT: |   `-ConstantExpr {{.+}} 'int'
// CHECK-NEXT: |     |-value: Int 0
// CHECK-NEXT: |     `-IntegerLiteral {{.+}} 'int' 0
// CHECK-NEXT: `-VarDecl {{.+}} b 'int'
// CHECK-NEXT:   `-AlignedAttr {{.+}} alignas 'long'
