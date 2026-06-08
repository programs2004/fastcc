#include "ir_llvm.h"

#include <assert.h>
#include <string.h>

#include <llvm-c/Analysis.h>
#include <llvm-c/Core.h>
#include <llvm-c/Transforms/PassBuilder.h>

struct ir_block {
    size_t num_params;
    LLVMBasicBlockRef block;
    struct ir_value *params[];
};

struct ir_signature_param {
    bool noundef;
    struct ir_type *type;
    enum ir_param_kind kind;
    enum ir_extend_kind extend;
    struct list_head node;
};

struct ir_signature {
    bool is_vararg;
    size_t num_params;
    size_t num_fixed_params;
    struct list_head params;
    struct ir_type *return_ty;
    enum ir_extend_kind return_ext;
};

static inline struct ir_type *ir_type_from(LLVMTypeRef type)
{
    return (struct ir_type *)type;
}

static inline struct ir_function *ir_function_from(LLVMValueRef value)
{
    return (struct ir_function *)value;
}

static inline struct ir_const *ir_const_from(LLVMValueRef value)
{
    return (struct ir_const *)value;
}

static inline struct ir_value *ir_value_from(LLVMValueRef value)
{
    return (struct ir_value *)value;
}

static inline LLVMTypeRef llvm_type_from(struct ir_type *type)
{
    return (LLVMTypeRef)type;
}

static inline LLVMBasicBlockRef llvm_block_from(struct ir_block *block)
{
    return block ? (LLVMBasicBlockRef)block->block : nullptr;
}

static inline LLVMValueRef llvm_const_from(struct ir_const *value)
{
    return (LLVMValueRef)value;
}

static inline LLVMValueRef llvm_value_from(struct ir_value *value)
{
    return (LLVMValueRef)value;
}

static inline LLVMValueRef llvm_global_from(struct ir_global *value)
{
    return (LLVMValueRef)value;
}

static inline LLVMValueRef llvm_function_from(struct ir_function *fn)
{
    return (LLVMValueRef)fn;
}

static inline LLVMLinkage llvm_linkage_from(enum ir_linkage linkage)
{
    switch (linkage) {
    case IR_LINKAGE_LOCAL:
        return LLVMInternalLinkage;

    case IR_LINKAGE_IMPORT:
    case IR_LINKAGE_EXPORT:
        return LLVMExternalLinkage;

    case IR_LINKAGE_INLINE:
        return LLVMAvailableExternallyLinkage;

    default:
        unreachable();
    }
}

struct llvm_module {
    union {
        struct ir_module;
        struct ir_module base;
    };

    enum opt_level level;
    struct arena arena;
    struct target *target;

    LLVMModuleRef module;
    LLVMContextRef context;
    LLVMTargetDataRef layout;
    LLVMTargetMachineRef machine;
};

struct llvm_builder {
    union {
        struct ir_builder;
        struct ir_builder base;
    };

    struct ir_module *module;
    struct ir_block *bb_current;

    LLVMBuilderRef builder;
    LLVMValueRef fn_alloca;
    LLVMValueRef fn_current;
    LLVMBasicBlockRef bb_entry;
};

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

struct ir_module *llvm_module_new(struct driver *driver, enum opt_level level)
{
    static struct ir_module_vtable llvm_module_vtable = {
        .fn_array = llvm_module_array,
        .fn_builder_new = llvm_builder_new,
        .fn_fconst = llvm_module_fconst,
        .fn_finish = llvm_module_del,
        .fn_function = llvm_module_function,
        .fn_function_addr = llvm_module_function_addr,
        .fn_global = llvm_module_global,
        .fn_global_addr = llvm_module_global_addr,
        .fn_iconst = llvm_module_iconst,
        .fn_pconst = llvm_module_pconst,
        .fn_signature_add_param = llvm_signature_add_param,
        .fn_signature_new = llvm_signature_new,
        .fn_signature_set_return = llvm_signature_set_return,
        .fn_string = llvm_module_string,
        .fn_struct = llvm_module_struct,
        .fn_type_array = llvm_module_type_array,
        .fn_type_f128 = llvm_module_type_f128,
        .fn_type_f32 = llvm_module_type_f32,
        .fn_type_f64 = llvm_module_type_f64,
        .fn_type_f80 = llvm_module_type_f80,
        .fn_type_i1 = llvm_module_type_i1,
        .fn_type_i128 = llvm_module_type_i128,
        .fn_type_i16 = llvm_module_type_i16,
        .fn_type_i32 = llvm_module_type_i32,
        .fn_type_i64 = llvm_module_type_i64,
        .fn_type_i8 = llvm_module_type_i8,
        .fn_type_ptr = llvm_module_type_ptr,
        .fn_type_struct = llvm_module_type_struct,
        .fn_write_ir = llvm_module_write_ir,
        .fn_write_obj = llvm_module_write_obj,
    };

    struct llvm_module *new = arena_bump(&driver->arena, sizeof *new);
    memset(new, 0, sizeof *new);

    new->level = level;
    new->target = &driver->target;
    new->vtable = &llvm_module_vtable;

    arena_init(&new->arena);

    LLVMInitializeAllTargetInfos();
    LLVMInitializeAllTargets();
    LLVMInitializeAllTargetMCs();
    LLVMInitializeAllAsmPrinters();
    LLVMInitializeAllAsmParsers();

    new->context = LLVMContextCreate();
    new->module = LLVMModuleCreateWithNameInContext("module", new->context);

    char *err = nullptr;
    LLVMTargetRef target = nullptr;

    const char *triple = new->target->triple;
    LLVMSetTarget(new->module, triple);

    if (LLVMGetTargetFromTriple(triple, &target, &err) != 0) {
        fcc_fprintf(stderr, "%s\n", err);
        LLVMDisposeMessage(err);
        return &new->base;
    }

    new->machine =
        LLVMCreateTargetMachine(target, triple, "", "", llvm_codegen_level(level), LLVMRelocPIC, LLVMCodeModelDefault);

    new->layout = LLVMCreateTargetDataLayout(new->machine);
    char *layout = LLVMCopyStringRepOfTargetData(new->layout);

    LLVMSetDataLayout(new->module, layout);
    LLVMDisposeMessage(layout);

    return &new->base;
}

struct ir_type *llvm_module_type_i1(struct ir_module *ctx)
{
    auto module = container_of(ctx, struct llvm_module, base);
    return ir_type_from(LLVMInt1TypeInContext(module->context));
}

struct ir_type *llvm_module_type_i8(struct ir_module *ctx)
{
    auto module = container_of(ctx, struct llvm_module, base);
    return ir_type_from(LLVMInt8TypeInContext(module->context));
}

struct ir_type *llvm_module_type_i16(struct ir_module *ctx)
{
    auto module = container_of(ctx, struct llvm_module, base);
    return ir_type_from(LLVMInt16TypeInContext(module->context));
}

struct ir_type *llvm_module_type_i32(struct ir_module *ctx)
{
    auto module = container_of(ctx, struct llvm_module, base);
    return ir_type_from(LLVMInt32TypeInContext(module->context));
}

struct ir_type *llvm_module_type_i64(struct ir_module *ctx)
{
    auto module = container_of(ctx, struct llvm_module, base);
    return ir_type_from(LLVMInt64TypeInContext(module->context));
}

struct ir_type *llvm_module_type_i128(struct ir_module *ctx)
{
    auto module = container_of(ctx, struct llvm_module, base);
    return ir_type_from(LLVMIntTypeInContext(module->context, 128));
}

struct ir_type *llvm_module_type_f32(struct ir_module *ctx)
{
    auto module = container_of(ctx, struct llvm_module, base);
    return ir_type_from(LLVMFloatTypeInContext(module->context));
}

struct ir_type *llvm_module_type_f64(struct ir_module *ctx)
{
    auto module = container_of(ctx, struct llvm_module, base);
    return ir_type_from(LLVMDoubleTypeInContext(module->context));
}

struct ir_type *llvm_module_type_f80(struct ir_module *ctx)
{
    auto module = container_of(ctx, struct llvm_module, base);
    return ir_type_from(LLVMX86FP80TypeInContext(module->context));
}

