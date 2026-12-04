#if !defined(__need_size_t) && !defined(__need_wchar_t) && !defined(__need_NULL)
#define __need_size_t
#define __need_wchar_t
#ifndef __STDDEF_H
#define __STDDEF_H
#define __need_NULL

#define __STDC_VERSION_STDDEF_H__ 202311L

#if !defined(_PTRDIFF_T)
#define _PTRDIFF_T

typedef __PTRDIFF_TYPE__ ptrdiff_t;

#endif

typedef typeof(nullptr) nullptr_t;

#define unreachable() __builtin_unreachable()

#if defined(__APPLE__)
typedef long double max_align_t;
#else
typedef struct {
    long long __clang_max_align_nonce1 __attribute__((__aligned__(__alignof__(long long))));
    long double __clang_max_align_nonce2 __attribute__((__aligned__(__alignof__(long double))));
} max_align_t;
#endif

#if !defined(offsetof)
#define offsetof(t, d) __builtin_offsetof(t, d)
#endif
#endif

#if defined(__STDC_WANT_LIB_EXT1__) && __STDC_WANT_LIB_EXT1__ >= 1
#if !defined(_RSIZE_T)
#define _RSIZE_T

typedef __SIZE_TYPE__ rsize_t;

#endif
#endif
#endif

#if defined(__need_size_t)
#if !defined(_SIZE_T)
#define _SIZE_T

typedef __SIZE_TYPE__ size_t;

#endif
#undef __need_size_t
#endif

#if defined(__need_wchar_t)
#if !defined(_WCHAR_T)
#define _WCHAR_T

typedef __WCHAR_TYPE__ wchar_t;

#endif
#undef __need_wchar_t
#endif

#if defined(__need_NULL)
#undef NULL
#define NULL ((void *)0)
#undef __need_NULL
#endif
