#include "driver.h"

#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static bool sv_ends_with(struct sv s1, struct sv s2)
{
    if (s2.size > s1.size)
        return false;

    size_t diff = s1.size - s2.size;
    return !strncmp(s1.data + diff, s2.data, s2.size);
}

bool is_linker_input(const char *filename)
{
    struct sv name = sv_from(filename);
    if (sv_ends_with(name, sv(".o")))
        return true;
    if (sv_ends_with(name, sv(".a")))
        return true;
    if (sv_ends_with(name, sv(".so")))
        return true;
    if (sv_ends_with(name, sv(".dylib")))
        return true;
    if (sv_ends_with(name, sv(".rlib")))
        return true;
    if (sv_ends_with(name, sv(".tbd")))
        return true;
    if (strstr(filename, ".so."))
        return true;
    return false;
}

void driver_init(struct driver *ctx)
{
    memset(ctx, 0, sizeof *ctx);
    ctx->use_llvm = true;
    ctx->level = OPT_LEVEL_O0;

    INIT_LIST_HEAD(&ctx->sources);
    INIT_LIST_HEAD(&ctx->defines);
    INIT_LIST_HEAD(&ctx->linkargs);

    arena_init(&ctx->arena);
    intern_init(&ctx->intern);
    source_map_init(&ctx->source_map);
    report_init(&ctx->report, &ctx->source_map);
    target_init(&ctx->target, &ctx->arena, triple_current());

    ctx->sysroot = target_default_sysroot(&ctx->target);
}

void driver_dispose(struct driver *ctx)
{
    arena_dispose(&ctx->arena);
    intern_dispose(&ctx->intern);
    source_map_dispose(&ctx->source_map);
}

void driver_add_linkarg(struct driver *ctx, const char *arg)
{
    struct driver_linkarg *new = arena_bump(&ctx->arena, sizeof *new);
    new->arg = arg;
    list_add_tail(&new->node, &ctx->linkargs);
}

static void driver_add_include(struct driver *ctx, const char *path, bool is_quote, bool is_system)
{
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode))
        return;

    struct sv dir = sv_from(path);
    while (dir.size > 1 && dir.data[dir.size - 1] == '/')
        dir.size--;

    struct include_path *new = arena_bump(&ctx->arena, sizeof *new);
    new->path = dir;
    new->is_quote = is_quote;
    new->is_system = is_system;

    // note: search -iquote, -I and -isystem directories in that order.
    struct include_path *it;
    list_for_each_entry (it, &ctx->source_map.includes, node) {
        if (it->is_quote < is_quote || is_system < it->is_system)
            break;
    }

    list_add_tail(&new->node, &it->node);
}

static const char *driver_parse_option(const char *arg, const char *separated, const char *attached, char ***argp,
                                       char **argv_end)
{
    if (separated && !strcmp(arg, separated)) {
        if (*argp >= argv_end)
            return nullptr;

        return *(*argp)++;
    }

    if (attached) {
        size_t len = strlen(attached);
        if (!strncmp(arg, attached, len)) {
            return arg + len;
        }
    }

    return nullptr;
}

static bool driver_set_arch(struct driver *ctx, const char *arch)
{
    const char *triple = triple_current();
    const char *dash = strchr(triple, '-');

    if (dash != nullptr) {
        char *new_triple = fcc_aprintf(&ctx->arena, "%s%s", arch, dash);
        return target_init(&ctx->target, &ctx->arena, new_triple);
    }

    return false;
}

static void driver_set_sysroot(struct driver *ctx, const char *exec, const char *path)
{
    if (access(path, F_OK) != 0) {
        report_cli_warning(&ctx->report, exec, "no such sysroot directory: '%s'", path);
        return;
    }

    struct sv root = sv_from(path);
    while (root.size > 0 && root.data[root.size - 1] == '/')
        root.size--;

    ctx->sysroot = sv_cstr(&ctx->arena, root);
}

static void driver_add_sysroot(struct driver *ctx, const char *suffix)
{
    char *new = fcc_aprintf(&ctx->arena, "%s%s", ctx->sysroot, suffix);
    driver_add_include(ctx, new, false, true);
}

