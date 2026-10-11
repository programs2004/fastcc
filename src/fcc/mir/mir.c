#include "mir.h"
#include "mps.h"
#include "target.h"

#include "align.h"
#include "ilog2.h"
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
    static struct MirIntegerType type = {.kind = MIR_TYPE_INTEGER, .bits = 1};
    return &type.type;
}

struct MirType *mir_type_i8(void)
{
    static struct MirIntegerType type = {.kind = MIR_TYPE_INTEGER, .bits = 8};
    return &type.type;
}

struct MirType *mir_type_i16(void)
{
    static struct MirIntegerType type = {.kind = MIR_TYPE_INTEGER, .bits = 16};
    return &type.type;
}

struct MirType *mir_type_i32(void)
{
    static struct MirIntegerType type = {.kind = MIR_TYPE_INTEGER, .bits = 32};
    return &type.type;
}

struct MirType *mir_type_i64(void)
{
    static struct MirIntegerType type = {.kind = MIR_TYPE_INTEGER, .bits = 64};
    return &type.type;
}

struct MirType *mir_type_i128(void)
{
    static struct MirIntegerType type = {.kind = MIR_TYPE_INTEGER, .bits = 128};
    return &type.type;
}

struct MirIntegerType *mir_type_integer(struct MirModule *ctx, size_t bits)
{
    struct MirIntegerType *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = MIR_TYPE_INTEGER;
    new->bits = bits;
    return new;
}

struct MirType *mir_type_f16(void)
{
    static struct MirType ty_f16 = {.kind = MIR_TYPE_F16};
    return &ty_f16;
}

struct MirType *mir_type_f32(void)
{
    static struct MirType ty_f32 = {.kind = MIR_TYPE_F32};
    return &ty_f32;
}

struct MirType *mir_type_f64(void)
{
    static struct MirType ty_f64 = {.kind = MIR_TYPE_F64};
    return &ty_f64;
}

struct MirType *mir_type_f80(void)
{
    static struct MirType ty_f80 = {.kind = MIR_TYPE_F80};
    return &ty_f80;
}

struct MirType *mir_type_f128(void)
{
    static struct MirType ty_f128 = {.kind = MIR_TYPE_F128};
    return &ty_f128;
}

struct MirType *mir_type_ptr(void)
{
    static struct MirType ty_ptr = {.kind = MIR_TYPE_PTR};
    return &ty_ptr;
}

size_t mir_type_sizeof(struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_INTEGER: {
        auto derived = container_of(type, struct MirIntegerType, type);
        return ALIGN((derived->bits + 7) / 8, mir_type_alignof(type));
    }

    case MIR_TYPE_F16:
        return 2;

    case MIR_TYPE_F32:
        return 4;

    case MIR_TYPE_F64:
    case MIR_TYPE_PTR:
    case MIR_TYPE_FUNCTION:
        return 8;

    case MIR_TYPE_F80:
    case MIR_TYPE_F128:
        return 16;

    case MIR_TYPE_ARRAY: {
        auto derived = container_of(type, struct MirArrayType, type);
        return derived->num_elems * mir_type_sizeof(derived->elem);
    }

    case MIR_TYPE_STRUCT: {
        auto derived = container_of(type, struct MirStructType, type);

        size_t size = 0;
        for (size_t i = 0; i < derived->num_fields; i++) {
            struct MirType *field = derived->fields[i];
            if (!derived->packed) {
                size_t alignment = mir_type_alignof(field);
                size = ALIGN(size, alignment);
            }

            size += mir_type_sizeof(field);
        }

        if (!derived->packed) {
            size_t alignment = mir_type_alignof(type);
            size = ALIGN(size, alignment);
        }

        return size;
    }

    case MIR_TYPE_VECTOR: {
        auto derived = container_of(type, struct MirVectorType, type);
        return derived->num_elems * mir_type_sizeof(derived->elem);
    }

    default:
        unreachable();
    }
}

size_t mir_type_alignof(struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_INTEGER: {
        auto derived = container_of(type, struct MirIntegerType, type);
        size_t size = (derived->bits + 7) / 8;
        size_t alignment = roundup_pow_of_two(size);
        return min(alignment, zu(16));
    }

    case MIR_TYPE_F16:
        return 2;

    case MIR_TYPE_F32:
        return 4;

    case MIR_TYPE_F64:
    case MIR_TYPE_PTR:
    case MIR_TYPE_FUNCTION:
        return 8;

    case MIR_TYPE_F80:
    case MIR_TYPE_F128:
        return 16;

    case MIR_TYPE_ARRAY: {
        auto derived = container_of(type, struct MirArrayType, type);
        return mir_type_alignof(derived->elem);
    }

    case MIR_TYPE_STRUCT: {
        auto derived = container_of(type, struct MirStructType, type);
        if (derived->packed)
            return 1;

        size_t align = 1;
        for (size_t i = 0; i < derived->num_fields; i++) {
            size_t field = mir_type_alignof(derived->fields[i]);
            align = max(align, field);
        }

        return align;
    }

    case MIR_TYPE_VECTOR:
        return mir_type_sizeof(type);

    default:
        unreachable();
    }
}

bool mir_type_equal(struct MirType *a, struct MirType *b)
{
    if (a->kind != b->kind)
        return false;

    switch (a->kind) {
    case MIR_TYPE_INTEGER: {
        auto t1 = container_of(a, struct MirIntegerType, type);
        auto t2 = container_of(b, struct MirIntegerType, type);
        return t1->bits == t2->bits;
    }

    case MIR_TYPE_FUNCTION: {
        auto t1 = container_of(a, struct MirFunctionType, type);
        auto t2 = container_of(b, struct MirFunctionType, type);

        if (t1->variadic != t2->variadic || t1->num_params != t2->num_params || t1->result.kind != t2->result.kind)
            return false;

        if (t1->result.type && !t2->result.type)
            return false;

        if (!t1->result.type && t2->result.type)
            return false;

        if ((t1->result.type && t2->result.type) && !mir_type_equal(t1->result.type, t2->result.type))
            return false;

        for (size_t i = 0; i < t1->num_params; i++) {
            if (t1->params[i].kind != t2->params[i].kind || !mir_type_equal(t1->params[i].type, t2->params[i].type))
                return false;
        }

        return true;
    }

    case MIR_TYPE_ARRAY: {
        auto t1 = container_of(a, struct MirArrayType, type);
        auto t2 = container_of(b, struct MirArrayType, type);
        return t1->num_elems == t2->num_elems && mir_type_equal(t1->elem, t2->elem);
    }

    case MIR_TYPE_STRUCT: {
        auto t1 = container_of(a, struct MirStructType, type);
        auto t2 = container_of(b, struct MirStructType, type);
        if (t1->packed != t2->packed || t1->num_fields != t2->num_fields)
            return false;

        for (size_t i = 0; i < t1->num_fields; i++) {
            if (!mir_type_equal(t1->fields[i], t2->fields[i]))
                return false;
        }

        return true;
    }

    case MIR_TYPE_VECTOR: {
        auto t1 = container_of(a, struct MirVectorType, type);
        auto t2 = container_of(b, struct MirVectorType, type);
        return t1->num_elems == t2->num_elems && mir_type_equal(t1->elem, t2->elem);
    }

    default:
        return true;
    }
}

struct MirArrayType *mir_type_array(struct MirModule *ctx, struct MirType *elem, size_t num_elems)
{
    struct MirArrayType *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = MIR_TYPE_ARRAY;
    new->elem = elem;
    new->num_elems = num_elems;
    return new;
}

struct MirStructType *mir_type_struct(struct MirModule *ctx, struct MirType *fields[], size_t num_fields, bool packed)
{
    struct MirStructType *new = arena_bump(&ctx->arena, struct_size(new, fields, num_fields));
    new->kind = MIR_TYPE_STRUCT;
    new->packed = packed;
    new->num_fields = num_fields;
    memcpy(new->fields, fields, num_fields * sizeof(*new->fields));
    return new;
}

struct MirVectorType *mir_type_vector(struct MirModule *ctx, struct MirType *elem, size_t num_elems)
{
    struct MirVectorType *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = MIR_TYPE_VECTOR;
    new->elem = elem;
    new->num_elems = num_elems;
    return new;
}

struct MirAbiType mir_abi_type(struct MirType *type)
{
    return (struct MirAbiType){type, MIR_ABI_NONE};
}

struct MirAbiType mir_abi_type_sext(struct MirType *type)
{
    return (struct MirAbiType){type, MIR_ABI_SEXT};
}

struct MirAbiType mir_abi_type_uext(struct MirType *type)
{
    return (struct MirAbiType){type, MIR_ABI_UEXT};
}

struct MirAbiType mir_abi_type_sret(struct MirType *type)
{
    return (struct MirAbiType){type, MIR_ABI_SRET};
}

struct MirAbiType mir_abi_type_byval(struct MirType *type)
{
    return (struct MirAbiType){type, MIR_ABI_BYVAL};
}

struct MirFunctionType *mir_type_function(struct MirModule *ctx, struct MirAbiType result, struct MirAbiType params[],
                                          size_t num_params, bool variadic)
{
    struct MirFunctionType *new = arena_bump(&ctx->arena, struct_size(new, params, num_params));
    new->kind = MIR_TYPE_FUNCTION;
    new->result = result;
    new->variadic = variadic;
    new->num_params = num_params;
    memcpy(new->params, params, num_params * sizeof *params);
    return new;
}

struct MirSymbol *mir_symbol_new(struct MirModule *ctx, struct MirType *type, enum MirLinkageKind linkage,
                                 const char *name, bool mangling)
{
    struct MirSymbol *new = arena_bump(&ctx->arena, sizeof *new);
    new->name = arena_strdup(&ctx->arena, name);
    new->type = type;
    new->linkage = linkage;
    new->mangling = mangling;
    return new;
}

struct MirGlobal *mir_module_global(struct MirModule *ctx, struct MirSymbol *symbol, struct MirValue *init,
                                    size_t alignment, bool constant, bool unnamed_addr)
{
    struct MirGlobal *new = arena_bump(&ctx->arena, sizeof *new);
    new->init = init;
    new->symbol = symbol;
    new->constant = constant;
    new->alignment = alignment;
    new->unnamed_addr = unnamed_addr;
    list_add_tail(&new->node, &ctx->globals);
    return new;
}

struct MirFunction *mir_module_function(struct MirModule *ctx, struct MirSymbol *symbol, bool always_inline)
{
    struct MirFunction *new = arena_bump(&ctx->arena, sizeof *new);
    new->symbol = symbol;
    new->always_inline = always_inline;
    INIT_LIST_HEAD(&new->blocks);
    INIT_LIST_HEAD(&new->params);
    list_add_tail(&new->node, &ctx->functions);
    return new;
}

