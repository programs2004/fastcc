// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

static int table[4][4];

void size_of(int n, int (*p)[n])
{
    int a[n][2];

    static_assert(sizeof(int (*)[n]) == sizeof(void *));
    static_assert(sizeof p == sizeof(void *));
    static_assert(sizeof(p + 1) == sizeof(void *));
    static_assert(sizeof a[0] == 2 * sizeof(int));
    static_assert(alignof(int[n]) == alignof(int));
    static_assert(alignof(int[2][n]) == alignof(int));
}

void address(int n)
{
    int a[n][2];

    static_assert(&table[1] != 0);
    static_assert((int (*)[4])table + 1 != 0);
    static_assert(&a[1][1] != 0);
    static_assert(*a + 1 != 0);
}
