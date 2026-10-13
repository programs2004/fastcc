// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: '_Complex bool' is invalid
_Complex bool invalid_bool;

// CHECK: error: '_Complex void' is invalid
// CHECK: error: variable has incomplete type 'void'
void _Complex invalid_void;

// CHECK: error: '_Complex _BitInt' is invalid
_Complex _BitInt(24) invalid_bitint;

// CHECK: warning: plain '_Complex' requires a type specifier; assuming '_Complex double'
_Complex inferred;

void invalid_operands(_Complex double a, _Complex double b, void *p)
{
    // CHECK: error: invalid operands to binary expression ('_Complex double' and '_Complex double')
    (void)(a < b);

    // CHECK: error: invalid operands to binary expression ('_Complex double' and '_Complex double')
    (void)(a % b);

    // CHECK: error: invalid operands to binary expression ('_Complex double' and '_Complex double')
    (void)(a & b);

    // CHECK: error: operand of type '_Complex double' cannot be cast to a pointer type
    (void)(void *)a;

    // CHECK: error: pointer cannot be cast to type '_Complex double'
    (void)(_Complex double)p;
}
