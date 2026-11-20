// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

alignas(0) int a;
alignas(long) int b;

struct Aligned {
    alignas(0) int ordinary;
    alignas(long) int aligned;
};
static_assert(alignof(struct Aligned) >= alignof(long));
static_assert(__builtin_offsetof(struct Aligned, aligned) % alignof(long) == 0);
