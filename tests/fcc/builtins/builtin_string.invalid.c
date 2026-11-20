// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

#include <stdarg.h>
#include <stddef.h>

char *strcat(char *, const char *);
char *strcpy(char *, const char *);
char *strncat(char *, const char *, size_t);
char *strncpy(char *, const char *, size_t);
int snprintf(char *, size_t, const char *, ...);
int vsnprintf(char *, size_t, const char *, va_list);

// CHECK: warning: 'strcpy' will always overflow; destination buffer has size 4, but the source string has length 6 (including NUL byte)
void strcpy_overflow(void)
{
    char dst[4];
    strcpy(dst, "hello");
}

// CHECK: warning: 'strcat' will always overflow; destination buffer has size 4, but the source string has length 6 (including NUL byte)
void strcat_overflow(void)
{
    char dst[4];
    strcat(dst, "hello");
}

// CHECK: warning: 'stpcpy' will always overflow; destination buffer has size 4, but the source string has length 6 (including NUL byte)
void builtin_stpcpy_overflow(void)
{
    char dst[4];
    __builtin_stpcpy(dst, "hello");
}

// CHECK: warning: 'strcpy' will always overflow; destination buffer has size 4, but the source string has length 6 (including NUL byte)
void builtin_strcpy_overflow(void)
{
    char dst[4];
    __builtin_strcpy(dst, "hello");
}

// CHECK: warning: 'strcat' will always overflow; destination buffer has size 4, but the source string has length 6 (including NUL byte)
void builtin_strcat_overflow(void)
{
    char dst[4];
    __builtin_strcat(dst, "hello");
}

// CHECK: warning: 'strncpy' size argument is too large; destination buffer has size 4, but size argument is 8
void strncpy_size_mismatch(const char *src)
{
    char dst[4];
    strncpy(dst, src, 8);
}

// CHECK: warning: 'strncat' size argument is too large; destination buffer has size 4, but size argument is 8
void strncat_size_mismatch(const char *src)
{
    char dst[4];
    strncat(dst, src, 8);
}

// CHECK: warning: 'stpncpy' size argument is too large; destination buffer has size 4, but size argument is 8
void builtin_stpncpy_size_mismatch(const char *src)
{
    char dst[4];
    __builtin_stpncpy(dst, src, 8);
}

// CHECK: warning: 'strncpy' size argument is too large; destination buffer has size 4, but size argument is 8
void builtin_strncpy_size_mismatch(const char *src)
{
    char dst[4];
    __builtin_strncpy(dst, src, 8);
}

// CHECK: warning: 'strncat' size argument is too large; destination buffer has size 4, but size argument is 8
void builtin_strncat_size_mismatch(const char *src)
{
    char dst[4];
    __builtin_strncat(dst, src, 8);
}

// CHECK: warning: 'snprintf' size argument is too large; destination buffer has size 4, but size argument is 8
void snprintf_size_mismatch(const char *src)
{
    char dst[4];
    snprintf(dst, 8, "%s", src);
}

// CHECK: warning: 'vsnprintf' size argument is too large; destination buffer has size 4, but size argument is 8
void vsnprintf_size_mismatch(va_list ap)
{
    char dst[4];
    vsnprintf(dst, 8, "%s", ap);
}

// CHECK: warning: 'snprintf' size argument is too large; destination buffer has size 4, but size argument is 8
void builtin_snprintf_size_mismatch(void)
{
    char dst[4];
    __builtin_snprintf(dst, 8, "x");
}

// CHECK: warning: 'vsnprintf' size argument is too large; destination buffer has size 4, but size argument is 8
void builtin_vsnprintf_size_mismatch(va_list ap)
{
    char dst[4];
    __builtin_vsnprintf(dst, 8, "x", ap);
}
