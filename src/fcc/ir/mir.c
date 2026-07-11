#include "mir.h"
#include "target.h"

#include "align.h"
#include "minmax.h"
#include "overflow.h"

#include <assert.h>
#include <string.h>

void mir_module_init(struct MirModule *ctx, struct target *target)
{
    ctx->target = target;
    arena_init(&ctx->arena);
    INIT_LIST_HEAD(&ctx->globals);
    INIT_LIST_HEAD(&ctx->functions);
}

void mir_module_dispose(struct MirModule *ctx)
{
    arena_dispose(&ctx->arena);
}

struct MirType *mir_type_i1(void)
{
    static struct MirType ty_i1 = {IR_TYPE_I1};
    return &ty_i1;
}

struct MirType *mir_type_i8(void)
{
    static struct MirType ty_i8 = {IR_TYPE_I8};
    return &ty_i8;
}

struct MirType *mir_type_i16(void)
{
    static struct MirType ty_i16 = {IR_TYPE_I16};
    return &ty_i16;
}

struct MirType *mir_type_i32(void)
{
    static struct MirType ty_i32 = {IR_TYPE_I32};
    return &ty_i32;
}

struct MirType *mir_type_i64(void)
{
    static struct MirType ty_i64 = {IR_TYPE_I64};
    return &ty_i64;
}

struct MirType *mir_type_i128(void)
{
    static struct MirType ty_i128 = {IR_TYPE_I128};
    return &ty_i128;
}

struct MirType *mir_type_f32(void)
{
    static struct MirType ty_f32 = {IR_TYPE_F32};
    return &ty_f32;
}

struct MirType *mir_type_f64(void)
{
    static struct MirType ty_f64 = {IR_TYPE_F64};
    return &ty_f64;
}

struct MirType *mir_type_f80(void)
{
    static struct MirType ty_f80 = {IR_TYPE_F80};
    return &ty_f80;
}

struct MirType *mir_type_f128(void)
{
    static struct MirType ty_f128 = {IR_TYPE_F128};
    return &ty_f128;
}

struct MirType *mir_type_ptr(void)
{
    static struct MirType ty_ptr = {IR_TYPE_PTR};
    return &ty_ptr;
}

size_t mir_type_sizeof(struct MirModule *ctx, struct MirType *type)
{
    switch (type->kind) {
    case IR_TYPE_I1:
    case IR_TYPE_I8:
        return 1;

    case IR_TYPE_I16:
        return 2;

    case IR_TYPE_F32:
    case IR_TYPE_I32:
        return 4;

    case IR_TYPE_F64:
    case IR_TYPE_I64:
    case IR_TYPE_PTR:
        return 8;

    case IR_TYPE_F80:
    case IR_TYPE_F128:
    case IR_TYPE_I128:
        return 16;

    case IR_TYPE_ARRAY: {
        auto array_ty = container_of(type, struct MirArrayType, type);
        return array_ty->num_elems * mir_type_sizeof(ctx, array_ty->elem);
    }

    case IR_TYPE_STRUCT: {
        auto struct_ty = container_of(type, struct MirStructType, type);

        size_t size = 0;
        for (size_t i = 0; i < struct_ty->num_fields; i++) {
            struct MirType *field = struct_ty->fields[i];
            size += mir_type_sizeof(ctx, field);

            size_t align = mir_type_alignof(ctx, field);
            size = ALIGN(size, align);
        }

        size_t align = mir_type_alignof(ctx, type);
        return ALIGN(size, align);
    }

    default:
        unreachable();
    }
}

size_t mir_type_alignof(struct MirModule *ctx, struct MirType *type)
{
    switch (type->kind) {
    case IR_TYPE_I1:
    case IR_TYPE_I8:
        return 1;

    case IR_TYPE_I16:
        return 2;

    case IR_TYPE_F32:
    case IR_TYPE_I32:
        return 4;

    case IR_TYPE_F64:
    case IR_TYPE_I64:
    case IR_TYPE_PTR:
        return 8;

    case IR_TYPE_F80:
    case IR_TYPE_F128:
    case IR_TYPE_I128:
        return 16;

    case IR_TYPE_ARRAY: {
        auto array_ty = container_of(type, struct MirArrayType, type);
        return mir_type_alignof(ctx, array_ty->elem);
    }

    case IR_TYPE_STRUCT: {
        auto struct_ty = container_of(type, struct MirStructType, type);
        size_t align = 1;
        for (size_t i = 0; i < struct_ty->num_fields; i++) {
            size_t field = mir_type_alignof(ctx, struct_ty->fields[i]);
            align = max(align, field);
        }
        return align;
    }

    default:
        unreachable();
    }
}

struct MirArrayType *mir_type_array(struct MirModule *ctx, size_t num_elem, struct MirType *elem)
{
    struct MirArrayType *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = IR_TYPE_ARRAY;
    new->elem = elem;
    new->num_elems = num_elem;
    return new;
}

struct MirStructType *mir_type_struct(struct MirModule *ctx, const char *name, size_t num_fields,
                                      struct MirType *fields[])
{
    struct MirStructType *new = arena_bump(&ctx->arena, struct_size(new, fields, num_fields));
    new->kind = IR_TYPE_STRUCT;
    new->name = arena_strdup(&ctx->arena, name);
    new->num_fields = num_fields;
    memcpy(new->fields, fields, num_fields * sizeof(*new->fields));
    return new;
}

struct MirSignature *mir_signature_new(struct MirModule *ctx, bool noreturn, bool variadic)
{
    struct MirSignature *new = arena_bump(&ctx->arena, sizeof *new);
    new->noreturn = noreturn;
    new->variadic = variadic;
    new->return_ty = nullptr;
    new->num_params = 0;
    new->return_ext = IR_EXT_NONE;
    INIT_LIST_HEAD(&new->params);
    return new;
}

void mir_signature_set_return(struct MirSignature *signature, struct MirType *type, enum MirExtendKind extend)
{
    signature->return_ty = type;
    signature->return_ext = extend;
}

void mir_signature_add_param(struct MirModule *ctx, struct MirSignature *signature, struct MirType *type,
                             enum MirParamKind param, enum MirExtendKind extend, bool noundef, bool variadic)
{
    struct MirSignatureParam *new = arena_bump(&ctx->arena, sizeof *new);
    new->type = type;
    new->param = param;
    new->extend = extend;
    new->noundef = noundef;
    new->variadic = variadic;

    signature->num_params++;
    list_add_tail(&new->node, &signature->params);
}

struct MirGlobal *mir_module_global(struct MirModule *ctx, const char *name, struct MirType *type,
                                    struct MirValue *init, enum MirLinkageKind linkage, bool is_const, bool mangling)
{
    struct MirGlobal *new = arena_bump(&ctx->arena, sizeof *new);
    new->name = arena_strdup(&ctx->arena, name);
    new->type = type;
    new->init = init;
    new->linkage = linkage;
    new->is_const = is_const;
    new->mangling = mangling;
    list_add_tail(&new->node, &ctx->globals);
    return new;
}

struct MirFunction *mir_module_function(struct MirModule *ctx, struct MirSignature *signature, const char *name,
                                        enum MirLinkageKind linkage, bool mangling)
{
    struct MirFunction *new = arena_bump(&ctx->arena, sizeof *new);
    new->name = arena_strdup(&ctx->arena, name);
    new->linkage = linkage;
    new->mangling = mangling;
    new->signature = signature;
    INIT_LIST_HEAD(&new->blocks);
    list_add_tail(&new->node, &ctx->functions);
    return new;
}

static inline void mir_value_init(struct MirValue *new, enum MirValueKind kind, struct MirType *type)
{
    new->kind = kind;
    new->type = type;
    new->num_uses = 0;
}

struct MirValue *mir_value_zero(struct MirModule *ctx, struct MirType *type)
{
    struct MirValue *new = arena_bump(&ctx->arena, sizeof *new);
    mir_value_init(new, IR_VALUE_ZERO, type);
    return new;
}

struct MirValue *mir_value_fconst(struct MirModule *ctx, struct MirType *type, f64 value)
{
    struct MirFloatValue *new = arena_bump(&ctx->arena, sizeof *new);
    mir_value_init(&new->value, IR_VALUE_FCONST, type);
    new->number = value;
    return &new->value;
}

struct MirValue *mir_value_iconst(struct MirModule *ctx, struct MirType *type, struct mpi value)
{
    struct MirIntegerValue *new = arena_bump(&ctx->arena, sizeof *new);
    mir_value_init(&new->value, IR_VALUE_ICONST, type);
    new->number = value;
    return &new->value;
}

struct MirValue *mir_value_string(struct MirModule *ctx, struct sv value)
{
    struct MirStringValue *new = arena_bump(&ctx->arena, sizeof *new);
    struct MirArrayType *array_ty = mir_type_array(ctx, value.size + 1, mir_type_i8());
    mir_value_init(&new->value, IR_VALUE_STRING, &array_ty->type);
    new->string = sv_strdup(&ctx->arena, value);
    return &new->value;
}

