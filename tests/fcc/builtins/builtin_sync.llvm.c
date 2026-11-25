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

enum SyncEnum { SYNC_ENUM_A, SYNC_ENUM_B };

void sync_fetch_and_add(char *c, short *s, int *i, long long *l, __int128 *q)
{
    __sync_fetch_and_add(c, 1);
    __sync_fetch_and_add(s, 2);
    __sync_fetch_and_add(i, 3);
    __sync_fetch_and_add(l, 4);
    __sync_fetch_and_add(q, 5);
}

int sync_fetch_and_add_value(int *ptr, int value)
{
    return __sync_fetch_and_add(ptr, value);
}

long long sync_fetch_and_add_sized(char *c, short *s, int *i, long long *l, __int128 *q)
{
    return __sync_fetch_and_add_1(c, 1) + __sync_fetch_and_add_2(s, 2) + __sync_fetch_and_add_4(i, 3) + __sync_fetch_and_add_8(l, 4) + __sync_fetch_and_add_16(q, 5);
}

void sync_fetch_and_sub(char *c, short *s, int *i, long long *l, __int128 *q)
{
    __sync_fetch_and_sub(c, 1);
    __sync_fetch_and_sub(s, 2);
    __sync_fetch_and_sub(i, 3);
    __sync_fetch_and_sub(l, 4);
    __sync_fetch_and_sub(q, 5);
}

int sync_fetch_and_sub_value(int *ptr, int value)
{
    return __sync_fetch_and_sub(ptr, value);
}

long long sync_fetch_and_sub_sized(char *c, short *s, int *i, long long *l, __int128 *q)
{
    return __sync_fetch_and_sub_1(c, 1) + __sync_fetch_and_sub_2(s, 2) + __sync_fetch_and_sub_4(i, 3) + __sync_fetch_and_sub_8(l, 4) + __sync_fetch_and_sub_16(q, 5);
}

void sync_fetch_and_or(char *c, short *s, int *i, long long *l, __int128 *q)
{
    __sync_fetch_and_or(c, 1);
    __sync_fetch_and_or(s, 2);
    __sync_fetch_and_or(i, 3);
    __sync_fetch_and_or(l, 4);
    __sync_fetch_and_or(q, 5);
}

int sync_fetch_and_or_value(int *ptr, int value)
{
    return __sync_fetch_and_or(ptr, value);
}

long long sync_fetch_and_or_sized(char *c, short *s, int *i, long long *l, __int128 *q)
{
    return __sync_fetch_and_or_1(c, 1) + __sync_fetch_and_or_2(s, 2) + __sync_fetch_and_or_4(i, 3) + __sync_fetch_and_or_8(l, 4) + __sync_fetch_and_or_16(q, 5);
}

void sync_fetch_and_and(char *c, short *s, int *i, long long *l, __int128 *q)
{
    __sync_fetch_and_and(c, 1);
    __sync_fetch_and_and(s, 2);
    __sync_fetch_and_and(i, 3);
    __sync_fetch_and_and(l, 4);
    __sync_fetch_and_and(q, 5);
}

int sync_fetch_and_and_value(int *ptr, int value)
{
    return __sync_fetch_and_and(ptr, value);
}

long long sync_fetch_and_and_sized(char *c, short *s, int *i, long long *l, __int128 *q)
{
    return __sync_fetch_and_and_1(c, 1) + __sync_fetch_and_and_2(s, 2) + __sync_fetch_and_and_4(i, 3) + __sync_fetch_and_and_8(l, 4) + __sync_fetch_and_and_16(q, 5);
}

void sync_fetch_and_xor(char *c, short *s, int *i, long long *l, __int128 *q)
{
    __sync_fetch_and_xor(c, 1);
    __sync_fetch_and_xor(s, 2);
    __sync_fetch_and_xor(i, 3);
    __sync_fetch_and_xor(l, 4);
    __sync_fetch_and_xor(q, 5);
}

int sync_fetch_and_xor_value(int *ptr, int value)
{
    return __sync_fetch_and_xor(ptr, value);
}

long long sync_fetch_and_xor_sized(char *c, short *s, int *i, long long *l, __int128 *q)
{
    return __sync_fetch_and_xor_1(c, 1) + __sync_fetch_and_xor_2(s, 2) + __sync_fetch_and_xor_4(i, 3) + __sync_fetch_and_xor_8(l, 4) + __sync_fetch_and_xor_16(q, 5);
}

void sync_fetch_and_nand(char *c, short *s, int *i, long long *l, __int128 *q)
{
    __sync_fetch_and_nand(c, 1);
    __sync_fetch_and_nand(s, 2);
    __sync_fetch_and_nand(i, 3);
    __sync_fetch_and_nand(l, 4);
    __sync_fetch_and_nand(q, 5);
}

int sync_fetch_and_nand_value(int *ptr, int value)
{
    return __sync_fetch_and_nand(ptr, value);
}

