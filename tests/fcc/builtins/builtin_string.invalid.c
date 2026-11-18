// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

#include <stdarg.h>
#include <stddef.h>

char *strcat(char *, const char *);
char *strcpy(char *, const char *);
char *strncat(char *, const char *, size_t);
char *strncpy(char *, const char *, size_t);
int snprintf(char *, size_t, const char *, ...);
int vsnprintf(char *, size_t, const char *, va_list);

void string_length_overflow(void)
{
    char dst[4];

    // CHECK: warning: 'strcpy' will always overflow; destination buffer has size 4, but the source string has length 6 (including NUL byte)
    strcpy(dst, "hello");
    // CHECK: warning: 'strcat' will always overflow; destination buffer has size 4, but the source string has length 6 (including NUL byte)
    strcat(dst, "hello");
    // CHECK: warning: 'stpcpy' will always overflow; destination buffer has size 4, but the source string has length 6 (including NUL byte)
    __builtin_stpcpy(dst, "hello");
    // CHECK: warning: 'strcpy' will always overflow; destination buffer has size 4, but the source string has length 6 (including NUL byte)
    __builtin_strcpy(dst, "hello");
    // CHECK: warning: 'strcat' will always overflow; destination buffer has size 4, but the source string has length 6 (including NUL byte)
    __builtin_strcat(dst, "hello");
}

void string_size_mismatch(const char *src, va_list ap)
{
    char dst[4];

    // CHECK: warning: 'strncpy' size argument is too large; destination buffer has size 4, but size argument is 8
    strncpy(dst, src, 8);
    // CHECK: warning: 'strncat' size argument is too large; destination buffer has size 4, but size argument is 8
    strncat(dst, src, 8);
    // CHECK: warning: 'stpncpy' size argument is too large; destination buffer has size 4, but size argument is 8
    __builtin_stpncpy(dst, src, 8);
    // CHECK: warning: 'strncpy' size argument is too large; destination buffer has size 4, but size argument is 8
    __builtin_strncpy(dst, src, 8);
    // CHECK: warning: 'strncat' size argument is too large; destination buffer has size 4, but size argument is 8
    __builtin_strncat(dst, src, 8);
    // CHECK: warning: 'snprintf' size argument is too large; destination buffer has size 4, but size argument is 8
    snprintf(dst, 8, "%s", src);
    // CHECK: warning: 'vsnprintf' size argument is too large; destination buffer has size 4, but size argument is 8
    vsnprintf(dst, 8, "%s", ap);
    // CHECK: warning: 'snprintf' size argument is too large; destination buffer has size 4, but size argument is 8
    __builtin_snprintf(dst, 8, "x");
    // CHECK: warning: 'vsnprintf' size argument is too large; destination buffer has size 4, but size argument is 8
    __builtin_vsnprintf(dst, 8, "x", ap);
}

void string_no_overflow(char *ptr, const char *src, size_t size)
{
    char dst[8];

    strcpy(dst, "hello");
    strcpy(ptr, "hello");
    strcpy(dst, src);
    strncpy(dst, src, 8);
    strncpy(dst, src, size);
    snprintf(dst, sizeof dst, "%s", src);
}
