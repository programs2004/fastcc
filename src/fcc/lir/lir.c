#include "lir.h"

#include "linux/overflow.h"

#include <assert.h>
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

struct LirType *lir_type_i8(void)
{
    static struct LirType ty_i8 = {.kind = LIR_TYPE_I8};
    return &ty_i8;
}

struct LirType *lir_type_i16(void)
{
    static struct LirType ty_i16 = {.kind = LIR_TYPE_I16};
    return &ty_i16;
}

struct LirType *lir_type_i32(void)
{
    static struct LirType ty_i32 = {.kind = LIR_TYPE_I32};
    return &ty_i32;
}

struct LirType *lir_type_i64(void)
{
    static struct LirType ty_i64 = {.kind = LIR_TYPE_I64};
    return &ty_i64;
}

struct LirType *lir_type_i128(void)
{
    static struct LirType ty_i128 = {.kind = LIR_TYPE_I128};
    return &ty_i128;
}

struct LirType *lir_type_f16(void)
{
    static struct LirType ty_f16 = {.kind = LIR_TYPE_F16};
    return &ty_f16;
}

struct LirType *lir_type_f32(void)
{
    static struct LirType ty_f32 = {.kind = LIR_TYPE_F32};
    return &ty_f32;
}

struct LirType *lir_type_f64(void)
{
    static struct LirType ty_f64 = {.kind = LIR_TYPE_F64};
    return &ty_f64;
}

struct LirType *lir_type_f128(void)
{
    static struct LirType ty_f128 = {.kind = LIR_TYPE_F128};
    return &ty_f128;
}

u64 lir_type_sizeof(struct LirType *type)
{
    switch (type->kind) {
    case LIR_TYPE_I8:
        return 1;

    case LIR_TYPE_I16:
    case LIR_TYPE_F16:
        return 2;

    case LIR_TYPE_I32:
    case LIR_TYPE_F32:
        return 4;

    case LIR_TYPE_I64:
    case LIR_TYPE_F64:
        return 8;

    case LIR_TYPE_I128:
    case LIR_TYPE_F128:
        return 16;

    case LIR_TYPE_VECTOR: {
        auto derived = container_of(type, struct LirVectorType, type);
        return derived->count * lir_type_sizeof(derived->elem);
    }

    default:
        unreachable();
    }
}

u64 lir_type_alignof(struct LirType *type)
{
    switch (type->kind) {
    case LIR_TYPE_I8:
        return 1;

    case LIR_TYPE_I16:
    case LIR_TYPE_F16:
        return 2;

    case LIR_TYPE_I32:
    case LIR_TYPE_F32:
        return 4;

    case LIR_TYPE_I64:
    case LIR_TYPE_F64:
        return 8;

    case LIR_TYPE_I128:
    case LIR_TYPE_F128:
        return 16;

    case LIR_TYPE_VECTOR:
        return lir_type_sizeof(type);

    default:
        unreachable();
    }
}

bool lir_type_equal(struct LirType *a, struct LirType *b)
{
    if (a->kind != b->kind)
        return false;

    if (a->kind == LIR_TYPE_VECTOR) {
        auto t1 = container_of(a, struct LirVectorType, type);
        auto t2 = container_of(b, struct LirVectorType, type);
        return t1->count == t2->count && lir_type_equal(t1->elem, t2->elem);
    }

    return true;
}

static bool lir_type_is_vector(struct LirType *type)
{
    return type->kind == LIR_TYPE_VECTOR;
}

struct LirType *lir_type_lane(struct LirType *type)
{
    if (!lir_type_is_vector(type))
        return type;

    return container_of(type, struct LirVectorType, type)->elem;
}

