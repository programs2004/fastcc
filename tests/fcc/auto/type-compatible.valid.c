// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

enum small { small_value };
typedef const int const_int;
typedef int vector2 __attribute__((vector_size(8)));
typedef int ext_vector2 __attribute__((ext_vector_type(2)));

int (*array3)[3];
int (*array4)[4];
int (*array_incomplete)[];

static_assert(_Generic((enum small)0, unsigned int: 1, default: 0));
static_assert(_Generic((enum small *)0, unsigned int *: 1, default: 0));
static_assert(!_Generic((enum small)0, int: 1, default: 0));

static_assert(_Generic(array3, int (*)[]: 1, default: 0));
static_assert(_Generic(array_incomplete, int (*)[3]: 1, default: 0));
static_assert(!_Generic(array3, int (*)[4]: 1, default: 0));
static_assert(!_Generic(array3, const int (*)[3]: 1, default: 0));

static_assert(_Generic((vector2){}, ext_vector2: 1, default: 0));
static_assert(!_Generic((int *)0, const int *: 1, default: 0));

static_assert(_Generic((void (*)(int (*)[3]))0, void (*)(int (*)[]): 1, default: 0));
static_assert(_Generic((void (*)(enum small))0, void (*)(unsigned int): 1, default: 0));
static_assert(_Generic((void (*)(const_int))0, void (*)(int): 1, default: 0));
static_assert(!_Generic((void (*)(int *))0, void (*)(const int *): 1, default: 0));
static_assert(!_Generic((void (*)(int, ...))0, void (*)(int): 1, default: 0));
static_assert(!_Generic((int (*)(void))0, const int (*)(void): 1, default: 0));

void parameter_array(int (*)[3]);
void parameter_array(int (*)[]);

void parameter_enum(enum small);
void parameter_enum(unsigned int);

void parameter_qualified(const_int);
void parameter_qualified(int);

void parameter_nested(void (*)(int (*)[3]));
void parameter_nested(void (*)(int (*)[]));

int compatible_pointer_operands(int condition, enum small *enumeration, unsigned int *integer)
{
    int **pointer = nullptr;
    int *const *const_pointer = nullptr;

    int result = (array3 == array_incomplete) + (enumeration == integer) + (pointer == const_pointer);
    return result + ((condition ? array3 : array_incomplete) != nullptr) + ((condition ? enumeration : integer) != nullptr);
}

int *int_pointer;
const int *const_pointer;
volatile int *volatile_pointer;
const void *const_void_pointer;

static_assert(sizeof *(1 ? array_incomplete : array3) == sizeof(int[3]));
static_assert(sizeof *(1 ? array3 : array_incomplete) == sizeof(int[3]));
static_assert(_Generic(1 ? const_pointer : volatile_pointer, const volatile int *: 1, default: 0));
static_assert(_Generic(1 ? const_void_pointer : volatile_pointer, const volatile void *: 1, default: 0));
static_assert(_Generic(1 ? int_pointer : (void *)0, int *: 1, default: 0));
static_assert(_Generic(1 ? int_pointer : (const void *)0, const void *: 1, default: 0));

int (*composite_return(void))[];
int (*composite_return(void))[3];
static_assert(sizeof *composite_return() == sizeof(int[3]));

int composite_array[3];
extern int composite_array[];
static_assert(sizeof composite_array == sizeof(int[3]));

int initialized_array[3];
int initialized_array[] = {1, 2};
static_assert(sizeof initialized_array == sizeof(int[3]));

extern enum small enum_object;
extern unsigned int enum_object;

long compatible_pointer_arithmetic(int *integer, const int *constant, void *pointer, void (*function)(void))
{
    return (constant < integer) + (pointer == function) + (constant - integer);
}

void vla_redeclaration(int n, int (*a)[n]);
void vla_redeclaration(int n, int (*a)[*]);

void vla_constant_redeclaration(int n, int (*a)[2][n]);
void vla_constant_redeclaration(int n, int (*a)[2][3]);

int vla_unknown_size(int n, int m, int (*a)[n], int (*b)[m])
{
    return a == b;
}

int vla_same_size(int n, int (*a)[2][n], int (*b)[2][3])
{
    static_assert(_Generic(a, int (*)[2][3]: 1, default: 0));
    static_assert(!_Generic(a, int (*)[3][3]: 1, default: 0));
    return a == b;
}

void *vla_typeof(int n, int condition)
{
    int a[2][n];
    typeof(a) b;
    typeof(a) *p = &b;
    int (*q)[2][n] = &a;
    return condition ? p : q;
}
