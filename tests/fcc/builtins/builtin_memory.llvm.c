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

#include <stddef.h>

void *memchr(const void *, int, size_t);
int memcmp(const void *, const void *, size_t);
void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
void *memset(void *, int, size_t);

constexpr unsigned char memory_array[] = {'a', 'b', 'c', '\0'};

static_assert(__builtin_bcmp("abc", "abc", 3) == 0);
static_assert(__builtin_bcmp("abc", "abd", 3) != 0);
static_assert(__builtin_bcmp("abc", "abd", 1) == 0);
static_assert(__builtin_bcmp(nullptr, nullptr, 0) == 0);

static_assert(__builtin_memchr("abc", 'b', 3) != nullptr);
static_assert(memchr("abc", 'b', 3) != nullptr);
static_assert(__builtin_memchr("abc", 'z', 3) == nullptr);
static_assert(memchr("abc", 'z', 3) == nullptr);
static_assert(__builtin_memchr("abc", 0, 4) != nullptr);
static_assert(__builtin_memchr("abc", 'a', 0) == nullptr);
static_assert(memchr(nullptr, 0, 0) == nullptr);

static_assert(__builtin_memcmp("abc", "abc", 3) == 0);
static_assert(memcmp("abc", "abc", 3) == 0);
static_assert(__builtin_memcmp("abc", "abd", 3) == -1);
static_assert(memcmp("abd", "abc", 3) == 1);
static_assert(__builtin_memcmp("abc", "abd", 1) == 0);
static_assert(memcmp(nullptr, nullptr, 0) == 0);
static_assert(memcmp(memory_array, "abd", 3) == -1);
static_assert(__builtin_memcmp("abc", "abd", 100) == -1);
static_assert(memcmp(memory_array + 1, "bc", 2) == 0);
static_assert(__builtin_memcmp(__builtin_char_memchr("abc", 'a', 3) + 1, "bd", 2) == -1);

static_assert(__builtin_char_memchr("abc", 'b', 3) != nullptr);
static_assert(__builtin_char_memchr("abc", 'z', 3) == nullptr);
static_assert(__builtin_char_memchr("abc", 0, 4) != nullptr);
static_assert(__builtin_char_memchr("abc", 'a', 0) == nullptr);

static_assert(__builtin_memcpy(nullptr, nullptr, 0) == nullptr);
static_assert(memcpy(nullptr, nullptr, 0) == nullptr);
static_assert(__builtin_memmove(nullptr, nullptr, 0) == nullptr);
static_assert(memmove(nullptr, nullptr, 0) == nullptr);

const void *memchr_builtin_constant = __builtin_memchr("abc", 'b', 3);
const void *memchr_implicit_constant = memchr("abc", 'b', 3);
char *char_memchr_builtin_constant = __builtin_char_memchr("abc", 'b', 3);
const void *memchr_array_constant = __builtin_memchr(memory_array, 'c', 4);

void *memchr_builtin(const void *value, int character, size_t size)
{
    return __builtin_memchr(value, character, size);
}

void *memchr_implicit(const void *value, int character, size_t size)
{
    return memchr(value, character, size);
}

int memcmp_builtin(const void *lhs, const void *rhs, size_t size)
{
    return __builtin_memcmp(lhs, rhs, size);
}

int memcmp_implicit(const void *lhs, const void *rhs, size_t size)
{
    return memcmp(lhs, rhs, size);
}

int memcmp_builtin_constant(void)
{
    return __builtin_memcmp("abc", "abd", 3);
}

int memcmp_implicit_constant(void)
{
    return memcmp("abc", "abd", 3);
}

int bcmp_builtin(const void *lhs, const void *rhs, size_t size)
{
    return __builtin_bcmp(lhs, rhs, size);
}

int bcmp_builtin_constant(void)
{
    return __builtin_bcmp("abc", "abd", 3);
}

char *char_memchr_builtin(const char *value, int character, size_t size)
{
    return __builtin_char_memchr(value, character, size);
}

void *memcpy_builtin(void *dst, const void *src, size_t size)
{
    return __builtin_memcpy(dst, src, size);
}

void *memcpy_implicit(void *dst, const void *src, size_t size)
{
    return memcpy(dst, src, size);
}

void memcpy_inline_builtin(void *dst, const void *src)
{
    __builtin_memcpy_inline(dst, src, 0);
    __builtin_memcpy_inline(dst, src, 3);
    __builtin_memcpy_inline(dst, src, sizeof(long));
    __builtin_memcpy_inline(dst, src, 100);
}

void memcpy_inline_typed(int *dst, const long *src)
{
    constexpr size_t size = 2 * sizeof(int);
    __builtin_memcpy_inline(dst, src, size);
}

void *memmove_builtin(void *dst, const void *src, size_t size)
{
    return __builtin_memmove(dst, src, size);
}

void *memmove_implicit(void *dst, const void *src, size_t size)
{
    return memmove(dst, src, size);
}

void *memset_builtin(void *dst, int value, size_t size)
{
    return __builtin_memset(dst, value, size);
}

void memset_inline_builtin(void *dst, int value)
{
    __builtin_memset_inline(dst, value, 0);
    __builtin_memset_inline(dst, value, 3);
    __builtin_memset_inline(dst, 0x5c, 32);
    __builtin_memset_inline(dst, value, 100);
}

void memset_inline_typed(long long *dst, char value)
{
    __builtin_memset_inline(dst, value, sizeof(long long));
}

void bcopy_builtin(const void *src, void *dst, size_t size)
{
    __builtin_bcopy(src, dst, size);
}

void bzero_builtin(void *dst, size_t size)
{
    __builtin_bzero(dst, size);
}

void *mempcpy_builtin(void *dst, const void *src, size_t size)
{
    return __builtin_mempcpy(dst, src, size);
}

int *mempcpy_typed(int *dst, const long *src, size_t size)
{
    return __builtin_mempcpy(dst, src, size);
}

int *trivially_relocate_builtin(int *dst, int *src, size_t count)
{
    return __builtin_trivially_relocate(dst, src, count);
}

typedef unsigned long trivially_relocate_count __attribute__((vector_size(8)));

int *trivially_relocate_vector_count(int *dst, int *src, trivially_relocate_count count)
{
    return __builtin_trivially_relocate(dst, src, count);
}

int *trivially_relocate_bool_count(int *dst, int *src, bool count)
{
    return __builtin_trivially_relocate(dst, src, count);
}

double (*trivially_relocate_array(double (*dst)[3], double (*src)[3]))[3]
{
    return __builtin_trivially_relocate(dst, src, 2);
}