struct MirValue *mir_value_array(struct MirModule *ctx, struct MirArrayType *type, struct MirValue *elems[])
{
    struct MirArrayValue *new = arena_bump(&ctx->arena, struct_size(new, elems, type->num_elems));
    mir_value_init(&new->value, IR_VALUE_ARRAY, &type->type);
    memcpy(new->elems, elems, type->num_elems * sizeof(*new->elems));
    return &new->value;
}

struct MirValue *mir_value_struct(struct MirModule *ctx, struct MirStructType *type, struct MirValue *fields[])
{
    struct MirStructValue *new = arena_bump(&ctx->arena, struct_size(new, fields, type->num_fields));
    mir_value_init(&new->value, IR_VALUE_STRUCT, &type->type);
    memcpy(new->fields, fields, type->num_fields * sizeof(*new->fields));
    return &new->value;
}

struct MirValue *mir_value_global(struct MirModule *ctx, struct MirGlobal *global)
{
    struct MirGlobalValue *new = arena_bump(&ctx->arena, sizeof *new);
    mir_value_init(&new->value, IR_VALUE_GLOBAL, mir_type_ptr());
    new->global = global;
    return &new->value;
}

struct MirValue *mir_value_function(struct MirModule *ctx, struct MirFunction *function)
{
    struct MirFunctionValue *new = arena_bump(&ctx->arena, sizeof *new);
    mir_value_init(&new->value, IR_VALUE_FUNCTION, mir_type_ptr());
    new->function = function;
    return &new->value;
}

static inline void mir_builder_clear(struct MirBuilder *ctx)
{
    ctx->insert = nullptr;
    ctx->current = nullptr;
}

void mir_builder_init(struct MirBuilder *ctx, struct MirModule *module, struct MirFunction *function)
{
    ctx->module = module;
    ctx->function = function;
    mir_builder_clear(ctx);
}

void mir_builder_move(struct MirBuilder *ctx, struct list_head *insert)
{
    ctx->insert = insert;
}

void mir_builder_dispose(struct MirBuilder *ctx)
{
    ctx->module = nullptr;
    ctx->function = nullptr;
    mir_builder_clear(ctx);
}

static struct MirValue *mir_value_new(struct MirModule *module, struct MirInst *inst, struct MirType *type)
{
    struct MirInstValue *new = arena_bump(&module->arena, sizeof *new);
    mir_value_init(&new->value, IR_VALUE_INST, type);
    new->inst = inst;
    return &new->value;
}

static struct MirParamValue *mir_block_param_new(struct MirModule *module, struct MirBlock *block, struct MirType *type)
{
    struct MirParamValue *new = arena_bump(&module->arena, sizeof *new);
    mir_value_init(&new->value, IR_VALUE_BLOCK_PARAM, type);
    block->num_params++;
    list_add_tail(&new->node, &block->params);
    return new;
}

struct MirInst *mir_value_inst(struct MirValue *value)
{
    if (value->kind != IR_VALUE_INST)
        return nullptr;

    return container_of(value, struct MirInstValue, value)->inst;
}

struct MirBlock *mir_block_new(struct MirBuilder *ctx, size_t num_params, struct MirType *params[])
{
    struct MirBlock *new = arena_bump(&ctx->module->arena, sizeof *new);

    new->num_params = 0;
    INIT_LIST_HEAD(&new->insts);
    INIT_LIST_HEAD(&new->preds);
    INIT_LIST_HEAD(&new->params);

    for (size_t i = 0; i < num_params; i++)
        mir_block_param_new(ctx->module, new, params[i]);

    return new;
}

static void mir_block_replace_pred(struct MirBlock *succ, struct MirBlock *from, struct MirBlock *to)
{
    struct MirBlockPred *it;
    list_for_each_entry (it, &succ->preds, node) {
        if (it->block != from)
            continue;

        it->block = to;
        break;
    }
}

static void mir_block_replace_preds(struct MirInst *base, struct MirBlock *from, struct MirBlock *to)
{
    switch (base->kind) {
    case IR_INST_BR: {
        auto inst = container_of(base, struct BrInst, inst);
        mir_block_replace_pred(inst->block, from, to);
        break;
    }

    case IR_INST_BRIF: {
        auto inst = container_of(base, struct BrIfInst, inst);
        mir_block_replace_pred(inst->true_block, from, to);
        mir_block_replace_pred(inst->false_block, from, to);
        break;
    }

    case IR_INST_SWITCH: {
        auto inst = container_of(base, struct SwitchInst, inst);
        mir_block_replace_pred(inst->default_block, from, to);

        struct SwitchCase *it;
        list_for_each_entry (it, &inst->cases, node) {
            mir_block_replace_pred(it->block, from, to);
        }
        break;
    }

    default:
        break;
    }
}

struct MirBlock *mir_block_split(struct MirBuilder *ctx, struct MirInst *inst, size_t num_params,
                                 struct MirType *params[])
{
    struct MirBlock *block = ctx->current;
    struct MirBlock *new = mir_block_new(ctx, num_params, params);
    list_add(&new->node, &block->node);

    auto tail = list_last_entry(&block->insts, struct MirInst, node);
    list_bulk_move_tail(&new->insts, &inst->node, &tail->node);

    mir_builder_switch(ctx, block);
    mir_block_replace_preds(tail, block, new);

    return new;
}

void mir_builder_append(struct MirBuilder *ctx, struct MirBlock *block)
{
    struct MirFunction *fn = ctx->function;
    if (list_empty(&fn->blocks)) {
        struct MirSignatureParam *it;
        list_for_each_entry (it, &fn->signature->params, node) {
            if (it->variadic)
                break;

            struct MirType *type = (it->param == IR_PARAM_NONE) ? it->type : mir_type_ptr();
            mir_block_param_new(ctx->module, block, type);
        }
    }

    mir_builder_switch(ctx, block);
    list_add_tail(&block->node, &fn->blocks);
}

void mir_builder_switch(struct MirBuilder *ctx, struct MirBlock *block)
{
    ctx->current = block;
    mir_builder_move(ctx, &block->insts);
}

void mir_builder_insert(struct MirBuilder *ctx, struct MirBlock *block, struct MirBlock *before)
{
    mir_builder_switch(ctx, block);
    list_add_tail(&block->node, &before->node);
}

static struct MirBlockPred *mir_block_pred_new(struct MirModule *module, struct MirBlock *pred, struct MirValue *args[])
{
    struct MirBlockPred *new = arena_bump(&module->arena, sizeof *new);
    new->args = args;
    new->block = pred;
    return new;
}

static void mir_block_del_pred(struct MirBlock *block, struct MirBlock *pred)
{
    struct MirBlockPred *it, *next;
    list_for_each_entry_safe (it, next, &block->preds, node) {
        if (it->block == pred) {
            list_del(&it->node);
            return;
        }
    }
}

static inline void mir_branch_replace(struct MirInst *base, struct MirBlock *from, struct MirBlock *to)
{
    switch (base->kind) {
    case IR_INST_BR: {
        auto inst = container_of(base, struct BrInst, inst);
        inst->block = to;
        return;
    }

    case IR_INST_BRIF: {
        auto inst = container_of(base, struct BrIfInst, inst);
        if (inst->true_block == from) {
            inst->true_block = to;
            return;
        }

        if (inst->false_block == from) {
            inst->false_block = to;
            return;
        }

        unreachable();
    }

    case IR_INST_SWITCH: {
        auto inst = container_of(base, struct SwitchInst, inst);
        if (inst->default_block == from) {
            inst->default_block = to;
            return;
        }

        struct SwitchCase *it;
        list_for_each_entry (it, &inst->cases, node) {
            if (it->block != from)
                continue;

            it->block = to;
            return;
        }

        unreachable();
    }

    default:
        unreachable();
    }
}

void mir_block_replace(struct MirBlock *from, struct MirBlock *to)
{
    struct MirBlockPred *it;
    list_for_each_entry (it, &from->preds, node) {
        struct MirInst *inst = list_last_entry_or_null(&it->block->insts, struct MirInst, node);
        mir_branch_replace(inst, from, to);
    }

    list_splice_tail_init(&from->preds, &to->preds);
}

static inline void mir_value_unuse(struct MirValue *value)
{
    if (value) {
        assert(value->num_uses > 0);
        value->num_uses--;
    }
}

static inline void mir_value_use(struct MirValue **dest, struct MirValue *src)
{
    if (src) {
        src->num_uses++;
    }
    *dest = src;
}

static inline void mir_values_unuse(size_t num_values, struct MirValue *values[])
{
    for (size_t i = 0; i < num_values; i++)
        mir_value_unuse(values[i]);
}

static inline void mir_values_use(struct MirValue *dest[], size_t num_values, struct MirValue *values[])
{
    for (size_t i = 0; i < num_values; i++)
        mir_value_use(&dest[i], values[i]);
}

