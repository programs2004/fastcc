// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

int main(void)
{
    // CHECK: error: expected identifier
    goto ;

    // CHECK: error: expected ';' after goto statement
    goto a # ;

    // CHECK: error: redefinition of label 'a'
a: a:

    // CHECK: error: use of undeclared label 'b'
    goto b;
}

// CHECK: error: redefinition of label 'a'
void redefine_label_in_branch(int value)
{
a:;
    if (value)
    a:;
    else
        value = 1;
}
