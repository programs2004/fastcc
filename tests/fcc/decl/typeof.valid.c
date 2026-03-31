// RUN: %cc -ast-dump -fno-color-diagnostics %s | FileCheck --strict-whitespace %s

const int g = 1;

typedef typeof(g) c;

typedef typeof(const int) a;

typedef typeof_unqual(g) d;

typedef typeof_unqual(const int) b;

// CHECK: |-VarDecl {{.+}} referenced g 'const int' cinit
// CHECK-NEXT: | `-IntegerLiteral {{.+}} 'int' 1
// CHECK-NEXT: |-TypedefDecl {{.+}} c 'typeof (g)':'const int'
// CHECK-NEXT: | `-TypeOfExprType {{.+}} 'typeof (g)' sugar
// CHECK-NEXT: |   |-ParenExpr {{.+}} 'const int' lvalue
// CHECK-NEXT: |   | `-DeclRefExpr {{.+}} 'const int' lvalue Var {{.+}} 'g' 'const int'
// CHECK-NEXT: |   `-QualType {{.+}} 'const int' const
// CHECK-NEXT: |     `-BuiltinType {{.+}} 'int'
// CHECK-NEXT: |-TypedefDecl {{.+}} a 'typeof(const int)':'const int'
// CHECK-NEXT: | `-TypeOfType {{.+}} 'typeof(const int)' sugar
// CHECK-NEXT: |   `-QualType {{.+}} 'const int' const
// CHECK-NEXT: |     `-BuiltinType {{.+}} 'int'
// CHECK-NEXT: |-TypedefDecl {{.+}} d 'typeof_unqual (g)':'int'
// CHECK-NEXT: | `-TypeOfExprType {{.+}} 'typeof_unqual (g)' sugar
// CHECK-NEXT: |   |-ParenExpr {{.+}} 'const int' lvalue
// CHECK-NEXT: |   | `-DeclRefExpr {{.+}} 'const int' lvalue Var {{.+}} 'g' 'const int'
// CHECK-NEXT: |   `-BuiltinType {{.+}} 'int'
// CHECK-NEXT: `-TypedefDecl {{.+}} b 'typeof_unqual(const int)':'int'
// CHECK-NEXT:   `-TypeOfType {{.+}} 'typeof_unqual(const int)' sugar
// CHECK-NEXT:     `-BuiltinType {{.+}} 'int'