static inline void mir_replace_inst_value(struct MirValue **value, struct MirInst *from, struct MirValue *to)
{
    if (*value && mir_value_inst(*value) == from) {
        mir_value_unuse(*value);
        mir_value_use(value, to);
    }
}

static inline void mir_replace_inst_values(size_t num_values, struct MirValue *values[], struct MirInst *from,
                                           struct MirValue *to)
{
    for (size_t i = 0; i < num_values; i++) {
        mir_replace_inst_value(&values[i], from, to);
    }
}

static void mir_replace_value(struct MirInst *base, struct MirInst *from, struct MirValue *to)
{
    switch (base->kind) {
    case IR_INST_LOAD: {
        auto inst = container_of(base, struct LoadInst, inst);
        mir_replace_inst_value(&inst->ptr, from, to);
        break;
    }

    case IR_INST_STORE: {
        auto inst = container_of(base, struct StoreInst, inst);
        mir_replace_inst_value(&inst->ptr, from, to);
        mir_replace_inst_value(&inst->src, from, to);
        break;
    }

    case IR_INST_BR: {
        auto inst = container_of(base, struct BrInst, inst);
        mir_replace_inst_values(inst->block->num_params, inst->args, from, to);
        break;
    }

    case IR_INST_BRIF: {
        auto inst = container_of(base, struct BrIfInst, inst);
        mir_replace_inst_value(&inst->cond, from, to);
        mir_replace_inst_values(inst->true_block->num_params, inst->args, from, to);
        mir_replace_inst_values(inst->false_block->num_params, &inst->args[inst->true_block->num_params], from, to);
        break;
    }

    case IR_INST_SWITCH: {
        auto inst = container_of(base, struct SwitchInst, inst);
        mir_replace_inst_value(&inst->cond, from, to);
        mir_replace_inst_values(inst->default_block->num_params, inst->default_args, from, to);

        struct SwitchCase *it;
        list_for_each_entry (it, &inst->cases, node) {
            mir_replace_inst_values(it->block->num_params, it->args, from, to);
        }
        break;
    }

    case IR_INST_RETURN: {
        auto inst = container_of(base, struct ReturnInst, inst);
        mir_replace_inst_value(&inst->result, from, to);
        break;
    }

    case IR_INST_MEMCPY: {
        auto inst = container_of(base, struct MemCpyInst, inst);
        mir_replace_inst_value(&inst->dest, from, to);
        mir_replace_inst_value(&inst->src, from, to);
        mir_replace_inst_value(&inst->len, from, to);
        break;
    }

    case IR_INST_MEMSET: {
        auto inst = container_of(base, struct MemSetInst, inst);
        mir_replace_inst_value(&inst->dest, from, to);
        mir_replace_inst_value(&inst->value, from, to);
        mir_replace_inst_value(&inst->len, from, to);
        break;
    }

    case IR_INST_VA_START:
    case IR_INST_VA_END: {
        auto inst = container_of(base, struct VAInst, inst);
        mir_replace_inst_value(&inst->ptr, from, to);
        break;
    }

    case IR_INST_VA_COPY: {
        auto inst = container_of(base, struct VACopyInst, inst);
        mir_replace_inst_value(&inst->dest, from, to);
        mir_replace_inst_value(&inst->src, from, to);
        break;
    }

    case IR_INST_VA_ARG: {
        auto inst = container_of(base, struct VAArgInst, inst);
        mir_replace_inst_value(&inst->ptr, from, to);
        break;
    }

    case IR_INST_GEP: {
        auto inst = container_of(base, struct GepInst, inst);
        mir_replace_inst_value(&inst->ptr, from, to);
        mir_replace_inst_value(&inst->index, from, to);
        break;
    }

    case IR_INST_ARRAY_GEP: {
        auto inst = container_of(base, struct ArrayGepInst, inst);
        mir_replace_inst_value(&inst->ptr, from, to);
        mir_replace_inst_value(&inst->index, from, to);
        break;
    }

    case IR_INST_STRUCT_GEP: {
        auto inst = container_of(base, struct StructGepInst, inst);
        mir_replace_inst_value(&inst->ptr, from, to);
        break;
    }

    case IR_INST_PTRMASK: {
        auto inst = container_of(base, struct PtrMaskInst, inst);
        mir_replace_inst_value(&inst->ptr, from, to);
        mir_replace_inst_value(&inst->mask, from, to);
        break;
    }

    case IR_INST_CALL: {
        auto inst = container_of(base, struct CallInst, inst);
        mir_replace_inst_value(&inst->callee, from, to);
        mir_replace_inst_values(inst->signature->num_params, inst->args, from, to);
        break;
    }

    case IR_INST_OBJECT_SIZE: {
        auto inst = container_of(base, struct ObjectSizeInst, inst);
        mir_replace_inst_value(&inst->ptr, from, to);
        break;
    }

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
    case IR_INST_ICMP_ULE: {
        auto inst = container_of(base, struct BinaryInst, inst);
        mir_replace_inst_value(&inst->lhs, from, to);
        mir_replace_inst_value(&inst->rhs, from, to);
        break;
    }

    case IR_INST_FNEG:
    case IR_INST_INEG:
    case IR_INST_BNOT:
    case IR_INST_CTLZ:
    case IR_INST_CTTZ: {
        auto inst = container_of(base, struct UnaryInst, inst);
        mir_replace_inst_value(&inst->value, from, to);
        break;
    }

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
    case IR_INST_INT_TO_PTR: {
        auto inst = container_of(base, struct CastInst, inst);
        mir_replace_inst_value(&inst->value, from, to);
        break;
    }

    case IR_INST_SELECT: {
        auto inst = container_of(base, struct SelectInst, inst);
        mir_replace_inst_value(&inst->cond, from, to);
        mir_replace_inst_value(&inst->true_value, from, to);
        mir_replace_inst_value(&inst->false_value, from, to);
        break;
    }

    case IR_INST_FMULADD: {
        auto inst = container_of(base, struct FMulAddInst, inst);
        mir_replace_inst_value(&inst->lhs, from, to);
        mir_replace_inst_value(&inst->mul, from, to);
        mir_replace_inst_value(&inst->add, from, to);
        break;
    }

    default:
        break;
    }
}

static void mir_builder_replace_value(struct MirBuilder *ctx, struct MirInst *from, struct MirValue *to)
{
    struct MirBlock *block;
    list_for_each_entry (block, &ctx->function->blocks, node) {
        struct MirInst *inst;
        list_for_each_entry (inst, &block->insts, node) {
            mir_replace_value(inst, from, to);
        }
    }
}

