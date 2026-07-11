#include "ir.h"
#include "target.h"

#include "align.h"
#include "minmax.h"
#include "overflow.h"

#include <assert.h>
#include <string.h>

void ir_module_init(struct IrModule *ctx, struct target *target)
{
    ctx->target = target;
    arena_init(&ctx->arena);
    INIT_LIST_HEAD(&ctx->globals);
    INIT_LIST_HEAD(&ctx->functions);
}

void ir_module_dispose(struct IrModule *ctx)
{
    arena_dispose(&ctx->arena);
}

struct IrType *ir_type_i1(void)
{
    static struct IrType ty_i1 = {IR_TYPE_I1};
    return &ty_i1;
}

struct IrType *ir_type_i8(void)
{
    static struct IrType ty_i8 = {IR_TYPE_I8};
    return &ty_i8;
}

struct IrType *ir_type_i16(void)
{
    static struct IrType ty_i16 = {IR_TYPE_I16};
    return &ty_i16;
}

struct IrType *ir_type_i32(void)
{
    static struct IrType ty_i32 = {IR_TYPE_I32};
    return &ty_i32;
}

struct IrType *ir_type_i64(void)
{
    static struct IrType ty_i64 = {IR_TYPE_I64};
    return &ty_i64;
}

struct IrType *ir_type_i128(void)
{
    static struct IrType ty_i128 = {IR_TYPE_I128};
    return &ty_i128;
}

struct IrType *ir_type_f32(void)
{
    static struct IrType ty_f32 = {IR_TYPE_F32};
    return &ty_f32;
}

struct IrType *ir_type_f64(void)
{
    static struct IrType ty_f64 = {IR_TYPE_F64};
    return &ty_f64;
}

struct IrType *ir_type_f80(void)
{
    static struct IrType ty_f80 = {IR_TYPE_F80};
    return &ty_f80;
}

struct IrType *ir_type_f128(void)
{
    static struct IrType ty_f128 = {IR_TYPE_F128};
    return &ty_f128;
}

struct IrType *ir_type_ptr(void)
{
    static struct IrType ty_ptr = {IR_TYPE_PTR};
    return &ty_ptr;
}

size_t ir_type_sizeof(struct IrModule *ctx, struct IrType *type)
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
        auto array_ty = container_of(type, struct IrArrayType, type);
        return array_ty->num_elems * ir_type_sizeof(ctx, array_ty->elem);
    }

    case IR_TYPE_STRUCT: {
        auto struct_ty = container_of(type, struct IrStructType, type);

        size_t size = 0;
        for (size_t i = 0; i < struct_ty->num_fields; i++) {
            struct IrType *field = struct_ty->fields[i];
            size += ir_type_sizeof(ctx, field);

            size_t align = ir_type_alignof(ctx, field);
            size = ALIGN(size, align);
        }

        size_t align = ir_type_alignof(ctx, type);
        return ALIGN(size, align);
    }

    default:
        unreachable();
    }
}

size_t ir_type_alignof(struct IrModule *ctx, struct IrType *type)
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
        auto array_ty = container_of(type, struct IrArrayType, type);
        return ir_type_alignof(ctx, array_ty->elem);
    }

    case IR_TYPE_STRUCT: {
        auto struct_ty = container_of(type, struct IrStructType, type);
        size_t align = 1;
        for (size_t i = 0; i < struct_ty->num_fields; i++) {
            size_t field = ir_type_alignof(ctx, struct_ty->fields[i]);
            align = max(align, field);
        }
        return align;
    }

    default:
        unreachable();
    }
}

struct IrArrayType *ir_type_array(struct IrModule *ctx, size_t num_elem, struct IrType *elem)
{
    struct IrArrayType *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = IR_TYPE_ARRAY;
    new->elem = elem;
    new->num_elems = num_elem;
    return new;
}

struct IrStructType *ir_type_struct(struct IrModule *ctx, const char *name, size_t num_fields, struct IrType *fields[])
{
    struct IrStructType *new = arena_bump(&ctx->arena, struct_size(new, fields, num_fields));
    new->kind = IR_TYPE_STRUCT;
    new->name = arena_strdup(&ctx->arena, name);
    new->num_fields = num_fields;
    memcpy(new->fields, fields, num_fields * sizeof(*new->fields));
    return new;
}

struct IrSignature *ir_signature_new(struct IrModule *ctx, bool noreturn, bool variadic)
{
    struct IrSignature *new = arena_bump(&ctx->arena, sizeof *new);
    new->noreturn = noreturn;
    new->variadic = variadic;
    new->return_ty = nullptr;
    new->num_params = 0;
    new->return_ext = IR_EXT_NONE;
    INIT_LIST_HEAD(&new->params);
    return new;
}

void ir_signature_set_return(struct IrSignature *signature, struct IrType *type, enum IrExtendKind extend)
{
    signature->return_ty = type;
    signature->return_ext = extend;
}

void ir_signature_add_param(struct IrModule *ctx, struct IrSignature *signature, struct IrType *type,
                            enum IrParamKind param, enum IrExtendKind extend, bool noundef, bool variadic)
{
    struct IrSignatureParam *new = arena_bump(&ctx->arena, sizeof *new);
    new->type = type;
    new->param = param;
    new->extend = extend;
    new->noundef = noundef;
    new->variadic = variadic;

    signature->num_params++;
    list_add_tail(&new->node, &signature->params);
}

struct IrGlobal *ir_module_global(struct IrModule *ctx, const char *name, struct IrType *type, struct IrValue *init,
                                  enum IrLinkageKind linkage, bool is_const, bool mangling)
{
    struct IrGlobal *new = arena_bump(&ctx->arena, sizeof *new);
    new->name = arena_strdup(&ctx->arena, name);
    new->type = type;
    new->init = init;
    new->linkage = linkage;
    new->is_const = is_const;
    new->mangling = mangling;
    list_add_tail(&new->node, &ctx->globals);
    return new;
}

struct IrFunction *ir_module_function(struct IrModule *ctx, struct IrSignature *signature, const char *name,
                                      enum IrLinkageKind linkage, bool mangling)
{
    struct IrFunction *new = arena_bump(&ctx->arena, sizeof *new);
    new->name = arena_strdup(&ctx->arena, name);
    new->linkage = linkage;
    new->mangling = mangling;
    new->signature = signature;
    INIT_LIST_HEAD(&new->blocks);
    list_add_tail(&new->node, &ctx->functions);
    return new;
}

static inline void ir_value_init(struct IrValue *new, enum IrValueKind kind, struct IrType *type)
{
    new->kind = kind;
    new->type = type;
    new->num_uses = 0;
}

struct IrValue *ir_value_zero(struct IrModule *ctx, struct IrType *type)
{
    struct IrValue *new = arena_bump(&ctx->arena, sizeof *new);
    ir_value_init(new, IR_VALUE_ZERO, type);
    return new;
}

struct IrValue *ir_value_fconst(struct IrModule *ctx, struct IrType *type, f64 value)
{
    struct IrFloatValue *new = arena_bump(&ctx->arena, sizeof *new);
    ir_value_init(&new->value, IR_VALUE_FCONST, type);
    new->number = value;
    return &new->value;
}

struct IrValue *ir_value_iconst(struct IrModule *ctx, struct IrType *type, struct mpi value)
{
    struct IrIntegerValue *new = arena_bump(&ctx->arena, sizeof *new);
    ir_value_init(&new->value, IR_VALUE_ICONST, type);
    new->number = value;
    return &new->value;
}

struct IrValue *ir_value_string(struct IrModule *ctx, struct sv value)
{
    struct IrStringValue *new = arena_bump(&ctx->arena, sizeof *new);
    struct IrArrayType *array_ty = ir_type_array(ctx, value.size + 1, ir_type_i8());
    ir_value_init(&new->value, IR_VALUE_STRING, &array_ty->type);
    new->string = sv_strdup(&ctx->arena, value);
    return &new->value;
}

struct IrValue *ir_value_array(struct IrModule *ctx, struct IrArrayType *type, struct IrValue *elems[])
{
    struct IrArrayValue *new = arena_bump(&ctx->arena, struct_size(new, elems, type->num_elems));
    ir_value_init(&new->value, IR_VALUE_ARRAY, &type->type);
    memcpy(new->elems, elems, type->num_elems * sizeof(*new->elems));
    return &new->value;
}

