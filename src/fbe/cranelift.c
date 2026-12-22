#include "driver.h"
#include "lir.h"

#include "cranelift-c.h"

#include "linux/align.h"
#include "linux/hashtable.h"
#include "linux/ilog2.h"
#include "linux/math.h"
#include "linux/minmax.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

struct CLModule {
    struct arena arena;
    struct LirModule *module;

    CraneliftContext *context;
    CraneliftObjectModule *object;
    CraneliftTargetFrontendConfig *config;
    CraneliftFunctionBuilderContext *builder;

    FILE *dump;
    DECLARE_HASHTABLE(symbols, 12);
    DECLARE_HASHTABLE(variadics, 8);
};

struct CLSymbolEntry {
    const struct LirSymbol *key;
    uintptr_t value;
    struct hlist_node node;
};

static uintptr_t cl_symbol_get(struct CLModule *ctx, const struct LirSymbol *key)
{
    struct CLSymbolEntry *it;
    hash_for_each_possible (ctx->symbols, it, node, (uintptr_t)key) {
        if (it->key == key)
            return it->value;
    }

    unreachable();
}

static void cl_symbol_put(struct CLModule *ctx, const struct LirSymbol *key, uintptr_t value)
{
    struct CLSymbolEntry *new = arena_bump(&ctx->arena, sizeof *new);
    new->key = key;
    new->value = value;

    hash_add(ctx->symbols, &new->node, (uintptr_t)key);
}

static const char *cl_opt_level(enum opt_level level)
{
    switch (level) {
    case OPT_LEVEL_O0:
        return "none";
    case OPT_LEVEL_OS:
        return "speed_and_size";
    case OPT_LEVEL_O1:
    case OPT_LEVEL_O2:
    case OPT_LEVEL_O3:
    case OPT_LEVEL_O4:
        return "speed";
    default:
        unreachable();
    }
}

static void cl_module_init(struct CLModule *ctx, struct LirModule *module, struct driver *driver, const char *path)
{
    hash_init(ctx->symbols);
    hash_init(ctx->variadics);
    arena_init(&ctx->arena);

    ctx->module = module;
    ctx->dump = driver->asm_only ? fopen(path, "w") : nullptr;

#ifndef NDEBUG
    constexpr bool verify = true;
#else
    constexpr bool verify = false;
#endif

    CraneliftSettingsBuilder *settings = cranelift_settings_builder();
    cranelift_settings_builder_set(settings, "is_pic", "true");
    cranelift_settings_builder_set(settings, "preserve_frame_pointers", "true");
    cranelift_settings_builder_set(settings, "opt_level", cl_opt_level(driver->level));
    cranelift_settings_builder_set(settings, "enable_verifier", verify ? "true" : "false");
    cranelift_settings_builder_set(settings, "regalloc_checker", verify ? "true" : "false");

    CraneliftFlags *flags = cranelift_settings_flags_new(settings);
    CraneliftIsaBuilder *isa_builder = cranelift_isa_lookup_by_name(module->target->triple);
    CraneliftTargetIsa *isa = cranelift_isa_builder_finish(isa_builder, flags);
    CraneliftObjectBuilder *builder = cranelift_object_builder_new(isa, "output");

    ctx->object = cranelift_object_module_new(builder);
    ctx->config = cranelift_object_module_target_config(ctx->object);
    ctx->context = cranelift_object_module_make_context(ctx->object);
    ctx->builder = cranelift_function_builder_context_new();
}

static void cl_module_dispose(struct CLModule *ctx)
{
    arena_dispose(&ctx->arena);
    cranelift_target_frontend_config_dispose(ctx->config);
    cranelift_context_dispose(ctx->context);
    cranelift_function_builder_context_dispose(ctx->builder);
}

struct CLBuilder {
    struct arena arena;
    DECLARE_HASHTABLE(blocks, 10);
    DECLARE_HASHTABLE(results, 12);

    struct CLModule *module;
    struct LirBlock *current;
    struct LirFunction *function;
    CraneliftFunctionBuilder *builder;
};

struct CLBlockEntry {
    const struct LirBlock *key;
    CraneliftBlock value;
    struct hlist_node node;
};

struct CLResultEntry {
    size_t index;
    struct LirInst *inst;
    CraneliftValue value;
    struct hlist_node node;
};

static CraneliftValue cl_value(struct CLBuilder *ctx, struct LirValue *value)
{
    struct CLResultEntry *it;
    hash_for_each_possible (ctx->results, it, node, (uintptr_t)value->inst) {
        if (it->inst == value->inst && it->index == value->index)
            return it->value;
    }

    unreachable();
}

static void cl_result_put(struct CLBuilder *ctx, struct LirInst *inst, size_t index, CraneliftValue value)
{
    struct CLResultEntry *new = arena_bump(&ctx->arena, sizeof *new);
    new->inst = inst;
    new->index = index;
    new->value = value;

    hash_add(ctx->results, &new->node, (uintptr_t)inst);
}

static void cl_block_params(struct CLBuilder *fn, struct LirBlock *block);

static CraneliftBlock cl_block(struct CLBuilder *fn, struct LirBlock *block);

static CraneliftSignature *function_signature_create(struct CLModule *ctx, struct LirSignature *signature);

static void cl_builder_init(struct CLBuilder *ctx, struct CLModule *module, struct LirFunction *function)
{
    hash_init(ctx->blocks);
    hash_init(ctx->results);
    arena_init(&ctx->arena);

    ctx->module = module;
    ctx->function = function;

    CraneliftFunction *func = cranelift_context_func(module->context);
    CraneliftSignature *signature = function_signature_create(module, function->signature);
    cranelift_function_set_signature(func, signature);
    ctx->builder = cranelift_function_builder_new(func, module->builder);
}

static void cl_builder_append(struct CLBuilder *fn, struct LirBlock *block)
{
    fn->current = block;
    cranelift_switch_to_block(fn->builder, cl_block(fn, block));
    cl_block_params(fn, block);
}

static void cl_builder_dispose(struct CLBuilder *ctx)
{
    struct CLModule *module = ctx->module;
    CraneliftFuncId function = cl_symbol_get(module, &ctx->function->symbol);
    arena_dispose(&ctx->arena);

    cranelift_function_builder_seal_all_blocks(ctx->builder);
    cranelift_function_builder_finalize(ctx->builder, module->config);
    cranelift_object_module_define_function(module->object, function, module->context);

    if (module->dump) {
        CraneliftFunction *func = cranelift_context_func(module->context);
        char *text = cranelift_function_display(func);
        fprintf(module->dump, "%s\n", text);
        cranelift_string_dispose(text);
    }

    cranelift_object_module_clear_context(module->object, module->context);
}

static CraneliftType cl_vector_type(struct CLModule *ctx, struct LirVectorType *type)
{
    switch (type->elem->kind) {
    case LIR_TYPE_F16:
        switch (type->count) {
        case 2:
            return CRANELIFT_TYPE_F16X2;
        case 4:
            return CRANELIFT_TYPE_F16X4;
        case 8:
            return CRANELIFT_TYPE_F16X8;
        default:
            unreachable();
        }

    case LIR_TYPE_F32:
        switch (type->count) {
        case 2:
            return CRANELIFT_TYPE_F32X2;
        case 4:
            return CRANELIFT_TYPE_F32X4;
        default:
            unreachable();
        }

    case LIR_TYPE_F64:
        switch (type->count) {
        case 2:
            return CRANELIFT_TYPE_F64X2;
        default:
            unreachable();
        }

    case LIR_TYPE_I8:
        switch (type->count) {
        case 2:
            return CRANELIFT_TYPE_I8X2;
        case 4:
            return CRANELIFT_TYPE_I8X4;
        case 8:
            return CRANELIFT_TYPE_I8X8;
        case 16:
            return CRANELIFT_TYPE_I8X16;
        default:
            unreachable();
        }

    case LIR_TYPE_I16:
        switch (type->count) {
        case 2:
            return CRANELIFT_TYPE_I16X2;
        case 4:
            return CRANELIFT_TYPE_I16X4;
        case 8:
            return CRANELIFT_TYPE_I16X8;
        default:
            unreachable();
        }

    case LIR_TYPE_I32:
        switch (type->count) {
        case 2:
            return CRANELIFT_TYPE_I32X2;
        case 4:
            return CRANELIFT_TYPE_I32X4;
        default:
            unreachable();
        }

    case LIR_TYPE_I64:
        switch (type->count) {
        case 2:
            return CRANELIFT_TYPE_I64X2;
        default:
            unreachable();
        }

    default:
        unreachable();
    }
}

static bool cl_type_is_int(CraneliftType type)
{
    switch (type) {
    case CRANELIFT_TYPE_I8:
    case CRANELIFT_TYPE_I16:
    case CRANELIFT_TYPE_I32:
    case CRANELIFT_TYPE_I64:
    case CRANELIFT_TYPE_I128:
        return true;
    default:
        return false;
    }
}

static CraneliftType cl_builtin_type(struct CLModule *ctx, struct LirType *type)
{
    switch (type->kind) {
    case LIR_TYPE_F16:
        return CRANELIFT_TYPE_F16;

    case LIR_TYPE_F32:
        return CRANELIFT_TYPE_F32;

    case LIR_TYPE_F64:
        return CRANELIFT_TYPE_F64;

    case LIR_TYPE_F128:
        return CRANELIFT_TYPE_F128;

    case LIR_TYPE_I8:
        return CRANELIFT_TYPE_I8;

    case LIR_TYPE_I16:
        return CRANELIFT_TYPE_I16;

    case LIR_TYPE_I32:
        return CRANELIFT_TYPE_I32;

    case LIR_TYPE_I64:
        return CRANELIFT_TYPE_I64;

    case LIR_TYPE_I128:
        return CRANELIFT_TYPE_I128;

    case LIR_TYPE_VECTOR: {
        auto derived = container_of(type, struct LirVectorType, type);
        return cl_vector_type(ctx, derived);
    }

    default:
        unreachable();
    }
}

