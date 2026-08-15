// RUN: %cc -std=c23 -ast-dump -fno-color-diagnostics %s | FileCheck --strict-whitespace %s

int atomic_load_acquire(int *ptr)
{
    return __atomic_load_n(ptr, __ATOMIC_ACQUIRE);
}

void atomic_store_release(int *ptr, int value)
{
    __atomic_store_n(ptr, value, __ATOMIC_RELEASE);
}

// CHECK: |-FunctionDecl {{.+}} atomic_load_acquire
// CHECK: | `-CompoundStmt
// CHECK: |   `-ReturnStmt
// CHECK: |     `-AtomicExpr {{.+}} 'int' __atomic_load_n
// CHECK-NEXT: |       |-ImplicitCastExpr {{.+}} 'int *' <LValueToRValue>
// CHECK-NEXT: |       | `-DeclRefExpr {{.+}} 'int *' lvalue
// CHECK-NEXT: |       `-IntegerLiteral {{.+}} 'int' 2
// CHECK: `-FunctionDecl {{.+}} atomic_store_release
// CHECK:   `-CompoundStmt
// CHECK:     `-ExprStmt
// CHECK:       `-AtomicExpr {{.+}} 'void' __atomic_store_n
// CHECK-NEXT:         |-ImplicitCastExpr {{.+}} 'int *' <LValueToRValue>
// CHECK-NEXT:         | `-DeclRefExpr {{.+}} 'int *' lvalue
// CHECK-NEXT:         |-IntegerLiteral {{.+}} 'int' 3
// CHECK-NEXT:         `-ImplicitCastExpr {{.+}} 'int' <LValueToRValue>
// CHECK-NEXT:           `-DeclRefExpr {{.+}} 'int' lvalue
