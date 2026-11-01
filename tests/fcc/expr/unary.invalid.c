// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

int main(void)
{
    register int a;
    register int b[1];
    struct { int x : 1; } c;

    // CHECK: error: address of register variable requested
    (void)&a;

    // CHECK: error: address of register variable requested
    (void)&b[0];

    // CHECK: error: address of bit-field requested
    (void)&c.x;
}

struct S { int x; };
union U { int x; };
void function(void);

void increment_decrement(struct S s, union U u, const struct S cs, typeof(nullptr) null)
{
    int array[2];

    // CHECK: error: cannot increment value of type 'struct S'
    s++;

    // CHECK: error: cannot decrement value of type 'union U'
    --u;

    // CHECK: error: cannot increment value of type 'const struct S'
    ++cs;

    // CHECK: error: cannot decrement value of type 'int[2]'
    array--;

    // CHECK: error: cannot increment value of type 'void (void)'
    function++;

    // CHECK: error: cannot decrement value of type 'typeof (nullptr)'
    null--;
}
