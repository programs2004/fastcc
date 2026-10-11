#ifndef ABI_H
#define ABI_H

#include "hir.h"

struct ArgInfo {
    enum ArgKind {
        Direct,
        Extend,
        Indirect,
        Ignore,
    } kind;

    bool SignExt;
    bool ZeroExt;
    bool IndirectByVal;

    size_t offset;
    struct HirType *coercion;
};

struct ArgInfo abi_init_direct(struct HirType *coercion, size_t offset);

struct ArgInfo abi_init_extend(struct HirType *type);

struct ArgInfo abi_init_indirect(bool byval);

struct ArgInfo abi_init_ignore(void);

struct ArgInfo abi_return_info(struct HirModule *ctx, struct HirType *type);

struct ArgEntry {
    struct ArgInfo info;
    struct HirType *type;
};

struct FunctionInfo {
    size_t num_args;
    size_t num_required;
    struct ArgEntry result;
    struct ArgEntry args[];
};

struct FunctionInfo *abi_function_info(struct HirModule *ctx, struct HirType *result, struct HirType *args[],
                                       size_t num_args, size_t num_required);

#endif