struct ir_type *llvm_module_type_f128(struct ir_module *ctx)
{
    auto module = container_of(ctx, struct llvm_module, base);
    return ir_type_from(LLVMFP128TypeInContext(module->context));
}

struct ir_type *llvm_module_type_ptr(struct ir_module *ctx)
{
    auto module = container_of(ctx, struct llvm_module, base);
    return ir_type_from(LLVMPointerTypeInContext(module->context, 0));
}

struct ir_type *llvm_module_type_array(struct ir_module *ctx, size_t num_elem, struct ir_type *elem_ty)
{
    return ir_type_from(LLVMArrayType2(llvm_type_from(elem_ty), num_elem));
}

struct ir_type *llvm_module_type_struct(struct ir_module *ctx, const char *name, size_t num_fields,
                                        struct ir_type *fields[])
{
    auto module = container_of(ctx, struct llvm_module, base);
    if (!name || name[0] == '\0')
        return ir_type_from(LLVMStructTypeInContext(module->context, (LLVMTypeRef *)fields, num_fields, false));

    LLVMTypeRef new = LLVMStructCreateNamed(LLVMGetModuleContext(module->module), name);
    if (LLVMIsOpaqueStruct(new))
        LLVMStructSetBody(new, (LLVMTypeRef *)fields, num_fields, 0);

    return ir_type_from(new);
}

struct ir_signature *llvm_signature_new(struct ir_module *ctx, bool is_vararg)
{
    auto module = container_of(ctx, struct llvm_module, base);

    struct ir_signature *new = arena_bump(&module->arena, sizeof *new);
    memset(new, 0, sizeof *new);

    new->is_vararg = is_vararg;
    INIT_LIST_HEAD(&new->params);
    return new;
}

void llvm_signature_set_return(struct ir_module *ctx, struct ir_signature *sig, struct ir_type *type,
                               enum ir_extend_kind extend)
{
    sig->return_ty = type;
    sig->return_ext = extend;
}

void llvm_signature_add_param(struct ir_module *ctx, struct ir_signature *sig, struct ir_type *type,
                              enum ir_param_kind kind, enum ir_extend_kind extend, bool noundef, bool is_variadic)
{
    auto module = container_of(ctx, struct llvm_module, base);

    struct ir_signature_param *new = arena_bump(&module->arena, sizeof *new);
    *new = (struct ir_signature_param){
        .type = type,
        .kind = kind,
        .extend = extend,
        .noundef = noundef,
    };

    sig->num_params++;
    sig->num_fixed_params += !is_variadic;
    list_add_tail(&new->node, &sig->params);
}

static LLVMTypeRef llvm_signature_typeof(struct llvm_module *module, struct ir_signature *sig)
{
    size_t params_idx = 0;
    LLVMTypeRef *params = arena_bump(&module->arena, sig->num_fixed_params * sizeof(*params));

    struct ir_signature_param *it;
    list_for_each_entry (it, &sig->params, node) {
        if (params_idx >= sig->num_fixed_params)
            break;

        if (it->kind == IR_PARAM_NONE) {
            params[params_idx++] = llvm_type_from(it->type);
        } else {
            params[params_idx++] = LLVMPointerTypeInContext(module->context, 0);
        }
    }

    LLVMTypeRef return_ty = sig->return_ty ? llvm_type_from(sig->return_ty) : LLVMVoidTypeInContext(module->context);
    return LLVMFunctionType(return_ty, params, sig->num_fixed_params, sig->is_vararg);
}

static inline void llvm_add_param_attr(LLVMValueRef value, unsigned index, LLVMAttributeRef attr, bool is_call)
{
    if (is_call) {
        LLVMAddCallSiteAttribute(value, index, attr);
    } else {
        LLVMAddAttributeAtIndex(value, index, attr);
    }
}

static void llvm_add_ext_attr(struct llvm_module *module, LLVMValueRef value, unsigned index,
                              enum ir_extend_kind extend, bool is_call)
{
    const char *name;
    switch (extend) {
    case IR_EXT_NONE:
        return;

    case IR_EXT_SIGN:
        name = "signext";
        break;

    case IR_EXT_ZERO:
        name = "zeroext";
        break;

    default:
        unreachable();
    }

    unsigned kind = LLVMGetEnumAttributeKindForName(name, 7);
    LLVMAttributeRef attr = LLVMCreateEnumAttribute(module->context, kind, 0);
    llvm_add_param_attr(value, index, attr, is_call);
}

static void llvm_add_param_attrs(struct llvm_module *module, LLVMValueRef value, unsigned index,
                                 struct ir_signature_param *param, bool is_call)
{
    if (param->kind == IR_PARAM_SRET) {
        unsigned dead_on_unwind_kind = LLVMGetEnumAttributeKindForName("dead_on_unwind", 14);
        unsigned noalias_kind = LLVMGetEnumAttributeKindForName("noalias", 7);
        unsigned sret_kind = LLVMGetEnumAttributeKindForName("sret", 4);
        unsigned writable_kind = LLVMGetEnumAttributeKindForName("writable", 8);
        unsigned align_kind = LLVMGetEnumAttributeKindForName("align", 5);

        LLVMTypeRef sret_ty = llvm_type_from(param->type);
        unsigned align = LLVMABIAlignmentOfType(module->layout, sret_ty);

        LLVMAttributeRef dead_on_unwind_attr = LLVMCreateEnumAttribute(module->context, dead_on_unwind_kind, 0);
        llvm_add_param_attr(value, index, dead_on_unwind_attr, is_call);

        if (!is_call) {
            LLVMAttributeRef noalias_attr = LLVMCreateEnumAttribute(module->context, noalias_kind, 0);
            llvm_add_param_attr(value, index, noalias_attr, is_call);
        }

        LLVMAttributeRef writable_attr = LLVMCreateEnumAttribute(module->context, writable_kind, 0);
        llvm_add_param_attr(value, index, writable_attr, is_call);

        LLVMAttributeRef sret_attr = LLVMCreateTypeAttribute(module->context, sret_kind, sret_ty);
        llvm_add_param_attr(value, index, sret_attr, is_call);

        LLVMAttributeRef align_attr = LLVMCreateEnumAttribute(module->context, align_kind, align);
        llvm_add_param_attr(value, index, align_attr, is_call);
    }

    if (param->kind == IR_PARAM_BYVAL) {
        unsigned byval_kind = LLVMGetEnumAttributeKindForName("byval", 5);
        unsigned align_kind = LLVMGetEnumAttributeKindForName("align", 5);

        LLVMTypeRef byval_ty = llvm_type_from(param->type);
        unsigned align = LLVMABIAlignmentOfType(module->layout, byval_ty);

        LLVMAttributeRef byval_attr = LLVMCreateTypeAttribute(module->context, byval_kind, byval_ty);
        llvm_add_param_attr(value, index, byval_attr, is_call);

        LLVMAttributeRef align_attr = LLVMCreateEnumAttribute(module->context, align_kind, align);
        llvm_add_param_attr(value, index, align_attr, is_call);
    }

    if (param->kind == IR_PARAM_DEAD_ON_RETURN) {
        unsigned dead_on_return_kind = LLVMGetEnumAttributeKindForName("dead_on_return", 14);
        LLVMAttributeRef attr = LLVMCreateEnumAttribute(module->context, dead_on_return_kind, 0);
        llvm_add_param_attr(value, index, attr, is_call);
    }

    if (param->noundef) {
        unsigned noundef = LLVMGetEnumAttributeKindForName("noundef", 7);
        LLVMAttributeRef attr = LLVMCreateEnumAttribute(module->context, noundef, 0);
        llvm_add_param_attr(value, index, attr, is_call);
    }

    llvm_add_ext_attr(module, value, index, param->extend, is_call);
}

struct ir_function *llvm_module_function(struct ir_module *ctx, struct ir_signature *sig, const char *name,
                                         enum ir_linkage linkage, bool noreturn)
{
    auto module = container_of(ctx, struct llvm_module, base);

    LLVMTypeRef func_ty = llvm_signature_typeof(module, sig);
    LLVMValueRef fn = LLVMAddFunction(module->module, name, func_ty);

