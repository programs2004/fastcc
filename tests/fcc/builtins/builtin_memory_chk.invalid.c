// RUN: %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

#include <stdarg.h>
#include <stddef.h>

void memory_chk_overflow(char *dst, const char *src)
{
    // CHECK: warning: 'memccpy' will always overflow; destination buffer has size 4, but size argument is 8
    __builtin___memccpy_chk(dst, src, 0, 8, 4);
    // CHECK: warning: 'memcpy' will always overflow; destination buffer has size 4, but size argument is 8
    __builtin___memcpy_chk(dst, src, 8, 4);
    // CHECK: warning: 'memmove' will always overflow; destination buffer has size 4, but size argument is 8
    __builtin___memmove_chk(dst, src, 8, 4);
    // CHECK: warning: 'mempcpy' will always overflow; destination buffer has size 4, but size argument is 8
    __builtin___mempcpy_chk(dst, src, 8, 4);
    // CHECK: warning: 'memset' will always overflow; destination buffer has size 4, but size argument is 8
    __builtin___memset_chk(dst, 0, 8, 4);
    // CHECK: warning: 'memcpy' will always overflow; destination buffer has size 4, but size argument is 18446744073709551615
    __builtin___memcpy_chk(dst, src, -1, 4);
}

void string_chk_overflow(char *dst, const char *src)
{
    // CHECK: warning: 'stpncpy' will always overflow; destination buffer has size 4, but size argument is 8
    __builtin___stpncpy_chk(dst, src, 8, 4);
    // CHECK: warning: 'strlcat' will always overflow; destination buffer has size 4, but size argument is 8
    __builtin___strlcat_chk(dst, src, 8, 4);
    // CHECK: warning: 'strlcpy' will always overflow; destination buffer has size 4, but size argument is 8
    __builtin___strlcpy_chk(dst, src, 8, 4);
    // CHECK: warning: 'strncat' will always overflow; destination buffer has size 4, but size argument is 8
    __builtin___strncat_chk(dst, src, 8, 4);
    // CHECK: warning: 'strncpy' will always overflow; destination buffer has size 4, but size argument is 8
    __builtin___strncpy_chk(dst, src, 8, 4);
}

void string_length_chk_overflow(char *dst)
{
    static constexpr char source[] = "hello";

    // CHECK: warning: 'stpcpy' will always overflow; destination buffer has size 4, but the source string has length 6 (including NUL byte)
    __builtin___stpcpy_chk(dst, "hello", 4);
    // CHECK: warning: 'strcat' will always overflow; destination buffer has size 4, but the source string has length 6 (including NUL byte)
    __builtin___strcat_chk(dst, "hello", 4);
    // CHECK: warning: 'strcpy' will always overflow; destination buffer has size 4, but the source string has length 6 (including NUL byte)
    __builtin___strcpy_chk(dst, source, 4);
}

void printf_chk_overflow(char *dst, va_list ap)
{
    // CHECK: warning: 'snprintf' will always overflow; destination buffer has size 4, but size argument is 8
    __builtin___snprintf_chk(dst, 8, 0, 4, "x");
    // CHECK: warning: 'vsnprintf' will always overflow; destination buffer has size 4, but size argument is 8
    __builtin___vsnprintf_chk(dst, 8, 0, 4, "x", ap);
}

void chk_no_overflow(char *dst, const char *src, size_t size)
{
    char buffer[8];

    __builtin___memcpy_chk(dst, src, 4, 4);
    __builtin___memcpy_chk(dst, src, size, 4);
    __builtin___memcpy_chk(dst, src, 8, -1);
    __builtin___memcpy_chk(buffer, src, 8, __builtin_object_size(buffer, 0));
    __builtin___strcpy_chk(dst, "abc", 4);
    __builtin___strcpy_chk(dst, src, 4);
    __builtin___snprintf_chk(dst, 4, 0, 4, "x");
}
