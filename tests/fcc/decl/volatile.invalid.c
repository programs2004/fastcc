// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: type qualifier used in array declarator outside of function prototype
int a[volatile];

int *func(int *)
{
    static volatile int a;

    // CHECK: warning: initializing 'int *' with an expression of type 'volatile int *' discards qualifiers
    int *b = &a;

    // CHECK: warning: assigning to 'int *' from 'volatile int *' discards qualifiers
    b = &a;

    // CHECK: warning: passing 'volatile int *' to parameter of type 'int *' discards qualifiers
    func(&a);

    // CHECK: warning: returning 'volatile int *' from a function with result type 'int *' discards qualifiers
    return &a;
}
