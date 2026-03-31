// RUN: not %cc -fsyntax-only 2>&1 %s | FileCheck %s

struct tmp { int a; };

int main(void)
{
    struct tmp t;
    struct tmp *p = &t;

    // CHECK: error: expected identifier
    (void)t.;

    // CHECK: error: expected ';' after expression
    (void)t.a :;

    // CHECK: error: expected identifier
    (void)p->;

    // CHECK: error: expected ';' after expression
    (void)p->a :;
}