long long sync_fetch_and_nand_sized(char *c, short *s, int *i, long long *l, __int128 *q)
{
    return __sync_fetch_and_nand_1(c, 1) + __sync_fetch_and_nand_2(s, 2) + __sync_fetch_and_nand_4(i, 3) + __sync_fetch_and_nand_8(l, 4) + __sync_fetch_and_nand_16(q, 5);
}

void sync_add_and_fetch(char *c, short *s, int *i, long long *l, __int128 *q)
{
    __sync_add_and_fetch(c, 1);
    __sync_add_and_fetch(s, 2);
    __sync_add_and_fetch(i, 3);
    __sync_add_and_fetch(l, 4);
    __sync_add_and_fetch(q, 5);
}

int sync_add_and_fetch_value(int *ptr, int value)
{
    return __sync_add_and_fetch(ptr, value);
}

long long sync_add_and_fetch_sized(char *c, short *s, int *i, long long *l, __int128 *q)
{
    return __sync_add_and_fetch_1(c, 1) + __sync_add_and_fetch_2(s, 2) + __sync_add_and_fetch_4(i, 3) + __sync_add_and_fetch_8(l, 4) + __sync_add_and_fetch_16(q, 5);
}

void sync_sub_and_fetch(char *c, short *s, int *i, long long *l, __int128 *q)
{
    __sync_sub_and_fetch(c, 1);
    __sync_sub_and_fetch(s, 2);
    __sync_sub_and_fetch(i, 3);
    __sync_sub_and_fetch(l, 4);
    __sync_sub_and_fetch(q, 5);
}

int sync_sub_and_fetch_value(int *ptr, int value)
{
    return __sync_sub_and_fetch(ptr, value);
}

long long sync_sub_and_fetch_sized(char *c, short *s, int *i, long long *l, __int128 *q)
{
    return __sync_sub_and_fetch_1(c, 1) + __sync_sub_and_fetch_2(s, 2) + __sync_sub_and_fetch_4(i, 3) + __sync_sub_and_fetch_8(l, 4) + __sync_sub_and_fetch_16(q, 5);
}

void sync_or_and_fetch(char *c, short *s, int *i, long long *l, __int128 *q)
{
    __sync_or_and_fetch(c, 1);
    __sync_or_and_fetch(s, 2);
    __sync_or_and_fetch(i, 3);
    __sync_or_and_fetch(l, 4);
    __sync_or_and_fetch(q, 5);
}

int sync_or_and_fetch_value(int *ptr, int value)
{
    return __sync_or_and_fetch(ptr, value);
}

long long sync_or_and_fetch_sized(char *c, short *s, int *i, long long *l, __int128 *q)
{
    return __sync_or_and_fetch_1(c, 1) + __sync_or_and_fetch_2(s, 2) + __sync_or_and_fetch_4(i, 3) + __sync_or_and_fetch_8(l, 4) + __sync_or_and_fetch_16(q, 5);
}

void sync_and_and_fetch(char *c, short *s, int *i, long long *l, __int128 *q)
{
    __sync_and_and_fetch(c, 1);
    __sync_and_and_fetch(s, 2);
    __sync_and_and_fetch(i, 3);
    __sync_and_and_fetch(l, 4);
    __sync_and_and_fetch(q, 5);
}

int sync_and_and_fetch_value(int *ptr, int value)
{
    return __sync_and_and_fetch(ptr, value);
}

long long sync_and_and_fetch_sized(char *c, short *s, int *i, long long *l, __int128 *q)
{
    return __sync_and_and_fetch_1(c, 1) + __sync_and_and_fetch_2(s, 2) + __sync_and_and_fetch_4(i, 3) + __sync_and_and_fetch_8(l, 4) + __sync_and_and_fetch_16(q, 5);
}

void sync_xor_and_fetch(char *c, short *s, int *i, long long *l, __int128 *q)
{
    __sync_xor_and_fetch(c, 1);
    __sync_xor_and_fetch(s, 2);
    __sync_xor_and_fetch(i, 3);
    __sync_xor_and_fetch(l, 4);
    __sync_xor_and_fetch(q, 5);
}

int sync_xor_and_fetch_value(int *ptr, int value)
{
    return __sync_xor_and_fetch(ptr, value);
}

long long sync_xor_and_fetch_sized(char *c, short *s, int *i, long long *l, __int128 *q)
{
    return __sync_xor_and_fetch_1(c, 1) + __sync_xor_and_fetch_2(s, 2) + __sync_xor_and_fetch_4(i, 3) + __sync_xor_and_fetch_8(l, 4) + __sync_xor_and_fetch_16(q, 5);
}

void sync_nand_and_fetch(char *c, short *s, int *i, long long *l, __int128 *q)
{
    __sync_nand_and_fetch(c, 1);
    __sync_nand_and_fetch(s, 2);
    __sync_nand_and_fetch(i, 3);
    __sync_nand_and_fetch(l, 4);
    __sync_nand_and_fetch(q, 5);
}

