// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

#include <stdarg.h>

// CHECK: warning: 'memccpy' will always overflow; destination buffer has size 4, but size argument is 8
void memccpy_chk_overflow(char *dst, const char *src)
{
    __builtin___memccpy_chk(dst, src, 0, 8, 4);
}

// CHECK: warning: 'memcpy' will always overflow; destination buffer has size 4, but size argument is 8
void memcpy_chk_overflow(char *dst, const char *src)
{
    __builtin___memcpy_chk(dst, src, 8, 4);
}

// CHECK: warning: 'memmove' will always overflow; destination buffer has size 4, but size argument is 8
void memmove_chk_overflow(char *dst, const char *src)
{
    __builtin___memmove_chk(dst, src, 8, 4);
}

// CHECK: warning: 'mempcpy' will always overflow; destination buffer has size 4, but size argument is 8
void mempcpy_chk_overflow(char *dst, const char *src)
{
    __builtin___mempcpy_chk(dst, src, 8, 4);
}

// CHECK: warning: 'memset' will always overflow; destination buffer has size 4, but size argument is 8
void memset_chk_overflow(char *dst)
{
    __builtin___memset_chk(dst, 0, 8, 4);
}

// CHECK: warning: 'memcpy' will always overflow; destination buffer has size 4, but size argument is 18446744073709551615
void memcpy_chk_negative_size(char *dst, const char *src)
{
    __builtin___memcpy_chk(dst, src, -1, 4);
}

// CHECK: warning: 'stpncpy' will always overflow; destination buffer has size 4, but size argument is 8
void stpncpy_chk_overflow(char *dst, const char *src)
{
    __builtin___stpncpy_chk(dst, src, 8, 4);
}

// CHECK: warning: 'strlcat' will always overflow; destination buffer has size 4, but size argument is 8
void strlcat_chk_overflow(char *dst, const char *src)
{
    __builtin___strlcat_chk(dst, src, 8, 4);
}

// CHECK: warning: 'strlcpy' will always overflow; destination buffer has size 4, but size argument is 8
void strlcpy_chk_overflow(char *dst, const char *src)
{
    __builtin___strlcpy_chk(dst, src, 8, 4);
}

// CHECK: warning: 'strncat' will always overflow; destination buffer has size 4, but size argument is 8
void strncat_chk_overflow(char *dst, const char *src)
{
    __builtin___strncat_chk(dst, src, 8, 4);
}

// CHECK: warning: 'strncpy' will always overflow; destination buffer has size 4, but size argument is 8
void strncpy_chk_overflow(char *dst, const char *src)
{
    __builtin___strncpy_chk(dst, src, 8, 4);
}

// CHECK: warning: 'stpcpy' will always overflow; destination buffer has size 4, but the source string has length 6 (including NUL byte)
void stpcpy_chk_overflow(char *dst)
{
    __builtin___stpcpy_chk(dst, "hello", 4);
}

// CHECK: warning: 'strcat' will always overflow; destination buffer has size 4, but the source string has length 6 (including NUL byte)
void strcat_chk_overflow(char *dst)
{
    __builtin___strcat_chk(dst, "hello", 4);
}

// CHECK: warning: 'snprintf' will always overflow; destination buffer has size 4, but size argument is 8
void snprintf_chk_overflow(char *dst)
{
    __builtin___snprintf_chk(dst, 8, 0, 4, "x");
}

// CHECK: warning: 'vsnprintf' will always overflow; destination buffer has size 4, but size argument is 8
void vsnprintf_chk_overflow(char *dst, va_list ap)
{
    __builtin___vsnprintf_chk(dst, 8, 0, 4, "x", ap);
}

// CHECK: warning: 'strcpy' will always overflow; destination buffer has size 4, but the source string has length 6 (including NUL byte)
void strcpy_chk_constexpr_overflow(char *dst)
{
    static constexpr char source[] = "hello";
    __builtin___strcpy_chk(dst, source, 4);
}
