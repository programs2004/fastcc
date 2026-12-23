#include "mir.h"

#include "mps.h"
#include "report.h"
#include "target.h"

#include "linux/align.h"
#include "linux/ilog2.h"
#include "linux/math.h"
#include "linux/minmax.h"
#include "linux/overflow.h"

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

struct MirType *mir_type_ptr(void)
{
    static struct MirType ty_ptr = {.kind = MIR_TYPE_PTR};
    return &ty_ptr;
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

u64 mir_type_bitsof(struct MirType *type)
{
    if (type == mir_type_f80())
        return 80;

    if (mir_type_is_integer(type))
        return container_of(type, struct MirIntegerType, type)->size;

    return mir_type_sizeof(type) * 8;
}

static u64 mir_vector_size(struct MirType *type)
{
    auto derived = container_of(type, struct MirVectorType, type);
    u64 bits = mir_type_bitsof(derived->elem) * derived->count;
    return DIV_ROUND_UP(bits, 8);
}

u64 mir_type_sizeof(struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_INTEGER: {
        auto derived = container_of(type, struct MirIntegerType, type);
        return ALIGN(DIV_ROUND_UP(derived->size, 8), mir_type_alignof(type));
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
        return derived->count * mir_type_sizeof(derived->elem);
    }

    case MIR_TYPE_STRUCT: {
        auto derived = container_of(type, struct MirStructType, type);

        u64 size = 0;
        for (size_t i = 0; i < derived->count; i++) {
            struct MirType *field = derived->fields[i];
            if (!derived->packed) {
                u64 alignment = mir_type_alignof(field);
                size = ALIGN(size, alignment);
            }

            size += mir_type_sizeof(field);
        }

        if (!derived->packed) {
            u64 alignment = mir_type_alignof(type);
            size = ALIGN(size, alignment);
        }

        return size;
    }

    case MIR_TYPE_VECTOR:
        return ALIGN(mir_vector_size(type), mir_type_alignof(type));

    default:
        unreachable();
    }
}

u64 mir_type_alignof(struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_INTEGER: {
        auto derived = container_of(type, struct MirIntegerType, type);
        u64 size = DIV_ROUND_UP(derived->size, 8);
        u64 alignment = roundup_pow_of_two(size);
        return min(alignment, u64(16));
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

        u64 align = 1;
        for (size_t i = 0; i < derived->count; i++) {
            u64 field = mir_type_alignof(derived->fields[i]);
            align = max(align, field);
        }

        return align;
    }

    case MIR_TYPE_VECTOR:
        return roundup_pow_of_two(mir_vector_size(type));

    default:
        unreachable();
    }
}

bool mir_type_equal(struct MirType *a, struct MirType *b)
{
    if (a == b)
        return true;

    if (a->kind != b->kind)
        return false;

    switch (a->kind) {
    case MIR_TYPE_INTEGER: {
        auto t1 = container_of(a, struct MirIntegerType, type);
        auto t2 = container_of(b, struct MirIntegerType, type);
        return t1->size == t2->size;
    }

    case MIR_TYPE_FUNCTION: {
        auto t1 = container_of(a, struct MirFunctionType, type);
        auto t2 = container_of(b, struct MirFunctionType, type);

        if (t1->variadic != t2->variadic || t1->count != t2->count || t1->result.kind != t2->result.kind)
            return false;

        if (t1->result.type && !t2->result.type)
            return false;

        if (!t1->result.type && t2->result.type)
            return false;

        if ((t1->result.type && t2->result.type) && !mir_type_equal(t1->result.type, t2->result.type))
            return false;

        for (size_t i = 0; i < t1->count; i++) {
            if (t1->params[i].kind != t2->params[i].kind || !mir_type_equal(t1->params[i].type, t2->params[i].type))
                return false;
        }

        return true;
    }

    case MIR_TYPE_ARRAY: {
        auto t1 = container_of(a, struct MirArrayType, type);
        auto t2 = container_of(b, struct MirArrayType, type);
        return t1->count == t2->count && mir_type_equal(t1->elem, t2->elem);
    }

    case MIR_TYPE_STRUCT: {
        auto t1 = container_of(a, struct MirStructType, type);
        auto t2 = container_of(b, struct MirStructType, type);
        if (t1->packed != t2->packed || t1->count != t2->count)
            return false;

        for (size_t i = 0; i < t1->count; i++) {
            if (!mir_type_equal(t1->fields[i], t2->fields[i]))
                return false;
        }

        return true;
    }

    case MIR_TYPE_VECTOR: {
        auto t1 = container_of(a, struct MirVectorType, type);
        auto t2 = container_of(b, struct MirVectorType, type);
        return t1->count == t2->count && mir_type_equal(t1->elem, t2->elem);
    }

    default:
        return true;
    }
}

struct MirType *mir_type_i1(void)
{
    static struct MirIntegerType type = {.kind = MIR_TYPE_INTEGER, .size = 1};
    return &type.type;
}

struct MirType *mir_type_i8(void)
{
    static struct MirIntegerType type = {.kind = MIR_TYPE_INTEGER, .size = 8};
    return &type.type;
}

struct MirType *mir_type_i16(void)
{
    static struct MirIntegerType type = {.kind = MIR_TYPE_INTEGER, .size = 16};
    return &type.type;
}

struct MirType *mir_type_i32(void)
{
    static struct MirIntegerType type = {.kind = MIR_TYPE_INTEGER, .size = 32};
    return &type.type;
}

struct MirType *mir_type_i64(void)
{
    static struct MirIntegerType type = {.kind = MIR_TYPE_INTEGER, .size = 64};
    return &type.type;
}

struct MirType *mir_type_i128(void)
{
    static struct MirIntegerType type = {.kind = MIR_TYPE_INTEGER, .size = 128};
    return &type.type;
}

struct MirIntegerType *mir_type_integer(struct MirModule *ctx, u32 size)
{
    struct MirIntegerType *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = MIR_TYPE_INTEGER;
    new->size = size;
    return new;
}

struct MirArrayType *mir_type_array(struct MirModule *ctx, struct MirType *elem, u64 count)
{
    struct MirArrayType *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = MIR_TYPE_ARRAY;
    new->elem = elem;
    new->count = count;
    return new;
}

struct MirStructType *mir_type_struct(struct MirModule *ctx, struct MirType *fields[], size_t count, bool packed)
{
    struct MirStructType *new = arena_bump(&ctx->arena, struct_size(new, fields, count));
    new->kind = MIR_TYPE_STRUCT;
    new->count = count;
    new->packed = packed;
    memcpy(new->fields, fields, count * sizeof(struct MirType *));
    return new;
}

struct MirType *mir_type_lane(struct MirType *type)
{
    if (mir_type_is_vector(type))
        return container_of(type, struct MirVectorType, type)->elem;

    return type;
}