bool mir_value_is_zero(struct MirValue *value)
{
    switch (value->kind) {
    case MIR_VALUE_POISON:
        return false;

    case MIR_VALUE_FCONST: {
        auto derived = container_of(value, struct MirFloatValue, value);
        return !mpf_sign(derived->number);
    }

    case MIR_VALUE_ICONST: {
        auto derived = container_of(value, struct MirIntegerValue, value);
        return mpi_usign(derived->number) == 0;
    }

    case MIR_VALUE_STRING: {
        auto derived = container_of(value, struct MirStringValue, value);
        for (size_t i = 0; i < derived->string.size; i++) {
            if (derived->string.data[i] != 0)
                return false;
        }

        return true;
    }

    case MIR_VALUE_ARRAY: {
        auto derived = container_of(value, struct MirArrayValue, value);
        size_t num_elems = container_of(value->type, struct MirArrayType, type)->num_elems;

        for (size_t i = 0; i < num_elems; i++) {
            if (!mir_value_is_zero(derived->elems[i]))
                return false;
        }

        return true;
    }

    case MIR_VALUE_STRUCT: {
        auto derived = container_of(value, struct MirStructValue, value);
        size_t num_fields = container_of(value->type, struct MirStructType, type)->num_fields;

        for (size_t i = 0; i < num_fields; i++) {
            if (!mir_value_is_zero(derived->fields[i]))
                return false;
        }

        return true;
    }

    case MIR_VALUE_GLOBAL:
    case MIR_VALUE_FUNCTION:
    case MIR_VALUE_INST:
    case MIR_VALUE_PARAM:
        return false;
    }
}

static inline void mir_emit_init(struct MirValue *new, enum MirValueKind kind, struct MirType *type)
{
    new->kind = kind;
    new->type = type;
    new->num_uses = 0;
}

struct MirValue *mir_emit_poison(struct MirModule *ctx, struct MirType *type)
{
    struct MirValue *new = arena_bump(&ctx->arena, sizeof *new);
    mir_emit_init(new, MIR_VALUE_POISON, type);
    return new;
}

struct MirValue *mir_emit_fconst(struct MirModule *ctx, struct MirType *type, struct mpf value)
{
    struct MirFloatValue *new = arena_bump(&ctx->arena, sizeof *new);
    mir_emit_init(&new->value, MIR_VALUE_FCONST, type);
    new->number = value;
    return &new->value;
}

struct MirValue *mir_emit_iconst(struct MirModule *ctx, struct MirType *type, struct mpi value)
{
    struct MirIntegerValue *new = arena_bump(&ctx->arena, sizeof *new);
    mir_emit_init(&new->value, MIR_VALUE_ICONST, type);
    new->number = value;
    return &new->value;
}

struct MirValue *mir_emit_string(struct MirModule *ctx, struct sv value)
{
    struct MirStringValue *new = arena_bump(&ctx->arena, sizeof *new);
    struct MirArrayType *array_ty = mir_type_array(ctx, mir_type_i8(), value.size + 1);
    mir_emit_init(&new->value, MIR_VALUE_STRING, &array_ty->type);
    new->string = sv_strdup(&ctx->arena, value);
    return &new->value;
}

struct MirValue *mir_emit_array(struct MirModule *ctx, struct MirArrayType *type, struct MirValue *elems[])
{
    struct MirArrayValue *new = arena_bump(&ctx->arena, struct_size(new, elems, type->num_elems));
    mir_emit_init(&new->value, MIR_VALUE_ARRAY, &type->type);
    memcpy(new->elems, elems, type->num_elems * sizeof(*new->elems));
    return &new->value;
}

struct MirValue *mir_emit_struct(struct MirModule *ctx, struct MirStructType *type, struct MirValue *fields[])
{
    struct MirStructValue *new = arena_bump(&ctx->arena, struct_size(new, fields, type->num_fields));
    mir_emit_init(&new->value, MIR_VALUE_STRUCT, &type->type);
    memcpy(new->fields, fields, type->num_fields * sizeof(*new->fields));
    return &new->value;
}

struct MirValue *mir_emit_global(struct MirModule *ctx, struct MirGlobal *global, s64 offset)
{
    struct MirGlobalValue *new = arena_bump(&ctx->arena, sizeof *new);
    mir_emit_init(&new->value, MIR_VALUE_GLOBAL, mir_type_ptr());
    new->global = global;
    new->offset = offset;
    return &new->value;
}

struct MirValue *mir_emit_function(struct MirModule *ctx, struct MirFunction *function)
{
    struct MirFunctionValue *new = arena_bump(&ctx->arena, sizeof *new);
    mir_emit_init(&new->value, MIR_VALUE_FUNCTION, function->symbol->type);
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
    ctx->entry = nullptr;
    ctx->alloca = nullptr;
    ctx->module = module;
    ctx->function = function;
    mir_builder_clear(ctx);
}

void mir_builder_dispose(struct MirBuilder *ctx)
{
    ctx->entry = nullptr;
    ctx->alloca = nullptr;
    ctx->module = nullptr;
    ctx->function = nullptr;
    mir_builder_clear(ctx);
}

static struct MirValue *mir_emit_new(struct MirModule *module, struct MirInst *inst, struct MirType *type)
{
    struct MirInstValue *new = arena_bump(&module->arena, sizeof *new);
    mir_emit_init(&new->value, MIR_VALUE_INST, type);
    new->inst = inst;
    return &new->value;
}

static struct MirParamValue *mir_function_param_new(struct MirModule *module, struct MirFunction *function,
                                                    struct MirType *type)
{
    struct MirParamValue *new = arena_bump(&module->arena, sizeof *new);
    mir_emit_init(&new->value, MIR_VALUE_PARAM, type);
    list_add_tail(&new->node, &function->params);
    return new;
}

struct MirInst *mir_emit_inst(struct MirValue *value)
{
    if (value->kind != MIR_VALUE_INST)
        return nullptr;

    return container_of(value, struct MirInstValue, value)->inst;
}

struct MirBlock *mir_block_new(struct MirBuilder *ctx)
{
    struct MirBlock *new = arena_bump(&ctx->module->arena, sizeof *new);
    INIT_LIST_HEAD(&new->insts);
    INIT_LIST_HEAD(&new->preds);
    return new;
}

void mir_builder_append(struct MirBuilder *ctx, struct MirBlock *block)
{
    struct MirFunction *fn = ctx->function;
    if (list_empty(&fn->blocks)) {
        ctx->entry = block;
        ctx->alloca = &block->insts;

        auto type = container_of(fn->symbol->type, struct MirFunctionType, type);
        for (size_t i = 0; i < type->num_params; i++) {
            struct MirAbiType param = type->params[i];
            if (param.kind == MIR_ABI_SRET || param.kind == MIR_ABI_BYVAL)
                mir_function_param_new(ctx->module, fn, mir_type_ptr());
            else
                mir_function_param_new(ctx->module, fn, param.type);
        }
    }

    mir_builder_switch(ctx, block);
    list_add_tail(&block->node, &fn->blocks);
}

void mir_builder_switch(struct MirBuilder *ctx, struct MirBlock *block)
{
    ctx->current = block;
    ctx->insert = &block->insts;
}