static void driver_builtin_includes(struct driver *ctx)
{
    driver_add_include(ctx, STANDARD_INCLUDE_DIR, false, true);

    if (target_linux(&ctx->target)) {
        if (target_x86_64(&ctx->target)) {
            driver_add_sysroot(ctx, "/usr/local/include");
            driver_add_sysroot(ctx, "/usr/include/x86_64-linux-gnu");
            driver_add_sysroot(ctx, "/usr/include");
            return;
        }

        if (target_aarch64(&ctx->target)) {
            driver_add_sysroot(ctx, "/usr/local/include");
            driver_add_sysroot(ctx, "/usr/include/aarch64-linux-gnu");
            driver_add_sysroot(ctx, "/usr/include");
            return;
        }

        unreachable();
    }

    if (target_darwin(&ctx->target)) {
        driver_add_sysroot(ctx, "/usr/include");
        driver_add_sysroot(ctx, "/System/Library/Frameworks");
        driver_add_sysroot(ctx, "/System/Library/SubFrameworks");
        return;
    }

    unreachable();
}

static void driver_add_define(struct driver *ctx, struct sv name, struct sv value)
{
    struct driver_define *new = arena_bump(&ctx->arena, sizeof *new);
    new->name = name;
    new->value = value;
    list_add_tail(&new->node, &ctx->defines);
}