struct MirVectorType *mir_type_vector(struct MirModule *ctx, struct MirType *elem, u32 count)
{
    struct MirVectorType *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = MIR_TYPE_VECTOR;
    new->elem = elem;
    new->count = count;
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
                                          size_t count, bool variadic)
{
    struct MirFunctionType *new = arena_bump(&ctx->arena, struct_size(new, params, count));
    new->kind = MIR_TYPE_FUNCTION;
    new->count = count;
    new->result = result;
    new->variadic = variadic;
    memcpy(new->params, params, count * sizeof(struct MirAbiType));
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

struct MirGlobal *mir_module_global(struct MirModule *ctx, struct MirSymbol *symbol, struct MirValue *value,
                                    u64 alignment, bool constant, bool unnamed_addr)
{
    struct MirGlobal *new = arena_bump(&ctx->arena, sizeof *new);
    new->value = value;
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
    case MIR_VALUE_UNDEF:
        return false;

    case MIR_VALUE_FLOAT: {
        auto derived = container_of(value, struct MirFloatValue, value);
        return !mpf_sign(derived->number);
    }

    case MIR_VALUE_INTEGER: {
        auto derived = container_of(value, struct MirIntegerValue, value);
        return mpi_usign(derived->number) == 0;
    }

    case MIR_VALUE_ARRAY: {
        auto derived = container_of(value, struct MirArrayValue, value);
        size_t count = container_of(value->type, struct MirArrayType, type)->count;

        for (size_t i = 0; i < count; i++) {
            if (!mir_value_is_zero(derived->elems[i]))
                return false;
        }

        return true;
    }

    case MIR_VALUE_STRUCT: {
        auto derived = container_of(value, struct MirStructValue, value);
        size_t count = container_of(value->type, struct MirStructType, type)->count;

        for (size_t i = 0; i < count; i++) {
            if (!mir_value_is_zero(derived->fields[i]))
                return false;
        }

        return true;
    }

    case MIR_VALUE_VECTOR: {
        auto derived = container_of(value, struct MirVectorValue, value);
        size_t count = container_of(value->type, struct MirVectorType, type)->count;

        for (size_t i = 0; i < count; i++) {
            if (!mir_value_is_zero(derived->elems[i]))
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

static void mir_emit_init(struct MirValue *new, enum MirValueKind kind, struct MirType *type)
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

struct MirValue *mir_emit_undef(struct MirModule *ctx, struct MirType *type)
{
    struct MirValue *new = arena_bump(&ctx->arena, sizeof *new);
    mir_emit_init(new, MIR_VALUE_UNDEF, type);
    return new;
}

struct MirValue *mir_emit_integer(struct MirModule *ctx, struct MirType *type, struct mpi value)
{
    if (!mir_type_is_integer(type) && !mir_type_is_pointer(type))
        report_fatal_error("MIR 'integer' requires a scalar integer or pointer type");

    struct MirIntegerValue *new = arena_bump(&ctx->arena, sizeof *new);
    mir_emit_init(&new->value, MIR_VALUE_INTEGER, type);
    new->number = value;
    return &new->value;
}

struct MirValue *mir_emit_float(struct MirModule *ctx, struct MirType *type, struct mpf value)
{
    if (!mir_type_is_floating(type))
        report_fatal_error("MIR 'float' requires a scalar floating-point type");

    struct MirFloatValue *new = arena_bump(&ctx->arena, sizeof *new);
    mir_emit_init(&new->value, MIR_VALUE_FLOAT, type);
    new->number = value;
    return &new->value;
}

static bool mir_value_is_constant(struct MirValue *value)
{
    return value->kind != MIR_VALUE_INST && value->kind != MIR_VALUE_PARAM;
}

struct MirValue *mir_emit_array(struct MirModule *ctx, struct MirArrayType *type, struct MirValue *elems[])
{
    for (size_t i = 0; i < type->count; i++) {
        if (!mir_value_is_constant(elems[i]) || !mir_type_equal(elems[i]->type, type->elem))
            report_fatal_error("MIR 'array' requires constants of the array element type");
    }

    struct MirArrayValue *new = arena_bump(&ctx->arena, struct_size(new, elems, type->count));
    mir_emit_init(&new->value, MIR_VALUE_ARRAY, &type->type);
    memcpy(new->elems, elems, type->count * sizeof(struct MirValue *));
    return &new->value;
}

struct MirValue *mir_emit_struct(struct MirModule *ctx, struct MirStructType *type, struct MirValue *fields[])
{
    for (size_t i = 0; i < type->count; i++) {
        if (!mir_value_is_constant(fields[i]) || !mir_type_equal(fields[i]->type, type->fields[i]))
            report_fatal_error("MIR 'struct' requires constants of the struct field types");
    }

    struct MirStructValue *new = arena_bump(&ctx->arena, struct_size(new, fields, type->count));
    mir_emit_init(&new->value, MIR_VALUE_STRUCT, &type->type);
    memcpy(new->fields, fields, type->count * sizeof(struct MirValue *));
    return &new->value;
}

struct MirValue *mir_emit_vector(struct MirModule *ctx, struct MirVectorType *type, struct MirValue *elems[])
{
    for (size_t i = 0; i < type->count; i++) {
        if (!mir_value_is_constant(elems[i]) || !mir_type_equal(elems[i]->type, type->elem))
            report_fatal_error("MIR 'vector' requires constants of the vector element type");
    }

    struct MirVectorValue *new = arena_bump(&ctx->arena, struct_size(new, elems, type->count));
    mir_emit_init(&new->value, MIR_VALUE_VECTOR, &type->type);
    memcpy(new->elems, elems, type->count * sizeof(struct MirValue *));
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

struct MirInst *mir_emit_inst(struct MirValue *value)
{
    if (!value || value->kind != MIR_VALUE_INST)
        return nullptr;

    return container_of(value, struct MirInstValue, value)->inst;
}

static void mir_builder_clear(struct MirBuilder *ctx)
{
    ctx->current = nullptr;
}

void mir_builder_init(struct MirBuilder *ctx, struct MirModule *module, struct MirFunction *function)
{
    ctx->alloca = nullptr;
    ctx->module = module;
    ctx->function = function;
    mir_builder_clear(ctx);
}

void mir_builder_dispose(struct MirBuilder *ctx)
{
    ctx->alloca = nullptr;
    ctx->module = nullptr;
    ctx->function = nullptr;
    mir_builder_clear(ctx);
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

static void mir_emit_unuse(struct MirValue *value)
{
    if (value) {
        assert(value->num_uses > 0);
        value->num_uses--;
    }
}

static void mir_values_unuse(struct MirValue *values[], size_t num_values)
{
    for (size_t i = 0; i < num_values; i++)
        mir_emit_unuse(values[i]);
}

static void mir_inst_drop(struct MirBlock *block, struct MirInst *inst)
{
    switch (inst->kind) {
    case MIR_INST_LOAD: {
        auto derived = container_of(inst, struct LoadInst, inst);
        mir_emit_unuse(derived->addr);
        break;
    }

    case MIR_INST_STORE: {
        auto derived = container_of(inst, struct StoreInst, inst);
        mir_emit_unuse(derived->dst);
        mir_emit_unuse(derived->src);
        break;
    }

    case MIR_INST_ATOMIC_XCHG:
    case MIR_INST_ATOMIC_ADD:
    case MIR_INST_ATOMIC_SUB:
    case MIR_INST_ATOMIC_AND:
    case MIR_INST_ATOMIC_NAND:
    case MIR_INST_ATOMIC_OR:
    case MIR_INST_ATOMIC_XOR:
    case MIR_INST_ATOMIC_SMAX:
    case MIR_INST_ATOMIC_SMIN:
    case MIR_INST_ATOMIC_UMAX:
    case MIR_INST_ATOMIC_UMIN:
    case MIR_INST_ATOMIC_FADD:
    case MIR_INST_ATOMIC_FSUB:
    case MIR_INST_ATOMIC_FMAX:
    case MIR_INST_ATOMIC_FMIN:
    case MIR_INST_ATOMIC_FMAXIMUM:
    case MIR_INST_ATOMIC_FMINIMUM:
    case MIR_INST_ATOMIC_FMAXIMUMNUM:
    case MIR_INST_ATOMIC_FMINIMUMNUM:
    case MIR_INST_ATOMIC_UINC_WRAP:
    case MIR_INST_ATOMIC_UDEC_WRAP: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        mir_emit_unuse(derived->addr);
        mir_emit_unuse(derived->value);
        break;
    }

    case MIR_INST_CMPXCHG:
    case MIR_INST_CMPXCHG_WEAK: {
        auto derived = container_of(inst, struct CmpXchgInst, inst);
        mir_emit_unuse(derived->addr);
        mir_emit_unuse(derived->expected);
        mir_emit_unuse(derived->desired);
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
        mir_block_del_pred(derived->then_block, block);
        mir_block_del_pred(derived->else_block, block);
        break;
    }

    case MIR_INST_SWITCH: {
        auto derived = container_of(inst, struct SwitchInst, inst);

        mir_emit_unuse(derived->cond);
        mir_block_del_pred(derived->else_block, block);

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

    case MIR_INST_RETURN: {
        auto derived = container_of(inst, struct ReturnInst, inst);
        mir_emit_unuse(derived->value);
        break;
    }

    case MIR_INST_ASSUME: {
        auto derived = container_of(inst, struct AssumeInst, inst);
        mir_emit_unuse(derived->cond);
        break;
    }

    case MIR_INST_ASSUME_ALIGNED: {
        auto derived = container_of(inst, struct AssumeAlignedInst, inst);
        mir_emit_unuse(derived->addr);
        mir_emit_unuse(derived->offset);
        break;
    }

    case MIR_INST_ASSUME_SEPARATE_STORAGE: {
        auto derived = container_of(inst, struct AssumeSeparateStorageInst, inst);
        mir_emit_unuse(derived->addr1);
        mir_emit_unuse(derived->addr2);
        break;
    }

    case MIR_INST_ALLOCA_DYNAMIC: {
        auto derived = container_of(inst, struct AllocaDynamicInst, inst);
        mir_emit_unuse(derived->count);
        break;
    }

    case MIR_INST_MEMCPY:
    case MIR_INST_MEMCPY_INLINE:
    case MIR_INST_MEMMOVE: {
        auto derived = container_of(inst, struct MemCpyInst, inst);
        mir_emit_unuse(derived->dst);
        mir_emit_unuse(derived->src);
        mir_emit_unuse(derived->len);
        break;
    }

    case MIR_INST_MEMSET:
    case MIR_INST_MEMSET_INLINE: {
        auto derived = container_of(inst, struct MemSetInst, inst);
        mir_emit_unuse(derived->dst);
        mir_emit_unuse(derived->val);
        mir_emit_unuse(derived->len);
        break;
    }

    case MIR_INST_VA_START:
    case MIR_INST_VA_END: {
        auto derived = container_of(inst, struct VAInst, inst);
        mir_emit_unuse(derived->addr);
        break;
    }

    case MIR_INST_VA_COPY: {
        auto derived = container_of(inst, struct VACopyInst, inst);
        mir_emit_unuse(derived->dst);
        mir_emit_unuse(derived->src);
        break;
    }

    case MIR_INST_VA_ARG: {
        auto derived = container_of(inst, struct VAArgInst, inst);
        mir_emit_unuse(derived->addr);
        break;
    }

    case MIR_INST_GETELEMENTPTR:
    case MIR_INST_GETELEMENTPTR_NUW: {
        auto derived = container_of(inst, struct GetElementPtrInst, inst);
        mir_emit_unuse(derived->addr);
        mir_values_unuse(derived->indices, derived->count);
        break;
    }

    case MIR_INST_EXTRACT_ELEMENT: {
        auto derived = container_of(inst, struct ExtractElementInst, inst);
        mir_emit_unuse(derived->vector);
        mir_emit_unuse(derived->index);
        break;
    }

    case MIR_INST_EXTRACT_MEMBER: {
        auto derived = container_of(inst, struct ExtractMemberInst, inst);
        mir_emit_unuse(derived->record);
        break;
    }

    case MIR_INST_INSERT_ELEMENT: {
        auto derived = container_of(inst, struct InsertElementInst, inst);
        mir_emit_unuse(derived->vector);
        mir_emit_unuse(derived->value);
        mir_emit_unuse(derived->index);
        break;
    }

    case MIR_INST_SHUFFLE_VECTOR: {
        auto derived = container_of(inst, struct ShuffleVectorInst, inst);
        mir_emit_unuse(derived->lhs);
        mir_emit_unuse(derived->rhs);
        break;
    }

    case MIR_INST_INSERT_MEMBER: {
        auto derived = container_of(inst, struct InsertMemberInst, inst);
        mir_emit_unuse(derived->record);
        mir_emit_unuse(derived->value);
        break;
    }

    case MIR_INST_PTRMASK: {
        auto derived = container_of(inst, struct PtrMaskInst, inst);
        mir_emit_unuse(derived->addr);
        mir_emit_unuse(derived->mask);
        break;
    }

    case MIR_INST_CALL: {
        auto derived = container_of(inst, struct CallInst, inst);
        mir_emit_unuse(derived->callee);
        mir_values_unuse(derived->args, derived->count);
        break;
    }

    case MIR_INST_OBJECT_SIZE: {
        auto derived = container_of(inst, struct ObjectSizeInst, inst);
        mir_emit_unuse(derived->addr);
        break;
    }

    case MIR_INST_FADD:
    case MIR_INST_FSUB:
    case MIR_INST_FMUL:
    case MIR_INST_FDIV:
    case MIR_INST_FMAXIMUMNUM:
    case MIR_INST_FMINIMUMNUM:
    case MIR_INST_FMAXNUM:
    case MIR_INST_FMINNUM:
    case MIR_INST_FMAXIMUM:
    case MIR_INST_FMINIMUM:
    case MIR_INST_FCOPYSIGN:
    case MIR_INST_ATAN2:
    case MIR_INST_FREM:
    case MIR_INST_POW:
    case MIR_INST_POWI:
    case MIR_INST_LDEXP:
    case MIR_INST_REDUCE_FADD:
    case MIR_INST_REDUCE_FADD_REASSOC:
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
    case MIR_INST_FCMP_ORD:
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

    case MIR_INST_IS_FP_CLASS: {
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
    case MIR_INST_EXP:
    case MIR_INST_EXP2:
    case MIR_INST_EXP10:
    case MIR_INST_LOG:
    case MIR_INST_LOG2:
    case MIR_INST_LOG10:
    case MIR_INST_SQRT:
    case MIR_INST_TRUNC:
    case MIR_INST_ROUND:
    case MIR_INST_ROUNDEVEN:
    case MIR_INST_RINT:
    case MIR_INST_NEARBYINT:
    case MIR_INST_FREXP:
    case MIR_INST_MODF:
    case MIR_INST_FNEG:
    case MIR_INST_INEG:
    case MIR_INST_INEG_NSW:
    case MIR_INST_BNOT:
    case MIR_INST_POPCNT:
    case MIR_INST_BSWAP:
    case MIR_INST_BITREV:
    case MIR_INST_CANONICALIZE:
    case MIR_INST_REDUCE_ADD:
    case MIR_INST_REDUCE_MUL:
    case MIR_INST_REDUCE_AND:
    case MIR_INST_REDUCE_OR:
    case MIR_INST_REDUCE_XOR:
    case MIR_INST_REDUCE_SMAX:
    case MIR_INST_REDUCE_SMIN:
    case MIR_INST_REDUCE_UMAX:
    case MIR_INST_REDUCE_UMIN:
    case MIR_INST_REDUCE_FMAX:
    case MIR_INST_REDUCE_FMIN:
    case MIR_INST_REDUCE_FMAXIMUM:
    case MIR_INST_REDUCE_FMINIMUM:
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
    case MIR_INST_FCVT_FROM_SINT:
    case MIR_INST_FCVT_FROM_UINT:
    case MIR_INST_FCVT_TO_SINT:
    case MIR_INST_FCVT_TO_UINT:
    case MIR_INST_LROUND:
    case MIR_INST_LLROUND:
    case MIR_INST_LRINT:
    case MIR_INST_LLRINT:
    case MIR_INST_FPROMOTE:
    case MIR_INST_FDEMOTE:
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
        mir_emit_unuse(derived->then_value);
        mir_emit_unuse(derived->else_value);
        break;
    }

    case MIR_INST_FMA:
    case MIR_INST_FMULADD: {
        auto derived = container_of(inst, struct FMulAddInst, inst);
        mir_emit_unuse(derived->a);
        mir_emit_unuse(derived->b);
        mir_emit_unuse(derived->c);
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

struct MirBlock *mir_block_new(struct MirBuilder *ctx)
{
    struct MirBlock *new = arena_bump(&ctx->module->arena, sizeof *new);
    INIT_LIST_HEAD(&new->insts);
    INIT_LIST_HEAD(&new->preds);
    return new;
}

static void mir_branch_replace(struct MirInst *inst, struct MirBlock *from, struct MirBlock *to)
{
    switch (inst->kind) {
    case MIR_INST_BR: {
        auto derived = container_of(inst, struct BrInst, inst);
        derived->block = to;
        return;
    }

    case MIR_INST_BRIF: {
        auto derived = container_of(inst, struct BrIfInst, inst);
        if (derived->then_block == from) {
            derived->then_block = to;
            return;
        }

        if (derived->else_block == from) {
            derived->else_block = to;
            return;
        }

        unreachable();
    }

    case MIR_INST_SWITCH: {
        auto derived = container_of(inst, struct SwitchInst, inst);
        if (derived->else_block == from) {
            derived->else_block = to;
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

void mir_block_replace(struct MirBlock *old, struct MirBlock *new)
{
    struct MirBlockPred *it;
    list_for_each_entry (it, &old->preds, node) {
        struct MirInst *inst = list_last_entry_or_null(&it->block->insts, struct MirInst, node);
        mir_branch_replace(inst, old, new);
    }

    list_splice_tail_init(&old->preds, &new->preds);
}

static struct MirParamValue *mir_function_param_new(struct MirModule *module, struct MirFunction *function,
                                                    struct MirType *type)
{
    struct MirParamValue *new = arena_bump(&module->arena, sizeof *new);
    mir_emit_init(&new->value, MIR_VALUE_PARAM, type);
    list_add_tail(&new->node, &function->params);
    return new;
}

void mir_builder_append(struct MirBuilder *ctx, struct MirBlock *block)
{
    struct MirFunction *fn = ctx->function;
    if (list_empty(&fn->blocks)) {
        ctx->alloca = &block->insts;

        auto type = container_of(fn->symbol->type, struct MirFunctionType, type);
        for (size_t i = 0; i < type->count; i++) {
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
}

static struct MirValue **mir_inst_operand(struct MirInst *inst, size_t index)
{
    switch (inst->kind) {
    case MIR_INST_LOAD:
        assert(index == 0);
        return &container_of(inst, struct LoadInst, inst)->addr;

    case MIR_INST_STORE: {
        assert(index < 2);
        auto derived = container_of(inst, struct StoreInst, inst);
        return index == 0 ? &derived->src : &derived->dst;
    }

    case MIR_INST_ATOMIC_XCHG:
    case MIR_INST_ATOMIC_ADD:
    case MIR_INST_ATOMIC_SUB:
    case MIR_INST_ATOMIC_AND:
    case MIR_INST_ATOMIC_NAND:
    case MIR_INST_ATOMIC_OR:
    case MIR_INST_ATOMIC_XOR:
    case MIR_INST_ATOMIC_SMAX:
    case MIR_INST_ATOMIC_SMIN:
    case MIR_INST_ATOMIC_UMAX:
    case MIR_INST_ATOMIC_UMIN:
    case MIR_INST_ATOMIC_FADD:
    case MIR_INST_ATOMIC_FSUB:
    case MIR_INST_ATOMIC_FMAX:
    case MIR_INST_ATOMIC_FMIN:
    case MIR_INST_ATOMIC_FMAXIMUM:
    case MIR_INST_ATOMIC_FMINIMUM:
    case MIR_INST_ATOMIC_FMAXIMUMNUM:
    case MIR_INST_ATOMIC_FMINIMUMNUM:
    case MIR_INST_ATOMIC_UINC_WRAP:
    case MIR_INST_ATOMIC_UDEC_WRAP: {
        assert(index < 2);
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        return index == 0 ? &derived->addr : &derived->value;
    }

    case MIR_INST_CMPXCHG:
    case MIR_INST_CMPXCHG_WEAK: {
        assert(index < 3);
        auto derived = container_of(inst, struct CmpXchgInst, inst);
        return index == 0 ? &derived->addr : index == 1 ? &derived->expected : &derived->desired;
    }

    case MIR_INST_BRIF:
        assert(index == 0);
        return &container_of(inst, struct BrIfInst, inst)->cond;

    case MIR_INST_SWITCH:
        assert(index == 0);
        return &container_of(inst, struct SwitchInst, inst)->cond;

    case MIR_INST_RETURN:
        assert(index == 0);
        return &container_of(inst, struct ReturnInst, inst)->value;

    case MIR_INST_ASSUME:
        assert(index == 0);
        return &container_of(inst, struct AssumeInst, inst)->cond;

    case MIR_INST_ASSUME_ALIGNED: {
        assert(index < 2);
        auto derived = container_of(inst, struct AssumeAlignedInst, inst);
        return index == 0 ? &derived->addr : &derived->offset;
    }

    case MIR_INST_ASSUME_SEPARATE_STORAGE: {
        assert(index < 2);
        auto derived = container_of(inst, struct AssumeSeparateStorageInst, inst);
        return index == 0 ? &derived->addr1 : &derived->addr2;
    }

    case MIR_INST_ALLOCA_DYNAMIC:
        assert(index == 0);
        return &container_of(inst, struct AllocaDynamicInst, inst)->count;

    case MIR_INST_MEMCPY:
    case MIR_INST_MEMCPY_INLINE:
    case MIR_INST_MEMMOVE: {
        assert(index < 3);
        auto derived = container_of(inst, struct MemCpyInst, inst);
        return index == 0 ? &derived->dst : index == 1 ? &derived->src : &derived->len;
    }

    case MIR_INST_MEMSET:
    case MIR_INST_MEMSET_INLINE: {
        assert(index < 3);
        auto derived = container_of(inst, struct MemSetInst, inst);
        return index == 0 ? &derived->dst : index == 1 ? &derived->val : &derived->len;
    }

    case MIR_INST_VA_START:
    case MIR_INST_VA_END:
        assert(index == 0);
        return &container_of(inst, struct VAInst, inst)->addr;

    case MIR_INST_VA_COPY: {
        assert(index < 2);
        auto derived = container_of(inst, struct VACopyInst, inst);
        return index == 0 ? &derived->dst : &derived->src;
    }

    case MIR_INST_VA_ARG:
        assert(index == 0);
        return &container_of(inst, struct VAArgInst, inst)->addr;

    case MIR_INST_EXTRACT_ELEMENT: {
        assert(index < 2);
        auto derived = container_of(inst, struct ExtractElementInst, inst);
        return index == 0 ? &derived->vector : &derived->index;
    }

    case MIR_INST_EXTRACT_MEMBER:
        assert(index == 0);
        return &container_of(inst, struct ExtractMemberInst, inst)->record;

    case MIR_INST_INSERT_ELEMENT: {
        assert(index < 3);
        auto derived = container_of(inst, struct InsertElementInst, inst);
        return index == 0 ? &derived->vector : index == 1 ? &derived->value : &derived->index;
    }

    case MIR_INST_SHUFFLE_VECTOR: {
        assert(index < 2);
        auto derived = container_of(inst, struct ShuffleVectorInst, inst);
        return index == 0 ? &derived->lhs : &derived->rhs;
    }

    case MIR_INST_INSERT_MEMBER: {
        assert(index < 2);
        auto derived = container_of(inst, struct InsertMemberInst, inst);
        return index == 0 ? &derived->record : &derived->value;
    }

    case MIR_INST_PTRMASK: {
        assert(index < 2);
        auto derived = container_of(inst, struct PtrMaskInst, inst);
        return index == 0 ? &derived->addr : &derived->mask;
    }

    case MIR_INST_OBJECT_SIZE:
        assert(index == 0);
        return &container_of(inst, struct ObjectSizeInst, inst)->addr;

    case MIR_INST_IS_FP_CLASS:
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
        return index == 0 ? &derived->cond : index == 1 ? &derived->then_value : &derived->else_value;
    }

    case MIR_INST_FMA:
    case MIR_INST_FMULADD: {
        assert(index < 3);
        auto derived = container_of(inst, struct FMulAddInst, inst);
        return index == 0 ? &derived->a : index == 1 ? &derived->b : &derived->c;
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
        assert(index <= gep->count);
        return index == 0 ? &gep->addr : &gep->indices[index - 1];
    }

    case MIR_INST_CALL: {
        auto call = container_of(inst, struct CallInst, inst);
        assert(index <= call->count);
        return index == call->count ? &call->callee : &call->args[index];
    }

    case MIR_INST_FADD:
    case MIR_INST_FSUB:
    case MIR_INST_FMUL:
    case MIR_INST_FDIV:
    case MIR_INST_FMAXIMUMNUM:
    case MIR_INST_FMINIMUMNUM:
    case MIR_INST_FMAXNUM:
    case MIR_INST_FMINNUM:
    case MIR_INST_FMAXIMUM:
    case MIR_INST_FMINIMUM:
    case MIR_INST_FCOPYSIGN:
    case MIR_INST_ATAN2:
    case MIR_INST_FREM:
    case MIR_INST_POW:
    case MIR_INST_POWI:
    case MIR_INST_LDEXP:
    case MIR_INST_REDUCE_FADD:
    case MIR_INST_REDUCE_FADD_REASSOC:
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
    case MIR_INST_FCMP_ORD:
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
    case MIR_INST_EXP:
    case MIR_INST_EXP2:
    case MIR_INST_EXP10:
    case MIR_INST_LOG:
    case MIR_INST_LOG2:
    case MIR_INST_LOG10:
    case MIR_INST_SQRT:
    case MIR_INST_TRUNC:
    case MIR_INST_ROUND:
    case MIR_INST_ROUNDEVEN:
    case MIR_INST_RINT:
    case MIR_INST_NEARBYINT:
    case MIR_INST_FREXP:
    case MIR_INST_MODF:
    case MIR_INST_FNEG:
    case MIR_INST_INEG:
    case MIR_INST_INEG_NSW:
    case MIR_INST_BNOT:
    case MIR_INST_POPCNT:
    case MIR_INST_BSWAP:
    case MIR_INST_BITREV:
    case MIR_INST_CANONICALIZE:
    case MIR_INST_REDUCE_ADD:
    case MIR_INST_REDUCE_MUL:
    case MIR_INST_REDUCE_AND:
    case MIR_INST_REDUCE_OR:
    case MIR_INST_REDUCE_XOR:
    case MIR_INST_REDUCE_SMAX:
    case MIR_INST_REDUCE_SMIN:
    case MIR_INST_REDUCE_UMAX:
    case MIR_INST_REDUCE_UMIN:
    case MIR_INST_REDUCE_FMAX:
    case MIR_INST_REDUCE_FMIN:
    case MIR_INST_REDUCE_FMAXIMUM:
    case MIR_INST_REDUCE_FMINIMUM:
    case MIR_INST_IS_CONSTANT:
        assert(index == 0);
        return &container_of(inst, struct UnaryInst, inst)->value;

    case MIR_INST_IREDUCE:
    case MIR_INST_SEXTEND:
    case MIR_INST_UEXTEND:
    case MIR_INST_FCVT_FROM_SINT:
    case MIR_INST_FCVT_FROM_UINT:
    case MIR_INST_FCVT_TO_SINT:
    case MIR_INST_FCVT_TO_UINT:
    case MIR_INST_LROUND:
    case MIR_INST_LLROUND:
    case MIR_INST_LRINT:
    case MIR_INST_LLRINT:
    case MIR_INST_FPROMOTE:
    case MIR_INST_FDEMOTE:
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

static void mir_emit_use(struct MirValue **dest, struct MirValue *src)
{
    if (src) {
        src->num_uses++;
    }
    *dest = src;
}

void mir_set_operand(struct MirInst *inst, size_t index, struct MirValue *value)
{
    struct MirValue **operand = mir_inst_operand(inst, index);
    mir_emit_unuse(*operand);
    mir_emit_use(operand, value);
}

static void mir_check_atomic(const char *name, struct MirType *type, u64 alignment, enum MirAtomicOrdering ordering)
{
    if (!mir_type_is_integer(type) && !mir_type_is_floating(type) && !mir_type_is_pointer(type))
        report_fatal_error("MIR '%s' requires a scalar integer, floating-point or pointer value", name);

    u64 bits = mir_type_bitsof(type);
    if (bits < 8 || !is_power_of_2(bits))
        report_fatal_error("MIR '%s' requires a value whose width is a power of two of at least 8 bits", name);

    if (!is_power_of_2(alignment))
        report_fatal_error("MIR '%s' requires a power-of-two alignment", name);

    if (ordering == MIR_ATOMIC_NONE)
        report_fatal_error("MIR '%s' requires an atomic ordering", name);
}

void mir_set_ordering(struct MirInst *inst, enum MirAtomicOrdering ordering)
{
    if (!inst)
        return;

    switch (inst->kind) {
    case MIR_INST_LOAD: {
        if (ordering == MIR_ATOMIC_RELEASE || ordering == MIR_ATOMIC_ACQ_REL)
            report_fatal_error("MIR 'load' requires a relaxed, acquire or seq_cst ordering");

        auto derived = container_of(inst, struct LoadInst, inst);
        mir_check_atomic("load", derived->type, derived->alignment, ordering);
        break;
    }

    case MIR_INST_STORE: {
        if (ordering == MIR_ATOMIC_ACQUIRE || ordering == MIR_ATOMIC_ACQ_REL)
            report_fatal_error("MIR 'store' requires a relaxed, release or seq_cst ordering");

        auto derived = container_of(inst, struct StoreInst, inst);
        mir_check_atomic("store", derived->src->type, derived->alignment, ordering);
        break;
    }

    default:
        report_fatal_error("MIR 'set_ordering' requires a load or store");
    }

    inst->ordering = ordering;
}

static bool block_terminated(struct MirBuilder *ctx)
{
    return !ctx->current;
}

static void mir_inst_init(struct MirInst *new, enum MirInstKind kind, struct list_head *next)
{
    new->kind = kind;
    new->ordering = MIR_ATOMIC_NONE;
    list_add_tail(&new->node, next);
}

static struct MirInst *mir_emit_fence_impl(struct MirBuilder *ctx, enum MirInstKind kind,
                                           enum MirAtomicOrdering ordering)
{
    struct MirInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(new, kind, &ctx->current->insts);
    new->ordering = ordering;
    return new;
}

struct MirInst *mir_emit_fence(struct MirBuilder *ctx, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (ordering == MIR_ATOMIC_NONE || ordering == MIR_ATOMIC_RELAXED)
        report_fatal_error("MIR 'fence' requires an acquire, release, acq_rel or seq_cst ordering");

    return mir_emit_fence_impl(ctx, MIR_INST_FENCE, ordering);
}

struct MirInst *mir_emit_fence_singlethread(struct MirBuilder *ctx, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (ordering == MIR_ATOMIC_NONE || ordering == MIR_ATOMIC_RELAXED)
        report_fatal_error("MIR 'fence_singlethread' requires an acquire, release, acq_rel or seq_cst ordering");

    return mir_emit_fence_impl(ctx, MIR_INST_FENCE_SINGLETHREAD, ordering);
}

struct MirInst *mir_emit_unreachable(struct MirBuilder *ctx)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(new, MIR_INST_UNREACHABLE, &ctx->current->insts);
    mir_builder_clear(ctx);
    return new;
}

static struct MirValue *mir_emit_new(struct MirModule *module, struct MirInst *inst, struct MirType *type)
{
    struct MirInstValue *new = arena_bump(&module->arena, sizeof *new);
    mir_emit_init(&new->value, MIR_VALUE_INST, type);
    new->inst = inst;
    return &new->value;
}

struct MirValue *mir_emit_alloca(struct MirBuilder *ctx, struct MirType *type, u64 alignment)
{
    if (!is_power_of_2(alignment))
        report_fatal_error("MIR 'alloca' requires a power-of-two alignment");

    struct AllocaInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_ALLOCA, ctx->alloca->next);
    new->alignment = alignment;
    new->type = type;
    ctx->alloca = &new->node;
    return mir_emit_new(ctx->module, &new->inst, mir_type_ptr());
}

struct MirValue *mir_emit_alloca_dynamic(struct MirBuilder *ctx, struct MirType *type, struct MirValue *count,
                                         u64 alignment)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_equal(count->type, mir_type_i64()))
        report_fatal_error("MIR 'alloca_dynamic' requires an i64 count");

    if (!is_power_of_2(alignment))
        report_fatal_error("MIR 'alloca_dynamic' requires a power-of-two alignment");

    struct AllocaDynamicInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_ALLOCA_DYNAMIC, &ctx->current->insts);
    new->type = type;
    new->alignment = alignment;
    mir_emit_use(&new->count, count);
    return mir_emit_new(ctx->module, &new->inst, mir_type_ptr());
}

struct MirValue *mir_emit_load(struct MirBuilder *ctx, struct MirType *type, struct MirValue *addr, u64 alignment)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'load' requires a pointer address");

    if (!is_power_of_2(alignment))
        report_fatal_error("MIR 'load' requires a power-of-two alignment");

    struct LoadInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_LOAD, &ctx->current->insts);
    new->type = type;
    new->alignment = alignment;
    mir_emit_use(&new->addr, addr);
    return mir_emit_new(ctx->module, &new->inst, type);
}

struct MirInst *mir_emit_store(struct MirBuilder *ctx, struct MirValue *dst, struct MirValue *src, u64 alignment)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(dst->type))
        report_fatal_error("MIR 'store' requires a pointer address");

    if (!is_power_of_2(alignment))
        report_fatal_error("MIR 'store' requires a power-of-two alignment");

    struct StoreInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_STORE, &ctx->current->insts);
    new->alignment = alignment;
    mir_emit_use(&new->dst, dst);
    mir_emit_use(&new->src, src);
    return &new->inst;
}

static struct MirValue *mir_emit_atomic_rmw(struct MirBuilder *ctx, enum MirInstKind kind, struct MirValue *addr,
                                            struct MirValue *value, u64 alignment, enum MirAtomicOrdering ordering)
{
    struct AtomicRMWInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, kind, &ctx->current->insts);
    new->ordering = ordering;
    new->alignment = alignment;
    mir_emit_use(&new->addr, addr);
    mir_emit_use(&new->value, value);
    return mir_emit_new(ctx->module, &new->inst, value->type);
}

struct MirValue *mir_emit_atomic_xchg(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                      u64 alignment, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'atomic_xchg' requires a pointer address");

    if (!mir_type_is_integer(value->type) && !mir_type_is_floating(value->type) && !mir_type_is_pointer(value->type))
        report_fatal_error("MIR 'atomic_xchg' requires a scalar integer, floating-point or pointer value");

    mir_check_atomic("atomic_xchg", value->type, alignment, ordering);
    return mir_emit_atomic_rmw(ctx, MIR_INST_ATOMIC_XCHG, addr, value, alignment, ordering);
}

struct MirValue *mir_emit_atomic_add(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                     u64 alignment, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'atomic_add' requires a pointer address");

    if (!mir_type_is_integer(value->type))
        report_fatal_error("MIR 'atomic_add' requires a scalar integer value");

    mir_check_atomic("atomic_add", value->type, alignment, ordering);
    return mir_emit_atomic_rmw(ctx, MIR_INST_ATOMIC_ADD, addr, value, alignment, ordering);
}

struct MirValue *mir_emit_atomic_sub(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                     u64 alignment, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'atomic_sub' requires a pointer address");

    if (!mir_type_is_integer(value->type))
        report_fatal_error("MIR 'atomic_sub' requires a scalar integer value");

    mir_check_atomic("atomic_sub", value->type, alignment, ordering);
    return mir_emit_atomic_rmw(ctx, MIR_INST_ATOMIC_SUB, addr, value, alignment, ordering);
}

struct MirValue *mir_emit_atomic_and(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                     u64 alignment, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'atomic_and' requires a pointer address");

    if (!mir_type_is_integer(value->type))
        report_fatal_error("MIR 'atomic_and' requires a scalar integer value");

    mir_check_atomic("atomic_and", value->type, alignment, ordering);
    return mir_emit_atomic_rmw(ctx, MIR_INST_ATOMIC_AND, addr, value, alignment, ordering);
}

struct MirValue *mir_emit_atomic_nand(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                      u64 alignment, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'atomic_nand' requires a pointer address");

    if (!mir_type_is_integer(value->type))
        report_fatal_error("MIR 'atomic_nand' requires a scalar integer value");

    mir_check_atomic("atomic_nand", value->type, alignment, ordering);
    return mir_emit_atomic_rmw(ctx, MIR_INST_ATOMIC_NAND, addr, value, alignment, ordering);
}

struct MirValue *mir_emit_atomic_or(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                    u64 alignment, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'atomic_or' requires a pointer address");

    if (!mir_type_is_integer(value->type))
        report_fatal_error("MIR 'atomic_or' requires a scalar integer value");

    mir_check_atomic("atomic_or", value->type, alignment, ordering);
    return mir_emit_atomic_rmw(ctx, MIR_INST_ATOMIC_OR, addr, value, alignment, ordering);
}

struct MirValue *mir_emit_atomic_xor(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                     u64 alignment, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'atomic_xor' requires a pointer address");

    if (!mir_type_is_integer(value->type))
        report_fatal_error("MIR 'atomic_xor' requires a scalar integer value");

    mir_check_atomic("atomic_xor", value->type, alignment, ordering);
    return mir_emit_atomic_rmw(ctx, MIR_INST_ATOMIC_XOR, addr, value, alignment, ordering);
}

struct MirValue *mir_emit_atomic_smax(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                      u64 alignment, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'atomic_smax' requires a pointer address");

    if (!mir_type_is_integer(value->type))
        report_fatal_error("MIR 'atomic_smax' requires a scalar integer value");

    mir_check_atomic("atomic_smax", value->type, alignment, ordering);
    return mir_emit_atomic_rmw(ctx, MIR_INST_ATOMIC_SMAX, addr, value, alignment, ordering);
}

struct MirValue *mir_emit_atomic_smin(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                      u64 alignment, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'atomic_smin' requires a pointer address");

    if (!mir_type_is_integer(value->type))
        report_fatal_error("MIR 'atomic_smin' requires a scalar integer value");

    mir_check_atomic("atomic_smin", value->type, alignment, ordering);
    return mir_emit_atomic_rmw(ctx, MIR_INST_ATOMIC_SMIN, addr, value, alignment, ordering);
}

struct MirValue *mir_emit_atomic_umax(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                      u64 alignment, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'atomic_umax' requires a pointer address");

    if (!mir_type_is_integer(value->type))
        report_fatal_error("MIR 'atomic_umax' requires a scalar integer value");

    mir_check_atomic("atomic_umax", value->type, alignment, ordering);
    return mir_emit_atomic_rmw(ctx, MIR_INST_ATOMIC_UMAX, addr, value, alignment, ordering);
}

struct MirValue *mir_emit_atomic_umin(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                      u64 alignment, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'atomic_umin' requires a pointer address");

    if (!mir_type_is_integer(value->type))
        report_fatal_error("MIR 'atomic_umin' requires a scalar integer value");

    mir_check_atomic("atomic_umin", value->type, alignment, ordering);
    return mir_emit_atomic_rmw(ctx, MIR_INST_ATOMIC_UMIN, addr, value, alignment, ordering);
}

struct MirValue *mir_emit_atomic_fadd(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                      u64 alignment, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'atomic_fadd' requires a pointer address");

    if (!mir_type_is_floating(value->type))
        report_fatal_error("MIR 'atomic_fadd' requires a scalar floating-point value");

    mir_check_atomic("atomic_fadd", value->type, alignment, ordering);
    return mir_emit_atomic_rmw(ctx, MIR_INST_ATOMIC_FADD, addr, value, alignment, ordering);
}

struct MirValue *mir_emit_atomic_fsub(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                      u64 alignment, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'atomic_fsub' requires a pointer address");

    if (!mir_type_is_floating(value->type))
        report_fatal_error("MIR 'atomic_fsub' requires a scalar floating-point value");

    mir_check_atomic("atomic_fsub", value->type, alignment, ordering);
    return mir_emit_atomic_rmw(ctx, MIR_INST_ATOMIC_FSUB, addr, value, alignment, ordering);
}

struct MirValue *mir_emit_atomic_fmax(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                      u64 alignment, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'atomic_fmax' requires a pointer address");

    if (!mir_type_is_floating(value->type))
        report_fatal_error("MIR 'atomic_fmax' requires a scalar floating-point value");

    mir_check_atomic("atomic_fmax", value->type, alignment, ordering);
    return mir_emit_atomic_rmw(ctx, MIR_INST_ATOMIC_FMAX, addr, value, alignment, ordering);
}

struct MirValue *mir_emit_atomic_fmin(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                      u64 alignment, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'atomic_fmin' requires a pointer address");

    if (!mir_type_is_floating(value->type))
        report_fatal_error("MIR 'atomic_fmin' requires a scalar floating-point value");

    mir_check_atomic("atomic_fmin", value->type, alignment, ordering);
    return mir_emit_atomic_rmw(ctx, MIR_INST_ATOMIC_FMIN, addr, value, alignment, ordering);
}

struct MirValue *mir_emit_atomic_fmaximum(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                          u64 alignment, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'atomic_fmaximum' requires a pointer address");

    if (!mir_type_is_floating(value->type))
        report_fatal_error("MIR 'atomic_fmaximum' requires a scalar floating-point value");

    mir_check_atomic("atomic_fmaximum", value->type, alignment, ordering);
    return mir_emit_atomic_rmw(ctx, MIR_INST_ATOMIC_FMAXIMUM, addr, value, alignment, ordering);
}

struct MirValue *mir_emit_atomic_fminimum(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                          u64 alignment, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'atomic_fminimum' requires a pointer address");

    if (!mir_type_is_floating(value->type))
        report_fatal_error("MIR 'atomic_fminimum' requires a scalar floating-point value");

    mir_check_atomic("atomic_fminimum", value->type, alignment, ordering);
    return mir_emit_atomic_rmw(ctx, MIR_INST_ATOMIC_FMINIMUM, addr, value, alignment, ordering);
}

struct MirValue *mir_emit_atomic_fmaximumnum(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                             u64 alignment, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'atomic_fmaximumnum' requires a pointer address");

    if (!mir_type_is_floating(value->type))
        report_fatal_error("MIR 'atomic_fmaximumnum' requires a scalar floating-point value");

    mir_check_atomic("atomic_fmaximumnum", value->type, alignment, ordering);
    return mir_emit_atomic_rmw(ctx, MIR_INST_ATOMIC_FMAXIMUMNUM, addr, value, alignment, ordering);
}

struct MirValue *mir_emit_atomic_fminimumnum(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                             u64 alignment, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'atomic_fminimumnum' requires a pointer address");

    if (!mir_type_is_floating(value->type))
        report_fatal_error("MIR 'atomic_fminimumnum' requires a scalar floating-point value");

    mir_check_atomic("atomic_fminimumnum", value->type, alignment, ordering);
    return mir_emit_atomic_rmw(ctx, MIR_INST_ATOMIC_FMINIMUMNUM, addr, value, alignment, ordering);
}

struct MirValue *mir_emit_atomic_uinc_wrap(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                           u64 alignment, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'atomic_uinc_wrap' requires a pointer address");

    if (!mir_type_is_integer(value->type))
        report_fatal_error("MIR 'atomic_uinc_wrap' requires a scalar integer value");

    mir_check_atomic("atomic_uinc_wrap", value->type, alignment, ordering);
    return mir_emit_atomic_rmw(ctx, MIR_INST_ATOMIC_UINC_WRAP, addr, value, alignment, ordering);
}

struct MirValue *mir_emit_atomic_udec_wrap(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                           u64 alignment, enum MirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'atomic_udec_wrap' requires a pointer address");

    if (!mir_type_is_integer(value->type))
        report_fatal_error("MIR 'atomic_udec_wrap' requires a scalar integer value");

    mir_check_atomic("atomic_udec_wrap", value->type, alignment, ordering);
    return mir_emit_atomic_rmw(ctx, MIR_INST_ATOMIC_UDEC_WRAP, addr, value, alignment, ordering);
}

static struct MirValue *mir_emit_cmpxchg_impl(struct MirBuilder *ctx, enum MirInstKind kind, struct MirValue *addr,
                                              struct MirValue *expected, struct MirValue *desired, u64 alignment,
                                              enum MirAtomicOrdering success, enum MirAtomicOrdering failure)
{
    struct CmpXchgInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, kind, &ctx->current->insts);

    new->failure = failure;
    new->ordering = success;
    new->alignment = alignment;

    mir_emit_use(&new->addr, addr);
    mir_emit_use(&new->expected, expected);
    mir_emit_use(&new->desired, desired);

    struct MirType *fields[] = {expected->type, mir_type_i1()};
    struct MirType *type = &mir_type_struct(ctx->module, fields, 2, false)->type;
    return mir_emit_new(ctx->module, &new->inst, type);
}

struct MirValue *mir_emit_cmpxchg(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *expected,
                                  struct MirValue *desired, u64 alignment, enum MirAtomicOrdering success,
                                  enum MirAtomicOrdering failure)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'cmpxchg' requires a pointer address");

    if (!mir_type_is_integer(expected->type) && !mir_type_is_pointer(expected->type))
        report_fatal_error("MIR 'cmpxchg' requires scalar integer or pointer values");

    if (!mir_type_equal(expected->type, desired->type))
        report_fatal_error("MIR 'cmpxchg' requires values of the same type");

    if (failure != MIR_ATOMIC_RELAXED && failure != MIR_ATOMIC_ACQUIRE && failure != MIR_ATOMIC_SEQ_CST)
        report_fatal_error("MIR 'cmpxchg' requires a relaxed, acquire or seq_cst failure ordering");

    mir_check_atomic("cmpxchg", expected->type, alignment, success);
    return mir_emit_cmpxchg_impl(ctx, MIR_INST_CMPXCHG, addr, expected, desired, alignment, success, failure);
}

struct MirValue *mir_emit_cmpxchg_weak(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *expected,
                                       struct MirValue *desired, u64 alignment, enum MirAtomicOrdering success,
                                       enum MirAtomicOrdering failure)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'cmpxchg_weak' requires a pointer address");

    if (!mir_type_is_integer(expected->type) && !mir_type_is_pointer(expected->type))
        report_fatal_error("MIR 'cmpxchg_weak' requires scalar integer or pointer values");

    if (!mir_type_equal(expected->type, desired->type))
        report_fatal_error("MIR 'cmpxchg_weak' requires values of the same type");

    if (failure != MIR_ATOMIC_RELAXED && failure != MIR_ATOMIC_ACQUIRE && failure != MIR_ATOMIC_SEQ_CST)
        report_fatal_error("MIR 'cmpxchg_weak' requires a relaxed, acquire or seq_cst failure ordering");

    mir_check_atomic("cmpxchg_weak", expected->type, alignment, success);
    return mir_emit_cmpxchg_impl(ctx, MIR_INST_CMPXCHG_WEAK, addr, expected, desired, alignment, success, failure);
}

static struct MirInst *mir_emit_memcpy_impl(struct MirBuilder *ctx, enum MirInstKind kind, struct MirValue *dst,
                                            u64 dst_alignment, struct MirValue *src, u64 src_alignment,
                                            struct MirValue *len)
{
    struct MemCpyInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, kind, &ctx->current->insts);
    new->src_alignment = src_alignment;
    new->dst_alignment = dst_alignment;
    mir_emit_use(&new->src, src);
    mir_emit_use(&new->dst, dst);
    mir_emit_use(&new->len, len);
    return &new->inst;
}

struct MirInst *mir_emit_memcpy(struct MirBuilder *ctx, struct MirValue *dst, u64 dst_alignment, struct MirValue *src,
                                u64 src_alignment, struct MirValue *len)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(dst->type) || !mir_type_is_pointer(src->type))
        report_fatal_error("MIR 'memcpy' requires pointer addresses");

    if (!mir_type_is_integer(len->type))
        report_fatal_error("MIR 'memcpy' requires a scalar integer length");

    if (!is_power_of_2(dst_alignment) || !is_power_of_2(src_alignment))
        report_fatal_error("MIR 'memcpy' requires power-of-two alignments");

    return mir_emit_memcpy_impl(ctx, MIR_INST_MEMCPY, dst, dst_alignment, src, src_alignment, len);
}

