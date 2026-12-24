#ifndef AARCH64_H
#define AARCH64_H

#include "abi.h"

struct ArgInfo aarch64_classify_return(struct HirModule *ctx, struct HirType *type);

void aarch64_compute_info(struct HirModule *ctx, struct FunctionInfo *info);

struct HirValue *aarch64_emit_va_arg(struct HirBuilder *ctx, struct HirValue *addr, struct HirType *type);

#endif
