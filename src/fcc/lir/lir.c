#include "lir.h"

#include "report.h"

#include "linux/ilog2.h"
#include "linux/overflow.h"

#include <string.h>

void lir_module_init(struct LirModule *ctx, struct target *target)
{
    ctx->target = target;
    arena_init(&ctx->arena);
    INIT_LIST_HEAD(&ctx->globals);
    INIT_LIST_HEAD(&ctx->functions);
}

void lir_module_dispose(struct LirModule *ctx)
{
    arena_dispose(&ctx->arena);
}

struct LirType lir_type_i8(void)
{
    return (struct LirType){LIR_TYPE_I8, 1, 1};
}

struct LirType lir_type_i8x2(void)
{
    return (struct LirType){LIR_TYPE_I8X2, 2, 2};
}

struct LirType lir_type_i8x4(void)
{
    return (struct LirType){LIR_TYPE_I8X4, 4, 4};
}

struct LirType lir_type_i8x8(void)
{
    return (struct LirType){LIR_TYPE_I8X8, 8, 8};
}

struct LirType lir_type_i8x16(void)
{
    return (struct LirType){LIR_TYPE_I8X16, 16, 16};
}

struct LirType lir_type_i16(void)
{
    return (struct LirType){LIR_TYPE_I16, 2, 2};
}

struct LirType lir_type_i16x2(void)
{
    return (struct LirType){LIR_TYPE_I16X2, 4, 4};
}

struct LirType lir_type_i16x4(void)
{
    return (struct LirType){LIR_TYPE_I16X4, 8, 8};
}

struct LirType lir_type_i16x8(void)
{
    return (struct LirType){LIR_TYPE_I16X8, 16, 16};
}

struct LirType lir_type_i32(void)
{
    return (struct LirType){LIR_TYPE_I32, 4, 4};
}

struct LirType lir_type_i32x2(void)
{
    return (struct LirType){LIR_TYPE_I32X2, 8, 8};
}

struct LirType lir_type_i32x4(void)
{
    return (struct LirType){LIR_TYPE_I32X4, 16, 16};
}

struct LirType lir_type_i64(void)
{
    return (struct LirType){LIR_TYPE_I64, 8, 8};
}

struct LirType lir_type_i64x2(void)
{
    return (struct LirType){LIR_TYPE_I64X2, 16, 16};
}

struct LirType lir_type_i128(void)
{
    return (struct LirType){LIR_TYPE_I128, 16, 16};
}

struct LirType lir_type_f16(void)
{
    return (struct LirType){LIR_TYPE_F16, 2, 2};
}

struct LirType lir_type_f16x2(void)
{
    return (struct LirType){LIR_TYPE_F16X2, 4, 4};
}

struct LirType lir_type_f16x4(void)
{
    return (struct LirType){LIR_TYPE_F16X4, 8, 8};
}

struct LirType lir_type_f16x8(void)
{
    return (struct LirType){LIR_TYPE_F16X8, 16, 16};
}

struct LirType lir_type_f32(void)
{
    return (struct LirType){LIR_TYPE_F32, 4, 4};
}

struct LirType lir_type_f32x2(void)
{
    return (struct LirType){LIR_TYPE_F32X2, 8, 8};
}

struct LirType lir_type_f32x4(void)
{
    return (struct LirType){LIR_TYPE_F32X4, 16, 16};
}

struct LirType lir_type_f64(void)
{
    return (struct LirType){LIR_TYPE_F64, 8, 8};
}

struct LirType lir_type_f64x2(void)
{
    return (struct LirType){LIR_TYPE_F64X2, 16, 16};
}

struct LirType lir_type_f128(void)
{
    return (struct LirType){LIR_TYPE_F128, 16, 16};
}

bool lir_type_equal(struct LirType a, struct LirType b)
{
    return a.kind == b.kind;
}

static bool lir_type_is_integral(struct LirType type)
{
    switch (type.kind) {
    case LIR_TYPE_I8:
    case LIR_TYPE_I16:
    case LIR_TYPE_I32:
    case LIR_TYPE_I64:
    case LIR_TYPE_I128:
        return true;
    default:
        return false;
    }
}

static bool lir_type_is_floating(struct LirType type)
{
    switch (type.kind) {
    case LIR_TYPE_F16:
    case LIR_TYPE_F32:
    case LIR_TYPE_F64:
    case LIR_TYPE_F128:
        return true;
    default:
        return false;
    }
}

struct LirType lir_type_lane(struct LirType type)
{
    switch (type.kind) {
    case LIR_TYPE_I8X2:
    case LIR_TYPE_I8X4:
    case LIR_TYPE_I8X8:
    case LIR_TYPE_I8X16:
        return lir_type_i8();
    case LIR_TYPE_I16X2:
    case LIR_TYPE_I16X4:
    case LIR_TYPE_I16X8:
        return lir_type_i16();
    case LIR_TYPE_I32X2:
    case LIR_TYPE_I32X4:
        return lir_type_i32();
    case LIR_TYPE_I64X2:
        return lir_type_i64();
    case LIR_TYPE_F16X2:
    case LIR_TYPE_F16X4:
    case LIR_TYPE_F16X8:
        return lir_type_f16();
    case LIR_TYPE_F32X2:
    case LIR_TYPE_F32X4:
        return lir_type_f32();
    case LIR_TYPE_F64X2:
        return lir_type_f64();
    default:
        return type;
    }
}

u32 lir_type_lanes(struct LirType type)
{
    return type.size / lir_type_lane(type).size;
}

static bool lir_type_is_vector(struct LirType type)
{
    return lir_type_lanes(type) > 1;
}

struct LirType lir_type_vector(struct LirType elem, u32 count)
{
    if (!lir_type_is_integral(elem) && !lir_type_is_floating(elem))
        report_fatal_error("LIR vector requires a scalar integer or floating-point lane type");

    if (count < 2 || !is_power_of_2(count) || count > 16 / elem.size)
        report_fatal_error(
            "LIR vector requires a power-of-two lane count of at least two and a width of at most 128 bits");

    switch (count) {
    case 2:
        switch (elem.kind) {
        case LIR_TYPE_I8:
            return lir_type_i8x2();
        case LIR_TYPE_I16:
            return lir_type_i16x2();
        case LIR_TYPE_I32:
            return lir_type_i32x2();
        case LIR_TYPE_I64:
            return lir_type_i64x2();
        case LIR_TYPE_F16:
            return lir_type_f16x2();
        case LIR_TYPE_F32:
            return lir_type_f32x2();
        case LIR_TYPE_F64:
            return lir_type_f64x2();
        default:
            unreachable();
        }

    case 4:
        switch (elem.kind) {
        case LIR_TYPE_I8:
            return lir_type_i8x4();
        case LIR_TYPE_I16:
            return lir_type_i16x4();
        case LIR_TYPE_I32:
            return lir_type_i32x4();
        case LIR_TYPE_F16:
            return lir_type_f16x4();
        case LIR_TYPE_F32:
            return lir_type_f32x4();
        default:
            unreachable();
        }

    case 8:
        switch (elem.kind) {
        case LIR_TYPE_I8:
            return lir_type_i8x8();
        case LIR_TYPE_I16:
            return lir_type_i16x8();
        case LIR_TYPE_F16:
            return lir_type_f16x8();
        default:
            unreachable();
        }

    case 16:
        return lir_type_i8x16();

    default:
        unreachable();
    }
}

struct LirSignature *lir_signature_new(struct LirModule *ctx, size_t num_fixed, bool variadic)
{
    struct LirSignature *new = arena_bump(&ctx->arena, sizeof *new);
    new->variadic = variadic;
    new->num_fixed = num_fixed;
    INIT_LIST_HEAD(&new->params);
    INIT_LIST_HEAD(&new->returns);
    return new;
}

static void signature_add_return(struct LirModule *ctx, struct LirSignature *signature, struct LirType type,
                                 enum LirAbiKind kind)
{
    struct LirSignatureReturn *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = kind;
    new->type = type;
    list_add_tail(&new->node, &signature->returns);
}

void lir_signature_add_return(struct LirModule *ctx, struct LirSignature *signature, struct LirType type)
{
    signature_add_return(ctx, signature, type, LIR_ABI_NONE);
}

void lir_signature_add_return_sext(struct LirModule *ctx, struct LirSignature *signature, struct LirType type)
{
    signature_add_return(ctx, signature, type, LIR_ABI_SEXT);
}

