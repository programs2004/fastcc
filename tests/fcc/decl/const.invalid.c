// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: type qualifier used in array declarator outside of function prototype
int a[const];

int *func(int *)
{
    static const int a;

    // CHECK: warning: initializing 'int *' with an expression of type 'const int *' discards qualifiers
    int *b = &a;

    // CHECK: warning: assigning to 'int *' from 'const int *' discards qualifiers
    b = &a;

    // CHECK: warning: passing 'const int *' to parameter of type 'int *' discards qualifiers
    func(&a);

    // CHECK: warning: returning 'const int *' from a function with result type 'int *' discards qualifiers
    return &a;
}

struct T { const int x; };

int main(void)
{
    const int a = 0;
    struct T b = {}, c = {};

    // CHECK: error: cannot assign to variable 'a' with const-qualified type 'const int'
    a++;

    // CHECK: error: cannot assign to variable 'a' with const-qualified type 'const int'
    a = 1;

    // CHECK: error: cannot assign to variable 'b' with const-qualified data member 'x'
    b = c;

    // CHECK: error: cannot assign to non-static data member 'x' with const-qualified type 'const int'
    b.x++;

    // CHECK: error: cannot assign to non-static data member 'x' with const-qualified type 'const int'
    b.x = 1;
}

void decayed_qualifiers(void)
{
    static const int array[2];

    // CHECK: warning: initializing 'int *' with an expression of type 'const int[2]' discards qualifiers
    int *pointer = array;

    // CHECK: warning: passing 'const int[2]' to parameter of type 'int *' discards qualifiers
    func(array);
}
