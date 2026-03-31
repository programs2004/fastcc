// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

int main(void)
{
    register int a;
    register int b[1];
    struct { int x : 1; } c;

    // CHECK: error: address of register variable requested
    (void)&a;

    // CHECK: error: address of register variable requested
    (void)&b[0];

    // CHECK: error: address of bit-field requested
    (void)&c.x;
}