struct IrValue *ir_value_struct(struct IrModule *ctx, struct IrStructType *type, struct IrValue *fields[])
{
    struct IrStructValue *new = arena_bump(&ctx->arena, struct_size(new, fields, type->num_fields));
    ir_value_init(&new->value, IR_VALUE_STRUCT, &type->type);
    memcpy(new->fields, fields, type->num_fields * sizeof(*new->fields));
    return &new->value;
}

struct IrValue *ir_value_global(struct IrModule *ctx, struct IrGlobal *global)
{
    struct IrGlobalValue *new = arena_bump(&ctx->arena, sizeof *new);
    ir_value_init(&new->value, IR_VALUE_GLOBAL, ir_type_ptr());
    new->global = global;
    return &new->value;
}

struct IrValue *ir_value_function(struct IrModule *ctx, struct IrFunction *function)
{
    struct IrFunctionValue *new = arena_bump(&ctx->arena, sizeof *new);
    ir_value_init(&new->value, IR_VALUE_FUNCTION, ir_type_ptr());
    new->function = function;
    return &new->value;
}

static inline void ir_builder_clear(struct IrBuilder *ctx)
{
    ctx->insert = nullptr;
    ctx->current = nullptr;
}

void ir_builder_init(struct IrBuilder *ctx, struct IrModule *module, struct IrFunction *function)
{
    ctx->module = module;
    ctx->function = function;
    ir_builder_clear(ctx);
}

void ir_builder_move(struct IrBuilder *ctx, struct list_head *insert)
{
    ctx->insert = insert;
}

void ir_builder_dispose(struct IrBuilder *ctx)
{
    ctx->module = nullptr;
    ctx->function = nullptr;
    ir_builder_clear(ctx);
}

static struct IrValue *ir_value_new(struct IrModule *module, struct IrInst *inst, struct IrType *type)
{
    struct IrInstValue *new = arena_bump(&module->arena, sizeof *new);
    ir_value_init(&new->value, IR_VALUE_INST, type);
    new->inst = inst;
    return &new->value;
}

static struct IrParamValue *ir_block_param_new(struct IrModule *module, struct IrBlock *block, struct IrType *type)
{
    struct IrParamValue *new = arena_bump(&module->arena, sizeof *new);
    ir_value_init(&new->value, IR_VALUE_BLOCK_PARAM, type);
    block->num_params++;
    list_add_tail(&new->node, &block->params);
    return new;
}

struct IrInst *ir_value_inst(struct IrValue *value)
{
    if (value->kind != IR_VALUE_INST)
        return nullptr;

    return container_of(value, struct IrInstValue, value)->inst;
}

struct IrBlock *ir_block_new(struct IrBuilder *ctx, size_t num_params, struct IrType *params[])
{
    struct IrBlock *new = arena_bump(&ctx->module->arena, sizeof *new);

    new->num_params = 0;
    INIT_LIST_HEAD(&new->insts);
    INIT_LIST_HEAD(&new->preds);
    INIT_LIST_HEAD(&new->params);

    for (size_t i = 0; i < num_params; i++)
        ir_block_param_new(ctx->module, new, params[i]);

    return new;
}

static void ir_block_replace_pred(struct IrBlock *succ, struct IrBlock *from, struct IrBlock *to)
{
    struct IrBlockPred *it;
    list_for_each_entry (it, &succ->preds, node) {
        if (it->block != from)
            continue;

        it->block = to;
        break;
    }
}

static void ir_block_replace_preds(struct IrInst *base, struct IrBlock *from, struct IrBlock *to)
{
    switch (base->kind) {
    case IR_INST_BR: {
        auto inst = container_of(base, struct BrInst, inst);
        ir_block_replace_pred(inst->block, from, to);
        break;
    }

    case IR_INST_BRIF: {
        auto inst = container_of(base, struct BrIfInst, inst);
        ir_block_replace_pred(inst->true_block, from, to);
        ir_block_replace_pred(inst->false_block, from, to);
        break;
    }

    case IR_INST_SWITCH: {
        auto inst = container_of(base, struct SwitchInst, inst);
        ir_block_replace_pred(inst->default_block, from, to);

        struct SwitchCase *it;
        list_for_each_entry (it, &inst->cases, node) {
            ir_block_replace_pred(it->block, from, to);
        }
        break;
    }

    default:
        break;
    }
}

struct IrBlock *ir_block_split(struct IrBuilder *ctx, struct IrInst *inst, size_t num_params, struct IrType *params[])
{
    struct IrBlock *block = ctx->current;
    struct IrBlock *new = ir_block_new(ctx, num_params, params);
    list_add(&new->node, &block->node);

    auto tail = list_last_entry(&block->insts, struct IrInst, node);
    list_bulk_move_tail(&new->insts, &inst->node, &tail->node);

    ir_builder_switch(ctx, block);
    ir_block_replace_preds(tail, block, new);

    return new;
}

void ir_builder_append(struct IrBuilder *ctx, struct IrBlock *block)
{
    struct IrFunction *fn = ctx->function;
    if (list_empty(&fn->blocks)) {
        struct IrSignatureParam *it;
        list_for_each_entry (it, &fn->signature->params, node) {
            if (it->variadic)
                break;

            struct IrType *type = (it->param == IR_PARAM_NONE) ? it->type : ir_type_ptr();
            ir_block_param_new(ctx->module, block, type);
        }
    }

    ir_builder_switch(ctx, block);
    list_add_tail(&block->node, &fn->blocks);
}

void ir_builder_switch(struct IrBuilder *ctx, struct IrBlock *block)
{
    ctx->current = block;
    ir_builder_move(ctx, &block->insts);
}

void ir_builder_insert(struct IrBuilder *ctx, struct IrBlock *block, struct IrBlock *before)
{
    ir_builder_switch(ctx, block);
    list_add_tail(&block->node, &before->node);
}

static struct IrBlockPred *ir_block_pred_new(struct IrModule *module, struct IrBlock *pred, struct IrValue *args[])
{
    struct IrBlockPred *new = arena_bump(&module->arena, sizeof *new);
    new->args = args;
    new->block = pred;
    return new;
}

static void ir_block_del_pred(struct IrBlock *block, struct IrBlock *pred)
{
    struct IrBlockPred *it, *next;
    list_for_each_entry_safe (it, next, &block->preds, node) {
        if (it->block == pred) {
            list_del(&it->node);
            return;
        }
    }
}

static inline void ir_branch_replace(struct IrInst *base, struct IrBlock *from, struct IrBlock *to)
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

void ir_block_replace(struct IrBlock *from, struct IrBlock *to)
{
    struct IrBlockPred *it;
    list_for_each_entry (it, &from->preds, node) {
        struct IrInst *inst = list_last_entry_or_null(&it->block->insts, struct IrInst, node);
        ir_branch_replace(inst, from, to);
    }

    list_splice_tail_init(&from->preds, &to->preds);
}

static inline void ir_value_unuse(struct IrValue *value)
{
    if (value) {
        assert(value->num_uses > 0);
        value->num_uses--;
    }
}

static inline void ir_value_use(struct IrValue **dest, struct IrValue *src)
{
    if (src) {
        src->num_uses++;
    }
    *dest = src;
}

static inline void ir_values_unuse(size_t num_values, struct IrValue *values[])
{
    for (size_t i = 0; i < num_values; i++)
        ir_value_unuse(values[i]);
}

static inline void ir_values_use(struct IrValue *dest[], size_t num_values, struct IrValue *values[])
{
    for (size_t i = 0; i < num_values; i++)
        ir_value_use(&dest[i], values[i]);
}

static inline void ir_replace_inst_value(struct IrValue **value, struct IrInst *from, struct IrValue *to)
{
    if (*value && ir_value_inst(*value) == from) {
        ir_value_unuse(*value);
        ir_value_use(value, to);
    }
}

static inline void ir_replace_inst_values(size_t num_values, struct IrValue *values[], struct IrInst *from,
                                          struct IrValue *to)
{
    for (size_t i = 0; i < num_values; i++) {
        ir_replace_inst_value(&values[i], from, to);
    }
}