struct LirVectorType *lir_type_vector(struct LirModule *ctx, struct LirType *elem, u32 count)
{
    struct LirVectorType *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = LIR_TYPE_VECTOR;
    new->elem = elem;
    new->count = count;
    return new;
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

static void signature_add_return(struct LirModule *ctx, struct LirSignature *signature, struct LirType *type,
                                 enum LirAbiKind kind)
{
    struct LirSignatureReturn *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = kind;
    new->type = type;
    list_add_tail(&new->node, &signature->returns);
}

void lir_signature_add_return(struct LirModule *ctx, struct LirSignature *signature, struct LirType *type)
{
    signature_add_return(ctx, signature, type, LIR_ABI_NONE);
}

void lir_signature_add_return_sext(struct LirModule *ctx, struct LirSignature *signature, struct LirType *type)
{
    signature_add_return(ctx, signature, type, LIR_ABI_SEXT);
}

void lir_signature_add_return_uext(struct LirModule *ctx, struct LirSignature *signature, struct LirType *type)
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
                                                  struct LirType *type)
{
    struct LirSignatureParam *new = signature_add_param(ctx, signature, LIR_ABI_NONE);
    new->type = type;
    return new;
}

struct LirSignatureParam *lir_signature_add_param_sext(struct LirModule *ctx, struct LirSignature *signature,
                                                       struct LirType *type)
{
    struct LirSignatureParam *new = signature_add_param(ctx, signature, LIR_ABI_SEXT);
    new->type = type;
    return new;
}

struct LirSignatureParam *lir_signature_add_param_uext(struct LirModule *ctx, struct LirSignature *signature,
                                                       struct LirType *type)
{
    struct LirSignatureParam *new = signature_add_param(ctx, signature, LIR_ABI_UEXT);
    new->type = type;
    return new;
}

struct LirSignatureParam *lir_signature_add_param_sret(struct LirModule *ctx, struct LirSignature *signature)
{
    struct LirSignatureParam *new = signature_add_param(ctx, signature, LIR_ABI_SRET);
    new->type = nullptr;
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

struct LirValue *lir_value_new(struct LirModule *module, struct LirInst *inst, struct LirType *type, size_t index)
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
    lir_builder_switch(ctx, block);
    list_add_tail(&block->node, &ctx->function->blocks);
}

void lir_builder_insert(struct LirBuilder *ctx, struct LirBlock *block)
{
    auto current = container_of(ctx->insert, struct LirBlock, insts);
    list_add(&block->node, &current->node);
    lir_builder_switch(ctx, block);
}

void lir_builder_switch(struct LirBuilder *ctx, struct LirBlock *block)
{
    ctx->insert = &block->insts;
}

static void lir_inst_init(struct LirBuilder *ctx, struct LirInst *new, enum LirInstKind kind)
{
    new->kind = kind;
    list_add_tail(&new->node, ctx->insert);
}

struct LirInst *lir_emit_trap(struct LirBuilder *ctx)
{
    struct LirInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, new, LIR_INST_TRAP);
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
    return &new->inst;
}

struct LirInst *lir_emit_brif(struct LirBuilder *ctx, struct LirValue *cond, struct LirBlock *then_block,
                              struct LirBlock *else_block)
{
    struct LirBrIfInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_BRIF);
    new->cond = cond;
    new->then_block = then_block;
    new->else_block = else_block;
    return &new->inst;
}

struct LirInst *lir_emit_br_table(struct LirBuilder *ctx, struct LirValue *index, struct LirBlock *else_block,
                                  struct LirBlock *blocks[], size_t count)
{
    assert(count <= UINT32_MAX);

    struct LirBrTableInst *new = arena_bump(&ctx->module->arena, struct_size(new, blocks, count));
    lir_inst_init(ctx, &new->inst, LIR_INST_BR_TABLE);
    new->count = count;
    new->index = index;
    new->else_block = else_block;
    memcpy(new->blocks, blocks, count * sizeof(struct LirBlock *));
    return &new->inst;
}

struct LirInst *lir_emit_return(struct LirBuilder *ctx, struct LirValue *values[])
{
    size_t count = list_count_nodes(&ctx->function->signature->returns);
    struct LirReturnInst *new = arena_bump(&ctx->module->arena, struct_size(new, values, count));
    lir_inst_init(ctx, &new->inst, LIR_INST_RETURN);
    memcpy(new->values, values, count * sizeof(struct LirValue *));
    return &new->inst;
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
    size_t num_args = list_count_nodes(&signature->params);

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
    size_t num_args = list_count_nodes(&signature->params);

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
                                 struct LirType *type)
{
    struct LirCastInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, kind);
    new->type = type;
    new->value = value;
    return lir_value_new(ctx->module, &new->inst, type, 0);
}

