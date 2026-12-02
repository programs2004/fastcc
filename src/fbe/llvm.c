#include "driver.h"
#include "mir.h"

#include <llvm-c/Analysis.h>
#include <llvm-c/BitWriter.h>
#include <llvm-c/Core.h>
#include <llvm-c/TargetMachine.h>
#include <llvm-c/Transforms/PassBuilder.h>

#include "linux/hashtable.h"
#include "linux/rbtree.h"

#include <string.h>

struct ptr_entry {
    void *key;
    void *value;
    struct rb_node node;
};

static int ptr_entry_cmp(const void *key, const struct rb_node *node)
{
    uintptr_t a = (uintptr_t)key;
    uintptr_t b = (uintptr_t)rb_entry(node, struct ptr_entry, node)->key;
    return a - b;
}

static bool ptr_entry_less(struct rb_node *node, const struct rb_node *parent)
{
    auto entry = rb_entry(node, struct ptr_entry, node);
    return ptr_entry_cmp(entry->key, parent) < 0;
}

static void *ptr_entry_lookup(struct rb_root *entries, const void *key)
{
    struct rb_node *node = rb_find(key, entries, ptr_entry_cmp);
    if (!node)
        return nullptr;

    auto entry = rb_entry(node, struct ptr_entry, node);
    return entry->value;
}

static void ptr_entry_put(struct arena *arena, struct rb_root *entries, void *key, void *value)
{
    struct ptr_entry *new = arena_bump(arena, sizeof *new);
    new->key = key;
    new->value = value;
    rb_add(&new->node, entries, ptr_entry_less);
}

struct LLVMModule {
    LLVMModuleRef module;
    LLVMContextRef context;
    LLVMTargetDataRef layout;
    LLVMTargetMachineRef machine;

    struct arena arena;
    DECLARE_HASHTABLE(types, 10);
    DECLARE_HASHTABLE(values, 16);
};

static LLVMTypeRef llvm_type(struct LLVMModule *ctx, struct MirType *type);

struct type_entry {
    LLVMTypeRef key;
    LLVMTypeRef value;
    struct hlist_node node;
};

struct value_entry {
    const void *key;
    LLVMValueRef value;
    struct hlist_node node;
};

static LLVMValueRef llvm_value_get(struct LLVMModule *ctx, const void *key)
{
    struct value_entry *entry;
    hash_for_each_possible (ctx->values, entry, node, (uintptr_t)key) {
        if (entry->key == key)
            return entry->value;
    }
    return nullptr;
}

static void llvm_value_put(struct LLVMModule *ctx, const void *key, LLVMValueRef value)
{
    struct value_entry *new = arena_bump(&ctx->arena, sizeof *new);
    new->key = key;
    new->value = value;
    hash_add(ctx->values, &new->node, (uintptr_t)key);
}

static LLVMCodeGenOptLevel llvm_codegen_level(enum opt_level level)
{
    switch (level) {
    case OPT_LEVEL_O0:
        return LLVMCodeGenLevelNone;

    case OPT_LEVEL_O1:
        return LLVMCodeGenLevelLess;

    case OPT_LEVEL_O2:
    case OPT_LEVEL_OS:
        return LLVMCodeGenLevelDefault;

    case OPT_LEVEL_O3:
    case OPT_LEVEL_O4:
        return LLVMCodeGenLevelAggressive;

    default:
        unreachable();
    }
}

static bool llvm_module_init(struct LLVMModule *ctx, struct driver *driver)
{
    hash_init(ctx->types);
    hash_init(ctx->values);
    arena_init(&ctx->arena);

    LLVMInitializeAllTargetInfos();
    LLVMInitializeAllTargets();
    LLVMInitializeAllTargetMCs();
    LLVMInitializeAllAsmPrinters();
    LLVMInitializeAllAsmParsers();

    ctx->context = LLVMContextCreate();
    ctx->module = LLVMModuleCreateWithNameInContext("module", ctx->context);

    const char *triple = driver->target.triple;
    LLVMSetTarget(ctx->module, triple);

    char *err = nullptr;
    LLVMTargetRef target = nullptr;

    if (LLVMGetTargetFromTriple(triple, &target, &err) != 0) {
        fprintf(stderr, "%s\n", err);
        LLVMDisposeMessage(err);
        return false;
    }

    LLVMCodeGenOptLevel codegen_level = llvm_codegen_level(driver->level);
    ctx->machine = LLVMCreateTargetMachine(target, triple, "", "", codegen_level, LLVMRelocPIC, LLVMCodeModelDefault);

    if (codegen_level == LLVMCodeGenLevelNone)
        LLVMSetTargetMachineGlobalISel(ctx->machine, false);

    ctx->layout = LLVMCreateTargetDataLayout(ctx->machine);

    char *layout = LLVMCopyStringRepOfTargetData(ctx->layout);
    LLVMSetDataLayout(ctx->module, layout);
    LLVMDisposeMessage(layout);

    return true;
}

static void llvm_module_dispose(struct LLVMModule *ctx)
{
    arena_dispose(&ctx->arena);
    LLVMDisposeModule(ctx->module);
    LLVMContextDispose(ctx->context);
    LLVMDisposeTargetData(ctx->layout);
    LLVMDisposeTargetMachine(ctx->machine);
}

struct LLVMBuilder {
    struct arena arena;
    struct rb_root blocks;
    struct LLVMModule *module;

    LLVMValueRef function;
    LLVMBuilderRef builder;
};

static LLVMValueRef llvm_value(struct LLVMModule *ctx, struct MirValue *value);

static LLVMBasicBlockRef llvm_block(struct LLVMBuilder *builder, struct MirBlock *block);

static void llvm_builder_init(struct LLVMBuilder *ctx, struct LLVMModule *module, struct MirFunction *function)
{
    ctx->blocks = RB_ROOT;
    arena_init(&ctx->arena);

    ctx->module = module;
    ctx->builder = LLVMCreateBuilderInContext(module->context);
    ctx->function = llvm_value_get(module, function);

    size_t index = 0;
    struct MirParamValue *it;
    list_for_each_entry (it, &function->params, node) {
        LLVMValueRef value = LLVMGetParam(ctx->function, index++);
        llvm_value_put(module, it, value);
    }
}

static void llvm_builder_append(struct LLVMBuilder *ctx, struct MirBlock *block)
{
    LLVMBasicBlockRef llvm = llvm_block(ctx, block);
    LLVMAppendExistingBasicBlock(ctx->function, llvm);
    LLVMPositionBuilderAtEnd(ctx->builder, llvm);
}

static void llvm_builder_dispose(struct LLVMBuilder *ctx)
{
    arena_dispose(&ctx->arena);
    LLVMDisposeBuilder(ctx->builder);
}

static LLVMLinkage llvm_linkage(enum MirLinkageKind linkage)
{
    switch (linkage) {
    case MIR_LINKAGE_LOCAL:
        return LLVMInternalLinkage;

    case MIR_LINKAGE_IMPORT:
    case MIR_LINKAGE_EXPORT:
        return LLVMExternalLinkage;

    default:
        unreachable();
    }
}

static LLVMTypeRef llvm_struct_type(struct LLVMModule *ctx, struct MirStructType *type)
{
    size_t num_fields = type->count;
    LLVMTypeRef *fields = arena_bump(&ctx->arena, num_fields * sizeof(LLVMTypeRef));
    for (size_t i = 0; i < num_fields; i++) {
        fields[i] = llvm_type(ctx, type->fields[i]);
    }

    LLVMTypeRef key = LLVMStructTypeInContext(ctx->context, fields, num_fields, type->packed);

    struct type_entry *it;
    hash_for_each_possible (ctx->types, it, node, (uintptr_t)key) {
        if (it->key == key)
            return it->value;
    }

    static size_t counter;
    const char *name = fcc_aprintf(&ctx->arena, "struct.%zu", counter++);

    LLVMTypeRef new = LLVMStructCreateNamed(ctx->context, name);
    LLVMStructSetBody(new, fields, num_fields, type->packed);

    struct type_entry *entry = arena_bump(&ctx->arena, sizeof *entry);
    entry->key = key;
    entry->value = new;

    hash_add(ctx->types, &entry->node, (uintptr_t)key);
    return new;
}

static LLVMTypeRef llvm_function_type(struct LLVMModule *ctx, struct MirFunctionType *type)
{
    LLVMTypeRef *params = arena_bump(&ctx->arena, type->count * sizeof(LLVMTypeRef));
    for (size_t i = 0; i < type->count; i++) {
        struct MirAbiType param = type->params[i];
        if (param.kind == MIR_ABI_SRET || param.kind == MIR_ABI_BYVAL)
            params[i] = LLVMPointerTypeInContext(ctx->context, 0);
        else
            params[i] = llvm_type(ctx, param.type);
    }

    LLVMTypeRef result = llvm_type(ctx, type->result.type);
    return LLVMFunctionType(result, params, type->count, type->variadic);
}

static LLVMTypeRef llvm_type(struct LLVMModule *ctx, struct MirType *type)
{
    if (!type)
        return LLVMVoidTypeInContext(ctx->context);

    switch (type->kind) {
    case MIR_TYPE_INTEGER: {
        auto derived = container_of(type, struct MirIntegerType, type);
        return LLVMIntTypeInContext(ctx->context, derived->size);
    }

    case MIR_TYPE_F16:
        return LLVMHalfTypeInContext(ctx->context);

    case MIR_TYPE_F32:
        return LLVMFloatTypeInContext(ctx->context);

    case MIR_TYPE_F64:
        return LLVMDoubleTypeInContext(ctx->context);

    case MIR_TYPE_F80:
        return LLVMX86FP80TypeInContext(ctx->context);

    case MIR_TYPE_F128:
        return LLVMFP128TypeInContext(ctx->context);

    case MIR_TYPE_PTR:
    case MIR_TYPE_FUNCTION:
        return LLVMPointerTypeInContext(ctx->context, 0);

    case MIR_TYPE_ARRAY: {
        auto derived = container_of(type, struct MirArrayType, type);
        return LLVMArrayType2(llvm_type(ctx, derived->elem), derived->count);
    }

    case MIR_TYPE_STRUCT: {
        auto derived = container_of(type, struct MirStructType, type);
        return llvm_struct_type(ctx, derived);
    }

    case MIR_TYPE_VECTOR: {
        auto derived = container_of(type, struct MirVectorType, type);
        return LLVMVectorType(llvm_type(ctx, derived->elem), derived->count);
    }

    default:
        unreachable();
    }
}

static LLVMValueRef llvm_mpi(LLVMTypeRef type, struct mpi value)
{
    u64 words[2] = {
        value.lo,
        value.hi,
    };

    unsigned num_words = LLVMGetIntTypeWidth(type) <= 64 ? 1 : 2;
    return LLVMConstIntOfArbitraryPrecision(type, num_words, words);
}

