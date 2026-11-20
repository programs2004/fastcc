// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

void a();

void a(void);

void f(double (*restrict a)[5]);

void f(double a[restrict][5]);

void f(double a[restrict 3][5]);

void f(double a[restrict static 3][5]);

void g(int n, int arr[n][n]);

int f_array(int a[3]);

int f_fn(int g(void));

int f_var(int a, ...);

int f_unnamed(int, int);

int arr_unsized(int a[]);

int arr_static(int a[static 3]);

int arr_restrict(int a[restrict 3]);

int arr_static_restrict(int a[restrict static 3]);

int arr_2d(int a[2][3]);

int call_unary(int op(int), int x);

int call_binary(int op(int, int), int x, int y);

int call_binary_ptr(int (*op)(int, int), int x, int y);