    LLVMSetLinkage(fn, llvm_linkage_from(linkage));
    llvm_add_ext_attr(module, fn, LLVMAttributeReturnIndex, sig->return_ext, false);

    if (noreturn) {
        unsigned noreturn_kind = LLVMGetEnumAttributeKindForName("noreturn", 8);
        LLVMAttributeRef attr = LLVMCreateEnumAttribute(module->context, noreturn_kind, 0);
        LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, attr);
    }

    unsigned params_idx = 1;
    struct ir_signature_param *it;

    list_for_each_entry (it, &sig->params, node) {
        if (params_idx > sig->num_fixed_params)
            break;

        llvm_add_param_attrs(module, fn, params_idx++, it, false);
    }

    return ir_function_from(fn);
}

struct ir_const *llvm_module_function_addr(struct ir_module *ctx, struct ir_function *fn)
{
    return ir_const_from(llvm_function_from(fn));
}

struct ir_global *llvm_module_global(struct ir_module *ctx, const char *name, struct ir_type *type,
                                     struct ir_const *init, enum ir_linkage linkage, bool is_const)
{
    auto module = container_of(ctx, struct llvm_module, base);

    LLVMValueRef value = llvm_const_from(init);
    LLVMTypeRef init_ty = llvm_type_from(type);

    if (init != nullptr) {
        init_ty = LLVMTypeOf(value);
    }

    LLVMValueRef global = LLVMAddGlobal(module->module, init_ty, name);

    LLVMSetLinkage(global, llvm_linkage_from(linkage));
    LLVMSetGlobalConstant(global, is_const);
    LLVMSetInitializer(global, value);
    LLVMSetAlignment(global, LLVMABIAlignmentOfType(module->layout, init_ty));

    return (struct ir_global *)global;
}

struct ir_const *llvm_module_global_addr(struct ir_module *ctx, struct ir_global *global)
{
    return ir_const_from(llvm_global_from(global));
}

struct ir_const *llvm_module_string(struct ir_module *ctx, size_t len, const char *str)
{
    auto module = container_of(ctx, struct llvm_module, base);
    return ir_const_from(LLVMConstStringInContext2(module->context, str, len, false));
}

struct ir_const *llvm_module_pconst(struct ir_module *ctx, u64 value)
{
    auto module = container_of(ctx, struct llvm_module, base);

    LLVMTypeRef ty_ptr = LLVMPointerTypeInContext(module->context, 0);
    LLVMTypeRef ty_i64 = LLVMInt64TypeInContext(module->context);
    return ir_const_from(LLVMConstIntToPtr(LLVMConstInt(ty_i64, value, 0), ty_ptr));
}

struct ir_const *llvm_module_iconst(struct ir_module *ctx, struct ir_type *type, struct mpi value)
{
    LLVMTypeRef ty = llvm_type_from(type);
    assert(LLVMGetTypeKind(ty) == LLVMIntegerTypeKind);

    u64 words[2] = {
        value.lo,
        value.hi,
    };

    return ir_const_from(LLVMConstIntOfArbitraryPrecision(ty, LLVMGetIntTypeWidth(ty) <= 64 ? 1 : 2, words));
}

struct ir_const *llvm_module_fconst(struct ir_module *ctx, struct ir_type *type, f64 value)
{
    return ir_const_from(LLVMConstReal(llvm_type_from(type), value));
}

struct ir_const *llvm_module_array(struct ir_module *ctx, struct ir_type *arr_ty, size_t num_elem,
                                   struct ir_const *elems[])
{
    auto module = container_of(ctx, struct llvm_module, base);

    LLVMTypeRef elem_ty = LLVMGetElementType(llvm_type_from(arr_ty));
    LLVMValueRef *values = arena_bump(&module->arena, num_elem * sizeof(LLVMValueRef));

    for (size_t i = 0; i < num_elem; i++) {
        values[i] = llvm_const_from(elems[i]);
    }

    return ir_const_from(LLVMConstArray(elem_ty, values, num_elem));
}

struct ir_const *llvm_module_struct(struct ir_module *ctx, struct ir_type *struct_ty, size_t num_fields,
                                    struct ir_const *fields[])
{
    auto module = container_of(ctx, struct llvm_module, base);

    LLVMValueRef *values = arena_bump(&module->arena, num_fields * sizeof(LLVMValueRef));
    for (size_t i = 0; i < num_fields; i++) {
        values[i] = llvm_const_from(fields[i]);
    }

    return ir_const_from(LLVMConstNamedStruct(llvm_type_from(struct_ty), values, num_fields));
}

static inline bool llvm_module_verify(struct llvm_module *ctx)
{
#ifndef NDEBUG
    return !LLVMVerifyModule(ctx->module, LLVMPrintMessageAction, nullptr);
#else
    return true;
#endif
}

static inline bool llvm_module_optimize(struct llvm_module *ctx)
{
    const char *passes = nullptr;
    switch (ctx->level) {
    case OPT_LEVEL_O0:
        return true;

    case OPT_LEVEL_O1:
        passes = "default<O1>";
        break;

    case OPT_LEVEL_O2:
        passes = "default<O2>";
        break;

    case OPT_LEVEL_O3:
    case OPT_LEVEL_O4:
        passes = "default<O3>";
        break;

    case OPT_LEVEL_OS:
        passes = "default<Oz>";
        break;
    }

    LLVMPassBuilderOptionsRef options = LLVMCreatePassBuilderOptions();
    LLVMErrorRef err = LLVMRunPasses(ctx->module, passes, ctx->machine, options);
    LLVMDisposePassBuilderOptions(options);

    if (err) {
        char *msg = LLVMGetErrorMessage(err);
        fcc_fprintf(stderr, "%s\n", msg);
        LLVMDisposeErrorMessage(msg);
        return false;
    }

    return true;
}

bool llvm_module_write_ir(struct ir_module *ctx, const char *path)
{
    auto module = container_of(ctx, struct llvm_module, base);
    if (!llvm_module_verify(module))
        return false;

    if (!llvm_module_optimize(module))
        return false;

    char *err = nullptr;
    if (LLVMPrintModuleToFile(module->module, path, &err) != 0) {
        fcc_fprintf(stderr, "%s\n", err);
        LLVMDisposeMessage(err);
        return false;
    }

    return true;
}

bool llvm_module_write_obj(struct ir_module *ctx, const char *path)
{
    auto module = container_of(ctx, struct llvm_module, base);
    if (!llvm_module_verify(module))
        return false;

    if (!llvm_module_optimize(module))
        return false;

    char *err = nullptr;
    if (LLVMTargetMachineEmitToFile(module->machine, module->module, path, LLVMObjectFile, &err) != 0) {
        fcc_fprintf(stderr, "%s\n", err);
        LLVMDisposeMessage(err);
        return false;
    }

    return true;
}

void llvm_module_del(struct ir_module *ctx)
{
    auto module = container_of(ctx, struct llvm_module, base);
    arena_free(&module->arena);

    LLVMDisposeModule(module->module);
    LLVMContextDispose(module->context);
    LLVMDisposeTargetData(module->layout);
    LLVMDisposeTargetMachine(module->machine);
}