static LLVMValueRef llvm_value(struct LLVMModule *ctx, struct MirValue *value)
{
    switch (value->kind) {
    case MIR_VALUE_POISON:
        return LLVMGetPoison(llvm_type(ctx, value->type));

    case MIR_VALUE_UNDEF:
        return LLVMGetUndef(llvm_type(ctx, value->type));

    case MIR_VALUE_GLOBAL: {
        auto derived = container_of(value, struct MirGlobalValue, value);
        LLVMValueRef global = llvm_value_get(ctx, derived->global);
        if (derived->offset == 0)
            return global;

        LLVMValueRef indices = LLVMConstInt(LLVMInt64TypeInContext(ctx->context), derived->offset, true);
        return LLVMConstGEP2(LLVMInt8TypeInContext(ctx->context), global, &indices, 1);
    }

    case MIR_VALUE_FUNCTION: {
        auto derived = container_of(value, struct MirFunctionValue, value);
        return llvm_value_get(ctx, derived->function);
    }

    case MIR_VALUE_INTEGER: {
        auto derived = container_of(value, struct MirIntegerValue, value);
        LLVMTypeRef type = llvm_type(ctx, derived->type);

        if (mir_type_is_pointer(derived->type)) {
            LLVMTypeRef ty_i64 = LLVMInt64TypeInContext(ctx->context);
            LLVMValueRef integer = llvm_mpi(ty_i64, derived->number);
            return LLVMConstIntToPtr(integer, type);
        }

        return llvm_mpi(type, derived->number);
    }

    case MIR_VALUE_FLOAT: {
        auto derived = container_of(value, struct MirFloatValue, value);
        struct mpi bits = mpf_to_mpi(derived->number);
        LLVMTypeRef floating = llvm_type(ctx, derived->type);
        LLVMTypeRef integral = LLVMIntTypeInContext(ctx->context, bits.size);
        return LLVMConstBitCast(llvm_mpi(integral, bits), floating);
    }

    case MIR_VALUE_ARRAY: {
        auto derived = container_of(value, struct MirArrayValue, value);

        size_t num_elems = container_of(derived->type, struct MirArrayType, type)->count;
        LLVMValueRef *elems = arena_bump(&ctx->arena, num_elems * sizeof(LLVMValueRef));
        for (size_t i = 0; i < num_elems; i++) {
            elems[i] = llvm_value(ctx, derived->elems[i]);
        }

        LLVMTypeRef type = llvm_type(ctx, container_of(derived->type, struct MirArrayType, type)->elem);
        return LLVMConstArray(type, elems, num_elems);
    }

    case MIR_VALUE_STRUCT: {
        auto derived = container_of(value, struct MirStructValue, value);

        size_t count = container_of(derived->type, struct MirStructType, type)->count;
        LLVMValueRef *fields = arena_bump(&ctx->arena, count * sizeof(LLVMValueRef));

        for (size_t i = 0; i < count; i++)
            fields[i] = llvm_value(ctx, derived->fields[i]);

        LLVMTypeRef type = llvm_type(ctx, derived->type);
        return LLVMConstNamedStruct(type, fields, count);
    }

    case MIR_VALUE_VECTOR: {
        auto derived = container_of(value, struct MirVectorValue, value);

        size_t count = container_of(derived->type, struct MirVectorType, type)->count;
        LLVMValueRef *elems = arena_bump(&ctx->arena, count * sizeof(LLVMValueRef));

        for (size_t i = 0; i < count; i++)
            elems[i] = llvm_value(ctx, derived->elems[i]);

        return LLVMConstVector(elems, count);
    }

    case MIR_VALUE_INST: {
        auto derived = container_of(value, struct MirInstValue, value);
        return llvm_value_get(ctx, derived->inst);
    }

    case MIR_VALUE_PARAM: {
        auto derived = container_of(value, struct MirParamValue, value);
        return llvm_value_get(ctx, derived);
    }
    }
}

static LLVMValueRef llvm_build_intrinsic(struct LLVMBuilder *ctx, const char *name, LLVMTypeRef types[],
                                         size_t num_types, LLVMValueRef args[], size_t num_args)
{
    struct LLVMModule *module = ctx->module;
    unsigned id = LLVMLookupIntrinsicID(name, strlen(name));

    LLVMTypeRef type = LLVMIntrinsicGetType(module->context, id, types, num_types);
    LLVMValueRef func = LLVMGetIntrinsicDeclaration(module->module, id, types, num_types);
    return LLVMBuildCall2(ctx->builder, type, func, args, num_args, "");
}

static LLVMValueRef llvm_build_alloca(struct LLVMBuilder *ctx, struct MirType *type, u64 align)
{
    LLVMValueRef value = LLVMBuildAlloca(ctx->builder, llvm_type(ctx->module, type), "");
    LLVMSetAlignment(value, align);
    return value;
}

static LLVMValueRef llvm_emit_alloca_dynamic(struct LLVMBuilder *ctx, struct AllocaDynamicInst *inst)
{
    LLVMValueRef count = llvm_value(ctx->module, inst->count);
    LLVMValueRef value = LLVMBuildArrayAlloca(ctx->builder, llvm_type(ctx->module, inst->type), count, "");
    LLVMSetAlignment(value, inst->alignment);
    return value;
}

static LLVMAttributeRef llvm_enum_attr(LLVMContextRef ctx, const char *name, uint64_t value)
{
    unsigned kind = LLVMGetEnumAttributeKindForName(name, strlen(name));
    return LLVMCreateEnumAttribute(ctx, kind, value);
}

static LLVMAttributeRef llvm_type_attr(LLVMContextRef ctx, const char *name, LLVMTypeRef type)
{
    unsigned kind = LLVMGetEnumAttributeKindForName(name, strlen(name));
    return LLVMCreateTypeAttribute(ctx, kind, type);
}

static void llvm_abi_attr(struct LLVMModule *ctx, LLVMValueRef value, unsigned index, struct MirAbiType abi)
{
    bool is_function = LLVMGetValueKind(value) == LLVMFunctionValueKind;
    auto set_attr = is_function ? LLVMAddAttributeAtIndex : LLVMAddCallSiteAttribute;

    switch (abi.kind) {
    case MIR_ABI_NONE:
        return;
    case MIR_ABI_SEXT:
        set_attr(value, index, llvm_enum_attr(ctx->context, "signext", 0));
        return;
    case MIR_ABI_UEXT:
        set_attr(value, index, llvm_enum_attr(ctx->context, "zeroext", 0));
        return;
    case MIR_ABI_SRET:
        set_attr(value, index, llvm_enum_attr(ctx->context, "dead_on_unwind", 0));
        if (is_function) {
            set_attr(value, index, llvm_enum_attr(ctx->context, "noalias", 0));
        }
        set_attr(value, index, llvm_enum_attr(ctx->context, "writable", 0));
        set_attr(value, index, llvm_type_attr(ctx->context, "sret", llvm_type(ctx, abi.type)));
        break;
    case MIR_ABI_BYVAL:
        set_attr(value, index, llvm_type_attr(ctx->context, "byval", llvm_type(ctx, abi.type)));
        break;
    }

    set_attr(value, index, llvm_enum_attr(ctx->context, "align", mir_type_alignof(abi.type)));
}

static void llvm_function_attrs(struct LLVMModule *ctx, LLVMValueRef value, struct MirFunctionType *type)
{
    llvm_abi_attr(ctx, value, LLVMAttributeReturnIndex, type->result);
    for (size_t i = 0; i < type->count; i++) {
        llvm_abi_attr(ctx, value, i + 1, type->params[i]);
    }
}

static LLVMValueRef llvm_emit_br(struct LLVMBuilder *ctx, struct BrInst *inst)
{
    return LLVMBuildBr(ctx->builder, llvm_block(ctx, inst->block));
}

static LLVMValueRef llvm_emit_brif(struct LLVMBuilder *ctx, struct BrIfInst *inst)
{
    LLVMValueRef cond = llvm_value(ctx->module, inst->cond);
    LLVMBasicBlockRef then_block = llvm_block(ctx, inst->then_block);
    LLVMBasicBlockRef else_block = llvm_block(ctx, inst->else_block);
    return LLVMBuildCondBr(ctx->builder, cond, then_block, else_block);
}

static LLVMValueRef llvm_emit_switch(struct LLVMBuilder *ctx, struct SwitchInst *inst)
{
    LLVMValueRef cond = llvm_value(ctx->module, inst->cond);
    LLVMTypeRef type = llvm_type(ctx->module, inst->cond->type);

    size_t num_cases = list_count_nodes(&inst->cases);
    LLVMValueRef value = LLVMBuildSwitch(ctx->builder, cond, llvm_block(ctx, inst->else_block), num_cases);

    struct SwitchCase *it;
    list_for_each_entry (it, &inst->cases, node) {
        LLVMAddCase(value, llvm_mpi(type, it->value), llvm_block(ctx, it->block));
    }

    return value;
}

static LLVMValueRef llvm_emit_phi(struct LLVMBuilder *ctx, struct PhiInst *inst)
{
    return LLVMBuildPhi(ctx->builder, llvm_type(ctx->module, inst->type), "");
}

static LLVMAtomicOrdering llvm_atomic_ordering(enum MirAtomicOrdering ordering)
{
    switch (ordering) {
    case MIR_ATOMIC_NONE:
        return LLVMAtomicOrderingNotAtomic;
    case MIR_ATOMIC_RELAXED:
        return LLVMAtomicOrderingMonotonic;
    case MIR_ATOMIC_ACQUIRE:
        return LLVMAtomicOrderingAcquire;
    case MIR_ATOMIC_RELEASE:
        return LLVMAtomicOrderingRelease;
    case MIR_ATOMIC_ACQ_REL:
        return LLVMAtomicOrderingAcquireRelease;
    case MIR_ATOMIC_SEQ_CST:
        return LLVMAtomicOrderingSequentiallyConsistent;
    default:
        unreachable();
    }
}

static LLVMValueRef llvm_emit_store(struct LLVMBuilder *ctx, struct StoreInst *inst)
{
    LLVMValueRef src = llvm_value(ctx->module, inst->src);
    LLVMValueRef dst = llvm_value(ctx->module, inst->dst);
    LLVMValueRef value = LLVMBuildStore(ctx->builder, src, dst);
    LLVMSetOrdering(value, llvm_atomic_ordering(inst->ordering));
    LLVMSetAlignment(value, inst->alignment);
    return value;
}

static LLVMValueRef llvm_emit_atomic_rmw(struct LLVMBuilder *ctx, struct AtomicRMWInst *inst, LLVMAtomicRMWBinOp op)
{
    LLVMValueRef addr = llvm_value(ctx->module, inst->addr);
    LLVMValueRef value = llvm_value(ctx->module, inst->value);
    LLVMAtomicOrdering ordering = llvm_atomic_ordering(inst->ordering);
    LLVMValueRef result = LLVMBuildAtomicRMW(ctx->builder, op, addr, value, ordering, false);
    LLVMSetAlignment(result, inst->alignment);
    return result;
}

static LLVMValueRef llvm_emit_cmpxchg(struct LLVMBuilder *ctx, struct CmpXchgInst *inst)
{
    LLVMValueRef addr = llvm_value(ctx->module, inst->addr);
    LLVMValueRef desired = llvm_value(ctx->module, inst->desired);
    LLVMValueRef expected = llvm_value(ctx->module, inst->expected);
    LLVMAtomicOrdering failure = llvm_atomic_ordering(inst->failure);
    LLVMAtomicOrdering success = llvm_atomic_ordering(inst->ordering);
    LLVMValueRef result = LLVMBuildAtomicCmpXchg(ctx->builder, addr, expected, desired, success, failure, false);
    LLVMSetAlignment(result, inst->alignment);
    return result;
}

static LLVMValueRef llvm_emit_cmpxchg_weak(struct LLVMBuilder *ctx, struct CmpXchgInst *inst)
{
    LLVMValueRef result = llvm_emit_cmpxchg(ctx, inst);
    LLVMSetWeak(result, true);
    return result;
}

static LLVMValueRef llvm_emit_memcpy(struct LLVMBuilder *ctx, struct MemCpyInst *inst)
{
    LLVMValueRef dst = llvm_value(ctx->module, inst->dst);
    LLVMValueRef src = llvm_value(ctx->module, inst->src);
    LLVMValueRef len = llvm_value(ctx->module, inst->len);
    return LLVMBuildMemCpy(ctx->builder, dst, inst->dst_alignment, src, inst->src_alignment, len);
}

static LLVMValueRef llvm_emit_memcpy_inline(struct LLVMBuilder *ctx, struct MemCpyInst *inst)
{
    LLVMContextRef context = ctx->module->context;
    LLVMTypeRef type_i1 = LLVMInt1TypeInContext(context);

    LLVMValueRef dst = llvm_value(ctx->module, inst->dst);
    LLVMValueRef src = llvm_value(ctx->module, inst->src);
    LLVMValueRef len = llvm_value(ctx->module, inst->len);
    LLVMValueRef is_volatile = LLVMConstInt(type_i1, 0, false);

    LLVMTypeRef types[] = {LLVMTypeOf(dst), LLVMTypeOf(src), LLVMTypeOf(len)};
    LLVMValueRef args[] = {dst, src, len, is_volatile};

    LLVMValueRef call = llvm_build_intrinsic(ctx, "llvm.memcpy.inline", types, 3, args, 4);
    LLVMAddCallSiteAttribute(call, 1, llvm_enum_attr(context, "align", inst->dst_alignment));
    LLVMAddCallSiteAttribute(call, 2, llvm_enum_attr(context, "align", inst->src_alignment));

    return call;
}

