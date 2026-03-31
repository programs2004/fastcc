// RUN: not %cc -fsyntax-only 2>&1 %s | FileCheck %s

int main(void)
{
    int arr[1];

    // CHECK: error: expected expression
    (void)arr[];

    // CHECK: error: expected ']'
    (void)arr[0;

    // CHECK: error: expected ';' after expression
    (void)arr[0] :;
}
