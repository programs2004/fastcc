// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: 'inline' can only appear on functions
inline int a;

// CHECK: error: 'inline' can only appear on functions
int f(inline int);

static int b, c(void);

// CHECK: error: 'main' is not allowed to be declared inline
inline int main(void)
{
    // CHECK: warning: using static variable 'b' in an inline function with external linkage is a C2y extension
    // CHECK: warning: using static function 'c' in an inline function with external linkage is a C2y extension
    return b + c();
}
