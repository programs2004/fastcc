#include "target.h"

#include <string.h>
#include <sys/utsname.h>

#if __APPLE__

#include <stdio.h>
#include <stdlib.h>
#include <sys/sysctl.h>

static const char *uname_release(void)
{
    static struct utsname u;
    if (uname(&u) != 0)
        return "";

    return u.release;
}

const char *triple_current(void)
{
    static char triple[512];
    const char *release = uname_release();

#ifdef __aarch64__
    snprintf(triple, sizeof triple, "arm64-apple-darwin%s", release);
    return triple;
#elifdef __x86_64__
    snprintf(triple, sizeof triple, "x86_64-apple-darwin%s", release);
    return triple;
#else
    snprintf(triple, sizeof triple, "unknown-apple-darwin%s", release);
    return triple;
#endif
}

const char *triple_macos_version(void)
{
    static char buf[100];
    size_t n = sizeof(buf);

    if (sysctlbyname("kern.osproductversion", buf, &n, nullptr, 0) == 0) {
        buf[n - 1] = '\0';
        return buf;
    }

    return "";
}

#elifdef __linux__

const char *triple_current(void)
{
#ifdef __aarch64__
    return "aarch64-unknown-linux-gnu";
#elifdef __x86_64__
    return "x86_64-pc-linux-gnu";
#else
    return "unknown-linux-gnu";
#endif
}

const char *triple_macos_version(void)
{
    return "";
}

#else

const char *triple_current(void)
{
    return "unknown-unknown-unknown";
}

const char *triple_macos_version(void)
{
    return "";
}

#endif

static bool parse_os(const char *target, enum target_os *os)
{
    if (strstr(target, "linux")) {
        *os = TRIPLE_OS_LINUX;
        return true;
    }

    if (strstr(target, "darwin")) {
        *os = TRIPLE_OS_DARWIN;
        return true;
    }

    return false;
}

static bool parse_arch(const char *target, enum target_arch *arch)
{
    if (strstr(target, "x86_64") || strstr(target, "amd64")) {
        *arch = TRIPLE_ARCH_X86_64;
        return true;
    }

    if (strstr(target, "aarch64") || strstr(target, "arm64")) {
        *arch = TRIPLE_ARCH_AARCH64;
        return true;
    }

    return false;
}

static void target_layout(struct target *ctx)
{
    if (target_x86_64(ctx)) {
        ctx->num_gpregs = 6;
        ctx->num_fpregs = 8;
    } else {
        ctx->num_gpregs = 8;
        ctx->num_fpregs = 8;
    }

    ctx->max_alignment = target_apple_aarch64(ctx) ? 8 : 16;

    if (target_x86_64(ctx)) {
        ctx->size_valist = 24;
        ctx->bits_long_double = 80;
        ctx->size_long_double = 16;
    } else if (target_darwin(ctx)) {
        ctx->size_valist = 8;
        ctx->bits_long_double = 64;
        ctx->size_long_double = 8;
    } else {
        ctx->size_valist = 32;
        ctx->bits_long_double = 128;
        ctx->size_long_double = 16;
    }
}

bool target_init(struct target *ctx, const char *triple)
{
    if (!parse_os(triple, &ctx->os))
        return false;

    if (!parse_arch(triple, &ctx->arch))
        return false;

    target_layout(ctx);
    ctx->triple = triple;

    return true;
}

static const char *darwin_default_sysroot(void)
{
    return "/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk";
}

const char *target_default_sysroot(struct target *ctx)
{
    if (target_linux(ctx))
        return "";

    if (target_darwin(ctx))
        return darwin_default_sysroot();

    unreachable();
}
