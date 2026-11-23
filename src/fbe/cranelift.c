#include "driver.h"
#include "lir.h"

#include "cranelift-c.h"

#include "linux/align.h"
#include "linux/math.h"
#include "linux/minmax.h"

#include <assert.h>
#include <string.h>

struct ptr_entry {
    const void *key;
    uintptr_t value;
    struct rb_node node;
};

static int ptr_entry_cmp(const void *key, const struct rb_node *node)
{
    uintptr_t a = (uintptr_t)key;
    uintptr_t b = (uintptr_t)rb_entry(node, struct ptr_entry, node)->key;
    return (a > b) - (a < b);
}

static bool ptr_entry_less(struct rb_node *node, const struct rb_node *parent)
{
    auto entry = rb_entry(node, struct ptr_entry, node);
    return ptr_entry_cmp(entry->key, parent) < 0;
}

static bool ptr_entry_lookup(struct rb_root *entries, const void *key, uintptr_t *value)
{
    struct rb_node *node = rb_find(key, entries, ptr_entry_cmp);
    if (!node)
        return false;

    auto entry = rb_entry(node, struct ptr_entry, node);
    *value = entry->value;
    return true;
}

static uintptr_t ptr_entry_get(struct rb_root *entries, const void *key)
{
    struct rb_node *node = rb_find(key, entries, ptr_entry_cmp);
    return rb_entry(node, struct ptr_entry, node)->value;
}

static void ptr_entry_put(struct arena *arena, struct rb_root *entries, const void *key, uintptr_t value)
{
    struct ptr_entry *new = arena_bump(arena, sizeof *new);
    new->key = key;
    new->value = value;
    rb_add(&new->node, entries, ptr_entry_less);
}

struct CLModule {
    struct arena arena;
    struct report *report;
    struct rb_root symbols;
    struct rb_root variadics;

    struct LirModule *lir_module;
    struct CraneliftModule *module;
};

static CraneliftOptLevel cl_opt_level(enum opt_level level)
{
    switch (level) {
    case OPT_LEVEL_O0:
        return CRANELIFT_OPT_NONE;
    case OPT_LEVEL_OS:
        return CRANELIFT_OPT_SPEED_AND_SIZE;
    case OPT_LEVEL_O1:
    case OPT_LEVEL_O2:
    case OPT_LEVEL_O3:
    case OPT_LEVEL_O4:
        return CRANELIFT_OPT_SPEED;
    default:
        unreachable();
    }
}

static void cl_module_init(struct CLModule *ctx, struct LirModule *lir_module, struct driver *driver)
{
    ctx->symbols = RB_ROOT;
    ctx->variadics = RB_ROOT;
    arena_init(&ctx->arena);

    ctx->report = &driver->report;
    ctx->lir_module = lir_module;

#ifndef NDEBUG
    constexpr bool verify = true;
#else
    constexpr bool verify = false;
#endif

    struct target *target = ctx->lir_module->target;
    ctx->module = cranelift_module_create(target->triple, cl_opt_level(driver->level), verify);
}

static void cl_module_dispose(struct CLModule *ctx)
{
    arena_dispose(&ctx->arena);
    cranelift_dispose(ctx->module);
}

struct CLBuilder {
    struct arena arena;
    struct rb_root blocks;
    struct rb_root results;

    struct CLModule *module;
    struct LirBlock *current;
    struct LirFunction *function;

    CraneliftContext context;
    struct CraneliftBuilder *builder;
};

struct CLResultEntry {
    size_t index;
    struct LirInst *inst;
    CraneliftValue value;
    struct rb_node node;
};

static int cl_result_cmp(const void *key, const struct rb_node *node)
{
    const struct CLResultEntry *a = key;
    auto b = rb_entry(node, struct CLResultEntry, node);

    if (a->inst != b->inst) {
        uintptr_t lhs = (uintptr_t)a->inst;
        uintptr_t rhs = (uintptr_t)b->inst;
        return (lhs > rhs) - (lhs < rhs);
    }

    uintptr_t lhs = (uintptr_t)a->index;
    uintptr_t rhs = (uintptr_t)b->index;
    return (lhs > rhs) - (lhs < rhs);
}

static bool cl_result_less(struct rb_node *node, const struct rb_node *parent)
{
    auto entry = rb_entry(node, struct CLResultEntry, node);
    return cl_result_cmp(entry, parent) < 0;
}

static CraneliftValue cl_value(struct CLBuilder *ctx, struct LirValue *value)
{
    struct CLResultEntry key = {.inst = value->inst, .index = value->index};
    struct rb_node *found = rb_find(&key, &ctx->results, cl_result_cmp);
    return rb_entry(found, struct CLResultEntry, node)->value;
}

static void cl_result_put(struct CLBuilder *ctx, struct LirInst *inst, size_t index, CraneliftValue value)
{
    struct CLResultEntry *new = arena_bump(&ctx->arena, sizeof *new);
    new->inst = inst;
    new->index = index;
    new->value = value;
    rb_add(&new->node, &ctx->results, cl_result_less);
}

static void cl_block_params(struct CLBuilder *fn, struct LirBlock *block);

static CraneliftBlock cl_block(struct CLBuilder *fn, struct LirBlock *block);

static struct CraneliftSignature *function_signature_create(struct CLModule *ctx, struct LirSignature *signature);

static void cl_builder_init(struct CLBuilder *ctx, struct CLModule *module, struct LirFunction *function)
{
    ctx->blocks = RB_ROOT;
    ctx->results = RB_ROOT;
    arena_init(&ctx->arena);

    ctx->module = module;
    ctx->function = function;

    struct CraneliftSignature *sig = function_signature_create(module, function->signature);
    ctx->context = cranelift_context_create(module->module, &sig, function->name);
    ctx->builder = cranelift_builder_create(module->module, ctx->context);
}

static void cl_builder_append(struct CLBuilder *fn, struct LirBlock *block)
{
    fn->current = block;
    cranelift_switch_to_block(fn->builder, cl_block(fn, block));
    cl_block_params(fn, block);
}

static void cl_builder_dispose(struct CLBuilder *ctx)
{
    CraneliftFunction function = ptr_entry_get(&ctx->module->symbols, &ctx->function->symbol);
    arena_dispose(&ctx->arena);
    cranelift_finalize(ctx->builder, ctx->module->module);
    cranelift_define_function(ctx->module->module, function, ctx->context);
}

