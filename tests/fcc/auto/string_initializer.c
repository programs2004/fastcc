// RUN: %cc -ast-dump -fno-color-diagnostics %s | FileCheck --strict-whitespace %s

struct S {
    char zName[7];
};

struct S a = {"second"};
struct S designated = {.zName = "second"};
struct S nested = {{"second"}};
char b[] = {"second"};
char matrix[2][4] = {"x", "y"};

void f(void)
{
    struct S local = {"second"};
    struct S local_designated = {.zName = "second"};
    struct S local_nested = {{"second"}};
    char c[10] = {"second"};
    char local_matrix[2][4] = {{"x"}, {"y"}};
}

// CHECK: |-VarDecl {{.+}} a 'struct S' cinit
// CHECK-NEXT: | `-InitListExpr {{.+}} 'struct S'
// CHECK-NEXT: |   `-StringLiteral {{.+}} 'char[7]' lvalue "second"
// CHECK-NEXT: |-VarDecl {{.+}} designated 'struct S' cinit
// CHECK-NEXT: | `-InitListExpr {{.+}} 'struct S'
// CHECK-NEXT: |   `-StringLiteral {{.+}} 'char[7]' lvalue "second"
// CHECK-NEXT: |-VarDecl {{.+}} nested 'struct S' cinit
// CHECK-NEXT: | `-InitListExpr {{.+}} 'struct S'
// CHECK-NEXT: |   `-StringLiteral {{.+}} 'char[7]' lvalue "second"
// CHECK-NEXT: |-VarDecl {{.+}} b 'char[7]' cinit
// CHECK-NEXT: | `-InitListExpr {{.+}} 'char[7]'
// CHECK-NEXT: |   `-StringLiteral {{.+}} 'char[7]' lvalue "second"
