// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

int a = alignof(int);

static_assert(alignof(int) > 0);
static_assert(alignof(int[3]) == alignof(int));