static CraneliftType cl_vector_type(struct CLModule *ctx, struct LirVectorType *type)
{
    switch (type->elem->kind) {
    case LIR_TYPE_F16:
        report_fatal_error(ctx->report, "cranelift backend does not support '_Float16'");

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

    case LIR_TYPE_F128:
        report_fatal_error(ctx->report, "cranelift backend does not support '__float128'");

    case LIR_TYPE_I8:
        switch (type->count) {
        case 1:
            return CRANELIFT_TYPE_I8;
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

static CraneliftType cl_builtin_type(struct CLModule *ctx, struct LirType *type)
{
    switch (type->kind) {
    case LIR_TYPE_F16:
        report_fatal_error(ctx->report, "cranelift backend does not support '_Float16'");

    case LIR_TYPE_F32:
        return CRANELIFT_TYPE_F32;

    case LIR_TYPE_F64:
        return CRANELIFT_TYPE_F64;

    case LIR_TYPE_F80:
        report_fatal_error(ctx->report, "cranelift backend does not support 'long double'");

    case LIR_TYPE_F128:
        report_fatal_error(ctx->report, "cranelift backend does not support '__float128'");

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

static bool cranelift_type_is_integer(CraneliftType type)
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

static void variadic_usage_add_stack(struct VariadicUsage *usage, u64 size)
{
    usage->stack_bytes = ALIGN(usage->stack_bytes, size) + size;
}

static void variadic_usage_add(struct CLModule *ctx, struct VariadicUsage *usage, CraneliftType type)
{
    struct target *target = ctx->lir_module->target;
    if (type == CRANELIFT_TYPE_I128) {
        if (usage->gp_used + 2 <= target->num_gpregs) {
            if (target_aarch64(target) && !target_darwin(target))
                usage->gp_used = ALIGN(usage->gp_used, 2);

            usage->gp_used += 2;
            return;
        }

        if (target_x86_64(target))
            usage->gp_used = target->num_gpregs;
    } else if (!cranelift_type_is_integer(type)) {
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

    u64 size = cranelift_type_size(type);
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
        variadic_usage_add(ctx, usage, cl_builtin_type(ctx, param->type));
        return;
    }

    if (target_x86_64(ctx->lir_module->target))
        variadic_usage_add(ctx, usage, CRANELIFT_TYPE_I64);
}

static struct VariadicUsage variadic_usage(struct CLModule *ctx, struct LirSignature *signature)
{
    struct VariadicUsage usage = {};

    struct LirSignatureParam *it;
    list_for_each_entry (it, &signature->params, node) {
        variadic_usage_add_param(ctx, &usage, it);
    }

    if (target_apple_aarch64(ctx->lir_module->target))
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

static void cl_signature_add_param(struct CLModule *ctx, struct CraneliftSignature *new,
                                   struct LirSignatureParam *param)
{
    switch (param->kind) {
    case LIR_ABI_BYVAL:
        cranelift_signature_add_param_by_val(new, CRANELIFT_TYPE_I64, param->size);
        break;
    case LIR_ABI_SRET:
        cranelift_signature_add_param_struct_return(new, CRANELIFT_TYPE_I64);
        break;
    default:
        cranelift_signature_add_param(new, cl_builtin_type(ctx, param->type), cl_argument_extension(param->kind));
        break;
    }
}

static struct CraneliftSignature *signature_create(struct CLModule *ctx, struct LirSignature *signature)
{
    size_t index = 0;
    struct CraneliftSignature *new = cranelift_signature_create(ctx->module);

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

static void signature_add_variadic_padding(struct CLModule *ctx, struct CraneliftSignature *new,
                                           struct LirSignature *signature)
{
    struct target *target = ctx->lir_module->target;
    struct VariadicUsage usage = call_variadic_usage(ctx, signature);

    for (size_t i = usage.gp_used; i < target->num_gpregs; i++)
        cranelift_signature_add_param(new, CRANELIFT_TYPE_I64, CRANELIFT_ARGUMENT_EXTENSION_NONE);

    for (size_t i = usage.fp_used; i < target->num_fpregs; i++)
        cranelift_signature_add_param(new, CRANELIFT_TYPE_F64, CRANELIFT_ARGUMENT_EXTENSION_NONE);
}

static void signature_add_variadic_params_system_v(struct CLModule *ctx, struct CraneliftSignature *new,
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

static void signature_add_variadic_params_apple_aarch64(struct CLModule *ctx, struct CraneliftSignature *new,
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

static struct CraneliftSignature *call_signature_create(struct CLModule *ctx, struct LirSignature *signature)
{
    struct CraneliftSignature *new = signature_create(ctx, signature);
    if (!signature->variadic)
        return new;

    if (target_apple_aarch64(ctx->lir_module->target)) {
        if (signature->num_fixed == list_count_nodes(&signature->params))
            return new;

        signature_add_variadic_padding(ctx, new, signature);
        signature_add_variadic_params_apple_aarch64(ctx, new, signature);
    } else {
        signature_add_variadic_params_system_v(ctx, new, signature);
    }

    return new;
}

static struct CraneliftSignature *function_signature_create(struct CLModule *ctx, struct LirSignature *signature)
{
    struct CraneliftSignature *new = signature_create(ctx, signature);
    if (!signature->variadic)
        return new;

    if (!target_apple_aarch64(ctx->lir_module->target)) {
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

static CraneliftValue cl_emit_fconst(struct CLBuilder *fn, struct LirFConstInst *inst)
{
    CraneliftType type = cl_builtin_type(fn->module, inst->type);
    return cranelift_fconst(fn->builder, type, mpf_to_f64(inst->value));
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
    struct target *target = module->lir_module->target;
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
        argv[index++] = cranelift_fconst(ctx->builder, CRANELIFT_TYPE_F64, 0);
    }

    for (size_t i = signature->num_fixed; i < num_args; i++) {
        CraneliftValue value = cl_value(ctx, *args++);
        if (cranelift_typeof(ctx->builder, value) == CRANELIFT_TYPE_I32) {
            value = cranelift_uextend(ctx->builder, value, CRANELIFT_TYPE_I64);
        }

        argv[index++] = value;
    }

    return argv;
}

static CraneliftValue *cl_call_values(struct CLBuilder *ctx, struct LirSignature *signature, struct LirValue *args[],
                                      size_t *count)
{
    if (signature->variadic && target_apple_aarch64(ctx->module->lir_module->target))
        return cl_call_values_apple_aarch64(ctx, signature, args, count);

    *count = list_count_nodes(&signature->params);
    return cl_values(ctx, args, *count);
}

struct VariadicThunk {
    u8 fp_used;
    struct LirFunction *callee;
    CraneliftFunction function;
    struct rb_node node;
};

static int variadic_thunk_cmp(const void *key, const struct rb_node *node)
{
    const struct VariadicThunk *a = key;
    auto b = rb_entry(node, struct VariadicThunk, node);

    uintptr_t callee_a = (uintptr_t)a->callee;
    uintptr_t callee_b = (uintptr_t)b->callee;

    if (callee_a != callee_b)
        return (callee_a > callee_b) - (callee_a < callee_b);

    return (a->fp_used > b->fp_used) - (a->fp_used < b->fp_used);
}

static bool variadic_thunk_less(struct rb_node *node, const struct rb_node *parent)
{
    auto thunk = rb_entry(node, struct VariadicThunk, node);
    return variadic_thunk_cmp(thunk, parent) < 0;
}

static CraneliftFunction cl_variadic_thunk_x86_64(struct CLModule *ctx, struct CraneliftSignature *signature,
                                                  struct LirFunction *callee, u8 fp_used)
{
    struct VariadicThunk key = {.callee = callee, .fp_used = fp_used};
    struct rb_node *found = rb_find(&key, &ctx->variadics, variadic_thunk_cmp);
    if (found) {
        auto thunk = rb_entry(found, struct VariadicThunk, node);
        return thunk->function;
    }

    // movb $fp_used, %al; jmp rel32
    u8 bytes[7] = {0xb0, fp_used, 0xe9};
    struct CraneliftFunctionReloc reloc = {
        .offset = 3,
        .addend = -4,
        .kind = CRANELIFT_RELOC_X86_CALL_PLT_REL4,
        .function = ptr_entry_get(&ctx->symbols, &callee->symbol),
    };

    struct VariadicThunk *new = arena_bump(&ctx->arena, sizeof *new);
    new->callee = callee;
    new->fp_used = fp_used;
    new->function = cranelift_define_function_bytes(ctx->module, signature, bytes, sizeof bytes, &reloc, 1);

    rb_add(&new->node, &ctx->variadics, variadic_thunk_less);
    return new->function;
}

static CraneliftFunction cl_variadic_thunk_indirect_x86_64(struct CLModule *ctx, struct CraneliftSignature *signature,
                                                           struct VariadicUsage usage)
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

    struct CraneliftFunctionReloc reloc = {};
    return cranelift_define_function_bytes(ctx->module, signature, bytes, num_bytes, &reloc, 0);
}

static void cl_call(struct CLBuilder *ctx, struct LirCallInst *inst, struct LirFunction *function,
                    CraneliftValue results[])
{
    struct LirSignature *signature = inst->signature;
    struct CraneliftSignature *new = call_signature_create(ctx->module, signature);

    size_t count;
    CraneliftValue *values = cl_call_values(ctx, signature, inst->args, &count);

    if (!signature->variadic) {
        CraneliftFunction callee = ptr_entry_get(&ctx->module->symbols, &function->symbol);
        cranelift_call(ctx->builder, ctx->module->module, callee, values, count, results);
        return;
    }

    CraneliftFunction callee;
    if (target_x86_64(ctx->module->lir_module->target)) {
        struct VariadicUsage usage = variadic_usage(ctx->module, signature);
        callee = cl_variadic_thunk_x86_64(ctx->module, new, function, usage.fp_used);
    } else {
        callee = ptr_entry_get(&ctx->module->symbols, &function->symbol);
    }

    cranelift_call_with_signature(ctx->builder, ctx->module->module, new, callee, values, count, results);
}

static void cl_call_indirect(struct CLBuilder *ctx, struct LirCallInst *inst, CraneliftValue results[])
{
    struct LirSignature *signature = inst->signature;
    struct CraneliftSignature *new = call_signature_create(ctx->module, signature);

    CraneliftValue callee = cl_value(ctx, inst->callee);
    if (signature->variadic && target_x86_64(ctx->module->lir_module->target)) {
        size_t count = list_count_nodes(&signature->params);
        CraneliftValue *values = arena_bump(&ctx->arena, (count + 1) * sizeof(CraneliftValue));

        for (size_t i = 0; i < count; i++) {
            values[i] = cl_value(ctx, inst->args[i]);
        }

        values[count++] = callee;
        cranelift_signature_add_param(new, CRANELIFT_TYPE_I64, CRANELIFT_ARGUMENT_EXTENSION_NONE);

        struct VariadicUsage usage = variadic_usage(ctx->module, signature);
        CraneliftFunction thunk = cl_variadic_thunk_indirect_x86_64(ctx->module, new, usage);
        cranelift_call_with_signature(ctx->builder, ctx->module->module, new, thunk, values, count, results);
        return;
    }

    size_t count;
    CraneliftValue *values = cl_call_values(ctx, signature, inst->args, &count);
    cranelift_call_indirect(ctx->builder, new, callee, values, count, results);
}

static void cl_emit_br(struct CLBuilder *ctx, struct LirBrInst *inst)
{
    size_t num_values;
    CraneliftValue *values = cl_block_arguments(ctx, inst->block, &num_values);
    cranelift_br(ctx->builder, cl_block(ctx, inst->block), values, num_values);
}

static void cl_emit_brif(struct CLBuilder *ctx, struct LirBrIfInst *inst)
{
    size_t num_trues, num_falses;
    CraneliftValue *trues = cl_block_arguments(ctx, inst->then_block, &num_trues);
    CraneliftValue *falses = cl_block_arguments(ctx, inst->else_block, &num_falses);

    CraneliftValue cond = cl_value(ctx, inst->cond);
    CraneliftBlock then_block = cl_block(ctx, inst->then_block);
    CraneliftBlock else_block = cl_block(ctx, inst->else_block);
    cranelift_brif(ctx->builder, cond, then_block, else_block, trues, num_trues, falses, num_falses);
}

static void cl_emit_switch(struct CLBuilder *ctx, struct LirSwitchInst *inst)
{
    size_t num_cases = list_count_nodes(&inst->cases);

    size_t i = 0;
    u64 *values = arena_bump(&ctx->arena, num_cases * sizeof(u64));
    CraneliftBlock *blocks = arena_bump(&ctx->arena, num_cases * sizeof(CraneliftBlock));

    struct LirSwitchCase *it;
    list_for_each_entry (it, &inst->cases, node) {
        values[i] = mpi_to_u64(it->value);
        blocks[i++] = cl_block(ctx, it->block);
    }

    CraneliftValue cond = cl_value(ctx, inst->cond);
    CraneliftBlock else_block = cl_block(ctx, inst->else_block);
    cranelift_br_table(ctx->builder, cond, else_block, values, blocks, num_cases);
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

static void cl_emit_store(struct CLBuilder *ctx, struct LirStoreInst *inst)
{
    CraneliftValue src = cl_value(ctx, inst->src);
    if (inst->ordering != LIR_ATOMIC_NONE) {
        // note: Cranelift atomic_store only takes integer types.
        CraneliftType type = cranelift_typeof(ctx->builder, src);
        if (!cranelift_type_is_integer(type)) {
            CraneliftType integer = type == CRANELIFT_TYPE_F32 ? CRANELIFT_TYPE_I32 : CRANELIFT_TYPE_I64;
            src = cranelift_bitcast(ctx->builder, src, integer);
        }

        CraneliftValue dst = cl_value(ctx, inst->dst);
        cranelift_atomic_store(ctx->builder, dst, src, inst->alignment);
        return;
    }

    s32 offset;
    CraneliftValue dst = cl_address(ctx, inst->dst, &offset);
    cranelift_store(ctx->builder, dst, src, offset, inst->alignment);
}

static void cl_emit_return(struct CLBuilder *ctx, struct LirReturnInst *inst)
{
    size_t count = list_count_nodes(&ctx->function->signature->returns);
    CraneliftValue *values = cl_values(ctx, inst->values, count);
    cranelift_return(ctx->builder, values, count);
}

static void cl_emit_va_start_x86_64(struct CLBuilder *ctx, struct LirValue *ptr)
{
    struct LirSignature *sig = ctx->function->signature;
    struct VariadicUsage usage = variadic_usage(ctx->module, sig);

    CraneliftValue fp = cranelift_frame_pointer(ctx->builder);
    CraneliftValue overflow = cranelift_iadd_imm(ctx->builder, fp, 16 + usage.stack_bytes);

    CraneliftStackSlot reg_slot = cranelift_create_stack_slot(ctx->builder, 176, 16);
    CraneliftValue reg_save = cranelift_stack_addr(ctx->builder, reg_slot, 0);
    CraneliftBlock entry = cl_block(ctx, list_first_entry(&ctx->function->blocks, struct LirBlock, node));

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
                cranelift_store(ctx->builder, reg_save, param, gp_idx++ * 8, 8);

            continue;
        }

        CraneliftType type = cl_builtin_type(ctx->module, it->type);
        CraneliftValue param = cranelift_block_param(ctx->builder, entry, index++);

        if (type == CRANELIFT_TYPE_I128) {
            if (gp_idx + 2 <= 6) {
                cranelift_store(ctx->builder, reg_save, param, gp_idx * 8, 8);
                gp_idx += 2;
            } else {
                gp_idx = 6;
            }
            continue;
        }

        if (!cranelift_type_is_integer(type)) {
            if (fp_idx < 8)
                cranelift_store(ctx->builder, reg_save, param, 48 + fp_idx++ * 16, 8);
        } else {
            if (gp_idx < 6)
                cranelift_store(ctx->builder, reg_save, param, gp_idx++ * 8, 8);
        }
    }

    while (gp_idx < 6) {
        CraneliftValue param = cranelift_block_param(ctx->builder, entry, index++);
        cranelift_store(ctx->builder, reg_save, param, gp_idx++ * 8, 8);
    }

    while (fp_idx < 8) {
        CraneliftValue param = cranelift_block_param(ctx->builder, entry, index++);
        cranelift_store(ctx->builder, reg_save, param, 48 + fp_idx++ * 16, 8);
    }

    CraneliftValue addr = cl_value(ctx, ptr);
    CraneliftValue gp_offset = cranelift_iconst(ctx->builder, CRANELIFT_TYPE_I32, usage.gp_used * 8);
    CraneliftValue fp_offset = cranelift_iconst(ctx->builder, CRANELIFT_TYPE_I32, 48 + usage.fp_used * 16);
    cranelift_store(ctx->builder, addr, gp_offset, 0, 4);
    cranelift_store(ctx->builder, addr, fp_offset, 4, 4);
    cranelift_store(ctx->builder, addr, overflow, 8, 8);
    cranelift_store(ctx->builder, addr, reg_save, 16, 8);
}

static void cl_emit_va_start_aarch64_linux(struct CLBuilder *ctx, struct LirValue *ptr, struct VariadicUsage usage,
                                           CraneliftValue va_start_addr)
{
    struct CLModule *module = ctx->module;
    struct LirSignature *sig = ctx->function->signature;

    CraneliftStackSlot gr_slot = cranelift_create_stack_slot(ctx->builder, 64, 8);
    CraneliftValue gr_base = cranelift_stack_addr(ctx->builder, gr_slot, 0);
    CraneliftStackSlot vr_slot = cranelift_create_stack_slot(ctx->builder, 128, 16);
    CraneliftValue vr_base = cranelift_stack_addr(ctx->builder, vr_slot, 0);
    CraneliftBlock entry = cl_block(ctx, list_first_entry(&ctx->function->blocks, struct LirBlock, node));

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

        if (type == CRANELIFT_TYPE_I128) {
            if (gp_idx + 2 <= 8) {
                gp_idx = ALIGN(gp_idx, 2);
                cranelift_store(ctx->builder, gr_base, param, gp_idx * 8, 8);
                gp_idx += 2;
            }
            continue;
        }

        if (!cranelift_type_is_integer(type)) {
            if (fp_idx < 8)
                cranelift_store(ctx->builder, vr_base, param, fp_idx++ * 16, 8);
        } else {
            if (gp_idx < 8)
                cranelift_store(ctx->builder, gr_base, param, gp_idx++ * 8, 8);
        }
    }

    while (gp_idx < 8) {
        CraneliftValue param = cranelift_block_param(ctx->builder, entry, index++);
        cranelift_store(ctx->builder, gr_base, param, gp_idx++ * 8, 8);
    }

    while (fp_idx < 8) {
        CraneliftValue param = cranelift_block_param(ctx->builder, entry, index++);
        cranelift_store(ctx->builder, vr_base, param, fp_idx++ * 16, 8);
    }

    size_t gr_offs = usage.gp_used * 8 - 64;
    size_t vr_offs = usage.fp_used * 16 - 128;
    CraneliftValue gr_top = cranelift_iadd_imm(ctx->builder, gr_base, 64);
    CraneliftValue vr_top = cranelift_iadd_imm(ctx->builder, vr_base, 128);

    CraneliftValue addr = cl_value(ctx, ptr);
    CraneliftValue gr_offset = cranelift_iconst(ctx->builder, CRANELIFT_TYPE_I32, gr_offs);
    CraneliftValue vr_offset = cranelift_iconst(ctx->builder, CRANELIFT_TYPE_I32, vr_offs);
    cranelift_store(ctx->builder, addr, va_start_addr, 0, 8);
    cranelift_store(ctx->builder, addr, gr_top, 8, 8);
    cranelift_store(ctx->builder, addr, vr_top, 16, 8);
    cranelift_store(ctx->builder, addr, gr_offset, 24, 4);
    cranelift_store(ctx->builder, addr, vr_offset, 28, 4);
}

static void cl_emit_va_start_aarch64(struct CLBuilder *ctx, struct LirValue *ptr)
{
    struct CLModule *module = ctx->module;
    struct VariadicUsage usage = variadic_usage(module, ctx->function->signature);

    CraneliftValue fp = cranelift_frame_pointer(ctx->builder);
    CraneliftValue va_start_addr = cranelift_iadd_imm(ctx->builder, fp, 16 + usage.stack_bytes);

    struct target *target = module->lir_module->target;
    if (target_linux(target)) {
        cl_emit_va_start_aarch64_linux(ctx, ptr, usage, va_start_addr);
        return;
    }

    cranelift_store(ctx->builder, cl_value(ctx, ptr), va_start_addr, 0, 8);
}

static void cl_emit_va_start(struct CLBuilder *ctx, struct LirValue *ptr)
{
    struct target *target = ctx->module->lir_module->target;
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

static CraneliftValue cl_emit_alloca(struct CLBuilder *ctx, struct LirAllocaInst *inst)
{
    CraneliftStackSlot slot = cranelift_create_stack_slot(ctx->builder, inst->size, inst->alignment);
    return cranelift_stack_addr(ctx->builder, slot, 0);
}

static CraneliftValue cl_emit_load(struct CLBuilder *ctx, struct LirLoadInst *inst)
{
    CraneliftType type = cl_builtin_type(ctx->module, inst->type);
    if (inst->ordering != LIR_ATOMIC_NONE) {
        CraneliftValue src = cl_value(ctx, inst->addr);
        if (cranelift_type_is_integer(type))
            return cranelift_atomic_load(ctx->builder, type, src, inst->alignment);

        // note: Cranelift atomic_load only takes integer types.
        CraneliftType integer = type == CRANELIFT_TYPE_F32 ? CRANELIFT_TYPE_I32 : CRANELIFT_TYPE_I64;
        CraneliftValue value = cranelift_atomic_load(ctx->builder, integer, src, inst->alignment);
        return cranelift_bitcast(ctx->builder, value, type);
    }

    s32 offset;
    CraneliftValue src = cl_address(ctx, inst->addr, &offset);
    return cranelift_load(ctx->builder, type, src, offset, inst->alignment);
}

static CraneliftValue cl_emit_cmpxchg(struct CLBuilder *ctx, struct LirCmpXchgInst *inst)
{
    CraneliftValue addr = cl_value(ctx, inst->addr);
    CraneliftValue expected = cl_value(ctx, inst->expected);
    CraneliftValue desired = cl_value(ctx, inst->desired);
    return cranelift_atomic_cas(ctx->builder, addr, expected, desired, inst->alignment);
}

static CraneliftValue cl_emit_unary(struct CLBuilder *ctx, struct LirUnaryInst *inst)
{
    CraneliftValue value = cl_value(ctx, inst->value);
    switch (inst->kind) {
    case LIR_INST_BNOT:
        return cranelift_bnot(ctx->builder, value);
    case LIR_INST_FABS:
        return cranelift_fabs(ctx->builder, value);
    case LIR_INST_CEIL:
        return cranelift_fceil(ctx->builder, value);
    case LIR_INST_FLOOR:
        return cranelift_ffloor(ctx->builder, value);
    case LIR_INST_TRUNC:
        return cranelift_ftrunc(ctx->builder, value);
    case LIR_INST_ROUNDEVEN:
    case LIR_INST_RINT:
    case LIR_INST_NEARBYINT:
        return cranelift_fnearest(ctx->builder, value);
    case LIR_INST_SQRT:
        return cranelift_sqrt(ctx->builder, value);
    case LIR_INST_FNEG:
        return cranelift_fneg(ctx->builder, value);
    case LIR_INST_INEG:
        return cranelift_ineg(ctx->builder, value);
    case LIR_INST_POPCNT:
        return cranelift_popcnt(ctx->builder, value);
    case LIR_INST_BSWAP:
        return cranelift_bswap(ctx->builder, value);
    case LIR_INST_IABS:
        return cranelift_iabs(ctx->builder, value);
    case LIR_INST_CTZ:
        return cranelift_ctz(ctx->builder, value);
    default:
        unreachable();
    }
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

static CraneliftValue cl_emit_binary(struct CLBuilder *ctx, struct LirBinaryInst *inst)
{
    CraneliftValue lhs = cl_value(ctx, inst->lhs);
    CraneliftValue rhs = cl_value(ctx, inst->rhs);
    switch (inst->kind) {
    case LIR_INST_FADD:
        return cranelift_fadd(ctx->builder, lhs, rhs);
    case LIR_INST_FSUB:
        return cranelift_fsub(ctx->builder, lhs, rhs);
    case LIR_INST_FMUL:
        return cranelift_fmul(ctx->builder, lhs, rhs);
    case LIR_INST_FDIV:
        return cranelift_fdiv(ctx->builder, lhs, rhs);
    case LIR_INST_FMAXIMUM:
        return cranelift_fmax(ctx->builder, lhs, rhs);
    case LIR_INST_FMINIMUM:
        return cranelift_fmin(ctx->builder, lhs, rhs);
    case LIR_INST_FCOPYSIGN:
        return cranelift_fcopysign(ctx->builder, lhs, rhs);
    case LIR_INST_IADD:
        return cranelift_iadd(ctx->builder, lhs, rhs);
    case LIR_INST_ISUB:
        return cranelift_isub(ctx->builder, lhs, rhs);
    case LIR_INST_IMUL:
        return cranelift_imul(ctx->builder, lhs, rhs);
    case LIR_INST_SDIV:
        return cranelift_sdiv(ctx->builder, lhs, rhs);
    case LIR_INST_UDIV:
        return cranelift_udiv(ctx->builder, lhs, rhs);
    case LIR_INST_SREM:
        return cranelift_srem(ctx->builder, lhs, rhs);
    case LIR_INST_UREM:
        return cranelift_urem(ctx->builder, lhs, rhs);
    case LIR_INST_SMAX:
        return cranelift_smax(ctx->builder, lhs, rhs);
    case LIR_INST_SMIN:
        return cranelift_smin(ctx->builder, lhs, rhs);
    case LIR_INST_UMAX:
        return cranelift_umax(ctx->builder, lhs, rhs);
    case LIR_INST_UMIN:
        return cranelift_umin(ctx->builder, lhs, rhs);
    case LIR_INST_BAND:
        return cranelift_band(ctx->builder, lhs, rhs);
    case LIR_INST_BOR:
        return cranelift_bor(ctx->builder, lhs, rhs);
    case LIR_INST_BXOR:
        return cranelift_bxor(ctx->builder, lhs, rhs);
    case LIR_INST_ROTL:
        return cranelift_rotl(ctx->builder, lhs, rhs);
    case LIR_INST_ROTR:
        return cranelift_rotr(ctx->builder, lhs, rhs);
    case LIR_INST_FCMP_OEQ:
        return cranelift_fcmp_eq(ctx->builder, lhs, rhs);
    case LIR_INST_FCMP_ONE:
        return cranelift_fcmp_ne(ctx->builder, lhs, rhs);
    case LIR_INST_FCMP_OGT:
        return cranelift_fcmp_gt(ctx->builder, lhs, rhs);
    case LIR_INST_FCMP_OGE:
        return cranelift_fcmp_ge(ctx->builder, lhs, rhs);
    case LIR_INST_FCMP_OLT:
        return cranelift_fcmp_lt(ctx->builder, lhs, rhs);
    case LIR_INST_FCMP_OLE:
        return cranelift_fcmp_le(ctx->builder, lhs, rhs);
    case LIR_INST_FCMP_UEQ:
        return cranelift_fcmp_ueq(ctx->builder, lhs, rhs);
    case LIR_INST_FCMP_UNE:
        return cranelift_fcmp_une(ctx->builder, lhs, rhs);
    case LIR_INST_FCMP_ORD:
        return cranelift_fcmp_ord(ctx->builder, lhs, rhs);
    case LIR_INST_FCMP_UNO:
        return cranelift_fcmp_uno(ctx->builder, lhs, rhs);
    case LIR_INST_FCMP_UGT:
        return cranelift_fcmp_ugt(ctx->builder, lhs, rhs);
    case LIR_INST_FCMP_UGE:
        return cranelift_fcmp_uge(ctx->builder, lhs, rhs);
    case LIR_INST_FCMP_ULT:
        return cranelift_fcmp_ult(ctx->builder, lhs, rhs);
    case LIR_INST_FCMP_ULE:
        return cranelift_fcmp_ule(ctx->builder, lhs, rhs);
    case LIR_INST_ICMP_EQ:
        return cranelift_icmp_eq(ctx->builder, lhs, rhs);
    case LIR_INST_ICMP_NE:
        return cranelift_icmp_ne(ctx->builder, lhs, rhs);
    case LIR_INST_ICMP_SGT:
        return cranelift_icmp_sgt(ctx->builder, lhs, rhs);
    case LIR_INST_ICMP_SGE:
        return cranelift_icmp_sge(ctx->builder, lhs, rhs);
    case LIR_INST_ICMP_SLT:
        return cranelift_icmp_slt(ctx->builder, lhs, rhs);
    case LIR_INST_ICMP_SLE:
        return cranelift_icmp_sle(ctx->builder, lhs, rhs);
    case LIR_INST_ICMP_UGT:
        return cranelift_icmp_ugt(ctx->builder, lhs, rhs);
    case LIR_INST_ICMP_UGE:
        return cranelift_icmp_uge(ctx->builder, lhs, rhs);
    case LIR_INST_ICMP_ULT:
        return cranelift_icmp_ult(ctx->builder, lhs, rhs);
    case LIR_INST_ICMP_ULE:
        return cranelift_icmp_ule(ctx->builder, lhs, rhs);
    default:
        unreachable();
    }
}

static void cl_emit_overflow(struct CLBuilder *ctx, struct LirBinaryInst *inst)
{
    CraneliftValue lhs = cl_value(ctx, inst->lhs);
    CraneliftValue rhs = cl_value(ctx, inst->rhs);

    CraneliftValue result, overflow;
    switch (inst->kind) {
    case LIR_INST_SADD_OVERFLOW:
        result = cranelift_sadd_overflow(ctx->builder, lhs, rhs, &overflow);
        break;
    case LIR_INST_UADD_OVERFLOW:
        result = cranelift_uadd_overflow(ctx->builder, lhs, rhs, &overflow);
        break;
    case LIR_INST_SSUB_OVERFLOW:
        result = cranelift_ssub_overflow(ctx->builder, lhs, rhs, &overflow);
        break;
    case LIR_INST_USUB_OVERFLOW:
        result = cranelift_usub_overflow(ctx->builder, lhs, rhs, &overflow);
        break;
    case LIR_INST_SMUL_OVERFLOW:
        result = cranelift_smul_overflow(ctx->builder, lhs, rhs, &overflow);
        break;
    case LIR_INST_UMUL_OVERFLOW:
        result = cranelift_umul_overflow(ctx->builder, lhs, rhs, &overflow);
        break;
    default:
        unreachable();
    }

    cl_result_put(ctx, &inst->inst, 0, result);
    cl_result_put(ctx, &inst->inst, 1, overflow);
}

static CraneliftValue cl_widen(struct CLBuilder *ctx, CraneliftValue value, struct LirType *type)
{
    auto vector = container_of(type, struct LirVectorType, type);

    // note: a 64-bit vector is computed as the low half of a 128-bit one with twice the lanes.
    struct LirVectorType *wide = lir_type_vector(ctx->module->lir_module, vector->elem, vector->count * 2);

    value = cranelift_bitcast(ctx->builder, value, CRANELIFT_TYPE_I64);
    value = cranelift_scalar_to_vector(ctx->builder, value, CRANELIFT_TYPE_I64X2);
    return cranelift_bitcast(ctx->builder, value, cl_vector_type(ctx->module, wide));
}

static CraneliftValue cl_emit_ireduce(struct CLBuilder *ctx, struct LirCastInst *inst)
{
    CraneliftValue value = cl_value(ctx, inst->value);
    if (inst->type->kind != LIR_TYPE_VECTOR)
        return cranelift_ireduce(ctx->builder, value, cl_builtin_type(ctx->module, inst->type));

    // note: the even lanes of the vector seen with half as wide lanes are its truncated lanes.
    auto type = container_of(inst->type, struct LirVectorType, type);
    u64 size = lir_type_sizeof(type->elem);

    u8 mask[16] = {};
    for (u64 i = 0; i < type->count * size; i++) {
        mask[i] = i / size * size * 2 + i % size;
    }

    value = cranelift_bitcast(ctx->builder, value, CRANELIFT_TYPE_I8X16);
    value = cranelift_shuffle(ctx->builder, value, value, mask);

    value = cranelift_bitcast(ctx->builder, value, CRANELIFT_TYPE_I64X2);
    value = cranelift_extractlane(ctx->builder, value, 0);

    return cranelift_bitcast(ctx->builder, value, cl_vector_type(ctx->module, type));
}

static CraneliftValue cl_emit_sextend(struct CLBuilder *ctx, struct LirCastInst *inst)
{
    CraneliftValue value = cl_value(ctx, inst->value);
    if (inst->type->kind != LIR_TYPE_VECTOR)
        return cranelift_sextend(ctx->builder, value, cl_builtin_type(ctx->module, inst->type));

    return cranelift_swiden_low(ctx->builder, cl_widen(ctx, value, inst->value->type));
}

static CraneliftValue cl_emit_uextend(struct CLBuilder *ctx, struct LirCastInst *inst)
{
    CraneliftValue value = cl_value(ctx, inst->value);
    if (inst->type->kind != LIR_TYPE_VECTOR)
        return cranelift_uextend(ctx->builder, value, cl_builtin_type(ctx->module, inst->type));

    return cranelift_uwiden_low(ctx->builder, cl_widen(ctx, value, inst->value->type));
}

static CraneliftValue cl_emit_cast(struct CLBuilder *ctx, struct LirCastInst *inst)
{
    CraneliftValue value = cl_value(ctx, inst->value);
    CraneliftType type = cl_builtin_type(ctx->module, inst->type);
    switch (inst->kind) {
    case LIR_INST_FCVT_FROM_SINT:
        return cranelift_fcvt_from_sint(ctx->builder, value, type);
    case LIR_INST_FCVT_FROM_UINT:
        return cranelift_fcvt_from_uint(ctx->builder, value, type);
    case LIR_INST_FCVT_TO_SINT:
        return cranelift_fcvt_to_sint(ctx->builder, value, type);
    case LIR_INST_FCVT_TO_UINT:
        return cranelift_fcvt_to_uint(ctx->builder, value, type);
    case LIR_INST_FPROMOTE:
        return cranelift_fpromote(ctx->builder, value, type);
    case LIR_INST_FDEMOTE:
        return cranelift_fdemote(ctx->builder, value, type);
    case LIR_INST_BITCAST:
        return cranelift_bitcast(ctx->builder, value, type);
    case LIR_INST_SPLAT:
        return cranelift_splat(ctx->builder, value, type);
    default:
        unreachable();
    }
}

static void cl_emit_call(struct CLBuilder *ctx, struct LirCallInst *inst)
{
    struct LirInst *callee = inst->callee->inst;
    struct LirSignature *signature = inst->signature;

    size_t num_results = list_count_nodes(&signature->returns);
    CraneliftValue *results = arena_bump(&ctx->arena, num_results * sizeof(CraneliftValue));

    if (callee->kind == LIR_INST_FUNCTION_ADDR) {
        auto value = container_of(callee, struct LirFunctionAddrInst, inst);
        cl_call(ctx, inst, value->function, results);
    } else {
        cl_call_indirect(ctx, inst, results);
    }

    for (size_t i = 0; i < num_results; i++) {
        cl_result_put(ctx, &inst->inst, i, results[i]);
    }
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
        cond = cranelift_bitcast(ctx->builder, cond, cl_builtin_type(ctx->module, type));
    }

    return cranelift_bitselect(ctx->builder, cond, then_value, else_value);
}

static CraneliftValue cl_emit_fma(struct CLBuilder *ctx, struct LirFMulAddInst *inst)
{
    CraneliftValue a = cl_value(ctx, inst->a);
    CraneliftValue b = cl_value(ctx, inst->b);
    CraneliftValue c = cl_value(ctx, inst->c);
    return cranelift_fma(ctx->builder, a, b, c);
}

static void cl_emit_inst(struct CLBuilder *ctx, struct LirInst *inst)
{
    switch (inst->kind) {
    case LIR_INST_PARAM: {
        auto derived = container_of(inst, struct LirParamInst, inst);
        CraneliftBlock entry = ptr_entry_get(&ctx->blocks, ctx->current);
        CraneliftValue value = cranelift_block_param(ctx->builder, entry, derived->index);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_ICONST: {
        auto derived = container_of(inst, struct LirIConstInst, inst);
        cl_result_put(ctx, inst, 0, cl_emit_iconst(ctx, derived));
        break;
    }

    case LIR_INST_FCONST: {
        auto derived = container_of(inst, struct LirFConstInst, inst);
        cl_result_put(ctx, inst, 0, cl_emit_fconst(ctx, derived));
        break;
    }

    case LIR_INST_EXTRACTLANE: {
        auto derived = container_of(inst, struct LirExtractLaneInst, inst);
        CraneliftValue vec = cl_value(ctx, derived->vec);
        CraneliftValue value = cranelift_extractlane(ctx->builder, vec, derived->index);
        cl_result_put(ctx, inst, 0, value);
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

    case LIR_INST_VCONST: {
        auto derived = container_of(inst, struct LirVConstInst, inst);
        CraneliftType type = cl_builtin_type(ctx->module, derived->type);
        CraneliftValue value = cranelift_vconst(ctx->builder, type, derived->bytes);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_GLOBAL_ADDR: {
        auto derived = container_of(inst, struct LirGlobalAddrInst, inst);
        CraneliftGlobal global = ptr_entry_get(&ctx->module->symbols, &derived->global->symbol);
        CraneliftValue addr = cranelift_global_addr(ctx->builder, ctx->module->module, global);
        cl_result_put(ctx, inst, 0, addr);
        break;
    }

    case LIR_INST_FUNCTION_ADDR: {
        auto derived = container_of(inst, struct LirFunctionAddrInst, inst);
        CraneliftFunction function = ptr_entry_get(&ctx->module->symbols, &derived->function->symbol);
        CraneliftValue addr = cranelift_function_addr(ctx->builder, ctx->module->module, function);
        cl_result_put(ctx, inst, 0, addr);
        break;
    }

    case LIR_INST_ALLOCA_DYNAMIC:
        report_fatal_error(ctx->module->report, "cranelift backend does not support dynamic stack allocation");

    case LIR_INST_ALLOCA: {
        auto derived = container_of(inst, struct LirAllocaInst, inst);
        CraneliftValue value = cl_emit_alloca(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_LOAD: {
        auto derived = container_of(inst, struct LirLoadInst, inst);
        CraneliftValue value = cl_emit_load(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_ATOMIC_XCHG: {
        auto derived = container_of(inst, struct LirAtomicRMWInst, inst);
        CraneliftValue addr = cl_value(ctx, derived->addr);
        CraneliftValue value = cl_value(ctx, derived->value);
        cl_result_put(ctx, inst, 0, cranelift_atomic_xchg(ctx->builder, addr, value, derived->alignment));
        break;
    }

    case LIR_INST_ATOMIC_ADD: {
        auto derived = container_of(inst, struct LirAtomicRMWInst, inst);
        CraneliftValue addr = cl_value(ctx, derived->addr);
        CraneliftValue value = cl_value(ctx, derived->value);
        cl_result_put(ctx, inst, 0, cranelift_atomic_add(ctx->builder, addr, value, derived->alignment));
        break;
    }

    case LIR_INST_ATOMIC_SUB: {
        auto derived = container_of(inst, struct LirAtomicRMWInst, inst);
        CraneliftValue addr = cl_value(ctx, derived->addr);
        CraneliftValue value = cl_value(ctx, derived->value);
        cl_result_put(ctx, inst, 0, cranelift_atomic_sub(ctx->builder, addr, value, derived->alignment));
        break;
    }

    case LIR_INST_ATOMIC_AND: {
        auto derived = container_of(inst, struct LirAtomicRMWInst, inst);
        CraneliftValue addr = cl_value(ctx, derived->addr);
        CraneliftValue value = cl_value(ctx, derived->value);
        cl_result_put(ctx, inst, 0, cranelift_atomic_and(ctx->builder, addr, value, derived->alignment));
        break;
    }

    case LIR_INST_ATOMIC_NAND: {
        auto derived = container_of(inst, struct LirAtomicRMWInst, inst);
        CraneliftValue addr = cl_value(ctx, derived->addr);
        CraneliftValue value = cl_value(ctx, derived->value);
        cl_result_put(ctx, inst, 0, cranelift_atomic_nand(ctx->builder, addr, value, derived->alignment));
        break;
    }

    case LIR_INST_ATOMIC_OR: {
        auto derived = container_of(inst, struct LirAtomicRMWInst, inst);
        CraneliftValue addr = cl_value(ctx, derived->addr);
        CraneliftValue value = cl_value(ctx, derived->value);
        cl_result_put(ctx, inst, 0, cranelift_atomic_or(ctx->builder, addr, value, derived->alignment));
        break;
    }

    case LIR_INST_ATOMIC_XOR: {
        auto derived = container_of(inst, struct LirAtomicRMWInst, inst);
        CraneliftValue addr = cl_value(ctx, derived->addr);
        CraneliftValue value = cl_value(ctx, derived->value);
        cl_result_put(ctx, inst, 0, cranelift_atomic_xor(ctx->builder, addr, value, derived->alignment));
        break;
    }

    case LIR_INST_ATOMIC_SMAX: {
        auto derived = container_of(inst, struct LirAtomicRMWInst, inst);
        CraneliftValue addr = cl_value(ctx, derived->addr);
        CraneliftValue value = cl_value(ctx, derived->value);
        cl_result_put(ctx, inst, 0, cranelift_atomic_smax(ctx->builder, addr, value, derived->alignment));
        break;
    }

    case LIR_INST_ATOMIC_SMIN: {
        auto derived = container_of(inst, struct LirAtomicRMWInst, inst);
        CraneliftValue addr = cl_value(ctx, derived->addr);
        CraneliftValue value = cl_value(ctx, derived->value);
        cl_result_put(ctx, inst, 0, cranelift_atomic_smin(ctx->builder, addr, value, derived->alignment));
        break;
    }

    case LIR_INST_ATOMIC_UMAX: {
        auto derived = container_of(inst, struct LirAtomicRMWInst, inst);
        CraneliftValue addr = cl_value(ctx, derived->addr);
        CraneliftValue value = cl_value(ctx, derived->value);
        cl_result_put(ctx, inst, 0, cranelift_atomic_umax(ctx->builder, addr, value, derived->alignment));
        break;
    }

    case LIR_INST_ATOMIC_UMIN: {
        auto derived = container_of(inst, struct LirAtomicRMWInst, inst);
        CraneliftValue addr = cl_value(ctx, derived->addr);
        CraneliftValue value = cl_value(ctx, derived->value);
        cl_result_put(ctx, inst, 0, cranelift_atomic_umin(ctx->builder, addr, value, derived->alignment));
        break;
    }

    case LIR_INST_CMPXCHG: {
        auto derived = container_of(inst, struct LirCmpXchgInst, inst);
        CraneliftValue value = cl_emit_cmpxchg(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_FADD:
    case LIR_INST_FSUB:
    case LIR_INST_FMUL:
    case LIR_INST_FDIV:
    case LIR_INST_FMAXIMUM:
    case LIR_INST_FMINIMUM:
    case LIR_INST_FCOPYSIGN:
    case LIR_INST_IADD:
    case LIR_INST_ISUB:
    case LIR_INST_IMUL:
    case LIR_INST_SDIV:
    case LIR_INST_UDIV:
    case LIR_INST_SREM:
    case LIR_INST_UREM:
    case LIR_INST_SMAX:
    case LIR_INST_SMIN:
    case LIR_INST_UMAX:
    case LIR_INST_UMIN:
    case LIR_INST_BAND:
    case LIR_INST_BOR:
    case LIR_INST_BXOR:
    case LIR_INST_ROTL:
    case LIR_INST_ROTR:
    case LIR_INST_FCMP_OEQ:
    case LIR_INST_FCMP_ONE:
    case LIR_INST_FCMP_OGT:
    case LIR_INST_FCMP_OGE:
    case LIR_INST_FCMP_OLT:
    case LIR_INST_FCMP_OLE:
    case LIR_INST_FCMP_UEQ:
    case LIR_INST_FCMP_UNE:
    case LIR_INST_FCMP_ORD:
    case LIR_INST_FCMP_UNO:
    case LIR_INST_FCMP_UGT:
    case LIR_INST_FCMP_UGE:
    case LIR_INST_FCMP_ULT:
    case LIR_INST_FCMP_ULE:
    case LIR_INST_ICMP_EQ:
    case LIR_INST_ICMP_NE:
    case LIR_INST_ICMP_SGT:
    case LIR_INST_ICMP_SGE:
    case LIR_INST_ICMP_SLT:
    case LIR_INST_ICMP_SLE:
    case LIR_INST_ICMP_UGT:
    case LIR_INST_ICMP_UGE:
    case LIR_INST_ICMP_ULT:
    case LIR_INST_ICMP_ULE: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue value = cl_emit_binary(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_ISHL: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue value = cl_emit_ishl(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_USHR: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue value = cl_emit_ushr(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_SSHR: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        CraneliftValue value = cl_emit_sshr(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_SADD_OVERFLOW:
    case LIR_INST_UADD_OVERFLOW:
    case LIR_INST_SSUB_OVERFLOW:
    case LIR_INST_USUB_OVERFLOW:
    case LIR_INST_SMUL_OVERFLOW:
    case LIR_INST_UMUL_OVERFLOW: {
        auto derived = container_of(inst, struct LirBinaryInst, inst);
        cl_emit_overflow(ctx, derived);
        break;
    }

    case LIR_INST_FABS:
    case LIR_INST_CEIL:
    case LIR_INST_FLOOR:
    case LIR_INST_TRUNC:
    case LIR_INST_ROUNDEVEN:
    case LIR_INST_RINT:
    case LIR_INST_NEARBYINT:
    case LIR_INST_SQRT:
    case LIR_INST_FNEG:
    case LIR_INST_INEG:
    case LIR_INST_BNOT:
    case LIR_INST_POPCNT:
    case LIR_INST_BSWAP:
    case LIR_INST_IABS:
    case LIR_INST_CTZ: {
        auto derived = container_of(inst, struct LirUnaryInst, inst);
        CraneliftValue value = cl_emit_unary(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_BITREV: {
        auto derived = container_of(inst, struct LirUnaryInst, inst);
        CraneliftValue value = cl_emit_bitrev(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_CLZ: {
        auto derived = container_of(inst, struct LirUnaryInst, inst);
        CraneliftValue value = cl_emit_clz(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_IREDUCE: {
        auto derived = container_of(inst, struct LirCastInst, inst);
        CraneliftValue value = cl_emit_ireduce(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_SEXTEND: {
        auto derived = container_of(inst, struct LirCastInst, inst);
        CraneliftValue value = cl_emit_sextend(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_UEXTEND: {
        auto derived = container_of(inst, struct LirCastInst, inst);
        CraneliftValue value = cl_emit_uextend(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_FCVT_FROM_SINT:
    case LIR_INST_FCVT_FROM_UINT:
    case LIR_INST_FCVT_TO_SINT:
    case LIR_INST_FCVT_TO_UINT:
    case LIR_INST_FPROMOTE:
    case LIR_INST_FDEMOTE:
    case LIR_INST_BITCAST:
    case LIR_INST_SPLAT: {
        auto derived = container_of(inst, struct LirCastInst, inst);
        CraneliftValue value = cl_emit_cast(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_STORE: {
        auto derived = container_of(inst, struct LirStoreInst, inst);
        cl_emit_store(ctx, derived);
        break;
    }

    case LIR_INST_BR: {
        auto derived = container_of(inst, struct LirBrInst, inst);
        cl_emit_br(ctx, derived);
        break;
    }

    case LIR_INST_BRIF: {
        auto derived = container_of(inst, struct LirBrIfInst, inst);
        cl_emit_brif(ctx, derived);
        break;
    }

    case LIR_INST_SWITCH: {
        auto derived = container_of(inst, struct LirSwitchInst, inst);
        cl_emit_switch(ctx, derived);
        break;
    }

    case LIR_INST_PHI:
        break;

    case LIR_INST_RETURN: {
        auto derived = container_of(inst, struct LirReturnInst, inst);
        cl_emit_return(ctx, derived);
        break;
    }

    case LIR_INST_FENCE:
    case LIR_INST_FENCE_SINGLETHREAD:
        cranelift_fence(ctx->builder);
        break;

    case LIR_INST_UNREACHABLE:
        cranelift_trap(ctx->builder);
        break;

    case LIR_INST_VA_START: {
        auto derived = container_of(inst, struct LirVAInst, inst);
        cl_emit_va_start(ctx, derived->addr);
        break;
    }

    case LIR_INST_CALL: {
        auto derived = container_of(inst, struct LirCallInst, inst);
        cl_emit_call(ctx, derived);
        break;
    }

    case LIR_INST_SELECT: {
        auto derived = container_of(inst, struct LirSelectInst, inst);
        CraneliftValue value = cl_emit_select(ctx, derived);
        cl_result_put(ctx, inst, 0, value);
        break;
    }

    case LIR_INST_FMA: {
        auto derived = container_of(inst, struct LirFMulAddInst, inst);
        CraneliftValue value = cl_emit_fma(ctx, derived);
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
    CraneliftBlock cranelift_block = ptr_entry_get(&ctx->blocks, block);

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
    uintptr_t found;
    if (ptr_entry_lookup(&ctx->blocks, block, &found))
        return found;

    CraneliftBlock new = cranelift_create_block(ctx->builder);
    ptr_entry_put(&ctx->arena, &ctx->blocks, block, new);

    struct LirBlock *entry = list_first_entry(&ctx->function->blocks, struct LirBlock, node);
    if (block == entry) {
        cranelift_append_block_function_params(ctx->builder, new);
        return new;
    }

    struct LirInst *inst;
    list_for_each_entry (inst, &block->insts, node) {
        if (inst->kind != LIR_INST_PHI)
            break;

        auto phi = container_of(inst, struct LirPhiInst, inst);
        CraneliftType type = cl_builtin_type(ctx->module, phi->type);
        cranelift_append_block_param(ctx->builder, new, type);
    }

    return new;
}

static enum CraneliftLinkage cl_linkage(enum LirLinkageKind linkage)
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
    list_for_each_entry (it, &ctx->lir_module->globals, node) {
        CraneliftGlobal value = cranelift_declare_global(ctx->module, it->name, cl_linkage(it->linkage), it->readonly);
        ptr_entry_put(&ctx->arena, &ctx->symbols, &it->symbol, value);
    }
}

static void cl_emit_globals(struct CLModule *ctx)
{
    struct LirGlobal *it;
    list_for_each_entry (it, &ctx->lir_module->globals, node) {
        if (!it->init)
            continue;

        struct LirData *init = it->init;
        CraneliftGlobal value = ptr_entry_get(&ctx->symbols, &it->symbol);

        struct CraneliftData *data = cranelift_data_create(init->size, init->alignment);
        cranelift_data_write(data, 0, init->bytes, init->size);

        struct LirRelocation *reloc;
        list_for_each_entry (reloc, &init->relocations, node) {
            uintptr_t symbol = ptr_entry_get(&ctx->symbols, reloc->symbol);
            switch (reloc->symbol->kind) {
            case LIR_SYMBOL_GLOBAL:
                cranelift_data_write_global_addr(ctx->module, data, reloc->offset, symbol, reloc->addend);
                break;
            case LIR_SYMBOL_FUNCTION:
                cranelift_data_write_function_addr(ctx->module, data, reloc->offset, symbol);
                break;
            }
        }

        cranelift_global_init(ctx->module, value, data);
    }
}

static void cl_declare_functions(struct CLModule *ctx)
{
    struct LirFunction *it;
    list_for_each_entry (it, &ctx->lir_module->functions, node) {
        struct CraneliftSignature *sig = function_signature_create(ctx, it->signature);
        CraneliftFunction value = cranelift_declare_function(ctx->module, sig, it->name, cl_linkage(it->linkage));
        ptr_entry_put(&ctx->arena, &ctx->symbols, &it->symbol, value);
    }
}

static void cl_emit_functions(struct CLModule *ctx)
{
    struct LirFunction *fn;
    list_for_each_entry (fn, &ctx->lir_module->functions, node) {
        if (list_empty(&fn->blocks))
            continue;

        struct CLBuilder builder;
        cl_builder_init(&builder, ctx, fn);

        struct LirBlock *block;
        list_for_each_entry (block, &fn->blocks, node) {
            cl_builder_append(&builder, block);

            struct LirInst *inst;
            list_for_each_entry (inst, &block->insts, node) {
                cl_emit_inst(&builder, inst);
            }
        }

        cl_builder_dispose(&builder);
    }
}

void cranelift_emit_impl(struct LirModule *ctx, struct driver *driver, const char *path)
{
    struct CLModule cl;
    cl_module_init(&cl, ctx, driver);

    cl_declare_globals(&cl);
    cl_declare_functions(&cl);
    cl_emit_globals(&cl);
    cl_emit_functions(&cl);

    if (driver->asm_only)
        cranelift_write_ir(cl.module, path);
    else
        cranelift_write_obj(cl.module, path);

    cl_module_dispose(&cl);
}