static void ir_replace_value(struct IrInst *base, struct IrInst *from, struct IrValue *to)
{
    switch (base->kind) {
    case IR_INST_LOAD: {
        auto inst = container_of(base, struct LoadInst, inst);
        ir_replace_inst_value(&inst->ptr, from, to);
        break;
    }

    case IR_INST_STORE: {
        auto inst = container_of(base, struct StoreInst, inst);
        ir_replace_inst_value(&inst->ptr, from, to);
        ir_replace_inst_value(&inst->src, from, to);
        break;
    }

    case IR_INST_BR: {
        auto inst = container_of(base, struct BrInst, inst);
        ir_replace_inst_values(inst->block->num_params, inst->args, from, to);
        break;
    }

    case IR_INST_BRIF: {
        auto inst = container_of(base, struct BrIfInst, inst);
        ir_replace_inst_value(&inst->cond, from, to);
        ir_replace_inst_values(inst->true_block->num_params, inst->args, from, to);
        ir_replace_inst_values(inst->false_block->num_params, &inst->args[inst->true_block->num_params], from, to);
        break;
    }

    case IR_INST_SWITCH: {
        auto inst = container_of(base, struct SwitchInst, inst);
        ir_replace_inst_value(&inst->cond, from, to);
        ir_replace_inst_values(inst->default_block->num_params, inst->default_args, from, to);

        struct SwitchCase *it;
        list_for_each_entry (it, &inst->cases, node) {
            ir_replace_inst_values(it->block->num_params, it->args, from, to);
        }
        break;
    }

    case IR_INST_RETURN: {
        auto inst = container_of(base, struct ReturnInst, inst);
        ir_replace_inst_value(&inst->result, from, to);
        break;
    }

    case IR_INST_MEMCPY: {
        auto inst = container_of(base, struct MemCpyInst, inst);
        ir_replace_inst_value(&inst->dest, from, to);
        ir_replace_inst_value(&inst->src, from, to);
        ir_replace_inst_value(&inst->len, from, to);
        break;
    }

    case IR_INST_MEMSET: {
        auto inst = container_of(base, struct MemSetInst, inst);
        ir_replace_inst_value(&inst->dest, from, to);
        ir_replace_inst_value(&inst->value, from, to);
        ir_replace_inst_value(&inst->len, from, to);
        break;
    }

    case IR_INST_VA_START:
    case IR_INST_VA_END: {
        auto inst = container_of(base, struct VAInst, inst);
        ir_replace_inst_value(&inst->ptr, from, to);
        break;
    }

    case IR_INST_VA_COPY: {
        auto inst = container_of(base, struct VACopyInst, inst);
        ir_replace_inst_value(&inst->dest, from, to);
        ir_replace_inst_value(&inst->src, from, to);
        break;
    }

    case IR_INST_VA_ARG: {
        auto inst = container_of(base, struct VAArgInst, inst);
        ir_replace_inst_value(&inst->ptr, from, to);
        break;
    }

    case IR_INST_GEP: {
        auto inst = container_of(base, struct GepInst, inst);
        ir_replace_inst_value(&inst->ptr, from, to);
        ir_replace_inst_value(&inst->index, from, to);
        break;
    }

    case IR_INST_ARRAY_GEP: {
        auto inst = container_of(base, struct ArrayGepInst, inst);
        ir_replace_inst_value(&inst->ptr, from, to);
        ir_replace_inst_value(&inst->index, from, to);
        break;
    }

    case IR_INST_STRUCT_GEP: {
        auto inst = container_of(base, struct StructGepInst, inst);
        ir_replace_inst_value(&inst->ptr, from, to);
        break;
    }

    case IR_INST_PTRMASK: {
        auto inst = container_of(base, struct PtrMaskInst, inst);
        ir_replace_inst_value(&inst->ptr, from, to);
        ir_replace_inst_value(&inst->mask, from, to);
        break;
    }

    case IR_INST_CALL: {
        auto inst = container_of(base, struct CallInst, inst);
        ir_replace_inst_value(&inst->callee, from, to);
        ir_replace_inst_values(inst->signature->num_params, inst->args, from, to);
        break;
    }

    case IR_INST_OBJECT_SIZE: {
        auto inst = container_of(base, struct ObjectSizeInst, inst);
        ir_replace_inst_value(&inst->ptr, from, to);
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
        ir_replace_inst_value(&inst->lhs, from, to);
        ir_replace_inst_value(&inst->rhs, from, to);
        break;
    }

    case IR_INST_FNEG:
    case IR_INST_INEG:
    case IR_INST_BNOT:
    case IR_INST_CTLZ:
    case IR_INST_CTTZ: {
        auto inst = container_of(base, struct UnaryInst, inst);
        ir_replace_inst_value(&inst->value, from, to);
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
        ir_replace_inst_value(&inst->value, from, to);
        break;
    }

    case IR_INST_SELECT: {
        auto inst = container_of(base, struct SelectInst, inst);
        ir_replace_inst_value(&inst->cond, from, to);
        ir_replace_inst_value(&inst->true_value, from, to);
        ir_replace_inst_value(&inst->false_value, from, to);
        break;
    }

    case IR_INST_FMULADD: {
        auto inst = container_of(base, struct FMulAddInst, inst);
        ir_replace_inst_value(&inst->lhs, from, to);
        ir_replace_inst_value(&inst->mul, from, to);
        ir_replace_inst_value(&inst->add, from, to);
        break;
    }

    default:
        break;
    }
}

static void ir_builder_replace_value(struct IrBuilder *ctx, struct IrInst *from, struct IrValue *to)
{
    struct IrBlock *block;
    list_for_each_entry (block, &ctx->function->blocks, node) {
        struct IrInst *inst;
        list_for_each_entry (inst, &block->insts, node) {
            ir_replace_value(inst, from, to);
        }
    }
}

static void ir_inst_drop(struct IrBlock *block, struct IrInst *base)
{
    switch (base->kind) {
    case IR_INST_LOAD: {
        auto inst = container_of(base, struct LoadInst, inst);
        ir_value_unuse(inst->ptr);
        break;
    }

    case IR_INST_STORE: {
        auto inst = container_of(base, struct StoreInst, inst);
        ir_value_unuse(inst->ptr);
        ir_value_unuse(inst->src);
        break;
    }

    case IR_INST_BR: {
        auto inst = container_of(base, struct BrInst, inst);
        ir_values_unuse(inst->block->num_params, inst->args);
        ir_block_del_pred(inst->block, block);
        break;
    }

    case IR_INST_BRIF: {
        auto inst = container_of(base, struct BrIfInst, inst);
        ir_value_unuse(inst->cond);
        ir_values_unuse(inst->true_block->num_params, inst->args);
        ir_values_unuse(inst->false_block->num_params, &inst->args[inst->true_block->num_params]);
        ir_block_del_pred(inst->true_block, block);
        ir_block_del_pred(inst->false_block, block);
        break;
    }

    case IR_INST_SWITCH: {
        auto inst = container_of(base, struct SwitchInst, inst);
        ir_value_unuse(inst->cond);
        ir_values_unuse(inst->default_block->num_params, inst->default_args);
        ir_block_del_pred(inst->default_block, block);

        struct SwitchCase *it;
        list_for_each_entry (it, &inst->cases, node) {
            ir_values_unuse(it->block->num_params, it->args);
            ir_block_del_pred(it->block, block);
        }
        break;
    }

    case IR_INST_RETURN: {
        auto inst = container_of(base, struct ReturnInst, inst);
        ir_value_unuse(inst->result);
        break;
    }

    case IR_INST_MEMCPY: {
        auto inst = container_of(base, struct MemCpyInst, inst);
        ir_value_unuse(inst->dest);
        ir_value_unuse(inst->src);
        ir_value_unuse(inst->len);
        break;
    }

    case IR_INST_MEMSET: {
        auto inst = container_of(base, struct MemSetInst, inst);
        ir_value_unuse(inst->dest);
        ir_value_unuse(inst->value);
        ir_value_unuse(inst->len);
        break;
    }

    case IR_INST_VA_START:
    case IR_INST_VA_END: {
        auto inst = container_of(base, struct VAInst, inst);
        ir_value_unuse(inst->ptr);
        break;
    }

    case IR_INST_VA_COPY: {
        auto inst = container_of(base, struct VACopyInst, inst);
        ir_value_unuse(inst->dest);
        ir_value_unuse(inst->src);
        break;
    }

    case IR_INST_VA_ARG: {
        auto inst = container_of(base, struct VAArgInst, inst);
        ir_value_unuse(inst->ptr);
        break;
    }

    case IR_INST_GEP: {
        auto inst = container_of(base, struct GepInst, inst);
        ir_value_unuse(inst->ptr);
        ir_value_unuse(inst->index);
        break;
    }

    case IR_INST_ARRAY_GEP: {
        auto inst = container_of(base, struct ArrayGepInst, inst);
        ir_value_unuse(inst->ptr);
        ir_value_unuse(inst->index);
        break;
    }

    case IR_INST_STRUCT_GEP: {
        auto inst = container_of(base, struct StructGepInst, inst);
        ir_value_unuse(inst->ptr);
        break;
    }

    case IR_INST_PTRMASK: {
        auto inst = container_of(base, struct PtrMaskInst, inst);
        ir_value_unuse(inst->ptr);
        ir_value_unuse(inst->mask);
        break;
    }

    case IR_INST_CALL: {
        auto inst = container_of(base, struct CallInst, inst);
        ir_value_unuse(inst->callee);
        ir_values_unuse(inst->signature->num_params, inst->args);
        break;
    }

    case IR_INST_OBJECT_SIZE: {
        auto inst = container_of(base, struct ObjectSizeInst, inst);
        ir_value_unuse(inst->ptr);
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
        ir_value_unuse(inst->lhs);
        ir_value_unuse(inst->rhs);
        break;
    }

    case IR_INST_FNEG:
    case IR_INST_INEG:
    case IR_INST_BNOT:
    case IR_INST_CTLZ:
    case IR_INST_CTTZ: {
        auto inst = container_of(base, struct UnaryInst, inst);
        ir_value_unuse(inst->value);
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
        ir_value_unuse(inst->value);
        break;
    }

    case IR_INST_SELECT: {
        auto inst = container_of(base, struct SelectInst, inst);
        ir_value_unuse(inst->cond);
        ir_value_unuse(inst->true_value);
        ir_value_unuse(inst->false_value);
        break;
    }

    case IR_INST_FMULADD: {
        auto inst = container_of(base, struct FMulAddInst, inst);
        ir_value_unuse(inst->lhs);
        ir_value_unuse(inst->mul);
        ir_value_unuse(inst->add);
        break;
    }

    default:
        break;
    }
}

