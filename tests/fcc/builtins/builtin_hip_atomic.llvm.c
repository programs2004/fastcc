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

typedef int v2i __attribute__((vector_size(8)));

int hip_atomic_load_single_thread(int *ptr)
{
    return __hip_atomic_load(ptr, __ATOMIC_SEQ_CST, 1);
}

int hip_atomic_load_wavefront(int *ptr)
{
    return __hip_atomic_load(ptr, __ATOMIC_ACQUIRE, 2);
}

int hip_atomic_load_workgroup(int *ptr)
{
    return __hip_atomic_load(ptr, __ATOMIC_RELAXED, 3);
}

int hip_atomic_load_agent(int *ptr)
{
    return __hip_atomic_load(ptr, __ATOMIC_CONSUME, 4);
}

int hip_atomic_load_system(int *ptr)
{
    return __hip_atomic_load(ptr, __ATOMIC_SEQ_CST, 5);
}

int hip_atomic_load_cluster(int *ptr)
{
    return __hip_atomic_load(ptr, __ATOMIC_SEQ_CST, 6);
}

int hip_atomic_load_dynamic_scope(int *ptr, int scope)
{
    return __hip_atomic_load(ptr, __ATOMIC_SEQ_CST, scope);
}

int hip_atomic_load_dynamic(int *ptr, int order, int scope)
{
    return __hip_atomic_load(ptr, order, scope);
}

float hip_atomic_load_float(float *ptr, int scope)
{
    return __hip_atomic_load(ptr, __ATOMIC_SEQ_CST, scope);
}

int *hip_atomic_load_pointer(int **ptr)
{
    return __hip_atomic_load(ptr, __ATOMIC_ACQUIRE, 4);
}


_Complex float hip_atomic_load_complex(_Complex float *ptr, int scope)
{
    return __hip_atomic_load(ptr, __ATOMIC_SEQ_CST, scope);
}

v2i hip_atomic_load_vector(v2i *ptr, int scope)
{
    return __hip_atomic_load(ptr, __ATOMIC_SEQ_CST, scope);
}

void hip_atomic_store(int *ptr, int value)
{
    __hip_atomic_store(ptr, value, __ATOMIC_RELEASE, 4);
}

void hip_atomic_store_dynamic(int *ptr, int value, int order, int scope)
{
    __hip_atomic_store(ptr, value, order, scope);
}

void hip_atomic_store_bool(_Bool *ptr, _Bool value, int scope)
{
    __hip_atomic_store(ptr, value, __ATOMIC_SEQ_CST, scope);
}


void hip_atomic_store_complex(_Complex float *ptr, _Complex float value, int scope)
{
    __hip_atomic_store(ptr, value, __ATOMIC_SEQ_CST, scope);
}

int hip_atomic_exchange(int *ptr, int value)
{
    return __hip_atomic_exchange(ptr, value, __ATOMIC_ACQ_REL, 3);
}

int hip_atomic_exchange_dynamic(int *ptr, int value, int order, int scope)
{
    return __hip_atomic_exchange(ptr, value, order, scope);
}

float hip_atomic_exchange_float(float *ptr, float value, int scope)
{
    return __hip_atomic_exchange(ptr, value, __ATOMIC_SEQ_CST, scope);
}


v2i hip_atomic_exchange_vector(v2i *ptr, v2i value, int scope)
{
    return __hip_atomic_exchange(ptr, value, __ATOMIC_SEQ_CST, scope);
}

_Bool hip_atomic_compare_exchange_strong(int *ptr, int *expected, int desired)
{
    return __hip_atomic_compare_exchange_strong(ptr, expected, desired, __ATOMIC_SEQ_CST, __ATOMIC_ACQUIRE, 5);
}

_Bool hip_atomic_compare_exchange_weak(int *ptr, int *expected, int desired, int scope)
{
    return __hip_atomic_compare_exchange_weak(ptr, expected, desired, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED, scope);
}

_Bool hip_atomic_compare_exchange_dynamic(int *ptr, int *expected, int desired, int success, int failure,
                                          int scope)
{
    return __hip_atomic_compare_exchange_strong(ptr, expected, desired, success, failure, scope);
}

_Bool hip_atomic_compare_exchange_pointer(int **ptr, int **expected, int *desired, int scope)
{
    return __hip_atomic_compare_exchange_weak(ptr, expected, desired, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST, scope);
}

_Bool hip_atomic_compare_exchange_float(float *ptr, float *expected, float desired)
{
    return __hip_atomic_compare_exchange_strong(ptr, expected, desired, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST, 2);
}


_Bool hip_atomic_compare_exchange_complex(_Complex float *ptr, _Complex float *expected, _Complex float desired,
                                          int scope)
{
    return __hip_atomic_compare_exchange_weak(ptr, expected, desired, __ATOMIC_SEQ_CST, __ATOMIC_ACQUIRE, scope);
}

int hip_atomic_fetch_add(int *ptr, int value)
{
    return __hip_atomic_fetch_add(ptr, value, __ATOMIC_SEQ_CST, 5);
}

int hip_atomic_fetch_add_dynamic(int *ptr, int value, int order, int scope)
{
    return __hip_atomic_fetch_add(ptr, value, order, scope);
}

int *hip_atomic_fetch_add_pointer(int **ptr, long value, int scope)
{
    return __hip_atomic_fetch_add(ptr, value, __ATOMIC_SEQ_CST, scope);
}

float hip_atomic_fetch_add_float(float *ptr, float value, int scope)
{
    return __hip_atomic_fetch_add(ptr, value, __ATOMIC_SEQ_CST, scope);
}

int hip_atomic_fetch_sub(int *ptr, int value, int scope)
{
    return __hip_atomic_fetch_sub(ptr, value, __ATOMIC_RELEASE, scope);
}

double *hip_atomic_fetch_sub_pointer(double **ptr, int value)
{
    return __hip_atomic_fetch_sub(ptr, value, __ATOMIC_SEQ_CST, 3);
}

double hip_atomic_fetch_sub_double(double *ptr, double value, int scope)
{
    return __hip_atomic_fetch_sub(ptr, value, __ATOMIC_SEQ_CST, scope);
}

int hip_atomic_fetch_and(int *ptr, int value, int scope)
{
    return __hip_atomic_fetch_and(ptr, value, __ATOMIC_SEQ_CST, scope);
}

int hip_atomic_fetch_or(int *ptr, int value, int order, int scope)
{
    return __hip_atomic_fetch_or(ptr, value, order, scope);
}

long hip_atomic_fetch_xor(long *ptr, long value, int scope)
{
    return __hip_atomic_fetch_xor(ptr, value, __ATOMIC_ACQUIRE, scope);
}

int hip_atomic_fetch_max(int *ptr, int value, int scope)
{
    return __hip_atomic_fetch_max(ptr, value, __ATOMIC_SEQ_CST, scope);
}

unsigned hip_atomic_fetch_min_unsigned(unsigned *ptr, unsigned value, int scope)
{
    return __hip_atomic_fetch_min(ptr, value, __ATOMIC_SEQ_CST, scope);
}

float hip_atomic_fetch_max_float(float *ptr, float value, int scope)
{
    return __hip_atomic_fetch_max(ptr, value, __ATOMIC_SEQ_CST, scope);
}

double hip_atomic_fetch_min_double(double *ptr, double value)
{
    return __hip_atomic_fetch_min(ptr, value, __ATOMIC_RELAXED, 1);
}
