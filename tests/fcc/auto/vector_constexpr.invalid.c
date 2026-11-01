// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

typedef int I __attribute__((vector_size(16)));
typedef unsigned U __attribute__((vector_size(16)));
typedef _BitInt(32) Bits __attribute__((vector_size(16)));

constexpr I a = {1, 2, 3, 4};

// CHECK: error: constexpr variable 'negative_index' must be initialized by a constant expression
constexpr int negative_index = a[-1];

// CHECK: error: constexpr variable 'excessive_index' must be initialized by a constant expression
constexpr int excessive_index = a[4];

// CHECK: error: constexpr variable 'vector_to_scalar' must be initialized by a constant expression
constexpr unsigned __int128 vector_to_scalar = (unsigned __int128)a;

// CHECK: error: constexpr variable 'to_bitint' must be initialized by a constant expression
constexpr Bits to_bitint = a;

void nonconstant(I vector, int scalar, int index)
{
    // CHECK: error: constexpr variable 'elements' must be initialized by a constant expression
    constexpr I elements = {scalar};

    // CHECK: error: constexpr variable 'cast' must be initialized by a constant expression
    constexpr U cast = (U)vector;

    // CHECK: error: constexpr variable 'lane_index' must be initialized by a constant expression
    constexpr int lane_index = ((I){1})[index];

    // CHECK: error: constexpr variable 'lane_vector' must be initialized by a constant expression
    constexpr int lane_vector = vector[0];

    // CHECK: error: constexpr variable 'unary' must be initialized by a constant expression
    constexpr I unary = -((I){scalar});
}

typedef float F __attribute__((vector_size(16)));

// CHECK: error: constexpr variable 'quotient' must be initialized by a constant expression
constexpr I quotient = a / (I){1, 1, 0, 1};

// CHECK: error: constexpr variable 'modulo' must be initialized by a constant expression
constexpr I modulo = a % (I){1, 0, 1, 1};

// CHECK: error: constexpr variable 'float_quotient' must be initialized by a constant expression
constexpr F float_quotient = (F){1, 2, 3, 4} / (F){1, 1, 1, 0};

// CHECK: error: constexpr variable 'wide_shift' must be initialized by a constant expression
constexpr I wide_shift = a << 32;

// CHECK: error: constexpr variable 'negative_amount' must be initialized by a constant expression
constexpr I negative_amount = a >> -1;

// CHECK: error: constexpr variable 'negative_operand' must be initialized by a constant expression
constexpr I negative_operand = -a << 1;