int sync_nand_and_fetch_value(int *ptr, int value)
{
    return __sync_nand_and_fetch(ptr, value);
}

long long sync_nand_and_fetch_sized(char *c, short *s, int *i, long long *l, __int128 *q)
{
    return __sync_nand_and_fetch_1(c, 1) + __sync_nand_and_fetch_2(s, 2) + __sync_nand_and_fetch_4(i, 3) + __sync_nand_and_fetch_8(l, 4) + __sync_nand_and_fetch_16(q, 5);
}

void sync_lock_test_and_set(char *c, short *s, int *i, long long *l, __int128 *q)
{
    __sync_lock_test_and_set(c, 1);
    __sync_lock_test_and_set(s, 2);
    __sync_lock_test_and_set(i, 3);
    __sync_lock_test_and_set(l, 4);
    __sync_lock_test_and_set(q, 5);
}

int sync_lock_test_and_set_value(int *ptr, int value)
{
    return __sync_lock_test_and_set(ptr, value);
}

long long sync_lock_test_and_set_sized(char *c, short *s, int *i, long long *l, __int128 *q)
{
    return __sync_lock_test_and_set_1(c, 1) + __sync_lock_test_and_set_2(s, 2) + __sync_lock_test_and_set_4(i, 3) + __sync_lock_test_and_set_8(l, 4) + __sync_lock_test_and_set_16(q, 5);
}

void sync_swap(char *c, short *s, int *i, long long *l, __int128 *q)
{
    __sync_swap(c, 1);
    __sync_swap(s, 2);
    __sync_swap(i, 3);
    __sync_swap(l, 4);
    __sync_swap(q, 5);
}

int sync_swap_value(int *ptr, int value)
{
    return __sync_swap(ptr, value);
}

long long sync_swap_sized(char *c, short *s, int *i, long long *l, __int128 *q)
{
    return __sync_swap_1(c, 1) + __sync_swap_2(s, 2) + __sync_swap_4(i, 3) + __sync_swap_8(l, 4) + __sync_swap_16(q, 5);
}

void sync_lock_release(char *c, short *s, int *i, long long *l, __int128 *q)
{
    __sync_lock_release(c);
    __sync_lock_release(s);
    __sync_lock_release(i);
    __sync_lock_release(l);
    __sync_lock_release(q);
}

void sync_lock_release_sized(char *c, short *s, int *i, long long *l, __int128 *q)
{
    __sync_lock_release_1(c);
    __sync_lock_release_2(s);
    __sync_lock_release_4(i);
    __sync_lock_release_8(l);
    __sync_lock_release_16(q);
}

int sync_size_from_pointee(int *ptr)
{
    return __sync_fetch_and_add_1(ptr, 1) + __sync_or_and_fetch_8(ptr, 2);
}

_Bool sync_bool(_Bool *ptr, _Bool value)
{
    __sync_lock_release(ptr);
    _Bool old = __sync_fetch_and_or(ptr, value);
    return __sync_add_and_fetch(ptr, old);
}

int *sync_pointer(int **ptr, int *value)
{
    __sync_lock_release(ptr);
    int *old = __sync_fetch_and_add(ptr, value);
    old = __sync_xor_and_fetch(ptr, (int *)4);
    return __sync_lock_test_and_set(ptr, old);
}

enum SyncEnum sync_enum(enum SyncEnum *ptr)
{
    return __sync_fetch_and_add(ptr, SYNC_ENUM_B) + __sync_sub_and_fetch(ptr, 1);
}

unsigned sync_unsigned(volatile unsigned *ptr, long long value)
{
    return __sync_fetch_and_sub(ptr, value) + __sync_nand_and_fetch(ptr, 1.5);
}

unsigned _BitInt(8) sync_bit_int(unsigned _BitInt(8) *ptr, _BitInt(32) *wide)
{
    __sync_fetch_and_add(wide, 1);
    return __sync_add_and_fetch(ptr, 1);
}

unsigned _BitInt(2) sync_narrow_bit_int(unsigned _BitInt(2) *ptr)
{
    return __sync_fetch_and_add(ptr, 1);
}

int sync_ignored_arguments(int *ptr, int value)
{
    __sync_lock_release(ptr, value++);
    return __sync_fetch_and_add(ptr, value, value++);
}

int sync_fetch_and_max(volatile int *ptr, int value)
{
    return __sync_fetch_and_max(ptr, value);
}

int sync_fetch_and_min(int *ptr, int value)
{
    return __sync_fetch_and_min(ptr, value);
}

unsigned sync_fetch_and_umax(volatile unsigned *ptr, unsigned value)
{
    return __sync_fetch_and_umax(ptr, value);
}

unsigned sync_fetch_and_umin(unsigned *ptr, long long value)
{
    return __sync_fetch_and_umin(ptr, value);
}

void sync_synchronize_builtin(void)
{
    __sync_synchronize();
}