static LLVMValueRef llvm_emit_memmove(struct LLVMBuilder *ctx, struct MemCpyInst *inst)
{
    LLVMValueRef dst = llvm_value(ctx->module, inst->dst);
    LLVMValueRef src = llvm_value(ctx->module, inst->src);
    LLVMValueRef len = llvm_value(ctx->module, inst->len);
    return LLVMBuildMemMove(ctx->builder, dst, inst->dst_alignment, src, inst->src_alignment, len);
}

static LLVMValueRef llvm_emit_memset(struct LLVMBuilder *ctx, struct MemSetInst *inst)
{
    LLVMValueRef dst = llvm_value(ctx->module, inst->dst);
    LLVMValueRef val = llvm_value(ctx->module, inst->val);
    LLVMValueRef len = llvm_value(ctx->module, inst->len);
    return LLVMBuildMemSet(ctx->builder, dst, val, len, inst->alignment);
}

static LLVMValueRef llvm_emit_memset_inline(struct LLVMBuilder *ctx, struct MemSetInst *inst)
{
    LLVMContextRef context = ctx->module->context;
    LLVMTypeRef type_i1 = LLVMInt1TypeInContext(context);

    LLVMValueRef dst = llvm_value(ctx->module, inst->dst);
    LLVMValueRef val = llvm_value(ctx->module, inst->val);
    LLVMValueRef len = llvm_value(ctx->module, inst->len);
    LLVMValueRef is_volatile = LLVMConstInt(type_i1, 0, false);

    LLVMTypeRef types[] = {LLVMTypeOf(dst), LLVMTypeOf(len)};
    LLVMValueRef args[] = {dst, val, len, is_volatile};

    LLVMValueRef call = llvm_build_intrinsic(ctx, "llvm.memset.inline", types, 2, args, 4);
    LLVMAddCallSiteAttribute(call, 1, llvm_enum_attr(context, "align", inst->alignment));

    return call;
}

static LLVMValueRef llvm_emit_assume(struct LLVMBuilder *ctx, struct AssumeInst *inst)
{
    LLVMValueRef condition = llvm_value(ctx->module, inst->cond);
    return llvm_build_intrinsic(ctx, "llvm.assume", nullptr, 0, &condition, 1);
}

static LLVMValueRef llvm_emit_assume_aligned(struct LLVMBuilder *ctx, struct AssumeAlignedInst *inst)
{
    LLVMContextRef context = ctx->module->context;
    LLVMTypeRef type_i1 = LLVMInt1TypeInContext(context);
    LLVMTypeRef type_i64 = LLVMInt64TypeInContext(context);

    LLVMValueRef args[3] = {
        llvm_value(ctx->module, inst->addr),
        LLVMConstInt(type_i64, mpi_to_u64(inst->alignment), false),
    };

    unsigned num_args = 2;
    if (inst->offset) {
        args[num_args++] = llvm_value(ctx->module, inst->offset);
    }

    unsigned id = LLVMLookupIntrinsicID("llvm.assume", strlen("llvm.assume"));
    LLVMTypeRef type = LLVMIntrinsicGetType(context, id, nullptr, 0);
    LLVMValueRef function = LLVMGetIntrinsicDeclaration(ctx->module->module, id, nullptr, 0);

    LLVMValueRef condition = LLVMConstInt(type_i1, 1, false);
    LLVMOperandBundleRef bundle = LLVMCreateOperandBundle("align", strlen("align"), args, num_args);

    LLVMValueRef result = LLVMBuildCallWithOperandBundles(ctx->builder, type, function, &condition, 1, &bundle, 1, "");
    LLVMDisposeOperandBundle(bundle);

    return result;
}

static LLVMValueRef llvm_emit_assume_separate_storage(struct LLVMBuilder *ctx, struct AssumeSeparateStorageInst *inst)
{
    LLVMContextRef context = ctx->module->context;
    LLVMTypeRef type_i1 = LLVMInt1TypeInContext(context);

    LLVMValueRef args[2] = {
        llvm_value(ctx->module, inst->addr1),
        llvm_value(ctx->module, inst->addr2),
    };

    unsigned id = LLVMLookupIntrinsicID("llvm.assume", strlen("llvm.assume"));
    LLVMTypeRef type = LLVMIntrinsicGetType(context, id, nullptr, 0);
    LLVMValueRef function = LLVMGetIntrinsicDeclaration(ctx->module->module, id, nullptr, 0);

    LLVMValueRef condition = LLVMConstInt(type_i1, 1, false);
    LLVMOperandBundleRef bundle = LLVMCreateOperandBundle("separate_storage", strlen("separate_storage"), args, 2);

    LLVMValueRef result = LLVMBuildCallWithOperandBundles(ctx->builder, type, function, &condition, 1, &bundle, 1, "");
    LLVMDisposeOperandBundle(bundle);

    return result;
}

static LLVMValueRef llvm_emit_fence(struct LLVMBuilder *ctx, struct MirInst *inst)
{
    return LLVMBuildFence(ctx->builder, llvm_atomic_ordering(inst->ordering), false, "");
}

static LLVMValueRef llvm_emit_fence_singlethread(struct LLVMBuilder *ctx, struct MirInst *inst)
{
    return LLVMBuildFence(ctx->builder, llvm_atomic_ordering(inst->ordering), true, "");
}

static LLVMValueRef llvm_emit_return(struct LLVMBuilder *ctx, struct ReturnInst *inst)
{
    if (inst->value)
        return LLVMBuildRet(ctx->builder, llvm_value(ctx->module, inst->value));

    return LLVMBuildRetVoid(ctx->builder);
}

static LLVMValueRef llvm_emit_va(struct LLVMBuilder *ctx, struct VAInst *inst)
{
    const char *name = (inst->kind == MIR_INST_VA_START) ? "llvm.va_start" : "llvm.va_end";
    LLVMValueRef arg = llvm_value(ctx->module, inst->addr);
    LLVMTypeRef ty_ptr = LLVMPointerTypeInContext(ctx->module->context, 0);
    return llvm_build_intrinsic(ctx, name, &ty_ptr, 1, &arg, 1);
}

static LLVMValueRef llvm_emit_va_copy(struct LLVMBuilder *ctx, struct VACopyInst *inst)
{
    LLVMValueRef args[2] = {
        llvm_value(ctx->module, inst->dst),
        llvm_value(ctx->module, inst->src),
    };

    LLVMTypeRef ty_ptr = LLVMPointerTypeInContext(ctx->module->context, 0);
    return llvm_build_intrinsic(ctx, "llvm.va_copy", &ty_ptr, 1, args, 2);
}

static LLVMValueRef llvm_emit_va_arg(struct LLVMBuilder *ctx, struct VAArgInst *inst)
{
    LLVMTypeRef type = llvm_type(ctx->module, inst->type);
    LLVMValueRef value = llvm_value(ctx->module, inst->addr);
    return LLVMBuildVAArg(ctx->builder, value, type, "");
}

static LLVMValueRef llvm_emit_load(struct LLVMBuilder *ctx, struct LoadInst *inst)
{
    LLVMTypeRef type = llvm_type(ctx->module, inst->type);
    LLVMValueRef addr = llvm_value(ctx->module, inst->addr);
    LLVMValueRef value = LLVMBuildLoad2(ctx->builder, type, addr, "");
    LLVMSetOrdering(value, llvm_atomic_ordering(inst->ordering));
    LLVMSetAlignment(value, inst->alignment);
    return value;
}

static LLVMGEPNoWrapFlags llvm_gep_flags(enum MirInstKind kind)
{
    switch (kind) {
    case MIR_INST_GETELEMENTPTR_NUW:
        return LLVMGEPFlagInBounds | LLVMGEPFlagNUW;
    case MIR_INST_GETELEMENTPTR:
        return LLVMGEPFlagInBounds;
    default:
        unreachable();
    }
}

static LLVMValueRef llvm_build_getelementptr(struct LLVMBuilder *ctx, struct MirType *type, struct MirValue *ptr,
                                             LLVMValueRef indices[], unsigned num_indices, LLVMGEPNoWrapFlags flags)
{
    LLVMTypeRef llvm_ty = llvm_type(ctx->module, type);
    LLVMValueRef addr = llvm_value(ctx->module, ptr);
    return LLVMBuildGEPWithNoWrapFlags(ctx->builder, llvm_ty, addr, indices, num_indices, "", flags);
}

static LLVMValueRef llvm_emit_getelementptr(struct LLVMBuilder *ctx, struct GetElementPtrInst *inst)
{
    LLVMValueRef *indices = arena_bump(&ctx->arena, inst->count * sizeof(LLVMValueRef));
    for (size_t i = 0; i < inst->count; i++) {
        indices[i] = llvm_value(ctx->module, inst->indices[i]);
    }

    return llvm_build_getelementptr(ctx, inst->type, inst->addr, indices, inst->count, llvm_gep_flags(inst->kind));
}

static LLVMValueRef llvm_emit_extract_element(struct LLVMBuilder *ctx, struct ExtractElementInst *inst)
{
    LLVMValueRef vector = llvm_value(ctx->module, inst->vector);
    LLVMValueRef index = llvm_value(ctx->module, inst->index);
    return LLVMBuildExtractElement(ctx->builder, vector, index, "");
}

static LLVMValueRef llvm_emit_insert_element(struct LLVMBuilder *ctx, struct InsertElementInst *inst)
{
    LLVMValueRef vector = llvm_value(ctx->module, inst->vector);
    LLVMValueRef value = llvm_value(ctx->module, inst->value);
    LLVMValueRef index = llvm_value(ctx->module, inst->index);
    return LLVMBuildInsertElement(ctx->builder, vector, value, index, "");
}

static LLVMValueRef llvm_emit_shuffle_vector(struct LLVMBuilder *ctx, struct ShuffleVectorInst *inst)
{
    LLVMTypeRef ty_i32 = LLVMInt32TypeInContext(ctx->module->context);
    LLVMValueRef *mask = arena_bump(&ctx->arena, inst->count * sizeof(LLVMValueRef));

    for (u32 i = 0; i < inst->count; i++) {
        if (inst->mask[i] < 0)
            mask[i] = LLVMGetPoison(ty_i32);
        else
            mask[i] = LLVMConstInt(ty_i32, inst->mask[i], false);
    }

    LLVMValueRef lhs = llvm_value(ctx->module, inst->lhs);
    LLVMValueRef rhs = llvm_value(ctx->module, inst->rhs);
    LLVMValueRef value = LLVMConstVector(mask, inst->count);
    return LLVMBuildShuffleVector(ctx->builder, lhs, rhs, value, "");
}

static LLVMValueRef llvm_emit_extract_member(struct LLVMBuilder *ctx, struct ExtractMemberInst *inst)
{
    return LLVMBuildExtractValue(ctx->builder, llvm_value(ctx->module, inst->record), inst->index, "");
}

static LLVMValueRef llvm_emit_insert_member(struct LLVMBuilder *ctx, struct InsertMemberInst *inst)
{
    LLVMValueRef record = llvm_value(ctx->module, inst->record);
    LLVMValueRef value = llvm_value(ctx->module, inst->value);
    return LLVMBuildInsertValue(ctx->builder, record, value, inst->index, "");
}

static LLVMValueRef llvm_emit_unary(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    LLVMValueRef value = llvm_value(ctx->module, inst->value);
    switch (inst->kind) {
    case MIR_INST_BNOT:
        return LLVMBuildNot(ctx->builder, value, "");
    case MIR_INST_FNEG:
        return LLVMBuildFNeg(ctx->builder, value, "");
    case MIR_INST_INEG:
        return LLVMBuildNeg(ctx->builder, value, "");
    case MIR_INST_INEG_NSW:
        return LLVMBuildNSWNeg(ctx->builder, value, "");
    default:
        unreachable();
    }
}

static LLVMValueRef llvm_emit_abs(struct LLVMBuilder *ctx, struct IAbsInst *inst)
{
    LLVMValueRef value = llvm_value(ctx->module, inst->value);
    LLVMTypeRef type = LLVMTypeOf(value);
    LLVMValueRef poison = LLVMConstInt(LLVMInt1TypeInContext(ctx->module->context), inst->poison, false);
    LLVMValueRef args[2] = {value, poison};
    return llvm_build_intrinsic(ctx, "llvm.abs", &type, 1, args, 2);
}