static void mir_inst_drop(struct MirBlock *block, struct MirInst *base)
{
    switch (base->kind) {
    case IR_INST_LOAD: {
        auto inst = container_of(base, struct LoadInst, inst);
        mir_value_unuse(inst->ptr);
        break;
    }

    case IR_INST_STORE: {
        auto inst = container_of(base, struct StoreInst, inst);
        mir_value_unuse(inst->ptr);
        mir_value_unuse(inst->src);
        break;
    }

    case IR_INST_BR: {
        auto inst = container_of(base, struct BrInst, inst);
        mir_values_unuse(inst->block->num_params, inst->args);
        mir_block_del_pred(inst->block, block);
        break;
    }

    case IR_INST_BRIF: {
        auto inst = container_of(base, struct BrIfInst, inst);
        mir_value_unuse(inst->cond);
        mir_values_unuse(inst->true_block->num_params, inst->args);
        mir_values_unuse(inst->false_block->num_params, &inst->args[inst->true_block->num_params]);
        mir_block_del_pred(inst->true_block, block);
        mir_block_del_pred(inst->false_block, block);
        break;
    }

    case IR_INST_SWITCH: {
        auto inst = container_of(base, struct SwitchInst, inst);
        mir_value_unuse(inst->cond);
        mir_values_unuse(inst->default_block->num_params, inst->default_args);
        mir_block_del_pred(inst->default_block, block);

        struct SwitchCase *it;
        list_for_each_entry (it, &inst->cases, node) {
            mir_values_unuse(it->block->num_params, it->args);
            mir_block_del_pred(it->block, block);
        }
        break;
    }

    case IR_INST_RETURN: {
        auto inst = container_of(base, struct ReturnInst, inst);
        mir_value_unuse(inst->result);
        break;
    }

    case IR_INST_MEMCPY: {
        auto inst = container_of(base, struct MemCpyInst, inst);
        mir_value_unuse(inst->dest);
        mir_value_unuse(inst->src);
        mir_value_unuse(inst->len);
        break;
    }

    case IR_INST_MEMSET: {
        auto inst = container_of(base, struct MemSetInst, inst);
        mir_value_unuse(inst->dest);
        mir_value_unuse(inst->value);
        mir_value_unuse(inst->len);
        break;
    }

    case IR_INST_VA_START:
    case IR_INST_VA_END: {
        auto inst = container_of(base, struct VAInst, inst);
        mir_value_unuse(inst->ptr);
        break;
    }

    case IR_INST_VA_COPY: {
        auto inst = container_of(base, struct VACopyInst, inst);
        mir_value_unuse(inst->dest);
        mir_value_unuse(inst->src);
        break;
    }

    case IR_INST_VA_ARG: {
        auto inst = container_of(base, struct VAArgInst, inst);
        mir_value_unuse(inst->ptr);
        break;
    }

    case IR_INST_GEP: {
        auto inst = container_of(base, struct GepInst, inst);
        mir_value_unuse(inst->ptr);
        mir_value_unuse(inst->index);
        break;
    }

    case IR_INST_ARRAY_GEP: {
        auto inst = container_of(base, struct ArrayGepInst, inst);
        mir_value_unuse(inst->ptr);
        mir_value_unuse(inst->index);
        break;
    }

    case IR_INST_STRUCT_GEP: {
        auto inst = container_of(base, struct StructGepInst, inst);
        mir_value_unuse(inst->ptr);
        break;
    }

    case IR_INST_PTRMASK: {
        auto inst = container_of(base, struct PtrMaskInst, inst);
        mir_value_unuse(inst->ptr);
        mir_value_unuse(inst->mask);
        break;
    }

    case IR_INST_CALL: {
        auto inst = container_of(base, struct CallInst, inst);
        mir_value_unuse(inst->callee);
        mir_values_unuse(inst->signature->num_params, inst->args);
        break;
    }

    case IR_INST_OBJECT_SIZE: {
        auto inst = container_of(base, struct ObjectSizeInst, inst);
        mir_value_unuse(inst->ptr);
        break;
    }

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
    case IR_INST_ICMP_ULE: {
        auto inst = container_of(base, struct BinaryInst, inst);
        mir_value_unuse(inst->lhs);
        mir_value_unuse(inst->rhs);
        break;
    }

    case IR_INST_FNEG:
    case IR_INST_INEG:
    case IR_INST_BNOT:
    case IR_INST_CTLZ:
    case IR_INST_CTTZ: {
        auto inst = container_of(base, struct UnaryInst, inst);
        mir_value_unuse(inst->value);
        break;
    }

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
    case IR_INST_INT_TO_PTR: {
        auto inst = container_of(base, struct CastInst, inst);
        mir_value_unuse(inst->value);
        break;
    }

    case IR_INST_SELECT: {
        auto inst = container_of(base, struct SelectInst, inst);
        mir_value_unuse(inst->cond);
        mir_value_unuse(inst->true_value);
        mir_value_unuse(inst->false_value);
        break;
    }

    case IR_INST_FMULADD: {
        auto inst = container_of(base, struct FMulAddInst, inst);
        mir_value_unuse(inst->lhs);
        mir_value_unuse(inst->mul);
        mir_value_unuse(inst->add);
        break;
    }

    default:
        break;
    }
}

void mir_block_unlink(struct MirBlock *block, struct MirInst *inst)
{
    if (!list_empty(&inst->node)) {
        mir_inst_drop(block, inst);
        list_del_init(&inst->node);
    }
}

static inline bool block_terminated(struct MirBuilder *ctx)
{
    return !ctx->current;
}

static inline void mir_inst_init(struct MirBuilder *ctx, struct MirInst *new, enum MirInstKind kind)
{
    new->kind = kind;
    list_add_tail(&new->node, ctx->insert);
}

struct MirInst *mir_emit_unreachable(struct MirBuilder *ctx)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, new, IR_INST_UNREACHABLE);
    mir_builder_clear(ctx);
    return new;
}

struct MirInst *mir_emit_br(struct MirBuilder *ctx, struct MirBlock *block, struct MirValue *args[])
{
    if (block_terminated(ctx))
        return nullptr;

    struct BrInst *new = arena_bump(&ctx->module->arena, struct_size(new, args, block->num_params));
    mir_inst_init(ctx, &new->inst, IR_INST_BR);
    new->block = block;
    mir_values_use(new->args, block->num_params, args);

    struct MirBlockPred *pred = mir_block_pred_new(ctx->module, ctx->current, new->args);
    list_add_tail(&pred->node, &block->preds);

    mir_builder_clear(ctx);
    return &new->inst;
}

struct MirInst *mir_emit_brif(struct MirBuilder *ctx, struct MirValue *cond, struct MirBlock *true_block,
                              struct MirBlock *false_block, struct MirValue *true_args[], struct MirValue *false_args[])
{
    if (block_terminated(ctx))
        return nullptr;

    size_t num_args = true_block->num_params + false_block->num_params;
    struct BrIfInst *new = arena_bump(&ctx->module->arena, struct_size(new, args, num_args));
    mir_inst_init(ctx, &new->inst, IR_INST_BRIF);

    new->true_block = true_block;
    new->false_block = false_block;
    mir_value_use(&new->cond, cond);
    mir_values_use(new->args, true_block->num_params, true_args);
    mir_values_use(&new->args[true_block->num_params], false_block->num_params, false_args);

    struct MirBlockPred *true_pred = mir_block_pred_new(ctx->module, ctx->current, new->args);
    if (true_block != ctx->current) {
        list_add(&true_pred->node, &true_block->preds);
    } else {
        list_add_tail(&true_pred->node, &true_block->preds);
    }

    struct MirBlockPred *false_pred = mir_block_pred_new(ctx->module, ctx->current, &new->args[true_block->num_params]);
    if (false_block != ctx->current) {
        list_add(&false_pred->node, &false_block->preds);
    } else {
        list_add_tail(&false_pred->node, &false_block->preds);
    }

    mir_builder_clear(ctx);
    return &new->inst;
}

struct MirInst *mir_emit_switch(struct MirBuilder *ctx, struct MirValue *cond, struct MirBlock *default_block,
                                struct MirValue *default_args[])
{
    if (block_terminated(ctx))
        return nullptr;

    struct SwitchInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, IR_INST_SWITCH);

    INIT_LIST_HEAD(&new->cases);
    new->current = ctx->current;
    new->default_block = default_block;
    new->default_args = arena_bump(&ctx->module->arena, default_block->num_params * sizeof(*new->default_args));

    mir_value_use(&new->cond, cond);
    mir_values_use(new->default_args, default_block->num_params, default_args);

    struct MirBlockPred *pred = mir_block_pred_new(ctx->module, ctx->current, new->default_args);
    list_add_tail(&pred->node, &default_block->preds);

    mir_builder_clear(ctx);
    return &new->inst;
}

void mir_switch_add_case(struct MirBuilder *ctx, struct SwitchInst *inst, struct mpi value, struct MirBlock *block,
                         struct MirValue *args[])
{
    struct SwitchCase *new = arena_bump(&ctx->module->arena, struct_size(new, args, block->num_params));
    list_add_tail(&new->node, &inst->cases);
    new->value = value;
    new->block = block;
    mir_values_use(new->args, block->num_params, args);

    struct MirBlockPred *pred = mir_block_pred_new(ctx->module, inst->current, new->args);
    list_add_tail(&pred->node, &block->preds);
}

struct MirInst *mir_emit_store(struct MirBuilder *ctx, struct MirValue *ptr, struct MirValue *value, u64 offset,
                               u64 align)
{
    if (block_terminated(ctx))
        return nullptr;

    struct StoreInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, IR_INST_STORE);
    new->align = align;
    new->offset = offset;
    mir_value_use(&new->ptr, ptr);
    mir_value_use(&new->src, value);
    return &new->inst;
}

struct MirInst *mir_emit_memcpy(struct MirBuilder *ctx, struct MirValue *dest, struct MirValue *src,
                                struct MirValue *len, u64 align)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MemCpyInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, IR_INST_MEMCPY);
    new->align = align;
    mir_value_use(&new->src, src);
    mir_value_use(&new->dest, dest);
    mir_value_use(&new->len, len);
    return &new->inst;
}

struct MirInst *mir_emit_memset(struct MirBuilder *ctx, struct MirValue *dest, struct MirValue *value,
                                struct MirValue *len, u64 align)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MemSetInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, IR_INST_MEMSET);
    new->align = align;
    mir_value_use(&new->dest, dest);
    mir_value_use(&new->value, value);
    mir_value_use(&new->len, len);
    return &new->inst;
}

struct MirInst *mir_emit_return(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct ReturnInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, IR_INST_RETURN);
    mir_value_use(&new->result, value);
    mir_builder_clear(ctx);
    return &new->inst;
}

struct MirInst *mir_emit_va_start(struct MirBuilder *ctx, struct MirValue *ptr)
{
    if (block_terminated(ctx))
        return nullptr;

    struct VAInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, IR_INST_VA_START);
    mir_value_use(&new->ptr, ptr);
    return &new->inst;
}