void ir_block_unlink(struct IrBlock *block, struct IrInst *inst)
{
    if (!list_empty(&inst->node)) {
        ir_inst_drop(block, inst);
        list_del_init(&inst->node);
    }
}

static inline bool block_terminated(struct IrBuilder *ctx)
{
    return !ctx->current;
}

static inline void ir_inst_init(struct IrBuilder *ctx, struct IrInst *new, enum IrInstKind kind)
{
    new->kind = kind;
    list_add_tail(&new->node, ctx->insert);
}

struct IrInst *ir_emit_unreachable(struct IrBuilder *ctx)
{
    if (block_terminated(ctx))
        return nullptr;

    struct IrInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, new, IR_INST_UNREACHABLE);
    ir_builder_clear(ctx);
    return new;
}

struct IrInst *ir_emit_br(struct IrBuilder *ctx, struct IrBlock *block, struct IrValue *args[])
{
    if (block_terminated(ctx))
        return nullptr;

    struct BrInst *new = arena_bump(&ctx->module->arena, struct_size(new, args, block->num_params));
    ir_inst_init(ctx, &new->inst, IR_INST_BR);
    new->block = block;
    ir_values_use(new->args, block->num_params, args);

    struct IrBlockPred *pred = ir_block_pred_new(ctx->module, ctx->current, new->args);
    list_add_tail(&pred->node, &block->preds);

    ir_builder_clear(ctx);
    return &new->inst;
}

struct IrInst *ir_emit_brif(struct IrBuilder *ctx, struct IrValue *cond, struct IrBlock *true_block,
                            struct IrBlock *false_block, struct IrValue *true_args[], struct IrValue *false_args[])
{
    if (block_terminated(ctx))
        return nullptr;

    size_t num_args = true_block->num_params + false_block->num_params;
    struct BrIfInst *new = arena_bump(&ctx->module->arena, struct_size(new, args, num_args));
    ir_inst_init(ctx, &new->inst, IR_INST_BRIF);

    new->true_block = true_block;
    new->false_block = false_block;
    ir_value_use(&new->cond, cond);
    ir_values_use(new->args, true_block->num_params, true_args);
    ir_values_use(&new->args[true_block->num_params], false_block->num_params, false_args);

    struct IrBlockPred *true_pred = ir_block_pred_new(ctx->module, ctx->current, new->args);
    if (true_block != ctx->current) {
        list_add(&true_pred->node, &true_block->preds);
    } else {
        list_add_tail(&true_pred->node, &true_block->preds);
    }

    struct IrBlockPred *false_pred = ir_block_pred_new(ctx->module, ctx->current, &new->args[true_block->num_params]);
    if (false_block != ctx->current) {
        list_add(&false_pred->node, &false_block->preds);
    } else {
        list_add_tail(&false_pred->node, &false_block->preds);
    }

    ir_builder_clear(ctx);
    return &new->inst;
}

struct IrInst *ir_emit_switch(struct IrBuilder *ctx, struct IrValue *cond, struct IrBlock *default_block,
                              struct IrValue *default_args[])
{
    if (block_terminated(ctx))
        return nullptr;

    struct SwitchInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_SWITCH);

    INIT_LIST_HEAD(&new->cases);
    new->current = ctx->current;
    new->default_block = default_block;
    new->default_args = arena_bump(&ctx->module->arena, default_block->num_params * sizeof(*new->default_args));

    ir_value_use(&new->cond, cond);
    ir_values_use(new->default_args, default_block->num_params, default_args);

    struct IrBlockPred *pred = ir_block_pred_new(ctx->module, ctx->current, new->default_args);
    list_add_tail(&pred->node, &default_block->preds);

    ir_builder_clear(ctx);
    return &new->inst;
}

void ir_switch_add_case(struct IrBuilder *ctx, struct SwitchInst *inst, struct mpi value, struct IrBlock *block,
                        struct IrValue *args[])
{
    struct SwitchCase *new = arena_bump(&ctx->module->arena, struct_size(new, args, block->num_params));
    list_add_tail(&new->node, &inst->cases);
    new->value = value;
    new->block = block;
    ir_values_use(new->args, block->num_params, args);

    struct IrBlockPred *pred = ir_block_pred_new(ctx->module, inst->current, new->args);
    list_add_tail(&pred->node, &block->preds);
}

struct IrInst *ir_emit_store(struct IrBuilder *ctx, struct IrValue *ptr, struct IrValue *value, u64 offset, u64 align)
{
    if (block_terminated(ctx))
        return nullptr;

    struct StoreInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_STORE);
    new->align = align;
    new->offset = offset;
    ir_value_use(&new->ptr, ptr);
    ir_value_use(&new->src, value);
    return &new->inst;
}

struct IrInst *ir_emit_memcpy(struct IrBuilder *ctx, struct IrValue *dest, struct IrValue *src, struct IrValue *len,
                              u64 align)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MemCpyInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_MEMCPY);
    new->align = align;
    ir_value_use(&new->src, src);
    ir_value_use(&new->dest, dest);
    ir_value_use(&new->len, len);
    return &new->inst;
}

struct IrInst *ir_emit_memset(struct IrBuilder *ctx, struct IrValue *dest, struct IrValue *value, struct IrValue *len,
                              u64 align)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MemSetInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_MEMSET);
    new->align = align;
    ir_value_use(&new->dest, dest);
    ir_value_use(&new->value, value);
    ir_value_use(&new->len, len);
    return &new->inst;
}

struct IrInst *ir_emit_return(struct IrBuilder *ctx, struct IrValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct ReturnInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_RETURN);
    ir_value_use(&new->result, value);
    ir_builder_clear(ctx);
    return &new->inst;
}

struct IrInst *ir_emit_va_start(struct IrBuilder *ctx, struct IrValue *ptr)
{
    if (block_terminated(ctx))
        return nullptr;

    struct VAInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_VA_START);
    ir_value_use(&new->ptr, ptr);
    return &new->inst;
}

struct IrInst *ir_emit_va_end(struct IrBuilder *ctx, struct IrValue *ptr)
{
    if (block_terminated(ctx))
        return nullptr;

    struct VAInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_VA_END);
    ir_value_use(&new->ptr, ptr);
    return &new->inst;
}

struct IrInst *ir_emit_va_copy(struct IrBuilder *ctx, struct IrValue *dest, struct IrValue *src)
{
    if (block_terminated(ctx))
        return nullptr;

    struct VACopyInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_VA_COPY);
    ir_value_use(&new->dest, dest);
    ir_value_use(&new->src, src);
    return &new->inst;
}

struct IrInst *ir_decay_va_copy(struct IrBuilder *ctx, struct VACopyInst *inst)
{
    struct list_head *insert = ctx->insert;
    ir_builder_move(ctx, &inst->node);

