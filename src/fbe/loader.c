#include "loader.h"

#include <dlfcn.h>
#include <string.h>

#if defined(__APPLE__)
#define LOADER_PATH "@loader_path"
#elif defined(__linux__)
#define LOADER_PATH "$ORIGIN"
#else
#error "unsupported platform"
#endif

typedef void (*llvm_emit_function)(struct MirModule *, struct driver *, const char *);
typedef void (*cranelift_emit_function)(struct LirModule *, struct driver *, const char *);

static llvm_emit_function llvm_load(void)
{
    static void *handle;
    static llvm_emit_function llvm_emit;

    if (llvm_emit)
        return llvm_emit;

    if (!handle) {
        handle = dlopen(LOADER_PATH "/fbe_llvm.so", RTLD_NOW | RTLD_LOCAL);
        if (!handle)
            return nullptr;
    }

    dlerror();

    void *symbol = dlsym(handle, "llvm_emit_impl");
    if (!symbol)
        return nullptr;

    memcpy(&llvm_emit, &symbol, sizeof symbol);
    return llvm_emit;
}

static cranelift_emit_function cranelift_load(void)
{
    static void *handle;
    static cranelift_emit_function cranelift_emit;

    if (cranelift_emit)
        return cranelift_emit;

    if (!handle) {
        handle = dlopen(LOADER_PATH "/fbe_cranelift.so", RTLD_NOW | RTLD_LOCAL);
        if (!handle)
            return nullptr;
    }

    dlerror();

    void *symbol = dlsym(handle, "cranelift_emit_impl");
    if (!symbol)
        return nullptr;

    memcpy(&cranelift_emit, &symbol, sizeof symbol);
    return cranelift_emit;
}

void llvm_emit(struct MirModule *ctx, struct driver *driver, const char *path)
{
    llvm_emit_function llvm_emit_impl = llvm_load();
    if (!llvm_emit_impl) {
        const char *error = dlerror();
        report_fatal_error(&driver->report, "failed to load LLVM backend: %s", error ? error : "unknown error");
    }

    llvm_emit_impl(ctx, driver, path);
}

void cranelift_emit(struct LirModule *ctx, struct driver *driver, const char *path)
{
    cranelift_emit_function cranelift_emit_impl = cranelift_load();
    if (!cranelift_emit_impl) {
        const char *error = dlerror();
        report_fatal_error(&driver->report, "failed to load cranelift backend: %s", error ? error : "unknown error");
    }

    cranelift_emit_impl(ctx, driver, path);
}
