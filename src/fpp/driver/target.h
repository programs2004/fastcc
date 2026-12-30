#ifndef TARGET_H
#define TARGET_H

#include "arena.h"

#include "linux/minmax.h"
#include "linux/types.h"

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

bool target_init(struct target *ctx, struct arena *arena, const char *triple);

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

static inline bool target_has_float128(struct target *ctx)
{
    return target_x86_64(ctx) && target_linux(ctx);
}

static inline bool target_abi_system_v(struct target *ctx)
{
    return target_x86_64(ctx);
}

static inline bool target_abi_aapcs64(struct target *ctx)
{
    return target_aarch64(ctx) && target_linux(ctx);
}

static inline bool target_abi_apple_aapcs64(struct target *ctx)
{
    return target_aarch64(ctx) && target_darwin(ctx);
}

static inline size_t target_max_atomic_inline_width(struct target *ctx)
{
    // note: x86-64 inlines 16-byte atomics only with cx16, which the default darwin CPU has.
    return target_aarch64(ctx) || target_darwin(ctx) ? 128 : 64;
}

static inline size_t target_abi_vector_alignment(struct target *ctx, size_t size)
{
    if (target_abi_system_v(ctx) && !target_darwin(ctx))
        return size;

    return min(size, zu(16));
}

#endif