struct ir_builder *llvm_builder_new(struct ir_module *ctx, struct ir_function *fn)
{
    static struct ir_builder_vtable llvm_builder_vtable = {
        .fn_alloca = llvm_builder_alloca,
        .fn_array_gep = llvm_builder_array_gep,
        .fn_band = llvm_builder_band,
        .fn_band_imm = llvm_builder_band_imm,
        .fn_block = llvm_builder_block_append,
        .fn_block_current = llvm_builder_block_current,
        .fn_block_empty = llvm_builder_block_empty,
        .fn_block_new = llvm_builder_block_new,
        .fn_block_param = llvm_builder_block_param,
        .fn_block_pred = llvm_builder_block_pred,
        .fn_block_replace = llvm_builder_block_replace,
        .fn_block_switch = llvm_builder_block_switch,
        .fn_bnot = llvm_builder_bnot,
        .fn_bor = llvm_builder_bor,
        .fn_bor_imm = llvm_builder_bor_imm,
        .fn_br = llvm_builder_br,
        .fn_br_table = llvm_builder_br_table,
        .fn_brif = llvm_builder_brif,
        .fn_bxor = llvm_builder_bxor,
        .fn_bxor_imm = llvm_builder_bxor_imm,
        .fn_call = llvm_builder_call,
        .fn_call_indirect = llvm_builder_call_indirect,
        .fn_del = llvm_builder_del,
        .fn_fadd = llvm_builder_fadd,
        .fn_fcmp_eq = llvm_builder_fcmp_eq,
        .fn_fcmp_ge = llvm_builder_fcmp_ge,
        .fn_fcmp_gt = llvm_builder_fcmp_gt,
        .fn_fcmp_le = llvm_builder_fcmp_le,
        .fn_fcmp_lt = llvm_builder_fcmp_lt,
        .fn_fcmp_ne = llvm_builder_fcmp_ne,
        .fn_fcmp_ueq = llvm_builder_fcmp_ueq,
        .fn_fcmp_uge = llvm_builder_fcmp_uge,
        .fn_fcmp_ugt = llvm_builder_fcmp_ugt,
        .fn_fcmp_ule = llvm_builder_fcmp_ule,
        .fn_fcmp_ult = llvm_builder_fcmp_ult,
        .fn_fcmp_une = llvm_builder_fcmp_une,
        .fn_fconst = llvm_builder_fconst,
        .fn_fcvt_from_sint = llvm_builder_fcvt_from_sint,
        .fn_fcvt_from_uint = llvm_builder_fcvt_from_uint,
        .fn_fcvt_to_sint = llvm_builder_fcvt_to_sint,
        .fn_fcvt_to_uint = llvm_builder_fcvt_to_uint,
        .fn_fdemote = llvm_builder_fdemote,
        .fn_fdiv = llvm_builder_fdiv,
        .fn_fmul = llvm_builder_fmul,
        .fn_fmuladd = llvm_builder_fmuladd,
        .fn_fneg = llvm_builder_fneg,
        .fn_fpromote = llvm_builder_fpromote,
        .fn_fsub = llvm_builder_fsub,
        .fn_function_addr = llvm_builder_function_addr,
        .fn_gep = llvm_builder_gep,
        .fn_global_addr = llvm_builder_global_addr,
        .fn_iadd = llvm_builder_iadd,
        .fn_iadd_imm = llvm_builder_iadd_imm,
        .fn_icmp_eq = llvm_builder_icmp_eq,
        .fn_icmp_eq_imm = llvm_builder_icmp_eq_imm,
        .fn_icmp_ne = llvm_builder_icmp_ne,
        .fn_icmp_ne_imm = llvm_builder_icmp_ne_imm,
        .fn_icmp_sge = llvm_builder_icmp_sge,
        .fn_icmp_sge_imm = llvm_builder_icmp_sge_imm,
        .fn_icmp_sgt = llvm_builder_icmp_sgt,
        .fn_icmp_sgt_imm = llvm_builder_icmp_sgt_imm,
        .fn_icmp_sle = llvm_builder_icmp_sle,
        .fn_icmp_sle_imm = llvm_builder_icmp_sle_imm,
        .fn_icmp_slt = llvm_builder_icmp_slt,
        .fn_icmp_slt_imm = llvm_builder_icmp_slt_imm,
        .fn_icmp_uge = llvm_builder_icmp_uge,
        .fn_icmp_uge_imm = llvm_builder_icmp_uge_imm,
        .fn_icmp_ugt = llvm_builder_icmp_ugt,
        .fn_icmp_ugt_imm = llvm_builder_icmp_ugt_imm,
        .fn_icmp_ule = llvm_builder_icmp_ule,
        .fn_icmp_ule_imm = llvm_builder_icmp_ule_imm,
        .fn_icmp_ult = llvm_builder_icmp_ult,
        .fn_icmp_ult_imm = llvm_builder_icmp_ult_imm,
        .fn_iconst = llvm_builder_iconst,
        .fn_imul = llvm_builder_imul,
        .fn_imul_imm = llvm_builder_imul_imm,
        .fn_ineg = llvm_builder_ineg,
        .fn_int_to_ptr = llvm_builder_int_to_ptr,
        .fn_ireduce = llvm_builder_ireduce,
        .fn_ishl = llvm_builder_ishl,
        .fn_ishl_imm = llvm_builder_ishl_imm,
        .fn_isub = llvm_builder_isub,
        .fn_isub_imm = llvm_builder_isub_imm,
        .fn_last_inst = llvm_builder_last_inst,
        .fn_load = llvm_builder_load,
        .fn_memcpy = llvm_builder_memcpy,
        .fn_memset = llvm_builder_memset,
        .fn_ptr_to_int = llvm_builder_ptr_to_int,
        .fn_ptradd = llvm_builder_ptradd,
        .fn_ptrmask = llvm_builder_ptrmask,
        .fn_reinterpret = llvm_builder_reinterpret,
        .fn_return = llvm_builder_return,
        .fn_sdiv = llvm_builder_sdiv,
        .fn_sdiv_imm = llvm_builder_sdiv_imm,
        .fn_select = llvm_builder_select,
        .fn_sextend = llvm_builder_sextend,
        .fn_srem = llvm_builder_srem,
        .fn_srem_imm = llvm_builder_srem_imm,
        .fn_sshr = llvm_builder_sshr,
        .fn_sshr_imm = llvm_builder_sshr_imm,
        .fn_store = llvm_builder_store,
        .fn_store_value = llvm_builder_store_value,
        .fn_struct_gep = llvm_builder_struct_gep,
        .fn_udiv = llvm_builder_udiv,
        .fn_udiv_imm = llvm_builder_udiv_imm,
        .fn_uextend = llvm_builder_uextend,
        .fn_unreachable = llvm_builder_unreachable,
        .fn_urem = llvm_builder_urem,
        .fn_urem_imm = llvm_builder_urem_imm,
        .fn_ushr = llvm_builder_ushr,
        .fn_ushr_imm = llvm_builder_ushr_imm,
        .fn_va_end = llvm_builder_va_end,
        .fn_va_start = llvm_builder_va_start,
        .fn_value_remove = llvm_builder_value_remove,
        .fn_value_unused = llvm_builder_value_unused,
    };

    auto module = container_of(ctx, struct llvm_module, base);

    struct llvm_builder *builder = arena_bump(&module->arena, sizeof *builder);
    memset(builder, 0, sizeof *builder);

    builder->vtable = &llvm_builder_vtable;
    builder->module = ctx;
    builder->fn_current = llvm_function_from(fn);
    builder->builder = LLVMCreateBuilderInContext(module->context);

    return &builder->base;
}

void llvm_builder_del(struct ir_builder *ctx)
{
    auto builder = container_of(ctx, struct llvm_builder, base);

    builder->fn_alloca = nullptr;
    builder->bb_entry = nullptr;
    builder->fn_current = nullptr;
    builder->bb_current = nullptr;

    LLVMDisposeBuilder(builder->builder);
}

struct ir_block *llvm_builder_block_current(struct ir_builder *ctx)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return builder->bb_current;
}

struct ir_block *llvm_builder_block_new(struct ir_builder *ctx, size_t num_params, struct ir_type *params[])
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    auto module = container_of(builder->module, struct llvm_module, base);

    size_t size = sizeof(struct ir_block) + num_params * sizeof(struct ir_value *);
    struct ir_block *new = arena_bump(&module->arena, size);

    new->num_params = num_params;
    new->block = LLVMCreateBasicBlockInContext(module->context, "");

    if (num_params > 0) {
        LLVMBasicBlockRef bb_saved = LLVMGetInsertBlock(builder->builder);
        LLVMPositionBuilderAtEnd(builder->builder, llvm_block_from(new));

        for (size_t i = 0; i < num_params; i++) {
            new->params[i] = ir_value_from(LLVMBuildPhi(builder->builder, llvm_type_from(params[i]), ""));
        }

        LLVMPositionBuilderAtEnd(builder->builder, bb_saved);
    }

    return new;
}

static inline struct ir_block *llvm_builder_block_ref(struct llvm_builder *builder, LLVMBasicBlockRef block)
{
    auto module = container_of(builder->module, struct llvm_module, base);

    struct ir_block *new = arena_bump(&module->arena, sizeof *new);
    new->block = block;
    new->num_params = 0;

    return new;
}