struct MirInst *mir_emit_memcpy_inline(struct MirBuilder *ctx, struct MirValue *dst, u64 dst_alignment,
                                       struct MirValue *src, u64 src_alignment, struct MirValue *len)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(dst->type) || !mir_type_is_pointer(src->type))
        report_fatal_error("MIR 'memcpy_inline' requires pointer addresses");

    if (len->kind != MIR_VALUE_INTEGER || !mir_type_equal(len->type, mir_type_i64()))
        report_fatal_error("MIR 'memcpy_inline' requires a constant i64 length");

    if (!is_power_of_2(dst_alignment) || !is_power_of_2(src_alignment))
        report_fatal_error("MIR 'memcpy_inline' requires power-of-two alignments");

    return mir_emit_memcpy_impl(ctx, MIR_INST_MEMCPY_INLINE, dst, dst_alignment, src, src_alignment, len);
}

struct MirInst *mir_emit_memmove(struct MirBuilder *ctx, struct MirValue *dst, u64 dst_alignment, struct MirValue *src,
                                 u64 src_alignment, struct MirValue *len)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(dst->type) || !mir_type_is_pointer(src->type))
        report_fatal_error("MIR 'memmove' requires pointer addresses");

    if (!mir_type_is_integer(len->type))
        report_fatal_error("MIR 'memmove' requires a scalar integer length");

    if (!is_power_of_2(dst_alignment) || !is_power_of_2(src_alignment))
        report_fatal_error("MIR 'memmove' requires power-of-two alignments");

    return mir_emit_memcpy_impl(ctx, MIR_INST_MEMMOVE, dst, dst_alignment, src, src_alignment, len);
}

