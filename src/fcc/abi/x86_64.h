#ifndef X86_64_H
#define X86_64_H

#include "abi.h"
#include "mirgen.h"

struct ArgInfo x86_classify_return(struct HirModule *ctx, struct HirType *type);

void x86_compute_info(struct HirModule *ctx, struct FunctionInfo *info);

struct MirgenValue *x86_emit_va_arg(struct Mirgen *ctx, struct MirgenValue *addr, struct HirType *type);

#endif