struct MirInst *mir_emit_va_end(struct MirBuilder *ctx, struct MirValue *ptr)
{
    if (block_terminated(ctx))
        return nullptr;

    struct VAInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, IR_INST_VA_END);
    mir_value_use(&new->ptr, ptr);
    return &new->inst;
}

struct MirInst *mir_emit_va_copy(struct MirBuilder *ctx, struct MirValue *dest, struct MirValue *src)
{
    if (block_terminated(ctx))
        return nullptr;

    struct VACopyInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, IR_INST_VA_COPY);
    mir_value_use(&new->dest, dest);
    mir_value_use(&new->src, src);
    return &new->inst;
}

struct MirInst *mir_decay_va_copy(struct MirBuilder *ctx, struct VACopyInst *inst)
{
    struct list_head *insert = ctx->insert;
    mir_builder_move(ctx, &inst->node);

    struct target *target = ctx->module->target;
    struct MirValue *len = mir_value_iconst(ctx->module, mir_type_i64(), mpi(target->size_valist));
    struct MirInst *new = mir_emit_memcpy(ctx, inst->dest, inst->src, len, 8);
    mir_builder_move(ctx, insert);

    struct MirBlock *block = ctx->current;
    mir_block_unlink(block, &inst->inst);
    return new;
}

struct MirValue *mir_emit_va_arg(struct MirBuilder *ctx, struct MirValue *ptr, struct MirType *type)
{
    if (block_terminated(ctx))
        return nullptr;

    struct VAArgInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, IR_INST_VA_ARG);
    new->type = type;
    mir_value_use(&new->ptr, ptr);
    return mir_value_new(ctx->module, &new->inst, type);
}

enum SlotSystemV {
    SLOT_SYSV_NONE,
    SLOT_SYSV_GP,
    SLOT_SYSV_FP,
};

static inline bool mir_type_is_float(struct MirType *type)
{
    return type->kind == IR_TYPE_F32 || type->kind == IR_TYPE_F64 || type->kind == IR_TYPE_F80 ||
           type->kind == IR_TYPE_F128;
}

static inline bool mir_type_is_aggregate(struct MirType *type)
{
    return type->kind == IR_TYPE_ARRAY || type->kind == IR_TYPE_STRUCT;
}

static bool mir_type_classify(struct MirModule *module, struct MirType *type, size_t offset, enum SlotSystemV slots[])
{
    if (type->kind == IR_TYPE_F80)
        return false;

    if (type->kind == IR_TYPE_ARRAY) {
        auto array_ty = container_of(type, struct MirArrayType, type);
        size_t elem = mir_type_sizeof(module, array_ty->elem);

        for (size_t i = 0; i < array_ty->num_elems; i++) {
            if (!mir_type_classify(module, array_ty->elem, offset + i * elem, slots))
                return false;
        }

        return true;
    }

    if (type->kind == IR_TYPE_STRUCT) {
        auto struct_ty = container_of(type, struct MirStructType, type);

        for (size_t i = 0; i < struct_ty->num_fields; i++) {
            struct MirType *field = struct_ty->fields[i];

            size_t align = mir_type_alignof(module, field);
            offset = ALIGN(offset, align);

            if (!mir_type_classify(module, field, offset, slots))
                return false;

            offset += mir_type_sizeof(module, field);
        }

        return true;
    }

    size_t size = mir_type_sizeof(module, type);
    if (size + offset > 16)
        return false;

    size_t begin = offset / 8;
    size_t end = (offset + size - 1) / 8;

    enum SlotSystemV slot = mir_type_is_float(type) ? SLOT_SYSV_FP : SLOT_SYSV_GP;
    for (size_t i = begin; i <= end; i++) {
        if (slots[i] == SLOT_SYSV_NONE) {
            slots[i] = slot;
        } else if (slots[i] != slot) {
            return false;
        }
    }

    return true;
}

static inline struct MirValue *mir_iadd_imm(struct MirBuilder *ctx, struct MirValue *lhs, u64 rhs)
{
    struct MirValue *imm = mir_value_iconst(ctx->module, lhs->type, mpi(rhs));
    return mir_emit_iadd(ctx, lhs, imm, false);
}

static inline struct MirValue *mir_icmp_sge_imm(struct MirBuilder *ctx, struct MirValue *lhs, u64 rhs)
{
    struct MirValue *imm = mir_value_iconst(ctx->module, lhs->type, mpi(rhs));
    return mir_emit_icmp_sge(ctx, lhs, imm);
}

static inline struct MirValue *mir_icmp_sle_imm(struct MirBuilder *ctx, struct MirValue *lhs, u64 rhs)
{
    struct MirValue *imm = mir_value_iconst(ctx->module, lhs->type, mpi(rhs));
    return mir_emit_icmp_sle(ctx, lhs, imm);
}

static inline struct MirValue *mir_icmp_ule_imm(struct MirBuilder *ctx, struct MirValue *lhs, u64 rhs)
{
    struct MirValue *imm = mir_value_iconst(ctx->module, lhs->type, mpi(rhs));
    return mir_emit_icmp_ule(ctx, lhs, imm);
}

static inline struct MirValue *mir_ptradd(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *offset)
{
    return mir_emit_gep(ctx, mir_type_i8(), addr, offset, false);
}

static inline struct MirValue *mir_ptradd_imm(struct MirBuilder *ctx, struct MirValue *addr, u64 offset)
{
    struct MirValue *imm = mir_value_iconst(ctx->module, mir_type_i64(), mpi(offset));
    return mir_ptradd(ctx, addr, imm);
}

static struct MirValue *va_arg_sysv_from_memory(struct MirBuilder *ctx, struct VAArgInst *inst, size_t ty_size)
{
    struct MirType *ty_ptr = mir_type_ptr();

    struct MirValue *overflow_arg_area_ptr = mir_ptradd_imm(ctx, inst->ptr, 8);
    struct MirValue *overflow_arg_area = mir_emit_load(ctx, ty_ptr, overflow_arg_area_ptr, 0, 8);

    size_t align = mir_type_alignof(ctx->module, inst->type);
    if (align > 8) {
        overflow_arg_area = mir_ptradd_imm(ctx, overflow_arg_area, align - 1);
        struct MirValue *mask = mir_value_iconst(ctx->module, mir_type_i64(), mpi(-align));
        overflow_arg_area = mir_emit_ptrmask(ctx, overflow_arg_area, mask);
    }

    struct MirValue *next_overflow_arg_area = mir_ptradd_imm(ctx, overflow_arg_area, ty_size);
    mir_emit_store(ctx, overflow_arg_area_ptr, next_overflow_arg_area, 0, 8);
    return overflow_arg_area;
}

static struct MirValue *va_arg_sysv(struct MirBuilder *ctx, struct VAArgInst *inst)
{
    struct MirType *ty_i32 = mir_type_i32();
    struct MirType *ty_i64 = mir_type_i64();
    struct MirType *ty_f64 = mir_type_f64();
    struct MirType *ty_ptr = mir_type_ptr();

    enum SlotSystemV slots[2] = {
        SLOT_SYSV_NONE,
        SLOT_SYSV_NONE,
    };

    bool gp_first = false;
    unsigned needed_int = 0;
    unsigned needed_sse = 0;

    if (mir_type_classify(ctx->module, inst->type, 0, slots)) {
        gp_first = (slots[0] == SLOT_SYSV_GP);
        for (size_t i = 0; i < 2; i++) {
            needed_int += (slots[i] == SLOT_SYSV_GP);
            needed_sse += (slots[i] == SLOT_SYSV_FP);
        }
    }

    size_t size = mir_type_sizeof(ctx->module, inst->type);
    if (!needed_int && !needed_sse) {
        struct MirValue *addr = va_arg_sysv_from_memory(ctx, inst, size);
        if (mir_type_is_aggregate(inst->type))
            return addr;

        size_t align = mir_type_alignof(ctx->module, inst->type);
        return mir_emit_load(ctx, inst->type, addr, 0, align);
    }

    struct MirValue *b_inregs = nullptr;
    struct MirValue *gp_offset = nullptr, *gp_offset_p = nullptr;
    struct MirValue *fp_offset = nullptr, *fp_offset_p = nullptr;

    if (needed_int) {
        gp_offset_p = mir_ptradd_imm(ctx, inst->ptr, 0);
        gp_offset = mir_emit_load(ctx, ty_i32, gp_offset_p, 0, 4);
        b_inregs = mir_icmp_ule_imm(ctx, gp_offset, 48 - needed_int * 8);
    }

    if (needed_sse) {
        fp_offset_p = mir_ptradd_imm(ctx, inst->ptr, 4);
        fp_offset = mir_emit_load(ctx, ty_i32, fp_offset_p, 0, 4);
        struct MirValue *b_infp = mir_icmp_ule_imm(ctx, fp_offset, 176 - needed_sse * 16);
        b_inregs = b_inregs ? mir_emit_band(ctx, b_inregs, b_infp) : b_infp;
    }