    struct target *target = ctx->module->target;
    struct IrValue *len = ir_value_iconst(ctx->module, ir_type_i64(), mpi(target->size_valist));
    struct IrInst *new = ir_emit_memcpy(ctx, inst->dest, inst->src, len, 8);
    ir_builder_move(ctx, insert);

    struct IrBlock *block = ctx->current;
    ir_block_unlink(block, &inst->inst);
    return new;
}

struct IrValue *ir_emit_va_arg(struct IrBuilder *ctx, struct IrValue *ptr, struct IrType *type)
{
    if (block_terminated(ctx))
        return nullptr;

    struct VAArgInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_VA_ARG);
    new->type = type;
    ir_value_use(&new->ptr, ptr);
    return ir_value_new(ctx->module, &new->inst, type);
}

enum SlotSystemV {
    SLOT_SYSV_NONE,
    SLOT_SYSV_GP,
    SLOT_SYSV_FP,
};

static inline bool ir_type_is_float(struct IrType *type)
{
    return type->kind == IR_TYPE_F32 || type->kind == IR_TYPE_F64 || type->kind == IR_TYPE_F80 ||
           type->kind == IR_TYPE_F128;
}

static inline bool ir_type_is_aggregate(struct IrType *type)
{
    return type->kind == IR_TYPE_ARRAY || type->kind == IR_TYPE_STRUCT;
}

static bool ir_type_classify(struct IrModule *module, struct IrType *type, size_t offset, enum SlotSystemV slots[])
{
    if (type->kind == IR_TYPE_F80)
        return false;

    if (type->kind == IR_TYPE_ARRAY) {
        auto array_ty = container_of(type, struct IrArrayType, type);
        size_t elem = ir_type_sizeof(module, array_ty->elem);

        for (size_t i = 0; i < array_ty->num_elems; i++) {
            if (!ir_type_classify(module, array_ty->elem, offset + i * elem, slots))
                return false;
        }

        return true;
    }

    if (type->kind == IR_TYPE_STRUCT) {
        auto struct_ty = container_of(type, struct IrStructType, type);

        for (size_t i = 0; i < struct_ty->num_fields; i++) {
            struct IrType *field = struct_ty->fields[i];

            size_t align = ir_type_alignof(module, field);
            offset = ALIGN(offset, align);

            if (!ir_type_classify(module, field, offset, slots))
                return false;

            offset += ir_type_sizeof(module, field);
        }

        return true;
    }

    size_t size = ir_type_sizeof(module, type);
    if (size + offset > 16)
        return false;

    size_t begin = offset / 8;
    size_t end = (offset + size - 1) / 8;

    enum SlotSystemV slot = ir_type_is_float(type) ? SLOT_SYSV_FP : SLOT_SYSV_GP;
    for (size_t i = begin; i <= end; i++) {
        if (slots[i] == SLOT_SYSV_NONE) {
            slots[i] = slot;
        } else if (slots[i] != slot) {
            return false;
        }
    }

    return true;
}

static inline struct IrValue *ir_iadd_imm(struct IrBuilder *ctx, struct IrValue *lhs, u64 rhs)
{
    struct IrValue *imm = ir_value_iconst(ctx->module, lhs->type, mpi(rhs));
    return ir_emit_iadd(ctx, lhs, imm, false);
}

static inline struct IrValue *ir_icmp_sge_imm(struct IrBuilder *ctx, struct IrValue *lhs, u64 rhs)
{
    struct IrValue *imm = ir_value_iconst(ctx->module, lhs->type, mpi(rhs));
    return ir_emit_icmp_sge(ctx, lhs, imm);
}

static inline struct IrValue *ir_icmp_sle_imm(struct IrBuilder *ctx, struct IrValue *lhs, u64 rhs)
{
    struct IrValue *imm = ir_value_iconst(ctx->module, lhs->type, mpi(rhs));
    return ir_emit_icmp_sle(ctx, lhs, imm);
}

static inline struct IrValue *ir_icmp_ule_imm(struct IrBuilder *ctx, struct IrValue *lhs, u64 rhs)
{
    struct IrValue *imm = ir_value_iconst(ctx->module, lhs->type, mpi(rhs));
    return ir_emit_icmp_ule(ctx, lhs, imm);
}

static inline struct IrValue *ir_ptradd(struct IrBuilder *ctx, struct IrValue *addr, struct IrValue *offset)
{
    return ir_emit_gep(ctx, ir_type_i8(), addr, offset, false);
}

static inline struct IrValue *ir_ptradd_imm(struct IrBuilder *ctx, struct IrValue *addr, u64 offset)
{
    struct IrValue *imm = ir_value_iconst(ctx->module, ir_type_i64(), mpi(offset));
    return ir_ptradd(ctx, addr, imm);
}

static struct IrValue *va_arg_sysv_from_memory(struct IrBuilder *ctx, struct VAArgInst *inst, size_t ty_size)
{
    struct IrType *ty_ptr = ir_type_ptr();

    struct IrValue *overflow_arg_area_ptr = ir_ptradd_imm(ctx, inst->ptr, 8);
    struct IrValue *overflow_arg_area = ir_emit_load(ctx, ty_ptr, overflow_arg_area_ptr, 0, 8);

    size_t align = ir_type_alignof(ctx->module, inst->type);
    if (align > 8) {
        overflow_arg_area = ir_ptradd_imm(ctx, overflow_arg_area, align - 1);
        struct IrValue *mask = ir_value_iconst(ctx->module, ir_type_i64(), mpi(-align));
        overflow_arg_area = ir_emit_ptrmask(ctx, overflow_arg_area, mask);
    }

    struct IrValue *next_overflow_arg_area = ir_ptradd_imm(ctx, overflow_arg_area, ty_size);
    ir_emit_store(ctx, overflow_arg_area_ptr, next_overflow_arg_area, 0, 8);
    return overflow_arg_area;
}

static struct IrValue *va_arg_sysv(struct IrBuilder *ctx, struct VAArgInst *inst)
{
    struct IrType *ty_i32 = ir_type_i32();
    struct IrType *ty_i64 = ir_type_i64();
    struct IrType *ty_f64 = ir_type_f64();
    struct IrType *ty_ptr = ir_type_ptr();

    enum SlotSystemV slots[2] = {
        SLOT_SYSV_NONE,
        SLOT_SYSV_NONE,
    };

    bool gp_first = false;
    unsigned needed_int = 0;
    unsigned needed_sse = 0;

    if (ir_type_classify(ctx->module, inst->type, 0, slots)) {
        gp_first = (slots[0] == SLOT_SYSV_GP);
        for (size_t i = 0; i < 2; i++) {
            needed_int += (slots[i] == SLOT_SYSV_GP);
            needed_sse += (slots[i] == SLOT_SYSV_FP);
        }
    }

    size_t size = ir_type_sizeof(ctx->module, inst->type);
    if (!needed_int && !needed_sse) {
        struct IrValue *addr = va_arg_sysv_from_memory(ctx, inst, size);
        if (ir_type_is_aggregate(inst->type))
            return addr;

        size_t align = ir_type_alignof(ctx->module, inst->type);
        return ir_emit_load(ctx, inst->type, addr, 0, align);
    }

    struct IrValue *b_inregs = nullptr;
    struct IrValue *gp_offset = nullptr, *gp_offset_p = nullptr;
    struct IrValue *fp_offset = nullptr, *fp_offset_p = nullptr;

    if (needed_int) {
        gp_offset_p = ir_ptradd_imm(ctx, inst->ptr, 0);
        gp_offset = ir_emit_load(ctx, ty_i32, gp_offset_p, 0, 4);
        b_inregs = ir_icmp_ule_imm(ctx, gp_offset, 48 - needed_int * 8);
    }

    if (needed_sse) {
        fp_offset_p = ir_ptradd_imm(ctx, inst->ptr, 4);
        fp_offset = ir_emit_load(ctx, ty_i32, fp_offset_p, 0, 4);
        struct IrValue *b_infp = ir_icmp_ule_imm(ctx, fp_offset, 176 - needed_sse * 16);
        b_inregs = b_inregs ? ir_emit_band(ctx, b_inregs, b_infp) : b_infp;
    }

    struct IrBlock *bb_inreg = ir_block_new(ctx, 0, nullptr);
    struct IrBlock *bb_inmem = ir_block_new(ctx, 0, nullptr);
    struct IrBlock *bb_next = ir_block_split(ctx, &inst->inst, 1, &ty_ptr);

