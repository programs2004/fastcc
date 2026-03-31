// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: '_Noreturn' can only appear on functions
_Noreturn int a;

// CHECK: error: '_Noreturn' can only appear on functions
int f(_Noreturn int);

// CHECK: warning: 'main' is not allowed to be declared _Noreturn
_Noreturn int main(void)
{
}