static struct MirInst *mir_emit_memset_impl(struct MirBuilder *ctx, enum MirInstKind kind, struct MirValue *dst,
                                            struct MirValue *val, struct MirValue *len, u64 alignment)
{
    struct MemSetInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, kind, &ctx->current->insts);
    new->alignment = alignment;
    mir_emit_use(&new->dst, dst);
    mir_emit_use(&new->val, val);
    mir_emit_use(&new->len, len);
    return &new->inst;
}

struct MirInst *mir_emit_memset(struct MirBuilder *ctx, struct MirValue *dst, struct MirValue *val,
                                struct MirValue *len, u64 alignment)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(dst->type))
        report_fatal_error("MIR 'memset' requires a pointer address");

    if (!mir_type_equal(val->type, mir_type_i8()))
        report_fatal_error("MIR 'memset' requires an i8 value");

    if (!mir_type_is_integer(len->type))
        report_fatal_error("MIR 'memset' requires a scalar integer length");

    if (!is_power_of_2(alignment))
        report_fatal_error("MIR 'memset' requires a power-of-two alignment");

    return mir_emit_memset_impl(ctx, MIR_INST_MEMSET, dst, val, len, alignment);
}

struct MirInst *mir_emit_memset_inline(struct MirBuilder *ctx, struct MirValue *dst, struct MirValue *val,
                                       struct MirValue *len, u64 alignment)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(dst->type))
        report_fatal_error("MIR 'memset_inline' requires a pointer address");

    if (!mir_type_equal(val->type, mir_type_i8()))
        report_fatal_error("MIR 'memset_inline' requires an i8 value");

    if (len->kind != MIR_VALUE_INTEGER || !mir_type_equal(len->type, mir_type_i64()))
        report_fatal_error("MIR 'memset_inline' requires a constant i64 length");

    if (!is_power_of_2(alignment))
        report_fatal_error("MIR 'memset_inline' requires a power-of-two alignment");

    return mir_emit_memset_impl(ctx, MIR_INST_MEMSET_INLINE, dst, val, len, alignment);
}

static void mir_values_use(struct MirValue *dest[], struct MirValue *values[], size_t num_values)
{
    for (size_t i = 0; i < num_values; i++)
        mir_emit_use(&dest[i], values[i]);
}

static void mir_check_getelementptr(const char *name, struct MirType *type, struct MirValue *addr,
                                    struct MirValue *indices[], size_t num_indices)
{
    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR '%s' requires a pointer address", name);

    for (size_t i = 0; i < num_indices; i++) {
        struct MirValue *index = indices[i];
        if (!mir_type_is_integer(index->type))
            report_fatal_error("MIR '%s' requires scalar integer indices", name);

        if (i == 0)
            continue;

        if (mir_type_is_struct(type)) {
            if (index->kind != MIR_VALUE_INTEGER || !mir_type_equal(index->type, mir_type_i32()))
                report_fatal_error("MIR '%s' requires constant i32 indices for struct fields", name);

            auto derived = container_of(type, struct MirStructType, type);
            struct mpi field = container_of(index, struct MirIntegerValue, value)->number;

            if (mpi_to_u64(field) >= derived->count)
                report_fatal_error("MIR '%s' requires indices within the struct fields", name);

            type = derived->fields[mpi_to_u64(field)];
        } else if (mir_type_is_array(type)) {
            type = container_of(type, struct MirArrayType, type)->elem;
        } else if (mir_type_is_vector(type)) {
            type = container_of(type, struct MirVectorType, type)->elem;
        } else {
            report_fatal_error("MIR '%s' requires an array, struct or vector type for each following index", name);
        }
    }
}

static struct MirValue *mir_getelementptr(struct MirBuilder *ctx, enum MirInstKind kind, struct MirType *type,
                                          struct MirValue *addr, struct MirValue *indices[], size_t num_indices)
{
    struct GetElementPtrInst *new = arena_bump(&ctx->module->arena, struct_size(new, indices, num_indices));
    mir_inst_init(&new->inst, kind, &ctx->current->insts);
    new->type = type;
    new->count = num_indices;
    mir_emit_use(&new->addr, addr);
    mir_values_use(new->indices, indices, num_indices);
    return mir_emit_new(ctx->module, &new->inst, mir_type_ptr());
}

struct MirValue *mir_emit_getelementptr(struct MirBuilder *ctx, struct MirType *type, struct MirValue *addr,
                                        struct MirValue *indices[], size_t count)
{
    if (block_terminated(ctx))
        return nullptr;

    mir_check_getelementptr("getelementptr", type, addr, indices, count);
    return mir_getelementptr(ctx, MIR_INST_GETELEMENTPTR, type, addr, indices, count);
}

struct MirValue *mir_emit_getelementptr_nuw(struct MirBuilder *ctx, struct MirType *type, struct MirValue *addr,
                                            struct MirValue *indices[], size_t count)
{
    if (block_terminated(ctx))
        return nullptr;

    mir_check_getelementptr("getelementptr_nuw", type, addr, indices, count);
    return mir_getelementptr(ctx, MIR_INST_GETELEMENTPTR_NUW, type, addr, indices, count);
}

struct MirValue *mir_emit_ptradd(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *offset)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type) || !mir_type_is_integer(offset->type))
        report_fatal_error("MIR 'ptradd' requires a pointer address and a scalar integer offset");

    return mir_emit_getelementptr_nuw(ctx, mir_type_i8(), addr, &offset, 1);
}

static bool mir_type_same_shape(struct MirType *a, struct MirType *b)
{
    if (!mir_type_is_vector(a) || !mir_type_is_vector(b))
        return mir_type_is_vector(a) == mir_type_is_vector(b);

    auto t1 = container_of(a, struct MirVectorType, type);
    auto t2 = container_of(b, struct MirVectorType, type);
    return t1->count == t2->count;
}

struct MirValue *mir_emit_ptrmask(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *mask)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *pointer = mir_type_lane(addr->type);
    if (!mir_type_is_pointer(pointer))
        report_fatal_error("MIR 'ptrmask' requires a pointer or pointer vector address");

    struct MirType *lane = mir_type_lane(mask->type);
    if (!mir_type_equal(lane, mir_type_i64()) || !mir_type_same_shape(addr->type, mask->type))
        report_fatal_error("MIR 'ptrmask' requires an i64 mask with the same number of lanes as the address");

    struct PtrMaskInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_PTRMASK, &ctx->current->insts);
    mir_emit_use(&new->addr, addr);
    mir_emit_use(&new->mask, mask);
    return mir_emit_new(ctx->module, &new->inst, addr->type);
}