static LLVMValueRef llvm_emit_fabs(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    LLVMValueRef value = llvm_value(ctx->module, inst->value);
    LLVMTypeRef type = LLVMTypeOf(value);
    return llvm_build_intrinsic(ctx, "llvm.fabs", &type, 1, &value, 1);
}

static LLVMValueRef llvm_emit_ceil(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    LLVMValueRef value = llvm_value(ctx->module, inst->value);
    LLVMTypeRef type = LLVMTypeOf(value);
    return llvm_build_intrinsic(ctx, "llvm.ceil", &type, 1, &value, 1);
}

static LLVMValueRef llvm_emit_floor(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    LLVMValueRef value = llvm_value(ctx->module, inst->value);
    LLVMTypeRef type = LLVMTypeOf(value);
    return llvm_build_intrinsic(ctx, "llvm.floor", &type, 1, &value, 1);
}

static LLVMValueRef llvm_emit_sin(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    LLVMValueRef value = llvm_value(ctx->module, inst->value);
    LLVMTypeRef type = LLVMTypeOf(value);
    return llvm_build_intrinsic(ctx, "llvm.sin", &type, 1, &value, 1);
}

static LLVMValueRef llvm_emit_sincos(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    LLVMValueRef value = llvm_value(ctx->module, inst->value);
    LLVMTypeRef type = LLVMTypeOf(value);
    return llvm_build_intrinsic(ctx, "llvm.sincos", &type, 1, &value, 1);
}

static LLVMValueRef llvm_emit_sincospi(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    LLVMValueRef value = llvm_value(ctx->module, inst->value);
    LLVMTypeRef type = LLVMTypeOf(value);
    return llvm_build_intrinsic(ctx, "llvm.sincospi", &type, 1, &value, 1);
}

static LLVMValueRef llvm_emit_fmath(struct LLVMBuilder *ctx, struct UnaryInst *inst, const char *name)
{
    LLVMValueRef value = llvm_value(ctx->module, inst->value);
    LLVMTypeRef type = LLVMTypeOf(value);
    return llvm_build_intrinsic(ctx, name, &type, 1, &value, 1);
}

static LLVMValueRef llvm_emit_acos(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    return llvm_emit_fmath(ctx, inst, "llvm.acos");
}

static LLVMValueRef llvm_emit_asin(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    return llvm_emit_fmath(ctx, inst, "llvm.asin");
}

static LLVMValueRef llvm_emit_atan(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    return llvm_emit_fmath(ctx, inst, "llvm.atan");
}

static LLVMValueRef llvm_emit_cos(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    return llvm_emit_fmath(ctx, inst, "llvm.cos");
}

static LLVMValueRef llvm_emit_cosh(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    return llvm_emit_fmath(ctx, inst, "llvm.cosh");
}

static LLVMValueRef llvm_emit_sinh(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    return llvm_emit_fmath(ctx, inst, "llvm.sinh");
}

static LLVMValueRef llvm_emit_tan(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    return llvm_emit_fmath(ctx, inst, "llvm.tan");
}

static LLVMValueRef llvm_emit_tanh(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    return llvm_emit_fmath(ctx, inst, "llvm.tanh");
}

static LLVMValueRef llvm_emit_exp(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    return llvm_emit_fmath(ctx, inst, "llvm.exp");
}

static LLVMValueRef llvm_emit_exp2(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    return llvm_emit_fmath(ctx, inst, "llvm.exp2");
}

static LLVMValueRef llvm_emit_exp10(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    return llvm_emit_fmath(ctx, inst, "llvm.exp10");
}

static LLVMValueRef llvm_emit_log(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    return llvm_emit_fmath(ctx, inst, "llvm.log");
}

static LLVMValueRef llvm_emit_log2(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    return llvm_emit_fmath(ctx, inst, "llvm.log2");
}

static LLVMValueRef llvm_emit_log10(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    return llvm_emit_fmath(ctx, inst, "llvm.log10");
}

static LLVMValueRef llvm_emit_sqrt(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    return llvm_emit_fmath(ctx, inst, "llvm.sqrt");
}

static LLVMValueRef llvm_emit_trunc(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    return llvm_emit_fmath(ctx, inst, "llvm.trunc");
}

static LLVMValueRef llvm_emit_round(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    return llvm_emit_fmath(ctx, inst, "llvm.round");
}

static LLVMValueRef llvm_emit_roundeven(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    return llvm_emit_fmath(ctx, inst, "llvm.roundeven");
}

static LLVMValueRef llvm_emit_rint(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    return llvm_emit_fmath(ctx, inst, "llvm.rint");
}

static LLVMValueRef llvm_emit_nearbyint(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    return llvm_emit_fmath(ctx, inst, "llvm.nearbyint");
}

static LLVMValueRef llvm_emit_canonicalize(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    return llvm_emit_fmath(ctx, inst, "llvm.canonicalize");
}

static LLVMValueRef llvm_emit_modf(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    return llvm_emit_fmath(ctx, inst, "llvm.modf");
}

static LLVMValueRef llvm_emit_frexp(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    LLVMValueRef value = llvm_value(ctx->module, inst->value);
    LLVMTypeRef types[2] = {LLVMTypeOf(value), LLVMInt32TypeInContext(ctx->module->context)};
    return llvm_build_intrinsic(ctx, "llvm.frexp", types, 2, &value, 1);
}

static LLVMValueRef llvm_emit_atan2(struct LLVMBuilder *ctx, struct BinaryInst *inst)
{
    LLVMValueRef args[2] = {
        llvm_value(ctx->module, inst->lhs),
        llvm_value(ctx->module, inst->rhs),
    };

    LLVMTypeRef type = LLVMTypeOf(args[0]);
    return llvm_build_intrinsic(ctx, "llvm.atan2", &type, 1, args, 2);
}

static LLVMValueRef llvm_emit_pow(struct LLVMBuilder *ctx, struct BinaryInst *inst)
{
    LLVMValueRef args[2] = {
        llvm_value(ctx->module, inst->lhs),
        llvm_value(ctx->module, inst->rhs),
    };

    LLVMTypeRef type = LLVMTypeOf(args[0]);
    return llvm_build_intrinsic(ctx, "llvm.pow", &type, 1, args, 2);
}

static LLVMValueRef llvm_emit_powi(struct LLVMBuilder *ctx, struct BinaryInst *inst)
{
    LLVMValueRef args[2] = {
        llvm_value(ctx->module, inst->lhs),
        llvm_value(ctx->module, inst->rhs),
    };

    LLVMTypeRef types[2] = {LLVMTypeOf(args[0]), LLVMTypeOf(args[1])};
    return llvm_build_intrinsic(ctx, "llvm.powi", types, 2, args, 2);
}

static LLVMValueRef llvm_emit_ldexp(struct LLVMBuilder *ctx, struct BinaryInst *inst)
{
    LLVMValueRef args[2] = {
        llvm_value(ctx->module, inst->lhs),
        llvm_value(ctx->module, inst->rhs),
    };

    LLVMTypeRef types[2] = {LLVMTypeOf(args[0]), LLVMTypeOf(args[1])};
    return llvm_build_intrinsic(ctx, "llvm.ldexp", types, 2, args, 2);
}

static LLVMValueRef llvm_emit_pext(struct LLVMBuilder *ctx, struct BinaryInst *inst)
{
    LLVMValueRef args[2] = {
        llvm_value(ctx->module, inst->lhs),
        llvm_value(ctx->module, inst->rhs),
    };

    LLVMTypeRef type = LLVMTypeOf(args[0]);
    return llvm_build_intrinsic(ctx, "llvm.pext", &type, 1, args, 2);
}

static LLVMValueRef llvm_emit_pdep(struct LLVMBuilder *ctx, struct BinaryInst *inst)
{
    LLVMValueRef args[2] = {
        llvm_value(ctx->module, inst->lhs),
        llvm_value(ctx->module, inst->rhs),
    };

    LLVMTypeRef type = LLVMTypeOf(args[0]);
    return llvm_build_intrinsic(ctx, "llvm.pdep", &type, 1, args, 2);
}

static LLVMValueRef llvm_emit_clmul(struct LLVMBuilder *ctx, struct BinaryInst *inst)
{
    LLVMValueRef args[2] = {
        llvm_value(ctx->module, inst->lhs),
        llvm_value(ctx->module, inst->rhs),
    };

    LLVMTypeRef type = LLVMTypeOf(args[0]);
    return llvm_build_intrinsic(ctx, "llvm.clmul", &type, 1, args, 2);
}

static LLVMValueRef llvm_emit_saturate(struct LLVMBuilder *ctx, struct BinaryInst *inst)
{
    const char *name;
    switch (inst->kind) {
    case MIR_INST_SADD_SAT:
        name = "llvm.sadd.sat";
        break;
    case MIR_INST_UADD_SAT:
        name = "llvm.uadd.sat";
        break;
    case MIR_INST_SSUB_SAT:
        name = "llvm.ssub.sat";
        break;
    case MIR_INST_USUB_SAT:
        name = "llvm.usub.sat";
        break;
    default:
        unreachable();
    }

    LLVMValueRef args[2] = {
        llvm_value(ctx->module, inst->lhs),
        llvm_value(ctx->module, inst->rhs),
    };

    LLVMTypeRef type = LLVMTypeOf(args[0]);
    return llvm_build_intrinsic(ctx, name, &type, 1, args, 2);
}

static LLVMValueRef llvm_emit_minmax(struct LLVMBuilder *ctx, struct BinaryInst *inst)
{
    const char *name;
    switch (inst->kind) {
    case MIR_INST_SMAX:
        name = "llvm.smax";
        break;
    case MIR_INST_SMIN:
        name = "llvm.smin";
        break;
    case MIR_INST_UMAX:
        name = "llvm.umax";
        break;
    case MIR_INST_UMIN:
        name = "llvm.umin";
        break;
    case MIR_INST_FMAXNUM:
        name = "llvm.maxnum";
        break;
    case MIR_INST_FMINNUM:
        name = "llvm.minnum";
        break;
    case MIR_INST_FMAXIMUMNUM:
        name = "llvm.maximumnum";
        break;
    case MIR_INST_FMINIMUMNUM:
        name = "llvm.minimumnum";
        break;
    case MIR_INST_FMAXIMUM:
        name = "llvm.maximum";
        break;
    case MIR_INST_FMINIMUM:
        name = "llvm.minimum";
        break;
    default:
        unreachable();
    }

    LLVMValueRef args[2] = {
        llvm_value(ctx->module, inst->lhs),
        llvm_value(ctx->module, inst->rhs),
    };

    LLVMTypeRef type = LLVMTypeOf(args[0]);
    return llvm_build_intrinsic(ctx, name, &type, 1, args, 2);
}

static LLVMValueRef llvm_emit_copysign(struct LLVMBuilder *ctx, struct BinaryInst *inst)
{
    LLVMValueRef args[2] = {
        llvm_value(ctx->module, inst->lhs),
        llvm_value(ctx->module, inst->rhs),
    };

    LLVMTypeRef type = LLVMTypeOf(args[0]);
    return llvm_build_intrinsic(ctx, "llvm.copysign", &type, 1, args, 2);
}

static LLVMValueRef llvm_emit_is_fp_class(struct LLVMBuilder *ctx, struct IsFPClassInst *inst)
{
    LLVMValueRef value = llvm_value(ctx->module, inst->value);
    LLVMValueRef args[2] = {
        value,
        LLVMConstInt(LLVMInt32TypeInContext(ctx->module->context), inst->mask, false),
    };

    LLVMTypeRef type = LLVMTypeOf(value);
    return llvm_build_intrinsic(ctx, "llvm.is.fpclass", &type, 1, args, 2);
}

static LLVMValueRef llvm_emit_vector_reduce(struct LLVMBuilder *ctx, struct UnaryInst *inst, const char *name)
{
    LLVMValueRef value = llvm_value(ctx->module, inst->value);
    LLVMTypeRef type = LLVMTypeOf(value);
    return llvm_build_intrinsic(ctx, name, &type, 1, &value, 1);
}

static LLVMValueRef llvm_emit_reduce_fadd(struct LLVMBuilder *ctx, struct BinaryInst *inst)
{
    LLVMValueRef args[2] = {
        llvm_value(ctx->module, inst->lhs),
        llvm_value(ctx->module, inst->rhs),
    };

    LLVMTypeRef type = LLVMTypeOf(args[1]);
    return llvm_build_intrinsic(ctx, "llvm.vector.reduce.fadd", &type, 1, args, 2);
}

