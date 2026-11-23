// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --allow-empty --implicit-check-not="error:" --implicit-check-not="warning:"

typedef const int CI;
typedef _Atomic int AI;

struct S3 {
    char c[3];
};

struct S5 {
    char c[5];
};

struct S20 {
    char c[20];
};

_Atomic int qualifier;
_Atomic(int) specifier;
static_assert(_Generic(&qualifier, _Atomic(int) *: 1, default: 0));
static_assert(_Generic(&specifier, _Atomic int *: 1, default: 0));
static_assert(_Generic(&qualifier, int *: 0, default: 1));

const _Atomic int const_atomic = 1;
_Atomic const int atomic_const = 1;
_Atomic CI atomic_typedef_const = 1;
static_assert(_Generic(&const_atomic, const _Atomic(int) *: 1, default: 0));
static_assert(_Generic(&atomic_const, const _Atomic(int) *: 1, default: 0));
static_assert(_Generic(&atomic_typedef_const, const _Atomic(int) *: 1, default: 0));

_Atomic AI atomic_atomic;
static_assert(_Generic(&atomic_atomic, _Atomic(int) *: 1, default: 0));

int *_Atomic atomic_pointer;
_Atomic(int) *pointer_to_atomic;
const _Atomic int *pointer_to_const_atomic = &qualifier;
static_assert(_Generic(&atomic_pointer, _Atomic(int *) *: 1, default: 0));
static_assert(_Generic(pointer_to_atomic, _Atomic(int) *: 1, default: 0));

static_assert(sizeof(_Atomic(char)) == 1 && alignof(_Atomic(char)) == 1);
static_assert(sizeof(_Atomic(short)) == 2 && alignof(_Atomic(short)) == 2);
static_assert(sizeof(_Atomic(long long)) == 8 && alignof(_Atomic(long long)) == 8);
static_assert(sizeof(_Atomic(bool)) == 1 && alignof(_Atomic(bool)) == 1);
static_assert(sizeof(_Atomic(struct S3)) == 4 && alignof(_Atomic(struct S3)) == 4);
static_assert(sizeof(_Atomic(struct S5)) == 8 && alignof(_Atomic(struct S5)) == 8);
static_assert(sizeof(_Atomic(struct S20)) == 20 && alignof(_Atomic(struct S20)) == 1);
static_assert(sizeof(_Atomic(_Complex float)) == 8 && alignof(_Atomic(_Complex float)) == 8);
static_assert(sizeof(_Atomic(int) [3]) == 12);

static_assert(_Generic(qualifier, int: 1, default: 0));
static_assert(_Generic(const_atomic, int: 1, default: 0));
static_assert(_Generic(atomic_pointer, int *: 1, default: 0));
static_assert(_Generic(+qualifier, int: 1, default: 0));
static_assert(_Generic((typeof(qualifier) *)0, _Atomic(int) *: 1, default: 0));
static_assert(_Generic((typeof_unqual(const_atomic) *)0, int *: 1, default: 0));
static_assert(_Generic((typeof_unqual(_Atomic(long)) *)0, long *: 1, default: 0));

struct Counter {
    _Atomic int value;
    _Atomic(char) flag;
};

static_assert(sizeof(struct Counter) == 8);

struct Counter counter = {1, 2};
_Atomic int counters[4] = {1, 2};
_Atomic long from_int = 1;
_Atomic(double) from_integer = 1;
_Atomic(int *) from_null = 0;
_Atomic(void *) from_pointer = &qualifier;

_Atomic int atomic_return(void);
void atomic_param(_Atomic int value);
static_assert(_Generic(atomic_return, _Atomic(int) (*)(void): 1, default: 0));
static_assert(_Generic(atomic_param, void (*)(_Atomic(int)): 1, default: 0));

void expressions(struct Counter *c)
{
    _Atomic int a = 1;
    _Atomic(float) f = 1.0f;
    _Atomic(bool) b = true;
    _Atomic(int *) p = nullptr;

    int i = a;
    float g = f;
    int *q = p;

    auto assign = a = i;
    auto add = a += 1;
    auto shift = a <<= 1;
    auto post = a++;
    auto pre = --a;
    auto mul = f *= g;
    auto bit = b |= 1;
    auto step = p++;
    static_assert(_Generic(assign, int: 1, default: 0));
    static_assert(_Generic(add, int: 1, default: 0));
    static_assert(_Generic(shift, int: 1, default: 0));
    static_assert(_Generic(post, int: 1, default: 0));
    static_assert(_Generic(pre, int: 1, default: 0));
    static_assert(_Generic(mul, float: 1, default: 0));
    static_assert(_Generic(bit, bool: 1, default: 0));
    static_assert(_Generic(step, int *: 1, default: 0));
    static_assert(_Generic(c->value, int: 1, default: 0));
    static_assert(_Generic(counters[i], int: 1, default: 0));
    static_assert(_Generic(*pointer_to_atomic, int: 1, default: 0));

    a = i;
    p = q;
    p = 0;
    c->value += i;
    c->flag++;
    counters[i] = a ? f : g;
    atomic_param(a);
    atomic_param(i);

    if (a && b)
        p--;

    switch (a) {
    case 1:
        break;
    }
}
