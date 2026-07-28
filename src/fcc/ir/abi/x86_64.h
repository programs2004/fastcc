#ifndef X86_64_H
#define X86_64_H

#include "abi.h"

void x86_classify_return(struct HirModule *ctx, struct HirType *type, struct HirAbiInfo *abi);

void x86_classify_argument(struct HirModule *ctx, struct HirType *type, struct HirAbiInfo *abi);

struct HirValue x86_emit_va_arg(struct HirBuilder *ctx, struct HirValue addr, struct HirType *type);

#endif
