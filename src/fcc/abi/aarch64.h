#ifndef AARCH64_H
#define AARCH64_H

#include "abi.h"

struct ArgInfo aarch64_classify_return(struct Mirgen *ctx, struct HirType *type);

void aarch64_compute_info(struct Mirgen *ctx, struct FunctionInfo *info);

struct MirValue *aarch64_emit_va_arg(struct Mirgen *ctx, struct HirVAArgInst *inst);

#endif