void lir_signature_add_return_uext(struct LirModule *ctx, struct LirSignature *signature, struct LirType type)
{
    signature_add_return(ctx, signature, type, LIR_ABI_UEXT);
}

static struct LirSignatureParam *signature_add_param(struct LirModule *ctx, struct LirSignature *signature,
                                                     enum LirAbiKind kind)
{
    struct LirSignatureParam *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = kind;
    list_add_tail(&new->node, &signature->params);
    return new;
}

struct LirSignatureParam *lir_signature_add_param(struct LirModule *ctx, struct LirSignature *signature,
                                                  struct LirType type)
{
    struct LirSignatureParam *new = signature_add_param(ctx, signature, LIR_ABI_NONE);
    new->type = type;
    return new;
}

struct LirSignatureParam *lir_signature_add_param_sext(struct LirModule *ctx, struct LirSignature *signature,
                                                       struct LirType type)
{
    struct LirSignatureParam *new = signature_add_param(ctx, signature, LIR_ABI_SEXT);
    new->type = type;
    return new;
}

struct LirSignatureParam *lir_signature_add_param_uext(struct LirModule *ctx, struct LirSignature *signature,
                                                       struct LirType type)
{
    struct LirSignatureParam *new = signature_add_param(ctx, signature, LIR_ABI_UEXT);
    new->type = type;
    return new;
}

struct LirSignatureParam *lir_signature_add_param_sret(struct LirModule *ctx, struct LirSignature *signature)
{
    struct LirSignatureParam *new = signature_add_param(ctx, signature, LIR_ABI_SRET);
    new->type = lir_type_i64();
    return new;
}

struct LirSignatureParam *lir_signature_add_param_byval(struct LirModule *ctx, struct LirSignature *signature, u64 size)
{
    struct LirSignatureParam *new = signature_add_param(ctx, signature, LIR_ABI_BYVAL);
    new->size = size;
    return new;
}

struct LirData *lir_data_new(struct LirModule *ctx, size_t size, u64 alignment)
{
    struct LirData *new = arena_bump(&ctx->arena, struct_size(new, bytes, size));
    new->size = size;
    new->alignment = alignment;
    memset(new->bytes, 0, size);
    INIT_LIST_HEAD(&new->relocations);
    return new;
}

void lir_data_add_relocation(struct LirModule *ctx, struct LirData *data, size_t offset, s64 addend,
                             struct LirSymbol *symbol)
{
    struct LirRelocation *new = arena_bump(&ctx->arena, sizeof *new);
    new->offset = offset;
    new->addend = addend;
    new->symbol = symbol;
    list_add_tail(&new->node, &data->relocations);
}

static void lir_symbol_init(struct LirModule *ctx, struct LirSymbol *symbol, enum LirSymbolKind kind, const char *name,
                            enum LirLinkageKind linkage)
{
    symbol->kind = kind;
    symbol->name = arena_strdup(&ctx->arena, name);
    symbol->linkage = linkage;
}

struct LirGlobal *lir_module_global(struct LirModule *ctx, const char *name, enum LirLinkageKind linkage, bool readonly)
{
    struct LirGlobal *new = arena_bump(&ctx->arena, sizeof *new);
    lir_symbol_init(ctx, &new->symbol, LIR_SYMBOL_GLOBAL, name, linkage);
    new->init = nullptr;
    new->readonly = readonly;
    list_add_tail(&new->node, &ctx->globals);
    return new;
}

struct LirFunction *lir_module_function(struct LirModule *ctx, struct LirSignature *signature, const char *name,
                                        enum LirLinkageKind linkage)
{
    struct LirFunction *new = arena_bump(&ctx->arena, sizeof *new);
    lir_symbol_init(ctx, &new->symbol, LIR_SYMBOL_FUNCTION, name, linkage);
    new->signature = signature;
    INIT_LIST_HEAD(&new->blocks);
    list_add_tail(&new->node, &ctx->functions);
    return new;
}

struct LirValue *lir_value_new(struct LirModule *module, struct LirInst *inst, struct LirType type, size_t index)
{
    struct LirValue *new = arena_bump(&module->arena, sizeof *new);
    new->inst = inst;
    new->type = type;
    new->index = index;
    return new;
}

void lir_builder_init(struct LirBuilder *ctx, struct LirModule *module, struct LirFunction *function)
{
    ctx->insert = nullptr;
    ctx->current = nullptr;
    ctx->module = module;
    ctx->function = function;
}

struct LirBlock *lir_block_new(struct LirBuilder *ctx)
{
    struct LirBlock *new = arena_bump(&ctx->module->arena, sizeof *new);
    INIT_LIST_HEAD(&new->insts);
    return new;
}

void lir_builder_append(struct LirBuilder *ctx, struct LirBlock *block)
{
    if (ctx->insert)
        report_fatal_error("LIR block must end with a terminator");

    lir_builder_switch(ctx, block);
    list_add_tail(&block->node, &ctx->function->blocks);
}

void lir_builder_insert(struct LirBuilder *ctx, struct LirBlock *block)
{
    if (ctx->insert)
        report_fatal_error("LIR block must end with a terminator");

    list_add(&block->node, &ctx->current->node);
    lir_builder_switch(ctx, block);
}

void lir_builder_switch(struct LirBuilder *ctx, struct LirBlock *block)
{
    ctx->current = block;
    ctx->insert = block->insts.prev;
}

static void lir_inst_init(struct LirBuilder *ctx, struct LirInst *new, enum LirInstKind kind)
{
    if (!ctx->insert)
        report_fatal_error("LIR instruction must not follow a terminator");

    new->kind = kind;
    list_add_tail(&new->node, ctx->insert);
}

struct LirInst *lir_emit_trap(struct LirBuilder *ctx)
{
    struct LirInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, new, LIR_INST_TRAP);
    ctx->insert = nullptr;
    return new;
}

struct LirInst *lir_emit_fence(struct LirBuilder *ctx)
{
    struct LirInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, new, LIR_INST_FENCE);
    return new;
}

struct LirInst *lir_emit_sequence_point(struct LirBuilder *ctx)
{
    struct LirInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, new, LIR_INST_SEQUENCE_POINT);
    return new;
}

struct LirInst *lir_emit_jump(struct LirBuilder *ctx, struct LirBlock *block)
{
    struct LirJumpInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_JUMP);
    new->block = block;
    ctx->insert = nullptr;
    return &new->inst;
}

struct LirInst *lir_emit_brif(struct LirBuilder *ctx, struct LirValue *cond, struct LirBlock *then_block,
                              struct LirBlock *else_block)
{
    if (!lir_type_is_integral(cond->type))
        report_fatal_error("LIR 'brif' requires a scalar integer condition");

    struct LirBrIfInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_BRIF);
    new->cond = cond;
    new->then_block = then_block;
    new->else_block = else_block;

    ctx->insert = nullptr;
    return &new->inst;
}

struct LirInst *lir_emit_br_table(struct LirBuilder *ctx, struct LirValue *index, struct LirBlock *else_block,
                                  struct LirBlock *blocks[], size_t count)
{
    if (!lir_type_equal(index->type, lir_type_i32()) || count > UINT32_MAX)
        report_fatal_error("LIR 'br_table' requires an i32 index and at most UINT32_MAX blocks");

    struct LirBrTableInst *new = arena_bump(&ctx->module->arena, struct_size(new, blocks, count));
    lir_inst_init(ctx, &new->inst, LIR_INST_BR_TABLE);
    new->count = count;
    new->index = index;
    new->else_block = else_block;
    memcpy(new->blocks, blocks, count * sizeof(struct LirBlock *));

    ctx->insert = nullptr;
    return &new->inst;
}

struct LirInst *lir_emit_return(struct LirBuilder *ctx, struct LirValue *values[])
{
    size_t count = 0;

    struct LirSignatureReturn *it;
    list_for_each_entry (it, &ctx->function->signature->returns, node) {
        if (!lir_type_equal(values[count++]->type, it->type))
            report_fatal_error("LIR 'return' requires values of the signature return types");
    }

    struct LirReturnInst *new = arena_bump(&ctx->module->arena, struct_size(new, values, count));
    lir_inst_init(ctx, &new->inst, LIR_INST_RETURN);
    memcpy(new->values, values, count * sizeof(struct LirValue *));

