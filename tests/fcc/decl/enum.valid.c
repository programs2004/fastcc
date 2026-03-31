// RUN: %cc -ast-dump -fno-color-diagnostics %s | FileCheck --strict-whitespace %s

enum A : unsigned { A, B = 3, C } a = A;
enum A : unsigned { A, B = 3, C } b = B;
enum A c = C;

// CHECK: |-EnumDecl {{.+}} A 'unsigned int'
// CHECK-NEXT: | |-EnumConstantDecl {{.+}} referenced A 'unsigned int'
// CHECK-NEXT: | |-EnumConstantDecl {{.+}} referenced B 'unsigned int'
// CHECK-NEXT: | | `-ImplicitCastExpr {{.+}} 'unsigned int' <IntegralCast>
// CHECK-NEXT: | |   `-ConstantExpr {{.+}} 'int'
// CHECK-NEXT: | |     |-value: Int 3
// CHECK-NEXT: | |     `-IntegerLiteral {{.+}} 'int' 3
// CHECK-NEXT: | `-EnumConstantDecl {{.+}} referenced C 'unsigned int'
// CHECK-NEXT: |-VarDecl {{.+}} a 'enum A' cinit
// CHECK-NEXT: | `-ImplicitCastExpr {{.+}} 'enum A' <IntegralCast>
// CHECK-NEXT: |   `-DeclRefExpr {{.+}} 'unsigned int' EnumConstant {{.+}} 'A' 'unsigned int'
// CHECK-NEXT: |-VarDecl {{.+}} b 'enum A' cinit
// CHECK-NEXT: | `-ImplicitCastExpr {{.+}} 'enum A' <IntegralCast>
// CHECK-NEXT: |   `-DeclRefExpr {{.+}} 'unsigned int' EnumConstant {{.+}} 'B' 'unsigned int'
// CHECK-NEXT: `-VarDecl {{.+}} c 'enum A' cinit
// CHECK-NEXT:   `-ImplicitCastExpr {{.+}} 'enum A' <IntegralCast>
// CHECK-NEXT:     `-DeclRefExpr {{.+}} 'unsigned int' EnumConstant {{.+}} 'C' 'unsigned int'
