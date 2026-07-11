#ifndef LLVM_H
#define LLVM_H

#include "driver.h"
#include "mir.h"

bool llvm_emit_ir(struct MirModule *ctx, struct driver *driver, const char *path);

bool llvm_emit_obj(struct MirModule *ctx, struct driver *driver, const char *path);

#endif
