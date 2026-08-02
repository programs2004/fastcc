#ifndef __STDDEF_H
#define __STDDEF_H

#define __STDC_VERSION_STDDEF_H__ 202311LL

typedef __PTRDIFF_TYPE__ ptrdiff_t;

typedef __SIZE_TYPE__ size_t;

typedef struct {
    long long __max_align_ll;
    long double __max_align_ld;
} max_align_t;

typedef __WCHAR_TYPE__ wchar_t;

typedef typeof(nullptr) nullptr_t;

#define NULL ((void *)0)

#define unreachable() __builtin_unreachable()

#define offsetof(type, field) __builtin_offsetof(type, field)

#endif
