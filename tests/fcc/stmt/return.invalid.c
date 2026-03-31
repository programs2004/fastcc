// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

void func(void)
{
    // CHECK: error: expected expression
    return # ;

    // CHECK: error: void function 'func' should not return a value
    return 0;

    // CHECK: warning: void function 'func' should not return void expression
    return (void)0;
}

int main(void)
{
    // CHECK: error: non-void function 'main' should return a value
    return;

    // CHECK: error: returning 'void' from a function with incompatible result type 'int'
    return (void)0;

    // CHECK: error: incompatible pointer to integer conversion returning 'int (void)' from a function with result type 'int'
    return main;
}