static struct MirBlockPred *mir_block_pred_new(struct MirModule *module, struct MirBlock *pred)
{
    struct MirBlockPred *new = arena_bump(&module->arena, sizeof *new);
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

static inline void mir_branch_replace(struct MirInst *inst, struct MirBlock *from, struct MirBlock *to)
{
    switch (inst->kind) {
    case MIR_INST_BR: {
        auto derived = container_of(inst, struct BrInst, inst);
        derived->block = to;
        return;
    }

    case MIR_INST_BRIF: {
        auto derived = container_of(inst, struct BrIfInst, inst);
        if (derived->true_block == from) {
            derived->true_block = to;
            return;
        }

        if (derived->false_block == from) {
            derived->false_block = to;
            return;
        }

        unreachable();
    }

    case MIR_INST_SWITCH: {
        auto derived = container_of(inst, struct SwitchInst, inst);
        if (derived->default_block == from) {
            derived->default_block = to;
            return;
        }

        struct SwitchCase *it;
        list_for_each_entry (it, &derived->cases, node) {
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

static inline void mir_emit_unuse(struct MirValue *value)
{
    if (value) {
        assert(value->num_uses > 0);
        value->num_uses--;
    }
}

static inline void mir_emit_use(struct MirValue **dest, struct MirValue *src)
{
    if (src) {
        src->num_uses++;
    }
    *dest = src;
}

static inline void mir_values_unuse(struct MirValue *values[], size_t num_values)
{
    for (size_t i = 0; i < num_values; i++)
        mir_emit_unuse(values[i]);
}

static struct MirValue **mir_inst_operand(struct MirInst *inst, size_t index)
{
    switch (inst->kind) {
    case MIR_INST_LOAD:
    case MIR_INST_LOAD_RELAXED:
    case MIR_INST_LOAD_CONSUME:
    case MIR_INST_LOAD_ACQUIRE:
    case MIR_INST_LOAD_SEQ_CST:
        assert(index == 0);
        return &container_of(inst, struct LoadInst, inst)->ptr;

    case MIR_INST_STORE:
    case MIR_INST_STORE_RELAXED:
    case MIR_INST_STORE_RELEASE:
    case MIR_INST_STORE_SEQ_CST: {
        assert(index < 2);
        auto derived = container_of(inst, struct StoreInst, inst);
        return index == 0 ? &derived->src : &derived->ptr;
    }

    case MIR_INST_BRIF:
        assert(index == 0);
        return &container_of(inst, struct BrIfInst, inst)->cond;

    case MIR_INST_SWITCH:
        assert(index == 0);
        return &container_of(inst, struct SwitchInst, inst)->cond;

    case MIR_INST_RET:
        assert(index == 0);
        return &container_of(inst, struct RetInst, inst)->result;

    case MIR_INST_ASSUME:
        assert(index == 0);
        return &container_of(inst, struct AssumeInst, inst)->cond;

    case MIR_INST_ASSUME_ALIGNED: {
        assert(index < 2);
        auto derived = container_of(inst, struct AssumeAlignedInst, inst);
        return index == 0 ? &derived->ptr : &derived->offset;
    }

    case MIR_INST_ASSUME_SEPARATE_STORAGE: {
        assert(index < 2);
        auto derived = container_of(inst, struct AssumeSeparateStorageInst, inst);
        return index == 0 ? &derived->ptr1 : &derived->ptr2;
    }

    case MIR_INST_MEMCPY:
    case MIR_INST_MEMMOVE: {
        assert(index < 3);
        auto derived = container_of(inst, struct MemCpyInst, inst);
        return index == 0 ? &derived->dest : index == 1 ? &derived->src : &derived->len;
    }

    case MIR_INST_MEMSET: {
        assert(index < 3);
        auto derived = container_of(inst, struct MemSetInst, inst);
        return index == 0 ? &derived->dest : index == 1 ? &derived->value : &derived->len;
    }

    case MIR_INST_VA_START:
    case MIR_INST_VA_END:
        assert(index == 0);
        return &container_of(inst, struct VAInst, inst)->ptr;

    case MIR_INST_VA_COPY: {
        assert(index < 2);
        auto derived = container_of(inst, struct VACopyInst, inst);
        return index == 0 ? &derived->dest : &derived->src;
    }

    case MIR_INST_VA_ARG:
        assert(index == 0);
        return &container_of(inst, struct VAArgInst, inst)->ptr;

    case MIR_INST_EXTRACTVALUE:
        assert(index == 0);
        return &container_of(inst, struct ExtractValueInst, inst)->src;

    case MIR_INST_INSERTVALUE: {
        assert(index < 2);
        auto derived = container_of(inst, struct InsertValueInst, inst);
        return index == 0 ? &derived->dst : &derived->src;
    }

    case MIR_INST_PTRMASK: {
        assert(index < 2);
        auto derived = container_of(inst, struct PtrMaskInst, inst);
        return index == 0 ? &derived->ptr : &derived->mask;
    }

    case MIR_INST_OBJECT_SIZE:
        assert(index == 0);
        return &container_of(inst, struct ObjectSizeInst, inst)->ptr;

    case MIR_INST_ISFPCLASS:
        assert(index == 0);
        return &container_of(inst, struct IsFPClassInst, inst)->value;

    case MIR_INST_IABS:
        assert(index == 0);
        return &container_of(inst, struct IAbsInst, inst)->value;

    case MIR_INST_CLZ:
    case MIR_INST_CTZ:
        assert(index == 0);
        return &container_of(inst, struct CountZeroInst, inst)->value;

    case MIR_INST_FSHL:
    case MIR_INST_FSHR: {
        assert(index < 3);
        auto derived = container_of(inst, struct FunnelShiftInst, inst);
        return index == 0 ? &derived->lhs : index == 1 ? &derived->rhs : &derived->amount;
    }

    case MIR_INST_SELECT: {
        assert(index < 3);
        auto derived = container_of(inst, struct SelectInst, inst);
        return index == 0 ? &derived->cond : index == 1 ? &derived->true_value : &derived->false_value;
    }

    case MIR_INST_FMA:
    case MIR_INST_FMULADD: {
        assert(index < 3);
        auto derived = container_of(inst, struct FMulAddInst, inst);
        return index == 0 ? &derived->lhs : index == 1 ? &derived->mul : &derived->add;
    }

    case MIR_INST_PHI: {
        auto phi = container_of(inst, struct PhiInst, inst);
        struct MirPhiIncoming *it;
        list_for_each_entry (it, &phi->incomings, node) {
            if (index-- == 0)
                return &it->value;
        }
        unreachable();
    }

    case MIR_INST_GETELEMENTPTR:
    case MIR_INST_GETELEMENTPTR_NUW: {
        auto gep = container_of(inst, struct GetElementPtrInst, inst);
        assert(index <= gep->num_indices);
        return index == 0 ? &gep->ptr : &gep->indices[index - 1];
    }

    case MIR_INST_CALL: {
        auto call = container_of(inst, struct CallInst, inst);
        assert(index <= call->num_args);
        return index == call->num_args ? &call->callee : &call->args[index];
    }

    case MIR_INST_FADD:
    case MIR_INST_FSUB:
    case MIR_INST_FMUL:
    case MIR_INST_FDIV:
    case MIR_INST_FMAXNUM:
    case MIR_INST_FMINNUM:
    case MIR_INST_FMAXIMUM:
    case MIR_INST_FMINIMUM:
    case MIR_INST_FCOPYSIGN:
    case MIR_INST_ATAN2:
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
    case MIR_INST_ROTL:
    case MIR_INST_ROTR:
    case MIR_INST_FCMP_OEQ:
    case MIR_INST_FCMP_ONE:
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
    case MIR_INST_CLMUL:
    case MIR_INST_PEXT:
    case MIR_INST_PDEP:
    case MIR_INST_SADD_SAT:
    case MIR_INST_UADD_SAT:
    case MIR_INST_SSUB_SAT:
    case MIR_INST_USUB_SAT:
    case MIR_INST_SADD_OVERFLOW:
    case MIR_INST_UADD_OVERFLOW:
    case MIR_INST_SSUB_OVERFLOW:
    case MIR_INST_USUB_OVERFLOW:
    case MIR_INST_SMUL_OVERFLOW:
    case MIR_INST_UMUL_OVERFLOW: {
        assert(index < 2);
        auto derived = container_of(inst, struct BinaryInst, inst);
        return index == 0 ? &derived->lhs : &derived->rhs;
    }

    case MIR_INST_FABS:
    case MIR_INST_CEIL:
    case MIR_INST_FLOOR:
    case MIR_INST_ACOS:
    case MIR_INST_ASIN:
    case MIR_INST_ATAN:
    case MIR_INST_COS:
    case MIR_INST_COSH:
    case MIR_INST_SIN:
    case MIR_INST_SINCOS:
    case MIR_INST_SINCOSPI:
    case MIR_INST_SINH:
    case MIR_INST_TAN:
    case MIR_INST_TANH:
    case MIR_INST_FNEG:
    case MIR_INST_INEG:
    case MIR_INST_INEG_NSW:
    case MIR_INST_BNOT:
    case MIR_INST_POPCNT:
    case MIR_INST_BSWAP:
    case MIR_INST_BITREV:
    case MIR_INST_IS_CONSTANT:
        assert(index == 0);
        return &container_of(inst, struct UnaryInst, inst)->value;

    case MIR_INST_IREDUCE:
    case MIR_INST_SEXTEND:
    case MIR_INST_UEXTEND:
    case MIR_INST_SITOFP:
    case MIR_INST_UITOFP:
    case MIR_INST_FPTOSI:
    case MIR_INST_FPTOUI:
    case MIR_INST_FPEXT:
    case MIR_INST_FPTRUNC:
    case MIR_INST_BITCAST:
    case MIR_INST_PTRTOINT:
    case MIR_INST_INTTOPTR:
        assert(index == 0);
        return &container_of(inst, struct CastInst, inst)->value;

    default:
        unreachable();
    }
}

struct MirValue *mir_get_operand(struct MirInst *inst, size_t index)
{
    return *mir_inst_operand(inst, index);
}

void mir_set_operand(struct MirInst *inst, size_t index, struct MirValue *value)
{
    struct MirValue **operand = mir_inst_operand(inst, index);
    mir_emit_unuse(*operand);
    mir_emit_use(operand, value);
}

static inline void mir_values_use(struct MirValue *dest[], struct MirValue *values[], size_t num_values)
{
    for (size_t i = 0; i < num_values; i++)
        mir_emit_use(&dest[i], values[i]);
}

static void mir_inst_drop(struct MirBlock *block, struct MirInst *inst)
{
    switch (inst->kind) {
    case MIR_INST_LOAD:
    case MIR_INST_LOAD_RELAXED:
    case MIR_INST_LOAD_CONSUME:
    case MIR_INST_LOAD_ACQUIRE:
    case MIR_INST_LOAD_SEQ_CST: {
        auto derived = container_of(inst, struct LoadInst, inst);
        mir_emit_unuse(derived->ptr);
        break;
    }

    case MIR_INST_STORE:
    case MIR_INST_STORE_RELAXED:
    case MIR_INST_STORE_RELEASE:
    case MIR_INST_STORE_SEQ_CST: {
        auto derived = container_of(inst, struct StoreInst, inst);
        mir_emit_unuse(derived->ptr);
        mir_emit_unuse(derived->src);
        break;
    }

    case MIR_INST_BR: {
        auto derived = container_of(inst, struct BrInst, inst);
        mir_block_del_pred(derived->block, block);
        break;
    }

    case MIR_INST_BRIF: {
        auto derived = container_of(inst, struct BrIfInst, inst);
        mir_emit_unuse(derived->cond);
        mir_block_del_pred(derived->true_block, block);
        mir_block_del_pred(derived->false_block, block);
        break;
    }

    case MIR_INST_SWITCH: {
        auto derived = container_of(inst, struct SwitchInst, inst);

        mir_emit_unuse(derived->cond);
        mir_block_del_pred(derived->default_block, block);

        struct SwitchCase *it;
        list_for_each_entry (it, &derived->cases, node) {
            mir_block_del_pred(it->block, block);
        }

        break;
    }

    case MIR_INST_PHI: {
        auto derived = container_of(inst, struct PhiInst, inst);

        struct MirPhiIncoming *it;
        list_for_each_entry (it, &derived->incomings, node) {
            mir_emit_unuse(it->value);
        }

        break;
    }

    case MIR_INST_RET: {
        auto derived = container_of(inst, struct RetInst, inst);
        mir_emit_unuse(derived->result);
        break;
    }

    case MIR_INST_ASSUME: {
        auto derived = container_of(inst, struct AssumeInst, inst);
        mir_emit_unuse(derived->cond);
        break;
    }

    case MIR_INST_ASSUME_ALIGNED: {
        auto derived = container_of(inst, struct AssumeAlignedInst, inst);
        mir_emit_unuse(derived->ptr);
        mir_emit_unuse(derived->offset);
        break;
    }

    case MIR_INST_ASSUME_SEPARATE_STORAGE: {
        auto derived = container_of(inst, struct AssumeSeparateStorageInst, inst);
        mir_emit_unuse(derived->ptr1);
        mir_emit_unuse(derived->ptr2);
        break;
    }

    case MIR_INST_MEMCPY:
    case MIR_INST_MEMMOVE: {
        auto derived = container_of(inst, struct MemCpyInst, inst);
        mir_emit_unuse(derived->dest);
        mir_emit_unuse(derived->src);
        mir_emit_unuse(derived->len);
        break;
    }

    case MIR_INST_MEMSET: {
        auto derived = container_of(inst, struct MemSetInst, inst);
        mir_emit_unuse(derived->dest);
        mir_emit_unuse(derived->value);
        mir_emit_unuse(derived->len);
        break;
    }

    case MIR_INST_VA_START:
    case MIR_INST_VA_END: {
        auto derived = container_of(inst, struct VAInst, inst);
        mir_emit_unuse(derived->ptr);
        break;
    }

    case MIR_INST_VA_COPY: {
        auto derived = container_of(inst, struct VACopyInst, inst);
        mir_emit_unuse(derived->dest);
        mir_emit_unuse(derived->src);
        break;
    }

    case MIR_INST_VA_ARG: {
        auto derived = container_of(inst, struct VAArgInst, inst);
        mir_emit_unuse(derived->ptr);
        break;
    }

    case MIR_INST_GETELEMENTPTR:
    case MIR_INST_GETELEMENTPTR_NUW: {
        auto derived = container_of(inst, struct GetElementPtrInst, inst);
        mir_emit_unuse(derived->ptr);
        mir_values_unuse(derived->indices, derived->num_indices);
        break;
    }

    case MIR_INST_EXTRACTVALUE: {
        auto derived = container_of(inst, struct ExtractValueInst, inst);
        mir_emit_unuse(derived->src);
        break;
    }

    case MIR_INST_INSERTVALUE: {
        auto derived = container_of(inst, struct InsertValueInst, inst);
        mir_emit_unuse(derived->dst);
        mir_emit_unuse(derived->src);
        break;
    }

    case MIR_INST_PTRMASK: {
        auto derived = container_of(inst, struct PtrMaskInst, inst);
        mir_emit_unuse(derived->ptr);
        mir_emit_unuse(derived->mask);
        break;
    }

    case MIR_INST_CALL: {
        auto derived = container_of(inst, struct CallInst, inst);
        mir_emit_unuse(derived->callee);
        mir_values_unuse(derived->args, derived->num_args);
        break;
    }

    case MIR_INST_OBJECT_SIZE: {
        auto derived = container_of(inst, struct ObjectSizeInst, inst);
        mir_emit_unuse(derived->ptr);
        break;
    }

    case MIR_INST_FADD:
    case MIR_INST_FSUB:
    case MIR_INST_FMUL:
    case MIR_INST_FDIV:
    case MIR_INST_FMAXNUM:
    case MIR_INST_FMINNUM:
    case MIR_INST_FMAXIMUM:
    case MIR_INST_FMINIMUM:
    case MIR_INST_FCOPYSIGN:
    case MIR_INST_ATAN2:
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
    case MIR_INST_ROTL:
    case MIR_INST_ROTR:
    case MIR_INST_FCMP_OEQ:
    case MIR_INST_FCMP_ONE:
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
    case MIR_INST_CLMUL:
    case MIR_INST_PEXT:
    case MIR_INST_PDEP:
    case MIR_INST_SADD_SAT:
    case MIR_INST_UADD_SAT:
    case MIR_INST_SSUB_SAT:
    case MIR_INST_USUB_SAT:
    case MIR_INST_SADD_OVERFLOW:
    case MIR_INST_UADD_OVERFLOW:
    case MIR_INST_SSUB_OVERFLOW:
    case MIR_INST_USUB_OVERFLOW:
    case MIR_INST_SMUL_OVERFLOW:
    case MIR_INST_UMUL_OVERFLOW: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        mir_emit_unuse(derived->lhs);
        mir_emit_unuse(derived->rhs);
        break;
    }

    case MIR_INST_ISFPCLASS: {
        auto derived = container_of(inst, struct IsFPClassInst, inst);
        mir_emit_unuse(derived->value);
        break;
    }

    case MIR_INST_FABS:
    case MIR_INST_CEIL:
    case MIR_INST_FLOOR:
    case MIR_INST_ACOS:
    case MIR_INST_ASIN:
    case MIR_INST_ATAN:
    case MIR_INST_COS:
    case MIR_INST_COSH:
    case MIR_INST_SIN:
    case MIR_INST_SINCOS:
    case MIR_INST_SINCOSPI:
    case MIR_INST_SINH:
    case MIR_INST_TAN:
    case MIR_INST_TANH:
    case MIR_INST_FNEG:
    case MIR_INST_INEG:
    case MIR_INST_INEG_NSW:
    case MIR_INST_BNOT:
    case MIR_INST_POPCNT:
    case MIR_INST_BSWAP:
    case MIR_INST_BITREV:
    case MIR_INST_IS_CONSTANT: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        mir_emit_unuse(derived->value);
        break;
    }

    case MIR_INST_IABS: {
        auto derived = container_of(inst, struct IAbsInst, inst);
        mir_emit_unuse(derived->value);
        break;
    }

    case MIR_INST_CLZ:
    case MIR_INST_CTZ: {
        auto derived = container_of(inst, struct CountZeroInst, inst);
        mir_emit_unuse(derived->value);
        break;
    }

    case MIR_INST_FSHL:
    case MIR_INST_FSHR: {
        auto derived = container_of(inst, struct FunnelShiftInst, inst);
        mir_emit_unuse(derived->lhs);
        mir_emit_unuse(derived->rhs);
        mir_emit_unuse(derived->amount);
        break;
    }

    case MIR_INST_IREDUCE:
    case MIR_INST_SEXTEND:
    case MIR_INST_UEXTEND:
    case MIR_INST_SITOFP:
    case MIR_INST_UITOFP:
    case MIR_INST_FPTOSI:
    case MIR_INST_FPTOUI:
    case MIR_INST_FPEXT:
    case MIR_INST_FPTRUNC:
    case MIR_INST_BITCAST:
    case MIR_INST_PTRTOINT:
    case MIR_INST_INTTOPTR: {
        auto derived = container_of(inst, struct CastInst, inst);
        mir_emit_unuse(derived->value);
        break;
    }

    case MIR_INST_SELECT: {
        auto derived = container_of(inst, struct SelectInst, inst);
        mir_emit_unuse(derived->cond);
        mir_emit_unuse(derived->true_value);
        mir_emit_unuse(derived->false_value);
        break;
    }

    case MIR_INST_FMA:
    case MIR_INST_FMULADD: {
        auto derived = container_of(inst, struct FMulAddInst, inst);
        mir_emit_unuse(derived->lhs);
        mir_emit_unuse(derived->mul);
        mir_emit_unuse(derived->add);
        break;
    }

    default:
        break;
    }
}

void mir_builder_unlink(struct MirBuilder *ctx, struct MirBlock *block, struct MirInst *inst)
{
    if (!list_empty(&inst->node)) {
        if (ctx->alloca == &inst->node) {
            ctx->alloca = inst->node.prev;
        }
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

struct MirInst *mir_emit_fence(struct MirBuilder *ctx)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, new, MIR_INST_FENCE);
    return new;
}

struct MirInst *mir_emit_unreachable(struct MirBuilder *ctx)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, new, MIR_INST_UNREACHABLE);
    mir_builder_clear(ctx);
    return new;
}

struct MirInst *mir_emit_assume(struct MirBuilder *ctx, struct MirValue *cond)
{
    if (block_terminated(ctx))
        return nullptr;

