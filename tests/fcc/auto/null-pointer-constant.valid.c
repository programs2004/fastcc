// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

void take_pointer(int *);

constexpr int constexpr_zero = 0;
enum { enum_zero = 0 };

int *valid_global_a = 0;
int *valid_global_b = (void *)0;
static_assert(_Generic(1 ? (int *)0 : constexpr_zero, int *: 1, default: 0));
static_assert(_Generic(1 ? (int *)0 : enum_zero, int *: 1, default: 0));
static_assert(_Generic(1 ? (int *)0 : (int)0.0, int *: 1, default: 0));

int *valid_null_pointer_constants(int *p)
{
    int *a = 0;
    int *b = p ? p : 1 - 1;
    int *c = (void *)0;
    int *d = nullptr;
    int *e = (int *)0;

    typeof(nullptr) n0 = 0;
    typeof(nullptr) n1 = nullptr;
    typeof(nullptr) n2 = (void *)0;
    typeof(nullptr) n3 = (typeof(nullptr))0;
    typeof(nullptr) n4 = (void *)(char)0;

    if (p == 0)
        p = nullptr;
    if (0 != p)
        p = (void *)0;
    if (nullptr == 0)
        p = e;

    p = p ? 0 : p;
    p = p ? nullptr : p;
    p = p ? (void *)0 : p;

    take_pointer(0);
    take_pointer(nullptr);
    take_pointer((void *)0);

    return 0;
}
