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
static_assert(__atomic_always_lock_free(8, 0));
static_assert(__atomic_is_lock_free(1, 0));

_Bool atomic_c11_is_lock_free(unsigned long size)
{
    return __c11_atomic_is_lock_free(size);
}

_Bool atomic_always_lock_free(void)
{
    return __atomic_always_lock_free(8, 0);
}

_Bool atomic_is_lock_free(void *ptr)
{
    return __atomic_is_lock_free(8, ptr);
}

_Bool atomic_always_lock_free_aligned(long long *ptr)
{
    return __atomic_always_lock_free(8, ptr);
}

_Bool atomic_is_lock_free_aligned(long long *ptr)
{
    return __atomic_is_lock_free(8, ptr);
}

_Bool atomic_always_lock_free_unaligned(char *ptr)
{
    return __atomic_always_lock_free(8, ptr);
}

_Bool atomic_is_lock_free_unaligned(char *ptr)
{
    return __atomic_is_lock_free(8, ptr);
}

int atomic_load_dynamic(int *ptr, int order)
{
    return __atomic_load_n(ptr, order);
}

void atomic_store_dynamic(int *ptr, int order)
{
    __atomic_store_n(ptr, 1, order);
}

int atomic_load_acquire(int *ptr)
{
    return __atomic_load_n(ptr, __ATOMIC_ACQUIRE);
}

int atomic_load_relaxed(int *ptr)
{
    return __atomic_load_n(ptr, __ATOMIC_RELAXED);
}

int atomic_load_consume(int *ptr)
{
    return __atomic_load_n(ptr, __ATOMIC_CONSUME);
}

int atomic_load_seq_cst(int *ptr)
{
    return __atomic_load_n(ptr, __ATOMIC_SEQ_CST);
}

void atomic_store_release(int *ptr, int value)
{
    __atomic_store_n(ptr, value, __ATOMIC_RELEASE);
}

void atomic_store_relaxed(int *ptr, int value)
{
    __atomic_store_n(ptr, value, __ATOMIC_RELAXED);
}

void atomic_store_seq_cst(int *ptr, int value)
{
    __atomic_store_n(ptr, value, __ATOMIC_SEQ_CST);
}

struct AtomicPair {
    int first;
    int second;
};

struct AtomicTriple {
    char bytes[3];
};

struct AtomicLarge {
    long values[4];
};

void atomic_load_generic(int *ptr, int *ret)
{
    __atomic_load(ptr, ret, __ATOMIC_SEQ_CST);
}

void atomic_load_generic_dynamic(int *ptr, int *ret, int order)
{
    __atomic_load(ptr, ret, order);
}

void atomic_load_record(struct AtomicPair *ptr, struct AtomicPair *ret)
{
    __atomic_load(ptr, ret, __ATOMIC_ACQUIRE);
}

void atomic_load_libcall(struct AtomicTriple *ptr, struct AtomicTriple *ret)
{
    __atomic_load(ptr, ret, __ATOMIC_SEQ_CST);
}

float atomic_load_float(float *ptr)
{
    return __atomic_load_n(ptr, __ATOMIC_SEQ_CST);
}

int *atomic_load_pointer(int **ptr)
{
    return __atomic_load_n(ptr, __ATOMIC_RELAXED);
}

_Bool atomic_load_bool(_Bool *ptr)
{
    return __atomic_load_n(ptr, __ATOMIC_ACQUIRE);
}

_Complex float atomic_load_complex(_Complex float *ptr)
{
    return __atomic_load_n(ptr, __ATOMIC_SEQ_CST);
}

void atomic_store_generic(int *ptr, int *value)
{
    __atomic_store(ptr, value, __ATOMIC_RELEASE);
}

void atomic_store_generic_dynamic(int *ptr, int *value, int order)
{
    __atomic_store(ptr, value, order);
}

void atomic_store_record(struct AtomicPair *ptr, struct AtomicPair *value)
{
    __atomic_store(ptr, value, __ATOMIC_SEQ_CST);
}

void atomic_store_libcall(struct AtomicTriple *ptr, struct AtomicTriple *value)
{
    __atomic_store(ptr, value, __ATOMIC_SEQ_CST);
}

void atomic_store_bool(_Bool *ptr, _Bool value)
{
    __atomic_store_n(ptr, value, __ATOMIC_SEQ_CST);
}

void atomic_store_complex(_Complex float *ptr, _Complex float value)
{
    __atomic_store_n(ptr, value, __ATOMIC_RELAXED);
}

void atomic_exchange_generic(int *ptr, int *value, int *ret)
{
    __atomic_exchange(ptr, value, ret, __ATOMIC_ACQ_REL);
}

void atomic_exchange_libcall(struct AtomicLarge *ptr, struct AtomicLarge *value, struct AtomicLarge *ret)
{
    __atomic_exchange(ptr, value, ret, __ATOMIC_SEQ_CST);
}

int atomic_exchange_int(int *ptr, int value)
{
    return __atomic_exchange_n(ptr, value, __ATOMIC_SEQ_CST);
}

