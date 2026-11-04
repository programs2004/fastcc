// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

typedef int int4 __attribute__((ext_vector_type(4)));

constexpr int4 a = {1, 2, 3, 4};

// CHECK: error: constexpr variable 'selected' must be initialized by a constant expression
constexpr int4 selected = a ? a : (int4){};

// CHECK: error: constexpr variable 'lane' must be initialized by a constant expression
constexpr int lane = (a + 1)[0];

// CHECK: error: constexpr variable 'quotient' must be initialized by a constant expression
constexpr int4 quotient = a / (int4){1, 1, 0, 1};

// CHECK: error: constexpr variable 'shifted' must be initialized by a constant expression
constexpr int4 shifted = a << 32;

void nonconstant(int4 vector, int scalar)
{
    // CHECK: error: constexpr variable 'element' must be initialized by a constant expression
    constexpr int element = vector[0];

    // CHECK: error: constexpr variable 'splat' must be initialized by a constant expression
    constexpr int4 splat = scalar;
}
