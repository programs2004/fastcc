#include "llvm.h"
#include "rbtree.h"

#include <string.h>

#include <llvm-c/Analysis.h>
#include <llvm-c/Core.h>
#include <llvm-c/Transforms/PassBuilder.h>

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
    struct arena arena;
    struct rb_root types;
    struct rb_root values;
    struct rb_root globals;
    struct rb_root functions;
    struct MirModule *mir_module;

    LLVMModuleRef module;
    LLVMContextRef context;
    LLVMTargetDataRef layout;
    LLVMTargetMachineRef machine;
};

static LLVMTypeRef llvm_type(struct LLVMModule *ctx, struct MirType *type);

static inline LLVMCodeGenOptLevel llvm_codegen_level(enum opt_level level)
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

static bool llvm_module_init(struct LLVMModule *ctx, struct MirModule *mir_module, struct driver *driver)
{
    ctx->types = RB_ROOT;
    ctx->values = RB_ROOT;
    ctx->globals = RB_ROOT;
    ctx->functions = RB_ROOT;
    ctx->mir_module = mir_module;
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

    struct MirBlock *entry;
    struct LLVMModule *module;
    struct MirBuilder mir_builder;

    LLVMValueRef alloca;
    LLVMValueRef function;
    LLVMBuilderRef builder;
};

static LLVMValueRef llvm_value(struct LLVMModule *ctx, struct MirValue *value);

static LLVMBasicBlockRef llvm_block(struct LLVMBuilder *builder, struct MirBlock *block);

static void llvm_builder_init(struct LLVMBuilder *ctx, struct LLVMModule *module, struct MirFunction *function)
{
    ctx->alloca = nullptr;
    ctx->blocks = RB_ROOT;
    arena_init(&ctx->arena);

    ctx->module = module;
    ctx->builder = LLVMCreateBuilderInContext(module->context);
    ctx->entry = list_first_entry(&function->blocks, struct MirBlock, node);
    ctx->function = ptr_entry_lookup(&module->functions, function);
    mir_builder_init(&ctx->mir_builder, module->mir_module, function);
}

static void llvm_builder_append(struct LLVMBuilder *ctx, struct MirBlock *block)
{
    LLVMBasicBlockRef llvm = llvm_block(ctx, block);
    LLVMAppendExistingBasicBlock(ctx->function, llvm);
    LLVMPositionBuilderAtEnd(ctx->builder, llvm);
    mir_builder_switch(&ctx->mir_builder, block);
}

static void llvm_builder_dispose(struct LLVMBuilder *ctx)
{
    arena_dispose(&ctx->arena);
    LLVMDisposeBuilder(ctx->builder);
    mir_builder_dispose(&ctx->mir_builder);
}

static inline LLVMLinkage llvm_linkage(enum MirLinkageKind linkage)
{
    switch (linkage) {
    case IR_LINKAGE_LOCAL:
        return LLVMInternalLinkage;

    case IR_LINKAGE_IMPORT:
    case IR_LINKAGE_EXPORT:
        return LLVMExternalLinkage;

    default:
        unreachable();
    }
}

static LLVMTypeRef llvm_struct_type(struct LLVMModule *ctx, struct MirStructType *type)
{
    size_t num_fields = type->num_fields;
    LLVMTypeRef *fields = arena_bump(&ctx->arena, num_fields * sizeof(*fields));
    for (size_t i = 0; i < num_fields; i++) {
        fields[i] = llvm_type(ctx, type->fields[i]);
    }

    LLVMTypeRef key = LLVMStructTypeInContext(ctx->context, fields, num_fields, false);
    LLVMTypeRef found = ptr_entry_lookup(&ctx->types, key);
    if (found)
        return found;

    static size_t counter;
    const char *name = fcc_aprintf(&ctx->arena, "struct.%zu", counter++);

    LLVMTypeRef new = LLVMStructCreateNamed(ctx->context, name);
    LLVMStructSetBody(new, fields, num_fields, false);

    ptr_entry_put(&ctx->arena, &ctx->types, key, new);
    return new;
}

static LLVMTypeRef llvm_signature_type(struct LLVMModule *ctx, struct MirSignature *signature)
{
    size_t num_params = 0;
    LLVMTypeRef *params = arena_bump(&ctx->arena, signature->num_params * sizeof(*params));

    struct MirSignatureParam *it;
    list_for_each_entry (it, &signature->params, node) {
        if (it->variadic)
            break;

        if (it->param == IR_PARAM_NONE)
            params[num_params++] = llvm_type(ctx, it->type);
        else
            params[num_params++] = LLVMPointerTypeInContext(ctx->context, 0);
    }

    LLVMTypeRef return_ty = llvm_type(ctx, signature->return_ty);
    return LLVMFunctionType(return_ty, params, num_params, signature->variadic);
}