struct ir_block *llvm_builder_block_pred(struct ir_builder *ctx, struct ir_block *block, struct ir_block *iter)
{
    auto builder = container_of(ctx, struct llvm_builder, base);

    LLVMBasicBlockRef prev = nullptr;
    LLVMValueRef value = LLVMBasicBlockAsValue(llvm_block_from(block));

    for (LLVMUseRef use = LLVMGetFirstUse(value); use; use = LLVMGetNextUse(use)) {
        LLVMBasicBlockRef pred = LLVMGetInstructionParent(LLVMGetUser(use));
        if (llvm_block_from(iter) != prev) {
            prev = pred;
            continue;
        }

        return llvm_builder_block_ref(builder, pred);
    }

    return nullptr;
}

struct ir_value *llvm_builder_block_param(struct ir_builder *ctx, struct ir_block *block, size_t index)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    if (llvm_block_from(block) == builder->bb_entry) {
        assert(index < LLVMCountParams(builder->fn_current));
        return ir_value_from(LLVMGetParam(builder->fn_current, index));
    }

    assert(index < block->num_params);
    return block->params[index];
}

bool llvm_builder_block_empty(struct ir_builder *ctx, struct ir_block *block)
{
    return !LLVMGetFirstInstruction(llvm_block_from(block));
}

void llvm_builder_block_append(struct ir_builder *ctx, struct ir_block *block)
{
    auto builder = container_of(ctx, struct llvm_builder, base);

    LLVMBasicBlockRef llvm_block = llvm_block_from(block);
    if (!builder->bb_entry) {
        builder->bb_entry = llvm_block;
    }

    if (LLVMGetBasicBlockParent(llvm_block) == nullptr) {
        LLVMAppendExistingBasicBlock(builder->fn_current, llvm_block);
    }

    builder->bb_current = block;
    LLVMPositionBuilderAtEnd(builder->builder, llvm_block_from(builder->bb_current));
}

static inline void llvm_builder_block_clear(struct ir_builder *ctx)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    builder->bb_current = nullptr;
    LLVMClearInsertionPosition(builder->builder);
}

void llvm_builder_block_switch(struct ir_builder *ctx, struct ir_block *block)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    builder->bb_current = block;
    LLVMPositionBuilderAtEnd(builder->builder, llvm_block_from(block));
}

void llvm_builder_block_replace(struct ir_builder *ctx, struct ir_block *from, struct ir_block *to)
{
    LLVMValueRef to_block = LLVMBasicBlockAsValue(llvm_block_from(to));
    LLVMValueRef from_block = LLVMBasicBlockAsValue(llvm_block_from(from));
    LLVMReplaceAllUsesWith(from_block, to_block);
}

struct ir_value *llvm_builder_global_addr(struct ir_builder *ctx, struct ir_global *global)
{
    return ir_value_from(llvm_global_from(global));
}

struct ir_value *llvm_builder_function_addr(struct ir_builder *ctx, struct ir_function *fn)
{
    return ir_value_from(llvm_function_from(fn));
}

struct ir_value *llvm_builder_iconst(struct ir_builder *ctx, struct ir_type *type, struct mpi value)
{
    LLVMTypeRef ty = llvm_type_from(type);
    assert(LLVMGetTypeKind(ty) == LLVMIntegerTypeKind);

    u64 words[2] = {
        value.lo,
        value.hi,
    };

    return ir_value_from(LLVMConstIntOfArbitraryPrecision(ty, LLVMGetIntTypeWidth(ty) <= 64 ? 1 : 2, words));
}

struct ir_value *llvm_builder_fconst(struct ir_builder *ctx, struct ir_type *type, f64 value)
{
    return ir_value_from(LLVMConstReal(llvm_type_from(type), value));
}

struct ir_value *llvm_builder_last_inst(struct ir_builder *ctx)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    LLVMBasicBlockRef bb_current = llvm_block_from(builder->bb_current);
    LLVMValueRef inst = LLVMGetLastInstruction(bb_current);
    return ir_value_from(inst);
}

bool llvm_builder_value_unused(struct ir_builder *ctx, struct ir_value *value)
{
    return !LLVMGetFirstUse(llvm_value_from(value));
}

void llvm_builder_value_remove(struct ir_builder *ctx, struct ir_value *value)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    LLVMInstructionEraseFromParent(llvm_value_from(value));
    if (builder->bb_current) {
        LLVMPositionBuilderAtEnd(builder->builder, llvm_block_from(builder->bb_current));
    }
}

void llvm_builder_unreachable(struct ir_builder *ctx)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    LLVMBuildUnreachable(builder->builder);
    llvm_builder_block_clear(ctx);
}

void llvm_builder_return(struct ir_builder *ctx, struct ir_value *value)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    if (value) {
        LLVMValueRef ret_value = llvm_value_from(value);
        LLVMBuildRet(builder->builder, ret_value);
    } else {
        LLVMBuildRetVoid(builder->builder);
    }

    llvm_builder_block_clear(ctx);
}

static inline void llvm_phi_from(struct llvm_builder *builder, struct ir_block *block, LLVMBasicBlockRef from_block,
                                 struct ir_value *values[], bool prepend)
{
    auto module = container_of(builder->module, struct llvm_module, base);

    LLVMBasicBlockRef saved = LLVMGetInsertBlock(builder->builder);
    for (size_t i = 0; i < block->num_params; i++) {
        LLVMValueRef phi = llvm_value_from(block->params[i]);
        LLVMValueRef llvm_value = llvm_value_from(values[i]);

        unsigned num_incoming = LLVMCountIncoming(phi);
        if (!prepend || num_incoming == 0) {
            LLVMAddIncoming(phi, &llvm_value, &from_block, 1);
            continue;
        }

        LLVMValueRef *incoming_values = arena_bump(&module->arena, (num_incoming + 1) * sizeof(*incoming_values));
        LLVMBasicBlockRef *incoming_blocks = arena_bump(&module->arena, (num_incoming + 1) * sizeof(*incoming_blocks));

        incoming_values[0] = llvm_value;
        incoming_blocks[0] = from_block;

        for (unsigned j = 0; j < num_incoming; j++) {
            incoming_values[j + 1] = LLVMGetIncomingValue(phi, j);
            incoming_blocks[j + 1] = LLVMGetIncomingBlock(phi, j);
        }

        LLVMPositionBuilderBefore(builder->builder, phi);
        LLVMValueRef new = LLVMBuildPhi(builder->builder, LLVMTypeOf(phi), "");
        LLVMAddIncoming(new, incoming_values, incoming_blocks, num_incoming + 1);
        LLVMReplaceAllUsesWith(phi, new);
        LLVMInstructionEraseFromParent(phi);
        block->params[i] = ir_value_from(new);
    }

    if (saved) {
        LLVMPositionBuilderAtEnd(builder->builder, saved);
    } else {
        LLVMClearInsertionPosition(builder->builder);
    }
}

void llvm_builder_br(struct ir_builder *ctx, struct ir_block *block, struct ir_value *values[])
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    llvm_phi_from(builder, block, llvm_block_from(builder->bb_current), values, false);
    LLVMBuildBr(builder->builder, llvm_block_from(block));
    llvm_builder_block_clear(ctx);
}

void llvm_builder_brif(struct ir_builder *ctx, struct ir_value *cond, struct ir_block *true_block,
                       struct ir_block *false_block, struct ir_value *true_values[], struct ir_value *false_values[])
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    LLVMBasicBlockRef bb_current = llvm_block_from(builder->bb_current);
    llvm_phi_from(builder, true_block, bb_current, true_values, true);
    llvm_phi_from(builder, false_block, bb_current, false_values, true);
    LLVMBuildCondBr(builder->builder, llvm_value_from(cond), llvm_block_from(true_block), llvm_block_from(false_block));
    llvm_builder_block_clear(ctx);
}

