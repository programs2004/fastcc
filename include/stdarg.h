#ifndef __STDARG_H
#define __STDARG_H

#define __STDC_VERSION_STDARG_H__ 202311LL

typedef __builtin_va_list __gnuc_va_list;

typedef __builtin_va_list __darwin_va_list;

typedef __gnuc_va_list va_list;

#define va_arg(ap, type) __builtin_va_arg(ap, type)

#define va_copy(dest, src) __builtin_va_copy(dest, src)

#define va_end(ap) __builtin_va_end(ap)

#define va_start(...) __builtin_c23_va_start(__VA_ARGS__)

#endif