    ctx->insert = nullptr;
    return &new->inst;
}

static bool lir_call_signature_matches(struct LirSignature *signature, struct LirSignature *callee)
{
    if (signature->variadic != callee->variadic || signature->num_fixed != callee->num_fixed)
        return false;

    if (list_count_nodes(&signature->returns) != list_count_nodes(&callee->returns))
        return false;

    auto ret = list_first_entry(&signature->returns, struct LirSignatureReturn, node);

    struct LirSignatureReturn *callee_ret;
    list_for_each_entry (callee_ret, &callee->returns, node) {
        if (ret->kind != callee_ret->kind || !lir_type_equal(ret->type, callee_ret->type))
            return false;

        ret = list_next_entry(ret, node);
    }

    size_t num_params = list_count_nodes(&callee->params);
    size_t num_args = list_count_nodes(&signature->params);
    if (callee->variadic ? num_args < num_params : num_args != num_params)
        return false;

    auto param = list_first_entry(&signature->params, struct LirSignatureParam, node);

    struct LirSignatureParam *callee_param;
    list_for_each_entry (callee_param, &callee->params, node) {
        if (param->kind != callee_param->kind)
            return false;

        if (param->kind == LIR_ABI_BYVAL && param->size != callee_param->size)
            return false;

        if (param->kind != LIR_ABI_BYVAL && !lir_type_equal(param->type, callee_param->type))
            return false;

        param = list_next_entry(param, node);
    }

    return true;
}

static void lir_call_args(const char *name, struct LirSignature *signature, struct LirValue *args[])
{
    size_t index = 0;

    struct LirSignatureParam *it;
    list_for_each_entry (it, &signature->params, node) {
        struct LirType type = it->kind != LIR_ABI_BYVAL ? it->type : lir_type_i64();
        if (!lir_type_equal(args[index++]->type, type))
            report_fatal_error("LIR '%s' requires arguments of the signature parameter types", name);
    }
}

static void lir_call_results(struct LirBuilder *ctx, struct LirInst *inst, struct LirSignature *signature,
                             struct LirValue *results[])
{
    size_t index = 0;
    struct LirSignatureReturn *it;
    list_for_each_entry (it, &signature->returns, node) {
        results[index] = lir_value_new(ctx->module, inst, it->type, index);
        index++;
    }
}

struct LirInst *lir_emit_call(struct LirBuilder *ctx, struct LirSignature *signature, struct LirFunction *function,
                              struct LirValue *args[], struct LirValue *results[])
{
    if (!lir_call_signature_matches(signature, function->signature))
        report_fatal_error("LIR 'call' requires a signature matching the callee signature");

    size_t num_args = list_count_nodes(&signature->params);
    lir_call_args("call", signature, args);

    struct LirCallInst *new = arena_bump(&ctx->module->arena, struct_size(new, args, num_args));
    lir_inst_init(ctx, &new->inst, LIR_INST_CALL);
    new->function = function;
    new->signature = signature;
    memcpy(new->args, args, num_args * sizeof(struct LirValue *));

    lir_call_results(ctx, &new->inst, signature, results);
    return &new->inst;
}

struct LirInst *lir_emit_call_indirect(struct LirBuilder *ctx, struct LirSignature *signature, struct LirValue *callee,
                                       struct LirValue *args[], struct LirValue *results[])
{
    if (!lir_type_equal(callee->type, lir_type_i64()))
        report_fatal_error("LIR 'call_indirect' requires an i64 address");

    size_t num_args = list_count_nodes(&signature->params);
    lir_call_args("call_indirect", signature, args);

    struct LirCallIndirectInst *new = arena_bump(&ctx->module->arena, struct_size(new, args, num_args));
    lir_inst_init(ctx, &new->inst, LIR_INST_CALL_INDIRECT);
    new->callee = callee;
    new->signature = signature;
    memcpy(new->args, args, num_args * sizeof(struct LirValue *));

    lir_call_results(ctx, &new->inst, signature, results);
    return &new->inst;
}

struct LirValue *lir_emit_func_addr(struct LirBuilder *ctx, struct LirFunction *function)
{
    struct LirFuncAddrInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_FUNC_ADDR);
    new->function = function;
    return lir_value_new(ctx->module, &new->inst, lir_type_i64(), 0);
}

static struct LirValue *lir_cast(struct LirBuilder *ctx, enum LirInstKind kind, struct LirValue *value,
                                 struct LirType type)
{
    struct LirCastInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, kind);
    new->type = type;
    new->value = value;
    return lir_value_new(ctx->module, &new->inst, type, 0);
}

struct LirValue *lir_emit_splat(struct LirBuilder *ctx, struct LirValue *value, struct LirType type)
{
    if (!lir_type_is_vector(type) || !lir_type_equal(value->type, lir_type_lane(type)))
        report_fatal_error("LIR 'splat' requires a vector type and an operand of its lane type");

    return lir_cast(ctx, LIR_INST_SPLAT, value, type);
}

struct LirValue *lir_emit_bitcast(struct LirBuilder *ctx, struct LirValue *value, struct LirType type)
{
    if (value->type.size != type.size)
        report_fatal_error("LIR 'bitcast' requires an operand and a type of the same bit width");

    if (lir_type_equal(value->type, type))
        return value;

    return lir_cast(ctx, LIR_INST_BITCAST, value, type);
}

struct LirValue *lir_emit_scalar_to_vector(struct LirBuilder *ctx, struct LirValue *value, struct LirType type)
{
    if (!lir_type_is_vector(type) || !lir_type_equal(value->type, lir_type_lane(type)))
        report_fatal_error("LIR 'scalar_to_vector' requires a vector type and an operand of its lane type");

    return lir_cast(ctx, LIR_INST_SCALAR_TO_VECTOR, value, type);
}

struct LirValue *lir_emit_ireduce(struct LirBuilder *ctx, struct LirValue *value, struct LirType type)
{
    if (!lir_type_is_integral(value->type) || !lir_type_is_integral(type) || type.size > value->type.size)
        report_fatal_error("LIR 'ireduce' requires a scalar integer operand and a narrower scalar integer type");

    if (lir_type_equal(value->type, type))
        return value;

    return lir_cast(ctx, LIR_INST_IREDUCE, value, type);
}

struct LirValue *lir_emit_uextend(struct LirBuilder *ctx, struct LirValue *value, struct LirType type)
{
    if (!lir_type_is_integral(value->type) || !lir_type_is_integral(type) || type.size < value->type.size)
        report_fatal_error("LIR 'uextend' requires a scalar integer operand and a wider scalar integer type");

    if (lir_type_equal(value->type, type))
        return value;

    return lir_cast(ctx, LIR_INST_UEXTEND, value, type);
}

struct LirValue *lir_emit_sextend(struct LirBuilder *ctx, struct LirValue *value, struct LirType type)
{
    if (!lir_type_is_integral(value->type) || !lir_type_is_integral(type) || type.size < value->type.size)
        report_fatal_error("LIR 'sextend' requires a scalar integer operand and a wider scalar integer type");

    if (lir_type_equal(value->type, type))
        return value;

    return lir_cast(ctx, LIR_INST_SEXTEND, value, type);
}

struct LirValue *lir_emit_fpromote(struct LirBuilder *ctx, struct LirValue *value, struct LirType type)
{
    if (!lir_type_is_floating(value->type) || !lir_type_is_floating(type) || type.size <= value->type.size)
        report_fatal_error(
            "LIR 'fpromote' requires a scalar floating-point operand and a wider scalar floating-point type");

    return lir_cast(ctx, LIR_INST_FPROMOTE, value, type);
}

struct LirValue *lir_emit_fdemote(struct LirBuilder *ctx, struct LirValue *value, struct LirType type)
{
    if (!lir_type_is_floating(value->type) || !lir_type_is_floating(type) || type.size >= value->type.size)
        report_fatal_error(
            "LIR 'fdemote' requires a scalar floating-point operand and a narrower scalar floating-point type");

    return lir_cast(ctx, LIR_INST_FDEMOTE, value, type);
}

struct LirValue *lir_emit_fcvt_to_uint(struct LirBuilder *ctx, struct LirValue *value, struct LirType type)
{
    if (!lir_type_is_floating(value->type) || !lir_type_is_integral(type))
        report_fatal_error("LIR 'fcvt_to_uint' requires a scalar floating-point operand and a scalar integer type");

