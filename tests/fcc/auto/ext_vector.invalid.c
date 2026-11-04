// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

// CHECK: error: expected expression
typedef float MissingExpression __attribute__((ext_vector_type(+)));

// CHECK: error: 'ext_vector_type' attribute takes one argument
// CHECK: error: 'ext_vector_type' attribute takes one argument
typedef float MissingParens __attribute__((ext_vector_type));

// CHECK: error: 'ext_vector_type' attribute takes one argument
// CHECK: error: 'ext_vector_type' attribute takes one argument
typedef float MissingArgument __attribute__((ext_vector_type()));

// CHECK: error: '__ext_vector_type__' attribute takes one argument
// CHECK: error: '__ext_vector_type__' attribute takes one argument
typedef float ExtraArgument __attribute__((__ext_vector_type__(2, 4)));

// CHECK: error: ext_vector_type attribute requires an integer constant
int count;
typedef float Nonconstant __attribute__((ext_vector_type(count)));

// CHECK: error: ext_vector_type attribute requires an integer constant
typedef float Noninteger __attribute__((ext_vector_type(2.0)));

// CHECK: error: vector must have non-negative size
typedef float Negative __attribute__((ext_vector_type(-1)));

// CHECK: error: zero vector size
typedef float Empty __attribute__((ext_vector_type(0)));

// CHECK: error: vector size too large
typedef float TooLarge __attribute__((ext_vector_type(1ULL << 32)));

// CHECK: error: invalid vector element type 'void'
typedef void Void __attribute__((ext_vector_type(4)));

// CHECK: error: invalid vector element type 'struct R'
struct R { int x; };
typedef struct R Record __attribute__((ext_vector_type(4)));

// CHECK: error: invalid vector element type 'int *'
typedef int *Pointer __attribute__((ext_vector_type(4)));

// CHECK: error: invalid vector element type 'float[2]'
typedef float Array[2] __attribute__((ext_vector_type(4)));

// CHECK: error: invalid vector element type 'int (void)'
typedef int Function(void) __attribute__((ext_vector_type(4)));

// CHECK: error: invalid vector element type '_Complex float'
typedef _Complex float Complex __attribute__((ext_vector_type(4)));

// CHECK: error: '_BitInt' vector element width must be a power of 2
typedef _BitInt(24) Bitint __attribute__((ext_vector_type(4)));

typedef float float4 __attribute__((ext_vector_type(4)));
typedef float float2 __attribute__((ext_vector_type(2)));
typedef double double2 __attribute__((ext_vector_type(2)));
typedef int int4 __attribute__((ext_vector_type(4)));
typedef int int2 __attribute__((ext_vector_type(2)));
typedef int int1 __attribute__((ext_vector_type(1)));
typedef unsigned uint4 __attribute__((ext_vector_type(4)));
typedef char char4 __attribute__((ext_vector_type(4)));
typedef bool bool4 __attribute__((ext_vector_type(4)));
typedef int GV __attribute__((vector_size(16)));
typedef int GV2 __attribute__((vector_size(8)));

// CHECK: error: invalid vector element type 'float4'
typedef float4 Nested __attribute__((ext_vector_type(2)));

// CHECK: error: invalid vector element type 'float __attribute__((ext_vector_type(4)))'
typedef float Twice __attribute__((ext_vector_type(4))) __attribute__((ext_vector_type(2)));

// CHECK: error: invalid vector element type 'GV'
typedef GV GNUElement __attribute__((ext_vector_type(2)));

// CHECK: error: invalid vector element type 'float4'
typedef float4 GNUOfExt __attribute__((vector_size(32)));

// CHECK: error: initializing 'float4' with an expression of incompatible type 'int4'
float4 different_element = (int4){};

// CHECK: error: initializing 'float4' with an expression of incompatible type 'float2'
float4 different_count = (float2){};

// CHECK: error: initializing 'float' with an expression of incompatible type 'float2'
float4 vector_element = {1, (float2){}};

// CHECK: error: initializing 'int' with an expression of incompatible type 'int1'
int scalar_from_vector = (int1){};

// CHECK: error: initializing 'float4' with an expression of incompatible type 'int *'
float4 from_pointer = (int *)0;

