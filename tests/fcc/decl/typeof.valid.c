// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

const int g = 1;

typedef typeof(g) c;

typedef typeof(const int) a;

typedef typeof_unqual(g) d;

typedef typeof_unqual(const int) b;

static_assert(_Generic((c *)0, const int *: 1, default: 0));
static_assert(_Generic((a *)0, const int *: 1, default: 0));
static_assert(_Generic((d *)0, int *: 1, default: 0));
static_assert(_Generic((b *)0, int *: 1, default: 0));
