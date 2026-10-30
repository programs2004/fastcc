// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

int n;
struct flexible { int a, b[]; };

// CHECK: error: expected expression
int g1[;

// CHECK: error: expected ']'
int g2[1;

// CHECK: warning: zero size arrays are an extension
int g3[0];

// CHECK: error: 'g4' declared as an array with a negative size
int g4[-1];

// CHECK: error: size of array has non-integer type 'double'
int g5[1.0];

// CHECK: error: array has incomplete element type 'void'
void g6[1];

// CHECK: error: array has incomplete element type 'void'
void g7(void x[]);

// CHECK: warning: 'struct flexible' may not be used as an array element due to flexible array member
struct flexible g8[1];

// CHECK: warning: 'struct flexible' may not be used as an array element due to flexible array member
void g9(struct flexible x[]);

// CHECK: error: 'g10' declared as array of functions of type 'void (void)'
void g10[1](void);

// CHECK: error: 'type name' declared as array of functions of type 'int (void)'
void g11(int[](void));

// CHECK: error: 'x' declared as array of functions of type 'int (void)'
void g12(int x[](void));

// CHECK: error: star modifier used outside of function prototype
int g13[*];

// CHECK: error: 'static' used in array declarator outside of function prototype
int g14[static 3];

// CHECK: error: variable length array declaration not allowed at file scope
int g15[n];

// CHECK: error: variable length array declaration not allowed at file scope
typedef int g16[n];

// CHECK: error: star modifier used outside of function prototype
void g17(int (*)[sizeof(int (*)[*])]);

// CHECK: error: array is too large (18446744073709551616 elements)
int g18[((unsigned __int128)1 << 64)];

int main(void)
{
    // CHECK: error: array size is negative
    sizeof(int[-1]);

    // CHECK: error: variable length array declaration cannot have 'static' storage duration
    static int a[n];

    // CHECK: error: variable length array declaration cannot have 'extern' linkage
    extern int b[n];

    // CHECK: error: variably modified type declaration cannot have 'extern' linkage
    extern int (*c)[n];
}

void test_void_ptr(void *p)
{
    // CHECK: warning: subscript of a pointer to void is a GNU extension
    p[0];
}

void test_fn_ptr(int (*p)(void))
{
    // CHECK: error: subscript of pointer to function type 'int (void)'
    p[0];
}

void test_incomplete(struct T *p)
{
    // CHECK: error: subscript of pointer to incomplete type 'struct T'
    p[0];
}

void invalid_vla_typedef_storage(int size)
{
    typedef int VLA[size];

    // CHECK: error: variable length array declaration cannot have 'static' storage duration
    static VLA static_array;

    // CHECK: error: variable length array declaration cannot have 'extern' linkage
    extern VLA extern_array;
}