void llvm_builder_br_table(struct ir_builder *ctx, struct ir_value *cond, struct ir_block *default_block,
                           size_t num_cases, struct mpi values[], struct ir_block *blocks[])
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    LLVMValueRef inst =
        LLVMBuildSwitch(builder->builder, llvm_value_from(cond), llvm_block_from(default_block), num_cases);

    LLVMTypeRef type = LLVMTypeOf(llvm_value_from(cond));
    for (size_t i = 0; i < num_cases; i++) {
        u64 words[2] = {
            values[i].lo,
            values[i].hi,
        };

        LLVMValueRef value = LLVMConstIntOfArbitraryPrecision(type, LLVMGetIntTypeWidth(type) <= 64 ? 1 : 2, words);
        LLVMAddCase(inst, value, llvm_block_from(blocks[i]));
    }

    llvm_builder_block_clear(ctx);
}

struct ir_value *llvm_builder_alloca(struct ir_builder *ctx, struct ir_type *type, u64 align)
{
    auto builder = container_of(ctx, struct llvm_builder, base);

    LLVMValueRef insert_before;
    if (builder->fn_alloca) {
        insert_before = LLVMGetNextInstruction(builder->fn_alloca);
    } else {
        insert_before = LLVMGetFirstInstruction(builder->bb_entry);
    }

    if (insert_before) {
        LLVMPositionBuilderBefore(builder->builder, insert_before);
    } else {
        LLVMPositionBuilderAtEnd(builder->builder, builder->bb_entry);
    }

    LLVMValueRef alloca = LLVMBuildAlloca(builder->builder, llvm_type_from(type), "");
    builder->fn_alloca = alloca;

    LLVMSetAlignment(alloca, align);
    LLVMPositionBuilderAtEnd(builder->builder, llvm_block_from(builder->bb_current));

    return ir_value_from(alloca);
}

static inline LLVMValueRef llvm_builder_addr(struct llvm_builder *builder, LLVMValueRef ptr, u64 offset)
{
    if (offset != 0) {
        auto module = container_of(builder->module, struct llvm_module, base);
        LLVMTypeRef ty_i8 = LLVMInt8TypeInContext(module->context);
        LLVMTypeRef ty_i64 = LLVMInt64TypeInContext(module->context);
        LLVMValueRef step = LLVMConstInt(ty_i64, offset, false);
        return LLVMBuildInBoundsGEP2(builder->builder, ty_i8, ptr, &step, 1, "");
    }

    return ptr;
}

struct ir_value *llvm_builder_load(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr, u64 offset,
                                   u64 align)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    LLVMValueRef addr = llvm_builder_addr(builder, llvm_value_from(ptr), offset);

    LLVMValueRef load = LLVMBuildLoad2(builder->builder, llvm_type_from(type), addr, "");
    LLVMSetAlignment(load, align);

    return ir_value_from(load);
}

void llvm_builder_store(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr, struct ir_value *value,
                        u64 offset, u64 align)
{
    auto builder = container_of(ctx, struct llvm_builder, base);

    LLVMValueRef src = llvm_value_from(value);
    LLVMValueRef addr = llvm_builder_addr(builder, llvm_value_from(ptr), offset);
    LLVMValueRef store = LLVMBuildStore(builder->builder, src, addr);
    LLVMSetAlignment(store, align);
}

struct ir_value *llvm_builder_store_value(struct ir_builder *ctx, struct ir_value *store, struct ir_value *ptr)
{
    LLVMValueRef inst = llvm_value_from(store);
    if (!LLVMIsAStoreInst(inst))
        return nullptr;

    if (LLVMGetOperand(inst, 1) != llvm_value_from(ptr))
        return nullptr;

    return ir_value_from(LLVMGetOperand(inst, 0));
}

void llvm_builder_memcpy(struct ir_builder *ctx, struct ir_value *dest, struct ir_value *src, u64 len, u64 align)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    auto module = container_of(builder->module, struct llvm_module, base);

    LLVMTypeRef ty_i64 = LLVMInt64TypeInContext(module->context);
    LLVMValueRef size = LLVMConstInt(ty_i64, len, false);

    LLVMBuildMemCpy(builder->builder, llvm_value_from(dest), align, llvm_value_from(src), align, size);
}

void llvm_builder_memset(struct ir_builder *ctx, struct ir_value *dest, u8 value, u64 len, u64 align)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    auto module = container_of(builder->module, struct llvm_module, base);

    LLVMTypeRef ty_i8 = LLVMInt8TypeInContext(module->context);
    LLVMTypeRef ty_i64 = LLVMInt64TypeInContext(module->context);

    LLVMValueRef byte = LLVMConstInt(ty_i8, value, false);
    LLVMValueRef size = LLVMConstInt(ty_i64, len, false);

    LLVMBuildMemSet(builder->builder, llvm_value_from(dest), byte, size, align);
}

void llvm_builder_va_start(struct ir_builder *ctx, struct ir_value *ptr)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    auto module = container_of(builder->module, struct llvm_module, base);

    LLVMTypeRef ty_ptr = LLVMPointerTypeInContext(module->context, 0);
    LLVMTypeRef ty_func = LLVMFunctionType(LLVMVoidTypeInContext(module->context), &ty_ptr, 1, false);

    size_t id = LLVMLookupIntrinsicID("llvm.va_start", strlen("llvm.va_start"));
    LLVMValueRef fn = LLVMGetIntrinsicDeclaration(module->module, id, &ty_ptr, 1);

    LLVMValueRef value = llvm_value_from(ptr);
    LLVMBuildCall2(builder->builder, ty_func, fn, &value, 1, "");
}

void llvm_builder_va_end(struct ir_builder *ctx, struct ir_value *ptr)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    auto module = container_of(builder->module, struct llvm_module, base);

    LLVMTypeRef ty_ptr = LLVMPointerTypeInContext(module->context, 0);
    LLVMTypeRef ty_func = LLVMFunctionType(LLVMVoidTypeInContext(module->context), &ty_ptr, 1, false);

    size_t id = LLVMLookupIntrinsicID("llvm.va_end", strlen("llvm.va_end"));
    LLVMValueRef fn = LLVMGetIntrinsicDeclaration(module->module, id, &ty_ptr, 1);

    LLVMValueRef value = llvm_value_from(ptr);
    LLVMBuildCall2(builder->builder, ty_func, fn, &value, 1, "");
}

struct ir_value *llvm_builder_ptradd(struct ir_builder *ctx, struct ir_value *ptr, struct ir_value *value)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    auto module = container_of(builder->module, struct llvm_module, base);

    LLVMValueRef offset = llvm_value_from(value);
    LLVMTypeRef ty_i8 = LLVMInt8TypeInContext(module->context);

    return ir_value_from(LLVMBuildInBoundsGEP2(builder->builder, ty_i8, llvm_value_from(ptr), &offset, 1, ""));
}

static inline struct ir_value *llvm_build_gep(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr,
                                              unsigned num_indices, LLVMValueRef indices[], bool nuw)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    LLVMGEPNoWrapFlags nuw_flag = nuw ? LLVMGEPFlagNUW : 0;
    return ir_value_from(LLVMBuildGEPWithNoWrapFlags(builder->builder, llvm_type_from(type), llvm_value_from(ptr),
                                                     indices, num_indices, "", nuw_flag | LLVMGEPFlagInBounds));
}

struct ir_value *llvm_builder_gep(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr,
                                  struct ir_value *index, bool nuw)
{
    return llvm_build_gep(ctx, type, ptr, 1, (LLVMValueRef[]){llvm_value_from(index)}, nuw);
}

struct ir_value *llvm_builder_array_gep(struct ir_builder *ctx, struct ir_type *array_ty, struct ir_type *elem_ty,
                                        struct ir_value *ptr, struct ir_value *index, bool nuw)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    auto module = container_of(builder->module, struct llvm_module, base);

    LLVMTypeRef ty_i64 = LLVMInt64TypeInContext(module->context);
    LLVMValueRef indices[] = {LLVMConstInt(ty_i64, 0, false), llvm_value_from(index)};
    return llvm_build_gep(ctx, array_ty, ptr, 2, indices, nuw);
}

struct ir_value *llvm_builder_struct_gep(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr, u64 index,
                                         u64 offset, bool nuw)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    auto module = container_of(builder->module, struct llvm_module, base);

    LLVMTypeRef ty_i32 = LLVMInt32TypeInContext(module->context);
    LLVMValueRef indices[] = {LLVMConstInt(ty_i32, 0, false), LLVMConstInt(ty_i32, index, false)};
    return llvm_build_gep(ctx, type, ptr, 2, indices, nuw);
}

