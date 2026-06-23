#include "ir.h"
#include "target.h"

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
    arena_free(&ctx->arena);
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

static inline size_t max(size_t a, size_t b)
{
    return a > b ? a : b;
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
            size = aligned(size + ir_type_sizeof(ctx, field), ir_type_alignof(ctx, field));
        }
        return aligned(size, ir_type_alignof(ctx, type));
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
    struct IrStructType *new = arena_bump(&ctx->arena, sizeof *new + num_fields * sizeof(*new->fields));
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
                                  enum IrLinkageKind linkage, bool is_const)
{
    struct IrGlobal *new = arena_bump(&ctx->arena, sizeof *new);
    new->name = arena_strdup(&ctx->arena, name);
    new->type = type;
    new->init = init;
    new->linkage = linkage;
    new->is_const = is_const;
    list_add_tail(&new->node, &ctx->globals);
    return new;
}

struct IrFunction *ir_module_function(struct IrModule *ctx, struct IrSignature *signature, const char *name,
                                      enum IrLinkageKind linkage)
{
    struct IrFunction *new = arena_bump(&ctx->arena, sizeof *new);
    new->name = arena_strdup(&ctx->arena, name);
    new->linkage = linkage;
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
    struct IrArrayValue *new = arena_bump(&ctx->arena, sizeof *new + type->num_elems * sizeof(*new->elems));
    ir_value_init(&new->value, IR_VALUE_ARRAY, &type->type);
    memcpy(new->elems, elems, type->num_elems * sizeof(*new->elems));
    return &new->value;
}

struct IrValue *ir_value_struct(struct IrModule *ctx, struct IrStructType *type, struct IrValue *fields[])
{
    struct IrStructValue *new = arena_bump(&ctx->arena, sizeof *new + type->num_fields * sizeof(*new->fields));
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
        break;
    }

    case IR_INST_MEMSET: {
        auto inst = container_of(base, struct MemSetInst, inst);
        ir_value_unuse(inst->dest);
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
    case IR_INST_BNOT: {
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

    struct BrInst *new = arena_bump(&ctx->module->arena, sizeof *new + block->num_params * sizeof(*new->args));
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
    struct BrIfInst *new = arena_bump(&ctx->module->arena, sizeof *new + num_args * sizeof(*new->args));
    ir_inst_init(ctx, &new->inst, IR_INST_BRIF);

    new->true_block = true_block;
    new->false_block = false_block;
    ir_value_use(&new->cond, cond);
    ir_values_use(new->args, true_block->num_params, true_args);
    ir_values_use(&new->args[true_block->num_params], false_block->num_params, false_args);

    struct IrBlockPred *true_pred = ir_block_pred_new(ctx->module, ctx->current, new->args);
    list_add(&true_pred->node, &true_block->preds);

    struct IrBlockPred *false_pred = ir_block_pred_new(ctx->module, ctx->current, &new->args[true_block->num_params]);
    list_add(&false_pred->node, &false_block->preds);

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
    struct SwitchCase *new = arena_bump(&ctx->module->arena, sizeof *new + block->num_params * sizeof(*new->args));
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

struct IrInst *ir_emit_memcpy(struct IrBuilder *ctx, struct IrValue *dest, struct IrValue *src, u64 len, u64 align)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MemCpyInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_MEMCPY);
    new->len = len;
    new->align = align;
    ir_value_use(&new->src, src);
    ir_value_use(&new->dest, dest);
    return &new->inst;
}

struct IrInst *ir_emit_memset(struct IrBuilder *ctx, struct IrValue *dest, u8 value, u64 len, u64 align)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MemSetInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_MEMSET);
    new->len = len;
    new->align = align;
    new->value = value;
    ir_value_use(&new->dest, dest);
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
    struct IrInst *new = ir_emit_memcpy(ctx, inst->dest, inst->src, target->size_valist, 8);
    ir_builder_move(ctx, insert);

    struct IrBlock *block = ctx->current;
    ir_block_unlink(block, &inst->inst);
    return new;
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

struct IrValue *ir_emit_bnot(struct IrBuilder *ctx, struct IrValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct UnaryInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_BNOT);
    new->nsw = false;
    ir_value_use(&new->value, value);
    return ir_value_new(ctx->module, &new->inst, value->type);
}

struct IrValue *ir_emit_fneg(struct IrBuilder *ctx, struct IrValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct UnaryInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_FNEG);
    new->nsw = false;
    ir_value_use(&new->value, value);
    return ir_value_new(ctx->module, &new->inst, value->type);
}

struct IrValue *ir_emit_ineg(struct IrBuilder *ctx, struct IrValue *value, bool nsw)
{
    if (block_terminated(ctx))
        return nullptr;

    struct UnaryInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    ir_inst_init(ctx, &new->inst, IR_INST_INEG);
    new->nsw = nsw;
    ir_value_use(&new->value, value);
    return ir_value_new(ctx->module, &new->inst, value->type);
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
    struct CallInst *new = arena_bump(&ctx->module->arena, sizeof *new + num_args * sizeof(*new->args));
    ir_inst_init(ctx, &new->inst, IR_INST_CALL);
    new->signature = signature;
    ir_value_use(&new->callee, callee);
    ir_values_use(new->args, num_args, args);
    return ir_value_new(ctx->module, &new->inst, signature->return_ty);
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
