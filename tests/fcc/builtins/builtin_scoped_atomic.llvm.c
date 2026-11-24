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

static_assert(__MEMORY_SCOPE_SYSTEM == 0);
static_assert(__MEMORY_SCOPE_DEVICE == 1);
static_assert(__MEMORY_SCOPE_WRKGRP == 2);
static_assert(__MEMORY_SCOPE_WVFRNT == 3);
static_assert(__MEMORY_SCOPE_SINGLE == 4);
static_assert(__MEMORY_SCOPE_CLUSTR == 5);

struct AtomicPair {
    int first;
    int second;
};

struct AtomicTriple {
    char bytes[3];
};

int scoped_atomic_load_system(int *ptr)
{
    return __scoped_atomic_load_n(ptr, __ATOMIC_SEQ_CST, __MEMORY_SCOPE_SYSTEM);
}

int scoped_atomic_load_device(int *ptr)
{
    return __scoped_atomic_load_n(ptr, __ATOMIC_ACQUIRE, __MEMORY_SCOPE_DEVICE);
}

int scoped_atomic_load_workgroup(int *ptr)
{
    return __scoped_atomic_load_n(ptr, __ATOMIC_RELAXED, __MEMORY_SCOPE_WRKGRP);
}

int scoped_atomic_load_wavefront(int *ptr)
{
    return __scoped_atomic_load_n(ptr, __ATOMIC_CONSUME, __MEMORY_SCOPE_WVFRNT);
}

int scoped_atomic_load_single(int *ptr)
{
    return __scoped_atomic_load_n(ptr, __ATOMIC_SEQ_CST, __MEMORY_SCOPE_SINGLE);
}

int scoped_atomic_load_cluster(int *ptr)
{
    return __scoped_atomic_load_n(ptr, __ATOMIC_SEQ_CST, __MEMORY_SCOPE_CLUSTR);
}

int scoped_atomic_load_dynamic_scope(int *ptr, int scope)
{
    return __scoped_atomic_load_n(ptr, __ATOMIC_SEQ_CST, scope);
}

int scoped_atomic_load_dynamic(int *ptr, int order, int scope)
{
    return __scoped_atomic_load_n(ptr, order, scope);
}

int scoped_atomic_load_dynamic_order(int *ptr, int order)
{
    return __scoped_atomic_load_n(ptr, order, __MEMORY_SCOPE_DEVICE);
}

void scoped_atomic_load_generic(int *ptr, int *ret, int scope)
{
    __scoped_atomic_load(ptr, ret, __ATOMIC_ACQUIRE, scope);
}

void scoped_atomic_load_record(struct AtomicPair *ptr, struct AtomicPair *ret)
{
    __scoped_atomic_load(ptr, ret, __ATOMIC_SEQ_CST, __MEMORY_SCOPE_WRKGRP);
}

void scoped_atomic_load_libcall(struct AtomicTriple *ptr, struct AtomicTriple *ret, int order, int scope)
{
    __scoped_atomic_load(ptr, ret, order, scope);
}

float scoped_atomic_load_float(float *ptr, int scope)
{
    return __scoped_atomic_load_n(ptr, __ATOMIC_SEQ_CST, scope);
}

int *scoped_atomic_load_pointer(int **ptr)
{
    return __scoped_atomic_load_n(ptr, __ATOMIC_SEQ_CST, __MEMORY_SCOPE_SINGLE);
}

void scoped_atomic_store(int *ptr, int value)
{
    __scoped_atomic_store_n(ptr, value, __ATOMIC_RELEASE, __MEMORY_SCOPE_DEVICE);
}

void scoped_atomic_store_dynamic(int *ptr, int value, int order, int scope)
{
    __scoped_atomic_store_n(ptr, value, order, scope);
}

void scoped_atomic_store_generic(int *ptr, int *value, int scope)
{
    __scoped_atomic_store(ptr, value, __ATOMIC_SEQ_CST, scope);
}

void scoped_atomic_store_libcall(struct AtomicTriple *ptr, struct AtomicTriple *value, int scope)
{
    __scoped_atomic_store(ptr, value, __ATOMIC_RELEASE, scope);
}

_Bool scoped_atomic_store_bool(_Bool *ptr, _Bool value, int scope)
{
    __scoped_atomic_store_n(ptr, value, __ATOMIC_SEQ_CST, scope);
    return value;
}

