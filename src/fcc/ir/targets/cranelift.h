#ifndef CRANELIFT_H
#define CRANELIFT_H

#include "driver.h"
#include "mir.h"

bool cranelift_emit_ir(struct MirModule *ctx, struct driver *driver, const char *path);

bool cranelift_emit_obj(struct MirModule *ctx, struct driver *driver, const char *path);

#endif
