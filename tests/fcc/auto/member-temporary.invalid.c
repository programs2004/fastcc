// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

struct Const {
    const long value;
};

struct Outer {
    long scalar;
    int array[2];
    const long constant;
    struct Const record;
};

struct Outer make(void);

void invalid_member_temporary(int *pointer, struct Const record)
{
    // CHECK: error: expression is not assignable
    make().scalar = 1;

    // CHECK: error: expression is not assignable
    make().scalar += 1;

    // CHECK: error: expression is not assignable
    make().scalar++;

    // CHECK: error: expression is not assignable
    --make().scalar;

    // CHECK: error: expression is not assignable
    make().array = pointer;

    // CHECK: error: expression is not assignable
    make().constant = 1;

    // CHECK: error: expression is not assignable
    make().record = record;

    // CHECK: error: expression is not assignable
    (pointer++, make()).scalar = 1;

    // CHECK: error: cannot take the address of an rvalue of type 'long'
    long *address = &make().scalar;
}