struct LirValue *lir_emit_splat(struct LirBuilder *ctx, struct LirValue *value, struct LirType *type)
{
    return lir_cast(ctx, LIR_INST_SPLAT, value, type);
}

struct LirValue *lir_emit_bitcast(struct LirBuilder *ctx, struct LirValue *value, struct LirType *type)
{
    if (lir_type_equal(value->type, type))
        return value;

    return lir_cast(ctx, LIR_INST_BITCAST, value, type);
}

struct LirValue *lir_emit_scalar_to_vector(struct LirBuilder *ctx, struct LirValue *value, struct LirType *type)
{
    return lir_cast(ctx, LIR_INST_SCALAR_TO_VECTOR, value, type);
}

struct LirValue *lir_emit_ireduce(struct LirBuilder *ctx, struct LirValue *value, struct LirType *type)
{
    if (lir_type_equal(value->type, type))
        return value;

    return lir_cast(ctx, LIR_INST_IREDUCE, value, type);
}

struct LirValue *lir_emit_uextend(struct LirBuilder *ctx, struct LirValue *value, struct LirType *type)
{
    if (lir_type_equal(value->type, type))
        return value;

    return lir_cast(ctx, LIR_INST_UEXTEND, value, type);
}

struct LirValue *lir_emit_sextend(struct LirBuilder *ctx, struct LirValue *value, struct LirType *type)
{
    if (lir_type_equal(value->type, type))
        return value;

    return lir_cast(ctx, LIR_INST_SEXTEND, value, type);
}

struct LirValue *lir_emit_fpromote(struct LirBuilder *ctx, struct LirValue *value, struct LirType *type)
{
    return lir_cast(ctx, LIR_INST_FPROMOTE, value, type);
}

struct LirValue *lir_emit_fdemote(struct LirBuilder *ctx, struct LirValue *value, struct LirType *type)
{
    return lir_cast(ctx, LIR_INST_FDEMOTE, value, type);
}

struct LirValue *lir_emit_fcvt_to_uint(struct LirBuilder *ctx, struct LirValue *value, struct LirType *type)
{
    return lir_cast(ctx, LIR_INST_FCVT_TO_UINT, value, type);
}

struct LirValue *lir_emit_fcvt_to_sint(struct LirBuilder *ctx, struct LirValue *value, struct LirType *type)
{
    return lir_cast(ctx, LIR_INST_FCVT_TO_SINT, value, type);
}

struct LirValue *lir_emit_fcvt_to_uint_sat(struct LirBuilder *ctx, struct LirValue *value, struct LirType *type)
{
    return lir_cast(ctx, LIR_INST_FCVT_TO_UINT_SAT, value, type);
}

struct LirValue *lir_emit_fcvt_to_sint_sat(struct LirBuilder *ctx, struct LirValue *value, struct LirType *type)
{
    return lir_cast(ctx, LIR_INST_FCVT_TO_SINT_SAT, value, type);
}

struct LirValue *lir_emit_fcvt_from_uint(struct LirBuilder *ctx, struct LirValue *value, struct LirType *type)
{
    return lir_cast(ctx, LIR_INST_FCVT_FROM_UINT, value, type);
}

struct LirValue *lir_emit_fcvt_from_sint(struct LirBuilder *ctx, struct LirValue *value, struct LirType *type)
{
    return lir_cast(ctx, LIR_INST_FCVT_FROM_SINT, value, type);
}

struct LirValue *lir_emit_insertlane(struct LirBuilder *ctx, struct LirValue *vec, struct LirValue *value, u32 index)
{
    struct LirInsertLaneInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_INSERTLANE);
    new->vec = vec;
    new->index = index;
    new->value = value;
    return lir_value_new(ctx->module, &new->inst, vec->type, 0);
}

struct LirValue *lir_emit_extractlane(struct LirBuilder *ctx, struct LirValue *vec, u32 index)
{
    auto type = container_of(vec->type, struct LirVectorType, type);
    struct LirExtractLaneInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_EXTRACTLANE);
    new->vec = vec;
    new->index = index;
    return lir_value_new(ctx->module, &new->inst, type->elem, 0);
}