struct VariadicUsage {
    size_t gp_used;
    size_t fp_used;
    u64 stack_bytes;
};

static void variadic_usage_add_stack(struct VariadicUsage *usage, u64 size)
{
    usage->stack_bytes = ALIGN(usage->stack_bytes, size) + size;
}

static void variadic_usage_add(struct CLModule *ctx, struct VariadicUsage *usage, struct LirType *lir_type)
{
    struct target *target = ctx->module->target;
    CraneliftType type = cl_builtin_type(ctx, lir_type);

    if (type == CRANELIFT_TYPE_I128) {
        if (usage->gp_used + 2 <= target->num_gpregs) {
            if (target_aarch64(target) && !target_darwin(target))
                usage->gp_used = ALIGN(usage->gp_used, 2);

            usage->gp_used += 2;
            return;
        }

        usage->gp_used = target->num_gpregs;
    } else if (!cl_type_is_int(type)) {
        if (usage->fp_used < target->num_fpregs) {
            usage->fp_used++;
            return;
        }
    } else {
        if (usage->gp_used < target->num_gpregs) {
            usage->gp_used++;
            return;
        }
    }

    u64 size = lir_type_sizeof(lir_type);
    if (!target_apple_aarch64(target))
        size = max(size, u64(8));

    variadic_usage_add_stack(usage, size);
}

static void variadic_usage_add_param(struct CLModule *ctx, struct VariadicUsage *usage, struct LirSignatureParam *param)
{
    if (param->kind == LIR_ABI_BYVAL) {
        usage->stack_bytes += param->size;
        return;
    }

    if (param->kind != LIR_ABI_SRET) {
        variadic_usage_add(ctx, usage, param->type);
        return;
    }

    if (target_x86_64(ctx->module->target))
        variadic_usage_add(ctx, usage, lir_type_i64());
}

static struct VariadicUsage variadic_usage(struct CLModule *ctx, struct LirSignature *signature)
{
    struct VariadicUsage usage = {};

    struct LirSignatureParam *it;
    list_for_each_entry (it, &signature->params, node) {
        variadic_usage_add_param(ctx, &usage, it);
    }

    if (target_apple_aarch64(ctx->module->target))
        usage.stack_bytes = ALIGN(usage.stack_bytes, 8);

    return usage;
}

static struct VariadicUsage call_variadic_usage(struct CLModule *ctx, struct LirSignature *signature)
{
    size_t index = 0;
    struct VariadicUsage usage = {0};

    struct LirSignatureParam *it;
    list_for_each_entry (it, &signature->params, node) {
        if (index++ == signature->num_fixed)
            break;

        variadic_usage_add_param(ctx, &usage, it);
    }

    return usage;
}

static CraneliftArgumentExtension cl_argument_extension(enum LirAbiKind kind)
{
    switch (kind) {
    case LIR_ABI_NONE:
        return CRANELIFT_ARGUMENT_EXTENSION_NONE;
    case LIR_ABI_SEXT:
        return CRANELIFT_ARGUMENT_EXTENSION_SEXT;
    case LIR_ABI_UEXT:
        return CRANELIFT_ARGUMENT_EXTENSION_UEXT;
    default:
        unreachable();
    }
}

static void cl_signature_add_param(struct CLModule *ctx, CraneliftSignature *new, struct LirSignatureParam *param)
{
    switch (param->kind) {
    case LIR_ABI_BYVAL:
        cranelift_signature_add_param_struct_argument(new, CRANELIFT_TYPE_I64, param->size);
        break;
    case LIR_ABI_SRET:
        cranelift_signature_add_param_struct_return(new, CRANELIFT_TYPE_I64);
        break;
    default:
        cranelift_signature_add_param(new, cl_builtin_type(ctx, param->type), cl_argument_extension(param->kind));
        break;
    }
}

static CraneliftSignature *signature_create(struct CLModule *ctx, struct LirSignature *signature)
{
    size_t index = 0;
    CraneliftSignature *new = cranelift_object_module_make_signature(ctx->object);

    struct LirSignatureParam *it;
    list_for_each_entry (it, &signature->params, node) {
        if (index++ == signature->num_fixed)
            break;

        cl_signature_add_param(ctx, new, it);
    }

    struct LirSignatureReturn *result;
    list_for_each_entry (result, &signature->returns, node) {
        CraneliftType type = cl_builtin_type(ctx, result->type);
        cranelift_signature_add_return(new, type, cl_argument_extension(result->kind));
    }

    return new;
}

static void signature_add_variadic_padding(struct CLModule *ctx, CraneliftSignature *new,
                                           struct LirSignature *signature)
{
    struct target *target = ctx->module->target;
    struct VariadicUsage usage = call_variadic_usage(ctx, signature);

    for (size_t i = usage.gp_used; i < target->num_gpregs; i++)
        cranelift_signature_add_param(new, CRANELIFT_TYPE_I64, CRANELIFT_ARGUMENT_EXTENSION_NONE);

    for (size_t i = usage.fp_used; i < target->num_fpregs; i++)
        cranelift_signature_add_param(new, CRANELIFT_TYPE_F64, CRANELIFT_ARGUMENT_EXTENSION_NONE);
}

static void signature_add_variadic_params_system_v(struct CLModule *ctx, CraneliftSignature *new,
                                                   struct LirSignature *signature)
{
    size_t index = 0;

    struct LirSignatureParam *it;
    list_for_each_entry (it, &signature->params, node) {
        if (index++ < signature->num_fixed)
            continue;

        cl_signature_add_param(ctx, new, it);
    }
}

static void signature_add_variadic_params_apple_aarch64(struct CLModule *ctx, CraneliftSignature *new,
                                                        struct LirSignature *signature)
{
    size_t index = 0;

    struct LirSignatureParam *param;
    list_for_each_entry (param, &signature->params, node) {
        if (index++ < signature->num_fixed)
            continue;

        if (param->kind == LIR_ABI_BYVAL) {
            cl_signature_add_param(ctx, new, param);
            continue;
        }

        CraneliftType type = cl_builtin_type(ctx, param->type);
        if (type == CRANELIFT_TYPE_I32)
            type = CRANELIFT_TYPE_I64;

        cranelift_signature_add_param(new, type, CRANELIFT_ARGUMENT_EXTENSION_NONE);
    }
}

static CraneliftSignature *call_signature_create(struct CLModule *ctx, struct LirSignature *signature)
{
    CraneliftSignature *new = signature_create(ctx, signature);
    if (!signature->variadic)
        return new;

    if (target_apple_aarch64(ctx->module->target)) {
        if (signature->num_fixed == list_count_nodes(&signature->params))
            return new;

        signature_add_variadic_padding(ctx, new, signature);
        signature_add_variadic_params_apple_aarch64(ctx, new, signature);
    } else {
        signature_add_variadic_params_system_v(ctx, new, signature);
    }

    return new;
}

static CraneliftSignature *function_signature_create(struct CLModule *ctx, struct LirSignature *signature)
{
    CraneliftSignature *new = signature_create(ctx, signature);
    if (!signature->variadic)
        return new;

    if (!target_apple_aarch64(ctx->module->target)) {
        signature_add_variadic_padding(ctx, new, signature);
    }

    return new;
}

static CraneliftValue cl_emit_iconst(struct CLBuilder *fn, struct LirIConstInst *inst)
{
    struct mpi value = inst->value;
    CraneliftType cranelift_type = cl_builtin_type(fn->module, inst->type);
    if (cranelift_type == CRANELIFT_TYPE_I128) {
        CraneliftValue lo = cranelift_iconst(fn->builder, CRANELIFT_TYPE_I64, value.lo);
        CraneliftValue hi = cranelift_iconst(fn->builder, CRANELIFT_TYPE_I64, value.hi);
        return cranelift_iconcat(fn->builder, lo, hi);
    }

    return cranelift_iconst(fn->builder, cranelift_type, value.lo);
}

static CraneliftValue cl_emit_fconst(struct CLBuilder *ctx, struct LirFConstInst *inst)
{
    switch (inst->type->kind) {
    case LIR_TYPE_F16: {
        struct mpi bits = mpf_to_mpi(inst->value);
        return cranelift_f16const(ctx->builder, mpi_to_u64(bits));
    }

    case LIR_TYPE_F32:
        return cranelift_f32const(ctx->builder, mpf_to_f64(inst->value));

    case LIR_TYPE_F64:
        return cranelift_f64const(ctx->builder, mpf_to_f64(inst->value));

    case LIR_TYPE_F128: {
        u8 bytes[16];
        mpf_memcpy(bytes, inst->value);

        CraneliftConstant constant = cranelift_constants_insert(ctx->builder, bytes, sizeof bytes);
        return cranelift_f128const(ctx->builder, constant);
    }

    default:
        unreachable();
    }
}

static CraneliftValue *cl_values(struct CLBuilder *ctx, struct LirValue *args[], size_t count)
{
    CraneliftValue *values = arena_bump(&ctx->arena, count * sizeof(CraneliftValue));
    for (size_t i = 0; i < count; i++) {
        values[i] = cl_value(ctx, args[i]);
    }

    return values;
}

static size_t count_block_arguments(struct LirBlock *block)
{
    size_t count = 0;

    struct LirInst *it;
    list_for_each_entry (it, &block->insts, node) {
        if (it->kind != LIR_INST_PHI)
            break;

        count++;
    }

    return count;
}

static CraneliftValue *cl_block_arguments(struct CLBuilder *ctx, struct LirBlock *block, size_t *count)
{
    *count = count_block_arguments(block);
    CraneliftValue *args = arena_bump(&ctx->arena, *count * sizeof(CraneliftValue));

    size_t index = 0;
    struct LirInst *inst;
    list_for_each_entry (inst, &block->insts, node) {
        if (inst->kind != LIR_INST_PHI)
            break;

        auto phi = container_of(inst, struct LirPhiInst, inst);

        struct LirPhiIncoming *it, *found = nullptr;
        list_for_each_entry (it, &phi->incomings, node) {
            if (it->block == ctx->current) {
                found = it;
                break;
            }
        }

        assert(found != nullptr);
        args[index++] = cl_value(ctx, found->value);
    }

    assert(index == *count);
    return args;
}

