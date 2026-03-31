// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

int main(void)
{
    // CHECK: error: expected 'while' in do/while loop
    do ; ;

    // CHECK: error: expected '(' after 'do/while'
    do ; while ;

    // CHECK: error: expected expression
    do ; while ( ;

    // CHECK: error: expected ')'
    do ; while (0 ;

    // CHECK: error: expected ';' after do/while statement
    do ; while (0));

    // CHECK: error: statement requires expression of scalar type ('struct S' invalid)
    struct S { int x; } s;
    do ; while (s);
}
