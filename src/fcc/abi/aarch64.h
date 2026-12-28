#ifndef AARCH64_H
#define AARCH64_H

#include "abi.h"

struct ArgInfo aarch64_classify_return(struct MirGenModule *ctx, struct HirType *type);

void aarch64_compute_info(struct MirGenModule *ctx, struct FunctionInfo *info);

struct MirValue *aarch64_emit_va_arg(struct MirGenBuilder *ctx, struct HirVAArgInst *inst);

#endif