struct ir_value *llvm_builder_ptrmask(struct ir_builder *ctx, struct ir_value *ptr, struct ir_value *value)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    auto module = container_of(builder->module, struct llvm_module, base);

    LLVMTypeRef ty_ptr = LLVMPointerTypeInContext(module->context, 0);
    LLVMTypeRef ty_i64 = llvm_type_from(ir_type_i64(builder->module));

    LLVMTypeRef params[2] = {ty_ptr, ty_i64};
    LLVMTypeRef func_ty = LLVMFunctionType(ty_ptr, params, 2, false);

    LLVMValueRef fn = LLVMGetNamedFunction(module->module, "llvm.ptrmask.p0.i64");
    if (!fn) {
        fn = LLVMAddFunction(module->module, "llvm.ptrmask.p0.i64", func_ty);
    }

    LLVMValueRef args[2] = {llvm_value_from(ptr), llvm_value_from(value)};
    return ir_value_from(LLVMBuildCall2(builder->builder, func_ty, fn, args, 2, ""));
}

static struct ir_value *llvm_call_internal(struct ir_builder *ctx, struct ir_signature *sig, struct ir_value *callee,
                                           struct ir_value *args[], bool noreturn)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    auto module = container_of(builder->module, struct llvm_module, base);

    size_t num_args = sig->num_params;
    LLVMValueRef *llvm_args = arena_bump(&module->arena, num_args * sizeof(LLVMValueRef));

    for (size_t i = 0; i < num_args; i++) {
        llvm_args[i] = llvm_value_from(args[i]);
    }

    LLVMTypeRef func_ty = llvm_signature_typeof(module, sig);
    LLVMValueRef call = LLVMBuildCall2(builder->builder, func_ty, llvm_value_from(callee), llvm_args, num_args, "");
    llvm_add_ext_attr(module, call, LLVMAttributeReturnIndex, sig->return_ext, true);

    if (noreturn) {
        unsigned noreturn_kind = LLVMGetEnumAttributeKindForName("noreturn", 8);
        LLVMAttributeRef attr = LLVMCreateEnumAttribute(module->context, noreturn_kind, 0);
        LLVMAddCallSiteAttribute(call, LLVMAttributeFunctionIndex, attr);
    }

    size_t params_idx = 1;
    struct ir_signature_param *it;

    list_for_each_entry (it, &sig->params, node) {
        llvm_add_param_attrs(module, call, params_idx++, it, true);
    }

    return ir_value_from(call);
}

struct ir_value *llvm_builder_call(struct ir_builder *ctx, struct ir_function *fn, struct ir_signature *sig,
                                   struct ir_value *args[], bool noreturn)
{
    return llvm_call_internal(ctx, sig, ir_value_from(llvm_function_from(fn)), args, noreturn);
}

struct ir_value *llvm_builder_call_indirect(struct ir_builder *ctx, struct ir_signature *sig, struct ir_value *callee,
                                            struct ir_value *args[], bool noreturn)
{
    return llvm_call_internal(ctx, sig, callee, args, noreturn);
}

struct ir_value *llvm_builder_fadd(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildFAdd(builder->builder, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_fsub(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildFSub(builder->builder, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_fneg(struct ir_builder *ctx, struct ir_value *value)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildFNeg(builder->builder, llvm_value_from(value), ""));
}

struct ir_value *llvm_builder_fmul(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildFMul(builder->builder, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_fmuladd(struct ir_builder *ctx, struct ir_value *value, struct ir_value *mul,
                                      struct ir_value *add)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    auto module = container_of(builder->module, struct llvm_module, base);

    unsigned id = LLVMLookupIntrinsicID("llvm.fmuladd", 12);
    LLVMTypeRef type = LLVMTypeOf(llvm_value_from(value));

    LLVMTypeRef func_ty = LLVMIntrinsicGetType(module->context, id, &type, 1);
    LLVMValueRef func = LLVMGetIntrinsicDeclaration(module->module, id, &type, 1);

    LLVMValueRef args[3] = {llvm_value_from(value), llvm_value_from(mul), llvm_value_from(add)};
    return ir_value_from(LLVMBuildCall2(builder->builder, func_ty, func, args, 3, ""));
}

struct ir_value *llvm_builder_fdiv(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildFDiv(builder->builder, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_iadd(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool nsw)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    LLVMValueRef value = LLVMBuildAdd(builder->builder, llvm_value_from(lhs), llvm_value_from(rhs), "");
    LLVMSetNSW(value, nsw);
    return ir_value_from(value);
}

static inline struct ir_value *llvm_builder_iconst_as(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    LLVMTypeRef type = LLVMTypeOf(llvm_value_from(value));
    return ir_value_from(LLVMConstInt(type, imm, 0));
}

struct ir_value *llvm_builder_iadd_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool nsw)
{
    return llvm_builder_iadd(ctx, value, llvm_builder_iconst_as(ctx, value, imm), nsw);
}

struct ir_value *llvm_builder_isub(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool nsw)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    LLVMValueRef value = LLVMBuildSub(builder->builder, llvm_value_from(lhs), llvm_value_from(rhs), "");
    LLVMSetNSW(value, nsw);
    return ir_value_from(value);
}

struct ir_value *llvm_builder_isub_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool nsw)
{
    return llvm_builder_isub(ctx, value, llvm_builder_iconst_as(ctx, value, imm), nsw);
}

struct ir_value *llvm_builder_ineg(struct ir_builder *ctx, struct ir_value *value, bool nsw)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    LLVMValueRef result = LLVMBuildNeg(builder->builder, llvm_value_from(value), "");
    LLVMSetNSW(result, nsw);
    return ir_value_from(result);
}

struct ir_value *llvm_builder_imul(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool nsw)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    LLVMValueRef value = LLVMBuildMul(builder->builder, llvm_value_from(lhs), llvm_value_from(rhs), "");
    LLVMSetNSW(value, nsw);
    return ir_value_from(value);
}

struct ir_value *llvm_builder_imul_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool nsw)
{
    return llvm_builder_imul(ctx, value, llvm_builder_iconst_as(ctx, value, imm), nsw);
}

struct ir_value *llvm_builder_sdiv(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool exact)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    LLVMValueRef value = LLVMBuildSDiv(builder->builder, llvm_value_from(lhs), llvm_value_from(rhs), "");
    LLVMSetExact(value, exact);
    return ir_value_from(value);
}

struct ir_value *llvm_builder_sdiv_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool exact)
{
    return llvm_builder_sdiv(ctx, value, llvm_builder_iconst_as(ctx, value, imm), exact);
}

struct ir_value *llvm_builder_udiv(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool exact)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    LLVMValueRef value = LLVMBuildUDiv(builder->builder, llvm_value_from(lhs), llvm_value_from(rhs), "");
    LLVMSetExact(value, exact);
    return ir_value_from(value);
}

struct ir_value *llvm_builder_udiv_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool exact)
{
    return llvm_builder_udiv(ctx, value, llvm_builder_iconst_as(ctx, value, imm), exact);
}

struct ir_value *llvm_builder_srem(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildSRem(builder->builder, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_srem_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    return llvm_builder_srem(ctx, value, llvm_builder_iconst_as(ctx, value, imm));
}

struct ir_value *llvm_builder_urem(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildURem(builder->builder, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_urem_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    return llvm_builder_urem(ctx, value, llvm_builder_iconst_as(ctx, value, imm));
}

struct ir_value *llvm_builder_band(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildAnd(builder->builder, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_band_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    return llvm_builder_band(ctx, value, llvm_builder_iconst_as(ctx, value, imm));
}

struct ir_value *llvm_builder_bnot(struct ir_builder *ctx, struct ir_value *value)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildNot(builder->builder, llvm_value_from(value), ""));
}

struct ir_value *llvm_builder_bor(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool disjoint)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    LLVMValueRef value = LLVMBuildOr(builder->builder, llvm_value_from(lhs), llvm_value_from(rhs), "");
    LLVMSetIsDisjoint(value, disjoint);
    return ir_value_from(value);
}

