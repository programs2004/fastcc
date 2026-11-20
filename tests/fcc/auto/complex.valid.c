// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

typedef float _Complex CF;
typedef _Complex double CD;
typedef long _Complex double CLD;
typedef _Complex int CI;
typedef unsigned long _Complex CUL;
typedef _Complex short CS;
typedef _Complex char CC;
typedef _Complex _Float16 CH;

static_assert(sizeof(CF) == 2 * sizeof(float));
static_assert(sizeof(CD) == 2 * sizeof(double));
static_assert(sizeof(CLD) == 2 * sizeof(long double));
static_assert(sizeof(CI) == 2 * sizeof(int));
static_assert(sizeof(CH) == 2 * sizeof(_Float16));
static_assert(alignof(CD) == alignof(double));
static_assert(alignof(CLD) == alignof(long double));
static_assert(alignof(CI) == alignof(int));

extern CD redeclared;
extern _Complex double redeclared;
static_assert(sizeof(const CF[3]) == 6 * sizeof(float));

_Complex double mixed(_Complex float a, double b)
{
    return a + b;
}

void conversions(_Complex float f, _Complex int i, _Complex short s, unsigned long u, double d)
{
    _Complex float from_real = d;
    _Complex float from_int_complex = i;
    _Complex int from_float_complex = f;
    double to_real = i;
    bool truth = f;
    bool int_truth = i;
    _Complex double widened = f;
    _Complex long integral_widened = i;
    float real_part = f;
    int int_part = i;
    _Complex int from_integer = 1;
    _Complex double pair = {1.0, 2.0};
    _Complex int int_pair = {1, 2};
    _Complex double empty = {};
    _Complex double explicit_float = (_Complex double)i;
    int explicit_real = (int)f;
    _Complex int conjugate = ~i;
    static_assert(_Generic(f + d, _Complex double: 1, default: 0));
    static_assert(_Generic(i + u, _Complex unsigned long: 1, default: 0));
    static_assert(_Generic(s + s, _Complex short: 1, default: 0));
    static_assert(_Generic(s + f, _Complex float: 1, default: 0));
    static_assert(_Generic((CC)0 + s, _Complex short: 1, default: 0));
    static_assert(_Generic(f == d, int: 1, default: 0));
    static_assert(_Generic(1 ? f : d, _Complex double: 1, default: 0));
}