int atomic_exchange_dynamic(int *ptr, int value, int order)
{
    return __atomic_exchange_n(ptr, value, order);
}

float atomic_exchange_float(float *ptr, float value)
{
    return __atomic_exchange_n(ptr, value, __ATOMIC_ACQUIRE);
}

int *atomic_exchange_pointer(int **ptr, int *value)
{
    return __atomic_exchange_n(ptr, value, __ATOMIC_RELEASE);
}

_Bool atomic_exchange_bool(_Bool *ptr, _Bool value)
{
    return __atomic_exchange_n(ptr, value, __ATOMIC_SEQ_CST);
}

_Bool atomic_compare_exchange_strong(int *ptr, int *expected, int desired)
{
    return __atomic_compare_exchange_n(ptr, expected, desired, 0, __ATOMIC_SEQ_CST, __ATOMIC_ACQUIRE);
}

_Bool atomic_compare_exchange_weak(int *ptr, int *expected, int desired)
{
    return __atomic_compare_exchange_n(ptr, expected, desired, 1, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED);
}

_Bool atomic_compare_exchange_dynamic_weak(int *ptr, int *expected, int desired, _Bool weak)
{
    return __atomic_compare_exchange_n(ptr, expected, desired, weak, __ATOMIC_RELEASE, __ATOMIC_RELAXED);
}

_Bool atomic_compare_exchange_dynamic_order(int *ptr, int *expected, int desired, int success, int failure)
{
    return __atomic_compare_exchange_n(ptr, expected, desired, 0, success, failure);
}