    struct MirBlock *bb_inreg = mir_block_new(ctx, 0, nullptr);
    struct MirBlock *bb_inmem = mir_block_new(ctx, 0, nullptr);
    struct MirBlock *bb_next = mir_block_split(ctx, &inst->inst, 1, &ty_ptr);

    mir_emit_brif(ctx, b_inregs, bb_inreg, bb_inmem, nullptr, nullptr);

    mir_builder_insert(ctx, bb_inreg, bb_next);
    struct MirValue *reg_save_area = mir_emit_load(ctx, ty_ptr, inst->ptr, 16, 8);
    struct MirValue *reg_addr = nullptr;

    if (needed_int && needed_sse) {
        size_t align = mir_type_alignof(ctx->module, inst->type);
        reg_addr = mir_emit_alloca(ctx, inst->type, align);

        struct MirValue *gp_addr = mir_ptradd(ctx, reg_save_area, gp_offset);
        struct MirValue *fp_addr = mir_ptradd(ctx, reg_save_area, fp_offset);

        struct MirType *src1_ty = gp_first ? ty_i64 : ty_f64;
        struct MirType *src2_ty = gp_first ? ty_f64 : ty_i64;

        struct MirValue *src1_ptr = gp_first ? gp_addr : fp_addr;
        struct MirValue *src2_ptr = gp_first ? fp_addr : gp_addr;

        struct MirValue *src1 = mir_emit_load(ctx, src1_ty, src1_ptr, 0, 8);
        struct MirValue *dst1 = mir_ptradd_imm(ctx, reg_addr, 0);
        mir_emit_store(ctx, dst1, src1, 0, 8);

        struct MirValue *src2 = mir_emit_load(ctx, src2_ty, src2_ptr, 0, 8);
        struct MirValue *dst2 = mir_ptradd_imm(ctx, reg_addr, 8);
        mir_emit_store(ctx, dst2, src2, 0, 8);
    } else if (needed_sse == 2) {
        size_t align = mir_type_alignof(ctx->module, inst->type);
        reg_addr = mir_emit_alloca(ctx, inst->type, align);

        struct MirValue *src1_ptr = mir_ptradd(ctx, reg_save_area, fp_offset);
        struct MirValue *src2_ptr = mir_ptradd_imm(ctx, src1_ptr, 16);

        struct MirValue *src1 = mir_emit_load(ctx, ty_f64, src1_ptr, 0, 8);
        struct MirValue *dst1 = mir_ptradd_imm(ctx, reg_addr, 0);
        mir_emit_store(ctx, dst1, src1, 0, 8);

        struct MirValue *src2 = mir_emit_load(ctx, ty_f64, src2_ptr, 0, 8);
        struct MirValue *dst2 = mir_ptradd_imm(ctx, reg_addr, 8);
        mir_emit_store(ctx, dst2, src2, 0, 8);
    } else if (needed_int) {
        reg_addr = mir_ptradd(ctx, reg_save_area, gp_offset);
    } else {
        assert(needed_sse == 1);
        reg_addr = mir_ptradd(ctx, reg_save_area, fp_offset);
    }

    if (needed_int) {
        struct MirValue *next_gp = mir_iadd_imm(ctx, gp_offset, needed_int * 8);
        mir_emit_store(ctx, gp_offset_p, next_gp, 0, 4);
    }

    if (needed_sse) {
        struct MirValue *next_fp = mir_iadd_imm(ctx, fp_offset, needed_sse * 16);
        mir_emit_store(ctx, fp_offset_p, next_fp, 0, 4);
    }

    mir_emit_br(ctx, bb_next, &reg_addr);

    mir_builder_insert(ctx, bb_inmem, bb_next);
    struct MirValue *overflow_arg_area = va_arg_sysv_from_memory(ctx, inst, size);
    mir_emit_br(ctx, bb_next, &overflow_arg_area);

    mir_builder_switch(ctx, bb_next);
    mir_builder_move(ctx, &inst->node);

    auto param = list_first_entry(&bb_next->params, struct MirParamValue, node);
    struct MirValue *addr = &param->value;

    if (mir_type_is_aggregate(inst->type))
        return addr;

    size_t align = mir_type_alignof(ctx->module, inst->type);
    return mir_emit_load(ctx, inst->type, addr, 0, align);
}

static bool mir_type_is_homogeneous(struct MirType *type, struct MirType **member, size_t *num_members)
{
    switch (type->kind) {
    case IR_TYPE_F32:
    case IR_TYPE_F64:
    case IR_TYPE_F128:
        if (*member == nullptr) {
            *member = type;
            *num_members = 1;
            return true;
        }

        if ((*member)->kind == type->kind) {
            *num_members += 1;
            return *num_members <= 4;
        }

        return false;

    case IR_TYPE_ARRAY: {
        auto array_ty = container_of(type, struct MirArrayType, type);
        for (size_t i = 0; i < array_ty->num_elems; i++) {
            if (!mir_type_is_homogeneous(array_ty->elem, member, num_members))
                return false;
        }

        return true;
    }

    case IR_TYPE_STRUCT: {
        auto struct_ty = container_of(type, struct MirStructType, type);
        for (size_t i = 0; i < struct_ty->num_fields; i++) {
            if (!mir_type_is_homogeneous(struct_ty->fields[i], member, num_members))
                return false;
        }

        return true;
    }

    default:
        return false;
    }
}

static struct MirValue *va_arg_aapcs64(struct MirBuilder *ctx, struct VAArgInst *inst)
{
    size_t size = mir_type_sizeof(ctx->module, inst->type);

    size_t num_member = 0;
    struct MirType *member = nullptr;

    bool is_fpr = mir_type_is_homogeneous(inst->type, &member, &num_member);
    bool is_hfa = is_fpr && mir_type_is_aggregate(inst->type);

    struct MirType *ty_i32 = mir_type_i32();
    struct MirType *ty_ptr = mir_type_ptr();

    size_t reg_step;
    size_t reg_top_offset;
    size_t reg_offs_offset;

    if (!is_fpr) {
        reg_step = ALIGN(size, 8);
        reg_top_offset = 8;
        reg_offs_offset = 24;
    } else {
        reg_step = is_hfa ? num_member * 16 : 16;
        reg_top_offset = 16;
        reg_offs_offset = 28;
    }

    struct MirBlock *bb_reg_step = mir_block_new(ctx, 0, nullptr);
    struct MirBlock *bb_register = mir_block_new(ctx, 0, nullptr);
    struct MirBlock *bb_overflow = mir_block_new(ctx, 0, nullptr);
    struct MirBlock *bb_next = mir_block_split(ctx, &inst->inst, 1, &ty_ptr);

    struct MirValue *reg_offs_ptr = mir_ptradd_imm(ctx, inst->ptr, reg_offs_offset);
    struct MirValue *reg_offs = mir_emit_load(ctx, ty_i32, reg_offs_ptr, 0, 4);
    struct MirValue *b_overflow = mir_icmp_sge_imm(ctx, reg_offs, 0);
    mir_emit_brif(ctx, b_overflow, bb_overflow, bb_reg_step, nullptr, nullptr);

    mir_builder_insert(ctx, bb_reg_step, bb_next);
    struct MirValue *next_reg_offs = mir_iadd_imm(ctx, reg_offs, reg_step);
    mir_emit_store(ctx, reg_offs_ptr, next_reg_offs, 0, 4);
    struct MirValue *b_register = mir_icmp_sle_imm(ctx, next_reg_offs, 0);
    mir_emit_brif(ctx, b_register, bb_register, bb_overflow, nullptr, nullptr);

    mir_builder_insert(ctx, bb_register, bb_next);
    struct MirValue *reg_top = mir_emit_load(ctx, ty_ptr, inst->ptr, reg_top_offset, 8);
    struct MirValue *register_addr = mir_ptradd(ctx, reg_top, reg_offs);

    if (is_hfa && num_member > 1) {
        size_t member_size = mir_type_sizeof(ctx->module, member);
        struct MirArrayType *array_ty = mir_type_array(ctx->module, num_member, member);
        struct MirValue *addr = mir_emit_alloca(ctx, &array_ty->type, mir_type_alignof(ctx->module, inst->type));

        for (size_t i = 0; i < num_member; i++) {
            struct MirValue *src = mir_ptradd_imm(ctx, register_addr, i * 16);
            struct MirValue *dst = mir_ptradd_imm(ctx, addr, i * member_size);
            struct MirValue *value = mir_emit_load(ctx, member, src, 0, mir_type_alignof(ctx->module, member));
            mir_emit_store(ctx, dst, value, 0, mir_type_alignof(ctx->module, member));
        }

        mir_emit_br(ctx, bb_next, &addr);
    } else {
        mir_emit_br(ctx, bb_next, &register_addr);
    }

