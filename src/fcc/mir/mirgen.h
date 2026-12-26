#ifndef MIRGEN_H
#define MIRGEN_H

#include "hir.h"
#include "mir.h"

#include "linux/hashtable.h"

struct Mirgen {
    struct arena arena;
    struct HirModule *source;
    struct MirModule *module;
    struct MirBuilder builder;

    struct MirBlock *epilog;
    struct MirgenValue *result;
    struct FunctionInfo *abi;

    DECLARE_HASHTABLE(entries, 16);
    DECLARE_HASHTABLE(results, 16);
};

void mirgen_module(struct MirModule *ctx, struct HirModule *module);

struct MirType *mirgen_type(struct Mirgen *ctx, struct HirType *type);

struct MirgenValue {
    struct HirType *type;
    struct MirValue *real;
    struct MirValue *imag;
};

struct MirgenValue *mirgen_value_new(struct Mirgen *ctx, struct MirValue *value, struct HirType *type);

struct MirgenValue *mirgen_alloca(struct Mirgen *ctx, struct HirType *type);

struct MirgenValue *mirgen_bitcast(struct Mirgen *ctx, struct MirgenValue *value, struct HirType *type);

struct MirgenValue *mirgen_get_member(struct Mirgen *ctx, struct MirgenValue *addr, size_t index);

struct MirgenValue *mirgen_get_element(struct Mirgen *ctx, struct MirgenValue *addr, struct MirValue *index);

struct MirgenValue *mirgen_load(struct Mirgen *ctx, struct MirgenValue *addr);

struct MirInst *mirgen_store(struct Mirgen *ctx, struct MirgenValue *addr, struct MirgenValue *value);

void mirgen_memcpy(struct Mirgen *ctx, struct MirgenValue *dst, struct MirgenValue *src, u64 size);

#endif