struct ir_value *llvm_builder_bor_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool disjoint)
{
    return llvm_builder_bor(ctx, value, llvm_builder_iconst_as(ctx, value, imm), disjoint);
}

struct ir_value *llvm_builder_bxor(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildXor(builder->builder, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_bxor_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    return llvm_builder_bxor(ctx, value, llvm_builder_iconst_as(ctx, value, imm));
}

struct ir_value *llvm_builder_ishl(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool nsw)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    LLVMValueRef value = LLVMBuildShl(builder->builder, llvm_value_from(lhs), llvm_value_from(rhs), "");
    LLVMSetNSW(value, nsw);
    return ir_value_from(value);
}

struct ir_value *llvm_builder_ishl_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool nsw)
{
    return llvm_builder_ishl(ctx, value, llvm_builder_iconst_as(ctx, value, imm), nsw);
}

struct ir_value *llvm_builder_ushr(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool exact)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    LLVMValueRef value = LLVMBuildLShr(builder->builder, llvm_value_from(lhs), llvm_value_from(rhs), "");
    LLVMSetExact(value, exact);
    return ir_value_from(value);
}

struct ir_value *llvm_builder_ushr_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool exact)
{
    return llvm_builder_ushr(ctx, value, llvm_builder_iconst_as(ctx, value, imm), exact);
}

struct ir_value *llvm_builder_sshr(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool exact)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    LLVMValueRef value = LLVMBuildAShr(builder->builder, llvm_value_from(lhs), llvm_value_from(rhs), "");
    LLVMSetExact(value, exact);
    return ir_value_from(value);
}

struct ir_value *llvm_builder_sshr_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool exact)
{
    return llvm_builder_sshr(ctx, value, llvm_builder_iconst_as(ctx, value, imm), exact);
}

struct ir_value *llvm_builder_fcmp_eq(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildFCmp(builder->builder, LLVMRealOEQ, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_fcmp_ne(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildFCmp(builder->builder, LLVMRealONE, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_fcmp_gt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildFCmp(builder->builder, LLVMRealOGT, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_fcmp_ge(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildFCmp(builder->builder, LLVMRealOGE, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_fcmp_lt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildFCmp(builder->builder, LLVMRealOLT, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_fcmp_le(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildFCmp(builder->builder, LLVMRealOLE, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_fcmp_ueq(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildFCmp(builder->builder, LLVMRealUEQ, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_fcmp_une(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildFCmp(builder->builder, LLVMRealUNE, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_fcmp_ugt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildFCmp(builder->builder, LLVMRealUGT, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_fcmp_uge(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildFCmp(builder->builder, LLVMRealUGE, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_fcmp_ult(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildFCmp(builder->builder, LLVMRealULT, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_fcmp_ule(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildFCmp(builder->builder, LLVMRealULE, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_icmp_eq(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildICmp(builder->builder, LLVMIntEQ, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_icmp_eq_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    return llvm_builder_icmp_eq(ctx, value, llvm_builder_iconst_as(ctx, value, imm));
}

struct ir_value *llvm_builder_icmp_ne(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildICmp(builder->builder, LLVMIntNE, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_icmp_ne_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    return llvm_builder_icmp_ne(ctx, value, llvm_builder_iconst_as(ctx, value, imm));
}

struct ir_value *llvm_builder_icmp_sgt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildICmp(builder->builder, LLVMIntSGT, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_icmp_sgt_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    return llvm_builder_icmp_sgt(ctx, value, llvm_builder_iconst_as(ctx, value, imm));
}

struct ir_value *llvm_builder_icmp_sge(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildICmp(builder->builder, LLVMIntSGE, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_icmp_sge_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    return llvm_builder_icmp_sge(ctx, value, llvm_builder_iconst_as(ctx, value, imm));
}

struct ir_value *llvm_builder_icmp_slt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildICmp(builder->builder, LLVMIntSLT, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_icmp_slt_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    return llvm_builder_icmp_slt(ctx, value, llvm_builder_iconst_as(ctx, value, imm));
}

struct ir_value *llvm_builder_icmp_sle(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildICmp(builder->builder, LLVMIntSLE, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_icmp_sle_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    return llvm_builder_icmp_sle(ctx, value, llvm_builder_iconst_as(ctx, value, imm));
}

struct ir_value *llvm_builder_icmp_ugt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildICmp(builder->builder, LLVMIntUGT, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_icmp_ugt_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    return llvm_builder_icmp_ugt(ctx, value, llvm_builder_iconst_as(ctx, value, imm));
}

struct ir_value *llvm_builder_icmp_uge(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildICmp(builder->builder, LLVMIntUGE, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_icmp_uge_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    return llvm_builder_icmp_uge(ctx, value, llvm_builder_iconst_as(ctx, value, imm));
}

struct ir_value *llvm_builder_icmp_ult(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildICmp(builder->builder, LLVMIntULT, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_icmp_ult_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    return llvm_builder_icmp_ult(ctx, value, llvm_builder_iconst_as(ctx, value, imm));
}

struct ir_value *llvm_builder_icmp_ule(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildICmp(builder->builder, LLVMIntULE, llvm_value_from(lhs), llvm_value_from(rhs), ""));
}

struct ir_value *llvm_builder_icmp_ule_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    return llvm_builder_icmp_ule(ctx, value, llvm_builder_iconst_as(ctx, value, imm));
}

struct ir_value *llvm_builder_ireduce(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to, bool nsw)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    LLVMValueRef value = LLVMBuildTrunc(builder->builder, llvm_value_from(from), llvm_type_from(to), "");
    LLVMSetNSW(value, nsw);
    return ir_value_from(value);
}

struct ir_value *llvm_builder_sextend(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildSExt(builder->builder, llvm_value_from(from), llvm_type_from(to), ""));
}

struct ir_value *llvm_builder_uextend(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildZExt(builder->builder, llvm_value_from(from), llvm_type_from(to), ""));
}

struct ir_value *llvm_builder_fcvt_from_sint(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildSIToFP(builder->builder, llvm_value_from(from), llvm_type_from(to), ""));
}

struct ir_value *llvm_builder_fcvt_from_uint(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildUIToFP(builder->builder, llvm_value_from(from), llvm_type_from(to), ""));
}

struct ir_value *llvm_builder_fcvt_to_sint(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildFPToSI(builder->builder, llvm_value_from(from), llvm_type_from(to), ""));
}

struct ir_value *llvm_builder_fcvt_to_uint(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildFPToUI(builder->builder, llvm_value_from(from), llvm_type_from(to), ""));
}

struct ir_value *llvm_builder_fpromote(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildFPExt(builder->builder, llvm_value_from(from), llvm_type_from(to), ""));
}

struct ir_value *llvm_builder_fdemote(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildFPTrunc(builder->builder, llvm_value_from(from), llvm_type_from(to), ""));
}

struct ir_value *llvm_builder_reinterpret(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildBitCast(builder->builder, llvm_value_from(from), llvm_type_from(to), ""));
}

struct ir_value *llvm_builder_ptr_to_int(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(LLVMBuildPtrToInt(builder->builder, llvm_value_from(from), llvm_type_from(to), ""));
}

struct ir_value *llvm_builder_int_to_ptr(struct ir_builder *ctx, struct ir_value *from)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    auto module = container_of(builder->module, struct llvm_module, base);

    LLVMTypeRef ty_ptr = LLVMPointerTypeInContext(module->context, 0);
    return ir_value_from(LLVMBuildIntToPtr(builder->builder, llvm_value_from(from), ty_ptr, ""));
}

struct ir_value *llvm_builder_select(struct ir_builder *ctx, struct ir_value *cond, struct ir_value *lhs,
                                     struct ir_value *rhs)
{
    auto builder = container_of(ctx, struct llvm_builder, base);
    return ir_value_from(
        LLVMBuildSelect(builder->builder, llvm_value_from(cond), llvm_value_from(lhs), llvm_value_from(rhs), ""));
}
