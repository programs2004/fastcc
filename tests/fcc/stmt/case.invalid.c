// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

int main(void)
{
    switch (0) {
        // CHECK: error: expression is not an integer constant expression
        int i = 0;
        case i: ;

        // CHECK: error: integer constant expression must have integer type, not 'double'
        case 1.0: ;

        // CHECK: error: expression is not an integer constant expression
        case 1 / 0: ;

        // CHECK: error: duplicate case value '0'
        // CHECK: note: previous case defined here
        case 0: case 0: ;

        // CHECK: error: multiple default labels in one switch
        default: default: ;
    }
}