    return lir_cast(ctx, LIR_INST_FCVT_TO_UINT, value, type);
}

struct LirValue *lir_emit_fcvt_to_sint(struct LirBuilder *ctx, struct LirValue *value, struct LirType type)
{
    if (!lir_type_is_floating(value->type) || !lir_type_is_integral(type))
        report_fatal_error("LIR 'fcvt_to_sint' requires a scalar floating-point operand and a scalar integer type");

    return lir_cast(ctx, LIR_INST_FCVT_TO_SINT, value, type);
}

struct LirValue *lir_emit_fcvt_to_uint_sat(struct LirBuilder *ctx, struct LirValue *value, struct LirType type)
{
    struct LirType src = lir_type_lane(value->type);
    struct LirType dst = lir_type_lane(type);

    if (!lir_type_is_floating(src) || !lir_type_is_integral(dst) || lir_type_lanes(value->type) != lir_type_lanes(type))
        report_fatal_error(
            "LIR 'fcvt_to_uint_sat' requires a floating-point operand and an integer type with the same number of lanes");

    return lir_cast(ctx, LIR_INST_FCVT_TO_UINT_SAT, value, type);
}

struct LirValue *lir_emit_fcvt_to_sint_sat(struct LirBuilder *ctx, struct LirValue *value, struct LirType type)
{
    struct LirType src = lir_type_lane(value->type);
    struct LirType dst = lir_type_lane(type);

    if (!lir_type_is_floating(src) || !lir_type_is_integral(dst) || lir_type_lanes(value->type) != lir_type_lanes(type))
        report_fatal_error(
            "LIR 'fcvt_to_sint_sat' requires a floating-point operand and an integer type with the same number of lanes");

    return lir_cast(ctx, LIR_INST_FCVT_TO_SINT_SAT, value, type);
}

struct LirValue *lir_emit_fcvt_from_uint(struct LirBuilder *ctx, struct LirValue *value, struct LirType type)
{
    struct LirType src = lir_type_lane(value->type);
    struct LirType dst = lir_type_lane(type);

    if (!lir_type_is_integral(src) || !lir_type_is_floating(dst) || lir_type_lanes(value->type) != lir_type_lanes(type))
        report_fatal_error(
            "LIR 'fcvt_from_uint' requires an integer operand and a floating-point type with the same number of lanes");

    return lir_cast(ctx, LIR_INST_FCVT_FROM_UINT, value, type);
}

struct LirValue *lir_emit_fcvt_from_sint(struct LirBuilder *ctx, struct LirValue *value, struct LirType type)
{
    struct LirType src = lir_type_lane(value->type);
    struct LirType dst = lir_type_lane(type);

    if (!lir_type_is_integral(src) || !lir_type_is_floating(dst) || lir_type_lanes(value->type) != lir_type_lanes(type))
        report_fatal_error(
            "LIR 'fcvt_from_sint' requires an integer operand and a floating-point type with the same number of lanes");

    return lir_cast(ctx, LIR_INST_FCVT_FROM_SINT, value, type);
}

struct LirValue *lir_emit_insertlane(struct LirBuilder *ctx, struct LirValue *vec, struct LirValue *value, u32 index)
{
    if (!lir_type_is_vector(vec->type) || index >= lir_type_lanes(vec->type) ||
        !lir_type_equal(value->type, lir_type_lane(vec->type)))
        report_fatal_error(
            "LIR 'insertlane' requires a vector operand, a value of its lane type and a lane index in range");

    struct LirInsertLaneInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_INSERTLANE);
    new->vec = vec;
    new->index = index;
    new->value = value;
    return lir_value_new(ctx->module, &new->inst, vec->type, 0);
}

struct LirValue *lir_emit_extractlane(struct LirBuilder *ctx, struct LirValue *vec, u32 index)
{
    if (!lir_type_is_vector(vec->type) || index >= lir_type_lanes(vec->type))
        report_fatal_error("LIR 'extractlane' requires a vector operand and a lane index in range");

    struct LirExtractLaneInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_EXTRACTLANE);
    new->vec = vec;
    new->index = index;
    return lir_value_new(ctx->module, &new->inst, lir_type_lane(vec->type), 0);
}

static struct LirValue *lir_binary(struct LirBuilder *ctx, enum LirInstKind kind, struct LirType type,
                                   struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirBinaryInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, kind);
    new->lhs = lhs;
    new->rhs = rhs;
    return lir_value_new(ctx->module, &new->inst, type, 0);
}