static struct LirValue *lir_binary(struct LirBuilder *ctx, enum LirInstKind kind, struct LirType *type,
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
    return lir_binary(ctx, LIR_INST_SMIN, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_umin(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_UMIN, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_smax(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_SMAX, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_umax(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_UMAX, lhs->type, lhs, rhs);
}

static struct LirType *lir_compare_type(struct LirBuilder *ctx, struct LirType *type)
{
    if (type->kind != LIR_TYPE_VECTOR)
        return lir_type_i8();

    auto vector = container_of(type, struct LirVectorType, type);
    switch (vector->elem->kind) {
    case LIR_TYPE_F16:
        return &lir_type_vector(ctx->module, lir_type_i16(), vector->count)->type;
    case LIR_TYPE_F32:
        return &lir_type_vector(ctx->module, lir_type_i32(), vector->count)->type;
    case LIR_TYPE_F64:
        return &lir_type_vector(ctx->module, lir_type_i64(), vector->count)->type;
    default:
        return type;
    }
}

struct LirValue *lir_emit_icmp_eq(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_ICMP_EQ, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_icmp_ne(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_ICMP_NE, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_icmp_slt(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_ICMP_SLT, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_icmp_sge(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_ICMP_SGE, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_icmp_sgt(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_ICMP_SGT, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_icmp_sle(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_ICMP_SLE, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_icmp_ult(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_ICMP_ULT, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_icmp_uge(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_ICMP_UGE, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_icmp_ugt(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_ICMP_UGT, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_icmp_ule(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_ICMP_ULE, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_iadd(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_IADD, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_isub(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_ISUB, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_imul(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_IMUL, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_umulhi(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_UMULHI, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_smulhi(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_SMULHI, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_udiv(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_UDIV, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_sdiv(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_SDIV, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_urem(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_UREM, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_srem(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_SREM, lhs->type, lhs, rhs);
}

static struct LirInst *lir_emit_overflow(struct LirBuilder *ctx, enum LirInstKind kind, struct LirValue *lhs,
                                         struct LirValue *rhs, struct LirValue *results[static 2])
{
    struct LirBinaryInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, kind);
    new->lhs = lhs;
    new->rhs = rhs;
    results[0] = lir_value_new(ctx->module, &new->inst, lhs->type, 0);
    results[1] = lir_value_new(ctx->module, &new->inst, lir_type_i8(), 1);
    return &new->inst;
}

struct LirInst *lir_emit_uadd_overflow(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs,
                                       struct LirValue *results[static 2])
{
    return lir_emit_overflow(ctx, LIR_INST_UADD_OVERFLOW, lhs, rhs, results);
}

struct LirInst *lir_emit_sadd_overflow(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs,
                                       struct LirValue *results[static 2])
{
    return lir_emit_overflow(ctx, LIR_INST_SADD_OVERFLOW, lhs, rhs, results);
}

struct LirInst *lir_emit_usub_overflow(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs,
                                       struct LirValue *results[static 2])
{
    return lir_emit_overflow(ctx, LIR_INST_USUB_OVERFLOW, lhs, rhs, results);
}

struct LirInst *lir_emit_ssub_overflow(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs,
                                       struct LirValue *results[static 2])
{
    return lir_emit_overflow(ctx, LIR_INST_SSUB_OVERFLOW, lhs, rhs, results);
}

struct LirInst *lir_emit_umul_overflow(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs,
                                       struct LirValue *results[static 2])
{
    return lir_emit_overflow(ctx, LIR_INST_UMUL_OVERFLOW, lhs, rhs, results);
}

struct LirInst *lir_emit_smul_overflow(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs,
                                       struct LirValue *results[static 2])
{
    return lir_emit_overflow(ctx, LIR_INST_SMUL_OVERFLOW, lhs, rhs, results);
}

struct LirValue *lir_emit_band(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_BAND, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_bor(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_BOR, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_bxor(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_BXOR, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_rotl(struct LirBuilder *ctx, struct LirValue *value, struct LirValue *amount)
{
    return lir_binary(ctx, LIR_INST_ROTL, value->type, value, amount);
}

struct LirValue *lir_emit_rotr(struct LirBuilder *ctx, struct LirValue *value, struct LirValue *amount)
{
    return lir_binary(ctx, LIR_INST_ROTR, value->type, value, amount);
}

struct LirValue *lir_emit_ishl(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_ISHL, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_ushr(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_USHR, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_sshr(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_SSHR, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_fcmp_ord(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_FCMP_ORD, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_uno(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_FCMP_UNO, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_eq(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_FCMP_EQ, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_ne(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_FCMP_NE, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_one(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_FCMP_ONE, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_ueq(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_FCMP_UEQ, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_lt(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_FCMP_LT, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_le(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_FCMP_LE, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_gt(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_FCMP_GT, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_ge(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_FCMP_GE, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_ult(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_FCMP_ULT, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_ule(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_FCMP_ULE, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_ugt(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_FCMP_UGT, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fcmp_uge(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_FCMP_UGE, lir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct LirValue *lir_emit_fadd(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_FADD, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_fsub(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_FSUB, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_fmul(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_FMUL, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_fdiv(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_FDIV, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_fcopysign(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_FCOPYSIGN, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_fmin(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_FMIN, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_fmax(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    return lir_binary(ctx, LIR_INST_FMAX, lhs->type, lhs, rhs);
}

struct LirValue *lir_emit_iconcat(struct LirBuilder *ctx, struct LirValue *lo, struct LirValue *hi)
{
    struct LirType *type;
    if (lo->type == lir_type_i8()) {
        type = lir_type_i16();
    } else if (lo->type == lir_type_i16()) {
        type = lir_type_i32();
    } else if (lo->type == lir_type_i32()) {
        type = lir_type_i64();
    } else {
        type = lir_type_i128();
    }

    return lir_binary(ctx, LIR_INST_ICONCAT, type, lo, hi);
}

struct LirValue *lir_emit_load(struct LirBuilder *ctx, struct LirType *type, struct LirValue *addr, u64 alignment)
{
    struct LirLoadInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_LOAD);
    new->addr = addr;
    new->type = type;
    new->alignment = alignment;
    return lir_value_new(ctx->module, &new->inst, type, 0);
}

struct LirValue *lir_emit_atomic_load(struct LirBuilder *ctx, struct LirType *type, struct LirValue *addr,
                                      u64 alignment)
{
    struct LirLoadInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_ATOMIC_LOAD);
    new->addr = addr;
    new->type = type;
    new->alignment = alignment;
    return lir_value_new(ctx->module, &new->inst, type, 0);
}

struct LirInst *lir_emit_store(struct LirBuilder *ctx, struct LirValue *dst, struct LirValue *src, u64 alignment)
{
    struct LirStoreInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_STORE);
    new->dst = dst;
    new->src = src;
    new->alignment = alignment;
    return &new->inst;
}

struct LirInst *lir_emit_atomic_store(struct LirBuilder *ctx, struct LirValue *dst, struct LirValue *src, u64 alignment)
{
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

static struct LirValue *lir_single_iconst(struct LirBuilder *ctx, struct LirType *type, struct mpi value)
{
    struct LirIConstInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_ICONST);
    new->type = type;
    new->value = value;
    return lir_value_new(ctx->module, &new->inst, type, 0);
}

struct LirValue *lir_emit_iconst(struct LirBuilder *ctx, struct LirType *type, struct mpi value)
{
    if (type == lir_type_i128()) {
        struct LirValue *lo = lir_single_iconst(ctx, lir_type_i64(), u64_to_mpi(value.lo));
        if (value.hi == 0)
            return lir_emit_uextend(ctx, lo, type);

        struct LirValue *hi = lir_single_iconst(ctx, lir_type_i64(), u64_to_mpi(value.hi));
        return lir_emit_iconcat(ctx, lo, hi);
    }

    return lir_single_iconst(ctx, type, value);
}

struct LirValue *lir_emit_fconst(struct LirBuilder *ctx, struct LirType *type, struct mpf value)
{
    struct LirFConstInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_FCONST);
    new->type = type;
    new->value = value;
    return lir_value_new(ctx->module, &new->inst, type, 0);
}

struct LirValue *lir_emit_vconst(struct LirBuilder *ctx, struct LirType *type, const unsigned char bytes[])
{
    u64 size = lir_type_sizeof(type);
    struct LirVConstInst *new = arena_bump(&ctx->module->arena, struct_size(new, bytes, size));
    lir_inst_init(ctx, &new->inst, LIR_INST_VCONST);
    new->type = type;
    memcpy(new->bytes, bytes, size);
    return lir_value_new(ctx->module, &new->inst, type, 0);
}

struct LirValue *lir_emit_shuffle(struct LirBuilder *ctx, struct LirValue *a, struct LirValue *b, const u8 mask[16])
{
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
    return lir_unary(ctx, LIR_INST_INEG, value);
}

struct LirValue *lir_emit_iabs(struct LirBuilder *ctx, struct LirValue *value)
{
    return lir_unary(ctx, LIR_INST_IABS, value);
}

struct LirValue *lir_emit_bnot(struct LirBuilder *ctx, struct LirValue *value)
{
    return lir_unary(ctx, LIR_INST_BNOT, value);
}

struct LirValue *lir_emit_bitrev(struct LirBuilder *ctx, struct LirValue *value)
{
    return lir_unary(ctx, LIR_INST_BITREV, value);
}

struct LirValue *lir_emit_clz(struct LirBuilder *ctx, struct LirValue *value)
{
    return lir_unary(ctx, LIR_INST_CLZ, value);
}

struct LirValue *lir_emit_ctz(struct LirBuilder *ctx, struct LirValue *value)
{
    return lir_unary(ctx, LIR_INST_CTZ, value);
}

struct LirValue *lir_emit_bswap(struct LirBuilder *ctx, struct LirValue *value)
{
    return lir_unary(ctx, LIR_INST_BSWAP, value);
}

struct LirValue *lir_emit_popcnt(struct LirBuilder *ctx, struct LirValue *value)
{
    return lir_unary(ctx, LIR_INST_POPCNT, value);
}

struct LirValue *lir_emit_sqrt(struct LirBuilder *ctx, struct LirValue *value)
{
    return lir_unary(ctx, LIR_INST_SQRT, value);
}

struct LirValue *lir_emit_fneg(struct LirBuilder *ctx, struct LirValue *value)
{
    return lir_unary(ctx, LIR_INST_FNEG, value);
}

struct LirValue *lir_emit_fabs(struct LirBuilder *ctx, struct LirValue *value)
{
    return lir_unary(ctx, LIR_INST_FABS, value);
}

struct LirValue *lir_emit_ceil(struct LirBuilder *ctx, struct LirValue *value)
{
    return lir_unary(ctx, LIR_INST_CEIL, value);
}

struct LirValue *lir_emit_floor(struct LirBuilder *ctx, struct LirValue *value)
{
    return lir_unary(ctx, LIR_INST_FLOOR, value);
}

struct LirValue *lir_emit_trunc(struct LirBuilder *ctx, struct LirValue *value)
{
    return lir_unary(ctx, LIR_INST_TRUNC, value);
}

struct LirValue *lir_emit_nearest(struct LirBuilder *ctx, struct LirValue *value)
{
    return lir_unary(ctx, LIR_INST_NEAREST, value);
}

static struct LirValue *lir_widen(struct LirBuilder *ctx, enum LirInstKind kind, struct LirValue *value)
{
    auto derived = container_of(value->type, struct LirVectorType, type);

    struct LirType *type;
    if (derived->elem == lir_type_i8()) {
        type = lir_type_i16();
    } else if (derived->elem == lir_type_i16()) {
        type = lir_type_i32();
    } else {
        type = lir_type_i64();
    }

    struct LirUnaryInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, kind);
    new->value = value;

    if (derived->count > 2) {
        struct LirVectorType *result = lir_type_vector(ctx->module, type, derived->count / 2);
        type = &result->type;
    }

    return lir_value_new(ctx->module, &new->inst, type, 0);
}

struct LirValue *lir_emit_swiden_low(struct LirBuilder *ctx, struct LirValue *value)
{
    return lir_widen(ctx, LIR_INST_SWIDEN_LOW, value);
}

struct LirValue *lir_emit_uwiden_low(struct LirBuilder *ctx, struct LirValue *value)
{
    return lir_widen(ctx, LIR_INST_UWIDEN_LOW, value);
}

struct LirValue *lir_emit_fma(struct LirBuilder *ctx, struct LirValue *a, struct LirValue *b, struct LirValue *c)
{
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
    return lir_atomic_rmw(ctx, LIR_INST_ATOMIC_RMW_ADD, addr, value, alignment);
}

struct LirValue *lir_emit_atomic_rmw_sub(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                         u64 alignment)
{
    return lir_atomic_rmw(ctx, LIR_INST_ATOMIC_RMW_SUB, addr, value, alignment);
}

struct LirValue *lir_emit_atomic_rmw_and(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                         u64 alignment)
{
    return lir_atomic_rmw(ctx, LIR_INST_ATOMIC_RMW_AND, addr, value, alignment);
}

struct LirValue *lir_emit_atomic_rmw_nand(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                          u64 alignment)
{
    return lir_atomic_rmw(ctx, LIR_INST_ATOMIC_RMW_NAND, addr, value, alignment);
}

struct LirValue *lir_emit_atomic_rmw_or(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                        u64 alignment)
{
    return lir_atomic_rmw(ctx, LIR_INST_ATOMIC_RMW_OR, addr, value, alignment);
}

struct LirValue *lir_emit_atomic_rmw_xor(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                         u64 alignment)
{
    return lir_atomic_rmw(ctx, LIR_INST_ATOMIC_RMW_XOR, addr, value, alignment);
}

struct LirValue *lir_emit_atomic_rmw_xchg(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                          u64 alignment)
{
    return lir_atomic_rmw(ctx, LIR_INST_ATOMIC_RMW_XCHG, addr, value, alignment);
}

struct LirValue *lir_emit_atomic_rmw_umin(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                          u64 alignment)
{
    return lir_atomic_rmw(ctx, LIR_INST_ATOMIC_RMW_UMIN, addr, value, alignment);
}

struct LirValue *lir_emit_atomic_rmw_umax(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                          u64 alignment)
{
    return lir_atomic_rmw(ctx, LIR_INST_ATOMIC_RMW_UMAX, addr, value, alignment);
}

struct LirValue *lir_emit_atomic_rmw_smin(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                          u64 alignment)
{
    return lir_atomic_rmw(ctx, LIR_INST_ATOMIC_RMW_SMIN, addr, value, alignment);
}

struct LirValue *lir_emit_atomic_rmw_smax(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                          u64 alignment)
{
    return lir_atomic_rmw(ctx, LIR_INST_ATOMIC_RMW_SMAX, addr, value, alignment);
}

struct LirValue *lir_emit_atomic_cas(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *expected,
                                     struct LirValue *desired, u64 alignment)
{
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
    struct LirAllocaDynamicInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_ALLOCA_DYNAMIC);
    new->size = size;
    new->alignment = alignment;
    return lir_value_new(ctx->module, &new->inst, lir_type_i64(), 0);
}

struct LirValue *lir_emit_param(struct LirBuilder *ctx, struct LirType *type, size_t index)
{
    struct LirParamInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_PARAM);
    new->index = index;
    return lir_value_new(ctx->module, &new->inst, type, 0);
}

struct LirInst *lir_emit_va_start(struct LirBuilder *ctx, struct LirValue *addr)
{
    struct LirVAInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    lir_inst_init(ctx, &new->inst, LIR_INST_VA_START);
    new->addr = addr;
    return &new->inst;
}

struct LirValue *lir_emit_phi(struct LirBuilder *ctx, struct LirType *type)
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
    assert(inst->kind == LIR_INST_PHI);
    auto derived = container_of(inst, struct LirPhiInst, inst);

    struct LirPhiIncoming *new = arena_bump(&ctx->module->arena, sizeof *new);
    new->block = block;
    new->value = value;
    list_add_tail(&new->node, &derived->incomings);
}
