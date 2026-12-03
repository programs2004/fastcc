// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: expected parameter declarator
// CHECK: error: expected ')'
int a( ;

// CHECK: error: expected ')'
int b(int ;

// CHECK: error: C requires a comma prior to the ellipsis in a variadic function type
int c(int ...);

// CHECK: error: C requires a comma prior to the ellipsis in a variadic function type
int d(int a...);

// CHECK: error: expected ')'
int e(int, ... ;

// CHECK: error: 'void' must be the first and only parameter if specified
void f(int, void);

// CHECK: error: 'void' must be the first and only parameter if specified
void g(void, int);

// CHECK: error: 'void' must be the first and only parameter if specified
void h(void, ...);

// CHECK: error: argument may not have 'void' type
void i(void a);

// CHECK: error: 'auto' not allowed in function return type
auto j(void);

// CHECK: error: 'auto' not allowed in function prototype
void k(auto);

// CHECK: error: illegal storage class on function
constexpr void l(void);

// CHECK: error: invalid storage class specifier in function declarator
void m(constexpr int);

// CHECK: error: invalid storage class specifier in function declarator
void n(auto int);

// CHECK: error: invalid storage class specifier in function declarator
void o(extern int);

// CHECK: error: invalid storage class specifier in function declarator
void p(static int);

// CHECK: error: invalid storage class specifier in function declarator
void q(typedef int);

// CHECK: error: illegal storage class on function
register void r(void);

// CHECK: error: function cannot return array type 'int[1]'
int s(void)[1];

// CHECK: error: function cannot return function type 'void (void)'
void t(void)(void);

// CHECK: error: variable length arrays are not supported for the current target
// CHECK: error: variable length arrays are not supported for the current target
void vla_parameter(int n, int arr[n][n]);
