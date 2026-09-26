// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

int main(void)
{
    // CHECK: error: expected '('
    alignas int a;

    // CHECK: error: expected ')'
    alignas( int b;

    // CHECK: error: 'aligned' attribute requires integer constant
    alignas(1.0) int c;

    // CHECK: error: requested alignment is less than minimum alignment of 4 for type 'int'
    alignas(1) int d;

    // CHECK: error: requested alignment is not a power of 2
    alignas(-1) int negative;

    // CHECK: error: requested alignment is not a power of 2
    alignas(3) int e;

    // CHECK: error: requested alignment must be 4294967296 bytes or smaller
    alignas(((unsigned __int128)1 << 64)) int oversized;

    // CHECK: error: 'alignas' attribute only applies to variables, data members and tag types
    typedef alignas(8) int f;

    // CHECK: error: 'alignas' attribute cannot be applied to a variable with 'register' storage class
    register alignas(8) int g;

    // CHECK: error: 'alignas' attribute cannot be applied to a function parameter
    int h(alignas(8) int x);

    // CHECK: error: 'alignas' attribute cannot be applied to a bit-field
    struct S { alignas(8) int x : 1; };
}