bool driver_parse_arguments(struct driver *ctx, int argc, char **argv)
{
    char **argp = argv + 1;
    char **argv_end = argv + argc;

    bool char_signed = false;
    bool char_unsigned = false;

    bool use_llvm_explicit = false;
    bool opt_level_explicit = false;
    bool math_errno_explicit = false;

    while (argp < argv_end) {
        const char *arg = *argp++;
        if (!strcmp(arg, "-c")) {
            ctx->obj_only = true;
            continue;
        }

        if (!strcmp(arg, "-E")) {
            ctx->pp_only = true;
            continue;
        }

        if (!strcmp(arg, "-S")) {
            ctx->asm_only = true;
            continue;
        }

        if (!strcmp(arg, "-emit-llvm")) {
            ctx->emit_llvm = true;
            continue;
        }

        if (!strcmp(arg, "-fllvm")) {
            ctx->use_llvm = true;
            use_llvm_explicit = true;
            continue;
        }

        if (!strcmp(arg, "-fno-llvm")) {
            ctx->use_llvm = false;
            use_llvm_explicit = true;
            continue;
        }

        if (!strcmp(arg, "-fmath-errno")) {
            ctx->math_errno = true;
            math_errno_explicit = true;
            continue;
        }

        if (!strcmp(arg, "-fno-math-errno")) {
            ctx->math_errno = false;
            math_errno_explicit = true;
            continue;
        }

        if (!strcmp(arg, "-fsigned-char")) {
            char_signed = true;
            char_unsigned = false;
            continue;
        }

        if (!strcmp(arg, "-funsigned-char")) {
            char_signed = false;
            char_unsigned = true;
            continue;
        }

        if (!strcmp(arg, "-Eonly")) {
            ctx->no_output = true;
            continue;
        }

        if (!strcmp(arg, "-fno-builtin")) {
            ctx->no_builtin = true;
            continue;
        }

        if (!strcmp(arg, "-fsyntax-only")) {
            ctx->cc_only = true;
            continue;
        }

        if (!strcmp(arg, "-fcolor-diagnostics")) {
            report_color(REPORT_COLOR_ON);
            continue;
        }

        if (!strcmp(arg, "-fno-color-diagnostics")) {
            report_color(REPORT_COLOR_OFF);
            continue;
        }

        if (!strcmp(arg, "-pie")) {
            ctx->link_pie = true;
            driver_add_linkarg(ctx, arg);
            continue;
        }

        if (!strcmp(arg, "-no-pie")) {
            ctx->link_pie = false;
            driver_add_linkarg(ctx, arg);
            continue;
        }

        if (!strcmp(arg, "-shared")) {
            ctx->link_shared = true;
            driver_add_linkarg(ctx, arg);
            continue;
        }

        if (!strcmp(arg, "-nodefaultlibs")) {
            ctx->link_nolibs = true;
            continue;
        }

        if (!strcmp(arg, "-bundle")) {
            driver_add_linkarg(ctx, arg);
            continue;
        }

        if (!strcmp(arg, "-dynamiclib")) {
            driver_add_linkarg(ctx, "-dylib");
            continue;
        }

        if (!strcmp(arg, "-Xlinker")) {
            const char *option = driver_parse_option(arg, "-Xlinker", nullptr, &argp, argv_end);
            if (!option) {
                report_cli_error(&ctx->report, argv[0], "argument to '%s' is missing (expected 1 value)", "-Xlinker");
                return false;
            }

            driver_add_linkarg(ctx, option);
            continue;
        }

        if (!sv_strncmp(arg, sv("-Wl,"))) {
            const char *p = arg + 4;
            while (*p != '\0') {
                const char *comma = strchr(p, ',');
                const char *end = comma ? comma : p + strlen(p);

                if (end != p) {
                    const char *new = sv_cstr(&ctx->arena, sv_new(p, end - p));
                    driver_add_linkarg(ctx, new);
                }

                p = comma ? comma + 1 : end;
            }
            continue;
        }

        if (!sv_strncmp(arg, sv("-O"))) {
            opt_level_explicit = true;
            if (!strcmp(arg, "-O0")) {
                ctx->level = OPT_LEVEL_O0;
            } else if (!strcmp(arg, "-O1")) {
                ctx->level = OPT_LEVEL_O1;
            } else if (!strcmp(arg, "-O2")) {
                ctx->level = OPT_LEVEL_O2;
            } else if (!strcmp(arg, "-O3")) {
                ctx->level = OPT_LEVEL_O3;
            } else if (!strcmp(arg, "-O4")) {
                ctx->level = OPT_LEVEL_O4;
            } else if (!strcmp(arg, "-Os") || !strcmp(arg, "-Oz")) {
                ctx->level = OPT_LEVEL_OS;
            } else {
                report_cli_error(&ctx->report, argv[0], "invalid optimization level '%s'", arg);
                return false;
            }
            continue;
        }

        if (!sv_strncmp(arg, sv("-isysroot"))) {
            const char *option = driver_parse_option(arg, "-isysroot", "-isysroot=", &argp, argv_end);
            if (!option) {
                report_cli_error(&ctx->report, argv[0], "argument to '%s' is missing (expected 1 value)", "-isysroot");
                return false;
            }

            driver_set_sysroot(ctx, argv[0], option);
            continue;
        }

        if (!sv_strncmp(arg, sv("--sysroot"))) {
            const char *option = driver_parse_option(arg, "--sysroot", "--sysroot=", &argp, argv_end);
            if (!option) {
                report_cli_error(&ctx->report, argv[0], "argument to '%s' is missing (expected 1 value)", "--sysroot");
                return false;
            }

            driver_set_sysroot(ctx, argv[0], option);
            continue;
        }

        if (!strcmp(arg, "-arch")) {
            const char *option = driver_parse_option(arg, "-arch", nullptr, &argp, argv_end);
            if (!option) {
                report_cli_error(&ctx->report, argv[0], "argument to '%s' is missing (expected 1 value)", "-arch");
                return false;
            }

            if (!driver_set_arch(ctx, option)) {
                report_cli_error(&ctx->report, argv[0], "invalid arch name '-arch %s'", option);
                return false;
            }

            continue;
        }

        if (!sv_strncmp(arg, sv("-target"))) {
            const char *option = driver_parse_option(arg, "-target", "-target=", &argp, argv_end);
            if (!option) {
                report_cli_error(&ctx->report, argv[0], "argument to '%s' is missing (expected 1 value)", "-target");
                return false;
            }

            if (!target_init(&ctx->target, &ctx->arena, option)) {
                report_cli_error(&ctx->report, argv[0], "unknown target triple '%s'", option);
                return false;
            }

            continue;
        }

        if (!sv_strncmp(arg, sv("-D"))) {
            const char *option = driver_parse_option(arg, "-D", "-D", &argp, argv_end);
            if (!option) {
                report_cli_error(&ctx->report, argv[0], "argument to '%s' is missing (expected 1 value)", "-D");
                return false;
            }

            const char *eq = strchr(option, '=');
            if (!eq) {
                driver_add_define(ctx, sv_from(option), sv("1"));
            } else {
                driver_add_define(ctx, sv_new(option, eq - option), sv_from(eq + 1));
            }

            continue;
        }

        if (!sv_strncmp(arg, sv("-isystem"))) {
            const char *option = driver_parse_option(arg, "-isystem", "-isystem", &argp, argv_end);
            if (!option) {
                report_cli_error(&ctx->report, argv[0], "argument to '%s' is missing (expected 1 value)", "-isystem");
                return false;
            }

            driver_add_include(ctx, option, false, true);
            continue;
        }

        if (!sv_strncmp(arg, sv("-iquote"))) {
            const char *option = driver_parse_option(arg, "-iquote", "-iquote", &argp, argv_end);
            if (!option) {
                report_cli_error(&ctx->report, argv[0], "argument to '%s' is missing (expected 1 value)", "-iquote");
                return false;
            }

            driver_add_include(ctx, option, true, false);
            continue;
        }

        if (!sv_strncmp(arg, sv("-I"))) {
            const char *option = driver_parse_option(arg, "-I", "-I", &argp, argv_end);
            if (!option) {
                report_cli_error(&ctx->report, argv[0], "argument to '%s' is missing (expected 1 value)", "-I");
                return false;
            }

            driver_add_include(ctx, option, false, false);
            continue;
        }

        if (!sv_strncmp(arg, sv("-fdiagnostics-color="))) {
            const char *option = driver_parse_option(arg, nullptr, "-fdiagnostics-color=", &argp, argv_end);
            if (!option) {
                report_cli_error(&ctx->report, argv[0], "argument to '%s' is missing (expected 1 value)",
                                 "-fdiagnostics-color");
                return false;
            }

            if (!strcmp(option, "always")) {
                report_color(REPORT_COLOR_ON);
            } else if (!strcmp(option, "never")) {
                report_color(REPORT_COLOR_OFF);
            } else if (!strcmp(option, "auto")) {
                report_color(REPORT_COLOR_AUTO);
            } else {
                report_cli_error(&ctx->report, argv[0], "invalid argument '%s' to -fdiagnostics-color=", option);
                return false;
            }

            continue;
        }

        if (!sv_strncmp(arg, sv("-L"))) {
            const char *option = driver_parse_option(arg, "-L", "-L", &argp, argv_end);
            if (!option) {
                report_cli_error(&ctx->report, argv[0], "argument to '%s' is missing (expected 1 value)", "-L");
                return false;
            }

            driver_add_linkarg(ctx, fcc_aprintf(&ctx->arena, "-L%s", option));
            continue;
        }

        if (!sv_strncmp(arg, sv("-l"))) {
            const char *option = driver_parse_option(arg, "-l", "-l", &argp, argv_end);
            if (!option) {
                report_cli_error(&ctx->report, argv[0], "argument to '%s' is missing (expected 1 value)", "-l");
                return false;
            }

            driver_add_linkarg(ctx, fcc_aprintf(&ctx->arena, "-l%s", option));
            continue;
        }

        if (!strcmp(arg, "-")) {
            struct source *src = source_from_stdin(&ctx->source_map);
            list_add_tail(&src->node, &ctx->sources);
            continue;
        }

        if (!sv_strncmp(arg, sv("-o"))) {
            const char *option = driver_parse_option(arg, "-o", "-o", &argp, argv_end);
            if (!option) {
                report_cli_error(&ctx->report, argv[0], "argument to '%s' is missing (expected 1 value)", "-o");
                return false;
            }

            ctx->output = option;
            continue;
        }

        if (arg[0] == '-') {
            // todo: report_cli_error(&ctx->report, argv[0], "unknown option '%s'", arg);
            continue;
        }

        if (is_linker_input(arg)) {
            driver_add_linkarg(ctx, arg);
            continue;
        }

        struct source *src = source_from(&ctx->source_map, arg, false);
        if (src != nullptr) {
            list_add_tail(&src->node, &ctx->sources);
        }
    }

    if (!math_errno_explicit) {
        ctx->math_errno = !target_darwin(&ctx->target);
    }

    if (char_signed) {
        ctx->char_unsigned = false;
    } else if (char_unsigned) {
        ctx->char_unsigned = true;
    } else {
        ctx->char_unsigned = target_abi_aapcs64(&ctx->target);
    }

    if (!use_llvm_explicit && opt_level_explicit) {
        if (ctx->level == OPT_LEVEL_O0) {
            ctx->use_llvm = false;
            ctx->level = OPT_LEVEL_O1;
        } else {
            ctx->use_llvm = true;
        }
    }

    driver_builtin_includes(ctx);
    return true;
}
