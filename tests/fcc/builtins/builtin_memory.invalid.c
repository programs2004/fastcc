// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

#include <stddef.h>

// CHECK: error: too few arguments to function call, expected 3, have 2
void memcpy_inline_too_few(void *dst, const void *src)
{
    __builtin_memcpy_inline(dst, src);
}

// CHECK: error: too many arguments to function call, expected 3, have 4
void memcpy_inline_too_many(void *dst, const void *src)
{
    __builtin_memcpy_inline(dst, src, 1, 2);
}

// CHECK: error: too few arguments to function call, expected 3, have 2
void memset_inline_too_few(void *dst)
{
    __builtin_memset_inline(dst, 0);
}

// CHECK: error: too many arguments to function call, expected 3, have 4
void memset_inline_too_many(void *dst)
{
    __builtin_memset_inline(dst, 0, 1, 2);
}

// CHECK: error: argument to '__builtin_memcpy_inline' must be a constant integer
void memcpy_inline_nonconstant(void *dst, const void *src, size_t size)
{
    __builtin_memcpy_inline(dst, src, size);
}

// CHECK: error: argument to '__builtin_memcpy_inline' must be a constant integer
void memcpy_inline_floating(void *dst, const void *src)
{
    __builtin_memcpy_inline(dst, src, 1.5);
}

// CHECK: error: argument to '__builtin_memset_inline' must be a constant integer
void memset_inline_nonconstant(void *dst, size_t size)
{
    __builtin_memset_inline(dst, 0, size);
}

// CHECK: error: argument to '__builtin_memset_inline' must be a constant integer
void memset_inline_floating(void *dst)
{
    __builtin_memset_inline(dst, 0, 2.0);
}

void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
void *memset(void *, int, size_t);

// CHECK: warning: 'memcpy' will always overflow; destination buffer has size 4, but size argument is 8
void memcpy_overflow(const void *src)
{
    char dst[4];
    memcpy(dst, src, 8);
}

// CHECK: warning: 'memmove' will always overflow; destination buffer has size 4, but size argument is 8
void memmove_overflow(const void *src)
{
    char dst[4];
    memmove(dst, src, 8);
}

// CHECK: warning: 'memset' will always overflow; destination buffer has size 4, but size argument is 8
void memset_overflow(void)
{
    char dst[4];
    memset(dst, 0, 8);
}

// CHECK: warning: 'memcpy' will always overflow; destination buffer has size 4, but size argument is 8
void builtin_memcpy_overflow(const void *src)
{
    char dst[4];
    __builtin_memcpy(dst, src, 8);
}

// CHECK: warning: 'mempcpy' will always overflow; destination buffer has size 4, but size argument is 8
void mempcpy_overflow(const void *src)
{
    char dst[4];
    __builtin_mempcpy(dst, src, 8);
}

// CHECK: warning: 'bzero' will always overflow; destination buffer has size 4, but size argument is 8
void bzero_overflow(void)
{
    char dst[4];
    __builtin_bzero(dst, 8);
}

// CHECK: warning: 'bcopy' will always overflow; destination buffer has size 4, but size argument is 8
void bcopy_overflow(const void *src)
{
    char dst[4];
    __builtin_bcopy(src, dst, 8);
}

// CHECK: warning: 'memcpy' will always overflow; destination buffer has size 8, but size argument is 9
void memcpy_record_overflow(const void *src)
{
    struct {
        char bytes[4];
        int value;
    } record;
    memcpy(&record, src, 9);
}
