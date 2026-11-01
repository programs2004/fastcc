// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: expected expression
typedef int MissingExpression __attribute__((vector_size(+)));

// CHECK: error: 'vector_size' attribute takes one argument
typedef int MissingArgument __attribute__((vector_size()));

// CHECK: error: 'vector_size' attribute takes one argument
typedef int ExtraArgument __attribute__((vector_size(4, 8)));

// CHECK: error: vector_size attribute requires an integer constant
int size;
typedef int Nonconstant __attribute__((vector_size(size)));

// CHECK: error: vector_size attribute requires an integer constant
typedef int Noninteger __attribute__((vector_size(1.0)));

// CHECK: error: vector must have non-negative size
typedef int Negative __attribute__((vector_size(-4)));

// CHECK: error: zero vector size
typedef int Empty __attribute__((vector_size(0)));

// CHECK: error: vector size not an integral multiple of component size
typedef int Indivisible __attribute__((vector_size(7)));

// CHECK: error: vector size too large
typedef int TooLarge __attribute__((vector_size(1ULL << 34)));

// CHECK: error: invalid vector element type 'bool'
typedef bool Boolean __attribute__((vector_size(16)));

// CHECK: error: invalid vector element type 'void'
typedef void Void __attribute__((vector_size(16)));

// CHECK: error: invalid vector element type 'enum E'
enum E { E0 };
typedef enum E Enumeration __attribute__((vector_size(16)));

// CHECK: error: invalid vector element type 'struct R'
struct R { int x; };
typedef struct R Record __attribute__((vector_size(16)));

// CHECK: error: invalid vector element type 'int *'
typedef int *Pointer __attribute__((vector_size(16)));

// CHECK: error: invalid vector element type 'int[2]'
typedef int Array[2] __attribute__((vector_size(16)));

// CHECK: error: invalid vector element type 'int (void)'
typedef int Function(void) __attribute__((vector_size(16)));

// CHECK: error: '_BitInt' vector element width must be a power of 2
typedef _BitInt(24) Bitint __attribute__((vector_size(12)));

typedef int I __attribute__((vector_size(16)));
typedef int I2 __attribute__((vector_size(8)));
typedef float F __attribute__((vector_size(16)));

// CHECK: error: initializing 'I' with an expression of incompatible type 'int'
I scalar_initializer = 1;

// CHECK: error: initialization of non-aggregate type 'I' with a designated initializer list
I designated_initializer = {[1] = 2};

// CHECK: warning: excess elements in vector initializer
I excessive_initializer = {1, 2, 3, 4, 5};

// CHECK: error: invalid vector element type 'I'
typedef I Nested __attribute__((vector_size(32)));

void bad_operations(I a, I b, I2 small, F floats)
{
    // CHECK: error: initializing 'int' with an expression of incompatible type 'I'
    int scalar_from_vector = a;

    // CHECK: error: initializing 'int' with an expression of incompatible type 'I'
    int braced_scalar_from_vector = {a};

    // CHECK: error: initializing 'I' with an expression of incompatible type 'I2'
    I different_size = small;

    // CHECK: error: assigning to 'I' from incompatible type 'int'
    a = 1;

    // CHECK: error: assigning to 'I' from incompatible type 'I2'
    a = small;

    // CHECK: error: assigning to 'int' from incompatible type 'I'
    scalar_from_vector = a;

    // CHECK: error: initializing 'long long' with an expression of incompatible type 'I2'
    long long same_size_scalar = small;

    // CHECK: error: assigning to 'long long' from incompatible type 'I2'
    same_size_scalar = small;

    // CHECK: error: invalid argument type 'F' to unary expression
    ~floats;

    // CHECK: error: invalid argument type 'I' to unary expression
    !a;

    // CHECK: error: cannot increment value of type 'I'
    ++a;

    // CHECK: error: cannot decrement value of type 'I'
    a--;

    // CHECK: error: used type 'I' where arithmetic or pointer type is required
    a ? a : b;

    // CHECK: error: array subscript is not an integer
    a[1.0];

    // CHECK: error: subscripted value is not an array, pointer, or vector
    1[a];

    // CHECK: error: invalid conversion between vector type 'I' and integer type 'int' of different size
    (I)1;

    // CHECK: error: invalid conversion between vector type 'I' and integer type 'long long' of different size
    (I)1LL;

    // CHECK: error: invalid conversion between vector type 'I' and scalar type 'double'
    (I)1.0;

    // CHECK: error: invalid conversion between vector type 'I' and 'I2' of different size
    (I)small;

    // CHECK: error: invalid conversion between vector type 'I' and integer type 'int' of different size
    (int)a;

    // CHECK: error: invalid conversion between vector type 'I' and scalar type 'double'
    (double)a;
}