    struct AssumeInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_ASSUME);
    mir_emit_use(&new->cond, cond);
    return &new->inst;
}

struct MirInst *mir_emit_assume_aligned(struct MirBuilder *ctx, struct MirValue *ptr, struct mpi alignment,
                                        struct MirValue *offset)
{
    if (block_terminated(ctx))
        return nullptr;

    struct AssumeAlignedInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_ASSUME_ALIGNED);
    new->alignment = alignment;
    mir_emit_use(&new->ptr, ptr);
    mir_emit_use(&new->offset, offset);
    return &new->inst;
}

struct MirInst *mir_emit_assume_separate_storage(struct MirBuilder *ctx, struct MirValue *ptr1, struct MirValue *ptr2)
{
    if (block_terminated(ctx))
        return nullptr;

    struct AssumeSeparateStorageInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_ASSUME_SEPARATE_STORAGE);
    mir_emit_use(&new->ptr1, ptr1);
    mir_emit_use(&new->ptr2, ptr2);
    return &new->inst;
}

struct MirInst *mir_emit_br(struct MirBuilder *ctx, struct MirBlock *block)
{
    if (block_terminated(ctx))
        return nullptr;

    struct BrInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_BR);
    new->block = block;

    struct MirBlockPred *pred = mir_block_pred_new(ctx->module, ctx->current);
    list_add_tail(&pred->node, &block->preds);

    mir_builder_clear(ctx);
    return &new->inst;
}

struct MirInst *mir_emit_brif(struct MirBuilder *ctx, struct MirValue *cond, struct MirBlock *true_block,
                              struct MirBlock *false_block)
{
    if (block_terminated(ctx))
        return nullptr;

    struct BrIfInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_BRIF);

    new->true_block = true_block;
    new->false_block = false_block;
    mir_emit_use(&new->cond, cond);

    struct MirBlockPred *true_pred = mir_block_pred_new(ctx->module, ctx->current);
    list_add(&true_pred->node, &true_block->preds);

    struct MirBlockPred *false_pred = mir_block_pred_new(ctx->module, ctx->current);
    list_add(&false_pred->node, &false_block->preds);

    mir_builder_clear(ctx);
    return &new->inst;
}

struct MirInst *mir_emit_switch(struct MirBuilder *ctx, struct MirValue *cond, struct MirBlock *default_block)
{
    if (block_terminated(ctx))
        return nullptr;

    struct SwitchInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_SWITCH);

    INIT_LIST_HEAD(&new->cases);
    new->current = ctx->current;
    new->default_block = default_block;

    mir_emit_use(&new->cond, cond);

    struct MirBlockPred *pred = mir_block_pred_new(ctx->module, ctx->current);
    list_add_tail(&pred->node, &default_block->preds);

    mir_builder_clear(ctx);
    return &new->inst;
}

void mir_switch_add_case(struct MirBuilder *ctx, struct SwitchInst *inst, struct mpi value, struct MirBlock *block)
{
    struct SwitchCase *new = arena_bump(&ctx->module->arena, sizeof *new);
    list_add_tail(&new->node, &inst->cases);
    new->value = value;
    new->block = block;

    struct MirBlockPred *pred = mir_block_pred_new(ctx->module, inst->current);
    list_add_tail(&pred->node, &block->preds);
}

struct MirValue *mir_emit_phi(struct MirBuilder *ctx, struct MirType *type)
{
    struct PhiInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_PHI);
    new->type = type;
    INIT_LIST_HEAD(&new->incomings);
    return mir_emit_new(ctx->module, &new->inst, type);
}

void mir_phi_add_incoming(struct MirBuilder *ctx, struct MirValue *phi, struct MirBlock *block, struct MirValue *value)
{
    struct MirInst *inst = mir_emit_inst(phi);

    assert(inst && inst->kind == MIR_INST_PHI);
    auto derived = container_of(inst, struct PhiInst, inst);

    struct MirPhiIncoming *new = arena_bump(&ctx->module->arena, sizeof *new);
    new->block = block;
    mir_emit_use(&new->value, value);
    list_add_tail(&new->node, &derived->incomings);
}

