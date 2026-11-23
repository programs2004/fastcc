#ifndef TARGET_H
#define TARGET_H

#include <stddef.h>

enum target_os {
    TRIPLE_OS_LINUX,
    TRIPLE_OS_DARWIN,
};

enum target_arch {
    TRIPLE_ARCH_X86_64,
    TRIPLE_ARCH_AARCH64,
};

struct target {
    const char *triple;

    size_t num_gpregs;
    size_t num_fpregs;
    size_t size_valist;
    size_t max_alignment;
    size_t bits_long_double;
    size_t size_long_double;

    enum target_os os;
    enum target_arch arch;
};

const char *triple_current(void);

const char *triple_macos_version(void);

bool target_init(struct target *ctx, const char *triple);

const char *target_default_sysroot(struct target *ctx);

static inline bool target_linux(struct target *ctx)
{
    return ctx->os == TRIPLE_OS_LINUX;
}

static inline bool target_darwin(struct target *ctx)
{
    return ctx->os == TRIPLE_OS_DARWIN;
}

static inline bool target_x86_64(struct target *ctx)
{
    return ctx->arch == TRIPLE_ARCH_X86_64;
}

static inline bool target_aarch64(struct target *ctx)
{
    return ctx->arch == TRIPLE_ARCH_AARCH64;
}

static inline bool target_apple_aarch64(struct target *ctx)
{
    return target_darwin(ctx) && target_aarch64(ctx);
}

static inline size_t target_max_atomic_inline_width(struct target *ctx)
{
    // note: x86-64 inlines 16-byte atomics only with cx16, which the default darwin CPU has.
    return target_aarch64(ctx) || target_darwin(ctx) ? 128 : 64;
}

#endif
