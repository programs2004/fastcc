// RUN: %cc -ast-dump -fno-color-diagnostics %s | FileCheck --strict-whitespace %s

struct Inner {
    long value;
};

struct Outer {
    struct Inner inner;
    long scalar;
};

struct Outer make(void);
long take(struct Inner inner);

long call_member(void)
{
    return take(make().inner);
}

long nested_member(void)
{
    return (make().inner).value;
}

// CHECK: |-FunctionDecl {{.+}} call_member 'long (void)'
// CHECK-NEXT: | `-CompoundStmt
// CHECK-NEXT: |   `-ReturnStmt
// CHECK-NEXT: |     `-CallExpr {{.+}} 'long'
// CHECK-NEXT: |       |-DeclRefExpr {{.+}} 'long (struct Inner)' Function {{.+}} 'take' 'long (struct Inner)'
// CHECK-NEXT: |       `-ImplicitCastExpr {{.+}} 'struct Inner' <LValueToRValue>
// CHECK-NEXT: |         `-MemberExpr {{.+}} 'struct Inner' xvalue .inner {{.+}}
// CHECK-NEXT: |           `-MaterializeTemporaryExpr {{.+}} 'struct Outer' xvalue
// CHECK-NEXT: |             `-CallExpr {{.+}} 'struct Outer'
// CHECK-NEXT: |               `-DeclRefExpr {{.+}} 'struct Outer (void)' Function {{.+}} 'make' 'struct Outer (void)'
// CHECK-NEXT: `-FunctionDecl {{.+}} nested_member 'long (void)'
// CHECK-NEXT:   `-CompoundStmt
// CHECK-NEXT:     `-ReturnStmt
// CHECK-NEXT:       `-ImplicitCastExpr {{.+}} 'long' <LValueToRValue>
// CHECK-NEXT:         `-MemberExpr {{.+}} 'long' xvalue .value {{.+}}
// CHECK-NEXT:           `-ParenExpr {{.+}} 'struct Inner' xvalue
// CHECK-NEXT:             `-MemberExpr {{.+}} 'struct Inner' xvalue .inner {{.+}}
// CHECK-NEXT:               `-MaterializeTemporaryExpr {{.+}} 'struct Outer' xvalue
// CHECK-NEXT:                 `-CallExpr {{.+}} 'struct Outer'
// CHECK-NEXT:                   `-DeclRefExpr {{.+}} 'struct Outer (void)' Function {{.+}} 'make' 'struct Outer (void)'
