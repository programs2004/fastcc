// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

struct Incomplete;
typedef int A3[3];
typedef void F(void);

struct S {
    int m;
};

// CHECK: error: _Atomic cannot be applied to incomplete type 'void'
_Atomic(void) atomic_void;

// CHECK: error: _Atomic cannot be applied to incomplete type 'struct Incomplete'
_Atomic(struct Incomplete) atomic_incomplete;

// CHECK: error: _Atomic cannot be applied to incomplete type 'int[]'
_Atomic(int[]) atomic_incomplete_array;

// CHECK: error: _Atomic cannot be applied to array type 'int[3]'
_Atomic(int[3]) atomic_array;

// CHECK: error: _Atomic cannot be applied to array type 'A3'
_Atomic A3 atomic_array_qualifier;

// CHECK: error: _Atomic cannot be applied to function type 'F'
_Atomic(F) atomic_function;

// CHECK: error: _Atomic cannot be applied to atomic type '_Atomic(int)'
_Atomic(_Atomic(int)) atomic_atomic;

// CHECK: error: _Atomic cannot be applied to qualified type 'const int'
_Atomic(const int) atomic_qualified;

// CHECK: error: _Atomic cannot be applied to integer type '_BitInt(32)'
_Atomic(_BitInt(32)) atomic_bitint;

// CHECK: error: restrict requires a pointer or reference ('_Atomic(int *)' is invalid)
int *_Atomic restrict atomic_restrict;

// CHECK: error: type qualifier used in array declarator outside of function prototype
int atomic_index[_Atomic 3];

// CHECK: error: bit-field 'x' has non-integral type '_Atomic(int)'
struct AtomicBitField {
    _Atomic int x : 3;
};

// CHECK: error: illegal initializer type '_Atomic(int)'
_Atomic int atomic_braces = {1};

// CHECK: error: accessing a member of an atomic structure or union is undefined behavior
int member(_Atomic struct S *s)
{
    return s->m;
}

// CHECK: error: cannot increment value of type 'struct S'
void increment_struct(_Atomic struct S s)
{
    s++;
}

// CHECK: error: invalid operands to binary expression ('_Atomic(int *)' and 'int')
void add_pointer(_Atomic(int *) p)
{
    p += 1;
}

// CHECK: error: invalid operands to binary expression ('_Atomic(int *)' and 'int *')
void subtract_pointer(_Atomic(int *) p, int *q)
{
    p -= q;
}

// CHECK: error: invalid operands to binary expression ('_Atomic(int)' and 'int *')
void add_to_integer(_Atomic int x, int *q)
{
    x += q;
}

// CHECK: error: invalid operands to binary expression ('_Atomic(float)' and 'int')
void remainder_float(_Atomic float f)
{
    f %= 2;
}

// CHECK: error: cannot assign to variable 'c' with const-qualified type 'const _Atomic(int)'
void assign_const(void)
{
    const _Atomic int c = 1;
    c = 2;
}

// CHECK: error: incompatible pointer to integer conversion initializing '_Atomic(int)' with an expression of type 'int *'
void init_pointer(int *q)
{
    _Atomic int x = q;
}

// CHECK: error: incompatible pointer to integer conversion assigning to '_Atomic(int)' from 'int *'
void assign_pointer(_Atomic int x, int *q)
{
    x = q;
}

// CHECK: error: incompatible integer to pointer conversion assigning to '_Atomic(int *)' from 'int'
void assign_integer(_Atomic(int *) p, int i)
{
    p = i;
}

void take(_Atomic int);

// CHECK: error: incompatible pointer to integer conversion passing 'int *' to parameter of type '_Atomic(int)'
void pass_pointer(int *q)
{
    take(q);
}

// CHECK: error: called object type 'int' is not a function or function pointer
void call_atomic(_Atomic int x)
{
    x();
}

_Atomic int atomic_result(void);
void variadic(int, ...);

// CHECK: error: initializing 'int' with an expression of incompatible type '_Atomic(int)'
void init_from_result(void)
{
    int x = atomic_result();
}

// CHECK: error: cannot pass object of non-POD type '_Atomic(int)' through variadic function; call will abort at runtime
void pass_result(void)
{
    variadic(1, atomic_result());
}