static struct MirInst *mir_emit_store_impl(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                           u64 align, enum MirInstKind kind)
{
    if (block_terminated(ctx))
        return nullptr;

    struct StoreInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, kind);
    new->align = align;
    mir_emit_use(&new->ptr, addr);
    mir_emit_use(&new->src, value);
    return &new->inst;
}

struct MirInst *mir_emit_store(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value, u64 align)
{
    return mir_emit_store_impl(ctx, addr, value, align, MIR_INST_STORE);
}

struct MirInst *mir_emit_store_relaxed(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value, u64 align)
{
    return mir_emit_store_impl(ctx, addr, value, align, MIR_INST_STORE_RELAXED);
}

struct MirInst *mir_emit_store_release(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value, u64 align)
{
    return mir_emit_store_impl(ctx, addr, value, align, MIR_INST_STORE_RELEASE);
}

struct MirInst *mir_emit_store_seq_cst(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value, u64 align)
{
    return mir_emit_store_impl(ctx, addr, value, align, MIR_INST_STORE_SEQ_CST);
}

struct MirInst *mir_emit_memcpy(struct MirBuilder *ctx, struct MirValue *dst, u64 dst_align, struct MirValue *src,
                                u64 src_align, struct MirValue *len)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MemCpyInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_MEMCPY);
    new->src_align = src_align;
    new->dest_align = dst_align;
    mir_emit_use(&new->src, src);
    mir_emit_use(&new->dest, dst);
    mir_emit_use(&new->len, len);
    return &new->inst;
}

struct MirInst *mir_emit_memmove(struct MirBuilder *ctx, struct MirValue *dst, u64 dst_align, struct MirValue *src,
                                 u64 src_align, struct MirValue *len)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MemCpyInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_MEMMOVE);
    new->src_align = src_align;
    new->dest_align = dst_align;
    mir_emit_use(&new->src, src);
    mir_emit_use(&new->dest, dst);
    mir_emit_use(&new->len, len);
    return &new->inst;
}

struct MirInst *mir_emit_memset(struct MirBuilder *ctx, struct MirValue *dst, struct MirValue *value,
                                struct MirValue *len, u64 align)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MemSetInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_MEMSET);
    new->align = align;
    mir_emit_use(&new->dest, dst);
    mir_emit_use(&new->value, value);
    mir_emit_use(&new->len, len);
    return &new->inst;
}

struct MirInst *mir_emit_ret(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct RetInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_RET);
    mir_emit_use(&new->result, value);
    mir_builder_clear(ctx);
    return &new->inst;
}

struct MirInst *mir_emit_va_start(struct MirBuilder *ctx, struct MirValue *addr)
{
    if (block_terminated(ctx))
        return nullptr;

    struct VAInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_VA_START);
    mir_emit_use(&new->ptr, addr);
    return &new->inst;
}

struct MirInst *mir_emit_va_end(struct MirBuilder *ctx, struct MirValue *addr)
{
    if (block_terminated(ctx))
        return nullptr;

    struct VAInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_VA_END);
    mir_emit_use(&new->ptr, addr);
    return &new->inst;
}

struct MirInst *mir_emit_va_copy(struct MirBuilder *ctx, struct MirValue *dst, struct MirValue *src)
{
    if (block_terminated(ctx))
        return nullptr;

    struct VACopyInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_VA_COPY);
    mir_emit_use(&new->dest, dst);
    mir_emit_use(&new->src, src);
    return &new->inst;
}

struct MirValue *mir_emit_va_arg(struct MirBuilder *ctx, struct MirValue *addr, struct MirType *type, u64 align)
{
    if (block_terminated(ctx))
        return nullptr;

    assert(target_apple_aarch64(ctx->module->target));
    assert(type->kind != MIR_TYPE_ARRAY && type->kind != MIR_TYPE_STRUCT);

    struct VAArgInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_VA_ARG);
    new->type = type;
    new->align = align;
    mir_emit_use(&new->ptr, addr);
    return mir_emit_new(ctx->module, &new->inst, type);
}

struct MirValue *mir_emit_alloca(struct MirBuilder *ctx, struct MirType *type, u64 align)
{
    struct AllocaInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    new->kind = MIR_INST_ALLOCA;
    new->align = align;
    new->mem_type = type;
    list_add(&new->node, ctx->alloca);
    ctx->alloca = &new->node;
    return mir_emit_new(ctx->module, &new->inst, mir_type_ptr());
}

static struct MirValue *mir_emit_load_impl(struct MirBuilder *ctx, struct MirType *type, struct MirValue *addr,
                                           u64 align, enum MirInstKind kind)
{
    if (block_terminated(ctx))
        return nullptr;

    struct LoadInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, kind);
    new->type = type;
    new->align = align;
    mir_emit_use(&new->ptr, addr);
    return mir_emit_new(ctx->module, &new->inst, type);
}

struct MirValue *mir_emit_load(struct MirBuilder *ctx, struct MirType *type, struct MirValue *addr, u64 align)
{
    return mir_emit_load_impl(ctx, type, addr, align, MIR_INST_LOAD);
}

struct MirValue *mir_emit_load_relaxed(struct MirBuilder *ctx, struct MirType *type, struct MirValue *addr, u64 align)
{
    return mir_emit_load_impl(ctx, type, addr, align, MIR_INST_LOAD_RELAXED);
}

struct MirValue *mir_emit_load_consume(struct MirBuilder *ctx, struct MirType *type, struct MirValue *addr, u64 align)
{
    return mir_emit_load_impl(ctx, type, addr, align, MIR_INST_LOAD_CONSUME);
}

struct MirValue *mir_emit_load_acquire(struct MirBuilder *ctx, struct MirType *type, struct MirValue *addr, u64 align)
{
    return mir_emit_load_impl(ctx, type, addr, align, MIR_INST_LOAD_ACQUIRE);
}

struct MirValue *mir_emit_load_seq_cst(struct MirBuilder *ctx, struct MirType *type, struct MirValue *addr, u64 align)
{
    return mir_emit_load_impl(ctx, type, addr, align, MIR_INST_LOAD_SEQ_CST);
}

static struct MirValue *mir_getelementptr(struct MirBuilder *ctx, enum MirInstKind kind, struct MirType *type,
                                          struct MirValue *addr, struct MirValue *indices[], size_t num_indices)
{
    if (block_terminated(ctx))
        return nullptr;

    struct GetElementPtrInst *new = arena_bump(&ctx->module->arena, struct_size(new, indices, num_indices));
    mir_inst_init(ctx, &new->inst, kind);
    new->type = type;
    new->num_indices = num_indices;
    mir_emit_use(&new->ptr, addr);
    mir_values_use(new->indices, indices, num_indices);
    return mir_emit_new(ctx->module, &new->inst, mir_type_ptr());
}

struct MirValue *mir_emit_ptradd(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *offset)
{
    return mir_emit_getelementptr_nuw(ctx, mir_type_i8(), addr, &offset, 1);
}

struct MirValue *mir_emit_getelementptr(struct MirBuilder *ctx, struct MirType *type, struct MirValue *addr,
                                        struct MirValue *indices[], size_t num_indices)
{
    return mir_getelementptr(ctx, MIR_INST_GETELEMENTPTR, type, addr, indices, num_indices);
}

struct MirValue *mir_emit_getelementptr_nuw(struct MirBuilder *ctx, struct MirType *type, struct MirValue *addr,
                                            struct MirValue *indices[], size_t num_indices)
{
    return mir_getelementptr(ctx, MIR_INST_GETELEMENTPTR_NUW, type, addr, indices, num_indices);
}

static struct MirType *mir_element_type(struct MirType *type, u64 index)
{
    if (type->kind == MIR_TYPE_ARRAY) {
        auto derived = container_of(type, struct MirArrayType, type);
        assert(index < derived->num_elems);
        return derived->elem;
    }

    if (type->kind == MIR_TYPE_STRUCT) {
        auto derived = container_of(type, struct MirStructType, type);
        assert(index < derived->num_fields);
        return derived->fields[index];
    }

    unreachable();
}

struct MirValue *mir_emit_extractvalue(struct MirBuilder *ctx, struct MirValue *src, u64 index)
{
    if (block_terminated(ctx))
        return nullptr;

    struct ExtractValueInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_EXTRACTVALUE);
    new->index = index;
    mir_emit_use(&new->src, src);

    struct MirType *type = mir_element_type(src->type, index);
    return mir_emit_new(ctx->module, &new->inst, type);
}

struct MirValue *mir_emit_insertvalue(struct MirBuilder *ctx, struct MirValue *dst, struct MirValue *src, u64 index)
{
    if (block_terminated(ctx))
        return nullptr;

    struct InsertValueInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_INSERTVALUE);
    new->index = index;
    mir_emit_use(&new->dst, dst);
    mir_emit_use(&new->src, src);

    assert(mir_type_equal(src->type, mir_element_type(dst->type, index)));
    return mir_emit_new(ctx->module, &new->inst, dst->type);
}

static struct MirValue *mir_unary_type(struct MirBuilder *ctx, enum MirInstKind kind, struct MirType *type,
                                       struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct UnaryInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, kind);
    mir_emit_use(&new->value, value);
    return mir_emit_new(ctx->module, &new->inst, type);
}

static struct MirValue *mir_unary(struct MirBuilder *ctx, enum MirInstKind kind, struct MirValue *value)
{
    return mir_unary_type(ctx, kind, value->type, value);
}

static inline bool mir_type_is_integer(struct MirType *type)
{
    return type->kind == MIR_TYPE_INTEGER;
}

static struct mpf_type mir_float_semantics(struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_F16:
        return mpf_f16;
    case MIR_TYPE_F32:
        return mpf_f32;
    case MIR_TYPE_F64:
        return mpf_f64;
    case MIR_TYPE_F80:
        return mpf_f80;
    case MIR_TYPE_F128:
        return mpf_f128;
    default:
        unreachable();
    }
}

static bool mir_is_fconst(struct MirValue *value, struct mpf *number)
{
    if (value->kind != MIR_VALUE_FCONST)
        return false;

    *number = container_of(value, struct MirFloatValue, value)->number;
    return true;
}

static bool mir_is_iconst(struct MirValue *value, struct mpi *num)
{
    if (!mir_type_is_integer(value->type))
        return false;

    auto type = container_of(value->type, struct MirIntegerType, type);
    switch (value->kind) {
    case MIR_VALUE_ICONST: {
        *num = container_of(value, struct MirIntegerValue, value)->number;

        if (num->size > type->bits)
            *num = mpi_ireduce(*num, type->bits);

        if (num->size < type->bits)
            *num = mpi_uextend(*num, type->bits);

        return true;
    }

    default:
        return false;
    }
}

