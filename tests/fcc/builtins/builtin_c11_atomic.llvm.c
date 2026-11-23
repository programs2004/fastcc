// RUN: %cc -fllvm -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.clang.ll %s
// RUN: llvm-diff %t.aarch64-linux.fcc.ll %t.aarch64-linux.clang.ll
// RUN: %cc -fllvm -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.clang.ll %s
// RUN: llvm-diff %t.aarch64-darwin.fcc.ll %t.aarch64-darwin.clang.ll
// RUN: %cc -fllvm -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.clang.ll %s
// RUN: llvm-diff %t.x86_64-linux.fcc.ll %t.x86_64-linux.clang.ll
// RUN: %cc -fllvm -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.clang.ll %s
// RUN: llvm-diff %t.x86_64-darwin.fcc.ll %t.x86_64-darwin.clang.ll

static_assert(__c11_atomic_is_lock_free(1));

_Bool c11_atomic_is_lock_free(unsigned long size)
{
    return __c11_atomic_is_lock_free(size);
}

struct C11Element {
    int value[3];
};

void c11_atomic_init(_Atomic int *ptr, int value)
{
    __c11_atomic_init(ptr, value);
}

void c11_atomic_init_bool(_Atomic _Bool *ptr, _Bool value)
{
    __c11_atomic_init(ptr, value);
}

void c11_atomic_init_float(_Atomic float *ptr, float value)
{
    __c11_atomic_init(ptr, value);
}

void c11_atomic_init_long_double(_Atomic long double *ptr, long double value)
{
    __c11_atomic_init(ptr, value);
}

void c11_atomic_init_pointer(_Atomic(int *) *ptr, int *value)
{
    __c11_atomic_init(ptr, value);
}

void c11_atomic_init_convert(_Atomic char *ptr, int value)
{
    __c11_atomic_init(ptr, value);
}

int c11_atomic_load_relaxed(_Atomic int *ptr)
{
    return __c11_atomic_load(ptr, __ATOMIC_RELAXED);
}

int c11_atomic_load_consume(_Atomic int *ptr)
{
    return __c11_atomic_load(ptr, __ATOMIC_CONSUME);
}

int c11_atomic_load_acquire(_Atomic int *ptr)
{
    return __c11_atomic_load(ptr, __ATOMIC_ACQUIRE);
}

int c11_atomic_load_seq_cst(_Atomic int *ptr)
{
    return __c11_atomic_load(ptr, __ATOMIC_SEQ_CST);
}

int c11_atomic_load_dynamic(_Atomic int *ptr, int order)
{
    return __c11_atomic_load(ptr, order);
}

int c11_atomic_load_const(const _Atomic int *ptr)
{
    return __c11_atomic_load(ptr, __ATOMIC_SEQ_CST);
}

_Bool c11_atomic_load_bool(_Atomic _Bool *ptr)
{
    return __c11_atomic_load(ptr, __ATOMIC_SEQ_CST);
}

float c11_atomic_load_float(_Atomic float *ptr)
{
    return __c11_atomic_load(ptr, __ATOMIC_SEQ_CST);
}

long double c11_atomic_load_long_double(_Atomic long double *ptr, int order)
{
    return __c11_atomic_load(ptr, order);
}

int *c11_atomic_load_pointer(_Atomic(int *) *ptr)
{
    return __c11_atomic_load(ptr, __ATOMIC_SEQ_CST);
}

void c11_atomic_store_relaxed(_Atomic int *ptr, int value)
{
    __c11_atomic_store(ptr, value, __ATOMIC_RELAXED);
}

void c11_atomic_store_release(_Atomic int *ptr, int value)
{
    __c11_atomic_store(ptr, value, __ATOMIC_RELEASE);
}

void c11_atomic_store_seq_cst(_Atomic int *ptr, int value)
{
    __c11_atomic_store(ptr, value, __ATOMIC_SEQ_CST);
}

void c11_atomic_store_dynamic(_Atomic int *ptr, int value, int order)
{
    __c11_atomic_store(ptr, value, order);
}

void c11_atomic_store_bool(_Atomic _Bool *ptr, _Bool value)
{
    __c11_atomic_store(ptr, value, __ATOMIC_SEQ_CST);
}

void c11_atomic_store_float(_Atomic float *ptr, double value)
{
    __c11_atomic_store(ptr, value, __ATOMIC_SEQ_CST);
}

int c11_atomic_exchange(_Atomic int *ptr, int value)
{
    return __c11_atomic_exchange(ptr, value, __ATOMIC_ACQ_REL);
}

int c11_atomic_exchange_dynamic(_Atomic int *ptr, int value, int order)
{
    return __c11_atomic_exchange(ptr, value, order);
}

_Bool c11_atomic_exchange_bool(_Atomic _Bool *ptr, _Bool value)
{
    return __c11_atomic_exchange(ptr, value, __ATOMIC_SEQ_CST);
}

double c11_atomic_exchange_double(_Atomic double *ptr, double value)
{
    return __c11_atomic_exchange(ptr, value, __ATOMIC_SEQ_CST);
}

int *c11_atomic_exchange_pointer(_Atomic(int *) *ptr, int *value)
{
    return __c11_atomic_exchange(ptr, value, __ATOMIC_SEQ_CST);
}

_Bool c11_atomic_compare_exchange_strong(_Atomic int *ptr, int *expected, int desired)
{
    return __c11_atomic_compare_exchange_strong(ptr, expected, desired, __ATOMIC_SEQ_CST, __ATOMIC_ACQUIRE);
}

_Bool c11_atomic_compare_exchange_weak(_Atomic int *ptr, int *expected, int desired)
{
    return __c11_atomic_compare_exchange_weak(ptr, expected, desired, __ATOMIC_RELEASE, __ATOMIC_RELAXED);
}

