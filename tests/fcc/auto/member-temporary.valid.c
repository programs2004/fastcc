// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

struct Inner {
    long value;
};

struct Outer {
    struct Inner inner;
    long scalar;
};

struct Outer make(void);
long take(struct Inner inner);

long call_member(void)
{
    return take(make().inner);
}

long nested_member(void)
{
    return (make().inner).value;
}

static_assert(_Generic(make().inner, struct Inner: 1, default: 0));
static_assert(_Generic((make().inner).value, long: 1, default: 0));
