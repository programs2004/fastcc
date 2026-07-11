#ifndef CODEGEN_TYPE_H
#define CODEGEN_TYPE_H

#include "codegen.h"

struct MirType *codegen_type(struct codegen *ctx, struct QualType *type);

struct MirType *codegen_memory_type(struct codegen *ctx, struct QualType *type);

struct MirArrayType *codegen_array_type(struct codegen *ctx, struct IncompleteArrayType *type);

struct MirStructType *codegen_union_type(struct codegen *ctx, struct RecordType *type, struct FieldDecl *field);

struct MirStructType *codegen_struct_type(struct codegen *ctx, struct RecordType *type);

#endif
