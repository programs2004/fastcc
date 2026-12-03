// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: static assertion expression is not an integral constant expression
void size_of_vla(int n)
{
    static_assert(sizeof(int[n]) == 4);
}

// CHECK: error: static assertion expression is not an integral constant expression
void size_of_vla_element(int n)
{
    static_assert(sizeof(int[2][n]) == 8);
}

// CHECK: error: static assertion expression is not an integral constant expression
void size_of_pointee(int n, int (*p)[n])
{
    static_assert(sizeof *p == 4);
}

// CHECK: error: static assertion expression is not an integral constant expression
void subscript(int n)
{
    int a[2][n];
    static_assert(&a[1] != 0);
}

// CHECK: error: static assertion expression is not an integral constant expression
void pointer_add(int n)
{
    int a[n][n];
    static_assert(&a + 1 != 0);
}

// CHECK: error: static assertion expression is not an integral constant expression
void pointer_subtract(int n)
{
    static int table[4][4];
    static_assert((int (*)[n])table - 1 != 0);
}

// CHECK: error: address argument to atomic builtin must be a pointer to a non-zero-sized object ('int (*)[n]' invalid)
int atomic_object(int n, int (*p)[n])
{
    return __atomic_load_n(p, __ATOMIC_RELAXED);
}