    ir_emit_brif(ctx, b_inregs, bb_inreg, bb_inmem, nullptr, nullptr);

    ir_builder_insert(ctx, bb_inreg, bb_next);
    struct IrValue *reg_save_area = ir_emit_load(ctx, ty_ptr, inst->ptr, 16, 8);
    struct IrValue *reg_addr = nullptr;

    if (needed_int && needed_sse) {
        size_t align = ir_type_alignof(ctx->module, inst->type);
        reg_addr = ir_emit_alloca(ctx, inst->type, align);

        struct IrValue *gp_addr = ir_ptradd(ctx, reg_save_area, gp_offset);
        struct IrValue *fp_addr = ir_ptradd(ctx, reg_save_area, fp_offset);

        struct IrType *src1_ty = gp_first ? ty_i64 : ty_f64;
        struct IrType *src2_ty = gp_first ? ty_f64 : ty_i64;

        struct IrValue *src1_ptr = gp_first ? gp_addr : fp_addr;
        struct IrValue *src2_ptr = gp_first ? fp_addr : gp_addr;

        struct IrValue *src1 = ir_emit_load(ctx, src1_ty, src1_ptr, 0, 8);
        struct IrValue *dst1 = ir_ptradd_imm(ctx, reg_addr, 0);
        ir_emit_store(ctx, dst1, src1, 0, 8);

        struct IrValue *src2 = ir_emit_load(ctx, src2_ty, src2_ptr, 0, 8);
        struct IrValue *dst2 = ir_ptradd_imm(ctx, reg_addr, 8);
        ir_emit_store(ctx, dst2, src2, 0, 8);
    } else if (needed_sse == 2) {
        size_t align = ir_type_alignof(ctx->module, inst->type);
        reg_addr = ir_emit_alloca(ctx, inst->type, align);

        struct IrValue *src1_ptr = ir_ptradd(ctx, reg_save_area, fp_offset);
        struct IrValue *src2_ptr = ir_ptradd_imm(ctx, src1_ptr, 16);

        struct IrValue *src1 = ir_emit_load(ctx, ty_f64, src1_ptr, 0, 8);
        struct IrValue *dst1 = ir_ptradd_imm(ctx, reg_addr, 0);
        ir_emit_store(ctx, dst1, src1, 0, 8);

        struct IrValue *src2 = ir_emit_load(ctx, ty_f64, src2_ptr, 0, 8);
        struct IrValue *dst2 = ir_ptradd_imm(ctx, reg_addr, 8);
        ir_emit_store(ctx, dst2, src2, 0, 8);
    } else if (needed_int) {
        reg_addr = ir_ptradd(ctx, reg_save_area, gp_offset);
    } else {
        assert(needed_sse == 1);
        reg_addr = ir_ptradd(ctx, reg_save_area, fp_offset);
    }

    if (needed_int) {
        struct IrValue *next_gp = ir_iadd_imm(ctx, gp_offset, needed_int * 8);
        ir_emit_store(ctx, gp_offset_p, next_gp, 0, 4);
    }

    if (needed_sse) {
        struct IrValue *next_fp = ir_iadd_imm(ctx, fp_offset, needed_sse * 16);
        ir_emit_store(ctx, fp_offset_p, next_fp, 0, 4);
    }

    ir_emit_br(ctx, bb_next, &reg_addr);

    ir_builder_insert(ctx, bb_inmem, bb_next);
    struct IrValue *overflow_arg_area = va_arg_sysv_from_memory(ctx, inst, size);
    ir_emit_br(ctx, bb_next, &overflow_arg_area);

    ir_builder_switch(ctx, bb_next);
    ir_builder_move(ctx, &inst->node);

    auto param = list_first_entry(&bb_next->params, struct IrParamValue, node);
    struct IrValue *addr = &param->value;

    if (ir_type_is_aggregate(inst->type))
        return addr;

    size_t align = ir_type_alignof(ctx->module, inst->type);
    return ir_emit_load(ctx, inst->type, addr, 0, align);
}

static bool ir_type_is_homogeneous(struct IrType *type, struct IrType **member, size_t *num_members)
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
        auto array_ty = container_of(type, struct IrArrayType, type);
        for (size_t i = 0; i < array_ty->num_elems; i++) {
            if (!ir_type_is_homogeneous(array_ty->elem, member, num_members))
                return false;
        }

        return true;
    }

    case IR_TYPE_STRUCT: {
        auto struct_ty = container_of(type, struct IrStructType, type);
        for (size_t i = 0; i < struct_ty->num_fields; i++) {
            if (!ir_type_is_homogeneous(struct_ty->fields[i], member, num_members))
                return false;
        }

        return true;
    }

    default:
        return false;
    }
}

static struct IrValue *va_arg_aapcs64(struct IrBuilder *ctx, struct VAArgInst *inst)
{
    size_t size = ir_type_sizeof(ctx->module, inst->type);

    size_t num_member = 0;
    struct IrType *member = nullptr;

    bool is_fpr = ir_type_is_homogeneous(inst->type, &member, &num_member);
    bool is_hfa = is_fpr && ir_type_is_aggregate(inst->type);

    struct IrType *ty_i32 = ir_type_i32();
    struct IrType *ty_ptr = ir_type_ptr();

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

    struct IrBlock *bb_reg_step = ir_block_new(ctx, 0, nullptr);
    struct IrBlock *bb_register = ir_block_new(ctx, 0, nullptr);
    struct IrBlock *bb_overflow = ir_block_new(ctx, 0, nullptr);
    struct IrBlock *bb_next = ir_block_split(ctx, &inst->inst, 1, &ty_ptr);

    struct IrValue *reg_offs_ptr = ir_ptradd_imm(ctx, inst->ptr, reg_offs_offset);
    struct IrValue *reg_offs = ir_emit_load(ctx, ty_i32, reg_offs_ptr, 0, 4);
    struct IrValue *b_overflow = ir_icmp_sge_imm(ctx, reg_offs, 0);
    ir_emit_brif(ctx, b_overflow, bb_overflow, bb_reg_step, nullptr, nullptr);

    ir_builder_insert(ctx, bb_reg_step, bb_next);
    struct IrValue *next_reg_offs = ir_iadd_imm(ctx, reg_offs, reg_step);
    ir_emit_store(ctx, reg_offs_ptr, next_reg_offs, 0, 4);
    struct IrValue *b_register = ir_icmp_sle_imm(ctx, next_reg_offs, 0);
    ir_emit_brif(ctx, b_register, bb_register, bb_overflow, nullptr, nullptr);

    ir_builder_insert(ctx, bb_register, bb_next);
    struct IrValue *reg_top = ir_emit_load(ctx, ty_ptr, inst->ptr, reg_top_offset, 8);
    struct IrValue *register_addr = ir_ptradd(ctx, reg_top, reg_offs);

    if (is_hfa && num_member > 1) {
        size_t member_size = ir_type_sizeof(ctx->module, member);
        struct IrArrayType *array_ty = ir_type_array(ctx->module, num_member, member);
        struct IrValue *addr = ir_emit_alloca(ctx, &array_ty->type, ir_type_alignof(ctx->module, inst->type));

        for (size_t i = 0; i < num_member; i++) {
            struct IrValue *src = ir_ptradd_imm(ctx, register_addr, i * 16);
            struct IrValue *dst = ir_ptradd_imm(ctx, addr, i * member_size);
            struct IrValue *value = ir_emit_load(ctx, member, src, 0, ir_type_alignof(ctx->module, member));
            ir_emit_store(ctx, dst, value, 0, ir_type_alignof(ctx->module, member));
        }

        ir_emit_br(ctx, bb_next, &addr);
    } else {
        ir_emit_br(ctx, bb_next, &register_addr);
    }

    ir_builder_insert(ctx, bb_overflow, bb_next);
    struct IrValue *stack_ptr = ir_ptradd_imm(ctx, inst->ptr, 0);
    struct IrValue *stack = ir_emit_load(ctx, ty_ptr, stack_ptr, 0, 8);
    struct IrValue *next_stack = ir_ptradd_imm(ctx, stack, ALIGN(size, 8));
    ir_emit_store(ctx, stack_ptr, next_stack, 0, 8);
    ir_emit_br(ctx, bb_next, &stack);

    ir_builder_switch(ctx, bb_next);
    ir_builder_move(ctx, &inst->node);

    auto param = list_first_entry(&bb_next->params, struct IrParamValue, node);
    struct IrValue *addr = &param->value;