static LLVMValueRef llvm_emit_reduce_fadd_reassoc(struct LLVMBuilder *ctx, struct BinaryInst *inst)
{
    LLVMValueRef result = llvm_emit_reduce_fadd(ctx, inst);
    LLVMSetFastMathFlags(result, LLVMFastMathAllowReassoc);
    return result;
}

static LLVMValueRef llvm_emit_is_constant(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    LLVMValueRef value = llvm_value(ctx->module, inst->value);
    LLVMTypeRef type = LLVMTypeOf(value);
    return llvm_build_intrinsic(ctx, "llvm.is.constant", &type, 1, &value, 1);
}

static LLVMValueRef llvm_emit_funnel_shift_left(struct LLVMBuilder *ctx, struct FunnelShiftInst *inst)
{
    LLVMValueRef args[3] = {
        llvm_value(ctx->module, inst->lhs),
        llvm_value(ctx->module, inst->rhs),
        llvm_value(ctx->module, inst->amount),
    };

    LLVMTypeRef type = LLVMTypeOf(args[0]);
    return llvm_build_intrinsic(ctx, "llvm.fshl", &type, 1, args, 3);
}

static LLVMValueRef llvm_emit_funnel_shift_right(struct LLVMBuilder *ctx, struct FunnelShiftInst *inst)
{
    LLVMValueRef args[3] = {
        llvm_value(ctx->module, inst->lhs),
        llvm_value(ctx->module, inst->rhs),
        llvm_value(ctx->module, inst->amount),
    };

    LLVMTypeRef type = LLVMTypeOf(args[0]);
    return llvm_build_intrinsic(ctx, "llvm.fshr", &type, 1, args, 3);
}

static LLVMValueRef llvm_emit_count_zero(struct LLVMBuilder *ctx, struct CountZeroInst *inst)
{
    const char *name = (inst->kind == MIR_INST_CLZ) ? "llvm.ctlz" : "llvm.cttz";

    LLVMValueRef value = llvm_value(ctx->module, inst->value);
    LLVMValueRef args[2] = {
        value,
        LLVMConstInt(LLVMInt1TypeInContext(ctx->module->context), inst->is_zero_poison, false),
    };

    LLVMTypeRef type = LLVMTypeOf(value);
    return llvm_build_intrinsic(ctx, name, &type, 1, args, 2);
}

static LLVMValueRef llvm_emit_ctpop(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    LLVMValueRef value = llvm_value(ctx->module, inst->value);
    LLVMTypeRef type = LLVMTypeOf(value);
    return llvm_build_intrinsic(ctx, "llvm.ctpop", &type, 1, &value, 1);
}

static LLVMValueRef llvm_emit_bswap(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    LLVMValueRef value = llvm_value(ctx->module, inst->value);
    LLVMTypeRef type = LLVMTypeOf(value);
    return llvm_build_intrinsic(ctx, "llvm.bswap", &type, 1, &value, 1);
}

static LLVMValueRef llvm_emit_bitreverse(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    LLVMValueRef value = llvm_value(ctx->module, inst->value);
    LLVMTypeRef type = LLVMTypeOf(value);
    return llvm_build_intrinsic(ctx, "llvm.bitreverse", &type, 1, &value, 1);
}

static LLVMValueRef llvm_emit_rotate_left(struct LLVMBuilder *ctx, struct BinaryInst *inst)
{
    LLVMValueRef value = llvm_value(ctx->module, inst->lhs);
    LLVMValueRef amount = llvm_value(ctx->module, inst->rhs);
    LLVMTypeRef type = LLVMTypeOf(value);
    LLVMValueRef args[] = {value, value, amount};
    return llvm_build_intrinsic(ctx, "llvm.fshl", &type, 1, args, 3);
}

static LLVMValueRef llvm_emit_rotate_right(struct LLVMBuilder *ctx, struct BinaryInst *inst)
{
    LLVMValueRef value = llvm_value(ctx->module, inst->lhs);
    LLVMValueRef amount = llvm_value(ctx->module, inst->rhs);
    LLVMTypeRef type = LLVMTypeOf(value);
    LLVMValueRef args[] = {value, value, amount};
    return llvm_build_intrinsic(ctx, "llvm.fshr", &type, 1, args, 3);
}

static LLVMValueRef llvm_build_fcmp(struct LLVMBuilder *ctx, LLVMRealPredicate op, LLVMValueRef a, LLVMValueRef b)
{
    if (!LLVMIsConstant(a) || !LLVMIsConstant(b))
        return LLVMBuildFCmp(ctx->builder, op, a, b, "");

    LLVMValueRef lhs = LLVMBuildFreeze(ctx->builder, a, "");
    LLVMValueRef rhs = LLVMBuildFreeze(ctx->builder, b, "");

    LLVMValueRef result = LLVMBuildFCmp(ctx->builder, op, lhs, rhs, "");
    LLVMSetOperand(result, 0, a);
    LLVMSetOperand(result, 1, b);

    LLVMInstructionEraseFromParent(lhs);
    LLVMInstructionEraseFromParent(rhs);
    return result;
}

static LLVMValueRef llvm_emit_binary(struct LLVMBuilder *ctx, struct BinaryInst *inst)
{
    LLVMValueRef lhs = llvm_value(ctx->module, inst->lhs);
    LLVMValueRef rhs = llvm_value(ctx->module, inst->rhs);

    switch (inst->kind) {
    case MIR_INST_FADD:
        return LLVMBuildBinOp(ctx->builder, LLVMFAdd, lhs, rhs, "");
    case MIR_INST_FSUB:
        return LLVMBuildBinOp(ctx->builder, LLVMFSub, lhs, rhs, "");
    case MIR_INST_FMUL:
        return LLVMBuildBinOp(ctx->builder, LLVMFMul, lhs, rhs, "");
    case MIR_INST_FDIV:
        return LLVMBuildBinOp(ctx->builder, LLVMFDiv, lhs, rhs, "");
    case MIR_INST_FMAXIMUM:
    case MIR_INST_FMAXIMUMNUM:
    case MIR_INST_FMAXNUM:
    case MIR_INST_FMINIMUM:
    case MIR_INST_FMINIMUMNUM:
    case MIR_INST_FMINNUM:
    case MIR_INST_SMAX:
    case MIR_INST_SMIN:
    case MIR_INST_UMAX:
    case MIR_INST_UMIN:
        return llvm_emit_minmax(ctx, inst);
    case MIR_INST_FCOPYSIGN:
        return llvm_emit_copysign(ctx, inst);
    case MIR_INST_ATAN2:
        return llvm_emit_atan2(ctx, inst);
    case MIR_INST_FREM:
        return LLVMBuildBinOp(ctx->builder, LLVMFRem, lhs, rhs, "");
    case MIR_INST_POW:
        return llvm_emit_pow(ctx, inst);
    case MIR_INST_POWI:
        return llvm_emit_powi(ctx, inst);
    case MIR_INST_LDEXP:
        return llvm_emit_ldexp(ctx, inst);
    case MIR_INST_IADD:
        return LLVMBuildBinOp(ctx->builder, LLVMAdd, lhs, rhs, "");
    case MIR_INST_IADD_NSW:
        return LLVMBuildNSWAdd(ctx->builder, lhs, rhs, "");
    case MIR_INST_ISUB:
        return LLVMBuildBinOp(ctx->builder, LLVMSub, lhs, rhs, "");
    case MIR_INST_ISUB_NUW:
        return LLVMBuildNUWSub(ctx->builder, lhs, rhs, "");
    case MIR_INST_ISUB_NSW:
        return LLVMBuildNSWSub(ctx->builder, lhs, rhs, "");
    case MIR_INST_IMUL:
        return LLVMBuildBinOp(ctx->builder, LLVMMul, lhs, rhs, "");
    case MIR_INST_IMUL_NSW:
        return LLVMBuildNSWMul(ctx->builder, lhs, rhs, "");
    case MIR_INST_SDIV:
        return LLVMBuildBinOp(ctx->builder, LLVMSDiv, lhs, rhs, "");
    case MIR_INST_SDIV_EXACT:
        return LLVMBuildExactSDiv(ctx->builder, lhs, rhs, "");
    case MIR_INST_UDIV:
        return LLVMBuildBinOp(ctx->builder, LLVMUDiv, lhs, rhs, "");
    case MIR_INST_SREM:
        return LLVMBuildBinOp(ctx->builder, LLVMSRem, lhs, rhs, "");
    case MIR_INST_UREM:
        return LLVMBuildBinOp(ctx->builder, LLVMURem, lhs, rhs, "");
    case MIR_INST_BAND:
        return LLVMBuildBinOp(ctx->builder, LLVMAnd, lhs, rhs, "");
    case MIR_INST_BOR:
        return LLVMBuildBinOp(ctx->builder, LLVMOr, lhs, rhs, "");
    case MIR_INST_BXOR:
        return LLVMBuildBinOp(ctx->builder, LLVMXor, lhs, rhs, "");
    case MIR_INST_ISHL:
        return LLVMBuildBinOp(ctx->builder, LLVMShl, lhs, rhs, "");
    case MIR_INST_USHR:
        return LLVMBuildBinOp(ctx->builder, LLVMLShr, lhs, rhs, "");
    case MIR_INST_SSHR:
        return LLVMBuildBinOp(ctx->builder, LLVMAShr, lhs, rhs, "");

    case MIR_INST_FCMP_OEQ:
        return llvm_build_fcmp(ctx, LLVMRealOEQ, lhs, rhs);
    case MIR_INST_FCMP_ONE:
        return llvm_build_fcmp(ctx, LLVMRealONE, lhs, rhs);
    case MIR_INST_FCMP_ORD:
        return llvm_build_fcmp(ctx, LLVMRealORD, lhs, rhs);
    case MIR_INST_FCMP_UNO:
        return llvm_build_fcmp(ctx, LLVMRealUNO, lhs, rhs);
    case MIR_INST_FCMP_OGT:
        return llvm_build_fcmp(ctx, LLVMRealOGT, lhs, rhs);
    case MIR_INST_FCMP_OGE:
        return llvm_build_fcmp(ctx, LLVMRealOGE, lhs, rhs);
    case MIR_INST_FCMP_OLT:
        return llvm_build_fcmp(ctx, LLVMRealOLT, lhs, rhs);
    case MIR_INST_FCMP_OLE:
        return llvm_build_fcmp(ctx, LLVMRealOLE, lhs, rhs);
    case MIR_INST_FCMP_UEQ:
        return llvm_build_fcmp(ctx, LLVMRealUEQ, lhs, rhs);
    case MIR_INST_FCMP_UNE:
        return llvm_build_fcmp(ctx, LLVMRealUNE, lhs, rhs);
    case MIR_INST_FCMP_UGT:
        return llvm_build_fcmp(ctx, LLVMRealUGT, lhs, rhs);
    case MIR_INST_FCMP_UGE:
        return llvm_build_fcmp(ctx, LLVMRealUGE, lhs, rhs);
    case MIR_INST_FCMP_ULT:
        return llvm_build_fcmp(ctx, LLVMRealULT, lhs, rhs);
    case MIR_INST_FCMP_ULE:
        return llvm_build_fcmp(ctx, LLVMRealULE, lhs, rhs);

    case MIR_INST_ICMP_EQ:
        return LLVMBuildICmp(ctx->builder, LLVMIntEQ, lhs, rhs, "");
    case MIR_INST_ICMP_NE:
        return LLVMBuildICmp(ctx->builder, LLVMIntNE, lhs, rhs, "");
    case MIR_INST_ICMP_SGT:
        return LLVMBuildICmp(ctx->builder, LLVMIntSGT, lhs, rhs, "");
    case MIR_INST_ICMP_SGE:
        return LLVMBuildICmp(ctx->builder, LLVMIntSGE, lhs, rhs, "");
    case MIR_INST_ICMP_SLT:
        return LLVMBuildICmp(ctx->builder, LLVMIntSLT, lhs, rhs, "");
    case MIR_INST_ICMP_SLE:
        return LLVMBuildICmp(ctx->builder, LLVMIntSLE, lhs, rhs, "");
    case MIR_INST_ICMP_UGT:
        return LLVMBuildICmp(ctx->builder, LLVMIntUGT, lhs, rhs, "");
    case MIR_INST_ICMP_UGE:
        return LLVMBuildICmp(ctx->builder, LLVMIntUGE, lhs, rhs, "");
    case MIR_INST_ICMP_ULT:
        return LLVMBuildICmp(ctx->builder, LLVMIntULT, lhs, rhs, "");
    case MIR_INST_ICMP_ULE:
        return LLVMBuildICmp(ctx->builder, LLVMIntULE, lhs, rhs, "");

    case MIR_INST_SADD_SAT:
    case MIR_INST_UADD_SAT:
    case MIR_INST_SSUB_SAT:
    case MIR_INST_USUB_SAT:
        return llvm_emit_saturate(ctx, inst);

    case MIR_INST_CLMUL:
        return llvm_emit_clmul(ctx, inst);

    case MIR_INST_PEXT:
        return llvm_emit_pext(ctx, inst);

    case MIR_INST_PDEP:
        return llvm_emit_pdep(ctx, inst);

    default:
        unreachable();
    }
}