_Bool atomic_compare_exchange_pointer(int **ptr, int **expected, int *desired)
{
    return __atomic_compare_exchange_n(ptr, expected, desired, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

_Bool atomic_compare_exchange_generic(struct AtomicPair *ptr, struct AtomicPair *expected,
                                      struct AtomicPair *desired, int weak)
{
    return __atomic_compare_exchange(ptr, expected, desired, weak, __ATOMIC_SEQ_CST, __ATOMIC_ACQUIRE);
}

_Bool atomic_compare_exchange_float(float *ptr, float *expected, float *desired)
{
    return __atomic_compare_exchange(ptr, expected, desired, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

_Bool atomic_compare_exchange_libcall(struct AtomicTriple *ptr, struct AtomicTriple *expected,
                                      struct AtomicTriple *desired)
{
    return __atomic_compare_exchange(ptr, expected, desired, 0, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED);
}

int atomic_fetch_add(int *ptr, int value)
{
    return __atomic_fetch_add(ptr, value, __ATOMIC_SEQ_CST);
}

int atomic_fetch_add_dynamic(int *ptr, int value, int order)
{
    return __atomic_fetch_add(ptr, value, order);
}

int atomic_fetch_sub(int *ptr, int value)
{
    return __atomic_fetch_sub(ptr, value, __ATOMIC_RELAXED);
}

int atomic_fetch_and(int *ptr, int value)
{
    return __atomic_fetch_and(ptr, value, __ATOMIC_ACQUIRE);
}

int atomic_fetch_or(int *ptr, int value)
{
    return __atomic_fetch_or(ptr, value, __ATOMIC_RELEASE);
}

int atomic_fetch_xor(int *ptr, int value)
{
    return __atomic_fetch_xor(ptr, value, __ATOMIC_ACQ_REL);
}

int atomic_fetch_nand(int *ptr, int value)
{
    return __atomic_fetch_nand(ptr, value, __ATOMIC_SEQ_CST);
}

int atomic_fetch_max(int *ptr, int value)
{
    return __atomic_fetch_max(ptr, value, __ATOMIC_SEQ_CST);
}

unsigned atomic_fetch_max_unsigned(unsigned *ptr, unsigned value)
{
    return __atomic_fetch_max(ptr, value, __ATOMIC_SEQ_CST);
}

int atomic_fetch_min(int *ptr, int value)
{
    return __atomic_fetch_min(ptr, value, __ATOMIC_SEQ_CST);
}

unsigned atomic_fetch_min_unsigned(unsigned *ptr, unsigned value)
{
    return __atomic_fetch_min(ptr, value, __ATOMIC_SEQ_CST);
}

unsigned atomic_fetch_uinc(unsigned *ptr, unsigned value)
{
    return __atomic_fetch_uinc(ptr, value, __ATOMIC_SEQ_CST);
}

unsigned atomic_fetch_udec(unsigned *ptr, unsigned value)
{
    return __atomic_fetch_udec(ptr, value, __ATOMIC_RELAXED);
}

char atomic_fetch_add_char(char *ptr, char value)
{
    return __atomic_fetch_add(ptr, value, __ATOMIC_SEQ_CST);
}

long long atomic_fetch_add_long_long(long long *ptr, long long value)
{
    return __atomic_fetch_add(ptr, value, __ATOMIC_SEQ_CST);
}

_Bool atomic_fetch_or_bool(_Bool *ptr, _Bool value)
{
    return __atomic_fetch_or(ptr, value, __ATOMIC_SEQ_CST);
}

int *atomic_fetch_add_pointer(int **ptr, long value)
{
    return __atomic_fetch_add(ptr, value, __ATOMIC_SEQ_CST);
}

int *atomic_fetch_sub_pointer(int **ptr, long value)
{
    return __atomic_sub_fetch(ptr, value, __ATOMIC_SEQ_CST);
}

float atomic_fetch_add_float(float *ptr, float value)
{
    return __atomic_fetch_add(ptr, value, __ATOMIC_SEQ_CST);
}

double atomic_fetch_sub_double(double *ptr, double value)
{
    return __atomic_fetch_sub(ptr, value, __ATOMIC_SEQ_CST);
}

float atomic_fetch_max_float(float *ptr, float value)
{
    return __atomic_fetch_max(ptr, value, __ATOMIC_SEQ_CST);
}

double atomic_fetch_min_double(double *ptr, double value)
{
    return __atomic_fetch_min(ptr, value, __ATOMIC_SEQ_CST);
}

float atomic_fetch_fminimum(float *ptr, float value)
{
    return __atomic_fetch_fminimum(ptr, value, __ATOMIC_SEQ_CST);
}

float atomic_fetch_fmaximum(float *ptr, float value)
{
    return __atomic_fetch_fmaximum(ptr, value, __ATOMIC_SEQ_CST);
}

double atomic_fetch_fminimum_num(double *ptr, double value)
{
    return __atomic_fetch_fminimum_num(ptr, value, __ATOMIC_SEQ_CST);
}

double atomic_fetch_fmaximum_num(double *ptr, double value)
{
    return __atomic_fetch_fmaximum_num(ptr, value, __ATOMIC_SEQ_CST);
}

int atomic_add_fetch(int *ptr, int value)
{
    return __atomic_add_fetch(ptr, value, __ATOMIC_SEQ_CST);
}

int atomic_sub_fetch(int *ptr, int value)
{
    return __atomic_sub_fetch(ptr, value, __ATOMIC_SEQ_CST);
}

int atomic_and_fetch(int *ptr, int value)
{
    return __atomic_and_fetch(ptr, value, __ATOMIC_SEQ_CST);
}

int atomic_or_fetch(int *ptr, int value)
{
    return __atomic_or_fetch(ptr, value, __ATOMIC_SEQ_CST);
}

int atomic_xor_fetch(int *ptr, int value)
{
    return __atomic_xor_fetch(ptr, value, __ATOMIC_SEQ_CST);
}

int atomic_nand_fetch(int *ptr, int value)
{
    return __atomic_nand_fetch(ptr, value, __ATOMIC_SEQ_CST);
}

int atomic_max_fetch(int *ptr, int value)
{
    return __atomic_max_fetch(ptr, value, __ATOMIC_SEQ_CST);
}

unsigned atomic_max_fetch_unsigned(unsigned *ptr, unsigned value)
{
    return __atomic_max_fetch(ptr, value, __ATOMIC_SEQ_CST);
}

int atomic_min_fetch(int *ptr, int value)
{
    return __atomic_min_fetch(ptr, value, __ATOMIC_SEQ_CST);
}

unsigned atomic_min_fetch_unsigned(unsigned *ptr, unsigned value)
{
    return __atomic_min_fetch(ptr, value, __ATOMIC_SEQ_CST);
}

float atomic_add_fetch_float(float *ptr, float value)
{
    return __atomic_add_fetch(ptr, value, __ATOMIC_SEQ_CST);
}

double atomic_sub_fetch_double(double *ptr, double value)
{
    return __atomic_sub_fetch(ptr, value, __ATOMIC_SEQ_CST);
}

float atomic_max_fetch_float(float *ptr, float value)
{
    return __atomic_max_fetch(ptr, value, __ATOMIC_SEQ_CST);
}

double atomic_min_fetch_double(double *ptr, double value)
{
    return __atomic_min_fetch(ptr, value, __ATOMIC_SEQ_CST);
}

_Bool atomic_test_and_set(void *ptr)
{
    return __atomic_test_and_set(ptr, __ATOMIC_SEQ_CST);
}

_Bool atomic_test_and_set_dynamic(_Bool *ptr, int order)
{
    return __atomic_test_and_set(ptr, order);
}

void atomic_clear(_Bool *ptr)
{
    __atomic_clear(ptr, __ATOMIC_RELEASE);
}

void atomic_clear_dynamic(void *ptr, int order)
{
    __atomic_clear(ptr, order);
}

void atomic_thread_fence(void)
{
    __atomic_thread_fence(__ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_CONSUME);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    __atomic_thread_fence(__ATOMIC_ACQ_REL);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
}

void atomic_thread_fence_dynamic(int order)
{
    __atomic_thread_fence(order);
}

void atomic_signal_fence(void)
{
    __atomic_signal_fence(__ATOMIC_ACQUIRE);
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
}

void atomic_signal_fence_dynamic(int order)
{
    __atomic_signal_fence(order);
}