static CraneliftValue *cl_call_values_apple_aarch64(struct CLBuilder *ctx, struct LirSignature *signature,
                                                    struct LirValue *args[], size_t *count)
{
    size_t num_args = list_count_nodes(&signature->params);
    if (signature->num_fixed == num_args) {
        *count = num_args;
        return cl_values(ctx, args, num_args);
    }

    struct CLModule *module = ctx->module;
    struct target *target = module->module->target;
    struct VariadicUsage usage = call_variadic_usage(module, signature);

    size_t gp_padding = target->num_gpregs - usage.gp_used;
    size_t fp_padding = target->num_fpregs - usage.fp_used;
    *count = gp_padding + fp_padding + num_args;

    size_t index = 0;
    CraneliftValue *argv = arena_bump(&ctx->arena, *count * sizeof(CraneliftValue));

    for (size_t i = 0; i < signature->num_fixed; i++)
        argv[index++] = cl_value(ctx, *args++);

    for (size_t i = 0; i < gp_padding; i++) {
        argv[index++] = cranelift_iconst(ctx->builder, CRANELIFT_TYPE_I64, 0);
    }

    for (size_t i = 0; i < fp_padding; i++) {
        argv[index++] = cranelift_f64const(ctx->builder, 0);
    }

    for (size_t i = signature->num_fixed; i < num_args; i++) {
        struct LirValue *arg = *args++;
        CraneliftValue value = cl_value(ctx, arg);
        if (cl_builtin_type(module, arg->type) == CRANELIFT_TYPE_I32) {
            value = cranelift_uextend(ctx->builder, CRANELIFT_TYPE_I64, value);
        }

        argv[index++] = value;
    }

    return argv;
}

static CraneliftValue *cl_call_values(struct CLBuilder *ctx, struct LirSignature *signature, struct LirValue *args[],
                                      size_t *count)
{
    if (signature->variadic && target_apple_aarch64(ctx->module->module->target))
        return cl_call_values_apple_aarch64(ctx, signature, args, count);

    *count = list_count_nodes(&signature->params);
    return cl_values(ctx, args, *count);
}

struct VariadicThunk {
    u8 fp_used;
    CraneliftFuncId function;
    struct LirFunction *callee;
    struct hlist_node node;
};

static CraneliftFuncId cl_thunk_define(struct CLModule *ctx, const u8 bytes[], size_t num_bytes,
                                       const CraneliftModuleReloc relocs[], size_t num_relocs)
{
    CraneliftSignature *signature = cranelift_object_module_make_signature(ctx->object);
    CraneliftFuncId function = cranelift_object_module_declare_anonymous_function(ctx->object, signature);
    cranelift_object_module_define_function_bytes(ctx->object, function, 1, bytes, num_bytes, relocs, num_relocs);
    return function;
}

static CraneliftFuncId cl_variadic_thunk_x86_64(struct CLModule *ctx, struct LirFunction *callee, u8 fp_used)
{
    struct VariadicThunk *it;
    hash_for_each_possible (ctx->variadics, it, node, (uintptr_t)callee) {
        if (it->callee == callee && it->fp_used == fp_used)
            return it->function;
    }

    // movb $fp_used, %al; jmp rel32
    u8 bytes[7] = {0xb0, fp_used, 0xe9};
    CraneliftModuleReloc reloc = {
        .offset = 3,
        .kind = CRANELIFT_RELOC_X86_CALL_PLT_REL4,
        .namespace = 0,
        .index = cl_symbol_get(ctx, &callee->symbol),
        .addend = -4,
    };

    struct VariadicThunk *new = arena_bump(&ctx->arena, sizeof *new);
    new->callee = callee;
    new->fp_used = fp_used;
    new->function = cl_thunk_define(ctx, bytes, sizeof bytes, &reloc, 1);

    hash_add(ctx->variadics, &new->node, (uintptr_t)callee);
    return new->function;
}

static CraneliftFuncId cl_variadic_thunk_indirect_x86_64(struct CLModule *ctx, struct VariadicUsage usage)
{
    // movb $fp_used, %al
    u8 bytes[9] = {0xb0, usage.fp_used};
    size_t num_bytes = 2;

    if (usage.gp_used < 6) {
        // rdi, rsi, rdx, rcx, r8, r9
        static const u8 regs[] = {7, 6, 2, 1, 0, 1};
        if (usage.gp_used >= 4) {
            // REX.B
            bytes[num_bytes++] = 0x41;
        }

        // jmp *reg
        bytes[num_bytes++] = 0xff;
        bytes[num_bytes++] = 0xe0 | regs[usage.gp_used];
    } else {
        // jmp *disp32(%rsp)
        bytes[num_bytes++] = 0xff;
        bytes[num_bytes++] = 0xa4;
        bytes[num_bytes++] = 0x24;

        u32 offset = ALIGN(usage.stack_bytes, 8) + 8;
        for (size_t i = 0; i < 4; i++) {
            bytes[num_bytes++] = offset >> (i * 8);
        }
    }

    return cl_thunk_define(ctx, bytes, num_bytes, nullptr, 0);
}

static CraneliftFuncRef cl_import_function(struct CLBuilder *ctx, CraneliftFuncId callee, CraneliftSignature *signature)
{
    CraneliftSigRef sig_ref = cranelift_import_signature(ctx->builder, signature);
    CraneliftUserExternalNameRef name = cranelift_declare_imported_user_function(ctx->builder, 0, callee);
    return cranelift_import_function(ctx->builder, name, sig_ref, true);
}

static CraneliftInst cl_call(struct CLBuilder *ctx, struct LirCallInst *inst)
{
    struct CLModule *module = ctx->module;
    struct LirFunction *function = inst->function;
    struct LirSignature *signature = inst->signature;

    size_t count;
    CraneliftValue *values = cl_call_values(ctx, signature, inst->args, &count);

    if (!signature->variadic) {
        CraneliftFuncId callee = cl_symbol_get(module, &function->symbol);
        CraneliftFuncRef func_ref = cranelift_object_module_declare_func_in_func(module->object, callee, ctx->builder);
        cranelift_ext_func_set_colocated(ctx->builder, func_ref, true);
        return cranelift_call(ctx->builder, func_ref, values, count);
    }

    CraneliftFuncId callee;
    if (target_x86_64(module->module->target)) {
        struct VariadicUsage usage = variadic_usage(module, signature);
        callee = cl_variadic_thunk_x86_64(module, function, usage.fp_used);
    } else {
        callee = cl_symbol_get(module, &function->symbol);
    }

    CraneliftSignature *new = call_signature_create(module, signature);
    CraneliftFuncRef func_ref = cl_import_function(ctx, callee, new);
    return cranelift_call(ctx->builder, func_ref, values, count);
}

static CraneliftInst cl_call_indirect(struct CLBuilder *ctx, struct LirCallIndirectInst *inst)
{
    struct LirSignature *signature = inst->signature;
    CraneliftSignature *new = call_signature_create(ctx->module, signature);

    CraneliftValue callee = cl_value(ctx, inst->callee);
    if (signature->variadic && target_x86_64(ctx->module->module->target)) {
        size_t count = list_count_nodes(&signature->params);
        CraneliftValue *values = arena_bump(&ctx->arena, (count + 1) * sizeof(CraneliftValue));

        for (size_t i = 0; i < count; i++) {
            values[i] = cl_value(ctx, inst->args[i]);
        }

        values[count++] = callee;
        cranelift_signature_add_param(new, CRANELIFT_TYPE_I64, CRANELIFT_ARGUMENT_EXTENSION_NONE);

        struct VariadicUsage usage = variadic_usage(ctx->module, signature);
        CraneliftFuncId thunk = cl_variadic_thunk_indirect_x86_64(ctx->module, usage);
        CraneliftFuncRef func_ref = cl_import_function(ctx, thunk, new);
        return cranelift_call(ctx->builder, func_ref, values, count);
    }

    size_t count;
    CraneliftValue *values = cl_call_values(ctx, signature, inst->args, &count);
    CraneliftSigRef sig_ref = cranelift_import_signature(ctx->builder, new);
    return cranelift_call_indirect(ctx->builder, sig_ref, callee, values, count);
}

static void cl_emit_br_table(struct CLBuilder *ctx, struct LirBrTableInst *inst)
{
    CraneliftBlock *blocks = arena_bump(&ctx->arena, inst->count * sizeof(CraneliftBlock));
    for (size_t i = 0; i < inst->count; i++) {
        blocks[i] = cl_block(ctx, inst->blocks[i]);
    }

    CraneliftValue index = cl_value(ctx, inst->index);
    CraneliftBlock else_block = cl_block(ctx, inst->else_block);
    CraneliftJumpTable jump_table = cranelift_create_jump_table(ctx->builder, else_block, blocks, inst->count);
    cranelift_br_table(ctx->builder, index, jump_table);
}

static CraneliftValue cl_address(struct CLBuilder *ctx, struct LirValue *value, s32 *offset)
{
    *offset = 0;
    while (value->inst->kind == LIR_INST_IADD) {
        auto iadd = container_of(value->inst, struct LirBinaryInst, inst);
        if (iadd->rhs->inst->kind != LIR_INST_ICONST)
            break;

        auto iconst = container_of(iadd->rhs->inst, struct LirIConstInst, inst);
        *offset += mpi_to_u64(iconst->value);
        value = iadd->lhs;
    }

    return cl_value(ctx, value);
}

static CraneliftMemFlags cl_mem_flags(struct CLBuilder *ctx, bool aligned)
{
    CraneliftMemFlags flags = cranelift_mem_flags_new(ctx->builder);
    return cranelift_mem_flags_with_aligned(ctx->builder, flags, aligned);
}