struct MirValue *mir_emit_object_size(struct MirBuilder *ctx, struct MirValue *addr, bool min, bool null_unknown,
                                      bool dynamic)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'object_size' requires a pointer address");

    struct ObjectSizeInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_OBJECT_SIZE, &ctx->current->insts);
    new->min = min;
    new->null_unknown = null_unknown;
    new->dynamic = dynamic;
    mir_emit_use(&new->addr, addr);
    return mir_emit_new(ctx->module, &new->inst, mir_type_i64());
}

struct MirInst *mir_emit_va_start(struct MirBuilder *ctx, struct MirValue *addr)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'va_start' requires a pointer address");

    struct VAInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_VA_START, &ctx->current->insts);
    mir_emit_use(&new->addr, addr);
    return &new->inst;
}

struct MirInst *mir_emit_va_end(struct MirBuilder *ctx, struct MirValue *addr)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'va_end' requires a pointer address");

    struct VAInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_VA_END, &ctx->current->insts);
    mir_emit_use(&new->addr, addr);
    return &new->inst;
}

struct MirInst *mir_emit_va_copy(struct MirBuilder *ctx, struct MirValue *dst, struct MirValue *src)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(dst->type) || !mir_type_is_pointer(src->type))
        report_fatal_error("MIR 'va_copy' requires pointer addresses");

    struct VACopyInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_VA_COPY, &ctx->current->insts);
    mir_emit_use(&new->dst, dst);
    mir_emit_use(&new->src, src);
    return &new->inst;
}

struct MirValue *mir_emit_va_arg(struct MirBuilder *ctx, struct MirValue *addr, struct MirType *type, u64 alignment)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!target_apple_aarch64(ctx->module->target))
        report_fatal_error("MIR 'va_arg' requires an Apple AArch64 target");

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'va_arg' requires a pointer address");

    if (!mir_type_is_scalar(type))
        report_fatal_error("MIR 'va_arg' requires a non-aggregate type");

    if (!is_power_of_2(alignment))
        report_fatal_error("MIR 'va_arg' requires a power-of-two alignment");

    struct VAArgInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_VA_ARG, &ctx->current->insts);
    new->type = type;
    new->alignment = alignment;
    mir_emit_use(&new->addr, addr);
    return mir_emit_new(ctx->module, &new->inst, type);
}

static u64 mir_member_count(struct MirType *type)
{
    if (mir_type_is_array(type))
        return container_of(type, struct MirArrayType, type)->count;

    if (mir_type_is_struct(type))
        return container_of(type, struct MirStructType, type)->count;

    return 0;
}

static struct MirType *mir_element_type(struct MirType *type, u32 index)
{
    if (mir_type_is_array(type)) {
        auto derived = container_of(type, struct MirArrayType, type);
        return derived->elem;
    }

    if (mir_type_is_struct(type)) {
        auto derived = container_of(type, struct MirStructType, type);
        return derived->fields[index];
    }

    unreachable();
}

struct MirValue *mir_emit_extract_member(struct MirBuilder *ctx, struct MirValue *record, u32 index)
{
    if (block_terminated(ctx))
        return nullptr;

    if (index >= mir_member_count(record->type))
        report_fatal_error("MIR 'extract_member' requires an array or struct operand and an index within its members");

    struct ExtractMemberInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_EXTRACT_MEMBER, &ctx->current->insts);
    new->index = index;
    mir_emit_use(&new->record, record);

    struct MirType *type = mir_element_type(record->type, index);
    return mir_emit_new(ctx->module, &new->inst, type);
}

struct MirValue *mir_emit_insert_member(struct MirBuilder *ctx, struct MirValue *record, struct MirValue *value,
                                        u32 index)
{
    if (block_terminated(ctx))
        return nullptr;

    if (index >= mir_member_count(record->type))
        report_fatal_error("MIR 'insert_member' requires an array or struct operand and an index within its members");

    struct MirType *member = mir_element_type(record->type, index);
    if (!mir_type_equal(value->type, member))
        report_fatal_error("MIR 'insert_member' requires a value of the member type");

    struct InsertMemberInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_INSERT_MEMBER, &ctx->current->insts);
    new->index = index;
    mir_emit_use(&new->record, record);
    mir_emit_use(&new->value, value);

    return mir_emit_new(ctx->module, &new->inst, record->type);
}

struct MirValue *mir_emit_extract_element(struct MirBuilder *ctx, struct MirValue *vector, struct MirValue *index)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_vector(vector->type))
        report_fatal_error("MIR 'extract_element' requires a vector operand");

    if (!mir_type_is_integer(index->type))
        report_fatal_error("MIR 'extract_element' requires a scalar integer index");

    auto type = container_of(vector->type, struct MirVectorType, type);
    struct ExtractElementInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_EXTRACT_ELEMENT, &ctx->current->insts);
    mir_emit_use(&new->vector, vector);
    mir_emit_use(&new->index, index);
    return mir_emit_new(ctx->module, &new->inst, type->elem);
}

struct MirValue *mir_emit_insert_element(struct MirBuilder *ctx, struct MirValue *vector, struct MirValue *value,
                                         struct MirValue *index)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_vector(vector->type))
        report_fatal_error("MIR 'insert_element' requires a vector operand");

    struct MirType *lane = mir_type_lane(vector->type);
    if (!mir_type_equal(value->type, lane))
        report_fatal_error("MIR 'insert_element' requires a value of the vector element type");

    if (!mir_type_is_integer(index->type))
        report_fatal_error("MIR 'insert_element' requires a scalar integer index");

    struct InsertElementInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_INSERT_ELEMENT, &ctx->current->insts);
    mir_emit_use(&new->vector, vector);
    mir_emit_use(&new->value, value);
    mir_emit_use(&new->index, index);
    return mir_emit_new(ctx->module, &new->inst, vector->type);
}

struct MirValue *mir_emit_shuffle_vector(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs, s32 mask[],
                                         u32 count)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_vector(lhs->type) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'shuffle_vector' requires vector operands of the same type");

    auto vector = container_of(lhs->type, struct MirVectorType, type);
    for (u32 i = 0; i < count; i++) {
        if (mask[i] < -1 || mask[i] >= s64(vector->count) * 2)
            report_fatal_error("MIR 'shuffle_vector' requires mask indices within the operand lanes or -1");
    }

    struct ShuffleVectorInst *new = arena_bump(&ctx->module->arena, struct_size(new, mask, count));
    mir_inst_init(&new->inst, MIR_INST_SHUFFLE_VECTOR, &ctx->current->insts);
    new->count = count;
    mir_emit_use(&new->lhs, lhs);
    mir_emit_use(&new->rhs, rhs);
    memcpy(new->mask, mask, count * sizeof(s32));

    struct MirVectorType *type = mir_type_vector(ctx->module, vector->elem, count);
    return mir_emit_new(ctx->module, &new->inst, &type->type);
}

static struct MirValue *mir_unary_type(struct MirBuilder *ctx, enum MirInstKind kind, struct MirType *type,
                                       struct MirValue *value)
{
    struct UnaryInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, kind, &ctx->current->insts);
    mir_emit_use(&new->value, value);
    return mir_emit_new(ctx->module, &new->inst, type);
}

static bool mir_is_integer(struct MirValue *value, struct mpi *num)
{
    if (!mir_type_is_integer(value->type))
        return false;

    auto type = container_of(value->type, struct MirIntegerType, type);
    switch (value->kind) {
    case MIR_VALUE_INTEGER: {
        *num = container_of(value, struct MirIntegerValue, value)->number;

        if (num->size > type->size)
            *num = mpi_ireduce(*num, type->size);

        if (num->size < type->size)
            *num = mpi_uextend(*num, type->size);

        return true;
    }

    default:
        return false;
    }
}

struct MirValue *mir_emit_ineg(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_integer(lane))
        report_fatal_error("MIR 'ineg' requires an integer or integer vector operand");

    struct mpi num;
    if (mir_is_integer(value, &num))
        return mir_emit_integer(ctx->module, value->type, mpi_ineg(num));

    return mir_unary_type(ctx, MIR_INST_INEG, value->type, value);
}

struct MirValue *mir_emit_ineg_nsw(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_integer(lane))
        report_fatal_error("MIR 'ineg_nsw' requires an integer or integer vector operand");

    struct mpi num;
    if (mir_is_integer(value, &num))
        return mir_emit_integer(ctx->module, value->type, mpi_ineg(num));

    return mir_unary_type(ctx, MIR_INST_INEG_NSW, value->type, value);
}

struct MirValue *mir_emit_bnot(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_integer(lane))
        report_fatal_error("MIR 'bnot' requires an integer or integer vector operand");

    struct mpi num;
    if (mir_is_integer(value, &num))
        return mir_emit_integer(ctx->module, value->type, mpi_bnot(num));

    return mir_unary_type(ctx, MIR_INST_BNOT, value->type, value);
}

struct MirValue *mir_emit_popcnt(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_integer(lane))
        report_fatal_error("MIR 'popcnt' requires an integer or integer vector operand");

    struct mpi num;
    if (mir_is_integer(value, &num))
        return mir_emit_integer(ctx->module, value->type, mpi_popcnt(num));

    return mir_unary_type(ctx, MIR_INST_POPCNT, value->type, value);
}

struct MirValue *mir_emit_bswap(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_integer(lane) || mir_type_bitsof(lane) % 16 != 0)
        report_fatal_error("MIR 'bswap' requires an integer or integer vector operand whose width is a multiple of 16");

    struct mpi num;
    if (mir_is_integer(value, &num))
        return mir_emit_integer(ctx->module, value->type, mpi_bswap(num));

    return mir_unary_type(ctx, MIR_INST_BSWAP, value->type, value);
}

struct MirValue *mir_emit_bitrev(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_integer(lane))
        report_fatal_error("MIR 'bitrev' requires an integer or integer vector operand");

    struct mpi num;
    if (mir_is_integer(value, &num))
        return mir_emit_integer(ctx->module, value->type, mpi_bitrev(num));

    return mir_unary_type(ctx, MIR_INST_BITREV, value->type, value);
}

struct MirValue *mir_emit_is_constant(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    return mir_unary_type(ctx, MIR_INST_IS_CONSTANT, mir_type_i1(), value);
}

static bool mir_is_float(struct MirValue *value, struct mpf *number)
{
    if (value->kind != MIR_VALUE_FLOAT)
        return false;

    *number = container_of(value, struct MirFloatValue, value)->number;
    return true;
}

struct MirValue *mir_emit_fneg(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'fneg' requires a floating-point or floating-point vector operand");

    struct mpf number;
    if (mir_is_float(value, &number))
        return mir_emit_float(ctx->module, value->type, mpf_neg(number));

    return mir_unary_type(ctx, MIR_INST_FNEG, value->type, value);
}

struct MirValue *mir_emit_fabs(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'fabs' requires a floating-point or floating-point vector operand");

    struct mpf num;
    if (value->type != mir_type_f16() && mir_is_float(value, &num))
        return mir_emit_float(ctx->module, value->type, mpf_abs(num));

    return mir_unary_type(ctx, MIR_INST_FABS, value->type, value);
}

struct MirValue *mir_emit_floor(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'floor' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_FLOOR, value->type, value);
}

struct MirValue *mir_emit_ceil(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'ceil' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_CEIL, value->type, value);
}

struct MirValue *mir_emit_canonicalize(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'canonicalize' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_CANONICALIZE, value->type, value);
}

struct MirValue *mir_emit_sin(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'sin' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_SIN, value->type, value);
}

struct MirValue *mir_emit_cos(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'cos' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_COS, value->type, value);
}

struct MirValue *mir_emit_tan(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'tan' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_TAN, value->type, value);
}

struct MirValue *mir_emit_asin(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'asin' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_ASIN, value->type, value);
}

struct MirValue *mir_emit_acos(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'acos' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_ACOS, value->type, value);
}

struct MirValue *mir_emit_atan(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'atan' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_ATAN, value->type, value);
}

struct MirValue *mir_emit_sinh(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'sinh' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_SINH, value->type, value);
}

struct MirValue *mir_emit_cosh(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'cosh' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_COSH, value->type, value);
}

struct MirValue *mir_emit_tanh(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'tanh' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_TANH, value->type, value);
}

static struct MirValue *mir_unary_pair(struct MirBuilder *ctx, enum MirInstKind kind, struct MirValue *value)
{
    struct MirType *fields[] = {value->type, value->type};
    struct MirType *type = &mir_type_struct(ctx->module, fields, 2, false)->type;
    return mir_unary_type(ctx, kind, type, value);
}

struct MirValue *mir_emit_sincos(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'sincos' requires a floating-point or floating-point vector operand");

    return mir_unary_pair(ctx, MIR_INST_SINCOS, value);
}

struct MirValue *mir_emit_sincospi(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'sincospi' requires a floating-point or floating-point vector operand");

    return mir_unary_pair(ctx, MIR_INST_SINCOSPI, value);
}

struct MirValue *mir_emit_exp(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'exp' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_EXP, value->type, value);
}

struct MirValue *mir_emit_exp2(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'exp2' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_EXP2, value->type, value);
}

struct MirValue *mir_emit_exp10(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'exp10' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_EXP10, value->type, value);
}

struct MirValue *mir_emit_log(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'log' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_LOG, value->type, value);
}

struct MirValue *mir_emit_log2(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'log2' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_LOG2, value->type, value);
}

struct MirValue *mir_emit_log10(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'log10' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_LOG10, value->type, value);
}

struct MirValue *mir_emit_sqrt(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'sqrt' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_SQRT, value->type, value);
}

struct MirValue *mir_emit_trunc(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'trunc' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_TRUNC, value->type, value);
}

struct MirValue *mir_emit_round(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'round' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_ROUND, value->type, value);
}

struct MirValue *mir_emit_roundeven(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'roundeven' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_ROUNDEVEN, value->type, value);
}

struct MirValue *mir_emit_rint(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'rint' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_RINT, value->type, value);
}

struct MirValue *mir_emit_nearbyint(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'nearbyint' requires a floating-point or floating-point vector operand");

    return mir_unary_type(ctx, MIR_INST_NEARBYINT, value->type, value);
}

struct MirValue *mir_emit_frexp(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_floating(value->type))
        report_fatal_error("MIR 'frexp' requires a scalar floating-point operand");

    struct MirType *fields[] = {value->type, mir_type_i32()};
    struct MirType *type = &mir_type_struct(ctx->module, fields, 2, false)->type;
    return mir_unary_type(ctx, MIR_INST_FREXP, type, value);
}

struct MirValue *mir_emit_modf(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'modf' requires a floating-point or floating-point vector operand");

    return mir_unary_pair(ctx, MIR_INST_MODF, value);
}

struct MirValue *mir_emit_iabs(struct MirBuilder *ctx, struct MirValue *value, bool poison)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_integer(lane))
        report_fatal_error("MIR 'iabs' requires an integer or integer vector operand");

    struct mpi num;
    if (mir_is_integer(value, &num)) {
        if (poison && mpi_eq(num, mpi_smin_new(num.size)))
            return mir_emit_poison(ctx->module, value->type);

        return mir_emit_integer(ctx->module, value->type, mpi_iabs(num));
    }

    struct IAbsInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_IABS, &ctx->current->insts);
    new->poison = poison;
    mir_emit_use(&new->value, value);
    return mir_emit_new(ctx->module, &new->inst, value->type);
}

static struct MirValue *mir_count_zero(struct MirBuilder *ctx, enum MirInstKind kind, struct MirValue *value,
                                       bool zero_undef)
{
    struct CountZeroInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, kind, &ctx->current->insts);
    new->is_zero_poison = zero_undef;
    mir_emit_use(&new->value, value);
    return mir_emit_new(ctx->module, &new->inst, value->type);
}

struct MirValue *mir_emit_clz(struct MirBuilder *ctx, struct MirValue *value, bool is_zero_poison)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_integer(lane))
        report_fatal_error("MIR 'clz' requires an integer or integer vector operand");

    struct mpi num;
    if (mir_is_integer(value, &num) && mpi_usign(num))
        return mir_emit_integer(ctx->module, value->type, mpi_clz(num));

    return mir_count_zero(ctx, MIR_INST_CLZ, value, is_zero_poison);
}

