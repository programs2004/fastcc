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

struct OpenCLElement {
    int value[3];
};

void opencl_atomic_init(_Atomic int *ptr, int value)
{
    __opencl_atomic_init(ptr, value);
}

void opencl_atomic_init_convert(_Atomic char *ptr, int value)
{
    __opencl_atomic_init(ptr, value);
}

int opencl_atomic_load_work_group(_Atomic int *ptr)
{
    return __opencl_atomic_load(ptr, __ATOMIC_SEQ_CST, __OPENCL_MEMORY_SCOPE_WORK_GROUP);
}

int opencl_atomic_load_device(_Atomic int *ptr)
{
    return __opencl_atomic_load(ptr, __ATOMIC_ACQUIRE, __OPENCL_MEMORY_SCOPE_DEVICE);
}

int opencl_atomic_load_all_svm_devices(_Atomic int *ptr)
{
    return __opencl_atomic_load(ptr, __ATOMIC_RELAXED, __OPENCL_MEMORY_SCOPE_ALL_SVM_DEVICES);
}

int opencl_atomic_load_sub_group(_Atomic int *ptr)
{
    return __opencl_atomic_load(ptr, __ATOMIC_CONSUME, __OPENCL_MEMORY_SCOPE_SUB_GROUP);
}

int opencl_atomic_load_dynamic_scope(_Atomic int *ptr, int scope)
{
    return __opencl_atomic_load(ptr, __ATOMIC_SEQ_CST, scope);
}

int opencl_atomic_load_dynamic(_Atomic int *ptr, int order, int scope)
{
    return __opencl_atomic_load(ptr, order, scope);
}

int opencl_atomic_load_const(const _Atomic int *ptr, int scope)
{
    return __opencl_atomic_load(ptr, __ATOMIC_SEQ_CST, scope);
}

float opencl_atomic_load_float(_Atomic float *ptr, int scope)
{
    return __opencl_atomic_load(ptr, __ATOMIC_SEQ_CST, scope);
}

int *opencl_atomic_load_pointer(_Atomic(int *) *ptr)
{
    return __opencl_atomic_load(ptr, __ATOMIC_ACQUIRE, 2);
}

void opencl_atomic_store(_Atomic int *ptr, int value)
{
    __opencl_atomic_store(ptr, value, __ATOMIC_RELEASE, 2);
}

void opencl_atomic_store_dynamic(_Atomic int *ptr, int value, int order, int scope)
{
    __opencl_atomic_store(ptr, value, order, scope);
}

void opencl_atomic_store_bool(_Atomic _Bool *ptr, _Bool value, int scope)
{
    __opencl_atomic_store(ptr, value, __ATOMIC_SEQ_CST, scope);
}

void opencl_atomic_store_float(_Atomic float *ptr, double value, int scope)
{
    __opencl_atomic_store(ptr, value, __ATOMIC_SEQ_CST, scope);
}

int opencl_atomic_exchange(_Atomic int *ptr, int value)
{
    return __opencl_atomic_exchange(ptr, value, __ATOMIC_ACQ_REL, 1);
}

int opencl_atomic_exchange_dynamic(_Atomic int *ptr, int value, int order, int scope)
{
    return __opencl_atomic_exchange(ptr, value, order, scope);
}

double opencl_atomic_exchange_double(_Atomic double *ptr, double value, int scope)
{
    return __opencl_atomic_exchange(ptr, value, __ATOMIC_SEQ_CST, scope);
}

int *opencl_atomic_exchange_pointer(_Atomic(int *) *ptr, int *value, int scope)
{
    return __opencl_atomic_exchange(ptr, value, __ATOMIC_SEQ_CST, scope);
}

_Bool opencl_atomic_compare_exchange_strong(_Atomic int *ptr, int *expected, int desired)
{
    return __opencl_atomic_compare_exchange_strong(ptr, expected, desired, __ATOMIC_SEQ_CST, __ATOMIC_ACQUIRE, 3);
}

_Bool opencl_atomic_compare_exchange_weak(_Atomic int *ptr, int *expected, int desired, int scope)
{
    return __opencl_atomic_compare_exchange_weak(ptr, expected, desired, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED, scope);
}

_Bool opencl_atomic_compare_exchange_dynamic(_Atomic int *ptr, int *expected, int desired, int success, int failure,
                                             int scope)
{
    return __opencl_atomic_compare_exchange_strong(ptr, expected, desired, success, failure, scope);
}