    mir_builder_insert(ctx, bb_overflow, bb_next);
    struct MirValue *stack_ptr = mir_ptradd_imm(ctx, inst->ptr, 0);
    struct MirValue *stack = mir_emit_load(ctx, ty_ptr, stack_ptr, 0, 8);
    struct MirValue *next_stack = mir_ptradd_imm(ctx, stack, ALIGN(size, 8));
    mir_emit_store(ctx, stack_ptr, next_stack, 0, 8);
    mir_emit_br(ctx, bb_next, &stack);

    mir_builder_switch(ctx, bb_next);
    mir_builder_move(ctx, &inst->node);

    auto param = list_first_entry(&bb_next->params, struct MirParamValue, node);
    struct MirValue *addr = &param->value;

    if (mir_type_is_aggregate(inst->type)) {
        if (is_hfa || size <= 16)
            return addr;

        return mir_emit_load(ctx, ty_ptr, addr, 0, 8);
    }

    size_t align = mir_type_alignof(ctx->module, inst->type);
    return mir_emit_load(ctx, inst->type, addr, 0, align);
}

static struct MirValue *va_arg_apple_aapcs64(struct MirBuilder *ctx, struct VAArgInst *inst)
{
    size_t size = mir_type_sizeof(ctx->module, inst->type);
    struct MirValue *stack = mir_emit_load(ctx, mir_type_ptr(), inst->ptr, 0, 8);

    struct MirValue *ap_next;
    if (size > 16) {
        ap_next = mir_ptradd_imm(ctx, stack, 8);
    } else {
        size_t align = ALIGN(size, 8);
        ap_next = mir_ptradd_imm(ctx, stack, align);
    }

    mir_emit_store(ctx, inst->ptr, ap_next, 0, 8);

    if (mir_type_is_aggregate(inst->type)) {
        if (size <= 16)
            return stack;

        return mir_emit_load(ctx, mir_type_ptr(), stack, 0, 8);
    }

    size_t align = mir_type_alignof(ctx->module, inst->type);
    return mir_emit_load(ctx, inst->type, stack, 0, align);
}

struct MirInst *mir_decay_va_arg(struct MirBuilder *ctx, struct VAArgInst *inst)
{
    struct target *target = ctx->module->target;
    auto prev = list_prev_entry(&inst->inst, node);

    struct list_head *insert = ctx->insert;
    mir_builder_move(ctx, &inst->node);

    struct MirValue *result;
    if (target_apple_aarch64(target)) {
        result = va_arg_apple_aapcs64(ctx, inst);
    } else if (target_aarch64(target)) {
        result = va_arg_aapcs64(ctx, inst);
    } else {
        result = va_arg_sysv(ctx, inst);
    }

    mir_builder_replace_value(ctx, &inst->inst, result);
    mir_block_unlink(ctx->current, &inst->inst);

    mir_builder_move(ctx, insert);
    return list_next_entry(prev, node);
}

struct MirValue *mir_emit_alloca(struct MirBuilder *ctx, struct MirType *type, u64 align)
{
    if (block_terminated(ctx))
        return nullptr;

    struct AllocaInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, IR_INST_ALLOCA);
    new->align = align;
    new->mem_type = type;
    return mir_value_new(ctx->module, &new->inst, mir_type_ptr());
}

struct MirValue *mir_emit_load(struct MirBuilder *ctx, struct MirType *type, struct MirValue *ptr, u64 offset,
                               u64 align)
{
    if (block_terminated(ctx))
        return nullptr;

    struct LoadInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, IR_INST_LOAD);
    new->type = type;
    new->align = align;
    new->offset = offset;
    mir_value_use(&new->ptr, ptr);
    return mir_value_new(ctx->module, &new->inst, type);
}

struct MirValue *mir_emit_gep(struct MirBuilder *ctx, struct MirType *type, struct MirValue *ptr,
                              struct MirValue *index, bool nuw)
{
    if (block_terminated(ctx))
        return nullptr;

    struct GepInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, IR_INST_GEP);
    new->nuw = nuw;
    new->type = type;
    mir_value_use(&new->ptr, ptr);
    mir_value_use(&new->index, index);
    return mir_value_new(ctx->module, &new->inst, mir_type_ptr());
}

struct MirValue *mir_emit_array_gep(struct MirBuilder *ctx, struct MirArrayType *type, struct MirValue *ptr,
                                    struct MirValue *index, bool nuw)
{
    if (block_terminated(ctx))
        return nullptr;

    struct ArrayGepInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, IR_INST_ARRAY_GEP);
    new->nuw = nuw;
    new->type = type;
    mir_value_use(&new->ptr, ptr);
    mir_value_use(&new->index, index);
    return mir_value_new(ctx->module, &new->inst, mir_type_ptr());
}

struct MirValue *mir_emit_struct_gep(struct MirBuilder *ctx, struct MirStructType *type, struct MirValue *ptr,
                                     u64 index, bool nuw)
{
    if (block_terminated(ctx))
        return nullptr;

    struct StructGepInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, IR_INST_STRUCT_GEP);
    new->nuw = nuw;
    new->type = type;
    new->index = index;
    mir_value_use(&new->ptr, ptr);
    return mir_value_new(ctx->module, &new->inst, mir_type_ptr());
}

static struct MirValue *mir_unary(struct MirBuilder *ctx, enum MirInstKind kind, struct MirValue *value, bool nsw)
{
    if (block_terminated(ctx))
        return nullptr;

    struct UnaryInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, kind);
    new->nsw = nsw;
    mir_value_use(&new->value, value);
    return mir_value_new(ctx->module, &new->inst, value->type);
}

struct MirValue *mir_emit_bnot(struct MirBuilder *ctx, struct MirValue *value)
{
    return mir_unary(ctx, IR_INST_BNOT, value, false);
}

struct MirValue *mir_emit_fneg(struct MirBuilder *ctx, struct MirValue *value)
{
    return mir_unary(ctx, IR_INST_FNEG, value, false);
}

struct MirValue *mir_emit_ineg(struct MirBuilder *ctx, struct MirValue *value, bool nsw)
{
    return mir_unary(ctx, IR_INST_INEG, value, nsw);
}

struct MirValue *mir_emit_ctlz(struct MirBuilder *ctx, struct MirValue *value)
{
    return mir_unary(ctx, IR_INST_CTLZ, value, false);
}

struct MirValue *mir_emit_cttz(struct MirBuilder *ctx, struct MirValue *value)
{
    return mir_unary(ctx, IR_INST_CTTZ, value, false);
}

static struct MirValue *mir_binary(struct MirBuilder *ctx, enum MirInstKind kind, struct MirType *type,
                                   struct MirValue *lhs, struct MirValue *rhs, bool nsw)
{
    if (block_terminated(ctx))
        return nullptr;

    struct BinaryInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, kind);
    new->nsw = nsw;
    mir_value_use(&new->lhs, lhs);
    mir_value_use(&new->rhs, rhs);
    return mir_value_new(ctx->module, &new->inst, type);
}

struct MirValue *mir_emit_fadd(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_FADD, lhs->type, lhs, rhs, false);
}

struct MirValue *mir_emit_fsub(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_FSUB, lhs->type, lhs, rhs, false);
}

struct MirValue *mir_emit_fmul(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_FMUL, lhs->type, lhs, rhs, false);
}

struct MirValue *mir_emit_fdiv(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_FDIV, lhs->type, lhs, rhs, false);
}

struct MirValue *mir_emit_iadd(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs, bool nsw)
{
    return mir_binary(ctx, IR_INST_IADD, lhs->type, lhs, rhs, nsw);
}

struct MirValue *mir_emit_isub(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs, bool nsw)
{
    return mir_binary(ctx, IR_INST_ISUB, lhs->type, lhs, rhs, nsw);
}

struct MirValue *mir_emit_imul(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs, bool nsw)
{
    return mir_binary(ctx, IR_INST_IMUL, lhs->type, lhs, rhs, nsw);
}

struct MirValue *mir_emit_sdiv(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs, bool exact)
{
    return mir_binary(ctx, IR_INST_SDIV, lhs->type, lhs, rhs, exact);
}

struct MirValue *mir_emit_udiv(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs, bool exact)
{
    return mir_binary(ctx, IR_INST_UDIV, lhs->type, lhs, rhs, exact);
}

struct MirValue *mir_emit_srem(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_SREM, lhs->type, lhs, rhs, false);
}

struct MirValue *mir_emit_urem(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_UREM, lhs->type, lhs, rhs, false);
}

struct MirValue *mir_emit_band(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_AND, lhs->type, lhs, rhs, false);
}

struct MirValue *mir_emit_bor(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs, bool disjoint)
{
    return mir_binary(ctx, IR_INST_OR, lhs->type, lhs, rhs, disjoint);
}

struct MirValue *mir_emit_bxor(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_XOR, lhs->type, lhs, rhs, false);
}