static LLVMTypeRef llvm_type(struct LLVMModule *ctx, struct MirType *type)
{
    if (!type)
        return LLVMVoidTypeInContext(ctx->context);

    switch (type->kind) {
    case IR_TYPE_I1:
        return LLVMIntTypeInContext(ctx->context, 1);
        break;

    case IR_TYPE_I8:
        return LLVMIntTypeInContext(ctx->context, 8);
        break;

    case IR_TYPE_I16:
        return LLVMIntTypeInContext(ctx->context, 16);
        break;

    case IR_TYPE_I32:
        return LLVMIntTypeInContext(ctx->context, 32);
        break;

    case IR_TYPE_I64:
        return LLVMIntTypeInContext(ctx->context, 64);
        break;

    case IR_TYPE_I128:
        return LLVMIntTypeInContext(ctx->context, 128);
        break;

    case IR_TYPE_F32:
        return LLVMFloatTypeInContext(ctx->context);
        break;

    case IR_TYPE_F64:
        return LLVMDoubleTypeInContext(ctx->context);
        break;

    case IR_TYPE_F80:
        return LLVMX86FP80TypeInContext(ctx->context);
        break;

    case IR_TYPE_F128:
        return LLVMFP128TypeInContext(ctx->context);
        break;

    case IR_TYPE_PTR:
        return LLVMPointerTypeInContext(ctx->context, 0);
        break;

    case IR_TYPE_ARRAY: {
        auto array_ty = container_of(type, struct MirArrayType, type);
        return LLVMArrayType2(llvm_type(ctx, array_ty->elem), array_ty->num_elems);
    }

    case IR_TYPE_STRUCT: {
        auto struct_ty = container_of(type, struct MirStructType, type);
        return llvm_struct_type(ctx, struct_ty);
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

static LLVMValueRef llvm_value(struct LLVMModule *ctx, struct MirValue *base)
{
    switch (base->kind) {
    case IR_VALUE_ZERO: {
        LLVMTypeRef type = llvm_type(ctx, base->type);
        return LLVMConstNull(type);
    }

    case IR_VALUE_GLOBAL: {
        auto value = container_of(base, struct MirGlobalValue, value);
        return ptr_entry_lookup(&ctx->globals, value->global);
    }

    case IR_VALUE_FUNCTION: {
        auto value = container_of(base, struct MirFunctionValue, value);
        return ptr_entry_lookup(&ctx->functions, value->function);
    }

    case IR_VALUE_STRING: {
        auto string = container_of(base, struct MirStringValue, value);
        return LLVMConstStringInContext2(ctx->context, string->string.data, string->string.size, false);
    }

    case IR_VALUE_ICONST: {
        auto value = container_of(base, struct MirIntegerValue, value);
        LLVMTypeRef type = llvm_type(ctx, base->type);
        return llvm_mpi(type, value->number);
    }

    case IR_VALUE_FCONST: {
        auto value = container_of(base, struct MirFloatValue, value);
        LLVMTypeRef type = llvm_type(ctx, base->type);
        return LLVMConstReal(type, value->number);
    }

    case IR_VALUE_ARRAY: {
        auto value = container_of(base, struct MirArrayValue, value);
        auto array_ty = container_of(value->type, struct MirArrayType, type);

        size_t num_elems = array_ty->num_elems;
        LLVMValueRef *elems = arena_bump(&ctx->arena, num_elems * sizeof(*elems));
        for (size_t i = 0; i < num_elems; i++) {
            elems[i] = llvm_value(ctx, value->elems[i]);
        }

        LLVMTypeRef type = llvm_type(ctx, array_ty->elem);
        return LLVMConstArray(type, elems, num_elems);
    }

    case IR_VALUE_STRUCT: {
        auto value = container_of(base, struct MirStructValue, value);
        auto struct_ty = container_of(value->type, struct MirStructType, type);

        size_t num_fields = struct_ty->num_fields;
        LLVMValueRef *fields = arena_bump(&ctx->arena, num_fields * sizeof(*fields));
        for (size_t i = 0; i < num_fields; i++) {
            fields[i] = llvm_value(ctx, value->fields[i]);
        }

        LLVMTypeRef type = llvm_type(ctx, base->type);
        return LLVMConstNamedStruct(type, fields, num_fields);
    }

    case IR_VALUE_INST: {
        auto value = container_of(base, struct MirInstValue, value);
        return ptr_entry_lookup(&ctx->values, value->inst);
    }

    case IR_VALUE_BLOCK_PARAM: {
        auto value = container_of(base, struct MirParamValue, value);
        return ptr_entry_lookup(&ctx->values, value);
    }
    }
}

static LLVMValueRef llvm_build_addr(struct LLVMBuilder *ctx, LLVMValueRef ptr, u64 offset)
{
    if (offset == 0)
        return ptr;

    struct LLVMModule *module = ctx->module;
    LLVMTypeRef ty_i8 = LLVMInt8TypeInContext(module->context);
    LLVMTypeRef ty_i64 = LLVMInt64TypeInContext(module->context);

    LLVMValueRef step = LLVMConstInt(ty_i64, offset, false);
    return LLVMBuildInBoundsGEP2(ctx->builder, ty_i8, ptr, &step, 1, "");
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
    struct LLVMModule *module = ctx->module;
    LLVMBasicBlockRef entry = llvm_block(ctx, ctx->entry);

    LLVMValueRef insert;
    if (ctx->alloca) {
        insert = LLVMGetNextInstruction(ctx->alloca);
    } else {
        insert = LLVMGetFirstInstruction(entry);
    }

    LLVMBasicBlockRef current = LLVMGetInsertBlock(ctx->builder);
    if (insert) {
        LLVMPositionBuilderBefore(ctx->builder, insert);
    } else {
        LLVMPositionBuilderAtEnd(ctx->builder, entry);
    }

    LLVMValueRef value = LLVMBuildAlloca(ctx->builder, llvm_type(module, type), "");
    LLVMSetAlignment(value, align);

    ctx->alloca = value;
    LLVMPositionBuilderAtEnd(ctx->builder, current);

    return value;
}

static inline LLVMAttributeRef llvm_enum_attr(LLVMContextRef ctx, const char *name, uint64_t value)
{
    unsigned kind = LLVMGetEnumAttributeKindForName(name, strlen(name));
    return LLVMCreateEnumAttribute(ctx, kind, value);
}

static inline LLVMAttributeRef llvm_type_attr(LLVMContextRef ctx, const char *name, LLVMTypeRef type)
{
    unsigned kind = LLVMGetEnumAttributeKindForName(name, strlen(name));
    return LLVMCreateTypeAttribute(ctx, kind, type);
}

static void llvm_signature_attrs(struct LLVMModule *ctx, LLVMValueRef value, struct MirSignature *signature)
{
    static const char *ext_names[] = {
        [IR_EXT_NONE] = nullptr,
        [IR_EXT_SIGN] = "signext",
        [IR_EXT_ZERO] = "zeroext",
    };

    bool is_function = (LLVMGetValueKind(value) == LLVMFunctionValueKind);
    auto set_attr = is_function ? LLVMAddAttributeAtIndex : LLVMAddCallSiteAttribute;

    if (signature->noreturn)
        set_attr(value, LLVMAttributeFunctionIndex, llvm_enum_attr(ctx->context, "noreturn", 0));

    if (ext_names[signature->return_ext])
        set_attr(value, LLVMAttributeReturnIndex, llvm_enum_attr(ctx->context, ext_names[signature->return_ext], 0));

    unsigned index = 1;
    struct MirSignatureParam *it;
    list_for_each_entry (it, &signature->params, node) {
        LLVMTypeRef type = llvm_type(ctx, it->type);
        unsigned align = mir_type_alignof(ctx->mir_module, it->type);

        switch (it->param) {
        case IR_PARAM_NONE:
            break;

        case IR_PARAM_SRET: {
            set_attr(value, index, llvm_enum_attr(ctx->context, "dead_on_unwind", 0));
            if (is_function)
                set_attr(value, index, llvm_enum_attr(ctx->context, "noalias", 0));
            set_attr(value, index, llvm_enum_attr(ctx->context, "writable", 0));
            set_attr(value, index, llvm_type_attr(ctx->context, "sret", type));
            set_attr(value, index, llvm_enum_attr(ctx->context, "align", align));
            break;
        }

        case IR_PARAM_BYVAL: {
            set_attr(value, index, llvm_type_attr(ctx->context, "byval", type));
            set_attr(value, index, llvm_enum_attr(ctx->context, "align", align));
            break;
        }

        case IR_PARAM_DEAD_ON_RETURN:
            set_attr(value, index, llvm_enum_attr(ctx->context, "dead_on_return", 0));
            break;

        default:
            unreachable();
        }

        if (it->noundef)
            set_attr(value, index, llvm_enum_attr(ctx->context, "noundef", 0));

        if (ext_names[it->extend])
            set_attr(value, index, llvm_enum_attr(ctx->context, ext_names[it->extend], 0));

        index++;
    }
}

static LLVMValueRef llvm_build_call(struct LLVMBuilder *ctx, struct MirSignature *signature, LLVMValueRef callee,
                                    struct MirValue *values[])
{
    struct LLVMModule *module = ctx->module;

    size_t num_args = signature->num_params;
    LLVMValueRef *args = arena_bump(&ctx->arena, num_args * sizeof(*args));
    for (size_t i = 0; i < num_args; i++) {
        args[i] = llvm_value(ctx->module, values[i]);
    }

    LLVMTypeRef func_ty = llvm_signature_type(module, signature);
    LLVMValueRef call = LLVMBuildCall2(ctx->builder, func_ty, callee, args, num_args, "");
    llvm_signature_attrs(module, call, signature);
    return call;
}

static LLVMValueRef llvm_emit_br(struct LLVMBuilder *ctx, struct BrInst *inst)
{
    return LLVMBuildBr(ctx->builder, llvm_block(ctx, inst->block));
}

static LLVMValueRef llvm_emit_brif(struct LLVMBuilder *ctx, struct BrIfInst *inst)
{
    return LLVMBuildCondBr(ctx->builder, llvm_value(ctx->module, inst->cond), llvm_block(ctx, inst->true_block),
                           llvm_block(ctx, inst->false_block));
}

static LLVMValueRef llvm_emit_switch(struct LLVMBuilder *ctx, struct SwitchInst *inst)
{
    LLVMValueRef cond = llvm_value(ctx->module, inst->cond);
    LLVMTypeRef type = llvm_type(ctx->module, inst->cond->type);

    size_t num_cases = list_count_nodes(&inst->cases);
    LLVMValueRef value = LLVMBuildSwitch(ctx->builder, cond, llvm_block(ctx, inst->default_block), num_cases);

    struct SwitchCase *it;
    list_for_each_entry (it, &inst->cases, node) {
        LLVMAddCase(value, llvm_mpi(type, it->value), llvm_block(ctx, it->block));
    }

    return value;
}

static LLVMValueRef llvm_emit_store(struct LLVMBuilder *ctx, struct StoreInst *inst)
{
    LLVMValueRef addr = llvm_build_addr(ctx, llvm_value(ctx->module, inst->ptr), inst->offset);
    LLVMValueRef value = LLVMBuildStore(ctx->builder, llvm_value(ctx->module, inst->src), addr);
    LLVMSetAlignment(value, inst->align);
    return value;
}

static LLVMValueRef llvm_emit_memcpy(struct LLVMBuilder *ctx, struct MemCpyInst *inst)
{
    return LLVMBuildMemCpy(ctx->builder, llvm_value(ctx->module, inst->dest), inst->align,
                           llvm_value(ctx->module, inst->src), inst->align, llvm_value(ctx->module, inst->len));
}

static LLVMValueRef llvm_emit_memset(struct LLVMBuilder *ctx, struct MemSetInst *inst)
{
    return LLVMBuildMemSet(ctx->builder, llvm_value(ctx->module, inst->dest), llvm_value(ctx->module, inst->value),
                           llvm_value(ctx->module, inst->len), inst->align);
}

static LLVMValueRef llvm_emit_return(struct LLVMBuilder *ctx, struct ReturnInst *inst)
{
    if (inst->result)
        return LLVMBuildRet(ctx->builder, llvm_value(ctx->module, inst->result));

    return LLVMBuildRetVoid(ctx->builder);
}

static LLVMValueRef llvm_emit_va(struct LLVMBuilder *ctx, struct VAInst *inst)
{
    const char *name = (inst->kind == IR_INST_VA_START) ? "llvm.va_start" : "llvm.va_end";
    LLVMValueRef arg = llvm_value(ctx->module, inst->ptr);
    LLVMTypeRef ty_ptr = LLVMPointerTypeInContext(ctx->module->context, 0);
    return llvm_build_intrinsic(ctx, name, &ty_ptr, 1, &arg, 1);
}

static LLVMValueRef llvm_emit_va_copy(struct LLVMBuilder *ctx, struct VACopyInst *inst)
{
    LLVMValueRef args[2] = {
        llvm_value(ctx->module, inst->dest),
        llvm_value(ctx->module, inst->src),
    };

    LLVMTypeRef ty_ptr = LLVMPointerTypeInContext(ctx->module->context, 0);
    return llvm_build_intrinsic(ctx, "llvm.va_copy", &ty_ptr, 1, args, 2);
}

static inline bool mir_type_is_aggregate(struct MirType *type)
{
    return type->kind == IR_TYPE_ARRAY || type->kind == IR_TYPE_STRUCT;
}

static LLVMValueRef llvm_emit_va_arg(struct LLVMBuilder *ctx, struct VAArgInst *inst, struct MirInst **next)
{
    struct MirModule *module = ctx->module->mir_module;
    if (target_apple_aarch64(module->target) && !mir_type_is_aggregate(inst->type)) {
        LLVMTypeRef type = llvm_type(ctx->module, inst->type);
        LLVMValueRef va_arg = LLVMBuildVAArg(ctx->builder, llvm_value(ctx->module, inst->ptr), type, "");

        size_t align = mir_type_alignof(ctx->module->mir_module, inst->type);
        LLVMValueRef alloca = llvm_build_alloca(ctx, inst->type, align);

        LLVMValueRef store = LLVMBuildStore(ctx->builder, va_arg, alloca);
        LLVMSetAlignment(store, align);

        LLVMValueRef load = LLVMBuildLoad2(ctx->builder, type, alloca, "");
        LLVMSetAlignment(load, align);
        return load;
    }

    *next = mir_decay_va_arg(&ctx->mir_builder, inst);
    return nullptr;
}

static LLVMValueRef llvm_emit_load(struct LLVMBuilder *ctx, struct LoadInst *inst)
{
    LLVMValueRef addr = llvm_build_addr(ctx, llvm_value(ctx->module, inst->ptr), inst->offset);
    LLVMValueRef value = LLVMBuildLoad2(ctx->builder, llvm_type(ctx->module, inst->type), addr, "");
    LLVMSetAlignment(value, inst->align);
    return value;
}

static LLVMValueRef llvm_build_gep(struct LLVMBuilder *ctx, struct MirType *type, struct MirValue *ptr,
                                   unsigned num_indices, LLVMValueRef indices[], bool nuw)
{
    return LLVMBuildGEPWithNoWrapFlags(ctx->builder, llvm_type(ctx->module, type), llvm_value(ctx->module, ptr),
                                       indices, num_indices, "",
                                       nuw ? LLVMGEPFlagNUW | LLVMGEPFlagInBounds : LLVMGEPFlagInBounds);
}

static LLVMValueRef llvm_emit_gep(struct LLVMBuilder *ctx, struct GepInst *inst)
{
    LLVMValueRef index = llvm_value(ctx->module, inst->index);
    return llvm_build_gep(ctx, inst->type, inst->ptr, 1, &index, inst->nuw);
}

static LLVMValueRef llvm_emit_array_gep(struct LLVMBuilder *ctx, struct ArrayGepInst *inst)
{
    LLVMTypeRef ty_i64 = LLVMInt64TypeInContext(ctx->module->context);
    LLVMValueRef indices[] = {
        LLVMConstInt(ty_i64, 0, false),
        llvm_value(ctx->module, inst->index),
    };
    return llvm_build_gep(ctx, &inst->type->type, inst->ptr, 2, indices, inst->nuw);
}

static LLVMValueRef llvm_emit_struct_gep(struct LLVMBuilder *ctx, struct StructGepInst *inst)
{
    LLVMTypeRef ty_i32 = LLVMInt32TypeInContext(ctx->module->context);
    LLVMValueRef indices[] = {
        LLVMConstInt(ty_i32, 0, false),
        LLVMConstInt(ty_i32, inst->index, false),
    };
    return llvm_build_gep(ctx, &inst->type->type, inst->ptr, 2, indices, inst->nuw);
}

static LLVMValueRef llvm_emit_unary(struct LLVMBuilder *ctx, struct UnaryInst *inst)
{
    LLVMValueRef value = llvm_value(ctx->module, inst->value);

    switch (inst->kind) {
    case IR_INST_BNOT:
        return LLVMBuildNot(ctx->builder, value, "");

    case IR_INST_FNEG:
        return LLVMBuildFNeg(ctx->builder, value, "");

    case IR_INST_INEG: {
        LLVMValueRef result = LLVMBuildNeg(ctx->builder, value, "");
        LLVMSetNSW(result, inst->nsw);
        return result;
    }

    case IR_INST_CTLZ:
    case IR_INST_CTTZ: {
        const char *name = (inst->kind == IR_INST_CTLZ) ? "llvm.ctlz" : "llvm.cttz";
        LLVMTypeRef type = LLVMTypeOf(value);
        LLVMValueRef args[2] = {
            value,
            LLVMConstInt(LLVMInt1TypeInContext(ctx->module->context), false, false),
        };
        return llvm_build_intrinsic(ctx, name, &type, 1, args, 2);
    }

    default:
        unreachable();
    }
}

static LLVMValueRef llvm_emit_binary(struct LLVMBuilder *ctx, struct BinaryInst *inst)
{
    LLVMValueRef lhs = llvm_value(ctx->module, inst->lhs);
    LLVMValueRef rhs = llvm_value(ctx->module, inst->rhs);

    switch (inst->kind) {
    case IR_INST_FADD:
        return LLVMBuildBinOp(ctx->builder, LLVMFAdd, lhs, rhs, "");
    case IR_INST_FSUB:
        return LLVMBuildBinOp(ctx->builder, LLVMFSub, lhs, rhs, "");
    case IR_INST_FMUL:
        return LLVMBuildBinOp(ctx->builder, LLVMFMul, lhs, rhs, "");
    case IR_INST_FDIV:
        return LLVMBuildBinOp(ctx->builder, LLVMFDiv, lhs, rhs, "");

    case IR_INST_IADD: {
        LLVMValueRef result = LLVMBuildBinOp(ctx->builder, LLVMAdd, lhs, rhs, "");
        LLVMSetNSW(result, inst->nsw);
        return result;
    }

    case IR_INST_ISUB: {
        LLVMValueRef result = LLVMBuildBinOp(ctx->builder, LLVMSub, lhs, rhs, "");
        LLVMSetNSW(result, inst->nsw);
        return result;
    }

    case IR_INST_IMUL: {
        LLVMValueRef result = LLVMBuildBinOp(ctx->builder, LLVMMul, lhs, rhs, "");
        LLVMSetNSW(result, inst->nsw);
        return result;
    }

    case IR_INST_SDIV: {
        LLVMValueRef result = LLVMBuildBinOp(ctx->builder, LLVMSDiv, lhs, rhs, "");
        LLVMSetExact(result, inst->nsw);
        return result;
    }

    case IR_INST_UDIV: {
        LLVMValueRef result = LLVMBuildBinOp(ctx->builder, LLVMUDiv, lhs, rhs, "");
        LLVMSetExact(result, inst->nsw);
        return result;
    }

    case IR_INST_SREM:
        return LLVMBuildBinOp(ctx->builder, LLVMSRem, lhs, rhs, "");
    case IR_INST_UREM:
        return LLVMBuildBinOp(ctx->builder, LLVMURem, lhs, rhs, "");
    case IR_INST_AND:
        return LLVMBuildBinOp(ctx->builder, LLVMAnd, lhs, rhs, "");

    case IR_INST_OR: {
        LLVMValueRef result = LLVMBuildBinOp(ctx->builder, LLVMOr, lhs, rhs, "");
        LLVMSetIsDisjoint(result, inst->nsw);
        return result;
    }

    case IR_INST_XOR:
        return LLVMBuildBinOp(ctx->builder, LLVMXor, lhs, rhs, "");

    case IR_INST_SHL: {
        LLVMValueRef result = LLVMBuildBinOp(ctx->builder, LLVMShl, lhs, rhs, "");
        LLVMSetNSW(result, inst->nsw);
        return result;
    }

    case IR_INST_LSHR: {
        LLVMValueRef result = LLVMBuildBinOp(ctx->builder, LLVMLShr, lhs, rhs, "");
        LLVMSetExact(result, inst->nsw);
        return result;
    }

    case IR_INST_ASHR: {
        LLVMValueRef result = LLVMBuildBinOp(ctx->builder, LLVMAShr, lhs, rhs, "");
        LLVMSetExact(result, inst->nsw);
        return result;
    }

    case IR_INST_FCMP_OEQ:
        return LLVMBuildFCmp(ctx->builder, LLVMRealOEQ, lhs, rhs, "");
    case IR_INST_FCMP_ONE:
        return LLVMBuildFCmp(ctx->builder, LLVMRealONE, lhs, rhs, "");
    case IR_INST_FCMP_OGT:
        return LLVMBuildFCmp(ctx->builder, LLVMRealOGT, lhs, rhs, "");
    case IR_INST_FCMP_OGE:
        return LLVMBuildFCmp(ctx->builder, LLVMRealOGE, lhs, rhs, "");
    case IR_INST_FCMP_OLT:
        return LLVMBuildFCmp(ctx->builder, LLVMRealOLT, lhs, rhs, "");
    case IR_INST_FCMP_OLE:
        return LLVMBuildFCmp(ctx->builder, LLVMRealOLE, lhs, rhs, "");
    case IR_INST_FCMP_UEQ:
        return LLVMBuildFCmp(ctx->builder, LLVMRealUEQ, lhs, rhs, "");
    case IR_INST_FCMP_UNE:
        return LLVMBuildFCmp(ctx->builder, LLVMRealUNE, lhs, rhs, "");
    case IR_INST_FCMP_UGT:
        return LLVMBuildFCmp(ctx->builder, LLVMRealUGT, lhs, rhs, "");
    case IR_INST_FCMP_UGE:
        return LLVMBuildFCmp(ctx->builder, LLVMRealUGE, lhs, rhs, "");
    case IR_INST_FCMP_ULT:
        return LLVMBuildFCmp(ctx->builder, LLVMRealULT, lhs, rhs, "");
    case IR_INST_FCMP_ULE:
        return LLVMBuildFCmp(ctx->builder, LLVMRealULE, lhs, rhs, "");

    case IR_INST_ICMP_EQ:
        return LLVMBuildICmp(ctx->builder, LLVMIntEQ, lhs, rhs, "");
    case IR_INST_ICMP_NE:
        return LLVMBuildICmp(ctx->builder, LLVMIntNE, lhs, rhs, "");
    case IR_INST_ICMP_SGT:
        return LLVMBuildICmp(ctx->builder, LLVMIntSGT, lhs, rhs, "");
    case IR_INST_ICMP_SGE:
        return LLVMBuildICmp(ctx->builder, LLVMIntSGE, lhs, rhs, "");
    case IR_INST_ICMP_SLT:
        return LLVMBuildICmp(ctx->builder, LLVMIntSLT, lhs, rhs, "");
    case IR_INST_ICMP_SLE:
        return LLVMBuildICmp(ctx->builder, LLVMIntSLE, lhs, rhs, "");
    case IR_INST_ICMP_UGT:
        return LLVMBuildICmp(ctx->builder, LLVMIntUGT, lhs, rhs, "");
    case IR_INST_ICMP_UGE:
        return LLVMBuildICmp(ctx->builder, LLVMIntUGE, lhs, rhs, "");
    case IR_INST_ICMP_ULT:
        return LLVMBuildICmp(ctx->builder, LLVMIntULT, lhs, rhs, "");
    case IR_INST_ICMP_ULE:
        return LLVMBuildICmp(ctx->builder, LLVMIntULE, lhs, rhs, "");

    default:
        unreachable();
    }
}

static LLVMValueRef llvm_emit_cast(struct LLVMBuilder *ctx, struct CastInst *inst)
{
    struct LLVMModule *module = ctx->module;
    LLVMTypeRef type = llvm_type(module, inst->type);
    LLVMValueRef value = llvm_value(ctx->module, inst->value);

    switch (inst->kind) {
    case IR_INST_IREDUCE: {
        LLVMValueRef result = LLVMBuildTrunc(ctx->builder, value, type, "");
        LLVMSetNSW(result, inst->nsw);
        return result;
    }
    case IR_INST_SEXTEND:
        return LLVMBuildSExt(ctx->builder, value, type, "");
    case IR_INST_UEXTEND:
        return LLVMBuildZExt(ctx->builder, value, type, "");
    case IR_INST_FCVT_FROM_SINT:
        return LLVMBuildSIToFP(ctx->builder, value, type, "");
    case IR_INST_FCVT_FROM_UINT:
        return LLVMBuildUIToFP(ctx->builder, value, type, "");
    case IR_INST_FCVT_TO_SINT:
        return LLVMBuildFPToSI(ctx->builder, value, type, "");
    case IR_INST_FCVT_TO_UINT:
        return LLVMBuildFPToUI(ctx->builder, value, type, "");
    case IR_INST_FPROMOTE:
        return LLVMBuildFPExt(ctx->builder, value, type, "");
    case IR_INST_FDEMOTE:
        return LLVMBuildFPTrunc(ctx->builder, value, type, "");
    case IR_INST_REINTERPRET:
        return LLVMBuildBitCast(ctx->builder, value, type, "");
    case IR_INST_PTR_TO_INT:
        return LLVMBuildPtrToInt(ctx->builder, value, type, "");
    case IR_INST_INT_TO_PTR:
        return LLVMBuildIntToPtr(ctx->builder, value, type, "");
    default:
        unreachable();
    }
}

static LLVMValueRef llvm_emit_call(struct LLVMBuilder *ctx, struct CallInst *inst)
{
    return llvm_build_call(ctx, inst->signature, llvm_value(ctx->module, inst->callee), inst->args);
}

static LLVMValueRef llvm_emit_object_size(struct LLVMBuilder *ctx, struct ObjectSizeInst *inst)
{
    LLVMTypeRef ty_i1 = LLVMInt1TypeInContext(ctx->module->context);
    LLVMTypeRef ty_i64 = LLVMInt64TypeInContext(ctx->module->context);

    LLVMValueRef args[4] = {
        llvm_value(ctx->module, inst->ptr),
        LLVMConstInt(ty_i1, inst->min, false),
        LLVMConstInt(ty_i1, inst->null_unknown, false),
        LLVMConstInt(ty_i1, inst->dynamic, false),
    };

    LLVMTypeRef types[2] = {ty_i64, LLVMTypeOf(args[0])};
    return llvm_build_intrinsic(ctx, "llvm.objectsize", types, 2, args, 4);
}

static LLVMValueRef llvm_emit_select(struct LLVMBuilder *ctx, struct SelectInst *inst)
{
    return LLVMBuildSelect(ctx->builder, llvm_value(ctx->module, inst->cond), llvm_value(ctx->module, inst->true_value),
                           llvm_value(ctx->module, inst->false_value), "");
}

static LLVMValueRef llvm_emit_ptrmask(struct LLVMBuilder *ctx, struct PtrMaskInst *inst)
{
    struct LLVMModule *module = ctx->module;
    LLVMTypeRef ty_ptr = LLVMPointerTypeInContext(module->context, 0);
    LLVMTypeRef ty_i64 = LLVMInt64TypeInContext(module->context);

    LLVMValueRef args[2] = {
        llvm_value(ctx->module, inst->ptr),
        llvm_value(ctx->module, inst->mask),
    };

    LLVMTypeRef types[2] = {ty_ptr, ty_i64};
    return llvm_build_intrinsic(ctx, "llvm.ptrmask", types, 2, args, 2);
}

static LLVMValueRef llvm_emit_fmuladd(struct LLVMBuilder *ctx, struct FMulAddInst *inst)
{
    LLVMValueRef args[3] = {
        llvm_value(ctx->module, inst->lhs),
        llvm_value(ctx->module, inst->mul),
        llvm_value(ctx->module, inst->add),
    };

    LLVMTypeRef type = LLVMTypeOf(args[0]);
    return llvm_build_intrinsic(ctx, "llvm.fmuladd", &type, 1, args, 3);
}

static LLVMValueRef llvm_emit_inst(struct LLVMBuilder *ctx, struct MirInst *inst, struct MirInst **next)
{
    switch (inst->kind) {
    case IR_INST_ALLOCA: {
        auto alloca = container_of(inst, struct AllocaInst, inst);
        return llvm_build_alloca(ctx, alloca->mem_type, alloca->align);
    }

    case IR_INST_LOAD:
        return llvm_emit_load(ctx, container_of(inst, struct LoadInst, inst));

    case IR_INST_STORE:
        return llvm_emit_store(ctx, container_of(inst, struct StoreInst, inst));

    case IR_INST_BR:
        return llvm_emit_br(ctx, container_of(inst, struct BrInst, inst));

    case IR_INST_BRIF:
        return llvm_emit_brif(ctx, container_of(inst, struct BrIfInst, inst));

    case IR_INST_SWITCH:
        return llvm_emit_switch(ctx, container_of(inst, struct SwitchInst, inst));

    case IR_INST_RETURN:
        return llvm_emit_return(ctx, container_of(inst, struct ReturnInst, inst));

    case IR_INST_UNREACHABLE:
        return LLVMBuildUnreachable(ctx->builder);

    case IR_INST_MEMCPY:
        return llvm_emit_memcpy(ctx, container_of(inst, struct MemCpyInst, inst));

    case IR_INST_MEMSET:
        return llvm_emit_memset(ctx, container_of(inst, struct MemSetInst, inst));

    case IR_INST_VA_START:
    case IR_INST_VA_END:
        return llvm_emit_va(ctx, container_of(inst, struct VAInst, inst));

    case IR_INST_VA_COPY:
        return llvm_emit_va_copy(ctx, container_of(inst, struct VACopyInst, inst));

    case IR_INST_VA_ARG:
        return llvm_emit_va_arg(ctx, container_of(inst, struct VAArgInst, inst), next);

    case IR_INST_GEP:
        return llvm_emit_gep(ctx, container_of(inst, struct GepInst, inst));

    case IR_INST_ARRAY_GEP:
        return llvm_emit_array_gep(ctx, container_of(inst, struct ArrayGepInst, inst));

    case IR_INST_STRUCT_GEP:
        return llvm_emit_struct_gep(ctx, container_of(inst, struct StructGepInst, inst));

    case IR_INST_PTRMASK:
        return llvm_emit_ptrmask(ctx, container_of(inst, struct PtrMaskInst, inst));

    case IR_INST_CALL:
        return llvm_emit_call(ctx, container_of(inst, struct CallInst, inst));

    case IR_INST_OBJECT_SIZE:
        return llvm_emit_object_size(ctx, container_of(inst, struct ObjectSizeInst, inst));

    case IR_INST_FADD:
    case IR_INST_FSUB:
    case IR_INST_FMUL:
    case IR_INST_FDIV:
    case IR_INST_IADD:
    case IR_INST_ISUB:
    case IR_INST_IMUL:
    case IR_INST_SDIV:
    case IR_INST_UDIV:
    case IR_INST_SREM:
    case IR_INST_UREM:
    case IR_INST_AND:
    case IR_INST_OR:
    case IR_INST_XOR:
    case IR_INST_SHL:
    case IR_INST_LSHR:
    case IR_INST_ASHR:
    case IR_INST_FCMP_OEQ:
    case IR_INST_FCMP_ONE:
    case IR_INST_FCMP_OGT:
    case IR_INST_FCMP_OGE:
    case IR_INST_FCMP_OLT:
    case IR_INST_FCMP_OLE:
    case IR_INST_FCMP_UEQ:
    case IR_INST_FCMP_UNE:
    case IR_INST_FCMP_UGT:
    case IR_INST_FCMP_UGE:
    case IR_INST_FCMP_ULT:
    case IR_INST_FCMP_ULE:
    case IR_INST_ICMP_EQ:
    case IR_INST_ICMP_NE:
    case IR_INST_ICMP_SGT:
    case IR_INST_ICMP_SGE:
    case IR_INST_ICMP_SLT:
    case IR_INST_ICMP_SLE:
    case IR_INST_ICMP_UGT:
    case IR_INST_ICMP_UGE:
    case IR_INST_ICMP_ULT:
    case IR_INST_ICMP_ULE:
        return llvm_emit_binary(ctx, container_of(inst, struct BinaryInst, inst));

    case IR_INST_FNEG:
    case IR_INST_INEG:
    case IR_INST_BNOT:
    case IR_INST_CTLZ:
    case IR_INST_CTTZ:
        return llvm_emit_unary(ctx, container_of(inst, struct UnaryInst, inst));

    case IR_INST_IREDUCE:
    case IR_INST_SEXTEND:
    case IR_INST_UEXTEND:
    case IR_INST_FCVT_FROM_SINT:
    case IR_INST_FCVT_FROM_UINT:
    case IR_INST_FCVT_TO_SINT:
    case IR_INST_FCVT_TO_UINT:
    case IR_INST_FPROMOTE:
    case IR_INST_FDEMOTE:
    case IR_INST_REINTERPRET:
    case IR_INST_PTR_TO_INT:
    case IR_INST_INT_TO_PTR:
        return llvm_emit_cast(ctx, container_of(inst, struct CastInst, inst));

    case IR_INST_SELECT:
        return llvm_emit_select(ctx, container_of(inst, struct SelectInst, inst));

    case IR_INST_FMULADD:
        return llvm_emit_fmuladd(ctx, container_of(inst, struct FMulAddInst, inst));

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

    if (block == ctx->entry) {
        size_t param_idx = 0;
        struct MirParamValue *it;
        list_for_each_entry (it, &block->params, node) {
            LLVMValueRef param = LLVMGetParam(ctx->function, param_idx++);
            ptr_entry_put(&ctx->module->arena, &ctx->module->values, it, param);
        }

        return new;
    } else {
        LLVMBasicBlockRef current = LLVMGetInsertBlock(ctx->builder);
        LLVMPositionBuilderAtEnd(ctx->builder, new);

        struct MirParamValue *it;
        list_for_each_entry (it, &block->params, node) {
            LLVMValueRef phi = LLVMBuildPhi(ctx->builder, llvm_type(ctx->module, it->type), "");
            ptr_entry_put(&ctx->module->arena, &ctx->module->values, it, phi);
        }

        LLVMPositionBuilderAtEnd(ctx->builder, current);
        return new;
    }
}

static void llvm_block_complete(struct LLVMBuilder *builder, struct MirBlock *block)
{
    struct MirBlockPred *pred;
    list_for_each_entry (pred, &block->preds, node) {
        size_t index = 0;
        LLVMBasicBlockRef incoming = llvm_block(builder, pred->block);

        struct MirParamValue *param;
        list_for_each_entry (param, &block->params, node) {
            LLVMValueRef phi = llvm_value(builder->module, &param->value);
            LLVMValueRef value = llvm_value(builder->module, pred->args[index++]);
            LLVMAddIncoming(phi, &value, &incoming, 1);
        }
    }
}

static void llvm_declare_globals(struct LLVMModule *ctx, struct MirModule *module)
{
    struct MirGlobal *it;
    list_for_each_entry (it, &module->globals, node) {
        const char *name = it->mangling ? fcc_aprintf(&ctx->arena, "\001%s", it->name) : it->name;

        LLVMTypeRef type = llvm_type(ctx, it->type);
        LLVMValueRef global = LLVMAddGlobal(ctx->module, type, name);
        ptr_entry_put(&ctx->arena, &ctx->globals, it, global);

        unsigned align = mir_type_alignof(ctx->mir_module, it->type);
        LLVMSetLinkage(global, llvm_linkage(it->linkage));
        LLVMSetAlignment(global, align);
        LLVMSetGlobalConstant(global, it->is_const);
    }
}

static void llvm_emit_globals(struct LLVMModule *ctx, struct MirModule *module)
{
    struct MirGlobal *it;
    list_for_each_entry (it, &module->globals, node) {
        if (it->init) {
            LLVMValueRef global = ptr_entry_lookup(&ctx->globals, it);
            LLVMSetInitializer(global, llvm_value(ctx, it->init));
        }
    }
}

static void llvm_declare_functions(struct LLVMModule *ctx, struct MirModule *module)
{
    struct MirFunction *fn;
    list_for_each_entry (fn, &module->functions, node) {
        const char *name = fn->mangling ? fcc_aprintf(&ctx->arena, "\001%s", fn->name) : fn->name;

        LLVMTypeRef type = llvm_signature_type(ctx, fn->signature);
        LLVMValueRef func = LLVMAddFunction(ctx->module, name, type);
        LLVMSetLinkage(func, llvm_linkage(fn->linkage));
        llvm_signature_attrs(ctx, func, fn->signature);
        ptr_entry_put(&ctx->arena, &ctx->functions, fn, func);
    }
}

static void llvm_emit_functions(struct LLVMModule *ctx, struct MirModule *module)
{
    struct MirFunction *fn;
    list_for_each_entry (fn, &module->functions, node) {
        if (list_empty(&fn->blocks))
            continue;

        struct LLVMBuilder builder;
        llvm_builder_init(&builder, ctx, fn);

        struct MirBlock *block;
        list_for_each_entry (block, &fn->blocks, node) {
            llvm_builder_append(&builder, block);

            struct MirInst *inst, *next;
            list_for_each_entry_safe (inst, next, &block->insts, node) {
                LLVMValueRef value = llvm_emit_inst(&builder, inst, &next);
                ptr_entry_put(&ctx->arena, &ctx->values, inst, value);
            }

            llvm_block_complete(&builder, block);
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

bool llvm_emit_ir(struct MirModule *ctx, struct driver *driver, const char *path)
{
    struct LLVMModule llvm;
    if (!llvm_module_init(&llvm, ctx, driver))
        goto err;

    if (!llvm_module_emit(&llvm, ctx, driver))
        goto err;

    char *err = nullptr;
    if (LLVMPrintModuleToFile(llvm.module, path, &err) != 0) {
        fprintf(stderr, "%s\n", err);
        LLVMDisposeMessage(err);
        goto err;
    }

    llvm_module_dispose(&llvm);
    return true;

err:
    llvm_module_dispose(&llvm);
    return false;
}

bool llvm_emit_obj(struct MirModule *ctx, struct driver *driver, const char *path)
{
    struct LLVMModule llvm;
    if (!llvm_module_init(&llvm, ctx, driver))
        goto err;

    if (!llvm_module_emit(&llvm, ctx, driver))
        goto err;

    char *err = nullptr;
    if (LLVMTargetMachineEmitToFile(llvm.machine, llvm.module, path, LLVMObjectFile, &err) != 0) {
        fprintf(stderr, "%s\n", err);
        LLVMDisposeMessage(err);
        goto err;
    }

    llvm_module_dispose(&llvm);
    return true;

err:
    llvm_module_dispose(&llvm);
    return false;
}
