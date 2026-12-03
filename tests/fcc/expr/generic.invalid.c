// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

int main(void)
{
    // CHECK: error: expected '('
    _Generic;

    // CHECK: error: expected expression
    _Generic( ;

    // CHECK: error: expected ','
    _Generic(0 ;

    // CHECK: error: expected a type
    _Generic(0, ;

    // CHECK: error: expected ':'
    _Generic(0, int ;

    // CHECK: error: expected expression
    _Generic(0, int: ;

    // CHECK: error: expected ')'
    _Generic(0, int: 1;

    // CHECK: error: expected ';' after expression
    _Generic(0, int: 1)

    // CHECK: error: duplicate default generic association
    _Generic(0, default: 1, default: 2);

    // CHECK: error: type 'void (void)' in generic association not an object type
    _Generic(0, void(): 1);

    // CHECK: warning: incomplete type 'struct T' in a '_Generic' association is a C2y extension
    // CHECK: error: controlling expression type 'int' not compatible with any generic association type
    _Generic(0, struct T: 1);

    // CHECK: error: variable length arrays are not supported for the current target
    // CHECK: error: type 'int[n]' in generic association is a variably modified type
    int n;
    _Generic(0, int[n]: 1);

    // CHECK: error: variable length arrays are not supported for the current target
    // CHECK: error: type 'int (*(*)(void))[n]' in generic association is a variably modified type
    _Generic(0, int (*(*)(void))[n]: 1);

    // CHECK: error: variable length arrays are not supported for the current target
    // CHECK: error: type '_Atomic(int (*)[n])' in generic association is a variably modified type
    _Generic(0, _Atomic(int (*)[n]): 1);

    // CHECK: error: type 'int' in generic association compatible with previously specified type 'int'
    _Generic(0, int: 1, int: 2);

    // CHECK: error: type 'void (*)(void)' in generic association compatible with previously specified type 'void (*)(void)'
    _Generic(0, void (*)(): 0, void (*)(void): 0);

    // CHECK: error: controlling expression type 'int' not compatible with any generic association type
    _Generic(0, double: 1);

    // CHECK: error: controlling expression type 'int' not compatible with any generic association type
    _Generic(0, char: 0, short: 0, long: 0);
}