struct MirValue *mir_emit_ctz(struct MirBuilder *ctx, struct MirValue *value, bool is_zero_poison)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_integer(lane))
        report_fatal_error("MIR 'ctz' requires an integer or integer vector operand");

    struct mpi num;
    if (mir_is_integer(value, &num) && mpi_usign(num))
        return mir_emit_integer(ctx->module, value->type, mpi_ctz(num));

    return mir_count_zero(ctx, MIR_INST_CTZ, value, is_zero_poison);
}

static struct MirType *mir_compare_type(struct MirBuilder *ctx, struct MirType *type)
{
    if (mir_type_is_vector(type)) {
        auto vector = container_of(type, struct MirVectorType, type);
        return &mir_type_vector(ctx->module, mir_type_i1(), vector->count)->type;
    }

    return mir_type_i1();
}

struct MirValue *mir_emit_is_fp_class(struct MirBuilder *ctx, struct MirValue *value, u32 mask)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_floating(lane))
        report_fatal_error("MIR 'is_fp_class' requires a floating-point or floating-point vector operand");

    if (mask > 0x3ff)
        report_fatal_error("MIR 'is_fp_class' requires a 10-bit class mask");

    struct mpf number;
    if (mir_is_float(value, &number))
        return mir_emit_integer(ctx->module, mir_type_i1(), u64_to_mpi(mpf_isfpclass(number, mask)));

    struct IsFPClassInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_IS_FP_CLASS, &ctx->current->insts);
    new->mask = mask;
    mir_emit_use(&new->value, value);
    return mir_emit_new(ctx->module, &new->inst, mir_compare_type(ctx, value->type));
}

static struct MirValue *mir_reduce(struct MirBuilder *ctx, enum MirInstKind kind, struct MirValue *value)
{
    struct MirType *type = container_of(value->type, struct MirVectorType, type)->elem;
    return mir_unary_type(ctx, kind, type, value);
}

struct MirValue *mir_emit_reduce_add(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_vector(value->type) || !mir_type_is_integer(lane))
        report_fatal_error("MIR 'reduce_add' requires an integer vector operand");

    return mir_reduce(ctx, MIR_INST_REDUCE_ADD, value);
}

struct MirValue *mir_emit_reduce_mul(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_vector(value->type) || !mir_type_is_integer(lane))
        report_fatal_error("MIR 'reduce_mul' requires an integer vector operand");

    return mir_reduce(ctx, MIR_INST_REDUCE_MUL, value);
}

struct MirValue *mir_emit_reduce_and(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_vector(value->type) || !mir_type_is_integer(lane))
        report_fatal_error("MIR 'reduce_and' requires an integer vector operand");

    return mir_reduce(ctx, MIR_INST_REDUCE_AND, value);
}

struct MirValue *mir_emit_reduce_or(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_vector(value->type) || !mir_type_is_integer(lane))
        report_fatal_error("MIR 'reduce_or' requires an integer vector operand");

    return mir_reduce(ctx, MIR_INST_REDUCE_OR, value);
}

struct MirValue *mir_emit_reduce_xor(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_vector(value->type) || !mir_type_is_integer(lane))
        report_fatal_error("MIR 'reduce_xor' requires an integer vector operand");

    return mir_reduce(ctx, MIR_INST_REDUCE_XOR, value);
}

struct MirValue *mir_emit_reduce_smax(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_vector(value->type) || !mir_type_is_integer(lane))
        report_fatal_error("MIR 'reduce_smax' requires an integer vector operand");

    return mir_reduce(ctx, MIR_INST_REDUCE_SMAX, value);
}

struct MirValue *mir_emit_reduce_smin(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_vector(value->type) || !mir_type_is_integer(lane))
        report_fatal_error("MIR 'reduce_smin' requires an integer vector operand");

    return mir_reduce(ctx, MIR_INST_REDUCE_SMIN, value);
}

struct MirValue *mir_emit_reduce_umax(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_vector(value->type) || !mir_type_is_integer(lane))
        report_fatal_error("MIR 'reduce_umax' requires an integer vector operand");

    return mir_reduce(ctx, MIR_INST_REDUCE_UMAX, value);
}

struct MirValue *mir_emit_reduce_umin(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_vector(value->type) || !mir_type_is_integer(lane))
        report_fatal_error("MIR 'reduce_umin' requires an integer vector operand");

    return mir_reduce(ctx, MIR_INST_REDUCE_UMIN, value);
}

struct MirValue *mir_emit_reduce_fmax(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_vector(value->type) || !mir_type_is_floating(lane))
        report_fatal_error("MIR 'reduce_fmax' requires a floating-point vector operand");

    return mir_reduce(ctx, MIR_INST_REDUCE_FMAX, value);
}

struct MirValue *mir_emit_reduce_fmin(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_vector(value->type) || !mir_type_is_floating(lane))
        report_fatal_error("MIR 'reduce_fmin' requires a floating-point vector operand");

    return mir_reduce(ctx, MIR_INST_REDUCE_FMIN, value);
}

struct MirValue *mir_emit_reduce_fmaximum(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_vector(value->type) || !mir_type_is_floating(lane))
        report_fatal_error("MIR 'reduce_fmaximum' requires a floating-point vector operand");

    return mir_reduce(ctx, MIR_INST_REDUCE_FMAXIMUM, value);
}

struct MirValue *mir_emit_reduce_fminimum(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_vector(value->type) || !mir_type_is_floating(lane))
        report_fatal_error("MIR 'reduce_fminimum' requires a floating-point vector operand");

    return mir_reduce(ctx, MIR_INST_REDUCE_FMINIMUM, value);
}

static struct MirValue *mir_binary(struct MirBuilder *ctx, enum MirInstKind kind, struct MirType *type,
                                   struct MirValue *lhs, struct MirValue *rhs)
{
    struct BinaryInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, kind, &ctx->current->insts);
    mir_emit_use(&new->lhs, lhs);
    mir_emit_use(&new->rhs, rhs);
    return mir_emit_new(ctx->module, &new->inst, type);
}

