#ifndef IR_LLVM_H
#define IR_LLVM_H

#include "driver.h"
#include "ir.h"

bool llvm_module_write_ir(struct IrModule *ctx, struct driver *driver, const char *path);

bool llvm_module_write_obj(struct IrModule *ctx, struct driver *driver, const char *path);

#endif