void take_vector(I);

void bad_vector_argument(I2 small)
{
    // CHECK: error: passing 'I2' to parameter of incompatible type 'I'
    take_vector(small);
}

I bad_vector_return(I2 small)
{
    // CHECK: error: returning 'I2' from a function with incompatible result type 'I'
    return small;
}

// CHECK: error: incompatible pointer to integer conversion initializing 'int' with an expression of type 'int *'
I bad_element = {1, (int *)0};

// CHECK: error: invalid conversion between vector type 'I' and 'I3' of different size
typedef int I3 __attribute__((vector_size(12)));
I3 padded_vector = {1, 2, 3};
I padded_cast = (I)padded_vector;

I make_vector(void);

void bad_vector_elements(I a)
{
    register I r;

    // CHECK: error: address of vector element requested
    (void)&a[0];

    // CHECK: error: address of vector element requested
    (void)&(a[1]);

    // CHECK: error: address of vector element requested
    (void)&r[0];

    // CHECK: error: address of vector element requested
    (void)__builtin_addressof(a[2]);

    // CHECK: error: expression is not assignable
    make_vector()[0] = 1;

    // CHECK: error: cannot take the address of an rvalue of type 'int'
    (void)&make_vector()[0];
}

typedef char C16 __attribute__((vector_size(16)));
typedef short S4 __attribute__((vector_size(8)));

typedef float F2 __attribute__((vector_size(8)));

void bad_binary_operations(I a, I2 small, F floats, F2 floats2, C16 chars, S4 shorts, int i, long long wide,
                           double real, int *pointer, struct R record, _Complex float complex)
{
    // CHECK: error: cannot convert between vector type 'I2' and vector type 'I' as implicit conversion would cause truncation
    a + small;

    // CHECK: error: cannot convert between scalar type 'long long' and vector type 'I' as implicit conversion would cause truncation
    a * wide;

    // CHECK: error: cannot convert between scalar type 'double' and vector type 'I' as implicit conversion would cause truncation
    a - 1.0;

    // CHECK: error: cannot convert between scalar type 'int' and vector type 'F' as implicit conversion would cause truncation
    floats / i;

    // CHECK: error: cannot convert between scalar type 'int' and vector type 'C16' as implicit conversion would cause truncation
    chars + 300;

    // CHECK: error: cannot convert between scalar type 'enum E' and vector type 'I' as implicit conversion would cause truncation
    a + (enum E)i;

    // CHECK: error: cannot convert between vector and non-scalar values ('I' and 'int *')
    a + pointer;

    // CHECK: error: cannot convert between vector and non-scalar values ('struct R' and 'I')
    record - a;

    // CHECK: error: cannot convert between vector and non-scalar values ('F' and '_Complex float')
    floats + complex;

    // CHECK: error: cannot convert between vector and non-scalar values ('F2' and '_Complex float')
    floats2 + complex;

    // CHECK: error: invalid operands to binary expression ('F' and 'int')
    floats % 2;

    // CHECK: error: invalid operands to binary expression ('I' and 'F')
    a ^ floats;

    // CHECK: error: used type 'F' where integer is required
    floats << 1;

    // CHECK: error: used type 'double' where integer is required
    a << real;

    // CHECK: error: vector operands do not have the same number of elements ('I' and 'I2')
    a << small;

    // CHECK: error: vector operands do not have the same elements sizes ('I' and 'S4')
    a >> shorts;

    // CHECK: error: cannot convert between vector and non-scalar values ('I' and 'nullptr_t')
    a == nullptr;

    // CHECK: error: cannot convert between vector type 'I2' and vector type 'I' as implicit conversion would cause truncation
    a < small;

    // CHECK: error: logical expression with vector types 'I' and 'I' is only supported in C++
    a && a;

    // CHECK: error: logical expression with vector type 'I' and non-vector type 'int' is only supported in C++
    i || a;

    // CHECK: error: cannot convert between scalar type 'double' and vector type 'I' as implicit conversion would cause truncation
    // CHECK: error: invalid operands to binary expression ('I' and 'double')
    a && real;

    // CHECK: error: cannot convert between vector type 'I2' and vector type 'I' as implicit conversion would cause truncation
    i ? a : small;

    // CHECK: error: cannot convert between vector and non-scalar values ('I' and 'int *')
    i ? a : pointer;
}