int scoped_atomic_exchange(int *ptr, int value)
{
    return __scoped_atomic_exchange_n(ptr, value, __ATOMIC_ACQ_REL, __MEMORY_SCOPE_WVFRNT);
}

int scoped_atomic_exchange_dynamic(int *ptr, int value, int order, int scope)
{
    return __scoped_atomic_exchange_n(ptr, value, order, scope);
}

void scoped_atomic_exchange_generic(int *ptr, int *value, int *ret, int scope)
{
    __scoped_atomic_exchange(ptr, value, ret, __ATOMIC_SEQ_CST, scope);
}

float scoped_atomic_exchange_float(float *ptr, float value, int scope)
{
    return __scoped_atomic_exchange_n(ptr, value, __ATOMIC_RELAXED, scope);
}

_Bool scoped_atomic_compare_exchange(int *ptr, int *expected, int desired)
{
    return __scoped_atomic_compare_exchange_n(ptr, expected, desired, 0, __ATOMIC_SEQ_CST, __ATOMIC_ACQUIRE,
                                              __MEMORY_SCOPE_DEVICE);
}

_Bool scoped_atomic_compare_exchange_weak(int *ptr, int *expected, int desired, int scope)
{
    return __scoped_atomic_compare_exchange_n(ptr, expected, desired, 1, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED, scope);
}

_Bool scoped_atomic_compare_exchange_dynamic(int *ptr, int *expected, int desired, _Bool weak, int success,
                                             int failure, int scope)
{
    return __scoped_atomic_compare_exchange_n(ptr, expected, desired, weak, success, failure, scope);
}

_Bool scoped_atomic_compare_exchange_generic(struct AtomicPair *ptr, struct AtomicPair *expected,
                                             struct AtomicPair *desired, int scope)
{
    return __scoped_atomic_compare_exchange(ptr, expected, desired, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST, scope);
}

_Bool scoped_atomic_compare_exchange_float(float *ptr, float *expected, float *desired, int scope)
{
    return __scoped_atomic_compare_exchange(ptr, expected, desired, 1, __ATOMIC_RELEASE, __ATOMIC_RELAXED, scope);
}

_Bool scoped_atomic_compare_exchange_libcall(struct AtomicTriple *ptr, struct AtomicTriple *expected,
                                             struct AtomicTriple *desired, int scope)
{
    return __scoped_atomic_compare_exchange(ptr, expected, desired, 0, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED, scope);
}

int scoped_atomic_fetch_add(int *ptr, int value)
{
    return __scoped_atomic_fetch_add(ptr, value, __ATOMIC_RELAXED, __MEMORY_SCOPE_SYSTEM);
}

int scoped_atomic_fetch_add_dynamic(int *ptr, int value, int order, int scope)
{
    return __scoped_atomic_fetch_add(ptr, value, order, scope);
}

int scoped_atomic_fetch_sub(int *ptr, int value, int scope)
{
    return __scoped_atomic_fetch_sub(ptr, value, __ATOMIC_ACQUIRE, scope);
}

int scoped_atomic_fetch_and(int *ptr, int value, int scope)
{
    return __scoped_atomic_fetch_and(ptr, value, __ATOMIC_RELEASE, scope);
}

int scoped_atomic_fetch_or(int *ptr, int value, int scope)
{
    return __scoped_atomic_fetch_or(ptr, value, __ATOMIC_ACQ_REL, scope);
}

int scoped_atomic_fetch_xor(int *ptr, int value, int scope)
{
    return __scoped_atomic_fetch_xor(ptr, value, __ATOMIC_SEQ_CST, scope);
}

int scoped_atomic_fetch_nand(int *ptr, int value, int scope)
{
    return __scoped_atomic_fetch_nand(ptr, value, __ATOMIC_SEQ_CST, scope);
}

int scoped_atomic_fetch_max(int *ptr, int value, int scope)
{
    return __scoped_atomic_fetch_max(ptr, value, __ATOMIC_SEQ_CST, scope);
}

unsigned scoped_atomic_fetch_min_unsigned(unsigned *ptr, unsigned value, int scope)
{
    return __scoped_atomic_fetch_min(ptr, value, __ATOMIC_SEQ_CST, scope);
}