struct MirValue *mir_emit_ishl(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs, bool nsw)
{
    return mir_binary(ctx, IR_INST_SHL, lhs->type, lhs, rhs, nsw);
}

struct MirValue *mir_emit_ushr(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs, bool exact)
{
    return mir_binary(ctx, IR_INST_LSHR, lhs->type, lhs, rhs, exact);
}

struct MirValue *mir_emit_sshr(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs, bool exact)
{
    return mir_binary(ctx, IR_INST_ASHR, lhs->type, lhs, rhs, exact);
}

struct MirValue *mir_emit_fcmp_eq(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_FCMP_OEQ, mir_type_i1(), lhs, rhs, false);
}

struct MirValue *mir_emit_fcmp_ne(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_FCMP_ONE, mir_type_i1(), lhs, rhs, false);
}

struct MirValue *mir_emit_fcmp_gt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_FCMP_OGT, mir_type_i1(), lhs, rhs, false);
}

struct MirValue *mir_emit_fcmp_ge(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_FCMP_OGE, mir_type_i1(), lhs, rhs, false);
}

struct MirValue *mir_emit_fcmp_lt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_FCMP_OLT, mir_type_i1(), lhs, rhs, false);
}

struct MirValue *mir_emit_fcmp_le(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_FCMP_OLE, mir_type_i1(), lhs, rhs, false);
}

struct MirValue *mir_emit_fcmp_ueq(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_FCMP_UEQ, mir_type_i1(), lhs, rhs, false);
}

struct MirValue *mir_emit_fcmp_une(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_FCMP_UNE, mir_type_i1(), lhs, rhs, false);
}

struct MirValue *mir_emit_fcmp_ugt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_FCMP_UGT, mir_type_i1(), lhs, rhs, false);
}

struct MirValue *mir_emit_fcmp_uge(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_FCMP_UGE, mir_type_i1(), lhs, rhs, false);
}

struct MirValue *mir_emit_fcmp_ult(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_FCMP_ULT, mir_type_i1(), lhs, rhs, false);
}

struct MirValue *mir_emit_fcmp_ule(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_FCMP_ULE, mir_type_i1(), lhs, rhs, false);
}

struct MirValue *mir_emit_icmp_eq(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_ICMP_EQ, mir_type_i1(), lhs, rhs, false);
}

struct MirValue *mir_emit_icmp_ne(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_ICMP_NE, mir_type_i1(), lhs, rhs, false);
}

struct MirValue *mir_emit_icmp_sgt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_ICMP_SGT, mir_type_i1(), lhs, rhs, false);
}

struct MirValue *mir_emit_icmp_sge(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_ICMP_SGE, mir_type_i1(), lhs, rhs, false);
}

struct MirValue *mir_emit_icmp_slt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_ICMP_SLT, mir_type_i1(), lhs, rhs, false);
}

struct MirValue *mir_emit_icmp_sle(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_ICMP_SLE, mir_type_i1(), lhs, rhs, false);
}

struct MirValue *mir_emit_icmp_ugt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_ICMP_UGT, mir_type_i1(), lhs, rhs, false);
}

struct MirValue *mir_emit_icmp_uge(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_ICMP_UGE, mir_type_i1(), lhs, rhs, false);
}

struct MirValue *mir_emit_icmp_ult(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_ICMP_ULT, mir_type_i1(), lhs, rhs, false);
}

struct MirValue *mir_emit_icmp_ule(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, IR_INST_ICMP_ULE, mir_type_i1(), lhs, rhs, false);
}

static struct MirValue *mir_cast(struct MirBuilder *ctx, enum MirInstKind kind, struct MirValue *from,
                                 struct MirType *to, bool nsw)
{
    if (block_terminated(ctx))
        return nullptr;

    struct CastInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, kind);
    new->type = to;
    new->nsw = nsw;
    mir_value_use(&new->value, from);
    return mir_value_new(ctx->module, &new->inst, to);
}

struct MirValue *mir_emit_ireduce(struct MirBuilder *ctx, struct MirValue *from, struct MirType *to, bool nsw)
{
    return mir_cast(ctx, IR_INST_IREDUCE, from, to, nsw);
}

struct MirValue *mir_emit_sextend(struct MirBuilder *ctx, struct MirValue *from, struct MirType *to)
{
    return mir_cast(ctx, IR_INST_SEXTEND, from, to, false);
}

struct MirValue *mir_emit_uextend(struct MirBuilder *ctx, struct MirValue *from, struct MirType *to)
{
    return mir_cast(ctx, IR_INST_UEXTEND, from, to, false);
}

struct MirValue *mir_emit_fcvt_from_sint(struct MirBuilder *ctx, struct MirValue *from, struct MirType *to)
{
    return mir_cast(ctx, IR_INST_FCVT_FROM_SINT, from, to, false);
}

struct MirValue *mir_emit_fcvt_from_uint(struct MirBuilder *ctx, struct MirValue *from, struct MirType *to)
{
    return mir_cast(ctx, IR_INST_FCVT_FROM_UINT, from, to, false);
}

struct MirValue *mir_emit_fcvt_to_sint(struct MirBuilder *ctx, struct MirValue *from, struct MirType *to)
{
    return mir_cast(ctx, IR_INST_FCVT_TO_SINT, from, to, false);
}

struct MirValue *mir_emit_fcvt_to_uint(struct MirBuilder *ctx, struct MirValue *from, struct MirType *to)
{
    return mir_cast(ctx, IR_INST_FCVT_TO_UINT, from, to, false);
}

struct MirValue *mir_emit_fpromote(struct MirBuilder *ctx, struct MirValue *from, struct MirType *to)
{
    return mir_cast(ctx, IR_INST_FPROMOTE, from, to, false);
}

struct MirValue *mir_emit_fdemote(struct MirBuilder *ctx, struct MirValue *from, struct MirType *to)
{
    return mir_cast(ctx, IR_INST_FDEMOTE, from, to, false);
}

struct MirValue *mir_emit_reinterpret(struct MirBuilder *ctx, struct MirValue *from, struct MirType *to)
{
    return mir_cast(ctx, IR_INST_REINTERPRET, from, to, false);
}

struct MirValue *mir_emit_ptr_to_int(struct MirBuilder *ctx, struct MirValue *from, struct MirType *to)
{
    return mir_cast(ctx, IR_INST_PTR_TO_INT, from, to, false);
}

struct MirValue *mir_emit_int_to_ptr(struct MirBuilder *ctx, struct MirValue *from)
{
    return mir_cast(ctx, IR_INST_INT_TO_PTR, from, mir_type_ptr(), false);
}

struct MirValue *mir_emit_call(struct MirBuilder *ctx, struct MirSignature *signature, struct MirValue *callee,
                               struct MirValue *args[])
{
    if (block_terminated(ctx))
        return nullptr;

    size_t num_args = signature->num_params;
    struct CallInst *new = arena_bump(&ctx->module->arena, struct_size(new, args, num_args));
    mir_inst_init(ctx, &new->inst, IR_INST_CALL);
    new->signature = signature;
    mir_value_use(&new->callee, callee);
    mir_values_use(new->args, num_args, args);
    return mir_value_new(ctx->module, &new->inst, signature->return_ty);
}

struct MirValue *mir_emit_object_size(struct MirBuilder *ctx, struct MirValue *ptr, bool min, bool null_unknown,
                                      bool dynamic)
{
    if (block_terminated(ctx))
        return nullptr;

    struct ObjectSizeInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, IR_INST_OBJECT_SIZE);
    new->min = min;
    new->null_unknown = null_unknown;
    new->dynamic = dynamic;
    mir_value_use(&new->ptr, ptr);
    return mir_value_new(ctx->module, &new->inst, mir_type_i64());
}

struct MirValue *mir_emit_select(struct MirBuilder *ctx, struct MirValue *cond, struct MirValue *lhs,
                                 struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct SelectInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, IR_INST_SELECT);
    mir_value_use(&new->cond, cond);
    mir_value_use(&new->true_value, lhs);
    mir_value_use(&new->false_value, rhs);
    return mir_value_new(ctx->module, &new->inst, lhs->type);
}

struct MirValue *mir_emit_ptrmask(struct MirBuilder *ctx, struct MirValue *ptr, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct PtrMaskInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, IR_INST_PTRMASK);
    mir_value_use(&new->ptr, ptr);
    mir_value_use(&new->mask, value);
    return mir_value_new(ctx->module, &new->inst, mir_type_ptr());
}

struct MirValue *mir_emit_fmuladd(struct MirBuilder *ctx, struct MirValue *value, struct MirValue *mul,
                                  struct MirValue *add)
{
    if (block_terminated(ctx))
        return nullptr;

    struct FMulAddInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, IR_INST_FMULADD);
    mir_value_use(&new->lhs, value);
    mir_value_use(&new->mul, mul);
    mir_value_use(&new->add, add);
    return mir_value_new(ctx->module, &new->inst, value->type);
}
