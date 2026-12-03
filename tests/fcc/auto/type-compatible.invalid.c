// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

enum small { small_value };

// CHECK: error: conflicting types for 'qualified_return'
int qualified_return(void);
const int qualified_return(void);

// CHECK: error: conflicting types for 'qualified_pointee'
void qualified_pointee(int *);
void qualified_pointee(const int *);

// CHECK: error: conflicting types for 'array_size'
void array_size(int (*)[3]);
void array_size(int (*)[4]);

// CHECK: error: conflicting types for 'variadic'
void variadic(int);
void variadic(int, ...);

// CHECK: error: redeclaration of 'array_object' with a different type: 'int[4]' vs 'int[3]'
int array_object[3];
extern int array_object[4];

// CHECK: error: redefinition of 'local_object'
void local_redefinition(void)
{
    enum small local_object;
    unsigned int local_object;
}

// CHECK: warning: comparison of distinct pointer types ('int *' and 'float *')
int distinct_equality(float *pointer)
{
    int array[3];
    return array == pointer;
}

// CHECK: warning: comparison of distinct pointer types ('void *' and 'int *')
int distinct_relational(void *pointer, int *integer)
{
    return pointer < integer;
}

// CHECK: warning: ordered comparison of function pointers ('void (*)(void)' and 'void (*)(void)')
int function_relational(void (*a)(void), void (*b)(void))
{
    return a < b;
}

// CHECK: error: 'int *' and 'float *' are not pointers to compatible types
void distinct_subtraction(float *pointer)
{
    int array[3];
    (void)(array - pointer);
}

// CHECK: error: 'void *' and 'int *' are not pointers to compatible types
void void_subtraction(void *pointer, int *integer)
{
    (void)(pointer - integer);
}

// CHECK: warning: pointer type mismatch ('const int *' and 'volatile float *')
void *qualified_mismatch(int condition, const int *a, volatile float *b)
{
    return condition ? a : b;
}

// CHECK: warning: pointer type mismatch ('void *' and 'void (*)(void)')
void *function_mismatch(int condition, void *a, void (*b)(void))
{
    return condition ? a : b;
}

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: 'int (*)[3][m]' and 'int (*)[2][3]' are not pointers to compatible types
void vla_size_subtraction(int m, int (*a)[3][m], int (*b)[2][3])
{
    (void)(a - b);
}

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: warning: comparison of distinct pointer types ('int (*)[3][m]' and 'int (*)[2][m]')
int vla_size_equality(int m, int (*a)[3][m], int (*b)[2][m])
{
    return a == b;
}

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: warning: pointer type mismatch ('int (*)[m][4]' and 'int (*)[2][3]')
void *vla_element_mismatch(int condition, int m, int (*a)[m][4], int (*b)[2][3])
{
    return condition ? a : b;
}

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
void vla_redeclaration(int n, int (*a)[n]);
void vla_redeclaration(int n, int (*a)[*]);

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
void vla_constant_redeclaration(int n, int (*a)[2][n]);
void vla_constant_redeclaration(int n, int (*a)[2][3]);

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
int vla_unknown_size(int n, int m, int (*a)[n], int (*b)[m])
{
    return a == b;
}

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
int vla_same_size(int n, int (*a)[2][n], int (*b)[2][3])
{
    static_assert(_Generic(a, int (*)[2][3]: 1, default: 0));
    static_assert(!_Generic(a, int (*)[3][3]: 1, default: 0));
    return a == b;
}

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
void *vla_typeof(int n, int condition)
{
    int a[2][n];
    typeof(a) b;
    typeof(a) *p = &b;
    int (*q)[2][n] = &a;
    return condition ? p : q;
}