struct LirValue *lir_emit_smin(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_integral(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'smin' requires integer or integer vector operands of the same type");

    return lir_binary(ctx, LIR_INST_SMIN, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_umin(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_integral(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'umin' requires integer or integer vector operands of the same type");

    return lir_binary(ctx, LIR_INST_UMIN, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_smax(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_integral(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'smax' requires integer or integer vector operands of the same type");

    return lir_binary(ctx, LIR_INST_SMAX, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_umax(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_integral(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'umax' requires integer or integer vector operands of the same type");

    return lir_binary(ctx, LIR_INST_UMAX, lhs->type, lhs, rhs);
}

static struct LirType lir_compare_type(struct LirType type)
{
    if (!lir_type_is_vector(type))
        return lir_type_i8();

    switch (type.kind) {
    case LIR_TYPE_F16X2:
        return lir_type_i16x2();
    case LIR_TYPE_F16X4:
        return lir_type_i16x4();
    case LIR_TYPE_F16X8:
        return lir_type_i16x8();
    case LIR_TYPE_F32X2:
        return lir_type_i32x2();
    case LIR_TYPE_F32X4:
        return lir_type_i32x4();
    case LIR_TYPE_F64X2:
        return lir_type_i64x2();
    default:
        return type;
    }
}

struct LirValue *lir_emit_icmp_eq(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_integral(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'icmp eq' requires integer or integer vector operands of the same type");

    return lir_binary(ctx, LIR_INST_ICMP_EQ, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_icmp_ne(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_integral(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'icmp ne' requires integer or integer vector operands of the same type");

    return lir_binary(ctx, LIR_INST_ICMP_NE, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_icmp_slt(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_integral(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'icmp slt' requires integer or integer vector operands of the same type");

    return lir_binary(ctx, LIR_INST_ICMP_SLT, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_icmp_sge(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_integral(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'icmp sge' requires integer or integer vector operands of the same type");

    return lir_binary(ctx, LIR_INST_ICMP_SGE, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_icmp_sgt(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_integral(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'icmp sgt' requires integer or integer vector operands of the same type");

    return lir_binary(ctx, LIR_INST_ICMP_SGT, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_icmp_sle(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_integral(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'icmp sle' requires integer or integer vector operands of the same type");

    return lir_binary(ctx, LIR_INST_ICMP_SLE, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_icmp_ult(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_integral(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'icmp ult' requires integer or integer vector operands of the same type");

    return lir_binary(ctx, LIR_INST_ICMP_ULT, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_icmp_uge(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_integral(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'icmp uge' requires integer or integer vector operands of the same type");

    return lir_binary(ctx, LIR_INST_ICMP_UGE, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_icmp_ugt(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_integral(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'icmp ugt' requires integer or integer vector operands of the same type");

    return lir_binary(ctx, LIR_INST_ICMP_UGT, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_icmp_ule(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_integral(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'icmp ule' requires integer or integer vector operands of the same type");

    return lir_binary(ctx, LIR_INST_ICMP_ULE, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_iadd(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_integral(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'iadd' requires integer or integer vector operands of the same type");

    return lir_binary(ctx, LIR_INST_IADD, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_isub(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_integral(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'isub' requires integer or integer vector operands of the same type");

    return lir_binary(ctx, LIR_INST_ISUB, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_imul(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_integral(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'imul' requires integer or integer vector operands of the same type");

    return lir_binary(ctx, LIR_INST_IMUL, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_umulhi(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_integral(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'umulhi' requires integer or integer vector operands of the same type");

    return lir_binary(ctx, LIR_INST_UMULHI, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_smulhi(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_integral(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'smulhi' requires integer or integer vector operands of the same type");

    return lir_binary(ctx, LIR_INST_SMULHI, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_udiv(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    if (!lir_type_is_integral(lhs->type) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'udiv' requires scalar integer operands of the same type");

    return lir_binary(ctx, LIR_INST_UDIV, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_sdiv(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    if (!lir_type_is_integral(lhs->type) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'sdiv' requires scalar integer operands of the same type");

    return lir_binary(ctx, LIR_INST_SDIV, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_urem(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    if (!lir_type_is_integral(lhs->type) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'urem' requires scalar integer operands of the same type");

    return lir_binary(ctx, LIR_INST_UREM, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_srem(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    if (!lir_type_is_integral(lhs->type) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'srem' requires scalar integer operands of the same type");

    return lir_binary(ctx, LIR_INST_SREM, lhs->type, lhs, rhs);
}

static struct LirValue *lir_emit_overflow(struct LirBuilder *ctx, enum LirInstKind kind, struct LirValue *lhs,
                                          struct LirValue *rhs, struct LirValue **overflow)
{
    struct LirBinaryInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, kind);
    new->lhs = lhs;
    new->rhs = rhs;
    *overflow = lir_value_new(ctx->module, &new->inst, lir_type_i8(), 1);
    return lir_value_new(ctx->module, &new->inst, lhs->type, 0);
}

struct LirValue *lir_emit_uadd_overflow(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs,
                                        struct LirValue **overflow)
{
    if (!lir_type_is_integral(lhs->type) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'uadd_overflow' requires scalar integer operands of the same type");

    return lir_emit_overflow(ctx, LIR_INST_UADD_OVERFLOW, lhs, rhs, overflow);
}

struct LirValue *lir_emit_sadd_overflow(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs,
                                        struct LirValue **overflow)
{
    if (!lir_type_is_integral(lhs->type) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'sadd_overflow' requires scalar integer operands of the same type");

    return lir_emit_overflow(ctx, LIR_INST_SADD_OVERFLOW, lhs, rhs, overflow);
}

struct LirValue *lir_emit_usub_overflow(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs,
                                        struct LirValue **overflow)
{
    if (!lir_type_is_integral(lhs->type) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'usub_overflow' requires scalar integer operands of the same type");

    return lir_emit_overflow(ctx, LIR_INST_USUB_OVERFLOW, lhs, rhs, overflow);
}

struct LirValue *lir_emit_ssub_overflow(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs,
                                        struct LirValue **overflow)
{
    if (!lir_type_is_integral(lhs->type) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'ssub_overflow' requires scalar integer operands of the same type");

    return lir_emit_overflow(ctx, LIR_INST_SSUB_OVERFLOW, lhs, rhs, overflow);
}

struct LirValue *lir_emit_umul_overflow(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs,
                                        struct LirValue **overflow)
{
    if (!lir_type_is_integral(lhs->type) || lir_type_equal(lhs->type, lir_type_i128()) ||
        !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'umul_overflow' requires scalar integer operands of the same type of i8 to i64");

    return lir_emit_overflow(ctx, LIR_INST_UMUL_OVERFLOW, lhs, rhs, overflow);
}

struct LirValue *lir_emit_smul_overflow(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs,
                                        struct LirValue **overflow)
{
    if (!lir_type_is_integral(lhs->type) || lir_type_equal(lhs->type, lir_type_i128()) ||
        !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'smul_overflow' requires scalar integer operands of the same type of i8 to i64");

    return lir_emit_overflow(ctx, LIR_INST_SMUL_OVERFLOW, lhs, rhs, overflow);
}

struct LirValue *lir_emit_band(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    if (!lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'band' requires operands of the same type");

    return lir_binary(ctx, LIR_INST_BAND, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_bor(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    if (!lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'bor' requires operands of the same type");

    return lir_binary(ctx, LIR_INST_BOR, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_bxor(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    if (!lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'bxor' requires operands of the same type");

    return lir_binary(ctx, LIR_INST_BXOR, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_rotl(struct LirBuilder *ctx, struct LirValue *value, struct LirValue *amount)
{
    struct LirType lane = lir_type_lane(value->type);
    if (!lir_type_is_integral(lane) || !lir_type_is_integral(amount->type))
        report_fatal_error("LIR 'rotl' requires an integer or integer vector value and a scalar integer amount");

    return lir_binary(ctx, LIR_INST_ROTL, value->type, value, amount);
}

struct LirValue *lir_emit_rotr(struct LirBuilder *ctx, struct LirValue *value, struct LirValue *amount)
{
    struct LirType lane = lir_type_lane(value->type);
    if (!lir_type_is_integral(lane) || !lir_type_is_integral(amount->type))
        report_fatal_error("LIR 'rotr' requires an integer or integer vector value and a scalar integer amount");

    return lir_binary(ctx, LIR_INST_ROTR, value->type, value, amount);
}

struct LirValue *lir_emit_ishl(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_integral(lane) || !lir_type_is_integral(rhs->type))
        report_fatal_error("LIR 'ishl' requires an integer or integer vector value and a scalar integer amount");

    return lir_binary(ctx, LIR_INST_ISHL, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_ushr(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_integral(lane) || !lir_type_is_integral(rhs->type))
        report_fatal_error("LIR 'ushr' requires an integer or integer vector value and a scalar integer amount");

    return lir_binary(ctx, LIR_INST_USHR, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_sshr(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_integral(lane) || !lir_type_is_integral(rhs->type))
        report_fatal_error("LIR 'sshr' requires an integer or integer vector value and a scalar integer amount");

    return lir_binary(ctx, LIR_INST_SSHR, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_fcmp_ord(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_floating(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'fcmp ord' requires floating-point or floating-point vector operands of the same type");

    return lir_binary(ctx, LIR_INST_FCMP_ORD, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_uno(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_floating(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'fcmp uno' requires floating-point or floating-point vector operands of the same type");

    return lir_binary(ctx, LIR_INST_FCMP_UNO, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_eq(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_floating(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'fcmp eq' requires floating-point or floating-point vector operands of the same type");

    return lir_binary(ctx, LIR_INST_FCMP_EQ, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_ne(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_floating(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'fcmp ne' requires floating-point or floating-point vector operands of the same type");

    return lir_binary(ctx, LIR_INST_FCMP_NE, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_one(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_floating(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'fcmp one' requires floating-point or floating-point vector operands of the same type");

    return lir_binary(ctx, LIR_INST_FCMP_ONE, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_ueq(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_floating(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'fcmp ueq' requires floating-point or floating-point vector operands of the same type");

    return lir_binary(ctx, LIR_INST_FCMP_UEQ, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_lt(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_floating(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'fcmp lt' requires floating-point or floating-point vector operands of the same type");

    return lir_binary(ctx, LIR_INST_FCMP_LT, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_le(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_floating(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'fcmp le' requires floating-point or floating-point vector operands of the same type");

    return lir_binary(ctx, LIR_INST_FCMP_LE, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_gt(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_floating(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'fcmp gt' requires floating-point or floating-point vector operands of the same type");

    return lir_binary(ctx, LIR_INST_FCMP_GT, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_ge(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_floating(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'fcmp ge' requires floating-point or floating-point vector operands of the same type");

    return lir_binary(ctx, LIR_INST_FCMP_GE, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_ult(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_floating(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'fcmp ult' requires floating-point or floating-point vector operands of the same type");

    return lir_binary(ctx, LIR_INST_FCMP_ULT, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_ule(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_floating(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'fcmp ule' requires floating-point or floating-point vector operands of the same type");

    return lir_binary(ctx, LIR_INST_FCMP_ULE, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_ugt(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_floating(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'fcmp ugt' requires floating-point or floating-point vector operands of the same type");

    return lir_binary(ctx, LIR_INST_FCMP_UGT, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_uge(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_floating(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'fcmp uge' requires floating-point or floating-point vector operands of the same type");

    return lir_binary(ctx, LIR_INST_FCMP_UGE, lir_compare_type(lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fadd(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_floating(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'fadd' requires floating-point or floating-point vector operands of the same type");

    return lir_binary(ctx, LIR_INST_FADD, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_fsub(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_floating(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'fsub' requires floating-point or floating-point vector operands of the same type");

    return lir_binary(ctx, LIR_INST_FSUB, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_fmul(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_floating(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'fmul' requires floating-point or floating-point vector operands of the same type");

    return lir_binary(ctx, LIR_INST_FMUL, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_fdiv(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_floating(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'fdiv' requires floating-point or floating-point vector operands of the same type");

    return lir_binary(ctx, LIR_INST_FDIV, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_fcopysign(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_floating(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error(
            "LIR 'fcopysign' requires floating-point or floating-point vector operands of the same type");

    return lir_binary(ctx, LIR_INST_FCOPYSIGN, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_fmin(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_floating(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'fmin' requires floating-point or floating-point vector operands of the same type");

    return lir_binary(ctx, LIR_INST_FMIN, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_fmax(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirType lane = lir_type_lane(lhs->type);
    if (!lir_type_is_floating(lane) || !lir_type_equal(lhs->type, rhs->type))
        report_fatal_error("LIR 'fmax' requires floating-point or floating-point vector operands of the same type");

    return lir_binary(ctx, LIR_INST_FMAX, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_iconcat(struct LirBuilder *ctx, struct LirValue *lo, struct LirValue *hi)
{
    if (!lir_type_is_integral(lo->type) || lir_type_equal(lo->type, lir_type_i128()) ||
        !lir_type_equal(lo->type, hi->type))
        report_fatal_error("LIR 'iconcat' requires scalar integer operands of the same type of i8 to i64");

    struct LirType type;
    if (lir_type_equal(lo->type, lir_type_i8())) {
        type = lir_type_i16();
    } else if (lir_type_equal(lo->type, lir_type_i16())) {
        type = lir_type_i32();
    } else if (lir_type_equal(lo->type, lir_type_i32())) {
        type = lir_type_i64();
    } else {
        type = lir_type_i128();
    }

    return lir_binary(ctx, LIR_INST_ICONCAT, type, lo, hi);
}

struct LirValue *lir_emit_load(struct LirBuilder *ctx, struct LirType type, struct LirValue *addr, u64 alignment)
{
    if (!lir_type_equal(addr->type, lir_type_i64()))
        report_fatal_error("LIR 'load' requires an i64 address");

    struct LirLoadInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_LOAD);
    new->addr = addr;
    new->type = type;
    new->alignment = alignment;
    return lir_value_new(ctx->module, &new->inst, type, 0);
}

struct LirValue *lir_emit_atomic_load(struct LirBuilder *ctx, struct LirType type, struct LirValue *addr, u64 alignment)
{
    if (!lir_type_is_integral(type) || !lir_type_equal(addr->type, lir_type_i64()))
        report_fatal_error("LIR 'atomic_load' requires a scalar integer type and an i64 address");

    struct LirLoadInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_ATOMIC_LOAD);
    new->addr = addr;
    new->type = type;
    new->alignment = alignment;
    return lir_value_new(ctx->module, &new->inst, type, 0);
}

struct LirInst *lir_emit_store(struct LirBuilder *ctx, struct LirValue *dst, struct LirValue *src, u64 alignment)
{
    if (!lir_type_equal(dst->type, lir_type_i64()))
        report_fatal_error("LIR 'store' requires an i64 address");

    struct LirStoreInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_STORE);
    new->dst = dst;
    new->src = src;
    new->alignment = alignment;
    return &new->inst;
}

struct LirInst *lir_emit_atomic_store(struct LirBuilder *ctx, struct LirValue *dst, struct LirValue *src, u64 alignment)
{
    if (!lir_type_is_integral(src->type) || !lir_type_equal(dst->type, lir_type_i64()))
        report_fatal_error("LIR 'atomic_store' requires a scalar integer value and an i64 address");

    struct LirStoreInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_ATOMIC_STORE);
    new->dst = dst;
    new->src = src;
    new->alignment = alignment;
    return &new->inst;
}

struct LirValue *lir_emit_symbol_value(struct LirBuilder *ctx, struct LirGlobal *global)
{
    struct LirSymbolValueInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_SYMBOL_VALUE);
    new->global = global;
    return lir_value_new(ctx->module, &new->inst, lir_type_i64(), 0);
}

static struct LirValue *lir_single_iconst(struct LirBuilder *ctx, struct LirType type, struct mpi value)
{
    struct LirIConstInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_ICONST);
    new->type = type;
    new->value = value;
    return lir_value_new(ctx->module, &new->inst, type, 0);
}

struct LirValue *lir_emit_iconst(struct LirBuilder *ctx, struct LirType type, struct mpi value)
{
    if (!lir_type_is_integral(type))
        report_fatal_error("LIR 'iconst' requires a scalar integer type");

    u64 bits = type.size * 8;
    if (value.size > bits) {
        struct mpi low = mpi_ireduce(value, bits);
        struct mpi zext = mpi_uextend(low, value.size);
        struct mpi sext = mpi_sextend(low, value.size);
        if (!mpi_eq(zext, value) && !mpi_eq(sext, value))
            report_fatal_error("LIR 'iconst' requires a value that fits in the integer type");
    }

    if (lir_type_equal(type, lir_type_i128())) {
        struct LirValue *lo = lir_single_iconst(ctx, lir_type_i64(), u64_to_mpi(value.lo));
        if (value.hi == 0)
            return lir_emit_uextend(ctx, lo, type);

        struct LirValue *hi = lir_single_iconst(ctx, lir_type_i64(), u64_to_mpi(value.hi));
        return lir_emit_iconcat(ctx, lo, hi);
    }

    return lir_single_iconst(ctx, type, value);
}

static struct mpf_type lir_type_float_format(struct LirType type)
{
    static constexpr struct mpf_type formats[] = {
        [LIR_TYPE_F16] = mpf_f16,
        [LIR_TYPE_F32] = mpf_f32,
        [LIR_TYPE_F64] = mpf_f64,
        [LIR_TYPE_F128] = mpf_f128,
    };

    return formats[type.kind];
}

struct LirValue *lir_emit_fconst(struct LirBuilder *ctx, struct LirType type, struct mpf value)
{
    if (!lir_type_is_floating(type))
        report_fatal_error("LIR 'fconst' requires a scalar floating-point type");

    struct mpf_type format = lir_type_float_format(type);
    struct mpf_type actual = mpf_typeof(value);
    if (actual.exponents != format.exponents || actual.mantissas != format.mantissas)
        report_fatal_error("LIR 'fconst' requires a value in the format of the floating-point type");

    struct LirFConstInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_FCONST);
    new->type = type;
    new->value = value;
    return lir_value_new(ctx->module, &new->inst, type, 0);
}

struct LirValue *lir_emit_vconst(struct LirBuilder *ctx, struct LirType type, const unsigned char bytes[])
{
    if (!lir_type_is_vector(type))
        report_fatal_error("LIR 'vconst' requires a vector type");

    u64 size = type.size;
    struct LirVConstInst *new = arena_bump(&ctx->module->arena, struct_size(new, bytes, size));
    lir_inst_init(ctx, &new->inst, LIR_INST_VCONST);
    new->type = type;
    memcpy(new->bytes, bytes, size);
    return lir_value_new(ctx->module, &new->inst, type, 0);
}

struct LirValue *lir_emit_shuffle(struct LirBuilder *ctx, struct LirValue *a, struct LirValue *b, const u8 mask[16])
{
    if (!lir_type_equal(a->type, lir_type_i8x16()) || !lir_type_equal(b->type, lir_type_i8x16()))
        report_fatal_error("LIR 'shuffle' requires i8x16 operands");

    for (size_t i = 0; i < 16; i++) {
        if (mask[i] >= 32)
            report_fatal_error("LIR 'shuffle' requires mask lane indices below 32");
    }

    struct LirShuffleInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_SHUFFLE);
    new->a = a;
    new->b = b;
    memcpy(new->mask, mask, sizeof new->mask);
    return lir_value_new(ctx->module, &new->inst, a->type, 0);
}

struct LirValue *lir_emit_select(struct LirBuilder *ctx, struct LirValue *cond, struct LirValue *then_value,
                                 struct LirValue *else_value)
{
    if (!lir_type_is_integral(cond->type) || !lir_type_equal(then_value->type, else_value->type))
        report_fatal_error("LIR 'select' requires a scalar integer condition and values of the same type");

    struct LirSelectInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_SELECT);
    new->cond = cond;
    new->then_value = then_value;
    new->else_value = else_value;
    return lir_value_new(ctx->module, &new->inst, then_value->type, 0);
}

struct LirValue *lir_emit_bitselect(struct LirBuilder *ctx, struct LirValue *mask, struct LirValue *then_value,
                                    struct LirValue *else_value)
{
    if (!lir_type_equal(mask->type, then_value->type) || !lir_type_equal(then_value->type, else_value->type))
        report_fatal_error("LIR 'bitselect' requires a mask and values of the same type");

    struct LirSelectInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_BITSELECT);
    new->cond = mask;
    new->then_value = then_value;
    new->else_value = else_value;
    return lir_value_new(ctx->module, &new->inst, then_value->type, 0);
}

static struct LirValue *lir_unary(struct LirBuilder *ctx, enum LirInstKind kind, struct LirValue *value)
{
    struct LirUnaryInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, kind);
    new->value = value;
    return lir_value_new(ctx->module, &new->inst, value->type, 0);
}

struct LirValue *lir_emit_ineg(struct LirBuilder *ctx, struct LirValue *value)
{
    struct LirType lane = lir_type_lane(value->type);
    if (!lir_type_is_integral(lane))
        report_fatal_error("LIR 'ineg' requires an integer or integer vector operand");

    return lir_unary(ctx, LIR_INST_INEG, value);
}

struct LirValue *lir_emit_iabs(struct LirBuilder *ctx, struct LirValue *value)
{
    struct LirType lane = lir_type_lane(value->type);
    if (!lir_type_is_integral(lane))
        report_fatal_error("LIR 'iabs' requires an integer or integer vector operand");

    return lir_unary(ctx, LIR_INST_IABS, value);
}

struct LirValue *lir_emit_bnot(struct LirBuilder *ctx, struct LirValue *value)
{
    return lir_unary(ctx, LIR_INST_BNOT, value);
}

struct LirValue *lir_emit_bitrev(struct LirBuilder *ctx, struct LirValue *value)
{
    if (!lir_type_is_integral(value->type))
        report_fatal_error("LIR 'bitrev' requires a scalar integer operand");

    return lir_unary(ctx, LIR_INST_BITREV, value);
}

struct LirValue *lir_emit_clz(struct LirBuilder *ctx, struct LirValue *value)
{
    if (!lir_type_is_integral(value->type))
        report_fatal_error("LIR 'clz' requires a scalar integer operand");

    return lir_unary(ctx, LIR_INST_CLZ, value);
}

struct LirValue *lir_emit_ctz(struct LirBuilder *ctx, struct LirValue *value)
{
    if (!lir_type_is_integral(value->type))
        report_fatal_error("LIR 'ctz' requires a scalar integer operand");

    return lir_unary(ctx, LIR_INST_CTZ, value);
}

struct LirValue *lir_emit_bswap(struct LirBuilder *ctx, struct LirValue *value)
{
    if (!lir_type_is_integral(value->type) || lir_type_equal(value->type, lir_type_i8()))
        report_fatal_error("LIR 'bswap' requires a scalar integer operand of i16 to i128");

    return lir_unary(ctx, LIR_INST_BSWAP, value);
}

struct LirValue *lir_emit_popcnt(struct LirBuilder *ctx, struct LirValue *value)
{
    struct LirType lane = lir_type_lane(value->type);
    if (!lir_type_is_integral(lane))
        report_fatal_error("LIR 'popcnt' requires an integer or integer vector operand");

    return lir_unary(ctx, LIR_INST_POPCNT, value);
}

struct LirValue *lir_emit_sqrt(struct LirBuilder *ctx, struct LirValue *value)
{
    struct LirType lane = lir_type_lane(value->type);
    if (!lir_type_is_floating(lane))
        report_fatal_error("LIR 'sqrt' requires a floating-point or floating-point vector operand");

    return lir_unary(ctx, LIR_INST_SQRT, value);
}

struct LirValue *lir_emit_fneg(struct LirBuilder *ctx, struct LirValue *value)
{
    struct LirType lane = lir_type_lane(value->type);
    if (!lir_type_is_floating(lane))
        report_fatal_error("LIR 'fneg' requires a floating-point or floating-point vector operand");

    return lir_unary(ctx, LIR_INST_FNEG, value);
}

struct LirValue *lir_emit_fabs(struct LirBuilder *ctx, struct LirValue *value)
{
    struct LirType lane = lir_type_lane(value->type);
    if (!lir_type_is_floating(lane))
        report_fatal_error("LIR 'fabs' requires a floating-point or floating-point vector operand");

    return lir_unary(ctx, LIR_INST_FABS, value);
}

struct LirValue *lir_emit_ceil(struct LirBuilder *ctx, struct LirValue *value)
{
    struct LirType lane = lir_type_lane(value->type);
    if (!lir_type_is_floating(lane))
        report_fatal_error("LIR 'ceil' requires a floating-point or floating-point vector operand");

    return lir_unary(ctx, LIR_INST_CEIL, value);
}

struct LirValue *lir_emit_floor(struct LirBuilder *ctx, struct LirValue *value)
{
    struct LirType lane = lir_type_lane(value->type);
    if (!lir_type_is_floating(lane))
        report_fatal_error("LIR 'floor' requires a floating-point or floating-point vector operand");

    return lir_unary(ctx, LIR_INST_FLOOR, value);
}

struct LirValue *lir_emit_trunc(struct LirBuilder *ctx, struct LirValue *value)
{
    struct LirType lane = lir_type_lane(value->type);
    if (!lir_type_is_floating(lane))
        report_fatal_error("LIR 'trunc' requires a floating-point or floating-point vector operand");

    return lir_unary(ctx, LIR_INST_TRUNC, value);
}

struct LirValue *lir_emit_nearest(struct LirBuilder *ctx, struct LirValue *value)
{
    struct LirType lane = lir_type_lane(value->type);
    if (!lir_type_is_floating(lane))
        report_fatal_error("LIR 'nearest' requires a floating-point or floating-point vector operand");

    return lir_unary(ctx, LIR_INST_NEAREST, value);
}

static bool lir_type_is_i8_to_i32_vector(struct LirType type)
{
    struct LirType lane = lir_type_lane(type);
    if (!lir_type_is_vector(type))
        return false;

    return lir_type_equal(lane, lir_type_i8()) || lir_type_equal(lane, lir_type_i16()) ||
           lir_type_equal(lane, lir_type_i32());
}

static struct LirType lir_widen_type(struct LirType type)
{
    switch (type.kind) {
    case LIR_TYPE_I8X2:
        return lir_type_i16();
    case LIR_TYPE_I8X4:
        return lir_type_i16x2();
    case LIR_TYPE_I8X8:
        return lir_type_i16x4();
    case LIR_TYPE_I8X16:
        return lir_type_i16x8();
    case LIR_TYPE_I16X2:
        return lir_type_i32();
    case LIR_TYPE_I16X4:
        return lir_type_i32x2();
    case LIR_TYPE_I16X8:
        return lir_type_i32x4();
    case LIR_TYPE_I32X2:
        return lir_type_i64();
    case LIR_TYPE_I32X4:
        return lir_type_i64x2();
    default:
        unreachable();
    }
}

static struct LirValue *lir_widen(struct LirBuilder *ctx, enum LirInstKind kind, struct LirValue *value)
{
    struct LirUnaryInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, kind);
    new->value = value;
    return lir_value_new(ctx->module, &new->inst, lir_widen_type(value->type), 0);
}

struct LirValue *lir_emit_swiden_low(struct LirBuilder *ctx, struct LirValue *value)
{
    if (!lir_type_is_i8_to_i32_vector(value->type))
        report_fatal_error("LIR 'swiden_low' requires an integer vector operand of i8 to i32 lanes");

    return lir_widen(ctx, LIR_INST_SWIDEN_LOW, value);
}

struct LirValue *lir_emit_uwiden_low(struct LirBuilder *ctx, struct LirValue *value)
{
    if (!lir_type_is_i8_to_i32_vector(value->type))
        report_fatal_error("LIR 'uwiden_low' requires an integer vector operand of i8 to i32 lanes");

    return lir_widen(ctx, LIR_INST_UWIDEN_LOW, value);
}

struct LirValue *lir_emit_fma(struct LirBuilder *ctx, struct LirValue *a, struct LirValue *b, struct LirValue *c)
{
    struct LirType lane = lir_type_lane(a->type);
    if (!lir_type_is_floating(lane) || !lir_type_equal(a->type, b->type) || !lir_type_equal(a->type, c->type))
        report_fatal_error("LIR 'fma' requires floating-point or floating-point vector operands of the same type");

    struct LirFMulAddInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_FMA);
    new->a = a;
    new->b = b;
    new->c = c;
    return lir_value_new(ctx->module, &new->inst, a->type, 0);
}

static struct LirValue *lir_atomic_rmw(struct LirBuilder *ctx, enum LirInstKind kind, struct LirValue *addr,
                                       struct LirValue *value, u64 alignment)
{
    struct LirAtomicRMWInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, kind);
    new->addr = addr;
    new->value = value;
    new->alignment = alignment;
    return lir_value_new(ctx->module, &new->inst, value->type, 0);
}

struct LirValue *lir_emit_atomic_rmw_add(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                         u64 alignment)
{
    if (!lir_type_is_integral(value->type) || !lir_type_equal(addr->type, lir_type_i64()))
        report_fatal_error("LIR 'atomic_rmw_add' requires a scalar integer value and an i64 address");

    return lir_atomic_rmw(ctx, LIR_INST_ATOMIC_RMW_ADD, addr, value, alignment);
}

struct LirValue *lir_emit_atomic_rmw_sub(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                         u64 alignment)
{
    if (!lir_type_is_integral(value->type) || !lir_type_equal(addr->type, lir_type_i64()))
        report_fatal_error("LIR 'atomic_rmw_sub' requires a scalar integer value and an i64 address");

    return lir_atomic_rmw(ctx, LIR_INST_ATOMIC_RMW_SUB, addr, value, alignment);
}

struct LirValue *lir_emit_atomic_rmw_and(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                         u64 alignment)
{
    if (!lir_type_is_integral(value->type) || !lir_type_equal(addr->type, lir_type_i64()))
        report_fatal_error("LIR 'atomic_rmw_and' requires a scalar integer value and an i64 address");

    return lir_atomic_rmw(ctx, LIR_INST_ATOMIC_RMW_AND, addr, value, alignment);
}

struct LirValue *lir_emit_atomic_rmw_nand(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                          u64 alignment)
{
    if (!lir_type_is_integral(value->type) || !lir_type_equal(addr->type, lir_type_i64()))
        report_fatal_error("LIR 'atomic_rmw_nand' requires a scalar integer value and an i64 address");

    return lir_atomic_rmw(ctx, LIR_INST_ATOMIC_RMW_NAND, addr, value, alignment);
}

struct LirValue *lir_emit_atomic_rmw_or(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                        u64 alignment)
{
    if (!lir_type_is_integral(value->type) || !lir_type_equal(addr->type, lir_type_i64()))
        report_fatal_error("LIR 'atomic_rmw_or' requires a scalar integer value and an i64 address");

    return lir_atomic_rmw(ctx, LIR_INST_ATOMIC_RMW_OR, addr, value, alignment);
}

struct LirValue *lir_emit_atomic_rmw_xor(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                         u64 alignment)
{
    if (!lir_type_is_integral(value->type) || !lir_type_equal(addr->type, lir_type_i64()))
        report_fatal_error("LIR 'atomic_rmw_xor' requires a scalar integer value and an i64 address");

    return lir_atomic_rmw(ctx, LIR_INST_ATOMIC_RMW_XOR, addr, value, alignment);
}

struct LirValue *lir_emit_atomic_rmw_xchg(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                          u64 alignment)
{
    if (!lir_type_is_integral(value->type) || !lir_type_equal(addr->type, lir_type_i64()))
        report_fatal_error("LIR 'atomic_rmw_xchg' requires a scalar integer value and an i64 address");

    return lir_atomic_rmw(ctx, LIR_INST_ATOMIC_RMW_XCHG, addr, value, alignment);
}

struct LirValue *lir_emit_atomic_rmw_umin(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                          u64 alignment)
{
    if (!lir_type_is_integral(value->type) || !lir_type_equal(addr->type, lir_type_i64()))
        report_fatal_error("LIR 'atomic_rmw_umin' requires a scalar integer value and an i64 address");

    return lir_atomic_rmw(ctx, LIR_INST_ATOMIC_RMW_UMIN, addr, value, alignment);
}

struct LirValue *lir_emit_atomic_rmw_umax(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                          u64 alignment)
{
    if (!lir_type_is_integral(value->type) || !lir_type_equal(addr->type, lir_type_i64()))
        report_fatal_error("LIR 'atomic_rmw_umax' requires a scalar integer value and an i64 address");

    return lir_atomic_rmw(ctx, LIR_INST_ATOMIC_RMW_UMAX, addr, value, alignment);
}

struct LirValue *lir_emit_atomic_rmw_smin(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                          u64 alignment)
{
    if (!lir_type_is_integral(value->type) || !lir_type_equal(addr->type, lir_type_i64()))
        report_fatal_error("LIR 'atomic_rmw_smin' requires a scalar integer value and an i64 address");

    return lir_atomic_rmw(ctx, LIR_INST_ATOMIC_RMW_SMIN, addr, value, alignment);
}

struct LirValue *lir_emit_atomic_rmw_smax(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                          u64 alignment)
{
    if (!lir_type_is_integral(value->type) || !lir_type_equal(addr->type, lir_type_i64()))
        report_fatal_error("LIR 'atomic_rmw_smax' requires a scalar integer value and an i64 address");

    return lir_atomic_rmw(ctx, LIR_INST_ATOMIC_RMW_SMAX, addr, value, alignment);
}

struct LirValue *lir_emit_atomic_cas(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *expected,
                                     struct LirValue *desired, u64 alignment)
{
    if (!lir_type_is_integral(expected->type) || !lir_type_equal(expected->type, desired->type))
        report_fatal_error("LIR 'atomic_cas' requires scalar integer values of the same type");

    if (!lir_type_equal(addr->type, lir_type_i64()))
        report_fatal_error("LIR 'atomic_cas' requires an i64 address");

    struct LirAtomicCasInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_ATOMIC_CAS);
    new->addr = addr;
    new->desired = desired;
    new->expected = expected;
    new->alignment = alignment;
    return lir_value_new(ctx->module, &new->inst, expected->type, 0);
}

struct LirValue *lir_emit_alloca(struct LirBuilder *ctx, u64 size, u64 alignment)
{
    struct LirAllocaInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_ALLOCA);
    new->size = size;
    new->alignment = alignment;
    return lir_value_new(ctx->module, &new->inst, lir_type_i64(), 0);
}

struct LirValue *lir_emit_alloca_dynamic(struct LirBuilder *ctx, struct LirValue *size, u64 alignment)
{
    if (!lir_type_equal(size->type, lir_type_i64()))
        report_fatal_error("LIR 'alloca_dynamic' requires an i64 size");

    struct LirAllocaDynamicInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_ALLOCA_DYNAMIC);
    new->size = size;
    new->alignment = alignment;
    return lir_value_new(ctx->module, &new->inst, lir_type_i64(), 0);
}

struct LirValue *lir_emit_param(struct LirBuilder *ctx, struct LirType type, size_t index)
{
    struct LirSignature *signature = ctx->function->signature;
    if (index >= list_count_nodes(&signature->params))
        report_fatal_error("LIR 'param' requires an index of a signature parameter");

    struct LirParamInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_PARAM);
    new->index = index;
    return lir_value_new(ctx->module, &new->inst, type, 0);
}

struct LirInst *lir_emit_va_start(struct LirBuilder *ctx, struct LirValue *addr)
{
    if (!lir_type_equal(addr->type, lir_type_i64()))
        report_fatal_error("LIR 'va_start' requires an i64 address");

    struct LirVAInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_VA_START);
    new->addr = addr;
    return &new->inst;
}

struct LirValue *lir_emit_phi(struct LirBuilder *ctx, struct LirType type)
{
    struct LirPhiInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_PHI);
    new->type = type;
    INIT_LIST_HEAD(&new->incomings);
    return lir_value_new(ctx->module, &new->inst, type, 0);
}

void lir_phi_add_incoming(struct LirBuilder *ctx, struct LirValue *phi, struct LirBlock *block, struct LirValue *value)
{
    struct LirInst *inst = phi->inst;
    if (inst->kind != LIR_INST_PHI || !lir_type_equal(phi->type, value->type))
        report_fatal_error("LIR 'phi' requires incoming values of the phi type");

    struct LirPhiIncoming *new = arena_bump(&ctx->module->arena, sizeof *new);
    new->block = block;
    new->value = value;

    auto derived = container_of(inst, struct LirPhiInst, inst);
    list_add_tail(&new->node, &derived->incomings);
}
