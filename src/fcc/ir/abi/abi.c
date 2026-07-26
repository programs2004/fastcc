#include "abi.h"

#include "aarch64.h"
#include "target.h"
#include "x86_64.h"

#include <assert.h>

static inline void abi_init(struct HirAbiInfo *abi, enum HirAbiKind kind)
{
    abi->kind = kind;
    abi->offset = 0;
    abi->coercion = nullptr;
    abi->SignExt = false;
    abi->ZeroExt = false;
    abi->IndirectByVal = false;
}

void abi_init_direct(struct HirAbiInfo *abi, struct HirType *coercion, size_t offset)
{
    abi_init(abi, HIR_ABI_DIRECT);
    abi->offset = offset;
    abi->coercion = coercion;
}

void abi_init_extend(struct HirAbiInfo *abi, struct HirType *type)
{
    abi_init(abi, HIR_ABI_EXTEND);
    abi->coercion = type;

    if (type_bool(type)) {
        abi->ZeroExt = true;
        return;
    }

    assert(type_integer(type));
    auto integer_ty = container_of(type, struct HirIntegerType, type);

    if (integer_ty->IsSigned)
        abi->SignExt = true;
    else
        abi->ZeroExt = true;
}

void abi_init_indirect(struct HirAbiInfo *abi, bool byval)
{
    abi_init(abi, HIR_ABI_INDIRECT);
    abi->IndirectByVal = byval;
}

void abi_init_ignore(struct HirAbiInfo *abi)
{
    abi_init(abi, HIR_ABI_IGNORE);
}

void abi_classify_return(struct HirModule *ctx, struct HirType *type, struct HirAbiInfo *abi)
{
    if (target_x86_64(ctx->target)) {
        x86_classify_return(ctx, type, abi);
        return;
    }

    if (target_aarch64(ctx->target)) {
        aarch64_classify_return(ctx, type, abi);
        return;
    }

    unreachable();
}

void abi_classify_argument(struct HirModule *ctx, struct HirType *type, struct HirAbiInfo *abi)
{
    if (target_x86_64(ctx->target)) {
        x86_classify_argument(ctx, type, abi);
        return;
    }

    if (target_aarch64(ctx->target)) {
        aarch64_classify_argument(ctx, type, abi);
        return;
    }

    unreachable();
}