unsigned scoped_atomic_fetch_uinc(unsigned *ptr, unsigned value, int scope)
{
    return __scoped_atomic_fetch_uinc(ptr, value, __ATOMIC_SEQ_CST, scope);
}

unsigned scoped_atomic_fetch_udec(unsigned *ptr, unsigned value, int scope)
{
    return __scoped_atomic_fetch_udec(ptr, value, __ATOMIC_SEQ_CST, scope);
}

int *scoped_atomic_fetch_add_pointer(int **ptr, long value, int scope)
{
    return __scoped_atomic_fetch_add(ptr, value, __ATOMIC_SEQ_CST, scope);
}

float scoped_atomic_fetch_add_float(float *ptr, float value, int scope)
{
    return __scoped_atomic_fetch_add(ptr, value, __ATOMIC_SEQ_CST, scope);
}

double scoped_atomic_fetch_min_double(double *ptr, double value, int scope)
{
    return __scoped_atomic_fetch_min(ptr, value, __ATOMIC_SEQ_CST, scope);
}

float scoped_atomic_fetch_fminimum(float *ptr, float value, int scope)
{
    return __scoped_atomic_fetch_fminimum(ptr, value, __ATOMIC_SEQ_CST, scope);
}

float scoped_atomic_fetch_fmaximum(float *ptr, float value, int scope)
{
    return __scoped_atomic_fetch_fmaximum(ptr, value, __ATOMIC_SEQ_CST, scope);
}

double scoped_atomic_fetch_fminimum_num(double *ptr, double value, int scope)
{
    return __scoped_atomic_fetch_fminimum_num(ptr, value, __ATOMIC_SEQ_CST, scope);
}

double scoped_atomic_fetch_fmaximum_num(double *ptr, double value, int scope)
{
    return __scoped_atomic_fetch_fmaximum_num(ptr, value, __ATOMIC_SEQ_CST, scope);
}

int scoped_atomic_add_fetch(int *ptr, int value, int scope)
{
    return __scoped_atomic_add_fetch(ptr, value, __ATOMIC_SEQ_CST, scope);
}

int scoped_atomic_sub_fetch(int *ptr, int value, int order, int scope)
{
    return __scoped_atomic_sub_fetch(ptr, value, order, scope);
}

int scoped_atomic_and_fetch(int *ptr, int value, int scope)
{
    return __scoped_atomic_and_fetch(ptr, value, __ATOMIC_SEQ_CST, scope);
}

int scoped_atomic_or_fetch(int *ptr, int value, int scope)
{
    return __scoped_atomic_or_fetch(ptr, value, __ATOMIC_SEQ_CST, scope);
}

int scoped_atomic_xor_fetch(int *ptr, int value, int scope)
{
    return __scoped_atomic_xor_fetch(ptr, value, __ATOMIC_SEQ_CST, scope);
}

int scoped_atomic_nand_fetch(int *ptr, int value, int scope)
{
    return __scoped_atomic_nand_fetch(ptr, value, __ATOMIC_SEQ_CST, scope);
}

int scoped_atomic_max_fetch(int *ptr, int value, int scope)
{
    return __scoped_atomic_max_fetch(ptr, value, __ATOMIC_SEQ_CST, scope);
}

float scoped_atomic_min_fetch_float(float *ptr, float value, int scope)
{
    return __scoped_atomic_min_fetch(ptr, value, __ATOMIC_SEQ_CST, scope);
}

void scoped_atomic_thread_fence(void)
{
    __scoped_atomic_thread_fence(__ATOMIC_SEQ_CST, __MEMORY_SCOPE_SINGLE);
}

void scoped_atomic_thread_fence_relaxed(int scope)
{
    __scoped_atomic_thread_fence(__ATOMIC_RELAXED, scope);
}

void scoped_atomic_thread_fence_invalid_scope(void)
{
    __scoped_atomic_thread_fence(__ATOMIC_ACQUIRE, 77);
}

void scoped_atomic_thread_fence_dynamic_scope(int scope)
{
    __scoped_atomic_thread_fence(__ATOMIC_RELEASE, scope);
}

void scoped_atomic_thread_fence_dynamic_order(int order)
{
    __scoped_atomic_thread_fence(order, __MEMORY_SCOPE_DEVICE);
}

void scoped_atomic_thread_fence_dynamic(int order, int scope)
{
    __scoped_atomic_thread_fence(order, scope);
}
