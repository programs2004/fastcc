// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

typedef float float4 __attribute__((ext_vector_type(4)));
typedef double double2 __attribute__((ext_vector_type(2)));
typedef int int4 __attribute__((ext_vector_type(4)));
typedef unsigned uint4 __attribute__((ext_vector_type(4)));
typedef char char4 __attribute__((ext_vector_type(4)));
typedef long long2 __attribute__((ext_vector_type(2)));
typedef bool bool4 __attribute__((ext_vector_type(4)));
typedef int GV __attribute__((vector_size(16)));
typedef float GF __attribute__((vector_size(16)));

constexpr int4 a = {1, 2, 3, 4};
constexpr float4 f = {0.5f, -1.0f, 0.0f, 2.0f};

static_assert(a[0] == 1 && a[1] == 2 && a[2] == 3 && a[3] == 4);
static_assert(((int4){5, 6, 7, 8})[2] == 7 && ((int4){1, 2})[3] == 0);

constexpr int4 splat = 3;
constexpr int4 true_splat = true;
constexpr uint4 unsigned_splat = true;
constexpr float4 floating_splat = true;
constexpr int4 added_true = a + true;
static_assert(splat[1] == 3 && true_splat[0] == -1 && unsigned_splat[1] == 0xffffffffu);
static_assert(floating_splat[2] == -1.0f && added_true[0] == 2);

constexpr int4 true_cast = (int4)true;
constexpr char4 char_cast = (char4)true;
constexpr int4 truncated_cast = (int4)2.5;
constexpr float4 floating_cast = (float4)3;
static_assert(true_cast[3] == -1 && char_cast[0] == -1 && truncated_cast[1] == 2 && floating_cast[2] == 3.0f);

constexpr int4 sum = a + (int4){4, 3, 2, 1};
constexpr int4 narrowed = a + (long long)0x100000001;
constexpr float4 scaled = f * 2;
constexpr int4 shifted = 1 << a;
constexpr int4 modulo = a % 3;
constexpr int4 negated = -a;
constexpr int4 complement = ~a;
static_assert(sum[0] == 5 && sum[3] == 5 && narrowed[0] == 2);
static_assert(scaled[0] == 1.0f && scaled[1] == -2.0f);
static_assert(shifted[0] == 2 && shifted[3] == 16 && modulo[2] == 0);
static_assert(negated[1] == -2 && complement[0] == -2);

constexpr int4 less = a < 3;
constexpr int4 not_zero = !f;
constexpr long2 double_equal = (double2){1.0, 2.0} == 2.0;
constexpr char4 byte_greater = (char4){1, 2, 3, 4} > 2;
static_assert(less[0] == -1 && less[2] == 0 && not_zero[0] == 0 && not_zero[2] == -1);
static_assert(double_equal[0] == 0 && double_equal[1] == -1 && byte_greater[3] == -1);

constexpr int4 conjunction = a && (int4){1, 0, 1, 0};
constexpr int4 disjunction = (a - 1) || (int4){0, 0, 0, 1};
static_assert(conjunction[0] == 1 && conjunction[1] == 0);
static_assert(disjunction[0] == 0 && disjunction[1] == 1 && disjunction[3] == 1);

static_assert(((bool4){1, 0, 1, 0})[2] == 1 && !((bool4){1, 0, 1, 0})[1]);
static_assert(((bool4){(int4){0, 1, 2, 0}})[2] && !((bool4){(int4){0, 1, 2, 0}})[3]);

constexpr int4 from_gnu = (GV){1, 2, 3, 4};
constexpr float4 from_bits = (float4)(int4){0x3f800000, 0, 0, 0};
constexpr float4 compatible = (GF){1, 2, 3, 4} + (float4){1, 1, 1, 1};
static_assert(from_gnu[3] == 4 && from_bits[0] == 1.0f && compatible[3] == 5.0f);
