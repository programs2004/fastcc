#include "ast_type.h"
#include "codegen.h"
#include "lirgen.h"
#include "loader.h"
#include "mirgen.h"
#include "parser.h"

#include "linux/array_size.h"

#include <errno.h>
#include <glob.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static const char *setdir(struct driver *driver, const char *path, const char *filepath)
{
    const char *slash = strrchr(filepath, '/');
    const char *filename = slash ? slash + 1 : filepath;
    return fcc_aprintf(&driver->arena, "%s/%s", path, filename);
}

static const char *setext(struct driver *driver, const char *path, const char *ext)
{
    const char *dot = strrchr(path, '.');
    size_t len = dot ? dot - path : strlen(path);
    return fcc_aprintf(&driver->arena, "%S.%s", sv_new(path, len), ext);
}

static const char *llvm_output_ext(struct driver *driver)
{
    if (driver->emit_llvm)
        return driver->asm_only ? "ll" : "bc";

    return driver->asm_only ? "s" : "o";
}

static int compile_obj(struct driver *driver, struct source *src, const char *path)
{
    struct report *report = &driver->report;
    if (driver->pp_only) {
        struct pp_lexer pp_lexer;
        pp_lexer_init(&pp_lexer, driver, src);

        struct pp_parser pp_parser;
        pp_parser_init(&pp_parser, driver, &pp_lexer);

        if (driver->no_output) {
            pp_parser_discard(&pp_parser);
        } else {
            FILE *output = driver->output ? fopen(driver->output, "w") : stdout;
            pp_parser_preprocess(&pp_parser, output);
        }

        report_print(report);
        return report->num_error > 0;
    }

    struct ASTContext ast;
    InitASTContext(&ast, driver);

    struct lexer lexer;
    lexer_init(&lexer, driver, src);

    struct parser parser;
    parser_init(&parser, report, &lexer, &ast);

    struct TranslationUnitDecl *unit = parse_translation_unit(&parser);
    if (driver->cc_only || report->num_error > 0) {
        DisposeASTContext(&ast);
        goto cleanup;
    }

    struct HirModule hir;
    hir_module_init(&hir, &driver->target);

    struct codegen codegen;
    codegen_init(&codegen, &ast, &hir);

    codegen_translation_unit(&codegen, unit);
    DisposeASTContext(&ast);

    struct MirModule mir;
    mirgen_module(&mir, &hir);
    hir_module_dispose(&hir);

    if (driver->use_llvm) {
        const char *output_path = path ? path : setext(driver, src->path, llvm_output_ext(driver));
        llvm_emit(&mir, driver, output_path);
        mir_module_dispose(&mir);
    } else {
        const char *output_path = path ? path : setext(driver, src->path, driver->asm_only ? "clif" : "o");
        struct LirModule lir;
        lirgen_module(&lir, &mir);
        mir_module_dispose(&mir);

        cranelift_emit(&lir, driver, output_path);
        lir_module_dispose(&lir);
    }

cleanup:
    report_print(report);
    return report->num_error > 0;
}

enum linkarg_type {
    LINKARG_OPT,
    LINKARG_OBJ,
    LINKARG_LIB,
};

static enum linkarg_type linkarg_type(const char *arg)
{
    const char *ext = strrchr(arg, '.');
    if (ext && !strcmp(ext, ".o"))
        return LINKARG_OBJ;

    if (is_linker_input(arg))
        return LINKARG_LIB;

    if (!strncmp(arg, "-l", 2))
        return LINKARG_LIB;

    return LINKARG_OPT;
}

