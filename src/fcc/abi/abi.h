#ifndef ABI_H
#define ABI_H

#include "mirgen.h"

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

    u64 offset;
    struct MirType *coercion;
};

struct ArgInfo abi_init_direct(struct MirType *coercion, u64 offset);

struct ArgInfo abi_init_extend(struct HirType *type);

struct ArgInfo abi_init_indirect(bool byval);

struct ArgInfo abi_init_ignore(void);

struct ArgInfo abi_return_info(struct MirGenModule *ctx, struct HirType *type);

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

struct FunctionInfo *abi_function_info(struct MirGenModule *ctx, struct HirType *result, struct HirType *args[],
                                       size_t num_args, size_t num_required);

#endif
