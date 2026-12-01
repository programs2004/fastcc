#ifndef DRIVER_H
#define DRIVER_H

#include "intern.h"
#include "report.h"
#include "target.h"

struct driver_define {
    struct sv name;
    struct sv value;
    struct list_head node;
};

struct driver_linkarg {
    const char *arg;
    struct list_head node;
};

struct driver {
    struct arena arena;
    struct intern intern;
    struct report report;
    struct target target;
    struct source_map source_map;

    enum opt_level {
        OPT_LEVEL_O0,
        OPT_LEVEL_O1,
        OPT_LEVEL_O2,
        OPT_LEVEL_O3,
        OPT_LEVEL_O4,
        OPT_LEVEL_OS,
    } level;

    bool pp_only;
    bool cc_only;
    bool asm_only;
    bool obj_only;
    bool use_llvm;
    bool emit_llvm;
    bool no_output;
    bool no_builtin;
    bool math_errno;
    bool char_unsigned;

    bool link_pie;
    bool link_nolibs;
    bool link_shared;

    const char *output;
    const char *sysroot;

    struct list_head defines;
    struct list_head sources;
    struct list_head linkargs;
};

bool is_linker_input(const char *filename);

void driver_init(struct driver *ctx);

void driver_dispose(struct driver *ctx);

void driver_add_linkarg(struct driver *ctx, const char *arg);

bool driver_parse_arguments(struct driver *ctx, int argc, char **argv);

#endif