_Bool opencl_atomic_compare_exchange_pointer(_Atomic(int *) *ptr, int **expected, int *desired, int scope)
{
    return __opencl_atomic_compare_exchange_weak(ptr, expected, desired, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST, scope);
}

_Bool opencl_atomic_compare_exchange_float(_Atomic float *ptr, float *expected, float desired)
{
    return __opencl_atomic_compare_exchange_strong(ptr, expected, desired, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST, 4);
}

int opencl_atomic_fetch_add(_Atomic int *ptr, int value)
{
    return __opencl_atomic_fetch_add(ptr, value, __ATOMIC_SEQ_CST, 3);
}

int opencl_atomic_fetch_add_dynamic(_Atomic int *ptr, int value, int order, int scope)
{
    return __opencl_atomic_fetch_add(ptr, value, order, scope);
}

char opencl_atomic_fetch_add_char(_Atomic char *ptr, int value, int scope)
{
    return __opencl_atomic_fetch_add(ptr, value, __ATOMIC_SEQ_CST, scope);
}

int *opencl_atomic_fetch_add_pointer(_Atomic(int *) *ptr, long value, int scope)
{
    return __opencl_atomic_fetch_add(ptr, value, __ATOMIC_SEQ_CST, scope);
}

float opencl_atomic_fetch_add_float(_Atomic float *ptr, float value, int scope)
{
    return __opencl_atomic_fetch_add(ptr, value, __ATOMIC_SEQ_CST, scope);
}

int opencl_atomic_fetch_sub(_Atomic int *ptr, int value, int scope)
{
    return __opencl_atomic_fetch_sub(ptr, value, __ATOMIC_RELEASE, scope);
}

struct OpenCLElement *opencl_atomic_fetch_sub_pointer(_Atomic(struct OpenCLElement *) *ptr, short value, int order)
{
    return __opencl_atomic_fetch_sub(ptr, value, order, 1);
}

double opencl_atomic_fetch_sub_double(_Atomic double *ptr, double value, int scope)
{
    return __opencl_atomic_fetch_sub(ptr, value, __ATOMIC_SEQ_CST, scope);
}

int opencl_atomic_fetch_and(_Atomic int *ptr, int value, int scope)
{
    return __opencl_atomic_fetch_and(ptr, value, __ATOMIC_SEQ_CST, scope);
}

int opencl_atomic_fetch_or(_Atomic int *ptr, int value, int order, int scope)
{
    return __opencl_atomic_fetch_or(ptr, value, order, scope);
}

long opencl_atomic_fetch_xor(_Atomic long *ptr, long value, int scope)
{
    return __opencl_atomic_fetch_xor(ptr, value, __ATOMIC_ACQUIRE, scope);
}

_Bool opencl_atomic_fetch_or_bool(_Atomic _Bool *ptr, _Bool value, int scope)
{
    return __opencl_atomic_fetch_or(ptr, value, __ATOMIC_SEQ_CST, scope);
}

int opencl_atomic_fetch_max(_Atomic int *ptr, int value, int scope)
{
    return __opencl_atomic_fetch_max(ptr, value, __ATOMIC_SEQ_CST, scope);
}

unsigned opencl_atomic_fetch_max_unsigned(_Atomic unsigned *ptr, unsigned value)
{
    return __opencl_atomic_fetch_max(ptr, value, __ATOMIC_SEQ_CST, 2);
}

int opencl_atomic_fetch_min(_Atomic int *ptr, int value, int order, int scope)
{
    return __opencl_atomic_fetch_min(ptr, value, order, scope);
}

unsigned long long opencl_atomic_fetch_min_unsigned(_Atomic unsigned long long *ptr, unsigned long long value,
                                                    int scope)
{
    return __opencl_atomic_fetch_min(ptr, value, __ATOMIC_RELAXED, scope);
}

float opencl_atomic_fetch_max_float(_Atomic float *ptr, float value, int scope)
{
    return __opencl_atomic_fetch_max(ptr, value, __ATOMIC_SEQ_CST, scope);
}

double opencl_atomic_fetch_min_double(_Atomic double *ptr, double value)
{
    return __opencl_atomic_fetch_min(ptr, value, __ATOMIC_SEQ_CST, 4);
}
