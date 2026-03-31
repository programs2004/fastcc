// RUN: %cc -ast-dump -fno-color-diagnostics %s | FileCheck --strict-whitespace %s

static_assert(1);

static_assert(1, "message");

// CHECK: |-StaticAssertDecl
// CHECK-NEXT: | |-ImplicitCastExpr {{.+}} 'bool' <IntegralToBoolean>
// CHECK-NEXT: | | `-IntegerLiteral {{.+}} 'int' 1
// CHECK-NEXT: | `-<<<NULL>>>
// CHECK-NEXT: `-StaticAssertDecl
// CHECK-NEXT:   |-ImplicitCastExpr {{.+}} 'bool' <IntegralToBoolean>
// CHECK-NEXT:   | `-IntegerLiteral {{.+}} 'int' 1
// CHECK-NEXT:   `-StringLiteral {{.+}} 'char[8]' lvalue "message"
