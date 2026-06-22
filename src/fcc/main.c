#include "ast_expr.h"
#include "codegen.h"
#include "ir_cranelift.h"
#include "ir_llvm.h"
#include "parser.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static const char *setdir(struct driver *driver, const char *path, const char *filepath)
{
    const char *slash = strrchr(filepath, '/');
    const char *filename = slash ? slash + 1 : filepath;

    size_t len = strlen(path) + strlen(filename) + 2;
    char *output = arena_bump(&driver->arena, len);

    fcc_snprintf(output, len, "%s/%s", path, filename);
    return output;
}

static const char *setext(struct driver *driver, const char *path, const char *ext)
{
    const char *dot = strrchr(path, '.');
    size_t len_file = dot ? (size_t)(dot - path) : strlen(path);

    size_t len_ext = strlen(ext);
    char *output = arena_bump(&driver->arena, len_file + len_ext + 2);

    memcpy(output, path, len_file);
    output[len_file] = '\0';

    strcat(output, ".");
    strcat(output, ext);

    return output;
}

static int compile_obj(struct driver *driver, struct source *src, const char *path)
{
    struct report *report = &driver->report;
    if (driver->pp_only) {
        struct pp_lexer pp_lexer;
        pp_lexer_init(&pp_lexer, report, src);

        struct pp_parser pp_parser;
        pp_parser_init(&pp_parser, driver, &pp_lexer.stream, src->path);

        pp_parser_preprocess(&pp_parser);
        pp_parser_dispose(&pp_parser);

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
    if (driver->ast_dump) {
        struct ASTDumper dump;
        InitASTDumper(&dump, &ast);
        ast_dump(&dump, unit);
        DisposeASTContext(&ast);
        goto cleanup;
    }

    if (driver->cc_only || report->num_error > 0) {
        DisposeASTContext(&ast);
        goto cleanup;
    }

    struct IrModule module;
    ir_module_init(&module, &driver->target);

    struct codegen codegen;
    codegen_init(&codegen, &ast, &module);

    codegen_translation_unit(&codegen, unit);
    DisposeASTContext(&ast);

    if (driver->asm_only) {
        // todo: cranelift cannot emit assembly yet, so both backends emit IR here.
        if (driver->use_llvm) {
            llvm_module_write_ir(&module, driver, path ? path : setext(driver, src->path, "ll"));
        } else {
            cranelift_module_write_ir(&module, driver, path ? path : setext(driver, src->path, "ll"));
        }
    } else {
        if (driver->use_llvm) {
            llvm_module_write_obj(&module, driver, path ? path : setext(driver, src->path, "o"));
        } else {
            cranelift_module_write_obj(&module, driver, path ? path : setext(driver, src->path, "o"));
        }
    }

    ir_module_dispose(&module);

cleanup:
    lexer_dispose(&lexer);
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

static inline bool linker_execute(struct driver *driver, const char **argv)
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

    if (WIFEXITED(status))
        return WEXITSTATUS(status) == 0;

    return false;
}

struct linker {
    struct driver *driver;
    const char **argv;
    size_t argc;
    size_t cap;
};

void linker_init(struct linker *ctx, struct driver *driver)
{
    ctx->driver = driver;
    ctx->argv = nullptr;
    ctx->argc = 0;
    ctx->cap = 0;
}

static inline void linker_append(struct linker *ctx, const char *arg)
{
    if (ctx->argc + 1 >= ctx->cap) {
        size_t new_cap = ctx->cap ? ctx->cap : 64;
        while (ctx->argc + 1 >= new_cap) {
            new_cap *= 2;
        }

        const char **new_argv = arena_bump(&ctx->driver->arena, new_cap * sizeof(*new_argv));
        if (ctx->argv != nullptr) {
            memcpy(new_argv, ctx->argv, ctx->argc * sizeof(*new_argv));
        }

        ctx->cap = new_cap;
        ctx->argv = new_argv;
    }

    ctx->argv[ctx->argc++] = arg;
}

static inline void linker_append_fmt(struct linker *ctx, const char *fmt, ...)
{
    va_list args;
    va_start(args);

    const char *arg = fcc_vaprintf(&ctx->driver->arena, fmt, &args);
    va_end(args);

    linker_append(ctx, arg);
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
        const char *crt1 = driver->link_pie ? "Scrt1.o" : "crt1.o";

        linker_append_fmt(&ctx, "-L%s/usr/lib/gcc/%s/13", sysroot, linux_arch);
        linker_append_fmt(&ctx, "-L%s/usr/lib/%s", sysroot, linux_arch);
        linker_append_fmt(&ctx, "-L%s/lib/%s", sysroot, linux_arch);
        if (!driver->link_shared) {
            linker_append_fmt(&ctx, "%s/usr/lib/%s/%s", sysroot, linux_arch, crt1);
        }
        linker_append_fmt(&ctx, "%s/usr/lib/%s/crti.o", sysroot, linux_arch);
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

        linker_append_fmt(&ctx, "%s/usr/lib/%s/crtn.o", driver->sysroot, linux_arch);
    } else {
        if (!driver->link_nolibs) {
            linker_append(&ctx, "-lSystem");
        }
    }

    linker_append(&ctx, nullptr);
    return linker_execute(driver, ctx.argv);
}

static bool compile(struct driver *driver)
{
    bool nolink = (driver->pp_only || driver->cc_only || driver->ast_dump || driver->asm_only || driver->obj_only);

    struct source *source;
    list_for_each_entry (source, &driver->sources, node) {
        if (nolink) {
            if (compile_obj(driver, source, driver->output))
                return false;
        } else {
            const char *objpath = source->path;
            objpath = setdir(driver, "/tmp", objpath);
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

    struct driver driver;
    driver_init(&driver);

    if (!driver_parse_arguments(&driver, argc, argv))
        goto panic;

    if (list_empty(&driver.linkargs) && list_empty(&driver.sources)) {
        report_cli_error(&driver.report, argv[0], "no input files");
        goto panic;
    }

    bool outgen = (driver.asm_only || driver.obj_only);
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
