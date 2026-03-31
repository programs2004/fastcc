// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

int main(void)
{
    // CHECK: error: expected '(' after 'while'
    while ;

    // CHECK: error: expected expression
    while ( ;

    // CHECK: error: expected ')'
    while (0 ;

    // CHECK: error: extraneous ')' after condition, expected a statement
    while (0)) ;

    // CHECK: error: statement requires expression of scalar type ('struct S' invalid)
    struct S { int x; } s;
    while (s) ;
}
