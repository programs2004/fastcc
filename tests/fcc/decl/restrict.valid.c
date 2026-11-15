// RUN: %cc -fsyntax-only %s

int *restrict gp;
typedef int *IP;
IP restrict hp;

void f(int *restrict p, int *restrict q);

static_assert(_Generic(gp, int *: 1, default: 0));
static_assert(_Generic(hp, int *: 1, default: 0));

void use(int *p, int *q)
{
    gp = p;
    hp = q;
    f(gp, hp);
}
