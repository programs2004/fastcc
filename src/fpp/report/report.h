#ifndef REPORT_H
#define REPORT_H

#include "source.h"

#include <stdarg.h>
#include <stdio.h>

#define AEC_BOLD "\x1b[1m"
#define AEC_RESET "\x1b[0m"

#define AEC_RED "\x1b[0;31m"
#define AEC_RED_BOLD "\x1b[0;1;31m"

#define AEC_GREEN "\x1b[0;32m"
#define AEC_GREEN_BOLD "\x1b[0;1;32m"

#define AEC_YELLOW "\x1b[0;33m"
#define AEC_YELLOW_BOLD "\x1b[0;1;33m"

#define AEC_BLUE "\x1b[0;34m"
#define AEC_BLUE_BOLD "\x1b[0;1;34m"

#define AEC_MAGENTA "\x1b[0;35m"
#define AEC_MAGENTA_BOLD "\x1b[0;1;35m"

#define AEC_CYAN "\x1b[0;36m"
#define AEC_CYAN_BOLD "\x1b[0;1;36m"

struct report {
    size_t num_error;
    size_t num_warning;
    struct source_map *source_map;
};

enum report_color_mode {
    REPORT_COLOR_AUTO,
    REPORT_COLOR_ON,
    REPORT_COLOR_OFF,
};

void report_color(enum report_color_mode mode);

int report_printf(const char *restrict color, const char *restrict fmt, ...);

int report_vprintf(const char *restrict color, const char *restrict fmt, va_list *arg);

int report_fprintf(FILE *stream, const char *restrict color, const char *restrict fmt, ...);

int report_vfprintf(FILE *stream, const char *restrict color, const char *restrict fmt, va_list *arg);

void report_init(struct report *ctx, struct source_map *source_map);

void report_print(struct report *ctx);

void report_error(struct report *ctx, struct SrcLoc Loc, const char *fmt, ...);

void report_verror(struct report *ctx, struct SrcLoc Loc, const char *fmt, va_list *args);

void report_warning(struct report *ctx, struct SrcLoc Loc, const char *fmt, ...);

void report_vwarning(struct report *ctx, struct SrcLoc Loc, const char *fmt, va_list *args);

void report_note(struct report *ctx, struct SrcLoc Loc, const char *fmt, ...);

void report_cli_error(struct report *ctx, const char *exec, const char *fmt, ...);

void report_cli_warning(struct report *ctx, const char *exec, const char *fmt, ...);

[[noreturn]] void report_fatal_error(struct report *ctx, const char *fmt, ...);

#endif
