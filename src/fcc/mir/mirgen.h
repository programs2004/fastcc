#ifndef MIRGEN_H
#define MIRGEN_H

#include "hir.h"
#include "mir.h"

#include "linux/hashtable.h"

struct MirGenModule {
    struct arena arena;
    struct MirModule *module;
    DECLARE_HASHTABLE(entries, 12);
};

struct MirGenBuilder {
    struct arena arena;
    struct MirBuilder builder;
    struct MirGenModule *module;

    struct MirBlock *epilog;
    struct MirValue *ret_place;
    struct HirValue *ret_value;
    struct FunctionInfo *abi;

    DECLARE_HASHTABLE(skips, 10);
    DECLARE_HASHTABLE(blocks, 10);
    DECLARE_HASHTABLE(results, 10);
};

void mirgen_module(struct MirModule *ctx, struct HirModule *module);

struct MirType *mirgen_type(struct MirGenModule *ctx, struct HirType *type);

struct MirType *mirgen_memory_type(struct MirGenModule *ctx, struct HirType *type);

struct MirGenValue {
    struct MirValue *real;
    struct MirValue *imag;
};

struct MirGenValue *mirgen_value_new(struct MirGenBuilder *ctx, struct MirValue *value);

struct MirValue *mirgen_scalar(struct MirGenBuilder *ctx, struct HirValue *value);

struct MirValue *mirgen_alloca(struct MirGenBuilder *ctx, struct HirType *type);

struct MirValue *mirgen_member_ptr(struct MirGenBuilder *ctx, struct MirType *type, struct MirValue *addr,
                                   size_t index);

struct MirValue *mirgen_get_member(struct MirGenBuilder *ctx, struct HirRecordType *record, struct MirValue *addr,
                                   size_t index);

struct MirGenValue *mirgen_load(struct MirGenBuilder *ctx, struct HirType *type, struct MirValue *addr);

struct MirInst *mirgen_store(struct MirGenBuilder *ctx, struct HirType *type, struct MirValue *addr,
                             struct MirGenValue *value);

void mirgen_memcpy(struct MirGenBuilder *ctx, struct MirValue *dst, u64 dst_alignment, struct MirValue *src,
                   u64 src_alignment, u64 size);

#endif