static LLVMValueRef llvm_emit_overflow(struct LLVMBuilder *ctx, struct BinaryInst *inst)
{
    LLVMValueRef args[] = {
        llvm_value(ctx->module, inst->lhs),
        llvm_value(ctx->module, inst->rhs),
    };

    LLVMTypeRef type = LLVMTypeOf(args[0]);
    const char *name;
    switch (inst->kind) {
    case MIR_INST_SADD_OVERFLOW:
        name = "llvm.sadd.with.overflow";
        break;
    case MIR_INST_UADD_OVERFLOW:
        name = "llvm.uadd.with.overflow";
        break;
    case MIR_INST_SSUB_OVERFLOW:
        name = "llvm.ssub.with.overflow";
        break;
    case MIR_INST_USUB_OVERFLOW:
        name = "llvm.usub.with.overflow";
        break;
    case MIR_INST_SMUL_OVERFLOW:
        name = "llvm.smul.with.overflow";
        break;
    case MIR_INST_UMUL_OVERFLOW:
        name = "llvm.umul.with.overflow";
        break;
    default:
        unreachable();
    }

    return llvm_build_intrinsic(ctx, name, &type, 1, args, 2);
}

static LLVMValueRef llvm_emit_fround_to_int(struct LLVMBuilder *ctx, struct CastInst *inst, const char *name)
{
    LLVMValueRef value = llvm_value(ctx->module, inst->value);
    LLVMTypeRef types[2] = {llvm_type(ctx->module, inst->type), LLVMTypeOf(value)};
    return llvm_build_intrinsic(ctx, name, types, 2, &value, 1);
}

static LLVMValueRef llvm_emit_lround(struct LLVMBuilder *ctx, struct CastInst *inst)
{
    return llvm_emit_fround_to_int(ctx, inst, "llvm.lround");
}

static LLVMValueRef llvm_emit_llround(struct LLVMBuilder *ctx, struct CastInst *inst)
{
    return llvm_emit_fround_to_int(ctx, inst, "llvm.llround");
}

static LLVMValueRef llvm_emit_lrint(struct LLVMBuilder *ctx, struct CastInst *inst)
{
    return llvm_emit_fround_to_int(ctx, inst, "llvm.lrint");
}

static LLVMValueRef llvm_emit_llrint(struct LLVMBuilder *ctx, struct CastInst *inst)
{
    return llvm_emit_fround_to_int(ctx, inst, "llvm.llrint");
}

static LLVMValueRef llvm_emit_cast(struct LLVMBuilder *ctx, struct CastInst *inst)
{
    struct LLVMModule *module = ctx->module;
    LLVMTypeRef type = llvm_type(module, inst->type);
    LLVMValueRef value = llvm_value(ctx->module, inst->value);

    switch (inst->kind) {
    case MIR_INST_IREDUCE:
        return LLVMBuildTrunc(ctx->builder, value, type, "");
    case MIR_INST_SEXTEND:
        return LLVMBuildSExt(ctx->builder, value, type, "");
    case MIR_INST_UEXTEND:
        return LLVMBuildZExt(ctx->builder, value, type, "");
    case MIR_INST_FCVT_FROM_SINT:
        return LLVMBuildSIToFP(ctx->builder, value, type, "");
    case MIR_INST_FCVT_FROM_UINT:
        return LLVMBuildUIToFP(ctx->builder, value, type, "");
    case MIR_INST_FCVT_TO_SINT:
        return LLVMBuildFPToSI(ctx->builder, value, type, "");
    case MIR_INST_FCVT_TO_UINT:
        return LLVMBuildFPToUI(ctx->builder, value, type, "");
    case MIR_INST_FPROMOTE:
        return LLVMBuildFPExt(ctx->builder, value, type, "");
    case MIR_INST_FDEMOTE:
        return LLVMBuildFPTrunc(ctx->builder, value, type, "");
    case MIR_INST_BITCAST:
        return LLVMBuildBitCast(ctx->builder, value, type, "");
    case MIR_INST_PTRTOINT:
        return LLVMBuildPtrToInt(ctx->builder, value, type, "");
    case MIR_INST_INTTOPTR:
        return LLVMBuildIntToPtr(ctx->builder, value, type, "");
    default:
        unreachable();
    }
}

static LLVMValueRef llvm_emit_call(struct LLVMBuilder *ctx, struct CallInst *inst)
{
    auto type = container_of(inst->callee->type, struct MirFunctionType, type);

    LLVMValueRef *args = arena_bump(&ctx->arena, inst->count * sizeof(LLVMValueRef));
    for (size_t i = 0; i < inst->count; i++) {
        args[i] = llvm_value(ctx->module, inst->args[i]);
    }

    LLVMValueRef callee = llvm_value(ctx->module, inst->callee);
    LLVMTypeRef function_type = llvm_function_type(ctx->module, type);
    LLVMValueRef call = LLVMBuildCall2(ctx->builder, function_type, callee, args, inst->count, "");

    llvm_function_attrs(ctx->module, call, type);
    for (size_t i = type->count; i < inst->count; i++) {
        llvm_abi_attr(ctx->module, call, i + 1, inst->varargs[i - type->count]);
    }

    return call;
}

static LLVMValueRef llvm_emit_object_size(struct LLVMBuilder *ctx, struct ObjectSizeInst *inst)
{
    LLVMTypeRef ty_i1 = LLVMInt1TypeInContext(ctx->module->context);
    LLVMTypeRef ty_i64 = LLVMInt64TypeInContext(ctx->module->context);

    LLVMValueRef args[4] = {
        llvm_value(ctx->module, inst->addr),
        LLVMConstInt(ty_i1, inst->min, false),
        LLVMConstInt(ty_i1, inst->null_unknown, false),
        LLVMConstInt(ty_i1, inst->dynamic, false),
    };

    LLVMTypeRef types[2] = {ty_i64, LLVMTypeOf(args[0])};
    return llvm_build_intrinsic(ctx, "llvm.objectsize", types, 2, args, 4);
}

static LLVMValueRef llvm_emit_select(struct LLVMBuilder *ctx, struct SelectInst *inst)
{
    LLVMValueRef cond = llvm_value(ctx->module, inst->cond);
    LLVMValueRef then_value = llvm_value(ctx->module, inst->then_value);
    LLVMValueRef else_value = llvm_value(ctx->module, inst->else_value);
    return LLVMBuildSelect(ctx->builder, cond, then_value, else_value, "");
}

static LLVMValueRef llvm_emit_ptrmask(struct LLVMBuilder *ctx, struct PtrMaskInst *inst)
{
    struct LLVMModule *module = ctx->module;
    LLVMTypeRef ty_ptr = LLVMPointerTypeInContext(module->context, 0);
    LLVMTypeRef ty_i64 = LLVMInt64TypeInContext(module->context);

    LLVMValueRef args[2] = {
        llvm_value(ctx->module, inst->addr),
        llvm_value(ctx->module, inst->mask),
    };

    LLVMTypeRef types[2] = {ty_ptr, ty_i64};
    return llvm_build_intrinsic(ctx, "llvm.ptrmask", types, 2, args, 2);
}

static LLVMValueRef llvm_emit_fma(struct LLVMBuilder *ctx, struct FMulAddInst *inst)
{
    LLVMValueRef args[3] = {
        llvm_value(ctx->module, inst->a),
        llvm_value(ctx->module, inst->b),
        llvm_value(ctx->module, inst->c),
    };

    LLVMTypeRef type = LLVMTypeOf(args[0]);
    return llvm_build_intrinsic(ctx, "llvm.fma", &type, 1, args, 3);
}

static LLVMValueRef llvm_emit_fmuladd(struct LLVMBuilder *ctx, struct FMulAddInst *inst)
{
    LLVMValueRef args[3] = {
        llvm_value(ctx->module, inst->a),
        llvm_value(ctx->module, inst->b),
        llvm_value(ctx->module, inst->c),
    };

    LLVMTypeRef type = LLVMTypeOf(args[0]);
    return llvm_build_intrinsic(ctx, "llvm.fmuladd", &type, 1, args, 3);
}

