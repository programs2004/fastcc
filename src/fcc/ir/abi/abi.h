#ifndef ABI_H
#define ABI_H

#include "hir.h"

struct HirAbiInfo {
    enum HirAbiKind {
        HIR_ABI_DIRECT,
        HIR_ABI_EXTEND,
        HIR_ABI_INDIRECT,
        HIR_ABI_IGNORE,
    } kind;

    size_t offset;
    struct HirType *coercion;

    bool SignExt;
    bool ZeroExt;
    bool IndirectByVal;
};

void abi_init_direct(struct HirAbiInfo *abi, struct HirType *coercion, size_t offset);

void abi_init_extend(struct HirAbiInfo *abi, struct HirType *type);

void abi_init_indirect(struct HirAbiInfo *abi, bool byval);

void abi_init_ignore(struct HirAbiInfo *abi);

void abi_classify_return(struct HirModule *ctx, struct HirType *type, struct HirAbiInfo *abi);

void abi_classify_argument(struct HirModule *ctx, struct HirType *type, struct HirAbiInfo *abi);

#endif
