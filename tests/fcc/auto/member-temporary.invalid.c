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

typedef const struct Outer ConstOuter;
typedef const int ConstInt;

void invalid_typedef_qualifiers(ConstOuter *object, ConstInt *source, int *destination)
{
    // CHECK: warning: initializing 'long *' with an expression of type 'const long *' discards qualifiers
    long *member = &object->scalar;

    // CHECK: error: cannot assign to non-static data member 'value' with const-qualified type 'const long'
    object->record.value = 2;

    // CHECK: warning: assigning to 'int *' from 'ConstInt *' discards qualifiers
    destination = source;
}
