// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

int main(void)
{
    // CHECK: error: expected '(' after 'for'
    for ;

    // CHECK: error: expected expression
    for ( # ;

    // CHECK: error: expected ';' after expression
    // CHECK: error: expected expression
    for ( 1 # ;

    // CHECK: error: expected expression
    for ( 1 ; # ;

    // CHECK: error: expected ';' after expression
    for ( 1 ; 2 # ;

    // CHECK: error: expected expression
    for ( 1 ; 2 ; # ;

    // CHECK: error: expected ')'
    for ( 1 ; 2 ; 3 # ;

    // CHECK: error: unexpected ';' before ')'
    for ( 1 ; 2 ; 3 ; ) ;

    // CHECK: error: statement requires expression of scalar type ('struct S' invalid)
    struct S { int x; } s;
    for (; s; ) ;
}
