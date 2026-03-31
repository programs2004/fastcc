// RUN: not %cc -fsyntax-only 2>&1 %s | FileCheck %s

int add(int, int);

int main(void)
{
    // CHECK: error: expected expression
    main(;

    // CHECK: error: expected ')'
    add(1, 2;

    // CHECK: error: expected ';' after expression
    main() :;
}
