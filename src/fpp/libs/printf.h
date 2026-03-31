#ifndef PRINTF_H
#define PRINTF_H

#include "arena.h"

#include <stdarg.h>
#include <stdio.h>

typedef struct IO_FFILE FFILE;

void fcc_putc(FFILE *stream, char c);

void fcc_puts(FFILE *stream, const char *restrict s);

void fcc_putf(FFILE *stream, const char *restrict format, ...);

void fcc_vputf(FFILE *stream, const char *restrict format, va_list *arg);

typedef void (*fcc_format_fn)(FFILE *stream, va_list *arg);

void fcc_printf_format(unsigned char specifier, fcc_format_fn callback);

int fcc_printf(const char *restrict format, ...);

int fcc_vprintf(const char *restrict format, va_list *arg);

int fcc_fprintf(FILE *stream, const char *restrict format, ...);

int fcc_vfprintf(FILE *stream, const char *restrict format, va_list *arg);

int fcc_sprintf(char *restrict s, const char *restrict format, ...);

int fcc_vsprintf(char *restrict s, const char *restrict format, va_list *arg);

int fcc_snprintf(char *restrict s, size_t n, const char *restrict format, ...);

int fcc_vsnprintf(char *restrict s, size_t n, const char *restrict format, va_list *arg);

char *fcc_aprintf(struct arena *ctx, const char *restrict format, ...);

char *fcc_vaprintf(struct arena *ctx, const char *restrict format, va_list *arg);

#endif
