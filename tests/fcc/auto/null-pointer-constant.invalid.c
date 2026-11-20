// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

void take_pointer(int *);
void take_integer(int);

// CHECK: error: incompatible integer to pointer conversion initializing 'int *' with an expression of type 'int'
int *bad_global = 1;
const int not_a_named_constant = 0;

// CHECK: error: incompatible pointer to integer conversion initializing 'int' with an expression of type 'int *'
int bad_global_pointer_to_integer = (int *)0;

// CHECK: error: incompatible integer to pointer conversion initializing 'int *' with an expression of type 'const int'
int *bad_const_global = not_a_named_constant;

// CHECK: error: initializing 'typeof (nullptr)' with an expression of incompatible type 'const void *'
typeof(nullptr) qualified_void_null = (const void *)0;

// CHECK: error: initializing 'typeof (nullptr)' with an expression of incompatible type 'void *'
typeof(nullptr) nested_void_null = (void *)(void *)0;

// CHECK: error: static assertion failed due to requirement 'nullptr'
static_assert(nullptr);

void invalid_nullptr_case(void)
{
    // CHECK: error: integer constant expression must have integer type, not 'nullptr_t'
    switch (0) {
    case nullptr:
        break;
    }
}

void invalid_null_pointer_constants(int *p)
{
    int one = 1;

    // CHECK: error: incompatible integer to pointer conversion initializing 'int *' with an expression of type 'int'
    int *bad_local = one;

    // CHECK: error: incompatible integer to pointer conversion assigning to 'int *' from 'int'
    p = one;

    // CHECK: error: incompatible integer to pointer conversion passing 'int' to parameter of type 'int *'
    take_pointer(one);

    // CHECK: error: incompatible pointer to integer conversion initializing 'int' with an expression of type 'int *'
    int bad_pointer_to_integer = p;

    // CHECK: error: incompatible pointer to integer conversion assigning to 'int' from 'int *'
    int bad_pointer_to_integer_assign;
    bad_pointer_to_integer_assign = p;

    // CHECK: error: incompatible pointer to integer conversion passing 'int *' to parameter of type 'int'
    take_integer(p);

    // CHECK: error: initializing 'typeof (nullptr)' with an expression of incompatible type 'int *'
    typeof(nullptr) bad_nullptr = (int *)0;

    // CHECK: error: initializing 'typeof (nullptr)' with an expression of incompatible type 'int *'
    typeof(nullptr) bad_braced_nullptr = {(int *)0};

    // CHECK: error: non-pointer operand type 'int' incompatible with nullptr
    (void)(p ? 1 : nullptr);
}

// CHECK: error: incompatible integer to pointer conversion returning 'int' from a function with result type 'int *'
int *invalid_return(void)
{
    return 1;
}

// CHECK: error: incompatible pointer to integer conversion returning 'int *' from a function with result type 'int'
int invalid_pointer_to_integer_return(int *p)
{
    return p;
}

void invalid_nullptr_cast(void)
{
    // CHECK: error: cannot cast an object of type 'int' to 'nullptr_t'
    (typeof(nullptr))1;
}

void function(void);

void decayed_operands(void)
{
    int array[2];

    // CHECK: error: incompatible pointer to integer conversion initializing 'int' with an expression of type 'int[2]'
    int from_array = array;

    // CHECK: error: incompatible pointer to integer conversion initializing 'int' with an expression of type 'int[2]'
    int from_braced_array = {array};

    // CHECK: error: incompatible pointer to integer conversion initializing 'int' with an expression of type 'void (void)'
    int from_function = function;

    // CHECK: error: incompatible pointer to integer conversion passing 'int[2]' to parameter of type 'int'
    take_integer(array);

    // CHECK: error: incompatible pointer to integer conversion passing 'void (void)' to parameter of type 'int'
    take_integer(function);
}
