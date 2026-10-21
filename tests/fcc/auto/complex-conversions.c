// RUN: %cc -std=gnu23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.fcc.ll %s
// RUN: clang -std=gnu23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.clang.ll %s
// RUN: llvm-diff %t.aarch64-linux.fcc.ll %t.aarch64-linux.clang.ll
// RUN: %cc -std=gnu23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.fcc.ll %s
// RUN: clang -std=gnu23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.clang.ll %s
// RUN: llvm-diff %t.aarch64-darwin.fcc.ll %t.aarch64-darwin.clang.ll
// RUN: %cc -std=gnu23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.fcc.ll %s
// RUN: clang -std=gnu23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.clang.ll %s
// RUN: llvm-diff %t.x86_64-linux.fcc.ll %t.x86_64-linux.clang.ll
// RUN: %cc -std=gnu23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.fcc.ll %s
// RUN: clang -std=gnu23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.clang.ll %s
// RUN: llvm-diff %t.x86_64-darwin.fcc.ll %t.x86_64-darwin.clang.ll

typedef _Complex int CI;
typedef _Complex unsigned long CU;
typedef _Complex float CF;
typedef _Complex double CD;
typedef _Complex long double CL;

#define CONVERT(T, F, N) T N(F a) { return a; }
CONVERT(CI, int, integer_to_complex)
CONVERT(CD, double, float_to_complex)
CONVERT(CI, bool, bool_to_complex_integer)
CONVERT(CD, bool, bool_to_complex_float)
CONVERT(int, CI, complex_to_integer)
CONVERT(double, CD, complex_to_float)
CONVERT(CU, CI, complex_integer_cast)
CONVERT(CD, CF, complex_float_cast)
CONVERT(CF, CD, complex_float_narrow)
CONVERT(CL, CD, complex_float_widen)
CONVERT(CD, CL, complex_extended_narrow)
CONVERT(CD, CI, complex_integer_to_float)
CONVERT(CI, CD, complex_float_to_integer)
CONVERT(CD, int, integer_to_float_complex)
CONVERT(CI, double, float_to_integer_complex)
CONVERT(int, CD, float_complex_to_integer)
CONVERT(double, CI, integer_complex_to_float)
CONVERT(bool, CI, complex_integer_to_bool)
CONVERT(bool, CD, complex_float_to_bool)

extern CI take_integer(CI a);
extern CF take_float(CF a);
extern CD take_double(CD a);
extern CL take_extended(CL a);
extern _Complex _Float16 take_half(_Complex _Float16 a);

CI call_integer(CI a) { return take_integer(a); }
CF call_float(CF a) { return take_float(a); }
CD call_double(CD a) { return take_double(a); }
CL call_extended(CL a) { return take_extended(a); }
_Complex _Float16 call_half(_Complex _Float16 a) { return take_half(a); }
CD call_pointer(CD (*f)(CD), CD a) { return f(a); }

CD initializer(double real, double imag) { CD a = {real, imag}; return a; }
CD empty_initializer(void) { CD a = {}; return a; }
CD single_initializer(double real) { CD a = {real}; return a; }
CD copy_initializer(CD b) { CD a = {b}; return a; }
CD assign(CD *a, CD b) { return *a = b; }
CD array(CD *a, unsigned i) { return a[i]; }
CD compound_literal(double real, double imag) { return (CD){real, imag}; }
CD statement_expression(CD a) { return ({ a; }); }

struct Record { CF single; CD value; int index; };
extern struct Record make_record(void);
CD record_member(struct Record *a) { return a->value; }
CD temporary_member(void) { return make_record().value; }
struct Record record_initializer(CD a) { return (struct Record){ .value = a }; }

CD global_complex = {2.0, -3.0};
CD global_array[2] = {{1.0, 2.0}, {3.0, 4.0}};
struct Record global_record = {.single = {1.0f, -2.0f}, .value = {3.0, -4.0}};
union ComplexUnion { CD value; unsigned long bits[2]; } global_union = {.value = {5.0, -6.0}};
CD constant_local(void) { constexpr CD a = {1.0, 2.0}; return a; }

extern void take_variadic(int count, ...);
void call_variadic(CI integer, CF single, CD value) { take_variadic(3, integer, single, value); }
struct Small { float prefix; CF value; };
extern struct Small make_small(struct Small a);
struct Small call_small(struct Small a) { return make_small(a); }
CF small_member(struct Small a) { return a.value; }
#if defined(__x86_64__) && defined(__linux__)
extern _Complex __float128 take_quad(_Complex __float128 a);
_Complex __float128 call_quad(_Complex __float128 a) { return take_quad(a); }
#endif

double constant_real(void) { constexpr CD a = {1.0, 2.0}; return a; }
int constant_integer(void) { constexpr CI a = {1, 2}; return a; }

extern void consume_complex_array(CF *value);
void initialize_array_tail(float real)
{
    CF value[3] = {{real, 2.0f}};
    consume_complex_array(value);
}

extern void consume_small(struct Small *value);
void initialize_omitted_member(float prefix)
{
    struct Small value = {.prefix = prefix};
    consume_small(&value);
}

void initialize_explicit_zero_member(float prefix)
{
    struct Small value = {.prefix = prefix, .value = 0};
    consume_small(&value);
}

void initialize_empty_member(float prefix)
{
    struct Small value = {.prefix = prefix, .value = {}};
    consume_small(&value);
}

static unsigned effects;

static double effect(void)
{
    effects++;
    return 11.0;
}

double direct_component(CD *value) { return *value; }
double noop_component(CD *value) { return (CD)*value; }
double comma_component(CD *value) { return (effect(), *value); }
double nested_comma_component(CD *value) { return (effect(), (effect(), (CD)*value)); }
double generic_component(CD *value) { return _Generic(1, int: *value); }
double widened_component(CF *value) { return (CD)*value; }
int integral_component(CD *value) { return (CI)*value; }
double statement_component(CD *value) { return ({ *value; }); }
double literal_component(double real, double imag) { return (CD){real, imag}; }
double plus_component(CD *value) { return +*value; }
double minus_component(CD *value) { return -*value; }
double sum_component(CD *value, double real) { return *value + real; }
double product_component(CD *value, CD rhs) { return *value * rhs; }
double compound_component(CD *value, double real) { return real += *value; }
double conditional_component(bool condition, CD *lhs, CD *rhs) { return condition ? *lhs : *rhs; }
double constant_component(void) { constexpr CD value = {2.0, -3.0}; return (CD)value; }
double imaginary_effect(double real) { return (CD){real, effect()}; }
void ignored_component(CD *value) { (void)(CD)*value; }
void ignored_sum(CD *value, double real) { (void)(*value + real); }

void unreachable_components(CD value)
{
    return;
    double real = (double)value;
    bool nonzero = (bool)value;
}
