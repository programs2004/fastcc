// RUN: %cc -fsyntax-only %s

union T {
    union {
        int a;
        int b : 10;
    };

    int c;
    int d : 10;
};

static_assert(sizeof(union T) >= sizeof(int));

void members(union T *p)
{
    int *anonymous = &p->a;
    int *direct = &p->c;
    p->b = 10;
    p->d = 10;
}