static LLVMValueRef llvm_emit_inst(struct LLVMBuilder *ctx, struct MirInst *inst)
{
    switch (inst->kind) {
    case MIR_INST_ALLOCA: {
        auto derived = container_of(inst, struct AllocaInst, inst);
        return llvm_build_alloca(ctx, derived->type, derived->alignment);
    }

    case MIR_INST_ALLOCA_DYNAMIC: {
        auto derived = container_of(inst, struct AllocaDynamicInst, inst);
        return llvm_emit_alloca_dynamic(ctx, derived);
    }

    case MIR_INST_LOAD: {
        auto derived = container_of(inst, struct LoadInst, inst);
        return llvm_emit_load(ctx, derived);
    }

    case MIR_INST_STORE: {
        auto derived = container_of(inst, struct StoreInst, inst);
        return llvm_emit_store(ctx, derived);
    }

    case MIR_INST_ATOMIC_XCHG: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        return llvm_emit_atomic_rmw(ctx, derived, LLVMAtomicRMWBinOpXchg);
    }

    case MIR_INST_ATOMIC_ADD: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        return llvm_emit_atomic_rmw(ctx, derived, LLVMAtomicRMWBinOpAdd);
    }

    case MIR_INST_ATOMIC_SUB: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        return llvm_emit_atomic_rmw(ctx, derived, LLVMAtomicRMWBinOpSub);
    }

    case MIR_INST_ATOMIC_AND: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        return llvm_emit_atomic_rmw(ctx, derived, LLVMAtomicRMWBinOpAnd);
    }

    case MIR_INST_ATOMIC_NAND: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        return llvm_emit_atomic_rmw(ctx, derived, LLVMAtomicRMWBinOpNand);
    }

    case MIR_INST_ATOMIC_OR: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        return llvm_emit_atomic_rmw(ctx, derived, LLVMAtomicRMWBinOpOr);
    }

    case MIR_INST_ATOMIC_XOR: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        return llvm_emit_atomic_rmw(ctx, derived, LLVMAtomicRMWBinOpXor);
    }

    case MIR_INST_ATOMIC_SMAX: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        return llvm_emit_atomic_rmw(ctx, derived, LLVMAtomicRMWBinOpMax);
    }

    case MIR_INST_ATOMIC_SMIN: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        return llvm_emit_atomic_rmw(ctx, derived, LLVMAtomicRMWBinOpMin);
    }

    case MIR_INST_ATOMIC_UMAX: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        return llvm_emit_atomic_rmw(ctx, derived, LLVMAtomicRMWBinOpUMax);
    }

    case MIR_INST_ATOMIC_UMIN: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        return llvm_emit_atomic_rmw(ctx, derived, LLVMAtomicRMWBinOpUMin);
    }

    case MIR_INST_ATOMIC_FADD: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        return llvm_emit_atomic_rmw(ctx, derived, LLVMAtomicRMWBinOpFAdd);
    }

    case MIR_INST_ATOMIC_FSUB: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        return llvm_emit_atomic_rmw(ctx, derived, LLVMAtomicRMWBinOpFSub);
    }

    case MIR_INST_ATOMIC_FMAX: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        return llvm_emit_atomic_rmw(ctx, derived, LLVMAtomicRMWBinOpFMax);
    }

    case MIR_INST_ATOMIC_FMIN: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        return llvm_emit_atomic_rmw(ctx, derived, LLVMAtomicRMWBinOpFMin);
    }

    case MIR_INST_ATOMIC_FMAXIMUM: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        return llvm_emit_atomic_rmw(ctx, derived, LLVMAtomicRMWBinOpFMaximum);
    }

    case MIR_INST_ATOMIC_FMINIMUM: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        return llvm_emit_atomic_rmw(ctx, derived, LLVMAtomicRMWBinOpFMinimum);
    }

    case MIR_INST_ATOMIC_FMAXIMUMNUM: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        return llvm_emit_atomic_rmw(ctx, derived, LLVMAtomicRMWBinOpFMaximumNum);
    }

    case MIR_INST_ATOMIC_FMINIMUMNUM: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        return llvm_emit_atomic_rmw(ctx, derived, LLVMAtomicRMWBinOpFMinimumNum);
    }

    case MIR_INST_ATOMIC_UINC_WRAP: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        return llvm_emit_atomic_rmw(ctx, derived, LLVMAtomicRMWBinOpUIncWrap);
    }

    case MIR_INST_ATOMIC_UDEC_WRAP: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        return llvm_emit_atomic_rmw(ctx, derived, LLVMAtomicRMWBinOpUDecWrap);
    }

    case MIR_INST_CMPXCHG: {
        auto derived = container_of(inst, struct CmpXchgInst, inst);
        return llvm_emit_cmpxchg(ctx, derived);
    }

    case MIR_INST_CMPXCHG_WEAK: {
        auto derived = container_of(inst, struct CmpXchgInst, inst);
        return llvm_emit_cmpxchg_weak(ctx, derived);
    }

    case MIR_INST_BR: {
        auto derived = container_of(inst, struct BrInst, inst);
        return llvm_emit_br(ctx, derived);
    }

    case MIR_INST_BRIF: {
        auto derived = container_of(inst, struct BrIfInst, inst);
        return llvm_emit_brif(ctx, derived);
    }

    case MIR_INST_SWITCH: {
        auto derived = container_of(inst, struct SwitchInst, inst);
        return llvm_emit_switch(ctx, derived);
    }

    case MIR_INST_PHI: {
        auto derived = container_of(inst, struct PhiInst, inst);
        return llvm_emit_phi(ctx, derived);
    }

    case MIR_INST_RETURN: {
        auto derived = container_of(inst, struct ReturnInst, inst);
        return llvm_emit_return(ctx, derived);
    }

    case MIR_INST_FENCE:
        return llvm_emit_fence(ctx, inst);

    case MIR_INST_FENCE_SINGLETHREAD:
        return llvm_emit_fence_singlethread(ctx, inst);

    case MIR_INST_UNREACHABLE:
        return LLVMBuildUnreachable(ctx->builder);

    case MIR_INST_ASSUME: {
        auto derived = container_of(inst, struct AssumeInst, inst);
        return llvm_emit_assume(ctx, derived);
    }

    case MIR_INST_ASSUME_ALIGNED: {
        auto derived = container_of(inst, struct AssumeAlignedInst, inst);
        return llvm_emit_assume_aligned(ctx, derived);
    }

    case MIR_INST_ASSUME_SEPARATE_STORAGE: {
        auto derived = container_of(inst, struct AssumeSeparateStorageInst, inst);
        return llvm_emit_assume_separate_storage(ctx, derived);
    }

    case MIR_INST_MEMCPY: {
        auto derived = container_of(inst, struct MemCpyInst, inst);
        return llvm_emit_memcpy(ctx, derived);
    }

    case MIR_INST_MEMCPY_INLINE: {
        auto derived = container_of(inst, struct MemCpyInst, inst);
        return llvm_emit_memcpy_inline(ctx, derived);
    }

    case MIR_INST_MEMMOVE: {
        auto derived = container_of(inst, struct MemCpyInst, inst);
        return llvm_emit_memmove(ctx, derived);
    }

    case MIR_INST_MEMSET: {
        auto derived = container_of(inst, struct MemSetInst, inst);
        return llvm_emit_memset(ctx, derived);
    }

    case MIR_INST_MEMSET_INLINE: {
        auto derived = container_of(inst, struct MemSetInst, inst);
        return llvm_emit_memset_inline(ctx, derived);
    }

    case MIR_INST_VA_START:
    case MIR_INST_VA_END: {
        auto derived = container_of(inst, struct VAInst, inst);
        return llvm_emit_va(ctx, derived);
    }

    case MIR_INST_VA_COPY: {
        auto derived = container_of(inst, struct VACopyInst, inst);
        return llvm_emit_va_copy(ctx, derived);
    }

    case MIR_INST_VA_ARG: {
        auto derived = container_of(inst, struct VAArgInst, inst);
        return llvm_emit_va_arg(ctx, derived);
    }

    case MIR_INST_GETELEMENTPTR:
    case MIR_INST_GETELEMENTPTR_NUW: {
        auto derived = container_of(inst, struct GetElementPtrInst, inst);
        return llvm_emit_getelementptr(ctx, derived);
    }

    case MIR_INST_EXTRACT_ELEMENT: {
        auto derived = container_of(inst, struct ExtractElementInst, inst);
        return llvm_emit_extract_element(ctx, derived);
    }

    case MIR_INST_EXTRACT_MEMBER: {
        auto derived = container_of(inst, struct ExtractMemberInst, inst);
        return llvm_emit_extract_member(ctx, derived);
    }

    case MIR_INST_INSERT_ELEMENT: {
        auto derived = container_of(inst, struct InsertElementInst, inst);
        return llvm_emit_insert_element(ctx, derived);
    }

    case MIR_INST_SHUFFLE_VECTOR: {
        auto derived = container_of(inst, struct ShuffleVectorInst, inst);
        return llvm_emit_shuffle_vector(ctx, derived);
    }

    case MIR_INST_INSERT_MEMBER: {
        auto derived = container_of(inst, struct InsertMemberInst, inst);
        return llvm_emit_insert_member(ctx, derived);
    }

    case MIR_INST_PTRMASK: {
        auto derived = container_of(inst, struct PtrMaskInst, inst);
        return llvm_emit_ptrmask(ctx, derived);
    }

    case MIR_INST_CALL: {
        auto derived = container_of(inst, struct CallInst, inst);
        return llvm_emit_call(ctx, derived);
    }

    case MIR_INST_OBJECT_SIZE: {
        auto derived = container_of(inst, struct ObjectSizeInst, inst);
        return llvm_emit_object_size(ctx, derived);
    }

    case MIR_INST_FADD:
    case MIR_INST_FSUB:
    case MIR_INST_FMUL:
    case MIR_INST_FDIV:
    case MIR_INST_FMAXIMUM:
    case MIR_INST_FMAXIMUMNUM:
    case MIR_INST_FMINIMUM:
    case MIR_INST_FMINIMUMNUM:
    case MIR_INST_FMAXNUM:
    case MIR_INST_FMINNUM:
    case MIR_INST_FCOPYSIGN:
    case MIR_INST_ATAN2:
    case MIR_INST_FREM:
    case MIR_INST_POW:
    case MIR_INST_POWI:
    case MIR_INST_LDEXP:
    case MIR_INST_IADD:
    case MIR_INST_IADD_NSW:
    case MIR_INST_ISUB:
    case MIR_INST_ISUB_NUW:
    case MIR_INST_ISUB_NSW:
    case MIR_INST_IMUL:
    case MIR_INST_IMUL_NSW:
    case MIR_INST_SDIV:
    case MIR_INST_SDIV_EXACT:
    case MIR_INST_UDIV:
    case MIR_INST_SREM:
    case MIR_INST_UREM:
    case MIR_INST_SMAX:
    case MIR_INST_SMIN:
    case MIR_INST_UMAX:
    case MIR_INST_UMIN:
    case MIR_INST_BAND:
    case MIR_INST_BOR:
    case MIR_INST_BXOR:
    case MIR_INST_ISHL:
    case MIR_INST_USHR:
    case MIR_INST_SSHR:
    case MIR_INST_FCMP_OEQ:
    case MIR_INST_FCMP_ONE:
    case MIR_INST_FCMP_ORD:
    case MIR_INST_FCMP_UNO:
    case MIR_INST_FCMP_OGT:
    case MIR_INST_FCMP_OGE:
    case MIR_INST_FCMP_OLT:
    case MIR_INST_FCMP_OLE:
    case MIR_INST_FCMP_UEQ:
    case MIR_INST_FCMP_UNE:
    case MIR_INST_FCMP_UGT:
    case MIR_INST_FCMP_UGE:
    case MIR_INST_FCMP_ULT:
    case MIR_INST_FCMP_ULE:
    case MIR_INST_ICMP_EQ:
    case MIR_INST_ICMP_NE:
    case MIR_INST_ICMP_SGT:
    case MIR_INST_ICMP_SGE:
    case MIR_INST_ICMP_SLT:
    case MIR_INST_ICMP_SLE:
    case MIR_INST_ICMP_UGT:
    case MIR_INST_ICMP_UGE:
    case MIR_INST_ICMP_ULT:
    case MIR_INST_ICMP_ULE:
    case MIR_INST_SADD_SAT:
    case MIR_INST_UADD_SAT:
    case MIR_INST_SSUB_SAT:
    case MIR_INST_USUB_SAT:
    case MIR_INST_CLMUL:
    case MIR_INST_PEXT:
    case MIR_INST_PDEP: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return llvm_emit_binary(ctx, derived);
    }

    case MIR_INST_IS_FP_CLASS: {
        auto derived = container_of(inst, struct IsFPClassInst, inst);
        return llvm_emit_is_fp_class(ctx, derived);
    }

    case MIR_INST_REDUCE_ADD: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_vector_reduce(ctx, derived, "llvm.vector.reduce.add");
    }

    case MIR_INST_REDUCE_AND: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_vector_reduce(ctx, derived, "llvm.vector.reduce.and");
    }

    case MIR_INST_REDUCE_FMAX: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_vector_reduce(ctx, derived, "llvm.vector.reduce.fmax");
    }

    case MIR_INST_REDUCE_FMAXIMUM: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_vector_reduce(ctx, derived, "llvm.vector.reduce.fmaximum");
    }

    case MIR_INST_REDUCE_FMIN: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_vector_reduce(ctx, derived, "llvm.vector.reduce.fmin");
    }

    case MIR_INST_REDUCE_FMINIMUM: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_vector_reduce(ctx, derived, "llvm.vector.reduce.fminimum");
    }

    case MIR_INST_REDUCE_MUL: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_vector_reduce(ctx, derived, "llvm.vector.reduce.mul");
    }

    case MIR_INST_REDUCE_OR: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_vector_reduce(ctx, derived, "llvm.vector.reduce.or");
    }

    case MIR_INST_REDUCE_SMAX: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_vector_reduce(ctx, derived, "llvm.vector.reduce.smax");
    }

    case MIR_INST_REDUCE_SMIN: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_vector_reduce(ctx, derived, "llvm.vector.reduce.smin");
    }

    case MIR_INST_REDUCE_UMAX: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_vector_reduce(ctx, derived, "llvm.vector.reduce.umax");
    }

    case MIR_INST_REDUCE_UMIN: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_vector_reduce(ctx, derived, "llvm.vector.reduce.umin");
    }

    case MIR_INST_REDUCE_XOR: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_vector_reduce(ctx, derived, "llvm.vector.reduce.xor");
    }

    case MIR_INST_REDUCE_FADD: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return llvm_emit_reduce_fadd(ctx, derived);
    }

    case MIR_INST_REDUCE_FADD_REASSOC: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return llvm_emit_reduce_fadd_reassoc(ctx, derived);
    }

    case MIR_INST_IS_CONSTANT: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_is_constant(ctx, derived);
    }

    case MIR_INST_SADD_OVERFLOW:
    case MIR_INST_UADD_OVERFLOW:
    case MIR_INST_SSUB_OVERFLOW:
    case MIR_INST_USUB_OVERFLOW:
    case MIR_INST_SMUL_OVERFLOW:
    case MIR_INST_UMUL_OVERFLOW: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return llvm_emit_overflow(ctx, derived);
    }

    case MIR_INST_FNEG:
    case MIR_INST_INEG:
    case MIR_INST_INEG_NSW:
    case MIR_INST_BNOT: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_unary(ctx, derived);
    }

    case MIR_INST_IABS: {
        auto derived = container_of(inst, struct IAbsInst, inst);
        return llvm_emit_abs(ctx, derived);
    }

    case MIR_INST_FABS: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_fabs(ctx, derived);
    }

    case MIR_INST_CEIL: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_ceil(ctx, derived);
    }

    case MIR_INST_FLOOR: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_floor(ctx, derived);
    }

    case MIR_INST_SIN: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_sin(ctx, derived);
    }

    case MIR_INST_SINCOS: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_sincos(ctx, derived);
    }

    case MIR_INST_SINCOSPI: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_sincospi(ctx, derived);
    }

    case MIR_INST_ACOS: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_acos(ctx, derived);
    }

    case MIR_INST_ASIN: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_asin(ctx, derived);
    }

    case MIR_INST_ATAN: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_atan(ctx, derived);
    }

    case MIR_INST_COS: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_cos(ctx, derived);
    }

    case MIR_INST_COSH: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_cosh(ctx, derived);
    }

    case MIR_INST_SINH: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_sinh(ctx, derived);
    }

    case MIR_INST_TAN: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_tan(ctx, derived);
    }

    case MIR_INST_TANH: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_tanh(ctx, derived);
    }

    case MIR_INST_EXP: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_exp(ctx, derived);
    }

    case MIR_INST_EXP2: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_exp2(ctx, derived);
    }

    case MIR_INST_EXP10: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_exp10(ctx, derived);
    }

    case MIR_INST_LOG: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_log(ctx, derived);
    }

    case MIR_INST_LOG2: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_log2(ctx, derived);
    }

    case MIR_INST_LOG10: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_log10(ctx, derived);
    }

    case MIR_INST_SQRT: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_sqrt(ctx, derived);
    }

    case MIR_INST_TRUNC: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_trunc(ctx, derived);
    }

    case MIR_INST_ROUND: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_round(ctx, derived);
    }

    case MIR_INST_ROUNDEVEN: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_roundeven(ctx, derived);
    }

    case MIR_INST_RINT: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_rint(ctx, derived);
    }

    case MIR_INST_NEARBYINT: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_nearbyint(ctx, derived);
    }

    case MIR_INST_CANONICALIZE: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_canonicalize(ctx, derived);
    }

    case MIR_INST_MODF: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_modf(ctx, derived);
    }

    case MIR_INST_FREXP: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_frexp(ctx, derived);
    }

    case MIR_INST_BSWAP: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_bswap(ctx, derived);
    }

    case MIR_INST_BITREV: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_bitreverse(ctx, derived);
    }

    case MIR_INST_POPCNT: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return llvm_emit_ctpop(ctx, derived);
    }

    case MIR_INST_ROTL: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return llvm_emit_rotate_left(ctx, derived);
    }

    case MIR_INST_ROTR: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return llvm_emit_rotate_right(ctx, derived);
    }

    case MIR_INST_CLZ:
    case MIR_INST_CTZ: {
        auto derived = container_of(inst, struct CountZeroInst, inst);
        return llvm_emit_count_zero(ctx, derived);
    }

    case MIR_INST_FSHL: {
        auto derived = container_of(inst, struct FunnelShiftInst, inst);
        return llvm_emit_funnel_shift_left(ctx, derived);
    }

    case MIR_INST_FSHR: {
        auto derived = container_of(inst, struct FunnelShiftInst, inst);
        return llvm_emit_funnel_shift_right(ctx, derived);
    }

    case MIR_INST_IREDUCE:
    case MIR_INST_SEXTEND:
    case MIR_INST_UEXTEND:
    case MIR_INST_FCVT_FROM_SINT:
    case MIR_INST_FCVT_FROM_UINT:
    case MIR_INST_FCVT_TO_SINT:
    case MIR_INST_FCVT_TO_UINT:
    case MIR_INST_FPROMOTE:
    case MIR_INST_FDEMOTE:
    case MIR_INST_BITCAST:
    case MIR_INST_PTRTOINT:
    case MIR_INST_INTTOPTR: {
        auto derived = container_of(inst, struct CastInst, inst);
        return llvm_emit_cast(ctx, derived);
    }

    case MIR_INST_LROUND: {
        auto derived = container_of(inst, struct CastInst, inst);
        return llvm_emit_lround(ctx, derived);
    }

    case MIR_INST_LLROUND: {
        auto derived = container_of(inst, struct CastInst, inst);
        return llvm_emit_llround(ctx, derived);
    }

    case MIR_INST_LRINT: {
        auto derived = container_of(inst, struct CastInst, inst);
        return llvm_emit_lrint(ctx, derived);
    }

    case MIR_INST_LLRINT: {
        auto derived = container_of(inst, struct CastInst, inst);
        return llvm_emit_llrint(ctx, derived);
    }

    case MIR_INST_SELECT: {
        auto derived = container_of(inst, struct SelectInst, inst);
        return llvm_emit_select(ctx, derived);
    }

    case MIR_INST_FMA: {
        auto derived = container_of(inst, struct FMulAddInst, inst);
        return llvm_emit_fma(ctx, derived);
    }

    case MIR_INST_FMULADD: {
        auto derived = container_of(inst, struct FMulAddInst, inst);
        return llvm_emit_fmuladd(ctx, derived);
    }

    default:
        unreachable();
    }
}