static CraneliftValue cl_bitcast(struct CLBuilder *ctx, CraneliftType type, CraneliftValue value)
{
    CraneliftMemFlags flags = cranelift_mem_flags_new(ctx->builder);
    flags = cranelift_mem_flags_with_endianness(ctx->builder, flags, CRANELIFT_ENDIANNESS_LITTLE);
    return cranelift_bitcast(ctx->builder, type, flags, value);
}

static void cl_emit_va_start_x86_64(struct CLBuilder *ctx, struct LirValue *ptr)
{
    struct LirSignature *sig = ctx->function->signature;
    struct VariadicUsage usage = variadic_usage(ctx->module, sig);

    CraneliftValue fp = cranelift_get_frame_pointer(ctx->builder, CRANELIFT_TYPE_I64);
    CraneliftValue overflow = cranelift_iadd_imm_s(ctx->builder, fp, 16 + usage.stack_bytes);

    CraneliftStackSlot reg_slot = cranelift_create_sized_stack_slot(ctx->builder, 176, ilog2(16));
    CraneliftValue reg_save = cranelift_stack_addr(ctx->builder, CRANELIFT_TYPE_I64, reg_slot, 0);
    CraneliftBlock entry = cl_block(ctx, list_first_entry(&ctx->function->blocks, struct LirBlock, node));
    CraneliftMemFlags aligned = cl_mem_flags(ctx, true);

    size_t gp_idx = 0;
    size_t fp_idx = 0;
    size_t index = 0;

    struct LirSignatureParam *it;
    list_for_each_entry (it, &sig->params, node) {
        if (it->kind == LIR_ABI_BYVAL) {
            index++;
            continue;
        }

        if (it->kind == LIR_ABI_SRET) {
            CraneliftValue param = cranelift_block_param(ctx->builder, entry, index++);
            if (gp_idx < 6)
                cranelift_store(ctx->builder, aligned, param, reg_save, gp_idx++ * 8);

            continue;
        }

        CraneliftType type = cl_builtin_type(ctx->module, it->type);
        CraneliftValue param = cranelift_block_param(ctx->builder, entry, index++);

        bool natural = lir_type_sizeof(it->type) <= 8;
        CraneliftMemFlags flags = cl_mem_flags(ctx, natural);

        if (type == CRANELIFT_TYPE_I128) {
            if (gp_idx + 2 <= 6) {
                cranelift_store(ctx->builder, flags, param, reg_save, gp_idx * 8);
                gp_idx += 2;
            } else {
                gp_idx = 6;
            }
            continue;
        }

        if (!cl_type_is_int(type)) {
            if (fp_idx < 8)
                cranelift_store(ctx->builder, flags, param, reg_save, 48 + fp_idx++ * 16);
        } else {
            if (gp_idx < 6)
                cranelift_store(ctx->builder, flags, param, reg_save, gp_idx++ * 8);
        }
    }

    while (gp_idx < 6) {
        CraneliftValue param = cranelift_block_param(ctx->builder, entry, index++);
        cranelift_store(ctx->builder, aligned, param, reg_save, gp_idx++ * 8);
    }

    while (fp_idx < 8) {
        CraneliftValue param = cranelift_block_param(ctx->builder, entry, index++);
        cranelift_store(ctx->builder, aligned, param, reg_save, 48 + fp_idx++ * 16);
    }

    CraneliftValue addr = cl_value(ctx, ptr);
    CraneliftValue gp_offset = cranelift_iconst(ctx->builder, CRANELIFT_TYPE_I32, usage.gp_used * 8);
    CraneliftValue fp_offset = cranelift_iconst(ctx->builder, CRANELIFT_TYPE_I32, 48 + usage.fp_used * 16);
    cranelift_store(ctx->builder, aligned, gp_offset, addr, 0);
    cranelift_store(ctx->builder, aligned, fp_offset, addr, 4);
    cranelift_store(ctx->builder, aligned, overflow, addr, 8);
    cranelift_store(ctx->builder, aligned, reg_save, addr, 16);
}

static void cl_emit_va_start_aarch64_linux(struct CLBuilder *ctx, struct LirValue *ptr, struct VariadicUsage usage,
                                           CraneliftValue va_start_addr)
{
    struct CLModule *module = ctx->module;
    struct LirSignature *sig = ctx->function->signature;

    CraneliftStackSlot gr_slot = cranelift_create_sized_stack_slot(ctx->builder, 64, ilog2(8));
    CraneliftValue gr_base = cranelift_stack_addr(ctx->builder, CRANELIFT_TYPE_I64, gr_slot, 0);
    CraneliftStackSlot vr_slot = cranelift_create_sized_stack_slot(ctx->builder, 128, ilog2(16));
    CraneliftValue vr_base = cranelift_stack_addr(ctx->builder, CRANELIFT_TYPE_I64, vr_slot, 0);
    CraneliftBlock entry = cl_block(ctx, list_first_entry(&ctx->function->blocks, struct LirBlock, node));
    CraneliftMemFlags aligned = cl_mem_flags(ctx, true);

    size_t gp_idx = 0;
    size_t fp_idx = 0;
    size_t index = 0;

    struct LirSignatureParam *it;
    list_for_each_entry (it, &sig->params, node) {
        if (it->kind == LIR_ABI_BYVAL) {
            index++;
            continue;
        }

        if (it->kind == LIR_ABI_SRET) {
            index++;
            continue;
        }

        CraneliftType type = cl_builtin_type(module, it->type);
        CraneliftValue param = cranelift_block_param(ctx->builder, entry, index++);

        bool natural = lir_type_sizeof(it->type) <= 8;
        CraneliftMemFlags flags = cl_mem_flags(ctx, natural);

        if (type == CRANELIFT_TYPE_I128) {
            if (gp_idx + 2 <= 8) {
                gp_idx = ALIGN(gp_idx, 2);
                cranelift_store(ctx->builder, flags, param, gr_base, gp_idx * 8);
                gp_idx += 2;
            } else {
                gp_idx = 8;
            }
            continue;
        }

        if (!cl_type_is_int(type)) {
            if (fp_idx < 8)
                cranelift_store(ctx->builder, flags, param, vr_base, fp_idx++ * 16);
        } else {
            if (gp_idx < 8)
                cranelift_store(ctx->builder, flags, param, gr_base, gp_idx++ * 8);
        }
    }

    while (gp_idx < 8) {
        CraneliftValue param = cranelift_block_param(ctx->builder, entry, index++);
        cranelift_store(ctx->builder, aligned, param, gr_base, gp_idx++ * 8);
    }

    while (fp_idx < 8) {
        CraneliftValue param = cranelift_block_param(ctx->builder, entry, index++);
        cranelift_store(ctx->builder, aligned, param, vr_base, fp_idx++ * 16);
    }

    size_t gr_offs = usage.gp_used * 8 - 64;
    size_t vr_offs = usage.fp_used * 16 - 128;
    CraneliftValue gr_top = cranelift_iadd_imm_s(ctx->builder, gr_base, 64);
    CraneliftValue vr_top = cranelift_iadd_imm_s(ctx->builder, vr_base, 128);

    CraneliftValue addr = cl_value(ctx, ptr);
    CraneliftValue gr_offset = cranelift_iconst(ctx->builder, CRANELIFT_TYPE_I32, gr_offs);
    CraneliftValue vr_offset = cranelift_iconst(ctx->builder, CRANELIFT_TYPE_I32, vr_offs);
    cranelift_store(ctx->builder, aligned, va_start_addr, addr, 0);
    cranelift_store(ctx->builder, aligned, gr_top, addr, 8);
    cranelift_store(ctx->builder, aligned, vr_top, addr, 16);
    cranelift_store(ctx->builder, aligned, gr_offset, addr, 24);
    cranelift_store(ctx->builder, aligned, vr_offset, addr, 28);
}

static void cl_emit_va_start_aarch64(struct CLBuilder *ctx, struct LirValue *ptr)
{
    struct CLModule *module = ctx->module;
    struct VariadicUsage usage = variadic_usage(module, ctx->function->signature);

    CraneliftValue fp = cranelift_get_frame_pointer(ctx->builder, CRANELIFT_TYPE_I64);
    CraneliftValue va_start_addr = cranelift_iadd_imm_s(ctx->builder, fp, 16 + usage.stack_bytes);

    struct target *target = module->module->target;
    if (target_linux(target)) {
        cl_emit_va_start_aarch64_linux(ctx, ptr, usage, va_start_addr);
        return;
    }

    CraneliftValue addr = cl_value(ctx, ptr);
    CraneliftMemFlags aligned = cl_mem_flags(ctx, true);
    cranelift_store(ctx->builder, aligned, va_start_addr, addr, 0);
}

static void cl_emit_va_start(struct CLBuilder *ctx, struct LirValue *ptr)
{
    struct target *target = ctx->module->module->target;
    if (target_x86_64(target)) {
        cl_emit_va_start_x86_64(ctx, ptr);
        return;
    }

    if (target_aarch64(target)) {
        cl_emit_va_start_aarch64(ctx, ptr);
        return;
    }

    unreachable();
}