struct MirValue *mir_emit_bnot(struct MirBuilder *ctx, struct MirValue *value)
{
    struct mpi num;
    if (mir_is_iconst(value, &num))
        return mir_emit_iconst(ctx->module, value->type, mpi_bnot(num));

    return mir_unary(ctx, MIR_INST_BNOT, value);
}

struct MirValue *mir_emit_acos(struct MirBuilder *ctx, struct MirValue *value)
{
    return mir_unary(ctx, MIR_INST_ACOS, value);
}

struct MirValue *mir_emit_asin(struct MirBuilder *ctx, struct MirValue *value)
{
    return mir_unary(ctx, MIR_INST_ASIN, value);
}

struct MirValue *mir_emit_atan(struct MirBuilder *ctx, struct MirValue *value)
{
    return mir_unary(ctx, MIR_INST_ATAN, value);
}

struct MirValue *mir_emit_cos(struct MirBuilder *ctx, struct MirValue *value)
{
    return mir_unary(ctx, MIR_INST_COS, value);
}

struct MirValue *mir_emit_cosh(struct MirBuilder *ctx, struct MirValue *value)
{
    return mir_unary(ctx, MIR_INST_COSH, value);
}

struct MirValue *mir_emit_iabs(struct MirBuilder *ctx, struct MirValue *value, bool poison)
{
    struct mpi num;
    if (mir_is_iconst(value, &num)) {
        if (poison && mpi_eq(num, mpi_smin_new(num.size)))
            return mir_emit_poison(ctx->module, value->type);

        return mir_emit_iconst(ctx->module, value->type, mpi_iabs(num));
    }

    if (block_terminated(ctx))
        return nullptr;

    struct IAbsInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_IABS);
    new->poison = poison;
    mir_emit_use(&new->value, value);
    return mir_emit_new(ctx->module, &new->inst, value->type);
}

struct MirValue *mir_emit_fabs(struct MirBuilder *ctx, struct MirValue *value)
{
    struct mpf num;
    if (value->type != mir_type_f16() && mir_is_fconst(value, &num))
        return mir_emit_fconst(ctx->module, value->type, mpf_abs(num));

    return mir_unary(ctx, MIR_INST_FABS, value);
}

struct MirValue *mir_emit_ceil(struct MirBuilder *ctx, struct MirValue *value)
{
    return mir_unary(ctx, MIR_INST_CEIL, value);
}

struct MirValue *mir_emit_floor(struct MirBuilder *ctx, struct MirValue *value)
{
    return mir_unary(ctx, MIR_INST_FLOOR, value);
}

struct MirValue *mir_emit_sin(struct MirBuilder *ctx, struct MirValue *value)
{
    return mir_unary(ctx, MIR_INST_SIN, value);
}

static struct MirValue *mir_emit_sincos_result(struct MirBuilder *ctx, enum MirInstKind kind, struct MirValue *value)
{
    struct MirType *fields[] = {value->type, value->type};
    struct MirType *type = &mir_type_struct(ctx->module, fields, 2, false)->type;
    return mir_unary_type(ctx, kind, type, value);
}

struct MirValue *mir_emit_sincos(struct MirBuilder *ctx, struct MirValue *value)
{
    return mir_emit_sincos_result(ctx, MIR_INST_SINCOS, value);
}

struct MirValue *mir_emit_sincospi(struct MirBuilder *ctx, struct MirValue *value)
{
    return mir_emit_sincos_result(ctx, MIR_INST_SINCOSPI, value);
}

struct MirValue *mir_emit_sinh(struct MirBuilder *ctx, struct MirValue *value)
{
    return mir_unary(ctx, MIR_INST_SINH, value);
}

struct MirValue *mir_emit_tan(struct MirBuilder *ctx, struct MirValue *value)
{
    return mir_unary(ctx, MIR_INST_TAN, value);
}

struct MirValue *mir_emit_tanh(struct MirBuilder *ctx, struct MirValue *value)
{
    return mir_unary(ctx, MIR_INST_TANH, value);
}

struct MirValue *mir_emit_fneg(struct MirBuilder *ctx, struct MirValue *value)
{
    struct mpf number;
    if (mir_is_fconst(value, &number))
        return mir_emit_fconst(ctx->module, value->type, mpf_neg(number));

    return mir_unary(ctx, MIR_INST_FNEG, value);
}

struct MirValue *mir_emit_ineg(struct MirBuilder *ctx, struct MirValue *value)
{
    struct mpi num;
    if (mir_is_iconst(value, &num))
        return mir_emit_iconst(ctx->module, value->type, mpi_ineg(num));

    return mir_unary(ctx, MIR_INST_INEG, value);
}

struct MirValue *mir_emit_ineg_nsw(struct MirBuilder *ctx, struct MirValue *value)
{
    struct mpi num;
    if (mir_is_iconst(value, &num))
        return mir_emit_iconst(ctx->module, value->type, mpi_ineg(num));

    return mir_unary(ctx, MIR_INST_INEG_NSW, value);
}

struct MirValue *mir_emit_popcnt(struct MirBuilder *ctx, struct MirValue *value)
{
    struct mpi num;
    if (mir_is_iconst(value, &num))
        return mir_emit_iconst(ctx->module, value->type, mpi_popcnt(num));

    return mir_unary(ctx, MIR_INST_POPCNT, value);
}

struct MirValue *mir_emit_bswap(struct MirBuilder *ctx, struct MirValue *value)
{
    struct mpi num;
    if (mir_is_iconst(value, &num))
        return mir_emit_iconst(ctx->module, value->type, mpi_bswap(num));

    return mir_unary(ctx, MIR_INST_BSWAP, value);
}

struct MirValue *mir_emit_bitrev(struct MirBuilder *ctx, struct MirValue *value)
{
    struct mpi num;
    if (mir_is_iconst(value, &num))
        return mir_emit_iconst(ctx->module, value->type, mpi_bitrev(num));

    return mir_unary(ctx, MIR_INST_BITREV, value);
}

struct MirValue *mir_emit_is_constant(struct MirBuilder *ctx, struct MirValue *value)
{
    return mir_unary_type(ctx, MIR_INST_IS_CONSTANT, mir_type_i1(), value);
}

struct MirValue *mir_emit_fshl(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs,
                               struct MirValue *amount)
{
    struct mpi a, b, c;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b) && mir_is_iconst(amount, &c))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_fshl(a, b, c));

    if (block_terminated(ctx))
        return nullptr;

    struct FunnelShiftInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_FSHL);
    mir_emit_use(&new->lhs, lhs);
    mir_emit_use(&new->rhs, rhs);
    mir_emit_use(&new->amount, amount);
    return mir_emit_new(ctx->module, &new->inst, lhs->type);
}

struct MirValue *mir_emit_fshr(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs,
                               struct MirValue *amount)
{
    struct mpi a, b, c;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b) && mir_is_iconst(amount, &c))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_fshr(a, b, c));

    if (block_terminated(ctx))
        return nullptr;

    struct FunnelShiftInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_FSHR);
    mir_emit_use(&new->lhs, lhs);
    mir_emit_use(&new->rhs, rhs);
    mir_emit_use(&new->amount, amount);
    return mir_emit_new(ctx->module, &new->inst, lhs->type);
}

static struct MirValue *mir_count_zero(struct MirBuilder *ctx, enum MirInstKind kind, struct MirValue *value,
                                       bool zero_undef)
{
    if (block_terminated(ctx))
        return nullptr;

    struct CountZeroInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, kind);
    new->zero_undef = zero_undef;
    mir_emit_use(&new->value, value);
    return mir_emit_new(ctx->module, &new->inst, value->type);
}

struct MirValue *mir_emit_clz(struct MirBuilder *ctx, struct MirValue *value, bool zero_undef)
{
    struct mpi num;
    if (mir_is_iconst(value, &num) && mpi_usign(num))
        return mir_emit_iconst(ctx->module, value->type, mpi_clz(num));

    return mir_count_zero(ctx, MIR_INST_CLZ, value, zero_undef);
}

struct MirValue *mir_emit_ctz(struct MirBuilder *ctx, struct MirValue *value, bool zero_undef)
{
    struct mpi num;
    if (mir_is_iconst(value, &num) && mpi_usign(num))
        return mir_emit_iconst(ctx->module, value->type, mpi_ctz(num));

    return mir_count_zero(ctx, MIR_INST_CTZ, value, zero_undef);
}

static struct MirValue *mir_binary(struct MirBuilder *ctx, enum MirInstKind kind, struct MirType *type,
                                   struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct BinaryInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, kind);
    mir_emit_use(&new->lhs, lhs);
    mir_emit_use(&new->rhs, rhs);
    return mir_emit_new(ctx->module, &new->inst, type);
}

static bool mir_is_fone(struct MirValue *value)
{
    struct mpf num;
    if (!mir_is_fconst(value, &num))
        return false;

    struct mpf one = f64_to_mpf(1.0, mir_float_semantics(value->type));
    return mpf_oeq(num, one);
}

static bool mir_is_fzero(struct MirValue *value, bool sign)
{
    struct mpf num;
    if (!mir_is_fconst(value, &num))
        return false;

    return mpf_iszero(num) && num.sign == sign;
}

