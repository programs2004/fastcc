#ifndef LOADER_H
#define LOADER_H

#include "driver.h"
#include "lir.h"
#include "mir.h"

void llvm_emit(struct MirModule *ctx, struct driver *driver, const char *path);

void cranelift_emit(struct LirModule *ctx, struct driver *driver, const char *path);

#endif
