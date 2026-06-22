#ifndef IR_CRANELIFT_H
#define IR_CRANELIFT_H

#include "driver.h"
#include "ir.h"

bool cranelift_module_write_ir(struct IrModule *ctx, struct driver *driver, const char *path);

bool cranelift_module_write_obj(struct IrModule *ctx, struct driver *driver, const char *path);

#endif
