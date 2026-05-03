#ifndef CODEGEN_TYPE_H
#define CODEGEN_TYPE_H

#include "codegen.h"

struct ir_type *codegen_type(struct codegen *ctx, struct QualType *type);

struct ir_type *codegen_memory_type(struct codegen *ctx, struct QualType *type);

struct ir_type *codegen_union_type(struct codegen *ctx, struct RecordType *union_ty, struct FieldDecl *field,
                                   const char *name);

#endif
