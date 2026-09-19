// RUN: %cc -std=c23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-unknown-linux-gnu -S -emit-llvm -o %t.aarch64-linux.clang.ll %s
// RUN: llvm-diff %t.aarch64-linux.fcc.ll %t.aarch64-linux.clang.ll
// RUN: %cc -std=c23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target aarch64-apple-darwin -S -emit-llvm -o %t.aarch64-darwin.clang.ll %s
// RUN: llvm-diff %t.aarch64-darwin.fcc.ll %t.aarch64-darwin.clang.ll
// RUN: %cc -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-unknown-linux-gnu -S -emit-llvm -o %t.x86_64-linux.clang.ll %s
// RUN: llvm-diff %t.x86_64-linux.fcc.ll %t.x86_64-linux.clang.ll
// RUN: %cc -std=c23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.fcc.ll %s
// RUN: clang -std=c23 -target x86_64-apple-darwin -S -emit-llvm -o %t.x86_64-darwin.clang.ll %s
// RUN: llvm-diff %t.x86_64-darwin.fcc.ll %t.x86_64-darwin.clang.ll

#include <stddef.h>

char *strchr(const char *, int);
int strcmp(const char *, const char *);
int strncmp(const char *, const char *, size_t);
size_t strlen(const char *);

static_assert(__builtin_strchr("abc", 'b') != nullptr);
static_assert(strchr("abc", 'b') != nullptr);
static_assert(__builtin_strchr("abc", 'z') == nullptr);
static_assert(strchr("abc", 'z') == nullptr);
static_assert(__builtin_strchr("abc", 0) != nullptr);

static_assert(__builtin_strcmp("abc", "abc") == 0);
static_assert(strcmp("abc", "abc") == 0);
static_assert(__builtin_strcmp("abc", "abd") == -1);
static_assert(strcmp("abd", "abc") == 1);
static_assert(__builtin_strcmp("a\0b", "a\0c") == 0);

static_assert(__builtin_strncmp("abc", "abd", 0) == 0);
static_assert(strncmp("abc", "abd", 2) == 0);
static_assert(__builtin_strncmp("abc", "abd", 3) == -1);
static_assert(strncmp("abd", "abc", 3) == 1);
static_assert(strncmp(nullptr, nullptr, 0) == 0);

static_assert(__builtin_strlen("") == 0);
static_assert(strlen("fastcc") == 6);
static_assert(__builtin_strlen("a\0b") == 1);

const char *strchr_builtin_constant = __builtin_strchr("abc", 'b');
const char *strchr_implicit_constant = strchr("abc", 'b');

char *strchr_builtin(const char *value, int character)
{
    return __builtin_strchr(value, character);
}

char *strchr_implicit(const char *value, int character)
{
    return strchr(value, character);
}

int strcmp_builtin(const char *lhs, const char *rhs)
{
    return __builtin_strcmp(lhs, rhs);
}

int strcmp_implicit(const char *lhs, const char *rhs)
{
    return strcmp(lhs, rhs);
}

size_t strlen_builtin(const char *value)
{
    return __builtin_strlen(value);
}

size_t strlen_implicit(const char *value)
{
    return strlen(value);
}

int strncmp_builtin(const char *lhs, const char *rhs, size_t size)
{
    return __builtin_strncmp(lhs, rhs, size);
}

int strncmp_implicit(const char *lhs, const char *rhs, size_t size)
{
    return strncmp(lhs, rhs, size);
}

int strcmp_builtin_constant(void)
{
    return __builtin_strcmp("abc", "abd");
}

int strcmp_implicit_constant(void)
{
    return strcmp("abc", "abd");
}

int strncmp_builtin_constant(void)
{
    return __builtin_strncmp("abc", "abd", 3);
}

int strncmp_implicit_constant(void)
{
    return strncmp("abc", "abd", 3);
}

size_t strlen_builtin_constant(void)
{
    return __builtin_strlen("fastcc");
}

size_t strlen_implicit_constant(void)
{
    return strlen("fastcc");
}
