#ifndef X86_64_H
#define X86_64_H

#include "abi.h"

void x86_classify_return(struct HirModule *ctx, struct HirType *type, struct HirAbiInfo *abi);

void x86_classify_argument(struct HirModule *ctx, struct HirType *type, struct HirAbiInfo *abi);

struct MirValue *x86_emit_va_arg(struct HirModule *ctx, struct MirBuilder *builder, struct MirValue *ptr,
                                 struct HirType *type);

#endif