    if (ir_type_is_aggregate(inst->type)) {
        if (is_hfa || size <= 16)
            return addr;

        return ir_emit_load(ctx, ty_ptr, addr, 0, 8);
    }

    size_t align = ir_type_alignof(ctx->module, inst->type);
    return ir_emit_load(ctx, inst->type, addr, 0, align);
}

static struct IrValue *va_arg_apple_aapcs64(struct IrBuilder *ctx, struct VAArgInst *inst)
{
    size_t size = ir_type_sizeof(ctx->module, inst->type);
    struct IrValue *stack = ir_emit_load(ctx, ir_type_ptr(), inst->ptr, 0, 8);

    struct IrValue *ap_next;
    if (size > 16) {
        ap_next = ir_ptradd_imm(ctx, stack, 8);
    } else {
        size_t align = ALIGN(size, 8);
        ap_next = ir_ptradd_imm(ctx, stack, align);
    }

    ir_emit_store(ctx, inst->ptr, ap_next, 0, 8);

    if (ir_type_is_aggregate(inst->type)) {
        if (size <= 16)
            return stack;

        return ir_emit_load(ctx, ir_type_ptr(), stack, 0, 8);
    }

    size_t align = ir_type_alignof(ctx->module, inst->type);
    return ir_emit_load(ctx, inst->type, stack, 0, align);
}

struct IrInst *ir_decay_va_arg(struct IrBuilder *ctx, struct VAArgInst *inst)
{
    struct target *target = ctx->module->target;
    auto prev = list_prev_entry(&inst->inst, node);

    struct list_head *insert = ctx->insert;
    ir_builder_move(ctx, &inst->node);

    struct IrValue *result;
    if (target_apple_aarch64(target)) {
        result = va_arg_apple_aapcs64(ctx, inst);
    } else if (target_aarch64(target)) {
        result = va_arg_aapcs64(ctx, inst);
    } else {
        result = va_arg_sysv(ctx, inst);
    }

    ir_builder_replace_value(ctx, &inst->inst, result);
    ir_block_unlink(ctx->current, &inst->inst);

    ir_builder_move(ctx, insert);
    return list_next_entry(prev, node);
}

struct IrValue *ir_emit_alloca(struct IrBuilder *ctx, struct IrType *type, u64 align)
{
    if (block_terminated(ctx))
        return nullptr;

    struct AllocaInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_ALLOCA);
    new->align = align;
    new->mem_type = type;
    return ir_value_new(ctx->module, &new->inst, ir_type_ptr());
}

struct IrValue *ir_emit_load(struct IrBuilder *ctx, struct IrType *type, struct IrValue *ptr, u64 offset, u64 align)
{
    if (block_terminated(ctx))
        return nullptr;

    struct LoadInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_LOAD);
    new->type = type;
    new->align = align;
    new->offset = offset;
    ir_value_use(&new->ptr, ptr);
    return ir_value_new(ctx->module, &new->inst, type);
}

struct IrValue *ir_emit_gep(struct IrBuilder *ctx, struct IrType *type, struct IrValue *ptr, struct IrValue *index,
                            bool nuw)
{
    if (block_terminated(ctx))
        return nullptr;

    struct GepInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_GEP);
    new->nuw = nuw;
    new->type = type;
    ir_value_use(&new->ptr, ptr);
    ir_value_use(&new->index, index);
    return ir_value_new(ctx->module, &new->inst, ir_type_ptr());
}

struct IrValue *ir_emit_array_gep(struct IrBuilder *ctx, struct IrArrayType *type, struct IrValue *ptr,
                                  struct IrValue *index, bool nuw)
{
    if (block_terminated(ctx))
        return nullptr;

    struct ArrayGepInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_ARRAY_GEP);
    new->nuw = nuw;
    new->type = type;
    ir_value_use(&new->ptr, ptr);
    ir_value_use(&new->index, index);
    return ir_value_new(ctx->module, &new->inst, ir_type_ptr());
}

struct IrValue *ir_emit_struct_gep(struct IrBuilder *ctx, struct IrStructType *type, struct IrValue *ptr, u64 index,
                                   bool nuw)
{
    if (block_terminated(ctx))
        return nullptr;

    struct StructGepInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_STRUCT_GEP);
    new->nuw = nuw;
    new->type = type;
    new->index = index;
    ir_value_use(&new->ptr, ptr);
    return ir_value_new(ctx->module, &new->inst, ir_type_ptr());
}

static struct IrValue *ir_unary(struct IrBuilder *ctx, enum IrInstKind kind, struct IrValue *value, bool nsw)
{
    if (block_terminated(ctx))
        return nullptr;

    struct UnaryInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, kind);
    new->nsw = nsw;
    ir_value_use(&new->value, value);
    return ir_value_new(ctx->module, &new->inst, value->type);
}

struct IrValue *ir_emit_bnot(struct IrBuilder *ctx, struct IrValue *value)
{
    return ir_unary(ctx, IR_INST_BNOT, value, false);
}

struct IrValue *ir_emit_fneg(struct IrBuilder *ctx, struct IrValue *value)
{
    return ir_unary(ctx, IR_INST_FNEG, value, false);
}

struct IrValue *ir_emit_ineg(struct IrBuilder *ctx, struct IrValue *value, bool nsw)
{
    return ir_unary(ctx, IR_INST_INEG, value, nsw);
}

struct IrValue *ir_emit_ctlz(struct IrBuilder *ctx, struct IrValue *value)
{
    return ir_unary(ctx, IR_INST_CTLZ, value, false);
}

struct IrValue *ir_emit_cttz(struct IrBuilder *ctx, struct IrValue *value)
{
    return ir_unary(ctx, IR_INST_CTTZ, value, false);
}

static struct IrValue *ir_binary(struct IrBuilder *ctx, enum IrInstKind kind, struct IrType *type, struct IrValue *lhs,
                                 struct IrValue *rhs, bool nsw)
{
    if (block_terminated(ctx))
        return nullptr;

    struct BinaryInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, kind);
    new->nsw = nsw;
    ir_value_use(&new->lhs, lhs);
    ir_value_use(&new->rhs, rhs);
    return ir_value_new(ctx->module, &new->inst, type);
}

struct IrValue *ir_emit_fadd(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_FADD, lhs->type, lhs, rhs, false);
}

struct IrValue *ir_emit_fsub(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_FSUB, lhs->type, lhs, rhs, false);
}

struct IrValue *ir_emit_fmul(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_FMUL, lhs->type, lhs, rhs, false);
}

struct IrValue *ir_emit_fdiv(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_FDIV, lhs->type, lhs, rhs, false);
}

struct IrValue *ir_emit_iadd(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs, bool nsw)
{
    return ir_binary(ctx, IR_INST_IADD, lhs->type, lhs, rhs, nsw);
}

struct IrValue *ir_emit_isub(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs, bool nsw)
{
    return ir_binary(ctx, IR_INST_ISUB, lhs->type, lhs, rhs, nsw);
}

struct IrValue *ir_emit_imul(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs, bool nsw)
{
    return ir_binary(ctx, IR_INST_IMUL, lhs->type, lhs, rhs, nsw);
}

struct IrValue *ir_emit_sdiv(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs, bool exact)
{
    return ir_binary(ctx, IR_INST_SDIV, lhs->type, lhs, rhs, exact);
}

struct IrValue *ir_emit_udiv(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs, bool exact)
{
    return ir_binary(ctx, IR_INST_UDIV, lhs->type, lhs, rhs, exact);
}

struct IrValue *ir_emit_srem(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_SREM, lhs->type, lhs, rhs, false);
}

struct IrValue *ir_emit_urem(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_UREM, lhs->type, lhs, rhs, false);
}

struct IrValue *ir_emit_band(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_AND, lhs->type, lhs, rhs, false);
}

struct IrValue *ir_emit_bor(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs, bool disjoint)
{
    return ir_binary(ctx, IR_INST_OR, lhs->type, lhs, rhs, disjoint);
}

struct IrValue *ir_emit_bxor(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_XOR, lhs->type, lhs, rhs, false);
}

struct IrValue *ir_emit_ishl(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs, bool nsw)
{
    return ir_binary(ctx, IR_INST_SHL, lhs->type, lhs, rhs, nsw);
}

struct IrValue *ir_emit_ushr(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs, bool exact)
{
    return ir_binary(ctx, IR_INST_LSHR, lhs->type, lhs, rhs, exact);
}

struct IrValue *ir_emit_sshr(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs, bool exact)
{
    return ir_binary(ctx, IR_INST_ASHR, lhs->type, lhs, rhs, exact);
}

