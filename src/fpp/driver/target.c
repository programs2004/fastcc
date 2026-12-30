#include "target.h"

#include "sv.h"

#include <stdio.h>
#include <string.h>
#include <sys/utsname.h>

#if __APPLE__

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

static bool parse_arch(struct sv name, enum target_arch *arch)
{
    if (!sv_strcmp(name, sv("x86_64")) || !sv_strcmp(name, sv("amd64"))) {
        *arch = TRIPLE_ARCH_X86_64;
        return true;
    }

    if (!sv_strcmp(name, sv("aarch64")) || !sv_strcmp(name, sv("arm64"))) {
        *arch = TRIPLE_ARCH_AARCH64;
        return true;
    }

    return false;
}

static bool parse_versioned(struct sv name, struct sv prefix)
{
    if (name.size < prefix.size || sv_strncmp(name.data, prefix))
        return false;

    return strspn(&name.data[prefix.size], "0123456789.") == name.size - prefix.size;
}

static bool parse_os(struct sv name, enum target_os *os)
{
    if (parse_versioned(name, sv("linux"))) {
        *os = TRIPLE_OS_LINUX;
        return true;
    }

    if (parse_versioned(name, sv("darwin")) || parse_versioned(name, sv("macosx")) ||
        parse_versioned(name, sv("macos"))) {
        *os = TRIPLE_OS_DARWIN;
        return true;
    }

    return false;
}

static bool parse_environment(struct target *ctx, struct sv name)
{
    if (!sv_strcmp(name, sv("unknown")))
        return true;

    if (target_darwin(ctx))
        return !sv_strcmp(name, sv("macho"));

    return !sv_strcmp(name, sv("elf")) || parse_versioned(name, sv("gnu"));
}

static const char *macos_triple(struct target *ctx, struct arena *arena, const char *os)
{
    unsigned major = 0, minor = 0, patch = 0;
    sscanf(os, "%*[a-z]%u.%u.%u", &major, &minor, &patch);

    // note: darwin versions are numbered differently from macOS versions before darwin27.
    if (!strncmp(os, "darwin", strlen("darwin")) && major > 0 && major < 27) {
        patch = 0;

        if (major < 20) {
            minor = max(major, 4u) - 4;
            major = 10;
        } else {
            minor = 0;
            major = major < 25 ? major - 9 : major + 1;
        }
    }

    if (target_aarch64(ctx) && major < 11)
        return "arm64-apple-macosx11.0.0";

    if (major == 0)
        return "x86_64-apple-macosx10.13.0";

    const char *arch = target_aarch64(ctx) ? "arm64" : "x86_64";
    return fcc_aprintf(arena, "%s-apple-macosx%u.%u.%u", arch, major, minor, patch);
}

static void target_layout(struct target *ctx)
{
    if (target_abi_system_v(ctx)) {
        ctx->num_gpregs = 6;
        ctx->size_valist = 24;
        ctx->bits_long_double = 80;
        ctx->size_long_double = 16;
    } else if (target_abi_aapcs64(ctx)) {
        ctx->num_gpregs = 8;
        ctx->size_valist = 32;
        ctx->bits_long_double = 128;
        ctx->size_long_double = 16;
    } else {
        ctx->num_gpregs = 8;
        ctx->size_valist = 8;
        ctx->bits_long_double = 64;
        ctx->size_long_double = 8;
    }

    ctx->num_fpregs = 8;
    ctx->max_alignment = target_abi_apple_aapcs64(ctx) ? 8 : 16;
}

bool target_init(struct target *ctx, struct arena *arena, const char *triple)
{
    bool has_arch = false;
    const char *os = nullptr;

    while (true) {
        struct sv name = sv_new(triple, strcspn(triple, "-"));
        if (!has_arch && parse_arch(name, &ctx->arch)) {
            has_arch = true;
        } else if (!os && parse_os(name, &ctx->os)) {
            os = name.data;
        } else if (os && !parse_environment(ctx, name)) {
            return false;
        }

        if (name.data[name.size] == '\0')
            break;

        triple += name.size + 1;
    }

    if (!has_arch || !os)
        return false;

    if (target_darwin(ctx)) {
        ctx->triple = macos_triple(ctx, arena, os);
    } else {
        ctx->triple = target_x86_64(ctx) ? "x86_64-unknown-linux-gnu" : "aarch64-unknown-linux-gnu";
    }

    target_layout(ctx);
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
