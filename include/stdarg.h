#ifdef __need___va_list
#ifndef __GNUC_VA_LIST
#define __GNUC_VA_LIST
typedef __builtin_va_list __gnuc_va_list;
#endif
#undef __need___va_list
#elif !defined(__STDARG_H)
#define __STDARG_H

#define __STDC_VERSION_STDARG_H__ 202311L

typedef __builtin_va_list va_list;

#define va_start(...) __builtin_c23_va_start(__VA_ARGS__)
#define va_end(ap) __builtin_va_end(ap)
#define va_arg(ap, type) __builtin_va_arg(ap, type)
#define va_copy(dest, src) __builtin_va_copy(dest, src)
#endif
