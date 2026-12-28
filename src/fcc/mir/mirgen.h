#ifndef MIRGEN_H
#define MIRGEN_H

#include "hir.h"
#include "mir.h"

#include "linux/hashtable.h"

struct Mirgen {
    struct arena arena;
    struct MirModule *module;
    struct MirBuilder builder;

    struct MirBlock *epilog;
    struct MirValue *ret_place;
    struct HirValue *ret_value;
    struct FunctionInfo *abi;

    DECLARE_HASHTABLE(skips, 14);
    DECLARE_HASHTABLE(entries, 16);
    DECLARE_HASHTABLE(results, 16);
};

void mirgen_module(struct MirModule *ctx, struct HirModule *module);

struct MirType *mirgen_type(struct Mirgen *ctx, struct HirType *type);

struct MirType *mirgen_memory_type(struct Mirgen *ctx, struct HirType *type);

struct MirgenValue {
    struct MirValue *real;
    struct MirValue *imag;
};

struct MirgenValue *mirgen_value_new(struct Mirgen *ctx, struct MirValue *value);

struct MirValue *mirgen_scalar(struct Mirgen *ctx, struct HirValue *value);

struct MirValue *mirgen_alloca(struct Mirgen *ctx, struct HirType *type);

struct MirValue *mirgen_member_ptr(struct Mirgen *ctx, struct MirType *type, struct MirValue *addr, size_t index);

struct MirValue *mirgen_get_member(struct Mirgen *ctx, struct HirRecordType *record, struct MirValue *addr,
                                   size_t index);

struct MirgenValue *mirgen_load(struct Mirgen *ctx, struct HirType *type, struct MirValue *addr);

struct MirInst *mirgen_store(struct Mirgen *ctx, struct HirType *type, struct MirValue *addr,
                             struct MirgenValue *value);

void mirgen_memcpy(struct Mirgen *ctx, struct MirValue *dst, u64 dst_alignment, struct MirValue *src, u64 src_alignment,
                   u64 size);

#endif
