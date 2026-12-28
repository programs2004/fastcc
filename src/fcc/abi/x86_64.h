#ifndef X86_64_H
#define X86_64_H

#include "abi.h"

struct ArgInfo x86_classify_return(struct MirGenModule *ctx, struct HirType *type);

void x86_compute_info(struct MirGenModule *ctx, struct FunctionInfo *info);

struct MirValue *x86_emit_va_arg(struct MirGenBuilder *ctx, struct HirVAArgInst *inst);

#endif
