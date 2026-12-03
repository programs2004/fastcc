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

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length array declaration not allowed at file scope
int g15[n];

// CHECK: error: variable length arrays are not supported for the current target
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

    // CHECK: error: variable length arrays are not supported for the current target
    // CHECK: error: variable length array declaration cannot have 'static' storage duration
    static int a[n];

    // CHECK: error: variable length arrays are not supported for the current target
    // CHECK: error: variable length array declaration cannot have 'extern' linkage
    extern int b[n];

    // CHECK: error: variable length arrays are not supported for the current target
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

// CHECK: error: variable length arrays are not supported for the current target
void invalid_vla_typedef_storage(int size)
{
    typedef int VLA[size];

    // CHECK: error: variable length array declaration cannot have 'static' storage duration
    static VLA static_array;

    // CHECK: error: variable length array declaration cannot have 'extern' linkage
    extern VLA extern_array;
}

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length array declaration not allowed at file scope
int g19[2][n];

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length array declaration not allowed at file scope
typedef int g20[2][n];

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length array declaration cannot have 'static' storage duration
void static_vla_element(int size)
{
    static int a[2][size];
}

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length array declaration cannot have 'extern' linkage
void extern_vla_element(int size)
{
    extern int a[2][size];
}

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variably modified type declaration cannot have 'extern' linkage
void extern_vla_return(int size)
{
    extern int (*(*a)(void))[size];
}

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variably modified type declaration cannot have 'extern' linkage
void extern_vla_atomic(int size)
{
    extern _Atomic(int (*)[size]) a;
}

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variably modified type declaration not allowed at file scope
int (*g21)[n];

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variably modified type declaration not allowed at file scope
typedef int (*g22)[n];

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variably modified type declaration not allowed at file scope
typeof(int[n]) *g23;

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: function declaration cannot have variably modified type
int (*g24(void))[n];

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: function declaration cannot have variably modified type
void block_function_return(int size)
{
    int (*f(void))[size];
}

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable-sized object may not be initialized
void vla_list_init(int size)
{
    int a[size] = {1};
}

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable-sized object may not be initialized
void vla_scalar_init(int size)
{
    int a[size] = 1;
}

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable-sized object may not be initialized
void vla_string_init(int size)
{
    char a[size] = "x";
}

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable-sized object may not be initialized
void vla_braced_string_init(int size)
{
    char a[size] = {"x"};
}

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable-sized object may not be initialized
void vla_element_init(int size)
{
    int a[2][size] = {{1}};
}

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: compound literal cannot be of variable-length array type
void vla_compound_literal(int size)
{
    int *p = (int[size]){1};
}

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: compound literal cannot be of variable-length array type
void vla_empty_compound_literal(int size)
{
    int *p = (int[size]){};
}

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length array declaration not allowed at file scope
int g25[n] = {1, 2};

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variably modified type declaration not allowed at file scope
int (*g26)[n] = 0;

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length array declaration cannot have 'static' storage duration
void static_vla_init(int size)
{
    static int a[size] = {1};
}

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length array declaration cannot have 'extern' linkage
void extern_vla_init(int size)
{
    extern int a[size] = {1};
}

extern int m;

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
void fcompat(void)
{
    int a[n][6][m];
    int (*p)[4][n + 1];
    int c[n][n][6][m];
    int (*r)[n][n][n + 1];

    r = c;
}

int B[100];

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
void fvla(int m, int C[m][m]);

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
void fvla(int m, int C[m][m])
{
    typedef int VLA[m][m];

    int D[m];
    int (*s)[m];
    static int (*q)[m] = &B;
}

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
void proto_star(int a[*]);
void proto_ptr_star(int (*a)[*]);
void proto_star_element(int a[][*]);
void proto_star_operand(int size, int a[size * 2]);
void proto_vla(int n, int a[n]);
void proto_ptr_vla(int n, int (*a)[n]);
void def_vla(int n, int a[n]);

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
void vla_element_size(int size)
{
    int zero[0][size];
    int negative[-1][size];
}

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
void vla_empty_init(int size)
{
    int a[size] = {};
    int b[2][size] = {};
    int (*p)[size] = nullptr;
}

// CHECK: error: variable length arrays are not supported for the current target
void vla_function_pointer(int size)
{
    int (*(*f)(void))[size];
}