static LLVMBasicBlockRef llvm_block(struct LLVMBuilder *ctx, struct MirBlock *block)
{
    LLVMBasicBlockRef found = ptr_entry_lookup(&ctx->blocks, block);
    if (found)
        return found;

    LLVMBasicBlockRef new = LLVMCreateBasicBlockInContext(ctx->module->context, "");
    ptr_entry_put(&ctx->arena, &ctx->blocks, block, new);
    return new;
}

static void llvm_complete_phi(struct LLVMBuilder *builder, struct PhiInst *inst)
{
    LLVMValueRef phi = llvm_value_get(builder->module, &inst->inst);

    struct MirPhiIncoming *it;
    list_for_each_entry (it, &inst->incomings, node) {
        LLVMValueRef value = llvm_value(builder->module, it->value);
        LLVMBasicBlockRef block = llvm_block(builder, it->block);
        LLVMAddIncoming(phi, &value, &block, 1);
    }
}

static void llvm_declare_globals(struct LLVMModule *ctx, struct MirModule *module)
{
    struct MirGlobal *it;
    list_for_each_entry (it, &module->globals, node) {
        struct MirSymbol *symbol = it->symbol;
        const char *name = symbol->mangling ? fcc_aprintf(&ctx->arena, "\001%s", symbol->name) : symbol->name;

        LLVMTypeRef type = llvm_type(ctx, symbol->type);
        LLVMValueRef global = LLVMAddGlobal(ctx->module, type, name);
        llvm_value_put(ctx, it, global);

        LLVMSetAlignment(global, it->alignment);
        LLVMSetLinkage(global, llvm_linkage(symbol->linkage));
        LLVMSetGlobalConstant(global, it->constant);

        if (it->unnamed_addr) {
            LLVMSetLinkage(global, LLVMPrivateLinkage);
            LLVMSetUnnamedAddress(global, LLVMGlobalUnnamedAddr);
        }
    }
}

static void llvm_emit_globals(struct LLVMModule *ctx, struct MirModule *module)
{
    struct MirGlobal *it;
    list_for_each_entry (it, &module->globals, node) {
        if (it->value) {
            LLVMValueRef global = llvm_value_get(ctx, it);
            LLVMSetInitializer(global, llvm_value(ctx, it->value));
        }
    }
}

static void llvm_declare_functions(struct LLVMModule *ctx, struct MirModule *module)
{
    struct MirFunction *it;
    list_for_each_entry (it, &module->functions, node) {
        struct MirSymbol *symbol = it->symbol;
        const char *name = symbol->mangling ? fcc_aprintf(&ctx->arena, "\001%s", symbol->name) : symbol->name;

        auto function_type = container_of(symbol->type, struct MirFunctionType, type);
        LLVMTypeRef type = llvm_function_type(ctx, function_type);

        LLVMValueRef function = LLVMAddFunction(ctx->module, name, type);
        LLVMSetLinkage(function, llvm_linkage(symbol->linkage));

        if (it->always_inline) {
            LLVMAttributeRef always_inline = llvm_enum_attr(ctx->context, "alwaysinline", 0);
            LLVMAddAttributeAtIndex(function, LLVMAttributeFunctionIndex, always_inline);
        }

        llvm_function_attrs(ctx, function, function_type);
        llvm_value_put(ctx, it, function);
    }
}

static void llvm_emit_functions(struct LLVMModule *ctx, struct MirModule *module)
{
    struct MirFunction *it;
    list_for_each_entry (it, &module->functions, node) {
        if (list_empty(&it->blocks))
            continue;

        struct LLVMBuilder builder;
        llvm_builder_init(&builder, ctx, it);

        struct MirBlock *block;
        list_for_each_entry (block, &it->blocks, node) {
            llvm_builder_append(&builder, block);

            struct MirInst *inst;
            list_for_each_entry (inst, &block->insts, node) {
                LLVMValueRef value = llvm_emit_inst(&builder, inst);
                llvm_value_put(ctx, inst, value);
            }

            list_for_each_entry (inst, &block->insts, node) {
                if (inst->kind != MIR_INST_PHI)
                    break;

                auto phi = container_of(inst, struct PhiInst, inst);
                llvm_complete_phi(&builder, phi);
            }
        }

        llvm_builder_dispose(&builder);
    }
}

static bool llvm_module_verify(struct LLVMModule *ctx)
{
#ifndef NDEBUG
    return !LLVMVerifyModule(ctx->module, LLVMPrintMessageAction, nullptr);
#else
    return true;
#endif
}

static const char *llvm_opt_passes(enum opt_level level)
{
    switch (level) {
    case OPT_LEVEL_O0:
        return "default<O0>";
    case OPT_LEVEL_O1:
        return "default<O1>";
    case OPT_LEVEL_O2:
        return "default<O2>";
    case OPT_LEVEL_O3:
    case OPT_LEVEL_O4:
        return "default<O3>";
    case OPT_LEVEL_OS:
        return "default<Oz>";
    default:
        unreachable();
    }
}

static bool llvm_module_optimize(struct LLVMModule *ctx, enum opt_level level)
{
    const char *passes = llvm_opt_passes(level);
    LLVMPassBuilderOptionsRef options = LLVMCreatePassBuilderOptions();

    LLVMErrorRef err = LLVMRunPasses(ctx->module, passes, ctx->machine, options);
    LLVMDisposePassBuilderOptions(options);

    if (err) {
        char *msg = LLVMGetErrorMessage(err);
        fprintf(stderr, "%s\n", msg);
        LLVMDisposeErrorMessage(msg);
        return false;
    }

    return true;
}

static bool llvm_module_emit(struct LLVMModule *ctx, struct MirModule *module, struct driver *driver)
{
    llvm_declare_globals(ctx, module);
    llvm_declare_functions(ctx, module);

    llvm_emit_globals(ctx, module);
    llvm_emit_functions(ctx, module);

    if (!llvm_module_verify(ctx))
        return false;

    if (!llvm_module_optimize(ctx, driver->level))
        return false;

    return true;
}

void llvm_emit_impl(struct MirModule *ctx, struct driver *driver, const char *path)
{
    struct LLVMModule llvm;
    if (!llvm_module_init(&llvm, driver))
        goto err;

    if (!llvm_module_emit(&llvm, ctx, driver))
        goto err;

    bool failed;
    char *err = nullptr;

    if (driver->emit_llvm) {
        if (driver->asm_only)
            failed = LLVMPrintModuleToFile(llvm.module, path, &err) != 0;
        else
            failed = LLVMWriteBitcodeToFile(llvm.module, path) != 0;
    } else {
        if (driver->asm_only)
            failed = LLVMTargetMachineEmitToFile(llvm.machine, llvm.module, path, LLVMAssemblyFile, &err) != 0;
        else
            failed = LLVMTargetMachineEmitToFile(llvm.machine, llvm.module, path, LLVMObjectFile, &err) != 0;
    }

    if (failed) {
        if (err) {
            fprintf(stderr, "%s\n", err);
            LLVMDisposeMessage(err);
        } else {
            fprintf(stderr, "failed to write llvm bitcode: %s\n", path);
        }
    }

err:
    llvm_module_dispose(&llvm);
}
