#ifndef AARCH64_H
#define AARCH64_H

#include "abi.h"

void aarch64_classify_return(struct HirModule *ctx, struct HirType *type, struct HirAbiInfo *abi);

void aarch64_classify_argument(struct HirModule *ctx, struct HirType *type, struct HirAbiInfo *abi);

struct HirValue aarch64_emit_va_arg(struct HirBuilder *ctx, struct HirValue addr, struct HirType *type);

#endif
