// RUN: %cc -ast-dump -fno-color-diagnostics %s | FileCheck --strict-whitespace %s

int g = _Generic(0, int: 1, default: 2);

// CHECK: `-VarDecl {{.+}} g 'int' cinit
// CHECK-NEXT:   `-GenericSelectionExpr {{.+}} 'int'
// CHECK-NEXT:     |-IntegerLiteral {{.+}} 'int' 0
// CHECK-NEXT:     |-BuiltinType {{.+}} 'int'
// CHECK-NEXT:     |-case 'int' selected
// CHECK-NEXT:     | |-BuiltinType {{.+}} 'int'
// CHECK-NEXT:     | `-IntegerLiteral {{.+}} 'int' 1
// CHECK-NEXT:     `-default
// CHECK-NEXT:       `-IntegerLiteral {{.+}} 'int' 2
