// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

int g = _Generic(0, int: 1, default: 2);

static_assert(_Generic(0, int: 1, default: 2) == 1);
static_assert(_Generic(0.0, int: 1, default: 2) == 2);
static_assert(_Generic(_Generic(0, int: 1L, default: 2), long: 1, default: 0));
