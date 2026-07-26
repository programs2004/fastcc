#ifndef AARCH64_H
#define AARCH64_H

#include "abi.h"

void aarch64_classify_return(struct HirModule *ctx, struct HirType *type, struct HirAbiInfo *abi);

void aarch64_classify_argument(struct HirModule *ctx, struct HirType *type, struct HirAbiInfo *abi);

struct MirValue *aarch64_emit_va_arg(struct HirModule *ctx, struct MirBuilder *builder, struct MirValue *ptr,
                                     struct HirType *type);

#endif
