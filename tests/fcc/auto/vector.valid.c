// RUN: %cc -fsyntax-only %s

typedef int int4 __attribute__((vector_size(16)));
typedef unsigned uint4 __attribute__((__vector_size__(16)));
typedef signed char char4 __attribute__((vector_size(4)));
typedef char plain_char4 __attribute__((vector_size(4)));
typedef unsigned char uchar4 __attribute__((vector_size(4)));
typedef short short4 __attribute__((vector_size(8)));
typedef float float4 __attribute__((vector_size(16)));
typedef double double2 __attribute__((vector_size(16)));
typedef _Float16 half4 __attribute__((vector_size(8)));
typedef int int3 __attribute__((vector_size(12)));
typedef int int8 __attribute__((vector_size(32)));
typedef int int1 __attribute__((vector_size(4)));
typedef _BitInt(32) bitint4 __attribute__((vector_size(16)));
typedef _BitInt(2) bitint2x4 __attribute__((vector_size(4)));
typedef long long longlong2 __attribute__((vector_size(16)));
typedef long long2 __attribute__((vector_size(16)));
typedef long double longdouble2 __attribute__((vector_size(2 * sizeof(long double))));

static_assert(sizeof(int4) == 16 && alignof(int4) == 16);
static_assert(sizeof(int3) == 16 && alignof(int3) == 16);
static_assert(sizeof(int8) == 32);
static_assert(sizeof(bitint4) == 16);
#ifdef __aarch64__
static_assert(alignof(int8) == 16);
#else
static_assert(alignof(int8) == 32);
#endif

typedef int __attribute__((vector_size(16))) *vector_pointer;
typedef int __attribute__((vector_size(16))) vector_array[2];
typedef int __attribute__((vector_size(16))) vector_function(void);
static_assert(sizeof(*((vector_pointer)0)) == 16);
static_assert(sizeof(vector_array) == 32);
static_assert(sizeof(((vector_array){})[0]) == 16);
static_assert(sizeof(((vector_function *)0)()) == 16);

void operations(int4 a, int4 b, float4 f)
{
    a = b;
    a = f;
    a[0] = 3;
    a[1] += 2;
}

typedef unsigned char uchar1 __attribute__((vector_size(1)));
enum VectorEnum { VectorEnumZero };
enum BoolEnum : bool { BoolEnumTrue = true };
static_assert(sizeof(enum BoolEnum) == sizeof(bool));
static_assert(BoolEnumTrue);

void integer_vector_casts(bool boolean, _BitInt(32) bitint, enum VectorEnum enumeration, uchar1 byte, int1 word)
{
    (void)(uchar1)boolean;
    (void)(bool)byte;
    (void)(int1)bitint;
    (void)(_BitInt(32))word;
    (void)(int1)enumeration;
    (void)(enum VectorEnum)word;
}

void single_element_vectors(int1 word)
{
    int integer = word;
    float floating = word;
    integer = word;
}

void binary_operations(int4 a, uint4 u, float4 f, double2 d, plain_char4 c, long2 l, int i, float scalar, char ch)
{
    int4 lax_integer = a + u;
    int4 lax_floating = a - f;
    int4 splat = a * 2 + 1 - i;
    float4 scaled = f * 0.5 / 3;
    int4 truncated = a + scalar;
    plain_char4 bytes = c + ch + 'a';
    int4 bits = (a % 3) | (a & 1) ^ u;
    int4 shifted = (a << 1) >> u;
    int4 scalar_shift = i << a;
    int4 less = a < f;
    longlong2 double_less = d <= 1.0;
    longlong2 long_equal = l == 0;
    int4 picked = i ? a : 1;
    float4 chosen = i ? f : a;
}

void splat_boundaries(char4 bytes, uint4 words)
{
    char4 lowest = bytes + -128;
    uint4 minimum = words + (-2147483647 - 1);
}