struct MirValue *mir_emit_iadd(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'iadd' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_iadd(a, b));

    return mir_binary(ctx, MIR_INST_IADD, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_iadd_nsw(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'iadd_nsw' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_iadd(a, b));

    return mir_binary(ctx, MIR_INST_IADD_NSW, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_isub(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'isub' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_isub(a, b));

    return mir_binary(ctx, MIR_INST_ISUB, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_isub_nsw(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'isub_nsw' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_isub(a, b));

    return mir_binary(ctx, MIR_INST_ISUB_NSW, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_isub_nuw(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'isub_nuw' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_isub(a, b));

    return mir_binary(ctx, MIR_INST_ISUB_NUW, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_imul(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'imul' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_imul(a, b));

    return mir_binary(ctx, MIR_INST_IMUL, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_imul_nsw(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'imul_nsw' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_imul(a, b));

    return mir_binary(ctx, MIR_INST_IMUL_NSW, lhs->type, lhs, rhs);
}

static bool sdiv_undefined(struct mpi a, struct mpi b)
{
    if (!mpi_usign(b))
        return true;

    return mpi_eq(a, mpi_smin_new(a.size)) && mpi_eq_imm_s(b, -1);
}

struct MirValue *mir_emit_sdiv(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'sdiv' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b)) {
        if (sdiv_undefined(a, b))
            return mir_emit_poison(ctx->module, lhs->type);

        return mir_emit_integer(ctx->module, lhs->type, mpi_sdiv(a, b));
    }

    return mir_binary(ctx, MIR_INST_SDIV, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_sdiv_exact(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'sdiv_exact' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b)) {
        if (sdiv_undefined(a, b))
            return mir_emit_poison(ctx->module, lhs->type);

        return mir_emit_integer(ctx->module, lhs->type, mpi_sdiv(a, b));
    }

    return mir_binary(ctx, MIR_INST_SDIV_EXACT, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_udiv(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'udiv' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b)) {
        if (!mpi_usign(b))
            return mir_emit_poison(ctx->module, lhs->type);

        return mir_emit_integer(ctx->module, lhs->type, mpi_udiv(a, b));
    }

    return mir_binary(ctx, MIR_INST_UDIV, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_srem(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'srem' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b)) {
        if (sdiv_undefined(a, b))
            return mir_emit_poison(ctx->module, lhs->type);

        return mir_emit_integer(ctx->module, lhs->type, mpi_srem(a, b));
    }

    return mir_binary(ctx, MIR_INST_SREM, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_urem(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'urem' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b)) {
        if (!mpi_usign(b))
            return mir_emit_poison(ctx->module, lhs->type);

        return mir_emit_integer(ctx->module, lhs->type, mpi_urem(a, b));
    }

    return mir_binary(ctx, MIR_INST_UREM, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_sadd_sat(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'sadd_sat' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_sadd_sat(a, b));

    return mir_binary(ctx, MIR_INST_SADD_SAT, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_uadd_sat(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'uadd_sat' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_uadd_sat(a, b));

    return mir_binary(ctx, MIR_INST_UADD_SAT, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_ssub_sat(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'ssub_sat' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_ssub_sat(a, b));

    return mir_binary(ctx, MIR_INST_SSUB_SAT, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_usub_sat(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'usub_sat' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_usub_sat(a, b));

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
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_integer(lhs->type) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'sadd_overflow' requires scalar integer operands of the same type");

    return mir_emit_overflow(ctx, MIR_INST_SADD_OVERFLOW, lhs, rhs);
}

struct MirValue *mir_emit_uadd_overflow(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_integer(lhs->type) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'uadd_overflow' requires scalar integer operands of the same type");

    return mir_emit_overflow(ctx, MIR_INST_UADD_OVERFLOW, lhs, rhs);
}

struct MirValue *mir_emit_ssub_overflow(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_integer(lhs->type) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'ssub_overflow' requires scalar integer operands of the same type");

    return mir_emit_overflow(ctx, MIR_INST_SSUB_OVERFLOW, lhs, rhs);
}

struct MirValue *mir_emit_usub_overflow(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_integer(lhs->type) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'usub_overflow' requires scalar integer operands of the same type");

    return mir_emit_overflow(ctx, MIR_INST_USUB_OVERFLOW, lhs, rhs);
}

struct MirValue *mir_emit_smul_overflow(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_integer(lhs->type) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'smul_overflow' requires scalar integer operands of the same type");

    return mir_emit_overflow(ctx, MIR_INST_SMUL_OVERFLOW, lhs, rhs);
}

struct MirValue *mir_emit_umul_overflow(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_integer(lhs->type) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'umul_overflow' requires scalar integer operands of the same type");

    return mir_emit_overflow(ctx, MIR_INST_UMUL_OVERFLOW, lhs, rhs);
}

struct MirValue *mir_emit_smin(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'smin' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_smin(a, b));

    return mir_binary(ctx, MIR_INST_SMIN, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_umin(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'umin' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_umin(a, b));

    return mir_binary(ctx, MIR_INST_UMIN, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_smax(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'smax' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_smax(a, b));

    return mir_binary(ctx, MIR_INST_SMAX, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_umax(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'umax' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_umax(a, b));

    return mir_binary(ctx, MIR_INST_UMAX, lhs->type, lhs, rhs);
}

static bool mir_is_fzero(struct MirValue *value, bool sign)
{
    struct mpf num;
    if (!mir_is_float(value, &num))
        return false;

    return mpf_iszero(num) && num.sign == sign;
}

struct MirValue *mir_emit_fadd(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'fadd' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (mir_is_float(lhs, &a) && mir_is_float(rhs, &b)) {
        if (mir_is_fzero(lhs, true))
            return rhs;

        if (mir_is_fzero(rhs, true))
            return lhs;

        return mir_emit_float(ctx->module, lhs->type, mpf_add(a, b));
    }

    return mir_binary(ctx, MIR_INST_FADD, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_fsub(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'fsub' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (mir_is_float(lhs, &a) && mir_is_float(rhs, &b)) {
        if (mir_is_fzero(rhs, false))
            return lhs;

        return mir_emit_float(ctx->module, lhs->type, mpf_sub(a, b));
    }

    return mir_binary(ctx, MIR_INST_FSUB, lhs->type, lhs, rhs);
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

static bool mir_is_fone(struct MirValue *value)
{
    struct mpf num;
    if (!mir_is_float(value, &num))
        return false;

    struct mpf one = f64_to_mpf(1.0, mir_float_semantics(value->type));
    return mpf_oeq(num, one);
}

struct MirValue *mir_emit_fmul(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'fmul' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (mir_is_float(lhs, &a) && mir_is_float(rhs, &b)) {
        if (mir_is_fone(lhs))
            return rhs;

        if (mir_is_fone(rhs))
            return lhs;

        return mir_emit_float(ctx->module, lhs->type, mpf_mul(a, b));
    }

    return mir_binary(ctx, MIR_INST_FMUL, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_fdiv(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'fdiv' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (mir_is_float(lhs, &a) && mir_is_float(rhs, &b)) {
        if (mir_is_fone(rhs))
            return lhs;

        return mir_emit_float(ctx->module, lhs->type, mpf_div(a, b));
    }

    return mir_binary(ctx, MIR_INST_FDIV, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_fminnum(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'fminnum' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (mir_is_float(lhs, &a) && mir_is_float(rhs, &b))
        return mir_emit_float(ctx->module, lhs->type, mpf_minnum(a, b));

    return mir_binary(ctx, MIR_INST_FMINNUM, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_fmaxnum(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'fmaxnum' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (mir_is_float(lhs, &a) && mir_is_float(rhs, &b))
        return mir_emit_float(ctx->module, lhs->type, mpf_maxnum(a, b));

    return mir_binary(ctx, MIR_INST_FMAXNUM, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_fminimumnum(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error(
            "MIR 'fminimumnum' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (mir_is_float(lhs, &a) && mir_is_float(rhs, &b))
        return mir_emit_float(ctx->module, lhs->type, mpf_minimumnum(a, b));

    return mir_binary(ctx, MIR_INST_FMINIMUMNUM, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_fmaximumnum(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error(
            "MIR 'fmaximumnum' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (mir_is_float(lhs, &a) && mir_is_float(rhs, &b))
        return mir_emit_float(ctx->module, lhs->type, mpf_maximumnum(a, b));

    return mir_binary(ctx, MIR_INST_FMAXIMUMNUM, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_fminimum(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'fminimum' requires floating-point or floating-point vector operands of the same type");

    return mir_binary(ctx, MIR_INST_FMINIMUM, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_fmaximum(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'fmaximum' requires floating-point or floating-point vector operands of the same type");

    return mir_binary(ctx, MIR_INST_FMAXIMUM, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_fcopysign(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error(
            "MIR 'fcopysign' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (lhs->type != mir_type_f16() && mir_is_float(lhs, &a) && mir_is_float(rhs, &b))
        return mir_emit_float(ctx->module, lhs->type, mpf_copysign(a, b));

    return mir_binary(ctx, MIR_INST_FCOPYSIGN, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_atan2(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'atan2' requires floating-point or floating-point vector operands of the same type");

    return mir_binary(ctx, MIR_INST_ATAN2, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_frem(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'frem' requires floating-point or floating-point vector operands of the same type");

    return mir_binary(ctx, MIR_INST_FREM, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_pow(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'pow' requires floating-point or floating-point vector operands of the same type");

    return mir_binary(ctx, MIR_INST_POW, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_powi(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_floating(lhs->type) || lhs->type == mir_type_f16())
        report_fatal_error("MIR 'powi' requires a scalar floating-point operand wider than f16");

    if (!mir_type_equal(rhs->type, mir_type_i32()))
        report_fatal_error("MIR 'powi' requires an i32 exponent");

    return mir_binary(ctx, MIR_INST_POWI, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_ldexp(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *value = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(value))
        report_fatal_error("MIR 'ldexp' requires a floating-point or floating-point vector operand");

    struct MirType *exponent = mir_type_lane(rhs->type);
    if (!mir_type_is_integer(exponent) || !mir_type_same_shape(lhs->type, rhs->type))
        report_fatal_error("MIR 'ldexp' requires integer exponents with the same number of lanes");

    return mir_binary(ctx, MIR_INST_LDEXP, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_band(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'band' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_band(a, b));

    return mir_binary(ctx, MIR_INST_BAND, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_bor(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'bor' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_bor(a, b));

    return mir_binary(ctx, MIR_INST_BOR, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_bxor(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'bxor' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_bxor(a, b));

    return mir_binary(ctx, MIR_INST_BXOR, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_ishl(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'ishl' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_ishl(a, b));

    return mir_binary(ctx, MIR_INST_ISHL, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_sshr(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'sshr' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_sshr(a, b));

    return mir_binary(ctx, MIR_INST_SSHR, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_ushr(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'ushr' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_ushr(a, b));

    return mir_binary(ctx, MIR_INST_USHR, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_rotl(struct MirBuilder *ctx, struct MirValue *value, struct MirValue *amount)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(value->type, amount->type))
        report_fatal_error("MIR 'rotl' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(value, &a) && mir_is_integer(amount, &b))
        return mir_emit_integer(ctx->module, value->type, mpi_rotl(a, b));

    return mir_binary(ctx, MIR_INST_ROTL, value->type, value, amount);
}

struct MirValue *mir_emit_rotr(struct MirBuilder *ctx, struct MirValue *value, struct MirValue *amount)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(value->type, amount->type))
        report_fatal_error("MIR 'rotr' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(value, &a) && mir_is_integer(amount, &b))
        return mir_emit_integer(ctx->module, value->type, mpi_rotr(a, b));

    return mir_binary(ctx, MIR_INST_ROTR, value->type, value, amount);
}

struct MirValue *mir_emit_clmul(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'clmul' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_clmul(a, b));

    return mir_binary(ctx, MIR_INST_CLMUL, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_pext(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'pext' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_pext(a, b));

    return mir_binary(ctx, MIR_INST_PEXT, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_pdep(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'pdep' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, lhs->type, mpi_pdep(a, b));

    return mir_binary(ctx, MIR_INST_PDEP, lhs->type, lhs, rhs);
}

struct MirValue *mir_emit_reduce_fadd(struct MirBuilder *ctx, struct MirValue *start, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_vector(value->type) || !mir_type_is_floating(lane))
        report_fatal_error("MIR 'reduce_fadd' requires a floating-point vector operand");

    if (!mir_type_equal(start->type, lane))
        report_fatal_error("MIR 'reduce_fadd' requires a start value of the vector element type");

    return mir_binary(ctx, MIR_INST_REDUCE_FADD, start->type, start, value);
}

struct MirValue *mir_emit_reduce_fadd_reassoc(struct MirBuilder *ctx, struct MirValue *start, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(value->type);
    if (!mir_type_is_vector(value->type) || !mir_type_is_floating(lane))
        report_fatal_error("MIR 'reduce_fadd_reassoc' requires a floating-point vector operand");

    if (!mir_type_equal(start->type, lane))
        report_fatal_error("MIR 'reduce_fadd_reassoc' requires a start value of the vector element type");

    return mir_binary(ctx, MIR_INST_REDUCE_FADD_REASSOC, start->type, start, value);
}

struct MirValue *mir_emit_icmp_eq(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) && !mir_type_is_pointer(lane))
        report_fatal_error("MIR 'icmp_eq' requires integer, pointer, integer vector or pointer vector operands");

    if (!mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'icmp_eq' requires operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpi_eq(a, b), 0));

    return mir_binary(ctx, MIR_INST_ICMP_EQ, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_icmp_ne(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) && !mir_type_is_pointer(lane))
        report_fatal_error("MIR 'icmp_ne' requires integer, pointer, integer vector or pointer vector operands");

    if (!mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'icmp_ne' requires operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpi_ne(a, b), 0));

    return mir_binary(ctx, MIR_INST_ICMP_NE, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_icmp_slt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) && !mir_type_is_pointer(lane))
        report_fatal_error("MIR 'icmp_slt' requires integer, pointer, integer vector or pointer vector operands");

    if (!mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'icmp_slt' requires operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpi_slt(a, b), 0));

    return mir_binary(ctx, MIR_INST_ICMP_SLT, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_icmp_ult(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) && !mir_type_is_pointer(lane))
        report_fatal_error("MIR 'icmp_ult' requires integer, pointer, integer vector or pointer vector operands");

    if (!mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'icmp_ult' requires operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpi_ult(a, b), 0));

    return mir_binary(ctx, MIR_INST_ICMP_ULT, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_icmp_sle(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) && !mir_type_is_pointer(lane))
        report_fatal_error("MIR 'icmp_sle' requires integer, pointer, integer vector or pointer vector operands");

    if (!mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'icmp_sle' requires operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpi_sle(a, b), 0));

    return mir_binary(ctx, MIR_INST_ICMP_SLE, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_icmp_ule(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) && !mir_type_is_pointer(lane))
        report_fatal_error("MIR 'icmp_ule' requires integer, pointer, integer vector or pointer vector operands");

    if (!mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'icmp_ule' requires operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpi_ule(a, b), 0));

    return mir_binary(ctx, MIR_INST_ICMP_ULE, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_icmp_sgt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) && !mir_type_is_pointer(lane))
        report_fatal_error("MIR 'icmp_sgt' requires integer, pointer, integer vector or pointer vector operands");

    if (!mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'icmp_sgt' requires operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpi_sgt(a, b), 0));

    return mir_binary(ctx, MIR_INST_ICMP_SGT, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_icmp_ugt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) && !mir_type_is_pointer(lane))
        report_fatal_error("MIR 'icmp_ugt' requires integer, pointer, integer vector or pointer vector operands");

    if (!mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'icmp_ugt' requires operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpi_ugt(a, b), 0));

    return mir_binary(ctx, MIR_INST_ICMP_UGT, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_icmp_sge(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) && !mir_type_is_pointer(lane))
        report_fatal_error("MIR 'icmp_sge' requires integer, pointer, integer vector or pointer vector operands");

    if (!mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'icmp_sge' requires operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpi_sge(a, b), 0));

    return mir_binary(ctx, MIR_INST_ICMP_SGE, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_icmp_uge(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) && !mir_type_is_pointer(lane))
        report_fatal_error("MIR 'icmp_uge' requires integer, pointer, integer vector or pointer vector operands");

    if (!mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'icmp_uge' requires operands of the same type");

    struct mpi a, b;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpi_uge(a, b), 0));

    return mir_binary(ctx, MIR_INST_ICMP_UGE, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

static bool mir_is_fcmp_const(struct MirValue *value, struct mpf *number)
{
    return mir_is_float(value, number) && !mpf_issubnormal(*number);
}

struct MirValue *mir_emit_fcmp_oeq(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'fcmp_oeq' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpf_oeq(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_OEQ, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_ueq(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'fcmp_ueq' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpf_ueq(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_UEQ, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_one(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'fcmp_one' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpf_one(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_ONE, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_une(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'fcmp_une' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpf_une(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_UNE, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_olt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'fcmp_olt' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpf_olt(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_OLT, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_ult(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'fcmp_ult' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpf_ult(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_ULT, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_ole(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'fcmp_ole' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpf_ole(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_OLE, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_ule(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'fcmp_ule' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpf_ule(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_ULE, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_ogt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'fcmp_ogt' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpf_ogt(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_OGT, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_ugt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'fcmp_ugt' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpf_ugt(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_UGT, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_oge(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'fcmp_oge' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpf_oge(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_OGE, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_uge(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'fcmp_uge' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpf_uge(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_UGE, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_ord(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'fcmp_ord' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpf_ord(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_ORD, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_fcmp_uno(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(lhs->type, rhs->type))
        report_fatal_error("MIR 'fcmp_uno' requires floating-point or floating-point vector operands of the same type");

    struct mpf a, b;
    if (mir_is_fcmp_const(lhs, &a) && mir_is_fcmp_const(rhs, &b))
        return mir_emit_integer(ctx->module, mir_type_i1(), mpi_new(1, mpf_uno(a, b), 0));

    return mir_binary(ctx, MIR_INST_FCMP_UNO, mir_compare_type(ctx, lhs->type), lhs, rhs);
}

struct MirValue *mir_emit_fma(struct MirBuilder *ctx, struct MirValue *a, struct MirValue *b, struct MirValue *c)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(a->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(a->type, b->type) || !mir_type_equal(a->type, c->type))
        report_fatal_error("MIR 'fma' requires floating-point or floating-point vector operands of the same type");

    struct FMulAddInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_FMA, &ctx->current->insts);
    mir_emit_use(&new->a, a);
    mir_emit_use(&new->b, b);
    mir_emit_use(&new->c, c);
    return mir_emit_new(ctx->module, &new->inst, a->type);
}

struct MirValue *mir_emit_fmuladd(struct MirBuilder *ctx, struct MirValue *a, struct MirValue *b, struct MirValue *c)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(a->type);
    if (!mir_type_is_floating(lane) || !mir_type_equal(a->type, b->type) || !mir_type_equal(a->type, c->type))
        report_fatal_error("MIR 'fmuladd' requires floating-point or floating-point vector operands of the same type");

    struct FMulAddInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_FMULADD, &ctx->current->insts);
    mir_emit_use(&new->a, a);
    mir_emit_use(&new->b, b);
    mir_emit_use(&new->c, c);
    return mir_emit_new(ctx->module, &new->inst, a->type);
}

struct MirValue *mir_emit_fshl(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs,
                               struct MirValue *amount)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type) || !mir_type_equal(lhs->type, amount->type))
        report_fatal_error("MIR 'fshl' requires integer or integer vector operands of the same type");

    struct mpi a, b, c;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b) && mir_is_integer(amount, &c))
        return mir_emit_integer(ctx->module, lhs->type, mpi_fshl(a, b, c));

    struct FunnelShiftInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_FSHL, &ctx->current->insts);
    mir_emit_use(&new->lhs, lhs);
    mir_emit_use(&new->rhs, rhs);
    mir_emit_use(&new->amount, amount);
    return mir_emit_new(ctx->module, &new->inst, lhs->type);
}

struct MirValue *mir_emit_fshr(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs,
                               struct MirValue *amount)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(lhs->type);
    if (!mir_type_is_integer(lane) || !mir_type_equal(lhs->type, rhs->type) || !mir_type_equal(lhs->type, amount->type))
        report_fatal_error("MIR 'fshr' requires integer or integer vector operands of the same type");

    struct mpi a, b, c;
    if (mir_is_integer(lhs, &a) && mir_is_integer(rhs, &b) && mir_is_integer(amount, &c))
        return mir_emit_integer(ctx->module, lhs->type, mpi_fshr(a, b, c));

    struct FunnelShiftInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_FSHR, &ctx->current->insts);
    mir_emit_use(&new->lhs, lhs);
    mir_emit_use(&new->rhs, rhs);
    mir_emit_use(&new->amount, amount);
    return mir_emit_new(ctx->module, &new->inst, lhs->type);
}

static struct MirValue *mir_cast(struct MirBuilder *ctx, enum MirInstKind kind, struct MirValue *value,
                                 struct MirType *type)
{
    struct CastInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, kind, &ctx->current->insts);
    new->type = type;
    mir_emit_use(&new->value, value);
    return mir_emit_new(ctx->module, &new->inst, type);
}

struct MirValue *mir_emit_ireduce(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *src = mir_type_lane(value->type);
    struct MirType *dst = mir_type_lane(type);

    if (!mir_type_is_integer(src) || !mir_type_is_integer(dst) || !mir_type_same_shape(value->type, type))
        report_fatal_error(
            "MIR 'ireduce' requires an integer operand and an integer type with the same number of lanes");

    if (mir_type_bitsof(dst) >= mir_type_bitsof(src))
        report_fatal_error("MIR 'ireduce' requires a narrower integer type");

    struct mpi num;
    if (mir_is_integer(value, &num)) {
        auto derived = container_of(type, struct MirIntegerType, type);
        num = mpi_ireduce(num, derived->size);
        return mir_emit_integer(ctx->module, type, num);
    }

    return mir_cast(ctx, MIR_INST_IREDUCE, value, type);
}

struct MirValue *mir_emit_sextend(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *src = mir_type_lane(value->type);
    struct MirType *dst = mir_type_lane(type);

    if (!mir_type_is_integer(src) || !mir_type_is_integer(dst) || !mir_type_same_shape(value->type, type))
        report_fatal_error(
            "MIR 'sextend' requires an integer operand and an integer type with the same number of lanes");

    if (mir_type_bitsof(dst) <= mir_type_bitsof(src))
        report_fatal_error("MIR 'sextend' requires a wider integer type");

    struct mpi num;
    if (mir_is_integer(value, &num)) {
        auto derived = container_of(type, struct MirIntegerType, type);
        num = mpi_sextend(num, derived->size);
        return mir_emit_integer(ctx->module, type, num);
    }

    return mir_cast(ctx, MIR_INST_SEXTEND, value, type);
}

struct MirValue *mir_emit_uextend(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *src = mir_type_lane(value->type);
    struct MirType *dst = mir_type_lane(type);

    if (!mir_type_is_integer(src) || !mir_type_is_integer(dst) || !mir_type_same_shape(value->type, type))
        report_fatal_error(
            "MIR 'uextend' requires an integer operand and an integer type with the same number of lanes");

    if (mir_type_bitsof(dst) <= mir_type_bitsof(src))
        report_fatal_error("MIR 'uextend' requires a wider integer type");

    struct mpi num;
    if (mir_is_integer(value, &num)) {
        auto derived = container_of(type, struct MirIntegerType, type);
        num = mpi_uextend(num, derived->size);
        return mir_emit_integer(ctx->module, type, num);
    }

    return mir_cast(ctx, MIR_INST_UEXTEND, value, type);
}

struct MirValue *mir_emit_fdemote(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *src = mir_type_lane(value->type);
    struct MirType *dst = mir_type_lane(type);

    if (!mir_type_is_floating(src) || !mir_type_is_floating(dst) || !mir_type_same_shape(value->type, type))
        report_fatal_error(
            "MIR 'fdemote' requires a floating-point operand and a floating-point type with the same number of lanes");

    if (mir_type_bitsof(dst) >= mir_type_bitsof(src))
        report_fatal_error("MIR 'fdemote' requires a narrower floating-point type");

    struct mpf num;
    if (mir_is_float(value, &num))
        return mir_emit_float(ctx->module, type, mpf_convert(num, mir_float_semantics(type)));

    return mir_cast(ctx, MIR_INST_FDEMOTE, value, type);
}

struct MirValue *mir_emit_fpromote(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *src = mir_type_lane(value->type);
    struct MirType *dst = mir_type_lane(type);

    if (!mir_type_is_floating(src) || !mir_type_is_floating(dst) || !mir_type_same_shape(value->type, type))
        report_fatal_error(
            "MIR 'fpromote' requires a floating-point operand and a floating-point type with the same number of lanes");

    if (mir_type_bitsof(dst) <= mir_type_bitsof(src))
        report_fatal_error("MIR 'fpromote' requires a wider floating-point type");

    struct mpf num;
    if (mir_is_float(value, &num))
        return mir_emit_float(ctx->module, type, mpf_convert(num, mir_float_semantics(type)));

    return mir_cast(ctx, MIR_INST_FPROMOTE, value, type);
}

struct MirValue *mir_emit_fcvt_from_sint(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *src = mir_type_lane(value->type);
    struct MirType *dst = mir_type_lane(type);

    if (!mir_type_is_integer(src) || !mir_type_is_floating(dst) || !mir_type_same_shape(value->type, type))
        report_fatal_error(
            "MIR 'fcvt_from_sint' requires an integer operand and a floating-point type with the same number of lanes");

    struct mpi num;
    if (mir_is_integer(value, &num))
        return mir_emit_float(ctx->module, type, mps_to_mpf(mps_new(num, true), mir_float_semantics(type)));

    return mir_cast(ctx, MIR_INST_FCVT_FROM_SINT, value, type);
}

struct MirValue *mir_emit_fcvt_from_uint(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *src = mir_type_lane(value->type);
    struct MirType *dst = mir_type_lane(type);

    if (!mir_type_is_integer(src) || !mir_type_is_floating(dst) || !mir_type_same_shape(value->type, type))
        report_fatal_error(
            "MIR 'fcvt_from_uint' requires an integer operand and a floating-point type with the same number of lanes");

    struct mpi num;
    if (mir_is_integer(value, &num))
        return mir_emit_float(ctx->module, type, mps_to_mpf(mps_new(num, false), mir_float_semantics(type)));

    return mir_cast(ctx, MIR_INST_FCVT_FROM_UINT, value, type);
}

struct MirValue *mir_emit_fcvt_to_sint(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *src = mir_type_lane(value->type);
    struct MirType *dst = mir_type_lane(type);

    if (!mir_type_is_floating(src) || !mir_type_is_integer(dst) || !mir_type_same_shape(value->type, type))
        report_fatal_error(
            "MIR 'fcvt_to_sint' requires a floating-point operand and an integer type with the same number of lanes");

    struct mpf num;
    if (mir_is_float(value, &num)) {
        u32 bits = container_of(type, struct MirIntegerType, type)->size;
        struct mpf_type semantics = mir_float_semantics(value->type);

        struct mpf trunc = mpf_trunc(num);
        struct mps bound = mps_new(mpi_smin_new(bits), false);
        struct mpf limit = mps_to_mpf(bound, semantics);

        if (!mpf_isfinite(num) || !mpf_oge(trunc, mpf_neg(limit)) || !mpf_olt(trunc, limit))
            return mir_emit_poison(ctx->module, type);

        struct mps result = mpf_to_mps(num, bits, true);
        return mir_emit_integer(ctx->module, type, result.mpi);
    }

    return mir_cast(ctx, MIR_INST_FCVT_TO_SINT, value, type);
}

struct MirValue *mir_emit_fcvt_to_uint(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *src = mir_type_lane(value->type);
    struct MirType *dst = mir_type_lane(type);

    if (!mir_type_is_floating(src) || !mir_type_is_integer(dst) || !mir_type_same_shape(value->type, type))
        report_fatal_error(
            "MIR 'fcvt_to_uint' requires a floating-point operand and an integer type with the same number of lanes");

    struct mpf num;
    if (mir_is_float(value, &num)) {
        u32 bits = container_of(type, struct MirIntegerType, type)->size;
        struct mpf_type semantics = mir_float_semantics(value->type);

        struct mpf trunc = mpf_trunc(num);
        struct mps bound = mps_new(mpi_smin_new(bits), false);
        struct mpf limit = mps_to_mpf(bound, semantics);
        limit = mpf_add(limit, limit);

        if (!mpf_isfinite(num) || !mpf_oge(trunc, f64_to_mpf(0.0, semantics)) || !mpf_olt(trunc, limit))
            return mir_emit_poison(ctx->module, type);

        struct mps result = mpf_to_mps(num, bits, false);
        return mir_emit_integer(ctx->module, type, result.mpi);
    }

    return mir_cast(ctx, MIR_INST_FCVT_TO_UINT, value, type);
}

struct MirValue *mir_emit_lround(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_floating(value->type) || !mir_type_is_integer(type))
        report_fatal_error("MIR 'lround' requires a scalar floating-point operand and a scalar integer type");

    return mir_cast(ctx, MIR_INST_LROUND, value, type);
}

struct MirValue *mir_emit_llround(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_floating(value->type) || !mir_type_is_integer(type))
        report_fatal_error("MIR 'llround' requires a scalar floating-point operand and a scalar integer type");

    return mir_cast(ctx, MIR_INST_LLROUND, value, type);
}

struct MirValue *mir_emit_lrint(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_floating(value->type) || !mir_type_is_integer(type))
        report_fatal_error("MIR 'lrint' requires a scalar floating-point operand and a scalar integer type");

    return mir_cast(ctx, MIR_INST_LRINT, value, type);
}

struct MirValue *mir_emit_llrint(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_floating(value->type) || !mir_type_is_integer(type))
        report_fatal_error("MIR 'llrint' requires a scalar floating-point operand and a scalar integer type");

    return mir_cast(ctx, MIR_INST_LLRINT, value, type);
}

struct MirValue *mir_emit_ptrtoint(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *src = mir_type_lane(value->type);
    struct MirType *dst = mir_type_lane(type);

    if (!mir_type_is_pointer(src) || !mir_type_is_integer(dst) || !mir_type_same_shape(value->type, type))
        report_fatal_error(
            "MIR 'ptrtoint' requires a pointer operand and an integer type with the same number of lanes");

    if (value->kind == MIR_VALUE_INTEGER && type == mir_type_i64()) {
        auto derived = container_of(value, struct MirIntegerValue, value);
        return mir_emit_integer(ctx->module, type, derived->number);
    }

    return mir_cast(ctx, MIR_INST_PTRTOINT, value, type);
}

struct MirValue *mir_emit_inttoptr(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_integer(value->type))
        report_fatal_error("MIR 'inttoptr' requires a scalar integer operand");

    if (value->kind == MIR_VALUE_INTEGER && value->type == mir_type_i64()) {
        auto derived = container_of(value, struct MirIntegerValue, value);
        return mir_emit_integer(ctx->module, mir_type_ptr(), derived->number);
    }

    return mir_cast(ctx, MIR_INST_INTTOPTR, value, mir_type_ptr());
}

static u64 mir_type_total_bits(struct MirType *type)
{
    if (mir_type_is_vector(type)) {
        auto derived = container_of(type, struct MirVectorType, type);
        return mir_type_bitsof(derived->elem) * derived->count;
    }

    return mir_type_bitsof(type);
}

struct MirValue *mir_emit_bitcast(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type)
{
    if (block_terminated(ctx))
        return nullptr;

    if (mir_type_is_aggregate(value->type) || mir_type_is_aggregate(type))
        report_fatal_error("MIR 'bitcast' requires a non-aggregate operand and type");

    struct MirType *src = mir_type_lane(value->type);
    struct MirType *dst = mir_type_lane(type);

    if (mir_type_is_pointer(src) != mir_type_is_pointer(dst))
        report_fatal_error(
            "MIR 'bitcast' requires a pointer type for a pointer operand and a non-pointer type for any other operand");

    if (mir_type_total_bits(value->type) != mir_type_total_bits(type))
        report_fatal_error("MIR 'bitcast' requires a type of the same width as the operand");

    if (mir_type_equal(value->type, type))
        return value;

    if (mir_type_is_pointer(value->type) && mir_type_is_pointer(type)) {
        switch (value->kind) {
        case MIR_VALUE_INTEGER: {
            auto derived = container_of(value, struct MirIntegerValue, value);
            return mir_emit_integer(ctx->module, type, derived->number);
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

struct MirValue *mir_emit_select(struct MirBuilder *ctx, struct MirValue *cond, struct MirValue *then_value,
                                 struct MirValue *else_value)
{
    if (block_terminated(ctx))
        return nullptr;

    struct MirType *lane = mir_type_lane(cond->type);
    if (!mir_type_equal(lane, mir_type_i1()))
        report_fatal_error("MIR 'select' requires an i1 or i1 vector condition");

    if (!mir_type_equal(then_value->type, else_value->type))
        report_fatal_error("MIR 'select' requires values of the same type");

    if (mir_type_is_vector(cond->type) && !mir_type_same_shape(cond->type, then_value->type))
        report_fatal_error("MIR 'select' requires vector values with the same number of lanes as a vector condition");

    struct SelectInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_SELECT, &ctx->current->insts);
    mir_emit_use(&new->cond, cond);
    mir_emit_use(&new->then_value, then_value);
    mir_emit_use(&new->else_value, else_value);
    return mir_emit_new(ctx->module, &new->inst, then_value->type);
}

struct MirValue *mir_emit_call(struct MirBuilder *ctx, struct MirValue *callee, struct MirValue *args[], size_t count,
                               struct MirAbiType varargs[])
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_function(callee->type))
        report_fatal_error("MIR 'call' requires a callee of a function type");

    auto type = container_of(callee->type, struct MirFunctionType, type);
    if (count < type->count)
        report_fatal_error("MIR 'call' requires as many arguments as the signature parameters");

    if (count > type->count && !type->variadic)
        report_fatal_error("MIR 'call' requires as many arguments as the signature parameters");

    for (size_t i = 0; i < count; i++) {
        struct MirAbiType param = i < type->count ? type->params[i] : varargs[i - type->count];
        bool indirect = param.kind == MIR_ABI_SRET || param.kind == MIR_ABI_BYVAL;

        if (indirect && !mir_type_is_pointer(args[i]->type))
            report_fatal_error("MIR 'call' requires pointer arguments for sret and byval parameters");

        if (!indirect && !mir_type_equal(args[i]->type, param.type))
            report_fatal_error("MIR 'call' requires arguments of the parameter types");
    }

    struct CallInst *new = arena_bump(&ctx->module->arena, struct_size(new, args, count));
    mir_inst_init(&new->inst, MIR_INST_CALL, &ctx->current->insts);
    mir_emit_use(&new->callee, callee);
    new->count = count;
    mir_values_use(new->args, args, count);

    size_t num_varargs = count - type->count;
    new->varargs = arena_bump(&ctx->module->arena, num_varargs * sizeof(struct MirAbiType));
    memcpy(new->varargs, varargs, num_varargs * sizeof(struct MirAbiType));

    return mir_emit_new(ctx->module, &new->inst, type->result.type);
}

struct MirInst *mir_emit_assume(struct MirBuilder *ctx, struct MirValue *cond)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_equal(cond->type, mir_type_i1()))
        report_fatal_error("MIR 'assume' requires an i1 condition");

    struct AssumeInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_ASSUME, &ctx->current->insts);
    mir_emit_use(&new->cond, cond);
    return &new->inst;
}

struct MirInst *mir_emit_assume_aligned(struct MirBuilder *ctx, struct MirValue *addr, struct mpi alignment,
                                        struct MirValue *offset)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr->type))
        report_fatal_error("MIR 'assume_aligned' requires a pointer address");

    struct mpi bits = mpi_popcnt(alignment);
    if (!mpi_eq_imm_u(bits, 1))
        report_fatal_error("MIR 'assume_aligned' requires a positive power-of-two alignment");

    if (offset && !mir_type_equal(offset->type, mir_type_i64()))
        report_fatal_error("MIR 'assume_aligned' requires an i64 offset");

    struct AssumeAlignedInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_ASSUME_ALIGNED, &ctx->current->insts);
    new->alignment = alignment;
    mir_emit_use(&new->addr, addr);
    mir_emit_use(&new->offset, offset);
    return &new->inst;
}

struct MirInst *mir_emit_assume_separate_storage(struct MirBuilder *ctx, struct MirValue *addr1, struct MirValue *addr2)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_pointer(addr1->type) || !mir_type_is_pointer(addr2->type))
        report_fatal_error("MIR 'assume_separate_storage' requires pointer addresses");

    struct AssumeSeparateStorageInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_ASSUME_SEPARATE_STORAGE, &ctx->current->insts);
    mir_emit_use(&new->addr1, addr1);
    mir_emit_use(&new->addr2, addr2);
    return &new->inst;
}

struct MirValue *mir_emit_phi(struct MirBuilder *ctx, struct MirType *type)
{
    if (block_terminated(ctx))
        return nullptr;

    struct PhiInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_PHI, &ctx->current->insts);
    new->type = type;
    INIT_LIST_HEAD(&new->incomings);
    return mir_emit_new(ctx->module, &new->inst, type);
}

void mir_phi_add_incoming(struct MirBuilder *ctx, struct MirValue *phi, struct MirBlock *block, struct MirValue *value)
{
    if (!phi)
        return;

    struct MirInst *inst = mir_emit_inst(phi);
    if (!inst || inst->kind != MIR_INST_PHI)
        report_fatal_error("MIR 'phi_add_incoming' requires a phi");

    if (!mir_type_equal(phi->type, value->type))
        report_fatal_error("MIR 'phi_add_incoming' requires a value of the phi type");

    auto derived = container_of(inst, struct PhiInst, inst);

    struct MirPhiIncoming *new = arena_bump(&ctx->module->arena, sizeof *new);
    new->block = block;
    mir_emit_use(&new->value, value);
    list_add_tail(&new->node, &derived->incomings);
}

static struct MirBlockPred *mir_block_pred_new(struct MirModule *module, struct MirBlock *pred)
{
    struct MirBlockPred *new = arena_bump(&module->arena, sizeof *new);
    new->block = pred;
    return new;
}

struct MirInst *mir_emit_br(struct MirBuilder *ctx, struct MirBlock *block)
{
    if (block_terminated(ctx))
        return nullptr;

    struct BrInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_BR, &ctx->current->insts);
    new->block = block;

    struct MirBlockPred *pred = mir_block_pred_new(ctx->module, ctx->current);
    list_add_tail(&pred->node, &block->preds);

    mir_builder_clear(ctx);
    return &new->inst;
}

struct MirInst *mir_emit_brif(struct MirBuilder *ctx, struct MirValue *cond, struct MirBlock *then_block,
                              struct MirBlock *else_block)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_equal(cond->type, mir_type_i1()))
        report_fatal_error("MIR 'brif' requires an i1 condition");

    struct BrIfInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_BRIF, &ctx->current->insts);

    new->then_block = then_block;
    new->else_block = else_block;
    mir_emit_use(&new->cond, cond);

    struct MirBlockPred *true_pred = mir_block_pred_new(ctx->module, ctx->current);
    list_add(&true_pred->node, &then_block->preds);

    struct MirBlockPred *false_pred = mir_block_pred_new(ctx->module, ctx->current);
    list_add(&false_pred->node, &else_block->preds);

    mir_builder_clear(ctx);
    return &new->inst;
}

struct MirInst *mir_emit_switch(struct MirBuilder *ctx, struct MirValue *cond, struct MirBlock *else_block)
{
    if (block_terminated(ctx))
        return nullptr;

    if (!mir_type_is_integer(cond->type))
        report_fatal_error("MIR 'switch' requires a scalar integer condition");

    struct SwitchInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_SWITCH, &ctx->current->insts);

    INIT_LIST_HEAD(&new->cases);
    new->current = ctx->current;
    new->else_block = else_block;

    mir_emit_use(&new->cond, cond);

    struct MirBlockPred *pred = mir_block_pred_new(ctx->module, ctx->current);
    list_add_tail(&pred->node, &else_block->preds);

    mir_builder_clear(ctx);
    return &new->inst;
}

void mir_switch_add_case(struct MirBuilder *ctx, struct SwitchInst *inst, struct mpi value, struct MirBlock *block)
{
    if (value.size != mir_type_bitsof(inst->cond->type))
        report_fatal_error("MIR 'switch_add_case' requires a value of the condition width");

    struct SwitchCase *new = arena_bump(&ctx->module->arena, sizeof *new);
    list_add_tail(&new->node, &inst->cases);
    new->value = value;
    new->block = block;

    struct MirBlockPred *pred = mir_block_pred_new(ctx->module, inst->current);
    list_add_tail(&pred->node, &block->preds);
}

struct MirInst *mir_emit_return(struct MirBuilder *ctx, struct MirValue *value)
{
    if (block_terminated(ctx))
        return nullptr;

    auto type = container_of(ctx->function->symbol->type, struct MirFunctionType, type);
    struct MirType *result = type->result.type;

    if (!result && value)
        report_fatal_error("MIR 'return' requires no value in a function without a result");

    if (result && (!value || !mir_type_equal(value->type, result)))
        report_fatal_error("MIR 'return' requires a value of the function result type");

    struct ReturnInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    mir_inst_init(&new->inst, MIR_INST_RETURN, &ctx->current->insts);
    mir_emit_use(&new->value, value);
    mir_builder_clear(ctx);
    return &new->inst;
}
