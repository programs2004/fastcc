#ifndef X86_64_H
#define X86_64_H

#include "abi.h"

struct ArgInfo x86_classify_return(struct Mirgen *ctx, struct HirType *type);

void x86_compute_info(struct Mirgen *ctx, struct FunctionInfo *info);

struct MirValue *x86_emit_va_arg(struct Mirgen *ctx, struct HirVAArgInst *inst);

#endif
