#ifndef CODEGEN_TYPE_H
#define CODEGEN_TYPE_H

#include "codegen.h"

struct IrType *codegen_type(struct codegen *ctx, struct QualType *type);

struct IrType *codegen_memory_type(struct codegen *ctx, struct QualType *type);

struct IrArrayType *codegen_array_type(struct codegen *ctx, struct IncompleteArrayType *type);

struct IrStructType *codegen_union_type(struct codegen *ctx, struct RecordType *type, struct FieldDecl *field);

struct IrStructType *codegen_struct_type(struct codegen *ctx, struct RecordType *type);

#endif
