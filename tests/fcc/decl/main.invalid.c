// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: warning: 'main' is not allowed to be declared variadic
int main(...);

// CHECK: error: 'main' must return 'int'
void main(void);

// CHECK: error: first parameter of 'main' (argument count) must be of type 'int'
int main(long a);

//  CHECK: error: second parameter of 'main' (argument array) must be of type 'char **'
int main(int a, int b);

// CHECK: error: third parameter of 'main' (environment) must be of type 'char **'
int main(int a, char **b, int c);

// CHECK: error: too many parameters (4) for 'main': must be 0, 2, or 3
int main(int a, char **b, char **c, int d);