struct MirValue *mir_emit_fadd(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpf a, b;
    if (mir_is_fconst(lhs, &a) && mir_is_fconst(rhs, &b)) {
        if (mir_is_fzero(lhs, true))
            return rhs;

        if (mir_is_fzero(rhs, true))
            return lhs;

        return mir_emit_fconst(ctx->module, lhs->type, mpf_add(a, b));
    }

    return mir_binary(ctx, MIR_INST_FADD, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_fsub(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpf a, b;
    if (mir_is_fconst(lhs, &a) && mir_is_fconst(rhs, &b)) {
        if (mir_is_fzero(rhs, false))
            return lhs;

        return mir_emit_fconst(ctx->module, lhs->type, mpf_sub(a, b));
    }

    return mir_binary(ctx, MIR_INST_FSUB, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_fmul(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpf a, b;
    if (mir_is_fconst(lhs, &a) && mir_is_fconst(rhs, &b)) {
        if (mir_is_fone(lhs))
            return rhs;

        if (mir_is_fone(rhs))
            return lhs;

        return mir_emit_fconst(ctx->module, lhs->type, mpf_mul(a, b));
    }

    return mir_binary(ctx, MIR_INST_FMUL, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_fdiv(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpf a, b;
    if (mir_is_fconst(lhs, &a) && mir_is_fconst(rhs, &b)) {
        if (mir_is_fone(rhs))
            return lhs;

        return mir_emit_fconst(ctx->module, lhs->type, mpf_div(a, b));
    }

    return mir_binary(ctx, MIR_INST_FDIV, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_fmaxnum(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpf a, b;
    if (mir_is_fconst(lhs, &a) && mir_is_fconst(rhs, &b))
        return mir_emit_fconst(ctx->module, lhs->type, mpf_maximumnum(a, b));

    return mir_binary(ctx, MIR_INST_FMAXNUM, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_fminnum(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpf a, b;
    if (mir_is_fconst(lhs, &a) && mir_is_fconst(rhs, &b))
        return mir_emit_fconst(ctx->module, lhs->type, mpf_minimumnum(a, b));

    return mir_binary(ctx, MIR_INST_FMINNUM, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_fmaximum(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpf a, b;
    if (mir_is_fconst(lhs, &a) && mir_is_fconst(rhs, &b))
        return mir_emit_fconst(ctx->module, lhs->type, mpf_maxnum(a, b));

    return mir_binary(ctx, MIR_INST_FMAXIMUM, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_fminimum(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpf a, b;
    if (mir_is_fconst(lhs, &a) && mir_is_fconst(rhs, &b))
        return mir_emit_fconst(ctx->module, lhs->type, mpf_minnum(a, b));

    return mir_binary(ctx, MIR_INST_FMINIMUM, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_fcopysign(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpf a, b;
    if (lhs->type != mir_type_f16() && mir_is_fconst(lhs, &a) && mir_is_fconst(rhs, &b))
        return mir_emit_fconst(ctx->module, lhs->type, mpf_copysign(a, b));

    return mir_binary(ctx, MIR_INST_FCOPYSIGN, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_isfpclass(struct MirBuilder *ctx, struct MirValue *value, u32 mask)
{
    struct mpf number;
    if (mir_is_fconst(value, &number))
        return mir_emit_iconst(ctx->module, mir_type_i1(), u64_to_mpi(mpf_isfpclass(number, mask)));

    if (block_terminated(ctx))
        return nullptr;

    struct IsFPClassInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_ISFPCLASS);
    new->mask = mask;
    mir_emit_use(&new->value, value);
    return mir_emit_new(ctx->module, &new->inst, mir_type_i1());
}

struct MirValue *mir_emit_atan2(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_binary(ctx, MIR_INST_ATAN2, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_iadd(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_iadd(a, b));

    return mir_binary(ctx, MIR_INST_IADD, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_iadd_nsw(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_iadd(a, b));

    return mir_binary(ctx, MIR_INST_IADD_NSW, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_isub(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_isub(a, b));

    return mir_binary(ctx, MIR_INST_ISUB, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_isub_nuw(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_isub(a, b));

    return mir_binary(ctx, MIR_INST_ISUB_NUW, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_isub_nsw(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_isub(a, b));

    return mir_binary(ctx, MIR_INST_ISUB_NSW, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_imul(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_imul(a, b));

    return mir_binary(ctx, MIR_INST_IMUL, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_imul_nsw(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_imul(a, b));

    return mir_binary(ctx, MIR_INST_IMUL_NSW, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_clmul(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_clmul(a, b));

    return mir_binary(ctx, MIR_INST_CLMUL, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_pext(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_pext(a, b));

    return mir_binary(ctx, MIR_INST_PEXT, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_pdep(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_pdep(a, b));

    return mir_binary(ctx, MIR_INST_PDEP, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_sadd_sat(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_sadd_sat(a, b));

    return mir_binary(ctx, MIR_INST_SADD_SAT, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_uadd_sat(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_uadd_sat(a, b));

    return mir_binary(ctx, MIR_INST_UADD_SAT, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_ssub_sat(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_ssub_sat(a, b));

    return mir_binary(ctx, MIR_INST_SSUB_SAT, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_usub_sat(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_usub_sat(a, b));

    return mir_binary(ctx, MIR_INST_USUB_SAT, lhs->type, lhs, rhs);
}

static struct MirValue *mir_emit_overflow(struct MirBuilder *ctx, enum MirInstKind kind, struct MirValue *lhs,
                                          struct MirValue *rhs)
{
    struct MirType *fields[] = {lhs->type, mir_type_i1()};
    struct MirType *type = &mir_type_struct(ctx->module, fields, 2, false)->type;
    return mir_binary(ctx, kind, type, lhs, rhs);
}

struct MirValue *mir_emit_sadd_overflow(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_emit_overflow(ctx, MIR_INST_SADD_OVERFLOW, lhs, rhs);
}

struct MirValue *mir_emit_uadd_overflow(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_emit_overflow(ctx, MIR_INST_UADD_OVERFLOW, lhs, rhs);
}

struct MirValue *mir_emit_ssub_overflow(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_emit_overflow(ctx, MIR_INST_SSUB_OVERFLOW, lhs, rhs);
}

struct MirValue *mir_emit_usub_overflow(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_emit_overflow(ctx, MIR_INST_USUB_OVERFLOW, lhs, rhs);
}

struct MirValue *mir_emit_smul_overflow(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_emit_overflow(ctx, MIR_INST_SMUL_OVERFLOW, lhs, rhs);
}

struct MirValue *mir_emit_umul_overflow(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    return mir_emit_overflow(ctx, MIR_INST_UMUL_OVERFLOW, lhs, rhs);
}

static bool sdiv_undefined(struct mpi a, struct mpi b)
{
    if (!mpi_usign(b))
        return true;

    return mpi_eq(a, mpi_smin_new(a.size)) && mpi_eq_imm_s(b, -1);
}

struct MirValue *mir_emit_sdiv(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b)) {
        if (sdiv_undefined(a, b))
            return mir_emit_poison(ctx->module, lhs->type);

        return mir_emit_iconst(ctx->module, lhs->type, mpi_sdiv(a, b));
    }

    return mir_binary(ctx, MIR_INST_SDIV, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_sdiv_exact(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b)) {
        if (sdiv_undefined(a, b))
            return mir_emit_poison(ctx->module, lhs->type);

        return mir_emit_iconst(ctx->module, lhs->type, mpi_sdiv(a, b));
    }

    return mir_binary(ctx, MIR_INST_SDIV_EXACT, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_udiv(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b)) {
        if (!mpi_usign(b))
            return mir_emit_poison(ctx->module, lhs->type);

        return mir_emit_iconst(ctx->module, lhs->type, mpi_udiv(a, b));
    }

    return mir_binary(ctx, MIR_INST_UDIV, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_srem(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b)) {
        if (sdiv_undefined(a, b))
            return mir_emit_poison(ctx->module, lhs->type);

        return mir_emit_iconst(ctx->module, lhs->type, mpi_srem(a, b));
    }

    return mir_binary(ctx, MIR_INST_SREM, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_urem(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b)) {
        if (!mpi_usign(b))
            return mir_emit_poison(ctx->module, lhs->type);

        return mir_emit_iconst(ctx->module, lhs->type, mpi_urem(a, b));
    }

    return mir_binary(ctx, MIR_INST_UREM, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_smax(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_smax(a, b));

    return mir_binary(ctx, MIR_INST_SMAX, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_smin(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_smin(a, b));

    return mir_binary(ctx, MIR_INST_SMIN, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_umax(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_umax(a, b));

    return mir_binary(ctx, MIR_INST_UMAX, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_umin(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_umin(a, b));

    return mir_binary(ctx, MIR_INST_UMIN, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_band(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_band(a, b));

    return mir_binary(ctx, MIR_INST_BAND, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_bor(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_bor(a, b));

    return mir_binary(ctx, MIR_INST_BOR, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_bxor(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_bxor(a, b));

    return mir_binary(ctx, MIR_INST_BXOR, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_ishl(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_ishl(a, b));

    return mir_binary(ctx, MIR_INST_ISHL, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_ushr(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_ushr(a, b));

    return mir_binary(ctx, MIR_INST_USHR, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_sshr(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, lhs->type, mpi_sshr(a, b));

    return mir_binary(ctx, MIR_INST_SSHR, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_rotl(struct MirBuilder *ctx, struct MirValue *value, struct MirValue *amount)
{
    struct mpi a, b;
    if (mir_is_iconst(value, &a) && mir_is_iconst(amount, &b))
        return mir_emit_iconst(ctx->module, value->type, mpi_rotl(a, b));

    return mir_binary(ctx, MIR_INST_ROTL, value->type, value, amount);
}

struct MirValue *mir_emit_rotr(struct MirBuilder *ctx, struct MirValue *value, struct MirValue *amount)
{
    struct mpi a, b;
    if (mir_is_iconst(value, &a) && mir_is_iconst(amount, &b))
        return mir_emit_iconst(ctx->module, value->type, mpi_rotr(a, b));

    return mir_binary(ctx, MIR_INST_ROTR, value->type, value, amount);
}

static bool mir_is_fcmp_const(struct MirValue *value, struct mpf *number)
{
    return mir_is_fconst(value, number) && !mpf_issubnormal(*number);
}

struct MirValue *mir_emit_fcmp_oeq(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpf_oeq(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_OEQ, mir_type_i1(), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_one(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpf_one(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_ONE, mir_type_i1(), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_ogt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpf_ogt(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_OGT, mir_type_i1(), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_oge(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpf_oge(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_OGE, mir_type_i1(), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_olt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpf_olt(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_OLT, mir_type_i1(), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_ole(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpf_ole(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_OLE, mir_type_i1(), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_ueq(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpf_ueq(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_UEQ, mir_type_i1(), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_une(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpf_une(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_UNE, mir_type_i1(), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_ugt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpf_ugt(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_UGT, mir_type_i1(), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_uge(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpf_uge(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_UGE, mir_type_i1(), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_ult(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpf_ult(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_ULT, mir_type_i1(), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_ule(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpf_ule(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_ULE, mir_type_i1(), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_uno(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpf_uno(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_UNO, mir_type_i1(), lhs, rhs);
}

struct MirValue *mir_emit_icmp_eq(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpi_eq(a, b), 0));

    return mir_binary(ctx, MIR_INST_ICMP_EQ, mir_type_i1(), lhs, rhs);
}

struct MirValue *mir_emit_icmp_ne(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpi_ne(a, b), 0));

    return mir_binary(ctx, MIR_INST_ICMP_NE, mir_type_i1(), lhs, rhs);
}

struct MirValue *mir_emit_icmp_sgt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpi_sgt(a, b), 0));

    return mir_binary(ctx, MIR_INST_ICMP_SGT, mir_type_i1(), lhs, rhs);
}

struct MirValue *mir_emit_icmp_sge(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpi_sge(a, b), 0));

    return mir_binary(ctx, MIR_INST_ICMP_SGE, mir_type_i1(), lhs, rhs);
}

struct MirValue *mir_emit_icmp_slt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpi_slt(a, b), 0));

    return mir_binary(ctx, MIR_INST_ICMP_SLT, mir_type_i1(), lhs, rhs);
}

struct MirValue *mir_emit_icmp_sle(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpi_sle(a, b), 0));

    return mir_binary(ctx, MIR_INST_ICMP_SLE, mir_type_i1(), lhs, rhs);
}

struct MirValue *mir_emit_icmp_ugt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpi_ugt(a, b), 0));

    return mir_binary(ctx, MIR_INST_ICMP_UGT, mir_type_i1(), lhs, rhs);
}

struct MirValue *mir_emit_icmp_uge(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpi_uge(a, b), 0));

    return mir_binary(ctx, MIR_INST_ICMP_UGE, mir_type_i1(), lhs, rhs);
}

struct MirValue *mir_emit_icmp_ult(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpi_ult(a, b), 0));

    return mir_binary(ctx, MIR_INST_ICMP_ULT, mir_type_i1(), lhs, rhs);
}

struct MirValue *mir_emit_icmp_ule(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    struct mpi a, b;
    if (mir_is_iconst(lhs, &a) && mir_is_iconst(rhs, &b))
        return mir_emit_iconst(ctx->module, mir_type_i1(), mpi_new(1, mpi_ule(a, b), 0));

    return mir_binary(ctx, MIR_INST_ICMP_ULE, mir_type_i1(), lhs, rhs);
}

static struct MirValue *mir_cast(struct MirBuilder *ctx, enum MirInstKind kind, struct MirValue *value,
                                 struct MirType *type)
{
    if (block_terminated(ctx))
        return nullptr;

    struct CastInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, kind);
    new->type = type;
    mir_emit_use(&new->value, value);
    return mir_emit_new(ctx->module, &new->inst, type);
}

struct MirValue *mir_emit_ireduce(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    struct mpi num;
    if (mir_is_iconst(value, &num)) {
        auto derived = container_of(type, struct MirIntegerType, type);
        num = mpi_ireduce(num, derived->bits);
        return mir_emit_iconst(ctx->module, type, num);
    }

    return mir_cast(ctx, MIR_INST_IREDUCE, value, type);
}

struct MirValue *mir_emit_sextend(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    struct mpi num;
    if (mir_is_iconst(value, &num)) {
        auto derived = container_of(type, struct MirIntegerType, type);
        num = mpi_sextend(num, derived->bits);
        return mir_emit_iconst(ctx->module, type, num);
    }

    return mir_cast(ctx, MIR_INST_SEXTEND, value, type);
}

struct MirValue *mir_emit_uextend(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    struct mpi num;
    if (mir_is_iconst(value, &num)) {
        auto derived = container_of(type, struct MirIntegerType, type);
        num = mpi_uextend(num, derived->bits);
        return mir_emit_iconst(ctx->module, type, num);
    }

    return mir_cast(ctx, MIR_INST_UEXTEND, value, type);
}

struct MirValue *mir_emit_sitofp(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    struct mpi num;
    if (mir_is_iconst(value, &num))
        return mir_emit_fconst(ctx->module, type, mps_to_mpf(mps_new(num, true), mir_float_semantics(type)));

    return mir_cast(ctx, MIR_INST_SITOFP, value, type);
}

struct MirValue *mir_emit_uitofp(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    struct mpi num;
    if (mir_is_iconst(value, &num))
        return mir_emit_fconst(ctx->module, type, mpi_to_mpf(num, mir_float_semantics(type)));

    return mir_cast(ctx, MIR_INST_UITOFP, value, type);
}

struct MirValue *mir_emit_fptosi(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    struct mpf num;
    if (mir_is_fconst(value, &num)) {
        size_t bits = container_of(type, struct MirIntegerType, type)->bits;
        struct mpf_type semantics = mir_float_semantics(value->type);

        struct mpf trunc = mpf_trunc(num);
        struct mpf limit = mpi_to_mpf(mpi_smin_new(bits), semantics);

        if (!mpf_isfinite(num) || !mpf_oge(trunc, mpf_neg(limit)) || !mpf_olt(trunc, limit))
            return mir_emit_poison(ctx->module, type);

        struct mps result = mpf_to_mps(num, bits, true);
        return mir_emit_iconst(ctx->module, type, result.mpi);
    }

    return mir_cast(ctx, MIR_INST_FPTOSI, value, type);
}

struct MirValue *mir_emit_fptoui(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    struct mpf num;
    if (mir_is_fconst(value, &num)) {
        size_t bits = container_of(type, struct MirIntegerType, type)->bits;
        struct mpf_type semantics = mir_float_semantics(value->type);

        struct mpf trunc = mpf_trunc(num);
        struct mpf limit = mpi_to_mpf(mpi_smin_new(bits), semantics);
        limit = mpf_add(limit, limit);

        if (!mpf_isfinite(num) || !mpf_oge(trunc, f64_to_mpf(0.0, semantics)) || !mpf_olt(trunc, limit))
            return mir_emit_poison(ctx->module, type);

        return mir_emit_iconst(ctx->module, type, mpf_to_mpi(num, bits));
    }

    return mir_cast(ctx, MIR_INST_FPTOUI, value, type);
}

struct MirValue *mir_emit_fpext(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    struct mpf num;
    if (mir_is_fconst(value, &num))
        return mir_emit_fconst(ctx->module, type, mpf_convert(num, mir_float_semantics(type)));

    return mir_cast(ctx, MIR_INST_FPEXT, value, type);
}

struct MirValue *mir_emit_fptrunc(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    struct mpf num;
    if (mir_is_fconst(value, &num))
        return mir_emit_fconst(ctx->module, type, mpf_convert(num, mir_float_semantics(type)));

    return mir_cast(ctx, MIR_INST_FPTRUNC, value, type);
}

struct MirValue *mir_emit_bitcast(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    if (block_terminated(ctx))
        return nullptr;

    if (mir_type_equal(value->type, type))
        return value;

    if (mir_type_is_pointer(value->type) && mir_type_is_pointer(type)) {
        switch (value->kind) {
        case MIR_VALUE_ICONST: {
            auto derived = container_of(value, struct MirIntegerValue, value);
            return mir_emit_iconst(ctx->module, type, derived->number);
        }
        case MIR_VALUE_POISON:
            return mir_emit_poison(ctx->module, type);
        case MIR_VALUE_GLOBAL: {
            auto derived = container_of(value, struct MirGlobalValue, value);
            struct MirValue *new = mir_emit_global(ctx->module, derived->global, derived->offset);
            new->type = type;
            return new;
        }
        case MIR_VALUE_FUNCTION: {
            auto derived = container_of(value, struct MirFunctionValue, value);
            struct MirValue *new = mir_emit_function(ctx->module, derived->function);
            new->type = type;
            return new;
        }
        default:
            return mir_cast(ctx, MIR_INST_BITCAST, value, type);
        }
    }

    return mir_cast(ctx, MIR_INST_BITCAST, value, type);
}

struct MirValue *mir_emit_ptrtoint(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    return mir_cast(ctx, MIR_INST_PTRTOINT, value, type);
}

struct MirValue *mir_emit_inttoptr(struct MirBuilder *ctx, struct MirValue *value)
{
    return mir_cast(ctx, MIR_INST_INTTOPTR, value, mir_type_ptr());
}

struct MirValue *mir_emit_call(struct MirBuilder *ctx, struct MirValue *callee, struct MirValue *args[],
                               size_t num_args, struct MirAbiType varargs[])
{
    if (block_terminated(ctx))
        return nullptr;

    auto type = container_of(callee->type, struct MirFunctionType, type);
    struct CallInst *new = arena_bump(&ctx->module->arena, struct_size(new, args, num_args));
    mir_inst_init(ctx, &new->inst, MIR_INST_CALL);
    mir_emit_use(&new->callee, callee);
    new->num_args = num_args;
    mir_values_use(new->args, args, num_args);

    size_t num_varargs = num_args - type->num_params;
    new->varargs = arena_bump(&ctx->module->arena, num_varargs * sizeof *new->varargs);
    memcpy(new->varargs, varargs, num_varargs * sizeof *new->varargs);

    return mir_emit_new(ctx->module, &new->inst, type->result.type);
}

struct MirValue *mir_emit_object_size(struct MirBuilder *ctx, struct MirValue *addr, bool min, bool null_unknown,
                                      bool dynamic)
{
    if (block_terminated(ctx))
        return nullptr;

    struct ObjectSizeInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_OBJECT_SIZE);
    new->min = min;
    new->null_unknown = null_unknown;
    new->dynamic = dynamic;
    mir_emit_use(&new->ptr, addr);
    return mir_emit_new(ctx->module, &new->inst, mir_type_i64());
}

struct MirValue *mir_emit_select(struct MirBuilder *ctx, struct MirValue *cond, struct MirValue *lhs,
                                 struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct SelectInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_SELECT);
    mir_emit_use(&new->cond, cond);
    mir_emit_use(&new->true_value, lhs);
    mir_emit_use(&new->false_value, rhs);
    return mir_emit_new(ctx->module, &new->inst, lhs->type);
}

struct MirValue *mir_emit_ptrmask(struct MirBuilder *ctx, struct MirValue *ptr, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct PtrMaskInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_PTRMASK);
    mir_emit_use(&new->ptr, ptr);
    mir_emit_use(&new->mask, value);
    return mir_emit_new(ctx->module, &new->inst, ptr->type);
}

struct MirValue *mir_emit_fma(struct MirBuilder *ctx, struct MirValue *value, struct MirValue *mul,
                              struct MirValue *add)
{
    struct mpf a, b, c;
    if (mir_is_fconst(value, &a) && mir_is_fconst(mul, &b) && mir_is_fconst(add, &c))
        return mir_emit_fconst(ctx->module, value->type, mpf_fma(a, b, c));

    if (block_terminated(ctx))
        return nullptr;

    struct FMulAddInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_FMA);
    mir_emit_use(&new->lhs, value);
    mir_emit_use(&new->mul, mul);
    mir_emit_use(&new->add, add);
    return mir_emit_new(ctx->module, &new->inst, value->type);
}

struct MirValue *mir_emit_fmuladd(struct MirBuilder *ctx, struct MirValue *value, struct MirValue *mul,
                                  struct MirValue *add)
{
    if (block_terminated(ctx))
        return nullptr;

    struct FMulAddInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(ctx, &new->inst, MIR_INST_FMULADD);
    mir_emit_use(&new->lhs, value);
    mir_emit_use(&new->mul, mul);
    mir_emit_use(&new->add, add);
    return mir_emit_new(ctx->module, &new->inst, value->type);
}
