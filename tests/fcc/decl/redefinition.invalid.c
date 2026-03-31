// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

int main(void)
{
    // CHECK: error: redefinition of 'a' as different kind of symbol
    int a;
    int a(void);

    // CHECK: error: redefinition of 'b'
    int b;
    int b;

    // CHECK: error: redefinition of 'c' with a different type: 'long' vs 'char'
    char c;
    long c;

    // CHECK: error: conflicting types for 'd'
    char d(void);
    long d(void);

    // CHECK: error: typedef redefinition with different types ('long' vs 'char')
    typedef char e;
    typedef long e;

    // CHECK: error: redefinition of enumerator 'x'
    enum { x, x };

    // CHECK: error: redefinition of parameter 'x'
    int fn(int x, int x);

    // CHECK: error: use of 'T' with tag type that does not match previous declaration
    union T;
    struct T;
}
