// RUN: %cc -fsyntax-only %s

__const int const_a = 1;
__const__ int const_b = 1;
static_assert(_Generic(&const_a, const int *: 1, default: 0));
static_assert(_Generic(&const_b, const int *: 1, default: 0));

__volatile int volatile_a;
__volatile__ int volatile_b;
static_assert(_Generic(&volatile_a, volatile int *: 1, default: 0));
static_assert(_Generic(&volatile_b, volatile int *: 1, default: 0));

int *__restrict restrict_a;
int *__restrict__ restrict_b;
static_assert(_Generic(&restrict_a, int *restrict *: 1, default: 0));
static_assert(_Generic(&restrict_b, int *restrict *: 1, default: 0));

static_assert(_Generic((__signed char)0, signed char: 1, default: 0));
static_assert(_Generic((__signed__ char)0, signed char: 1, default: 0));

static_assert(_Generic((__complex double *)0, _Complex double *: 1, default: 0));
static_assert(_Generic((__complex__ float *)0, _Complex float *: 1, default: 0));

static_assert(_Generic(__nullptr, typeof(nullptr): 1, default: 0));

static_assert(_Generic((__typeof(const_a) *)0, const int *: 1, default: 0));
static_assert(_Generic((__typeof__(const_a) *)0, const int *: 1, default: 0));
static_assert(_Generic((__typeof_unqual(const_a) *)0, int *: 1, default: 0));
static_assert(_Generic((__typeof_unqual__(const_a) *)0, int *: 1, default: 0));

static __inline int inline_a(void) { return 0; }
static __inline__ int inline_b(void) { return 0; }

int asm_a(void) __asm("asm_name_a");
int asm_b(void) __asm__("asm_name_b");

int attribute_a(int) __attribute((__const));
int attribute_b(int) __attribute__((__const__));

[[gnu::const]] int attribute_c(int);
[[gnu::__const__]] int attribute_d(int);
[[__gnu__::__const__, gnu::noinline]] int attribute_e(int);