static bool linker_execute(struct driver *driver, const char **argv)
{
    pid_t pid = fork();
    if (pid < 0) {
        report_cli_error(&driver->report, "fcc", "failed to fork linker: %s", strerror(errno));
        return false;
    }

    if (pid == 0) {
        execvp(argv[0], (char *const *)argv);
        exit(1);
    }

    int status = 0;
    if (waitpid(pid, &status, 0) < 0) {
        report_cli_error(&driver->report, "fcc", "failed to wait for linker: %s", strerror(errno));
        return false;
    }

    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

struct linker {
    struct driver *driver;
    const char **argv;
    size_t argc;
    size_t cap;
};

static void linker_init(struct linker *ctx, struct driver *driver)
{
    ctx->driver = driver;
    ctx->argv = nullptr;
    ctx->argc = 0;
    ctx->cap = 0;
}

static void linker_append(struct linker *ctx, const char *arg)
{
    if (ctx->argc == ctx->cap) {
        ctx->cap = ctx->cap ? ctx->cap * 2 : 64;
        const char **new = arena_bump(&ctx->driver->arena, ctx->cap * sizeof(const char *));

        memcpy(new, ctx->argv, ctx->argc * sizeof(const char *));
        ctx->argv = new;
    }

    ctx->argv[ctx->argc++] = arg;
}

static void linker_append_fmt(struct linker *ctx, const char *fmt, ...)
{
    va_list args;
    va_start(args);

    const char *arg = fcc_vaprintf(&ctx->driver->arena, fmt, &args);
    va_end(args);

    linker_append(ctx, arg);
}

static const char *find_gcc_dir(struct driver *driver)
{
    static const char *const parents[] = {"lib64/gcc", "lib64/gcc-cross", "lib/gcc", "lib/gcc-cross"};
    static const char *const vendors[] = {
        "unknown-linux-gnu", "linux-gnu",       "pc-linux-gnu",    "none-linux-gnu", "redhat-linux6E", "redhat-linux",
        "suse-linux",        "manbo-linux-gnu", "slackware-linux", "unknown-linux",  "amazon-linux",
    };

    const char *sysroot = driver->sysroot;
    const char *arch = target_x86_64(&driver->target) ? "x86_64" : "aarch64";

    glob_t files = {};
    for (size_t i = 0; i < ARRAY_SIZE(parents); i++) {
        for (size_t j = 0; j < ARRAY_SIZE(vendors); j++) {
            const char *parent = fcc_aprintf(&driver->arena, "%s/usr/%s/%s-%s", sysroot, parents[i], arch, vendors[j]);
            const char *pattern = fcc_aprintf(&driver->arena, "%s/*/crtbegin.o", parent);
            glob(pattern, GLOB_APPEND | GLOB_NOSORT, nullptr, &files);
        }
    }

    // note: only GCC 4.1.1 and later are considered.
    u64 max_version = u64(4) << 32 | 1 << 16;

    const char *result = nullptr;
    for (size_t i = 0; i < files.gl_pathc; i++) {
        char *path = files.gl_pathv[i];
        *strrchr(path, '/') = '\0';

        // note: omitted components sort higher, so that 13 is newer than 13.2.
        u32 major = 0, minor = UINT16_MAX, patch = UINT16_MAX;
        sscanf(strrchr(path, '/') + 1, "%u.%u.%u", &major, &minor, &patch);

        u64 version = u64(major) << 32 | minor << 16 | patch;
        if (version > max_version) {
            max_version = version;
            result = fcc_aprintf(&driver->arena, "%s", path);
        }
    }

    globfree(&files);
    return result;
}

static bool link_executable(struct driver *driver)
{
    const char *output = driver->output ? driver->output : "a.out";

    bool is_linux = target_linux(&driver->target);
    bool is_x86_64 = target_x86_64(&driver->target);

    const char *linux_arch = nullptr;
    const char *sysroot = driver->sysroot;

    struct linker ctx;
    linker_init(&ctx, driver);
    linker_append(&ctx, "ld");

    if (is_linux) {
        const char *linux_dynlink = nullptr;
        if (is_x86_64) {
            linux_arch = "x86_64-linux-gnu";
            linux_dynlink = "/lib64/ld-linux-x86-64.so.2";
        } else {
            linux_arch = "aarch64-linux-gnu";
            linux_dynlink = "/lib/ld-linux-aarch64.so.1";
        }

        linker_append_fmt(&ctx, "--sysroot=%s", sysroot);
        linker_append(&ctx, "-dynamic-linker");
        linker_append(&ctx, linux_dynlink);
    } else {
        const char *sdk_version = triple_macos_version();
        linker_append(&ctx, "-syslibroot");
        linker_append(&ctx, sysroot);
        linker_append(&ctx, "-arch");
        linker_append(&ctx, is_x86_64 ? "x86_64" : "arm64");
        linker_append(&ctx, "-platform_version");
        linker_append(&ctx, "macos");
        linker_append(&ctx, sdk_version);
        linker_append(&ctx, sdk_version);
    }

    linker_append(&ctx, "-o");
    linker_append(&ctx, output);

    if (is_linux) {
        const char *gcc = find_gcc_dir(driver);
        if (gcc)
            linker_append_fmt(&ctx, "-L%s", gcc);

        linker_append_fmt(&ctx, "-L%s/usr/lib/%s", sysroot, linux_arch);
        linker_append_fmt(&ctx, "-L%s/lib/%s", sysroot, linux_arch);

        if (!driver->link_shared)
            linker_append(&ctx, driver->link_pie ? "-l:Scrt1.o" : "-l:crt1.o");

        linker_append(&ctx, "-l:crti.o");
    }

    struct driver_linkarg *it;
    list_for_each_entry (it, &driver->linkargs, node) {
        if (linkarg_type(it->arg) == LINKARG_OPT) {
            linker_append(&ctx, it->arg);
        }
    }

    list_for_each_entry (it, &driver->linkargs, node) {
        if (linkarg_type(it->arg) == LINKARG_OBJ) {
            linker_append(&ctx, it->arg);
        }
    }

    list_for_each_entry (it, &driver->linkargs, node) {
        if (linkarg_type(it->arg) == LINKARG_LIB) {
            linker_append(&ctx, it->arg);
        }
    }

    if (is_linux) {
        if (!driver->link_nolibs) {
            linker_append(&ctx, "-lgcc_s");
            linker_append(&ctx, "-lgcc");
            linker_append(&ctx, "-lc");
        }

        linker_append(&ctx, "-l:crtn.o");
    } else if (!driver->link_nolibs) {
        linker_append(&ctx, "-lSystem");
    }

    linker_append(&ctx, nullptr);
    return linker_execute(driver, ctx.argv);
}

static bool compile(struct driver *driver)
{
    bool nolink = (driver->pp_only || driver->cc_only || driver->asm_only || driver->obj_only || driver->emit_llvm);

    struct source *source;
    list_for_each_entry (source, &driver->sources, node) {
        if (nolink) {
            if (compile_obj(driver, source, driver->output))
                return false;
        } else {
            const char *objpath = setdir(driver, "/tmp", source->path);
            objpath = setext(driver, objpath, "o");

            if (compile_obj(driver, source, objpath))
                return false;

            driver_add_linkarg(driver, objpath);
        }
    }

    if (nolink)
        return true;

    return link_executable(driver);
}

int main(int argc, char **argv)
{
    fcc_printf_format('E', expr_format);
    fcc_printf_format('I', mps_format);
    fcc_printf_format('S', sv_format);
    fcc_printf_format('T', type_format);
    fcc_printf_format('U', mpi_format);

    struct driver driver;
    driver_init(&driver);

    if (!driver_parse_arguments(&driver, argc, argv))
        goto panic;

    if (list_empty(&driver.linkargs) && list_empty(&driver.sources)) {
        report_cli_error(&driver.report, argv[0], "no input files");
        goto panic;
    }

    bool outgen = (driver.asm_only || driver.obj_only || driver.emit_llvm);
    size_t num_sources = list_count_nodes(&driver.sources);

    if (outgen && driver.output && num_sources > 1) {
        report_cli_error(&driver.report, argv[0], "cannot specify -o when generating multiple output files");
        goto panic;
    }

    bool succeed = compile(&driver);
    driver_dispose(&driver);
    return !succeed;

panic:
    driver_dispose(&driver);
    return 1;
}