void take_vector(float4);

float4 bad_assignments(float4 f4, int4 i4, uint4 u4, bool4 b4, double2 d2, int1 i1, int i, int *pointer,
                       struct R record)
{
    // CHECK: error: assigning to 'float4' from incompatible type 'int4'
    f4 = i4;

    // CHECK: error: assigning to 'float4' from incompatible type 'double2'
    f4 = d2;

    // CHECK: error: assigning to 'float4' from incompatible type 'int *'
    f4 = pointer;

    // CHECK: error: assigning to 'float4' from incompatible type 'struct R'
    f4 = record;

    // CHECK: error: assigning to 'bool4' from incompatible type 'float4'
    b4 = f4;

    // CHECK: error: assigning to 'int4' from incompatible type 'bool4'
    i4 = b4;

    // CHECK: error: assigning to 'int' from incompatible type 'int1'
    i = i1;

    // CHECK: error: assigning to 'int' from incompatible type 'int1'
    i += i1;

    // CHECK: error: passing 'int4' to parameter of incompatible type 'float4'
    take_vector(i4);

    // CHECK: error: returning 'uint4' from a function with incompatible result type 'float4'
    return u4;
}

void bad_casts(float4 f4, float2 f2, int4 i4, bool4 b4, int1 i1, double d, long long wide, int *pointer)
{
    // CHECK: error: invalid conversion between ext-vector type 'float4' and 'float2'
    (float4)f2;

    // CHECK: error: invalid conversion between ext-vector type 'int4' and 'bool4'
    (int4)b4;

    // CHECK: error: invalid conversion between vector type 'float4' and scalar type 'int *'
    (float4)pointer;

    // CHECK: error: invalid conversion between vector type 'int1' and integer type 'int' of different size
    (int)i1;

    // CHECK: error: invalid conversion between vector type 'float2' and integer type 'long long' of different size
    (long long)f2;

    // CHECK: error: invalid conversion between vector type 'float2' and scalar type 'double'
    (double)f2;

    // CHECK: error: invalid conversion between vector type 'float2' and scalar type 'int *'
    (int *)f2;

    // CHECK: error: invalid conversion between vector type 'GV2' and 'float4' of different size
    (GV2)f4;
}

void bad_unary_operations(float4 f4, bool4 b4)
{
    // CHECK: error: invalid argument type 'float4' to unary expression
    ~f4;

    // CHECK: error: cannot increment value of type 'float4'
    f4++;

    // CHECK: error: cannot decrement value of type 'bool4'
    --b4;
}

void bad_binary_operations(float4 f4, float2 f2, int4 i4, int2 i2, bool4 b4, char4 c4, GV g, int i, float f,
                           int *pointer, struct R record, _Complex float complex)
{
    // CHECK: error: cannot convert between vector values of different size ('float4' and 'float2')
    f4 + f2;

    // CHECK: error: cannot convert between vector values of different size ('int4' and 'float')
    i4 * f;

    // CHECK: error: cannot convert between vector values of different size ('float' and 'int4')
    f - i4;

    // CHECK: error: cannot convert between vector type 'int2' and vector type 'GV' as implicit conversion would cause truncation
    g / i2;

    // CHECK: error: cannot convert between vector type 'GV' and vector type 'int2' as implicit conversion would cause truncation
    i2 + g;

    // CHECK: error: cannot convert between vector and non-scalar values ('int4' and 'int *')
    i4 + pointer;

    // CHECK: error: cannot convert between vector and non-scalar values ('struct R' and 'int4')
    record - i4;

    // CHECK: error: cannot convert between vector and non-scalar values ('float4' and '_Complex float')
    f4 * complex;

    // CHECK: error: invalid operands to binary expression ('float4' and 'float4')
    f4 % f4;

    // CHECK: error: invalid operands to binary expression ('float4' and 'int')
    f4 & 1;

    // CHECK: error: invalid operands to binary expression ('bool4' and 'bool4')
    b4 + b4;

    // CHECK: error: invalid operands to binary expression ('bool4' and 'int')
    b4 - 1;

    // CHECK: error: invalid operands to binary expression ('int' and 'bool4')
    1 * b4;

    // CHECK: error: invalid operands to binary expression ('bool4' and 'bool4')
    b4 / b4;

    // CHECK: error: invalid operands to binary expression ('bool4' and 'int')
    b4 % 2;

    // CHECK: error: cannot convert between vector values of different size ('bool4' and 'int4')
    b4 | i4;

    // CHECK: error: invalid operands to binary expression ('bool4' and 'int')
    b4 << 1;

    // CHECK: error: invalid operands to binary expression ('int4' and 'bool4')
    i4 >> b4;

    // CHECK: error: used type 'float4' where integer is required
    f4 << 1;

    // CHECK: error: used type 'double' where integer is required
    c4 << 1.0;

    // CHECK: error: vector operands do not have the same number of elements ('int4' and 'int2')
    i4 << i2;

    // CHECK: error: vector operands do not have the same elements sizes ('int4' and 'char4')
    i4 << c4;

    // CHECK: error: cannot convert between vector values of different size ('float4' and 'float2')
    f4 < f2;

    // CHECK: error: invalid operands to binary expression ('bool4' and 'bool4')
    b4 && b4;

    // CHECK: error: invalid operands to binary expression ('int' and 'bool4')
    i || b4;

    // CHECK: error: cannot convert between vector values of different size ('float4' and 'float2')
    // CHECK: error: invalid operands to binary expression ('float4' and 'float2')
    f4 && f2;

    // CHECK: error: logical expression with vector types 'GV' and 'float4' is only supported in C++
    g || f4;
}

