// RUN: not %cc -fsyntax-only %s 2>&1 | FileCheck %s --implicit-check-not="error:" --implicit-check-not="warning:"

#include <stdarg.h>

// CHECK: error: use of undeclared identifier '__builtin_fprintf'
void fprintf_without_file(void *stream)
{
    __builtin_fprintf(stream, "x");
}

// CHECK: error: use of undeclared identifier '__builtin_fscanf'
void fscanf_without_file(void *stream, int *value)
{
    __builtin_fscanf(stream, "%d", value);
}

// CHECK: error: use of undeclared identifier '__builtin_vfprintf'
void vfprintf_without_file(void *stream, va_list ap)
{
    __builtin_vfprintf(stream, "x", ap);
}

// CHECK: error: use of undeclared identifier '__builtin_vfscanf'
void vfscanf_without_file(void *stream, va_list ap)
{
    __builtin_vfscanf(stream, "x", ap);
}

// CHECK: error: use of undeclared identifier '__builtin___fprintf_chk'
void fprintf_chk_without_file(void *stream)
{
    __builtin___fprintf_chk(stream, 0, "x");
}

// CHECK: error: use of undeclared identifier '__builtin___vfprintf_chk'
void vfprintf_chk_without_file(void *stream, va_list ap)
{
    __builtin___vfprintf_chk(stream, 0, "x", ap);
}

// CHECK: error: use of undeclared identifier '__builtin_fprintf'
void fprintf_with_block_file(void)
{
    typedef struct block_file FILE;
    FILE *stream = nullptr;
    __builtin_fprintf(stream, "x");
}

typedef struct file FILE;

int file_builtins(FILE *stream, int *value, va_list ap)
{
    int result = __builtin_fprintf(stream, "%d", 1);
    result += __builtin_fscanf(stream, "%d", value);
    result += __builtin_vfprintf(stream, "x", ap);
    result += __builtin_vfscanf(stream, "x", ap);
    result += __builtin___fprintf_chk(stream, 0, "%d", 1);
    result += __builtin___vfprintf_chk(stream, 0, "x", ap);
    return result;
}