_Bool c11_atomic_compare_exchange_strong_dynamic(_Atomic int *ptr, int *expected, int desired, int success,
                                                 int failure)
{
    return __c11_atomic_compare_exchange_strong(ptr, expected, desired, success, failure);
}

_Bool c11_atomic_compare_exchange_weak_dynamic(_Atomic int *ptr, int *expected, int desired, int success,
                                               int failure)
{
    return __c11_atomic_compare_exchange_weak(ptr, expected, desired, success, failure);
}

_Bool c11_atomic_compare_exchange_bool(_Atomic _Bool *ptr, _Bool *expected, _Bool desired)
{
    return __c11_atomic_compare_exchange_strong(ptr, expected, desired, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

_Bool c11_atomic_compare_exchange_float(_Atomic float *ptr, float *expected, float desired)
{
    return __c11_atomic_compare_exchange_weak(ptr, expected, desired, __ATOMIC_ACQ_REL, __ATOMIC_CONSUME);
}

_Bool c11_atomic_compare_exchange_pointer(_Atomic(int *) *ptr, int **expected, int *desired)
{
    return __c11_atomic_compare_exchange_strong(ptr, expected, desired, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

int c11_atomic_fetch_add(_Atomic int *ptr, int value)
{
    return __c11_atomic_fetch_add(ptr, value, __ATOMIC_SEQ_CST);
}

int c11_atomic_fetch_add_dynamic(_Atomic int *ptr, int value, int order)
{
    return __c11_atomic_fetch_add(ptr, value, order);
}

char c11_atomic_fetch_add_char(_Atomic char *ptr, int value)
{
    return __c11_atomic_fetch_add(ptr, value, __ATOMIC_SEQ_CST);
}

int c11_atomic_fetch_sub(_Atomic int *ptr, int value)
{
    return __c11_atomic_fetch_sub(ptr, value, __ATOMIC_RELAXED);
}

int *c11_atomic_fetch_add_pointer(_Atomic(int *) *ptr, long value)
{
    return __c11_atomic_fetch_add(ptr, value, __ATOMIC_SEQ_CST);
}

struct C11Element *c11_atomic_fetch_sub_pointer(_Atomic(struct C11Element *) *ptr, short value, int order)
{
    return __c11_atomic_fetch_sub(ptr, value, order);
}

float c11_atomic_fetch_add_float(_Atomic float *ptr, float value)
{
    return __c11_atomic_fetch_add(ptr, value, __ATOMIC_SEQ_CST);
}

double c11_atomic_fetch_sub_double(_Atomic double *ptr, double value, int order)
{
    return __c11_atomic_fetch_sub(ptr, value, order);
}

int c11_atomic_fetch_and(_Atomic int *ptr, int value)
{
    return __c11_atomic_fetch_and(ptr, value, __ATOMIC_SEQ_CST);
}

int c11_atomic_fetch_or(_Atomic int *ptr, int value)
{
    return __c11_atomic_fetch_or(ptr, value, __ATOMIC_ACQUIRE);
}

int c11_atomic_fetch_xor(_Atomic int *ptr, int value)
{
    return __c11_atomic_fetch_xor(ptr, value, __ATOMIC_RELEASE);
}

int c11_atomic_fetch_nand(_Atomic int *ptr, int value, int order)
{
    return __c11_atomic_fetch_nand(ptr, value, order);
}

_Bool c11_atomic_fetch_or_bool(_Atomic _Bool *ptr, _Bool value)
{
    return __c11_atomic_fetch_or(ptr, value, __ATOMIC_SEQ_CST);
}

int c11_atomic_fetch_max(_Atomic int *ptr, int value)
{
    return __c11_atomic_fetch_max(ptr, value, __ATOMIC_SEQ_CST);
}

unsigned c11_atomic_fetch_max_unsigned(_Atomic unsigned *ptr, unsigned value)
{
    return __c11_atomic_fetch_max(ptr, value, __ATOMIC_SEQ_CST);
}

int c11_atomic_fetch_min(_Atomic int *ptr, int value, int order)
{
    return __c11_atomic_fetch_min(ptr, value, order);
}

unsigned long long c11_atomic_fetch_min_unsigned(_Atomic unsigned long long *ptr, unsigned long long value)
{
    return __c11_atomic_fetch_min(ptr, value, __ATOMIC_SEQ_CST);
}

float c11_atomic_fetch_max_float(_Atomic float *ptr, float value)
{
    return __c11_atomic_fetch_max(ptr, value, __ATOMIC_SEQ_CST);
}

double c11_atomic_fetch_min_double(_Atomic double *ptr, double value)
{
    return __c11_atomic_fetch_min(ptr, value, __ATOMIC_SEQ_CST);
}

void c11_atomic_thread_fence(void)
{
    __c11_atomic_thread_fence(__ATOMIC_RELAXED);
    __c11_atomic_thread_fence(__ATOMIC_CONSUME);
    __c11_atomic_thread_fence(__ATOMIC_ACQUIRE);
    __c11_atomic_thread_fence(__ATOMIC_RELEASE);
    __c11_atomic_thread_fence(__ATOMIC_ACQ_REL);
    __c11_atomic_thread_fence(__ATOMIC_SEQ_CST);
}

void c11_atomic_thread_fence_dynamic(int order)
{
    __c11_atomic_thread_fence(order);
}

void c11_atomic_signal_fence(void)
{
    __c11_atomic_signal_fence(__ATOMIC_ACQUIRE);
    __c11_atomic_signal_fence(__ATOMIC_SEQ_CST);
}

void c11_atomic_signal_fence_dynamic(int order)
{
    __c11_atomic_signal_fence(order);
}
