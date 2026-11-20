// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

int main(void)
{
    int f(void);
    int (*g)(void);

    int (*a)(void) = f;
    int (*b)(void) = *g;
    int (*c)(void) = *&f;
    int (*d)(void) = &*g;

    register struct { int x; } *p;
    int *e = &p->x;
}