static CraneliftValue cl_emit_atomic_rmw(struct CLBuilder *ctx, struct LirAtomicRMWInst *inst)
{
    CraneliftAtomicRmwOp op;
    switch (inst->kind) {
    case LIR_INST_ATOMIC_RMW_XCHG:
        op = CRANELIFT_ATOMIC_RMW_OP_XCHG;
        break;
    case LIR_INST_ATOMIC_RMW_ADD:
        op = CRANELIFT_ATOMIC_RMW_OP_ADD;
        break;
    case LIR_INST_ATOMIC_RMW_SUB:
        op = CRANELIFT_ATOMIC_RMW_OP_SUB;
        break;
    case LIR_INST_ATOMIC_RMW_AND:
        op = CRANELIFT_ATOMIC_RMW_OP_AND;
        break;
    case LIR_INST_ATOMIC_RMW_NAND:
        op = CRANELIFT_ATOMIC_RMW_OP_NAND;
        break;
    case LIR_INST_ATOMIC_RMW_OR:
        op = CRANELIFT_ATOMIC_RMW_OP_OR;
        break;
    case LIR_INST_ATOMIC_RMW_XOR:
        op = CRANELIFT_ATOMIC_RMW_OP_XOR;
        break;
    case LIR_INST_ATOMIC_RMW_SMAX:
        op = CRANELIFT_ATOMIC_RMW_OP_SMAX;
        break;
    case LIR_INST_ATOMIC_RMW_SMIN:
        op = CRANELIFT_ATOMIC_RMW_OP_SMIN;
        break;
    case LIR_INST_ATOMIC_RMW_UMAX:
        op = CRANELIFT_ATOMIC_RMW_OP_UMAX;
        break;
    case LIR_INST_ATOMIC_RMW_UMIN:
        op = CRANELIFT_ATOMIC_RMW_OP_UMIN;
        break;
    default:
        unreachable();
    }

    CraneliftValue addr = cl_value(ctx, inst->addr);
    CraneliftValue value = cl_value(ctx, inst->value);
    CraneliftType type = cl_builtin_type(ctx->module, inst->value->type);

    bool aligned = inst->alignment >= lir_type_sizeof(inst->value->type);
    CraneliftMemFlags flags = cl_mem_flags(ctx, aligned);

    return cranelift_atomic_rmw(ctx->builder, type, flags, op, addr, value);
}

static CraneliftValue cl_emit_bitrev(struct CLBuilder *ctx, struct LirUnaryInst *inst)
{
    CraneliftValue value = cl_value(ctx, inst->value);
    if (inst->value->type->kind != LIR_TYPE_VECTOR)
        return cranelift_bitrev(ctx->builder, value);

    auto type = container_of(inst->value->type, struct LirVectorType, type);

    CraneliftValue result = value;
    for (u32 i = 0; i < type->count; i++) {
        CraneliftValue lane = cranelift_extractlane(ctx->builder, value, i);
        result = cranelift_insertlane(ctx->builder, result, cranelift_bitrev(ctx->builder, lane), i);
    }

    return result;
}

static CraneliftValue cl_emit_clz(struct CLBuilder *ctx, struct LirUnaryInst *inst)
{
    CraneliftValue value = cl_value(ctx, inst->value);
    if (inst->value->type->kind != LIR_TYPE_VECTOR)
        return cranelift_clz(ctx->builder, value);

    auto type = container_of(inst->value->type, struct LirVectorType, type);

    CraneliftValue result = value;
    for (u32 i = 0; i < type->count; i++) {
        CraneliftValue lane = cranelift_extractlane(ctx->builder, value, i);
        result = cranelift_insertlane(ctx->builder, result, cranelift_clz(ctx->builder, lane), i);
    }

    return result;
}

static bool cl_shift_amount(struct CLBuilder *ctx, struct LirBinaryInst *inst, CraneliftValue *amount)
{
    struct LirValue *rhs = inst->rhs;
    if (rhs->type->kind != LIR_TYPE_VECTOR) {
        *amount = cl_value(ctx, rhs);
        return true;
    }

    if (rhs->inst->kind != LIR_INST_VCONST)
        return false;

    auto derived = container_of(rhs->inst, struct LirVConstInst, inst);
    auto type = container_of(rhs->type, struct LirVectorType, type);

    u64 size = lir_type_sizeof(type->elem);
    for (u32 i = 1; i < type->count; i++) {
        if (memcmp(derived->bytes, derived->bytes + i * size, size))
            return false;
    }

    *amount = cranelift_iconst(ctx->builder, CRANELIFT_TYPE_I8, derived->bytes[0]);
    return true;
}

static CraneliftValue cl_emit_ishl(struct CLBuilder *ctx, struct LirBinaryInst *inst)
{
    CraneliftValue value = cl_value(ctx, inst->lhs);

    CraneliftValue amount;
    if (cl_shift_amount(ctx, inst, &amount))
        return cranelift_ishl(ctx->builder, value, amount);

    auto type = container_of(inst->lhs->type, struct LirVectorType, type);
    CraneliftValue amounts = cl_value(ctx, inst->rhs);

    CraneliftValue result = value;
    for (u32 i = 0; i < type->count; i++) {
        CraneliftValue lane = cranelift_extractlane(ctx->builder, value, i);
        amount = cranelift_extractlane(ctx->builder, amounts, i);
        result = cranelift_insertlane(ctx->builder, result, cranelift_ishl(ctx->builder, lane, amount), i);
    }

    return result;
}

static CraneliftValue cl_emit_ushr(struct CLBuilder *ctx, struct LirBinaryInst *inst)
{
    CraneliftValue value = cl_value(ctx, inst->lhs);

    CraneliftValue amount;
    if (cl_shift_amount(ctx, inst, &amount))
        return cranelift_ushr(ctx->builder, value, amount);

    auto type = container_of(inst->lhs->type, struct LirVectorType, type);
    CraneliftValue amounts = cl_value(ctx, inst->rhs);

    CraneliftValue result = value;
    for (u32 i = 0; i < type->count; i++) {
        CraneliftValue lane = cranelift_extractlane(ctx->builder, value, i);
        amount = cranelift_extractlane(ctx->builder, amounts, i);
        result = cranelift_insertlane(ctx->builder, result, cranelift_ushr(ctx->builder, lane, amount), i);
    }

    return result;
}

static CraneliftValue cl_emit_sshr(struct CLBuilder *ctx, struct LirBinaryInst *inst)
{
    CraneliftValue value = cl_value(ctx, inst->lhs);

    CraneliftValue amount;
    if (cl_shift_amount(ctx, inst, &amount))
        return cranelift_sshr(ctx->builder, value, amount);

    auto type = container_of(inst->lhs->type, struct LirVectorType, type);
    CraneliftValue amounts = cl_value(ctx, inst->rhs);

    CraneliftValue result = value;
    for (u32 i = 0; i < type->count; i++) {
        CraneliftValue lane = cranelift_extractlane(ctx->builder, value, i);
        amount = cranelift_extractlane(ctx->builder, amounts, i);
        result = cranelift_insertlane(ctx->builder, result, cranelift_sshr(ctx->builder, lane, amount), i);
    }

    return result;
}

static CraneliftValue cl_widen(struct CLBuilder *ctx, CraneliftValue value, struct LirType *type)
{
    auto vector = container_of(type, struct LirVectorType, type);

    // note: a 64-bit vector is computed as the low half of a 128-bit one with twice the lanes.
    struct LirVectorType *wide = lir_type_vector(ctx->module->module, vector->elem, vector->count * 2);

    value = cl_bitcast(ctx, CRANELIFT_TYPE_I64, value);
    value = cranelift_scalar_to_vector(ctx->builder, CRANELIFT_TYPE_I64X2, value);
    return cl_bitcast(ctx, cl_vector_type(ctx->module, wide), value);
}

static CraneliftValue cl_emit_ireduce(struct CLBuilder *ctx, struct LirCastInst *inst)
{
    CraneliftValue value = cl_value(ctx, inst->value);
    if (inst->type->kind != LIR_TYPE_VECTOR)
        return cranelift_ireduce(ctx->builder, cl_builtin_type(ctx->module, inst->type), value);

    // note: the even lanes of the vector seen with half as wide lanes are its truncated lanes.
    auto type = container_of(inst->type, struct LirVectorType, type);
    u64 size = lir_type_sizeof(type->elem);

    u8 mask[16] = {};
    for (u64 i = 0; i < type->count * size; i++) {
        mask[i] = i / size * size * 2 + i % size;
    }

    CraneliftImmediate immediate = cranelift_immediates_push(ctx->builder, mask, sizeof mask);
    value = cl_bitcast(ctx, CRANELIFT_TYPE_I8X16, value);
    value = cranelift_shuffle(ctx->builder, value, value, immediate);

    value = cl_bitcast(ctx, CRANELIFT_TYPE_I64X2, value);
    value = cranelift_extractlane(ctx->builder, value, 0);

    return cl_bitcast(ctx, cl_vector_type(ctx->module, type), value);
}

static CraneliftValue cl_emit_sextend(struct CLBuilder *ctx, struct LirCastInst *inst)
{
    CraneliftValue value = cl_value(ctx, inst->value);
    if (inst->type->kind != LIR_TYPE_VECTOR)
        return cranelift_sextend(ctx->builder, cl_builtin_type(ctx->module, inst->type), value);

    return cranelift_swiden_low(ctx->builder, cl_widen(ctx, value, inst->value->type));
}

static CraneliftValue cl_emit_uextend(struct CLBuilder *ctx, struct LirCastInst *inst)
{
    CraneliftValue value = cl_value(ctx, inst->value);
    if (inst->type->kind != LIR_TYPE_VECTOR)
        return cranelift_uextend(ctx->builder, cl_builtin_type(ctx->module, inst->type), value);

    return cranelift_uwiden_low(ctx->builder, cl_widen(ctx, value, inst->value->type));
}

static CraneliftValue cl_emit_select(struct CLBuilder *ctx, struct LirSelectInst *inst)
{
    CraneliftValue cond = cl_value(ctx, inst->cond);
    CraneliftValue then_value = cl_value(ctx, inst->then_value);
    CraneliftValue else_value = cl_value(ctx, inst->else_value);

    if (inst->cond->type->kind != LIR_TYPE_VECTOR)
        return cranelift_select(ctx->builder, cond, then_value, else_value);

    struct LirType *type = inst->then_value->type;
    if (!lir_type_equal(inst->cond->type, type)) {
        cond = cl_bitcast(ctx, cl_builtin_type(ctx->module, type), cond);
    }

    return cranelift_bitselect(ctx->builder, cond, then_value, else_value);
}

static void cl_call_results(struct CLBuilder *ctx, struct LirInst *inst, struct LirSignature *signature,
                            CraneliftInst call)
{
    size_t num_results = list_count_nodes(&signature->returns);
    for (size_t i = 0; i < num_results; i++) {
        CraneliftValue value = cranelift_inst_result(ctx->builder, call, i);
        cl_result_put(ctx, inst, i, value);
    }
}