struct IrValue *ir_emit_fcmp_eq(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_FCMP_OEQ, ir_type_i1(), lhs, rhs, false);
}

struct IrValue *ir_emit_fcmp_ne(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_FCMP_ONE, ir_type_i1(), lhs, rhs, false);
}

struct IrValue *ir_emit_fcmp_gt(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_FCMP_OGT, ir_type_i1(), lhs, rhs, false);
}

struct IrValue *ir_emit_fcmp_ge(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_FCMP_OGE, ir_type_i1(), lhs, rhs, false);
}

struct IrValue *ir_emit_fcmp_lt(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_FCMP_OLT, ir_type_i1(), lhs, rhs, false);
}

struct IrValue *ir_emit_fcmp_le(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_FCMP_OLE, ir_type_i1(), lhs, rhs, false);
}

struct IrValue *ir_emit_fcmp_ueq(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_FCMP_UEQ, ir_type_i1(), lhs, rhs, false);
}

struct IrValue *ir_emit_fcmp_une(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_FCMP_UNE, ir_type_i1(), lhs, rhs, false);
}

struct IrValue *ir_emit_fcmp_ugt(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_FCMP_UGT, ir_type_i1(), lhs, rhs, false);
}

struct IrValue *ir_emit_fcmp_uge(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_FCMP_UGE, ir_type_i1(), lhs, rhs, false);
}

struct IrValue *ir_emit_fcmp_ult(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_FCMP_ULT, ir_type_i1(), lhs, rhs, false);
}

struct IrValue *ir_emit_fcmp_ule(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_FCMP_ULE, ir_type_i1(), lhs, rhs, false);
}

struct IrValue *ir_emit_icmp_eq(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_ICMP_EQ, ir_type_i1(), lhs, rhs, false);
}

struct IrValue *ir_emit_icmp_ne(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_ICMP_NE, ir_type_i1(), lhs, rhs, false);
}

struct IrValue *ir_emit_icmp_sgt(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_ICMP_SGT, ir_type_i1(), lhs, rhs, false);
}

struct IrValue *ir_emit_icmp_sge(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_ICMP_SGE, ir_type_i1(), lhs, rhs, false);
}

struct IrValue *ir_emit_icmp_slt(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_ICMP_SLT, ir_type_i1(), lhs, rhs, false);
}

struct IrValue *ir_emit_icmp_sle(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_ICMP_SLE, ir_type_i1(), lhs, rhs, false);
}

struct IrValue *ir_emit_icmp_ugt(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_ICMP_UGT, ir_type_i1(), lhs, rhs, false);
}

struct IrValue *ir_emit_icmp_uge(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_ICMP_UGE, ir_type_i1(), lhs, rhs, false);
}

struct IrValue *ir_emit_icmp_ult(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_ICMP_ULT, ir_type_i1(), lhs, rhs, false);
}

struct IrValue *ir_emit_icmp_ule(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs)
{
    return ir_binary(ctx, IR_INST_ICMP_ULE, ir_type_i1(), lhs, rhs, false);
}

static struct IrValue *ir_cast(struct IrBuilder *ctx, enum IrInstKind kind, struct IrValue *from, struct IrType *to,
                               bool nsw)
{
    if (block_terminated(ctx))
        return nullptr;

    struct CastInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, kind);
    new->type = to;
    new->nsw = nsw;
    ir_value_use(&new->value, from);
    return ir_value_new(ctx->module, &new->inst, to);
}

struct IrValue *ir_emit_ireduce(struct IrBuilder *ctx, struct IrValue *from, struct IrType *to, bool nsw)
{
    return ir_cast(ctx, IR_INST_IREDUCE, from, to, nsw);
}

struct IrValue *ir_emit_sextend(struct IrBuilder *ctx, struct IrValue *from, struct IrType *to)
{
    return ir_cast(ctx, IR_INST_SEXTEND, from, to, false);
}

struct IrValue *ir_emit_uextend(struct IrBuilder *ctx, struct IrValue *from, struct IrType *to)
{
    return ir_cast(ctx, IR_INST_UEXTEND, from, to, false);
}

struct IrValue *ir_emit_fcvt_from_sint(struct IrBuilder *ctx, struct IrValue *from, struct IrType *to)
{
    return ir_cast(ctx, IR_INST_FCVT_FROM_SINT, from, to, false);
}

struct IrValue *ir_emit_fcvt_from_uint(struct IrBuilder *ctx, struct IrValue *from, struct IrType *to)
{
    return ir_cast(ctx, IR_INST_FCVT_FROM_UINT, from, to, false);
}

struct IrValue *ir_emit_fcvt_to_sint(struct IrBuilder *ctx, struct IrValue *from, struct IrType *to)
{
    return ir_cast(ctx, IR_INST_FCVT_TO_SINT, from, to, false);
}

struct IrValue *ir_emit_fcvt_to_uint(struct IrBuilder *ctx, struct IrValue *from, struct IrType *to)
{
    return ir_cast(ctx, IR_INST_FCVT_TO_UINT, from, to, false);
}

struct IrValue *ir_emit_fpromote(struct IrBuilder *ctx, struct IrValue *from, struct IrType *to)
{
    return ir_cast(ctx, IR_INST_FPROMOTE, from, to, false);
}

struct IrValue *ir_emit_fdemote(struct IrBuilder *ctx, struct IrValue *from, struct IrType *to)
{
    return ir_cast(ctx, IR_INST_FDEMOTE, from, to, false);
}

struct IrValue *ir_emit_reinterpret(struct IrBuilder *ctx, struct IrValue *from, struct IrType *to)
{
    return ir_cast(ctx, IR_INST_REINTERPRET, from, to, false);
}

struct IrValue *ir_emit_ptr_to_int(struct IrBuilder *ctx, struct IrValue *from, struct IrType *to)
{
    return ir_cast(ctx, IR_INST_PTR_TO_INT, from, to, false);
}

struct IrValue *ir_emit_int_to_ptr(struct IrBuilder *ctx, struct IrValue *from)
{
    return ir_cast(ctx, IR_INST_INT_TO_PTR, from, ir_type_ptr(), false);
}

struct IrValue *ir_emit_call(struct IrBuilder *ctx, struct IrSignature *signature, struct IrValue *callee,
                             struct IrValue *args[])
{
    if (block_terminated(ctx))
        return nullptr;

    size_t num_args = signature->num_params;
    struct CallInst *new = arena_bump(&ctx->module->arena, struct_size(new, args, num_args));
    ir_inst_init(ctx, &new->inst, IR_INST_CALL);
    new->signature = signature;
    ir_value_use(&new->callee, callee);
    ir_values_use(new->args, num_args, args);
    return ir_value_new(ctx->module, &new->inst, signature->return_ty);
}

struct IrValue *ir_emit_object_size(struct IrBuilder *ctx, struct IrValue *ptr, bool min, bool null_unknown,
                                    bool dynamic)
{
    if (block_terminated(ctx))
        return nullptr;

    struct ObjectSizeInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_OBJECT_SIZE);
    new->min = min;
    new->null_unknown = null_unknown;
    new->dynamic = dynamic;
    ir_value_use(&new->ptr, ptr);
    return ir_value_new(ctx->module, &new->inst, ir_type_i64());
}

struct IrValue *ir_emit_select(struct IrBuilder *ctx, struct IrValue *cond, struct IrValue *lhs, struct IrValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct SelectInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_SELECT);
    ir_value_use(&new->cond, cond);
    ir_value_use(&new->true_value, lhs);
    ir_value_use(&new->false_value, rhs);
    return ir_value_new(ctx->module, &new->inst, lhs->type);
}

struct IrValue *ir_emit_ptrmask(struct IrBuilder *ctx, struct IrValue *ptr, struct IrValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct PtrMaskInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_PTRMASK);
    ir_value_use(&new->ptr, ptr);
    ir_value_use(&new->mask, value);
    return ir_value_new(ctx->module, &new->inst, ir_type_ptr());
}

struct IrValue *ir_emit_fmuladd(struct IrBuilder *ctx, struct IrValue *value, struct IrValue *mul, struct IrValue *add)
{
    if (block_terminated(ctx))
        return nullptr;

    struct FMulAddInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_FMULADD);
    ir_value_use(&new->lhs, value);
    ir_value_use(&new->mul, mul);
    ir_value_use(&new->add, add);
    return ir_value_new(ctx->module, &new->inst, value->type);
}
