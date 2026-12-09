// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

int main(void)
{
    // CHECK: error: expected '(' after 'switch'
    switch ;

    // CHECK: error: expected expression
    switch ( ;

    // CHECK: error: expected ')'
    switch (0 ;

    // CHECK: error: extraneous ')' after condition, expected a statement
    switch (0)) ;

    // CHECK: error: statement requires expression of integer type ('double' invalid)
    switch (1.0) ;
}

struct S {
    int x;
};

// CHECK: error: statement requires expression of integer type ('struct S' invalid)
void struct_condition(struct S s)
{
    switch (s) {
    case 1:
    case 1:
        break;
    }
}
