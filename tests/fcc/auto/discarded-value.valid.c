// RUN: %cc -ast-dump -fno-color-diagnostics %s | FileCheck --strict-whitespace %s

enum Incomplete;
extern enum Incomplete incomplete;

void discard(long value, const void *pointer)
{
    value;
    *pointer;
    incomplete;
    (value, value);
    for (;; value)
        break;
}

// CHECK: `-FunctionDecl {{.+}} discard 'void (long, const void *)'
// CHECK-NEXT:   |-ParmVarDecl {{.+}} value 'long'
// CHECK-NEXT:   |-ParmVarDecl {{.+}} pointer 'const void *'
// CHECK-NEXT:   `-CompoundStmt
// CHECK-NEXT:     |-ExprStmt
// CHECK-NEXT:     | `-ImplicitCastExpr {{.+}} 'long' <LValueToRValue>
// CHECK-NEXT:     |   `-DeclRefExpr {{.+}} 'long' lvalue ParmVar {{.+}} 'value' 'long'
// CHECK-NEXT:     |-ExprStmt
// CHECK-NEXT:     | `-UnaryOperator {{.+}} 'const void' lvalue prefix '*'
// CHECK-NEXT:     |   `-ImplicitCastExpr {{.+}} 'const void *' <LValueToRValue>
// CHECK-NEXT:     |     `-DeclRefExpr {{.+}} 'const void *' lvalue ParmVar {{.+}} 'pointer' 'const void *'
// CHECK-NEXT:     |-ExprStmt
// CHECK-NEXT:     | `-ImplicitCastExpr {{.+}} 'void' <ToVoid>
// CHECK-NEXT:     |   `-DeclRefExpr {{.+}} 'enum Incomplete' lvalue Var {{.+}} 'incomplete' 'enum Incomplete'
// CHECK-NEXT:     |-ExprStmt
// CHECK-NEXT:     | `-ParenExpr {{.+}} 'long'
// CHECK-NEXT:     |   `-BinaryOperator {{.+}} 'long' ','
// CHECK-NEXT:     |     |-ImplicitCastExpr {{.+}} 'long' <LValueToRValue>
// CHECK-NEXT:     |     | `-DeclRefExpr {{.+}} 'long' lvalue ParmVar {{.+}} 'value' 'long'
// CHECK-NEXT:     |     `-ImplicitCastExpr {{.+}} 'long' <LValueToRValue>
// CHECK-NEXT:     |       `-DeclRefExpr {{.+}} 'long' lvalue ParmVar {{.+}} 'value' 'long'
// CHECK-NEXT:     `-ForStmt
// CHECK-NEXT:       |-NullStmt
// CHECK-NEXT:       |-ImplicitCastExpr {{.+}} 'long' <LValueToRValue>
// CHECK-NEXT:       | `-DeclRefExpr {{.+}} 'long' lvalue ParmVar {{.+}} 'value' 'long'
// CHECK-NEXT:       `-BreakStmt
