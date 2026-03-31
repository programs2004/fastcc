// RUN: %cc -fsyntax-only %s

int main(void)
{
    int f(void);
    int (*g)(void);

    int (*a)(void) = f;
    int (*b)(void) = *g;
    int (*c)(void) = *&f;
    int (*d)(void) = &*g;

    register struct { int x; } *p;
    &p->x;
}
