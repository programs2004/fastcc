#include "abi.h"

#include "aarch64.h"
#include "target.h"
#include "x86_64.h"

#include "linux/overflow.h"

#include <assert.h>

static struct ArgInfo abi_init(enum ArgKind kind)
{
    return (struct ArgInfo){.kind = kind};
}

struct ArgInfo abi_init_direct(struct MirType *coercion, u64 offset)
{
    struct ArgInfo abi = abi_init(Direct);
    abi.offset = offset;
    abi.coercion = coercion;
    return abi;
}

struct ArgInfo abi_init_extend(struct HirType *type)
{
    struct ArgInfo abi = abi_init(Extend);

    if (hir_type_is_bool(type)) {
        abi.ZeroExt = true;
        return abi;
    }

    assert(hir_type_is_integer(type));
    auto integer_ty = container_of(type, struct HirIntegerType, type);

    if (integer_ty->IsSigned)
        abi.SignExt = true;
    else
        abi.ZeroExt = true;

    return abi;
}

struct ArgInfo abi_init_indirect(bool byval)
{
    struct ArgInfo abi = abi_init(Indirect);
    abi.IndirectByVal = byval;
    return abi;
}

struct ArgInfo abi_init_ignore(void)
{
    return abi_init(Ignore);
}

struct ArgInfo abi_return_info(struct MirGenModule *ctx, struct HirType *type)
{
    if (target_x86_64(ctx->module->target))
        return x86_classify_return(ctx, type);

    if (target_aarch64(ctx->module->target))
        return aarch64_classify_return(ctx, type);

    unreachable();
}

struct FunctionInfo *abi_function_info(struct MirGenModule *ctx, struct HirType *result, struct HirType *args[],
                                       size_t num_args, size_t num_required)
{
    struct FunctionInfo *new = arena_bump(&ctx->arena, struct_size(new, args, num_args));
    new->result.type = result;
    new->num_args = num_args;
    new->num_required = num_required;

    for (size_t i = 0; i < num_args; i++) {
        new->args[i].type = args[i];
    }

    if (target_abi_system_v(ctx->module->target)) {
        x86_compute_info(ctx, new);
        return new;
    }

    if (target_abi_aapcs64(ctx->module->target) || target_abi_apple_aapcs64(ctx->module->target)) {
        aarch64_compute_info(ctx, new);
        return new;
    }

    unreachable();
}