static void cl_emit_inst(struct CLBuilder *ctx, struct LirInst *inst)
{
    switch (inst->kind) {
    case LIR_INST_ALLOCA_DYNAMIC:
        report_fatal_error("cranelift backend does not support dynamic stack allocation");

    case LIR_INST_ALLOCA: {
        auto derived = container_of(inst, struct LirAllocaInst, inst);
        CraneliftStackSlot slot =
            cranelift_create_sized_stack_slot(ctx->builder, derived->size, ilog2(derived->alignment));
        CraneliftValue value = cranelift_stack_addr(ctx->builder, CRANELIFT_TYPE_I64, slot, 0);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_ATOMIC_CAS: {
        auto derived = container_of(inst, struct LirAtomicCasInst, inst);
        CraneliftValue addr = cl_value(ctx, derived->addr);
        CraneliftValue expected = cl_value(ctx, derived->expected);
        CraneliftValue desired = cl_value(ctx, derived->desired);

        bool aligned = derived->alignment >= lir_type_sizeof(derived->expected->type);
        CraneliftMemFlags flags = cl_mem_flags(ctx, aligned);

        CraneliftValue value = cranelift_atomic_cas(ctx->builder, flags, addr, expected, desired);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_ATOMIC_LOAD: {
        auto derived = container_of(inst, struct LirLoadInst, inst);
        bool aligned = derived->alignment >= lir_type_sizeof(derived->type);
        CraneliftMemFlags flags = cl_mem_flags(ctx, aligned);

        CraneliftType type = cl_builtin_type(ctx->module, derived->type);
        CraneliftValue src = cl_value(ctx, derived->addr);
        CraneliftValue value = cranelift_atomic_load(ctx->builder, type, flags, src);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_ATOMIC_RMW_ADD:
    case LIR_INST_ATOMIC_RMW_AND:
    case LIR_INST_ATOMIC_RMW_NAND:
    case LIR_INST_ATOMIC_RMW_OR:
    case LIR_INST_ATOMIC_RMW_SMAX:
    case LIR_INST_ATOMIC_RMW_SMIN:
    case LIR_INST_ATOMIC_RMW_SUB:
    case LIR_INST_ATOMIC_RMW_UMAX:
    case LIR_INST_ATOMIC_RMW_UMIN:
    case LIR_INST_ATOMIC_RMW_XCHG:
    case LIR_INST_ATOMIC_RMW_XOR: {
        auto derived = container_of(inst, struct LirAtomicRMWInst, inst);
        CraneliftValue value = cl_emit_atomic_rmw(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_ATOMIC_STORE: {
        auto derived = container_of(inst, struct LirStoreInst, inst);
        bool aligned = derived->alignment >= lir_type_sizeof(derived->src->type);
        CraneliftMemFlags flags = cl_mem_flags(ctx, aligned);

        CraneliftValue src = cl_value(ctx, derived->src);
        CraneliftValue dst = cl_value(ctx, derived->dst);
        cranelift_atomic_store(ctx->builder, flags, src, dst);
        break;
    }

    case LIR_INST_BAND: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_band(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_BITCAST: {
        auto derived = container_of(inst, struct LirCastInst, inst);
        CraneliftValue value = cl_value(ctx, derived->value);
        CraneliftType type = cl_builtin_type(ctx->module, derived->type);
        CraneliftValue result = cl_bitcast(ctx, type, value);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_BITREV: {
        auto derived = container_of(inst, struct LirUnaryInst, inst);
        CraneliftValue value = cl_emit_bitrev(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_BNOT: {
        auto derived = container_of(inst, struct LirUnaryInst, inst);
        CraneliftValue value = cl_value(ctx, derived->value);
        CraneliftValue result = cranelift_bnot(ctx->builder, value);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_BOR: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_bor(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_BR_TABLE: {
        auto derived = container_of(inst, struct LirBrTableInst, inst);
        cl_emit_br_table(ctx, derived);
        break;
    }

    case LIR_INST_BRIF: {
        auto derived = container_of(inst, struct LirBrIfInst, inst);
        size_t num_trues, num_falses;
        CraneliftValue *trues = cl_block_arguments(ctx, derived->then_block, &num_trues);
        CraneliftValue *falses = cl_block_arguments(ctx, derived->else_block, &num_falses);

        CraneliftValue cond = cl_value(ctx, derived->cond);
        CraneliftBlock then_block = cl_block(ctx, derived->then_block);
        CraneliftBlock else_block = cl_block(ctx, derived->else_block);
        cranelift_brif(ctx->builder, cond, then_block, trues, num_trues, else_block, falses, num_falses);
        break;
    }

    case LIR_INST_BSWAP: {
        auto derived = container_of(inst, struct LirUnaryInst, inst);
        CraneliftValue value = cl_value(ctx, derived->value);
        CraneliftValue result = cranelift_bswap(ctx->builder, value);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_BXOR: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_bxor(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_CALL_INDIRECT: {
        auto derived = container_of(inst, struct LirCallIndirectInst, inst);
        CraneliftInst call = cl_call_indirect(ctx, derived);
        cl_call_results(ctx, inst, derived->signature, call);
        break;
    }

    case LIR_INST_CALL: {
        auto derived = container_of(inst, struct LirCallInst, inst);
        CraneliftInst call = cl_call(ctx, derived);
        cl_call_results(ctx, inst, derived->signature, call);
        break;
    }

    case LIR_INST_CEIL: {
        auto derived = container_of(inst, struct LirUnaryInst, inst);
        CraneliftValue value = cl_value(ctx, derived->value);
        CraneliftValue result = cranelift_ceil(ctx->builder, value);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_CLZ: {
        auto derived = container_of(inst, struct LirUnaryInst, inst);
        CraneliftValue value = cl_emit_clz(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_CTZ: {
        auto derived = container_of(inst, struct LirUnaryInst, inst);
        CraneliftValue value = cl_value(ctx, derived->value);
        CraneliftValue result = cranelift_ctz(ctx->builder, value);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_EXTRACTLANE: {
        auto derived = container_of(inst, struct LirExtractLaneInst, inst);
        CraneliftValue vec = cl_value(ctx, derived->vec);
        CraneliftValue value = cranelift_extractlane(ctx->builder, vec, derived->index);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_FABS: {
        auto derived = container_of(inst, struct LirUnaryInst, inst);
        CraneliftValue value = cl_value(ctx, derived->value);
        CraneliftValue result = cranelift_fabs(ctx->builder, value);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FADD: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_fadd(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FCMP_EQ: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_fcmp(ctx->builder, CRANELIFT_FLOAT_CC_EQUAL, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FCMP_GE: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_fcmp(ctx->builder, CRANELIFT_FLOAT_CC_GREATER_THAN_OR_EQUAL, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FCMP_GT: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_fcmp(ctx->builder, CRANELIFT_FLOAT_CC_GREATER_THAN, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FCMP_LE: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_fcmp(ctx->builder, CRANELIFT_FLOAT_CC_LESS_THAN_OR_EQUAL, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FCMP_LT: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_fcmp(ctx->builder, CRANELIFT_FLOAT_CC_LESS_THAN, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FCMP_NE: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_fcmp(ctx->builder, CRANELIFT_FLOAT_CC_NOT_EQUAL, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FCMP_ONE: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_fcmp(ctx->builder, CRANELIFT_FLOAT_CC_ORDERED_NOT_EQUAL, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FCMP_ORD: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_fcmp(ctx->builder, CRANELIFT_FLOAT_CC_ORDERED, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FCMP_UEQ: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_fcmp(ctx->builder, CRANELIFT_FLOAT_CC_UNORDERED_OR_EQUAL, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FCMP_UGE: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result =
            cranelift_fcmp(ctx->builder, CRANELIFT_FLOAT_CC_UNORDERED_OR_GREATER_THAN_OR_EQUAL, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FCMP_UGT: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_fcmp(ctx->builder, CRANELIFT_FLOAT_CC_UNORDERED_OR_GREATER_THAN, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FCMP_ULE: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result =
            cranelift_fcmp(ctx->builder, CRANELIFT_FLOAT_CC_UNORDERED_OR_LESS_THAN_OR_EQUAL, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FCMP_ULT: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_fcmp(ctx->builder, CRANELIFT_FLOAT_CC_UNORDERED_OR_LESS_THAN, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FCMP_UNO: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_fcmp(ctx->builder, CRANELIFT_FLOAT_CC_UNORDERED, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FCONST: {
        auto derived = container_of(inst, struct LirFConstInst, inst);
        CraneliftValue value = cl_emit_fconst(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_FCOPYSIGN: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_fcopysign(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FCVT_FROM_SINT: {
        auto derived = container_of(inst, struct LirCastInst, inst);
        CraneliftValue value = cl_value(ctx, derived->value);
        CraneliftType type = cl_builtin_type(ctx->module, derived->type);
        CraneliftValue result = cranelift_fcvt_from_sint(ctx->builder, type, value);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FCVT_FROM_UINT: {
        auto derived = container_of(inst, struct LirCastInst, inst);
        CraneliftValue value = cl_value(ctx, derived->value);
        CraneliftType type = cl_builtin_type(ctx->module, derived->type);
        CraneliftValue result = cranelift_fcvt_from_uint(ctx->builder, type, value);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FCVT_TO_SINT: {
        auto derived = container_of(inst, struct LirCastInst, inst);
        CraneliftValue value = cl_value(ctx, derived->value);
        CraneliftType type = cl_builtin_type(ctx->module, derived->type);
        CraneliftValue result = cranelift_fcvt_to_sint(ctx->builder, type, value);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FCVT_TO_UINT: {
        auto derived = container_of(inst, struct LirCastInst, inst);
        CraneliftValue value = cl_value(ctx, derived->value);
        CraneliftType type = cl_builtin_type(ctx->module, derived->type);
        CraneliftValue result = cranelift_fcvt_to_uint(ctx->builder, type, value);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FDEMOTE: {
        auto derived = container_of(inst, struct LirCastInst, inst);
        CraneliftValue value = cl_value(ctx, derived->value);
        CraneliftType type = cl_builtin_type(ctx->module, derived->type);
        CraneliftValue result = cranelift_fdemote(ctx->builder, type, value);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FDIV: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_fdiv(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FENCE:
        cranelift_fence(ctx->builder);
        break;

    case LIR_INST_FLOOR: {
        auto derived = container_of(inst, struct LirUnaryInst, inst);
        CraneliftValue value = cl_value(ctx, derived->value);
        CraneliftValue result = cranelift_floor(ctx->builder, value);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FMA: {
        auto derived = container_of(inst, struct LirFMulAddInst, inst);
        CraneliftValue a = cl_value(ctx, derived->a);
        CraneliftValue b = cl_value(ctx, derived->b);
        CraneliftValue c = cl_value(ctx, derived->c);
        CraneliftValue value = cranelift_fma(ctx->builder, a, b, c);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_FMAX: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_fmax(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FMIN: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_fmin(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FMUL: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_fmul(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FNEG: {
        auto derived = container_of(inst, struct LirUnaryInst, inst);
        CraneliftValue value = cl_value(ctx, derived->value);
        CraneliftValue result = cranelift_fneg(ctx->builder, value);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FPROMOTE: {
        auto derived = container_of(inst, struct LirCastInst, inst);
        CraneliftValue value = cl_value(ctx, derived->value);
        CraneliftType type = cl_builtin_type(ctx->module, derived->type);
        CraneliftValue result = cranelift_fpromote(ctx->builder, type, value);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FSUB: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_fsub(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_FUNC_ADDR: {
        auto derived = container_of(inst, struct LirFuncAddrInst, inst);
        struct CLModule *module = ctx->module;
        CraneliftFuncId function = cl_symbol_get(module, &derived->function->symbol);
        CraneliftFuncRef func_ref =
            cranelift_object_module_declare_func_in_func(module->object, function, ctx->builder);
        CraneliftValue addr = cranelift_func_addr(ctx->builder, CRANELIFT_TYPE_I64, func_ref);
        cl_result_put(ctx, inst, 0, addr);
        break;
    }

    case LIR_INST_IABS: {
        auto derived = container_of(inst, struct LirUnaryInst, inst);
        CraneliftValue value = cl_value(ctx, derived->value);
        CraneliftValue result = cranelift_iabs(ctx->builder, value);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_IADD: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_iadd(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_ICMP_EQ: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_icmp(ctx->builder, CRANELIFT_INT_CC_EQUAL, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_ICMP_NE: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_icmp(ctx->builder, CRANELIFT_INT_CC_NOT_EQUAL, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_ICMP_SGE: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_icmp(ctx->builder, CRANELIFT_INT_CC_SIGNED_GREATER_THAN_OR_EQUAL, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_ICMP_SGT: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_icmp(ctx->builder, CRANELIFT_INT_CC_SIGNED_GREATER_THAN, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_ICMP_SLE: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_icmp(ctx->builder, CRANELIFT_INT_CC_SIGNED_LESS_THAN_OR_EQUAL, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_ICMP_SLT: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_icmp(ctx->builder, CRANELIFT_INT_CC_SIGNED_LESS_THAN, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_ICMP_UGE: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_icmp(ctx->builder, CRANELIFT_INT_CC_UNSIGNED_GREATER_THAN_OR_EQUAL, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_ICMP_UGT: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_icmp(ctx->builder, CRANELIFT_INT_CC_UNSIGNED_GREATER_THAN, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_ICMP_ULE: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_icmp(ctx->builder, CRANELIFT_INT_CC_UNSIGNED_LESS_THAN_OR_EQUAL, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_ICMP_ULT: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_icmp(ctx->builder, CRANELIFT_INT_CC_UNSIGNED_LESS_THAN, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_ICONST: {
        auto derived = container_of(inst, struct LirIConstInst, inst);
        cl_result_put(ctx, inst, 0, cl_emit_iconst(ctx, derived));
        break;
    }

    case LIR_INST_IMUL: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_imul(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_INEG: {
        auto derived = container_of(inst, struct LirUnaryInst, inst);
        CraneliftValue value = cl_value(ctx, derived->value);
        CraneliftValue result = cranelift_ineg(ctx->builder, value);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_INSERTLANE: {
        auto derived = container_of(inst, struct LirInsertLaneInst, inst);
        CraneliftValue vec = cl_value(ctx, derived->vec);
        CraneliftValue lane = cl_value(ctx, derived->value);
        CraneliftValue value = cranelift_insertlane(ctx->builder, vec, lane, derived->index);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_IREDUCE: {
        auto derived = container_of(inst, struct LirCastInst, inst);
        CraneliftValue value = cl_emit_ireduce(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_ISHL: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue value = cl_emit_ishl(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_ISUB: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_isub(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_JUMP: {
        auto derived = container_of(inst, struct LirJumpInst, inst);
        size_t num_values;
        CraneliftValue *values = cl_block_arguments(ctx, derived->block, &num_values);
        cranelift_jump(ctx->builder, cl_block(ctx, derived->block), values, num_values);
        break;
    }

    case LIR_INST_LOAD: {
        auto derived = container_of(inst, struct LirLoadInst, inst);
        bool aligned = derived->alignment >= lir_type_sizeof(derived->type);
        CraneliftMemFlags flags = cl_mem_flags(ctx, aligned);

        s32 offset;
        CraneliftType type = cl_builtin_type(ctx->module, derived->type);
        CraneliftValue src = cl_address(ctx, derived->addr, &offset);
        CraneliftValue value = cranelift_load(ctx->builder, type, flags, src, offset);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_NEAREST: {
        auto derived = container_of(inst, struct LirUnaryInst, inst);
        CraneliftValue value = cl_value(ctx, derived->value);
        CraneliftValue result = cranelift_nearest(ctx->builder, value);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_PARAM: {
        auto derived = container_of(inst, struct LirParamInst, inst);
        CraneliftBlock entry = cl_block(ctx, ctx->current);
        CraneliftValue value = cranelift_block_param(ctx->builder, entry, derived->index);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_PHI:
        break;

    case LIR_INST_POPCNT: {
        auto derived = container_of(inst, struct LirUnaryInst, inst);
        CraneliftValue value = cl_value(ctx, derived->value);
        CraneliftValue result = cranelift_popcnt(ctx->builder, value);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_RETURN: {
        auto derived = container_of(inst, struct LirReturnInst, inst);
        size_t count = list_count_nodes(&ctx->function->signature->returns);
        CraneliftValue *values = cl_values(ctx, derived->values, count);
        cranelift_return(ctx->builder, values, count);
        break;
    }

    case LIR_INST_ROTL: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_rotl(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_ROTR: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_rotr(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_SADD_OVERFLOW: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);

        CraneliftValue overflow;
        CraneliftValue result = cranelift_sadd_overflow(ctx->builder, lhs, rhs, &overflow);

        cl_result_put(ctx, inst, 0, result);
        cl_result_put(ctx, inst, 1, overflow);
        break;
    }

    case LIR_INST_SDIV: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_sdiv(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_SELECT: {
        auto derived = container_of(inst, struct LirSelectInst, inst);
        CraneliftValue value = cl_emit_select(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_SEQUENCE_POINT:
        cranelift_sequence_point(ctx->builder);
        break;

    case LIR_INST_SEXTEND: {
        auto derived = container_of(inst, struct LirCastInst, inst);
        CraneliftValue value = cl_emit_sextend(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_SMAX: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_smax(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_SMIN: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_smin(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_SMUL_OVERFLOW: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);

        CraneliftValue overflow;
        CraneliftValue result = cranelift_smul_overflow(ctx->builder, lhs, rhs, &overflow);

        cl_result_put(ctx, inst, 0, result);
        cl_result_put(ctx, inst, 1, overflow);
        break;
    }

    case LIR_INST_SPLAT: {
        auto derived = container_of(inst, struct LirCastInst, inst);
        CraneliftValue value = cl_value(ctx, derived->value);
        CraneliftType type = cl_builtin_type(ctx->module, derived->type);
        CraneliftValue result = cranelift_splat(ctx->builder, type, value);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_SQRT: {
        auto derived = container_of(inst, struct LirUnaryInst, inst);
        CraneliftValue value = cl_value(ctx, derived->value);
        CraneliftValue result = cranelift_sqrt(ctx->builder, value);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_SREM: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_srem(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_SSHR: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue value = cl_emit_sshr(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_SSUB_OVERFLOW: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);

        CraneliftValue overflow;
        CraneliftValue result = cranelift_ssub_overflow(ctx->builder, lhs, rhs, &overflow);

        cl_result_put(ctx, inst, 0, result);
        cl_result_put(ctx, inst, 1, overflow);
        break;
    }

    case LIR_INST_STORE: {
        auto derived = container_of(inst, struct LirStoreInst, inst);
        bool aligned = derived->alignment >= lir_type_sizeof(derived->src->type);
        CraneliftMemFlags flags = cl_mem_flags(ctx, aligned);

        s32 offset;
        CraneliftValue src = cl_value(ctx, derived->src);
        CraneliftValue dst = cl_address(ctx, derived->dst, &offset);
        cranelift_store(ctx->builder, flags, src, dst, offset);
        break;
    }

    case LIR_INST_SYMBOL_VALUE: {
        auto derived = container_of(inst, struct LirSymbolValueInst, inst);
        struct CLModule *module = ctx->module;
        CraneliftDataId data = cl_symbol_get(module, &derived->global->symbol);
        CraneliftGlobalValue global = cranelift_object_module_declare_data_in_func(module->object, data, ctx->builder);
        CraneliftValue addr = cranelift_symbol_value(ctx->builder, CRANELIFT_TYPE_I64, global);
        cl_result_put(ctx, inst, 0, addr);
        break;
    }

    case LIR_INST_TRAP:
        cranelift_trap(ctx->builder, 1);
        break;

    case LIR_INST_TRUNC: {
        auto derived = container_of(inst, struct LirUnaryInst, inst);
        CraneliftValue value = cl_value(ctx, derived->value);
        CraneliftValue result = cranelift_trunc(ctx->builder, value);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_UADD_OVERFLOW: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);

        CraneliftValue overflow;
        CraneliftValue result = cranelift_uadd_overflow(ctx->builder, lhs, rhs, &overflow);

        cl_result_put(ctx, inst, 0, result);
        cl_result_put(ctx, inst, 1, overflow);
        break;
    }

    case LIR_INST_UDIV: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_udiv(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_UEXTEND: {
        auto derived = container_of(inst, struct LirCastInst, inst);
        CraneliftValue value = cl_emit_uextend(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_UMAX: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_umax(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_UMIN: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_umin(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_UMUL_OVERFLOW: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);

        CraneliftValue overflow;
        CraneliftValue result = cranelift_umul_overflow(ctx->builder, lhs, rhs, &overflow);

        cl_result_put(ctx, inst, 0, result);
        cl_result_put(ctx, inst, 1, overflow);
        break;
    }

    case LIR_INST_UREM: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);
        CraneliftValue result = cranelift_urem(ctx->builder, lhs, rhs);
        cl_result_put(ctx, inst, 0, result);
        break;
    }

    case LIR_INST_USHR: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue value = cl_emit_ushr(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_USUB_OVERFLOW: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue lhs = cl_value(ctx, derived->lhs);
        CraneliftValue rhs = cl_value(ctx, derived->rhs);

        CraneliftValue overflow;
        CraneliftValue result = cranelift_usub_overflow(ctx->builder, lhs, rhs, &overflow);

        cl_result_put(ctx, inst, 0, result);
        cl_result_put(ctx, inst, 1, overflow);
        break;
    }

    case LIR_INST_VA_START: {
        auto derived = container_of(inst, struct LirVAInst, inst);
        cl_emit_va_start(ctx, derived->addr);
        break;
    }

    case LIR_INST_VCONST: {
        auto derived = container_of(inst, struct LirVConstInst, inst);
        u64 size = lir_type_sizeof(derived->type);
        CraneliftConstant constant = cranelift_constants_insert(ctx->builder, derived->bytes, size);
        CraneliftType type = cl_builtin_type(ctx->module, derived->type);
        CraneliftValue value = cranelift_vconst(ctx->builder, type, constant);
        cl_result_put(ctx, inst, 0, value);
        break;
    }
    }
}

static void cl_block_params(struct CLBuilder *ctx, struct LirBlock *block)
{
    struct LirBlock *entry = list_first_entry(&ctx->function->blocks, struct LirBlock, node);
    if (block == entry)
        return;

    size_t index = 0;
    CraneliftBlock cranelift_block = cl_block(ctx, block);

    struct LirInst *it;
    list_for_each_entry (it, &block->insts, node) {
        if (it->kind != LIR_INST_PHI)
            break;

        CraneliftValue value = cranelift_block_param(ctx->builder, cranelift_block, index++);
        cl_result_put(ctx, it, 0, value);
    }
}

static CraneliftBlock cl_block(struct CLBuilder *ctx, struct LirBlock *block)
{
    struct CLBlockEntry *it;
    hash_for_each_possible (ctx->blocks, it, node, (uintptr_t)block) {
        if (it->key == block)
            return it->value;
    }

    struct CLBlockEntry *new = arena_bump(&ctx->arena, sizeof *new);
    new->key = block;
    new->value = cranelift_create_block(ctx->builder);
    hash_add(ctx->blocks, &new->node, (uintptr_t)block);

    struct LirBlock *entry = list_first_entry(&ctx->function->blocks, struct LirBlock, node);
    if (block == entry) {
        cranelift_append_block_params_for_function_params(ctx->builder, new->value);
        return new->value;
    }

    struct LirInst *inst;
    list_for_each_entry (inst, &block->insts, node) {
        if (inst->kind != LIR_INST_PHI)
            break;

        auto phi = container_of(inst, struct LirPhiInst, inst);
        CraneliftType type = cl_builtin_type(ctx->module, phi->type);
        cranelift_append_block_param(ctx->builder, new->value, type);
    }

    return new->value;
}

static CraneliftLinkage cl_linkage(enum LirLinkageKind linkage)
{
    switch (linkage) {
    case LIR_LINKAGE_LOCAL:
        return CRANELIFT_LINKAGE_LOCAL;
    case LIR_LINKAGE_IMPORT:
        return CRANELIFT_LINKAGE_IMPORT;
    case LIR_LINKAGE_EXPORT:
        return CRANELIFT_LINKAGE_EXPORT;
    default:
        unreachable();
    }
}

static void cl_declare_globals(struct CLModule *ctx)
{
    struct LirGlobal *it;
    list_for_each_entry (it, &ctx->module->globals, node) {
        CraneliftLinkage linkage = cl_linkage(it->linkage);
        CraneliftDataId value =
            cranelift_object_module_declare_data(ctx->object, it->name, linkage, !it->readonly, false);
        cl_symbol_put(ctx, &it->symbol, value);
    }
}

static void cl_emit_globals(struct CLModule *ctx)
{
    struct LirGlobal *it;
    list_for_each_entry (it, &ctx->module->globals, node) {
        if (!it->init)
            continue;

        struct LirData *init = it->init;
        CraneliftDataId value = cl_symbol_get(ctx, &it->symbol);

        CraneliftDataDescription *description = cranelift_data_description_new();
        cranelift_data_description_set_align(description, init->alignment);

        // note: a writable global initialized only with zero bytes is placed in the zero-initialized data section.
        bool zero = !it->readonly && list_empty(&init->relocations);
        for (size_t i = 0; zero && i < init->size; i++) {
            zero = init->bytes[i] == 0;
        }

        if (zero) {
            cranelift_data_description_define_zeroinit(description, init->size);
        } else {
            cranelift_data_description_define(description, init->bytes, init->size);
        }

        struct LirRelocation *reloc;
        list_for_each_entry (reloc, &init->relocations, node) {
            uintptr_t symbol = cl_symbol_get(ctx, reloc->symbol);
            switch (reloc->symbol->kind) {
            case LIR_SYMBOL_GLOBAL: {
                CraneliftGlobalValue global =
                    cranelift_object_module_declare_data_in_data(ctx->object, symbol, description);
                cranelift_data_description_write_data_addr(description, reloc->offset, global, reloc->addend);
                break;
            }
            case LIR_SYMBOL_FUNCTION: {
                CraneliftFuncRef function =
                    cranelift_object_module_declare_func_in_data(ctx->object, symbol, description);
                cranelift_data_description_write_function_addr(description, reloc->offset, function);
                break;
            }
            }
        }

        cranelift_object_module_define_data(ctx->object, value, description);
    }
}

static void cl_declare_functions(struct CLModule *ctx)
{
    struct LirFunction *it;
    list_for_each_entry (it, &ctx->module->functions, node) {
        CraneliftLinkage linkage = cl_linkage(it->linkage);
        CraneliftSignature *sig = function_signature_create(ctx, it->signature);
        CraneliftFuncId value = cranelift_object_module_declare_function(ctx->object, it->name, linkage, sig);
        cl_symbol_put(ctx, &it->symbol, value);
    }
}

static void cl_emit_functions(struct CLModule *ctx)
{
    struct LirFunction *it;
    list_for_each_entry (it, &ctx->module->functions, node) {
        if (list_empty(&it->blocks))
            continue;

        struct CLBuilder builder;
        cl_builder_init(&builder, ctx, it);

        struct LirBlock *block;
        list_for_each_entry (block, &it->blocks, node) {
            cl_builder_append(&builder, block);

            struct LirInst *inst;
            list_for_each_entry (inst, &block->insts, node) {
                cl_emit_inst(&builder, inst);
            }
        }

        cl_builder_dispose(&builder);
    }
}

static u32 cl_macos_version(struct target *target)
{
    unsigned major, minor = 0, patch = 0;
    const char *version = strstr(target->triple, "darwin") + strlen("darwin");

    if (sscanf(version, "%u.%u.%u", &major, &minor, &patch) >= 1)
        return major << 16 | minor << 8 | patch;

    if (target_aarch64(target))
        return 11 << 16;

    return 10 << 16 | 13 << 8;
}

static void cl_emit_object(struct CLModule *ctx, const char *path)
{
    CraneliftObjectProduct *product = cranelift_object_module_finish(ctx->object);

    struct LirGlobal *global;
    list_for_each_entry (global, &ctx->module->globals, node) {
        CraneliftDataId data = cl_symbol_get(ctx, &global->symbol);
        cranelift_object_product_set_data_symbol_name(product, data, global->name);
    }

    struct LirFunction *function;
    list_for_each_entry (function, &ctx->module->functions, node) {
        CraneliftFuncId func = cl_symbol_get(ctx, &function->symbol);
        cranelift_object_product_set_function_symbol_name(product, func, function->name);
    }

    struct target *target = ctx->module->target;
    if (target_darwin(target)) {
        u32 version = cl_macos_version(target);
        cranelift_object_product_set_macho_build_version(product, CRANELIFT_MACHO_PLATFORM_MACOS, version, version);
    }

    size_t num_bytes;
    u8 *bytes = cranelift_object_product_emit(product, &num_bytes);

    FILE *file = fopen(path, "wb");
    fwrite(bytes, 1, num_bytes, file);

    fclose(file);
    cranelift_bytes_dispose(bytes, num_bytes);
}

void cranelift_emit_impl(struct LirModule *ctx, struct driver *driver, const char *path)
{
    struct CLModule cl;
    cl_module_init(&cl, ctx, driver, path);

    cl_declare_globals(&cl);
    cl_declare_functions(&cl);
    cl_emit_globals(&cl);
    cl_emit_functions(&cl);

    if (driver->asm_only) {
        fclose(cl.dump);
        cranelift_object_module_dispose(cl.object);
    } else {
        cl_emit_object(&cl, path);
    }

    cl_module_dispose(&cl);
}