void bad_compound_assignments(float4 f4, float2 f2, int4 i4, bool4 b4, int i, float f)
{
    // CHECK: error: cannot convert between vector values of different size ('int4' and 'float')
    i4 += f;

    // CHECK: error: cannot convert between vector values of different size ('float4' and 'float2')
    f4 *= f2;

    // CHECK: error: invalid operands to binary expression ('float4' and 'int')
    f4 %= 2;

    // CHECK: error: invalid operands to binary expression ('bool4' and 'bool4')
    b4 += b4;

    // CHECK: error: cannot convert between vector values of different size ('bool4' and 'int4')
    b4 |= i4;

    // CHECK: error: invalid operands to binary expression ('int4' and 'bool4')
    i4 <<= b4;
}

void bad_conditionals(float4 f4, float2 f2, double2 d2, int4 i4, int2 i2, char4 c4, bool4 b4, GV g, int i, char c,
                      int *pointer, struct R record)
{
    // CHECK: error: used type 'float4' where floating point type is not allowed
    f4 ? f4 : f4;

    // CHECK: error: used type 'GV' where arithmetic or pointer type is required
    g ? 1 : 2;

    // CHECK: error: vector condition type 'int4' and result type 'int2' do not have the same number of elements
    i4 ? i2 : i2;

    // CHECK: error: vector condition type 'int4' and result type 'float2' do not have the same number of elements
    i4 ? f2 : f2;

    // CHECK: error: vector condition type 'char4' and result type 'float4' do not have elements of the same size
    c4 ? f4 : f4;

    // CHECK: error: vector condition type 'int4' and result type 'bool4' do not have elements of the same size
    i4 ? b4 : b4;

    // CHECK: error: vector condition type 'int4' and result type (vector of 4 'double' values) do not have elements of the same size
    i4 ? 1 : 2.0;

    // CHECK: error: vector condition type 'int4' and result type (vector of 4 'char' values) do not have elements of the same size
    i4 ? c : c;

    // CHECK: error: vector condition type 'bool4' and result type (vector of 4 'int' values) do not have elements of the same size
    b4 ? 1 : 2;

    // CHECK: error: used type 'int *' where integer or floating point type is required
    i4 ? pointer : pointer;

    // CHECK: error: used type 'struct R' where integer or floating point type is required
    i4 ? 1 : record;

    // CHECK: error: cannot convert between vector values of different size ('float4' and 'float2')
    i4 ? f4 : f2;

    // CHECK: error: invalid operands to binary expression ('bool4' and 'bool4')
    i ? b4 : b4;
}

void bad_elements(bool4 b4)
{
    // CHECK: error: address of vector element requested
    (void)&b4[0];
}
