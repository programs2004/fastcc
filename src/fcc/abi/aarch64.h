#ifndef AARCH64_H
#define AARCH64_H

#include "abi.h"
#include "mirgen.h"

struct ArgInfo aarch64_classify_return(struct HirModule *ctx, struct HirType *type);

void aarch64_compute_info(struct HirModule *ctx, struct FunctionInfo *info);

struct MirgenValue *aarch64_emit_va_arg(struct Mirgen *ctx, struct MirgenValue *addr, struct HirType *type);

#endif
