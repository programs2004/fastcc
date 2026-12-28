#include "lirgen.h"

#include "printf.h"
#include "report.h"
#include "target.h"

#include "linux/align.h"
#include "linux/hashtable.h"
#include "linux/ilog2.h"
#include "linux/math.h"
#include "linux/minmax.h"
#include "linux/overflow.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

struct LirGenModule {
    struct arena arena;
    struct LirModule *module;
    DECLARE_HASHTABLE(entries, 12);
};

static void lirgen_module_init(struct LirGenModule *ctx, struct LirModule *module)
{
    ctx->module = module;
    hash_init(ctx->entries);
    arena_init(&ctx->arena);
}

static void lirgen_module_dispose(struct LirGenModule *ctx)
{
    arena_dispose(&ctx->arena);
}

struct LirGenEntry {
    const void *key;
    void *value;
    struct hlist_node node;
};

static void lirgen_put(struct LirGenModule *ctx, const void *key, void *value)
{
    struct LirGenEntry *new = arena_bump(&ctx->arena, sizeof *new);
    new->key = key;
    new->value = value;
    hash_add(ctx->entries, &new->node, (uintptr_t)key);
}

static void *lirgen_lookup(struct LirGenModule *ctx, const void *key)
{
    struct hlist_node *node = ctx->entries[hash_min((uintptr_t)key, HASH_BITS(ctx->entries))].first;
    while (node) {
        auto entry = hlist_entry(node, struct LirGenEntry, node);
        if (entry->key == key)
            return entry->value;

        node = node->next;
    }

    return nullptr;
}

static void *lirgen_get(struct LirGenModule *ctx, const void *key)
{
    void *value = lirgen_lookup(ctx, key);
    assert(value);
    return value;
}

struct LirGenBuilder {
    struct arena arena;
    struct LirBuilder builder;
    struct LirGenModule *module;
    DECLARE_HASHTABLE(blocks, 10);
    DECLARE_HASHTABLE(results, 10);
};

static void lirgen_builder_init(struct LirGenBuilder *ctx, struct LirGenModule *module, struct MirFunction *function)
{
    hash_init(ctx->blocks);
    hash_init(ctx->results);
    arena_init(&ctx->arena);

    ctx->module = module;
    lir_builder_init(&ctx->builder, module->module, lirgen_get(module, function));
}

static void lirgen_builder_dispose(struct LirGenBuilder *ctx)
{
    arena_dispose(&ctx->arena);
}

struct LirGenBlock {
    const struct MirBlock *key;
    struct LirBlock *value;
    struct hlist_node node;
};

static struct LirBlock *lirgen_block(struct LirGenBuilder *ctx, struct MirBlock *block)
{
    struct LirGenBlock *it;
    hash_for_each_possible (ctx->blocks, it, node, (uintptr_t)block) {
        if (it->key == block)
            return it->value;
    }

    struct LirGenBlock *new = arena_bump(&ctx->arena, sizeof *new);
    new->key = block;
    new->value = lir_block_new(&ctx->builder);

    hash_add(ctx->blocks, &new->node, (uintptr_t)block);
    return new->value;
}

struct LirGenValues {
    size_t count;
    struct LirValue *values[];
};

static struct LirGenValues *lirgen_values_new(struct LirGenBuilder *ctx, size_t count)
{
    struct LirGenValues *new = arena_bump(&ctx->arena, struct_size(new, values, count));
    new->count = count;
    return new;
}

static struct LirGenValues *lirgen_single(struct LirGenBuilder *ctx, struct LirValue *value)
{
    struct LirGenValues *new = lirgen_values_new(ctx, 1);
    new->values[0] = value;
    return new;
}

struct LirGenResult {
    size_t index;
    const void *key;
    struct LirGenValues *values;
    struct hlist_node node;
};

static void lirgen_result_put(struct LirGenBuilder *ctx, const void *key, size_t index, struct LirGenValues *values)
{
    struct LirGenResult *new = arena_bump(&ctx->arena, sizeof *new);
    new->key = key;
    new->index = index;
    new->values = values;
    hash_add(ctx->results, &new->node, (uintptr_t)key);
}

static struct LirGenValues *lirgen_result(struct LirGenBuilder *ctx, const void *key, size_t index)
{
    struct LirGenResult *it;
    hash_for_each_possible (ctx->results, it, node, (uintptr_t)key) {
        if (it->key == key && it->index == index)
            return it->values;
    }

    unreachable();
}

static struct LirType *lirgen_integer_type(u32 size)
{
    if (size <= 8)
        return lir_type_i8();

    if (size <= 16)
        return lir_type_i16();

    if (size <= 32)
        return lir_type_i32();

    if (size <= 64)
        return lir_type_i64();

    if (size <= 128)
        return lir_type_i128();

    report_fatal_error("LIRGen does not support i%u (maximum integer width is 128 bits)", size);
}

static struct LirType *lirgen_scalar_type(struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_PTR:
    case MIR_TYPE_FUNCTION:
        return lir_type_i64();

    case MIR_TYPE_F16:
        return lir_type_f16();

    case MIR_TYPE_F32:
        return lir_type_f32();

    case MIR_TYPE_F64:
        return lir_type_f64();

    case MIR_TYPE_F80:
        report_fatal_error("cranelift backend does not support 'long double'");
    case MIR_TYPE_F128:
        return lir_type_f128();

    case MIR_TYPE_INTEGER: {
        auto derived = container_of(type, struct MirIntegerType, type);
        return lirgen_integer_type(derived->size);
    }

    default:
        unreachable();
    }
}

struct LirGenShape {
    u32 parts;
    u32 lanes;
    struct LirType *elem;
};

static struct LirGenShape lirgen_vector_shape(struct LirGenModule *ctx, struct MirType *elem, u32 count)
{
    bool aarch64 = target_aarch64(ctx->module->target);
    struct LirType *type = lirgen_scalar_type(elem);

    u32 size = lir_type_sizeof(type);
    bool exact = mir_type_bitsof(elem) == size * 8;

    // note: x86-64 has no vector of f16.
    u32 capacity = 16 / size;
    if (!aarch64 && type == lir_type_f16()) {
        capacity = 1;
    }

    u32 total = roundup_pow_of_two(count);
    u32 lanes = min(total, capacity);
    u32 parts = total / lanes;

    struct LirGenShape new = {.parts = parts, .lanes = lanes, .elem = type};
    if (new.lanes == 1) {
        // note: AArch64 keeps a one-lane vector in a vector register.
        if (aarch64 && exact && size < 8) {
            new.lanes = 8 / size;
        }

        return new;
    }

    // note: a part has to fill a register; SSE only has 128-bit vectors, while NEON has 64-bit and 128-bit ones.
    u32 width = aarch64 && new.lanes * size <= 8 ? 8 : 16;

    // note: x86-64 prefers adding lanes and AArch64 prefers promoting them, while a floating lane is never promoted
    //       and an integer lane that is not legal is always promoted.
    if (mir_type_is_floating(elem) || (!aarch64 && exact)) {
        new.lanes = width / size;
    } else {
        new.elem = lirgen_integer_type(width / new.lanes * 8);
    }

    return new;
}

static struct LirGenShape lirgen_shape(struct LirGenModule *ctx, struct MirType *type)
{
    if (!mir_type_is_vector(type))
        return (struct LirGenShape){.parts = 1, .lanes = 1, .elem = lirgen_scalar_type(type)};

    auto derived = container_of(type, struct MirVectorType, type);
    return lirgen_vector_shape(ctx, derived->elem, derived->count);
}

static u32 lirgen_part_lanes(struct LirGenShape shape, u32 count, u32 part)
{
    u32 first = part * shape.lanes;
    return first < count ? min(shape.lanes, count - first) : 0;
}

static struct LirType *lirgen_part_type(struct LirGenModule *ctx, struct LirGenShape shape)
{
    if (shape.lanes == 1)
        return shape.elem;

    return &lir_type_vector(ctx->module, shape.elem, shape.lanes)->type;
}

static struct LirType *lirgen_type(struct LirGenModule *ctx, struct MirType *type)
{
    return lirgen_part_type(ctx, lirgen_shape(ctx, type));
}

static struct LirType *lirgen_abi_type(struct LirGenModule *ctx, struct MirType *type)
{
    struct LirType *native = lirgen_type(ctx, type);
    if (!mir_type_is_vector(type) || native != lir_type_i64() || !target_aarch64(ctx->module->target))
        return native;

    auto vector = container_of(type, struct MirVectorType, type);
    if (mir_type_bitsof(vector->elem) != 64)
        return native;

    // note: only <1 x i64> and <1 x ptr> are converted to f64, as AArch64 passes them in a SIMD register.
    return lir_type_f64();
}

struct LirGenField {
    u32 part;
    u64 offset;
    struct MirType *type;
};

static size_t lirgen_num_fields(struct LirGenBuilder *ctx, struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_ARRAY: {
        auto array = container_of(type, struct MirArrayType, type);
        return array->count * lirgen_num_fields(ctx, array->elem);
    }

    case MIR_TYPE_STRUCT: {
        auto record = container_of(type, struct MirStructType, type);

        size_t count = 0;
        for (size_t i = 0; i < record->count; i++) {
            count += lirgen_num_fields(ctx, record->fields[i]);
        }

        return count;
    }

    default:
        return lirgen_shape(ctx->module, type).parts;
    }
}

struct LirGenLayout {
    size_t count;
    struct LirGenField fields[];
};

static size_t lirgen_layout_complete(struct LirGenBuilder *ctx, struct MirType *type, u64 offset,
                                     struct LirGenField *fields)
{
    switch (type->kind) {
    case MIR_TYPE_ARRAY: {
        auto array = container_of(type, struct MirArrayType, type);

        size_t count = 0;
        u64 elem = mir_type_sizeof(array->elem);
        for (size_t i = 0; i < array->count; i++) {
            count += lirgen_layout_complete(ctx, array->elem, offset + i * elem, fields + count);
        }

        return count;
    }

    case MIR_TYPE_STRUCT: {
        auto record = container_of(type, struct MirStructType, type);

        size_t count = 0;
        u64 field_offset = 0;
        for (size_t i = 0; i < record->count; i++) {
            struct MirType *field = record->fields[i];
            if (!record->packed) {
                field_offset = ALIGN(field_offset, mir_type_alignof(field));
            }

            count += lirgen_layout_complete(ctx, field, offset + field_offset, fields + count);
            field_offset += mir_type_sizeof(field);
        }

        return count;
    }

    default:
        break;
    }

    u32 parts = lirgen_shape(ctx->module, type).parts;
    for (u32 i = 0; i < parts; i++) {
        fields[i] = (struct LirGenField){.part = i, .type = type, .offset = offset};
    }

    return parts;
}

static struct LirGenLayout *lirgen_layout_new(struct LirGenBuilder *ctx, struct MirType *type)
{
    size_t count = lirgen_num_fields(ctx, type);
    struct LirGenLayout *new = arena_bump(&ctx->arena, struct_size(new, fields, count));
    new->count = count;
    lirgen_layout_complete(ctx, type, 0, new->fields);
    return new;
}

static struct LirValue *lirgen_iconst(struct LirGenBuilder *ctx, struct LirType *type, struct mpi value)
{
    if (type->kind != LIR_TYPE_VECTOR)
        return lir_emit_iconst(&ctx->builder, type, value);

    auto vector = container_of(type, struct LirVectorType, type);
    u64 size = lir_type_sizeof(vector->elem);

    unsigned char bytes[16];
    for (u32 i = 0; i < vector->count; i++)
        mpi_memcpy(bytes + i * size, value);

    return lir_emit_vconst(&ctx->builder, type, bytes);
}

static struct LirValue *lirgen_zero(struct LirGenBuilder *ctx, struct LirType *type)
{
    switch (type->kind) {
    case LIR_TYPE_F16:
        return lir_emit_fconst(&ctx->builder, type, f64_to_mpf(0.0, mpf_f16));

    case LIR_TYPE_F32:
        return lir_emit_fconst(&ctx->builder, type, f64_to_mpf(0.0, mpf_f32));

    case LIR_TYPE_F64:
        return lir_emit_fconst(&ctx->builder, type, f64_to_mpf(0.0, mpf_f64));

    case LIR_TYPE_F128:
        return lir_emit_fconst(&ctx->builder, type, f64_to_mpf(0.0, mpf_f128));

    default: {
        u64 bits = lir_type_sizeof(lir_type_lane(type)) * 8;
        return lirgen_iconst(ctx, type, mpi_umin_new(bits));
    }
    }
}

static enum LirLinkageKind lirgen_linkage(enum MirLinkageKind linkage)
{
    switch (linkage) {
    case MIR_LINKAGE_LOCAL:
        return LIR_LINKAGE_LOCAL;
    case MIR_LINKAGE_EXPORT:
        return LIR_LINKAGE_EXPORT;
    case MIR_LINKAGE_IMPORT:
        return LIR_LINKAGE_IMPORT;
    default:
        unreachable();
    }
}

static const char *lirgen_symbol_name(struct LirGenModule *ctx, const char *name, bool mangling)
{
    if (!mangling && target_darwin(ctx->module->target))
        return fcc_aprintf(&ctx->arena, "_%s", name);

    return name;
}

static void lirgen_signature_param(struct LirGenModule *ctx, struct LirSignature *signature, struct MirAbiType param)
{
    switch (param.kind) {
    case MIR_ABI_BYVAL:
        lir_signature_add_param_byval(ctx->module, signature, mir_type_sizeof(param.type));
        return;
    case MIR_ABI_SRET:
        lir_signature_add_param_sret(ctx->module, signature);
        return;
    case MIR_ABI_SEXT:
        lir_signature_add_param_sext(ctx->module, signature, lirgen_type(ctx, param.type));
        return;
    case MIR_ABI_UEXT:
        lir_signature_add_param_uext(ctx->module, signature, lirgen_type(ctx, param.type));
        return;
    case MIR_ABI_NONE:
        switch (param.type->kind) {
        case MIR_TYPE_ARRAY: {
            auto derived = container_of(param.type, struct MirArrayType, type);

            struct MirAbiType element = mir_abi_type(derived->elem);
            for (size_t i = 0; i < derived->count; i++)
                lirgen_signature_param(ctx, signature, element);

            return;
        }
        case MIR_TYPE_STRUCT: {
            auto derived = container_of(param.type, struct MirStructType, type);
            for (size_t i = 0; i < derived->count; i++)
                lirgen_signature_param(ctx, signature, mir_abi_type(derived->fields[i]));

            return;
        }
        default: {
            struct LirType *type = lirgen_abi_type(ctx, param.type);
            struct LirGenShape shape = lirgen_shape(ctx, param.type);

            for (u32 i = 0; i < shape.parts; i++)
                lir_signature_add_param(ctx->module, signature, type);

            return;
        }
        }
    }
}

static void lirgen_signature_return(struct LirGenModule *ctx, struct LirSignature *signature, struct MirAbiType result)
{
    switch (result.kind) {
    case MIR_ABI_SEXT:
        lir_signature_add_return_sext(ctx->module, signature, lirgen_type(ctx, result.type));
        return;

    case MIR_ABI_UEXT:
        lir_signature_add_return_uext(ctx->module, signature, lirgen_type(ctx, result.type));
        return;

    case MIR_ABI_NONE:
        switch (result.type->kind) {
        case MIR_TYPE_ARRAY: {
            auto derived = container_of(result.type, struct MirArrayType, type);

            struct MirAbiType element = mir_abi_type(derived->elem);
            for (size_t i = 0; i < derived->count; i++)
                lirgen_signature_return(ctx, signature, element);

            return;
        }

        case MIR_TYPE_STRUCT: {
            auto derived = container_of(result.type, struct MirStructType, type);
            for (size_t i = 0; i < derived->count; i++)
                lirgen_signature_return(ctx, signature, mir_abi_type(derived->fields[i]));

            return;
        }

        default: {
            struct LirType *type = lirgen_abi_type(ctx, result.type);
            struct LirGenShape shape = lirgen_shape(ctx, result.type);

            for (u32 i = 0; i < shape.parts; i++)
                lir_signature_add_return(ctx->module, signature, type);

            return;
        }
        }

    default:
        unreachable();
    }
}

static struct LirSignature *lirgen_signature(struct LirGenModule *ctx, struct MirFunctionType *type)
{
    struct LirSignature *new = lir_signature_new(ctx->module, 0, type->variadic);
    if (type->result.type)
        lirgen_signature_return(ctx, new, type->result);

    for (size_t i = 0; i < type->count; i++)
        lirgen_signature_param(ctx, new, type->params[i]);

    new->num_fixed = list_count_nodes(&new->params);
    return new;
}

static struct mpi lirgen_integer_constant(struct MirValue *value)
{
    u64 bits = mir_type_bitsof(value->type);
    if (bits > 128)
        report_fatal_error("LIRGen cannot represent integer constants wider than 128 bits");

    struct mpi number = container_of(value, struct MirIntegerValue, value)->number;
    return mpi_new(bits, number.lo, number.hi);
}

static struct LirGenValues *lirgen_values(struct LirGenBuilder *ctx, struct MirValue *source)
{
    switch (source->kind) {
    case MIR_VALUE_INST: {
        auto derived = container_of(source, struct MirInstValue, value);
        return lirgen_result(ctx, derived->inst, derived->index);
    }

    case MIR_VALUE_PARAM:
        return lirgen_result(ctx, source, 0);

    case MIR_VALUE_POISON:
    case MIR_VALUE_UNDEF: {
        struct LirGenLayout *layout = lirgen_layout_new(ctx, source->type);

        struct LirGenValues *new = lirgen_values_new(ctx, layout->count);
        for (size_t i = 0; i < layout->count; i++) {
            struct LirType *type = lirgen_type(ctx->module, layout->fields[i].type);
            new->values[i] = lirgen_zero(ctx, type);
        }

        return new;
    }

    case MIR_VALUE_INTEGER: {
        struct mpi number = lirgen_integer_constant(source);
        struct LirType *type = lirgen_type(ctx->module, source->type);
        struct LirValue *value = lir_emit_iconst(&ctx->builder, type, number);
        return lirgen_single(ctx, value);
    }

    case MIR_VALUE_FLOAT: {
        auto derived = container_of(source, struct MirFloatValue, value);
        struct LirType *type = lirgen_type(ctx->module, source->type);
        struct LirValue *value = lir_emit_fconst(&ctx->builder, type, derived->number);
        return lirgen_single(ctx, value);
    }

    case MIR_VALUE_GLOBAL: {
        auto derived = container_of(source, struct MirGlobalValue, value);
        struct LirGlobal *global = lirgen_get(ctx->module, derived->global);
        struct LirValue *address = lir_emit_symbol_value(&ctx->builder, global);
        struct LirValue *value = lir_emit_iadd_imm(&ctx->builder, address, u64_to_mpi(derived->offset));
        return lirgen_single(ctx, value);
    }

    case MIR_VALUE_FUNCTION: {
        auto derived = container_of(source, struct MirFunctionValue, value);
        struct LirFunction *function = lirgen_get(ctx->module, derived->function);
        struct LirValue *value = lir_emit_func_addr(&ctx->builder, function);
        return lirgen_single(ctx, value);
    }

    case MIR_VALUE_ARRAY: {
        auto derived = container_of(source, struct MirArrayValue, value);
        auto array = container_of(source->type, struct MirArrayType, type);

        size_t count = lirgen_num_fields(ctx, source->type);
        struct LirGenValues *new = lirgen_values_new(ctx, count);

        size_t index = 0;
        for (size_t i = 0; i < array->count; i++) {
            struct LirGenValues *elem = lirgen_values(ctx, derived->elems[i]);
            size_t size = elem->count * sizeof(struct LirValue *);
            memcpy(new->values + index, elem->values, size);
            index += elem->count;
        }

        return new;
    }

    case MIR_VALUE_STRUCT: {
        auto derived = container_of(source, struct MirStructValue, value);
        auto record = container_of(source->type, struct MirStructType, type);

        size_t count = lirgen_num_fields(ctx, source->type);
        struct LirGenValues *new = lirgen_values_new(ctx, count);

        size_t index = 0;
        for (size_t i = 0; i < record->count; i++) {
            struct LirGenValues *field = lirgen_values(ctx, derived->fields[i]);
            size_t size = field->count * sizeof(struct LirValue *);
            memcpy(new->values + index, field->values, size);
            index += field->count;
        }

        return new;
    }

    case MIR_VALUE_VECTOR: {
        auto derived = container_of(source, struct MirVectorValue, value);
        auto vector = container_of(source->type, struct MirVectorType, type);

        struct LirGenShape shape = lirgen_shape(ctx->module, source->type);
        if (shape.lanes == 1) {
            struct LirGenValues *new = lirgen_values_new(ctx, shape.parts);
            for (u32 i = 0; i < shape.parts; i++) {
                if (i < vector->count) {
                    new->values[i] = lirgen_values(ctx, derived->elems[i])->values[0];
                } else {
                    new->values[i] = lirgen_zero(ctx, shape.elem);
                }
            }

            return new;
        }

        u64 size = lir_type_sizeof(shape.elem);
        struct LirType *type = lirgen_part_type(ctx->module, shape);

        struct LirGenValues *new = lirgen_values_new(ctx, shape.parts);
        for (u32 i = 0; i < shape.parts; i++) {
            unsigned char bytes[16] = {};

            u32 first = i * shape.lanes;
            u32 count = lirgen_part_lanes(shape, vector->count, i);

            for (u32 lane = 0; lane < count; lane++) {
                struct MirValue *elem = derived->elems[first + lane];
                if (elem->kind == MIR_VALUE_FLOAT) {
                    struct mpf number = container_of(elem, struct MirFloatValue, value)->number;
                    mpf_memcpy(bytes + lane * size, number);
                } else if (elem->kind == MIR_VALUE_INTEGER) {
                    struct mpi number = lirgen_integer_constant(elem);
                    if (number.size == 1) {
                        number = mpi_sextend(number, size * 8);
                    }

                    mpi_memcpy(bytes + lane * size, number);
                }
            }

            new->values[i] = lir_emit_vconst(&ctx->builder, type, bytes);

            // note: addresses of globals and functions are not constant bytes, so they are inserted afterwards.
            for (u32 lane = 0; lane < count; lane++) {
                struct MirValue *elem = derived->elems[first + lane];
                if (elem->kind == MIR_VALUE_GLOBAL || elem->kind == MIR_VALUE_FUNCTION) {
                    struct LirValue *address = lirgen_values(ctx, elem)->values[0];
                    new->values[i] = lir_emit_insertlane(&ctx->builder, new->values[i], address, lane);
                }
            }
        }

        return new;
    }

    default:
        unreachable();
    }
}

static struct LirValue *lirgen_value(struct LirGenBuilder *ctx, struct MirValue *source)
{
    return lirgen_values(ctx, source)->values[0];
}

static void lirgen_data(struct LirGenModule *ctx, struct LirData *data, size_t offset, struct MirValue *value)
{
    switch (value->kind) {
    case MIR_VALUE_POISON:
    case MIR_VALUE_UNDEF:
        break;

    case MIR_VALUE_INTEGER: {
        struct mpi number = lirgen_integer_constant(value);
        mpi_memcpy(data->bytes + offset, number);
        break;
    }

    case MIR_VALUE_FLOAT: {
        auto derived = container_of(value, struct MirFloatValue, value);
        mpf_memcpy(data->bytes + offset, derived->number);
        break;
    }

    case MIR_VALUE_ARRAY: {
        auto derived = container_of(value, struct MirArrayValue, value);
        auto type = container_of(value->type, struct MirArrayType, type);

        u64 elem = mir_type_sizeof(type->elem);
        for (size_t i = 0; i < type->count; i++) {
            lirgen_data(ctx, data, offset + i * elem, derived->elems[i]);
        }

        break;
    }

    case MIR_VALUE_STRUCT: {
        auto derived = container_of(value, struct MirStructValue, value);
        auto type = container_of(value->type, struct MirStructType, type);

        u64 field_offset = 0;
        for (size_t i = 0; i < type->count; i++) {
            struct MirType *field = type->fields[i];
            if (!type->packed) {
                field_offset = ALIGN(field_offset, mir_type_alignof(field));
            }

            lirgen_data(ctx, data, offset + field_offset, derived->fields[i]);
            field_offset += mir_type_sizeof(field);
        }

        break;
    }

    case MIR_VALUE_VECTOR: {
        auto derived = container_of(value, struct MirVectorValue, value);
        auto type = container_of(value->type, struct MirVectorType, type);

        u64 bits = mir_type_bitsof(type->elem);
        for (size_t i = 0; i < type->count; i++) {
            u64 position = offset * 8 + i * bits;
            struct MirValue *elem = derived->elems[i];

            if (elem->kind != MIR_VALUE_INTEGER || bits % 8 == 0) {
                lirgen_data(ctx, data, position / 8, elem);
                continue;
            }

            // note: a lane of a non-byte width may start inside a byte and spill into the next ones.
            struct mpi number = lirgen_integer_constant(elem);

            u64 done = 0;
            while (done < bits) {
                u64 bit = position + done;
                u64 count = min(8 - bit % 8, bits - done);

                struct mpi rest = mpi_ushr_imm_u(number, done);
                u64 part = mpi_to_u64(rest) & ((1u << count) - 1);

                data->bytes[bit / 8] |= part << bit % 8;
                done += count;
            }
        }

        break;
    }

    case MIR_VALUE_GLOBAL: {
        auto derived = container_of(value, struct MirGlobalValue, value);
        struct LirGlobal *global = lirgen_get(ctx, derived->global);
        lir_data_add_relocation(ctx->module, data, offset, derived->offset, &global->symbol);
        break;
    }

    case MIR_VALUE_FUNCTION: {
        auto derived = container_of(value, struct MirFunctionValue, value);
        struct LirFunction *function = lirgen_get(ctx, derived->function);
        lir_data_add_relocation(ctx->module, data, offset, 0, &function->symbol);
        break;
    }

    default:
        unreachable();
    }
}

static struct LirValue *lirgen_sext(struct LirGenBuilder *ctx, struct MirType *type, struct LirValue *value)
{
    struct MirType *lane = mir_type_lane(type);
    struct LirType *elem = lir_type_lane(value->type);

    u64 bits = mir_type_bitsof(lane);
    u64 size = lir_type_sizeof(elem) * 8;

    if (bits == size)
        return value;

    struct LirValue *shift = lir_emit_iconst(&ctx->builder, elem, u64_to_mpi(size - bits));
    value = lir_emit_ishl(&ctx->builder, value, shift);
    return lir_emit_sshr(&ctx->builder, value, shift);
}

static struct LirValue *lirgen_zext(struct LirGenBuilder *ctx, struct MirType *type, struct LirValue *value)
{
    struct MirType *lane = mir_type_lane(type);
    u64 bits = mir_type_bitsof(lane);
    u64 size = lir_type_sizeof(lir_type_lane(value->type)) * 8;

    if (bits == size)
        return value;

    struct mpi mask = mpi_uextend(mpi_umax_new(bits), size);
    return lir_emit_band(&ctx->builder, value, lirgen_iconst(ctx, value->type, mask));
}

static struct LirValue *lirgen_sadd_overflow(struct LirGenBuilder *ctx, struct MirType *type, struct LirValue *lhs,
                                             struct LirValue *rhs, struct LirValue **overflow)
{
    struct LirValue *a = lirgen_sext(ctx, type, lhs);
    struct LirValue *b = lirgen_sext(ctx, type, rhs);

    if (mir_type_bitsof(type) == lir_type_sizeof(a->type) * 8)
        return lir_emit_sadd_overflow(&ctx->builder, a, b, overflow);

    struct LirValue *sum = lir_emit_iadd(&ctx->builder, a, b);
    *overflow = lir_emit_icmp_ne(&ctx->builder, sum, lirgen_sext(ctx, type, sum));

    return sum;
}

static struct LirValue *lirgen_ssub_overflow(struct LirGenBuilder *ctx, struct MirType *type, struct LirValue *lhs,
                                             struct LirValue *rhs, struct LirValue **overflow)
{
    struct LirValue *a = lirgen_sext(ctx, type, lhs);
    struct LirValue *b = lirgen_sext(ctx, type, rhs);

    if (mir_type_bitsof(type) == lir_type_sizeof(a->type) * 8)
        return lir_emit_ssub_overflow(&ctx->builder, a, b, overflow);

    struct LirValue *sub = lir_emit_isub(&ctx->builder, a, b);
    *overflow = lir_emit_icmp_ne(&ctx->builder, sub, lirgen_sext(ctx, type, sub));

    return sub;
}

struct LirGenCaseRange {
    struct mpi first;
    size_t count;
    struct LirBlock **blocks;
};

static int lirgen_case_compare(const void *lhs, const void *rhs)
{
    const struct SwitchCase *const *a = lhs;
    const struct SwitchCase *const *b = rhs;
    return mpi_ucmp((*a)->value, (*b)->value);
}

static struct LirValue *lirgen_uadd_overflow(struct LirGenBuilder *ctx, struct MirType *type, struct LirValue *lhs,
                                             struct LirValue *rhs, struct LirValue **overflow)
{
    struct LirValue *a = lirgen_zext(ctx, type, lhs);
    struct LirValue *b = lirgen_zext(ctx, type, rhs);

    if (mir_type_bitsof(type) == lir_type_sizeof(a->type) * 8)
        return lir_emit_uadd_overflow(&ctx->builder, a, b, overflow);

    struct LirValue *sum = lir_emit_iadd(&ctx->builder, a, b);
    *overflow = lir_emit_icmp_ne(&ctx->builder, sum, lirgen_zext(ctx, type, sum));

    return sum;
}

static struct LirValue *lirgen_usub_overflow(struct LirGenBuilder *ctx, struct MirType *type, struct LirValue *lhs,
                                             struct LirValue *rhs, struct LirValue **overflow)
{
    struct LirValue *a = lirgen_zext(ctx, type, lhs);
    struct LirValue *b = lirgen_zext(ctx, type, rhs);

    if (mir_type_bitsof(type) == lir_type_sizeof(a->type) * 8)
        return lir_emit_usub_overflow(&ctx->builder, a, b, overflow);

    struct LirValue *sub = lir_emit_isub(&ctx->builder, a, b);
    *overflow = lir_emit_icmp_ne(&ctx->builder, sub, lirgen_zext(ctx, type, sub));

    return sub;
}

static u32 mir_type_lanes(struct MirType *type)
{
    if (!mir_type_is_vector(type))
        return 1;

    return container_of(type, struct MirVectorType, type)->count;
}

static struct LirValue *lirgen_extract(struct LirGenBuilder *ctx, struct LirGenValues *values, u32 lanes, u32 index)
{
    struct LirValue *part = values->values[index / lanes];
    return lanes > 1 ? lir_emit_extractlane(&ctx->builder, part, index % lanes) : part;
}

static struct LirValue **lirgen_lanes(struct LirGenBuilder *ctx, struct LirGenValues *values, u32 lanes, u32 count)
{
    struct LirValue **new = arena_bump(&ctx->arena, count * sizeof(struct LirValue *));
    for (u32 i = 0; i < count; i++) {
        new[i] = lirgen_extract(ctx, values, lanes, i);
    }

    return new;
}

static struct LirFunction *lirgen_libcall(struct LirGenBuilder *ctx, const char *name, struct LirType *return_type,
                                          size_t num_returns, struct LirValue *args[], size_t num_args)
{
    struct LirSignature *signature = lir_signature_new(ctx->module->module, num_args, false);
    for (size_t i = 0; i < num_returns; i++) {
        lir_signature_add_return(ctx->module->module, signature, return_type);
    }

    for (size_t i = 0; i < num_args; i++) {
        lir_signature_add_param(ctx->module->module, signature, args[i]->type);
    }

    const char *symbol = lirgen_symbol_name(ctx->module, name, false);
    return lir_module_function(ctx->module->module, signature, symbol, LIR_LINKAGE_IMPORT);
}

static void lirgen_emit_libcall(struct LirGenBuilder *ctx, const char *name, struct LirType *return_ty,
                                size_t num_returns, struct LirValue *args[], size_t num_args,
                                struct LirValue *results[])
{
    struct LirFunction *function = lirgen_libcall(ctx, name, return_ty, num_returns, args, num_args);
    lir_emit_call(&ctx->builder, function->signature, function, args, results);
}

static struct LirType *lirgen_math_type(struct LirType *type)
{
    // note: the math library has no half-precision functions, so these values are computed in single precision.
    if (type == lir_type_f16())
        return lir_type_f32();

    return type;
}

static struct LirValue *lirgen_math_result(struct LirGenBuilder *ctx, struct LirValue *value, struct LirType *type)
{
    if (value->type == type)
        return value;

    return lir_emit_fdemote(&ctx->builder, value, type);
}

static struct LirValue *lirgen_emit_math_call(struct LirGenBuilder *ctx, const char *name, struct LirType *return_ty,
                                              struct LirValue *args[], size_t num_args)
{
    struct LirType *type = lirgen_math_type(args[0]->type);

    const char *symbol = name;
    if (type == lir_type_f32()) {
        symbol = fcc_aprintf(&ctx->arena, "%sf", name);
    } else if (type == lir_type_f128()) {
        struct target *target = ctx->module->module->target;
        if (target_darwin(target))
            report_fatal_error("Darwin libm does not provide '%s' for f128", name);

        const char *suffix = target->bits_long_double == 128 ? "l" : "f128";
        symbol = fcc_aprintf(&ctx->arena, "%s%s", name, suffix);
    }

    for (size_t i = 0; i < num_args; i++) {
        if (args[i]->type == lir_type_f16()) {
            args[i] = lir_emit_fpromote(&ctx->builder, args[i], type);
        }
    }

    if (!return_ty) {
        lirgen_emit_libcall(ctx, symbol, nullptr, 0, args, num_args, nullptr);
        return nullptr;
    }

    struct LirValue *result;
    lirgen_emit_libcall(ctx, symbol, lirgen_math_type(return_ty), 1, args, num_args, &result);

    return lirgen_math_result(ctx, result, return_ty);
}

static void lirgen_insert(struct LirGenBuilder *ctx, struct LirGenValues *values, u32 lanes, u32 index,
                          struct LirValue *value)
{
    struct LirValue **part = &values->values[index / lanes];
    *part = lanes > 1 ? lir_emit_insertlane(&ctx->builder, *part, value, index % lanes) : value;
}

static struct LirGenValues *lirgen_from_lanes(struct LirGenBuilder *ctx, struct LirGenShape shape,
                                              struct LirValue *lanes[], u32 count)
{
    struct LirType *type = lirgen_part_type(ctx->module, shape);

    struct LirGenValues *new = lirgen_values_new(ctx, shape.parts);
    for (u32 i = 0; i < shape.parts; i++) {
        new->values[i] = shape.lanes == 1 && i < count ? lanes[i] : lirgen_zero(ctx, type);
    }

    for (u32 i = 0; shape.lanes > 1 && i < count; i++) {
        lirgen_insert(ctx, new, shape.lanes, i, lanes[i]);
    }

    return new;
}

static struct LirGenValues *lirgen_emit_math_unary(struct LirGenBuilder *ctx, const char *name, struct UnaryInst *inst)
{
    u32 count = mir_type_lanes(inst->value->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->value->type);

    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), shape.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lanes[i] = lirgen_emit_math_call(ctx, name, shape.elem, &lanes[i], 1);
    }

    return lirgen_from_lanes(ctx, shape, lanes, count);
}

static struct LirGenValues *lirgen_emit_math_binary(struct LirGenBuilder *ctx, const char *name,
                                                    struct BinaryInst *inst)
{
    u32 count = mir_type_lanes(inst->lhs->type);
    struct LirGenShape lhs_shape = lirgen_shape(ctx->module, inst->lhs->type);
    struct LirGenShape rhs_shape = lirgen_shape(ctx->module, inst->rhs->type);

    struct LirValue **lhs = lirgen_lanes(ctx, lirgen_values(ctx, inst->lhs), lhs_shape.lanes, count);
    struct LirValue **rhs = lirgen_lanes(ctx, lirgen_values(ctx, inst->rhs), rhs_shape.lanes, count);

    for (u32 i = 0; i < count; i++) {
        struct LirValue *args[] = {lhs[i], rhs[i]};
        lhs[i] = lirgen_emit_math_call(ctx, name, lhs_shape.elem, args, 2);
    }

    return lirgen_from_lanes(ctx, lhs_shape, lhs, count);
}

static struct LirValue *lirgen_atomic_loop_begin(struct LirGenBuilder *ctx, struct AtomicRMWInst *inst,
                                                 struct LirValue *addr, struct LirType *type)
{
    struct LirBlock *entry = ctx->builder.current;
    struct LirValue *init = lir_emit_load(&ctx->builder, type, addr, inst->alignment);

    struct LirBlock *loop = lir_block_new(&ctx->builder);
    lir_emit_jump(&ctx->builder, loop);

    lir_builder_insert(&ctx->builder, loop);
    struct LirValue *loaded = lir_emit_phi(&ctx->builder, type);
    lir_phi_add_incoming(&ctx->builder, loaded, entry, init);
    return loaded;
}

static struct LirValue *lirgen_atomic_loop_end(struct LirGenBuilder *ctx, struct AtomicRMWInst *inst,
                                               struct LirValue *addr, struct LirValue *loaded, struct LirValue *result)
{
    // note: cmpxchg only compares integers, so floating-point values are compared by their bits.
    struct LirType *integer = lirgen_integer_type(lir_type_sizeof(loaded->type) * 8);
    struct LirValue *expected = lir_emit_bitcast(&ctx->builder, loaded, integer);
    struct LirValue *desired = lir_emit_bitcast(&ctx->builder, result, integer);

    struct LirValue *bits = lir_emit_atomic_cas(&ctx->builder, addr, expected, desired, inst->alignment);
    struct LirValue *exchanged = lir_emit_icmp_eq(&ctx->builder, bits, expected);
    struct LirValue *old = lir_emit_bitcast(&ctx->builder, bits, loaded->type);

    struct LirBlock *loop = ctx->builder.current;
    struct LirBlock *end = lir_block_new(&ctx->builder);
    lir_phi_add_incoming(&ctx->builder, loaded, loop, old);
    lir_emit_brif(&ctx->builder, exchanged, end, loop);

    lir_builder_insert(&ctx->builder, end);
    return old;
}

static struct LirValue *lirgen_mask_select(struct LirGenBuilder *ctx, struct LirValue *mask,
                                           struct LirValue *then_value, struct LirValue *else_value)
{
    if (mask->type->kind == LIR_TYPE_VECTOR) {
        mask = lir_emit_bitcast(&ctx->builder, mask, then_value->type);
        return lir_emit_bitselect(&ctx->builder, mask, then_value, else_value);
    }

    return lir_emit_select(&ctx->builder, mask, then_value, else_value);
}

static struct LirValue *lirgen_fmaximumnum(struct LirGenBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirValue *nan = lir_emit_fcmp_uno(&ctx->builder, lhs, lhs);
    lhs = lirgen_mask_select(ctx, nan, rhs, lhs);
    nan = lir_emit_fcmp_uno(&ctx->builder, rhs, rhs);
    rhs = lirgen_mask_select(ctx, nan, lhs, rhs);
    return lir_emit_fmax(&ctx->builder, lhs, rhs);
}

static struct LirValue *lirgen_fminimumnum(struct LirGenBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs)
{
    struct LirValue *nan = lir_emit_fcmp_uno(&ctx->builder, lhs, lhs);
    lhs = lirgen_mask_select(ctx, nan, rhs, lhs);
    nan = lir_emit_fcmp_uno(&ctx->builder, rhs, rhs);
    rhs = lirgen_mask_select(ctx, nan, lhs, rhs);
    return lir_emit_fmin(&ctx->builder, lhs, rhs);
}

static struct LirGenValues *lirgen_emit_band(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *values = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        values->values[i] = lir_emit_band(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return values;
}

static bool lirgen_is_exact(struct LirGenBuilder *ctx, struct MirType *type)
{
    struct LirGenShape shape = lirgen_shape(ctx->module, type);

    u64 bits = mir_type_bitsof(mir_type_lane(type));
    if (bits != lir_type_sizeof(shape.elem) * 8)
        return false;

    if (!mir_type_is_vector(type))
        return true;

    u32 count = shape.parts * shape.lanes;
    return container_of(type, struct MirVectorType, type)->count == count;
}

static u64 lirgen_alignment(u64 align, u64 offset)
{
    return offset ? min(align, offset & -offset) : align;
}

static struct LirValue *lirgen_integral_cast(struct LirGenBuilder *ctx, struct LirValue *value, struct LirType *type)
{
    if (lir_type_sizeof(value->type) > lir_type_sizeof(type))
        return lir_emit_ireduce(&ctx->builder, value, type);

    if (lir_type_sizeof(value->type) < lir_type_sizeof(type))
        return lir_emit_uextend(&ctx->builder, value, type);

    return value;
}

static void lirgen_emit_integer_store(struct LirGenBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                      u64 size, u64 alignment)
{
    if (size == lir_type_sizeof(value->type)) {
        lir_emit_store(&ctx->builder, addr, value, alignment);
        return;
    }

    u64 offset = 0;
    while (offset < size) {
        u64 bytes = rounddown_pow_of_two(size - offset);

        struct LirValue *part = lir_emit_ushr_imm(&ctx->builder, value, u64_to_mpi(offset * 8));

        struct LirType *type = lirgen_integer_type(bytes * 8);
        part = lir_emit_ireduce(&ctx->builder, part, type);

        u64 part_align = lirgen_alignment(alignment, offset);
        struct LirValue *address = lir_emit_iadd_imm(&ctx->builder, addr, u64_to_mpi(offset));

        lir_emit_store(&ctx->builder, address, part, part_align);
        offset += bytes;
    }
}

static void lirgen_emit_scalar_store(struct LirGenBuilder *ctx, struct MirType *type, struct LirValue *addr,
                                     struct LirValue *value, u64 alignment)
{
    if (!mir_type_is_integer(type)) {
        lir_emit_store(&ctx->builder, addr, value, alignment);
        return;
    }

    auto integer = container_of(type, struct MirIntegerType, type);
    if (integer->size % 8) {
        value = lirgen_zext(ctx, type, value);
    }

    lirgen_emit_integer_store(ctx, addr, value, DIV_ROUND_UP(integer->size, 8), alignment);
}

static void lirgen_emit_vector_store(struct LirGenBuilder *ctx, struct LirGenField *field, struct LirValue *addr,
                                     struct LirValue *value, u64 alignment)
{
    auto vector = container_of(field->type, struct MirVectorType, type);
    struct LirGenShape shape = lirgen_shape(ctx->module, field->type);

    u64 bits = mir_type_bitsof(vector->elem);
    u32 count = lirgen_part_lanes(shape, vector->count, field->part);

    u32 first = field->part * shape.lanes;
    u64 offset = first * bits / 8;

    if (shape.lanes > 1 && count == shape.lanes && bits == lir_type_sizeof(shape.elem) * 8) {
        u64 part_align = lirgen_alignment(alignment, offset);
        struct LirValue *address = lir_emit_iadd_imm(&ctx->builder, addr, u64_to_mpi(offset));
        lir_emit_store(&ctx->builder, address, value, part_align);
        return;
    }

    if (!count || bits % 8 == 0) {
        for (u32 i = 0; i < count; i++) {
            u64 lane_offset = (first + i) * bits / 8;
            u64 lane_align = lirgen_alignment(alignment, lane_offset);
            struct LirValue *address = lir_emit_iadd_imm(&ctx->builder, addr, u64_to_mpi(lane_offset));

            struct LirValue *lane = shape.lanes > 1 ? lir_emit_extractlane(&ctx->builder, value, i) : value;
            lane = lirgen_integral_cast(ctx, lane, lirgen_scalar_type(vector->elem));
            lirgen_emit_scalar_store(ctx, vector->elem, address, lane, lane_align);
        }

        return;
    }

    struct LirType *native = lirgen_integer_type(count * bits);
    struct LirValue *address = lir_emit_iadd_imm(&ctx->builder, addr, u64_to_mpi(offset));

    struct mpi limit = mpi_uextend(mpi_umax_new(bits), lir_type_sizeof(native) * 8);
    struct LirValue *mask = lir_emit_iconst(&ctx->builder, native, limit);
    struct LirValue *chunk = lirgen_zero(ctx, native);

    for (u32 i = 0; i < count; i++) {
        struct LirValue *lane = shape.lanes > 1 ? lir_emit_extractlane(&ctx->builder, value, i) : value;
        lane = lir_emit_band(&ctx->builder, lirgen_integral_cast(ctx, lane, native), mask);
        lane = lir_emit_ishl_imm(&ctx->builder, lane, u64_to_mpi(i * bits));
        chunk = lir_emit_bor(&ctx->builder, chunk, lane);
    }

    u64 chunk_align = lirgen_alignment(alignment, offset);
    lirgen_emit_integer_store(ctx, address, chunk, DIV_ROUND_UP(count * bits, 8), chunk_align);
}

static void lirgen_store_values(struct LirGenBuilder *ctx, struct MirType *type, struct LirValue *addr,
                                struct LirGenValues *values, u64 alignment)
{
    struct LirGenLayout *layout = lirgen_layout_new(ctx, type);
    for (size_t i = 0; i < layout->count; i++) {
        struct LirGenField *field = &layout->fields[i];

        u64 field_align = lirgen_alignment(alignment, field->offset);
        struct LirValue *address = lir_emit_iadd_imm(&ctx->builder, addr, u64_to_mpi(field->offset));

        if (mir_type_is_vector(field->type))
            lirgen_emit_vector_store(ctx, field, address, values->values[i], field_align);
        else
            lirgen_emit_scalar_store(ctx, field->type, address, values->values[i], field_align);
    }
}

static struct LirValue *lirgen_emit_integer_load(struct LirGenBuilder *ctx, struct LirType *native, u64 size,
                                                 struct LirValue *addr, u64 alignment)
{
    if (size == lir_type_sizeof(native))
        return lir_emit_load(&ctx->builder, native, addr, alignment);

    u64 offset = 0;
    struct LirValue *value = lirgen_zero(ctx, native);

    while (offset < size) {
        u64 bytes = rounddown_pow_of_two(size - offset);
        struct LirType *type = lirgen_integer_type(bytes * 8);

        u64 part_align = lirgen_alignment(alignment, offset);
        struct LirValue *address = lir_emit_iadd_imm(&ctx->builder, addr, u64_to_mpi(offset));

        struct LirValue *part = lir_emit_load(&ctx->builder, type, address, part_align);
        part = lir_emit_uextend(&ctx->builder, part, native);
        part = lir_emit_ishl_imm(&ctx->builder, part, u64_to_mpi(offset * 8));

        value = lir_emit_bor(&ctx->builder, value, part);
        offset += bytes;
    }

    return value;
}

static struct LirValue *lirgen_emit_scalar_load(struct LirGenBuilder *ctx, struct MirType *type, struct LirValue *addr,
                                                u64 alignment)
{
    struct LirType *native = lirgen_type(ctx->module, type);
    if (!mir_type_is_integer(type))
        return lir_emit_load(&ctx->builder, native, addr, alignment);

    auto integer = container_of(type, struct MirIntegerType, type);
    u64 size = DIV_ROUND_UP(integer->size, 8);

    return lirgen_emit_integer_load(ctx, native, size, addr, alignment);
}

static struct LirValue *lirgen_emit_vector_load(struct LirGenBuilder *ctx, struct LirGenField *field,
                                                struct LirValue *addr, u64 alignment)
{
    auto vector = container_of(field->type, struct MirVectorType, type);

    struct LirGenShape shape = lirgen_shape(ctx->module, field->type);
    struct LirType *type = lirgen_part_type(ctx->module, shape);

    u64 bits = mir_type_bitsof(vector->elem);
    u32 count = lirgen_part_lanes(shape, vector->count, field->part);

    u32 first = field->part * shape.lanes;
    u64 offset = first * bits / 8;

    if (shape.lanes > 1 && count == shape.lanes && bits == lir_type_sizeof(shape.elem) * 8) {
        u64 part_align = lirgen_alignment(alignment, offset);
        struct LirValue *address = lir_emit_iadd_imm(&ctx->builder, addr, u64_to_mpi(offset));
        return lir_emit_load(&ctx->builder, type, address, part_align);
    }

    struct LirValue *value = shape.lanes > 1 ? lirgen_zero(ctx, type) : nullptr;
    if (bits % 8 == 0 || !count) {
        for (u32 i = 0; i < count; i++) {
            u64 lane_offset = (first + i) * bits / 8;
            u64 lane_align = lirgen_alignment(alignment, lane_offset);
            struct LirValue *address = lir_emit_iadd_imm(&ctx->builder, addr, u64_to_mpi(lane_offset));

            struct LirValue *lane = lirgen_emit_scalar_load(ctx, vector->elem, address, lane_align);
            lane = lirgen_integral_cast(ctx, lane, shape.elem);
            value = shape.lanes > 1 ? lir_emit_insertlane(&ctx->builder, value, lane, i) : lane;
        }

        return value;
    }

    u64 chunk_align = lirgen_alignment(alignment, offset);
    struct LirType *native = lirgen_integer_type(count * bits);

    struct LirValue *address = lir_emit_iadd_imm(&ctx->builder, addr, u64_to_mpi(offset));
    struct LirValue *chunk = lirgen_emit_integer_load(ctx, native, DIV_ROUND_UP(count * bits, 8), address, chunk_align);

    for (u32 i = 0; i < count; i++) {
        struct LirValue *lane = lir_emit_ushr_imm(&ctx->builder, chunk, u64_to_mpi(i * bits));
        lane = lirgen_integral_cast(ctx, lane, shape.elem);
        value = shape.lanes > 1 ? lir_emit_insertlane(&ctx->builder, value, lane, i) : lane;
    }

    return value;
}

static struct LirGenValues *lirgen_load_values(struct LirGenBuilder *ctx, struct MirType *type, struct LirValue *addr,
                                               u64 alignment)
{
    struct LirGenLayout *layout = lirgen_layout_new(ctx, type);
    struct LirGenValues *values = lirgen_values_new(ctx, layout->count);

    for (size_t i = 0; i < layout->count; i++) {
        struct LirGenField *field = &layout->fields[i];

        u64 field_align = lirgen_alignment(alignment, field->offset);
        struct LirValue *address = lir_emit_iadd_imm(&ctx->builder, addr, u64_to_mpi(field->offset));

        if (mir_type_is_vector(field->type)) {
            values->values[i] = lirgen_emit_vector_load(ctx, field, address, field_align);
        } else {
            values->values[i] = lirgen_emit_scalar_load(ctx, field->type, address, field_align);
        }
    }

    return values;
}

static struct LirGenValues *lirgen_emit_bitcast(struct LirGenBuilder *ctx, struct CastInst *inst)
{
    struct MirType *from = inst->value->type;
    struct LirGenValues *src = lirgen_values(ctx, inst->value);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->type);

    if (src->count == shape.parts && lirgen_is_exact(ctx, from) && lirgen_is_exact(ctx, inst->type)) {
        struct LirType *type = lirgen_part_type(ctx->module, shape);

        struct LirGenValues *values = lirgen_values_new(ctx, shape.parts);
        for (u32 i = 0; i < shape.parts; i++) {
            values->values[i] = lir_emit_bitcast(&ctx->builder, src->values[i], type);
        }

        return values;
    }

    u64 size = max(mir_type_sizeof(from), mir_type_sizeof(inst->type));
    u64 alignment = max(mir_type_alignof(from), mir_type_alignof(inst->type));
    struct LirValue *slot = lir_emit_alloca(&ctx->builder, size, alignment);

    lirgen_store_values(ctx, from, slot, src, alignment);
    return lirgen_load_values(ctx, inst->type, slot, alignment);
}

static struct LirValue *lirgen_bitrev(struct LirGenBuilder *ctx, struct MirType *type, struct LirValue *value)
{
    u64 bits = mir_type_bitsof(type);
    u64 size = lir_type_sizeof(value->type) * 8;

    struct LirValue *result = lir_emit_bitrev(&ctx->builder, value);
    return lir_emit_ushr_imm(&ctx->builder, result, u64_to_mpi(size - bits));
}

static struct LirGenValues *lirgen_emit_bitrev(struct LirGenBuilder *ctx, struct UnaryInst *inst)
{
    u32 count = mir_type_lanes(inst->value->type);
    struct MirType *type = mir_type_lane(inst->value->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->value->type);

    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), shape.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lanes[i] = lirgen_bitrev(ctx, type, lanes[i]);
    }

    return lirgen_from_lanes(ctx, shape, lanes, count);
}

static struct LirGenValues *lirgen_emit_bnot(struct LirGenBuilder *ctx, struct UnaryInst *derived)
{
    struct LirGenValues *src = lirgen_values(ctx, derived->value);

    struct LirGenValues *values = lirgen_values_new(ctx, src->count);
    for (size_t i = 0; i < src->count; i++) {
        values->values[i] = lir_emit_bnot(&ctx->builder, src->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_bor(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *values = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        values->values[i] = lir_emit_bor(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_bswap(struct LirGenBuilder *ctx, struct UnaryInst *inst)
{
    u32 count = mir_type_lanes(inst->value->type);
    u64 bits = mir_type_bitsof(mir_type_lane(inst->value->type));

    struct LirGenShape shape = lirgen_shape(ctx->module, inst->value->type);
    u64 size = lir_type_sizeof(shape.elem) * 8;

    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), shape.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lanes[i] = lir_emit_bswap(&ctx->builder, lanes[i]);
        lanes[i] = lir_emit_ushr_imm(&ctx->builder, lanes[i], u64_to_mpi(size - bits));
    }

    return lirgen_from_lanes(ctx, shape, lanes, count);
}

static struct LirGenValues *lirgen_emit_bxor(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *values = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        values->values[i] = lir_emit_bxor(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_call(struct LirGenBuilder *ctx, struct CallInst *inst)
{
    auto type = container_of(inst->callee->type, struct MirFunctionType, type);
    struct LirSignature *signature = lirgen_signature(ctx->module, type);

    for (size_t i = type->count; i < inst->count; i++)
        lirgen_signature_param(ctx->module, signature, inst->varargs[i - type->count]);

    size_t num_args = list_count_nodes(&signature->params);
    struct LirValue **args = arena_bump(&ctx->arena, num_args * sizeof(struct LirValue *));

    struct MirValue **src = inst->args;
    struct LirValue **dst = args;

    for (size_t i = 0; i < inst->count; i++) {
        struct MirValue *arg = *src++;
        struct MirAbiType param = i < type->count ? type->params[i] : inst->varargs[i - type->count];
        if (param.kind == MIR_ABI_SEXT) {
            *dst++ = lirgen_sext(ctx, arg->type, lirgen_value(ctx, arg));
        } else if (param.kind == MIR_ABI_UEXT) {
            *dst++ = lirgen_zext(ctx, arg->type, lirgen_value(ctx, arg));
        } else {
            struct LirGenValues *values = lirgen_values(ctx, arg);
            struct LirGenLayout *layout = lirgen_layout_new(ctx, arg->type);
            for (size_t j = 0; j < values->count; j++) {
                struct LirType *abi = lirgen_abi_type(ctx->module, layout->fields[j].type);
                *dst++ = lir_emit_bitcast(&ctx->builder, values->values[j], abi);
            }
        }
    }

    size_t num_returns = list_count_nodes(&signature->returns);
    struct LirGenValues *results = lirgen_values_new(ctx, num_returns);

    auto callee = container_of(inst->callee, struct MirFunctionValue, value);
    if (inst->callee->kind == MIR_VALUE_FUNCTION && inst->callee->type == callee->function->symbol->type) {
        struct LirFunction *function = lirgen_get(ctx->module, callee->function);
        lir_emit_call(&ctx->builder, signature, function, args, results->values);
    } else {
        struct LirValue *callee = lirgen_value(ctx, inst->callee);
        lir_emit_call_indirect(&ctx->builder, signature, callee, args, results->values);
    }

    struct MirType *return_ty = type->result.type;
    if (return_ty) {
        struct LirGenLayout *layout = lirgen_layout_new(ctx, return_ty);
        for (size_t i = 0; i < layout->count; i++) {
            struct LirType *type = lirgen_type(ctx->module, layout->fields[i].type);
            results->values[i] = lir_emit_bitcast(&ctx->builder, results->values[i], type);
        }
    }

    return results;
}

static struct mpf_type lirgen_float_format(struct LirType *type)
{
    static constexpr struct mpf_type formats[] = {
        [LIR_TYPE_F16] = mpf_f16,
        [LIR_TYPE_F32] = mpf_f32,
        [LIR_TYPE_F64] = mpf_f64,
        [LIR_TYPE_F128] = mpf_f128,
    };

    return formats[type->kind];
}

static struct LirGenValues *lirgen_emit_canonicalize(struct LirGenBuilder *ctx, struct UnaryInst *inst)
{
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->value->type);
    struct LirGenValues *value = lirgen_values(ctx, inst->value);

    struct mpf_type format = lirgen_float_format(shape.elem);
    struct LirValue *one = lir_emit_fconst(&ctx->builder, shape.elem, f64_to_mpf(1.0, format));

    if (shape.lanes > 1) {
        struct LirType *type = lirgen_part_type(ctx->module, shape);
        one = lir_emit_splat(&ctx->builder, one, type);
    }

    struct LirGenValues *values = lirgen_values_new(ctx, value->count);
    for (size_t i = 0; i < value->count; i++) {
        values->values[i] = lir_emit_fmul(&ctx->builder, value->values[i], one);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_ceil(struct LirGenBuilder *ctx, struct UnaryInst *derived)
{
    struct LirGenValues *src = lirgen_values(ctx, derived->value);

    struct LirGenValues *values = lirgen_values_new(ctx, src->count);
    for (size_t i = 0; i < src->count; i++) {
        values->values[i] = lir_emit_ceil(&ctx->builder, src->values[i]);
    }

    return values;
}

static struct LirValue *lirgen_clmul(struct LirGenBuilder *ctx, struct MirType *type, struct LirValue *lhs,
                                     struct LirValue *rhs)
{
    struct LirValue *one = lir_emit_iconst(&ctx->builder, lhs->type, u64_to_mpi(1));
    struct LirValue *result = lirgen_zero(ctx, lhs->type);

    u64 bits = mir_type_bitsof(type);
    for (u64 i = 0; i < bits; i++) {
        struct LirValue *shift = lir_emit_iconst(&ctx->builder, lhs->type, u64_to_mpi(i));
        struct LirValue *bit = lir_emit_band(&ctx->builder, lir_emit_ushr(&ctx->builder, rhs, shift), one);
        struct LirValue *part = lir_emit_ishl(&ctx->builder, lhs, shift);
        part = lir_emit_band(&ctx->builder, part, lir_emit_ineg(&ctx->builder, bit));
        result = lir_emit_bxor(&ctx->builder, result, part);
    }

    return result;
}

static struct LirGenValues *lirgen_emit_clmul(struct LirGenBuilder *ctx, struct BinaryInst *inst)
{
    u32 count = mir_type_lanes(inst->lhs->type);
    struct MirType *type = mir_type_lane(inst->lhs->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->lhs->type);

    struct LirValue **lhs = lirgen_lanes(ctx, lirgen_values(ctx, inst->lhs), shape.lanes, count);
    struct LirValue **rhs = lirgen_lanes(ctx, lirgen_values(ctx, inst->rhs), shape.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lhs[i] = lirgen_clmul(ctx, type, lhs[i], rhs[i]);
    }

    return lirgen_from_lanes(ctx, shape, lhs, count);
}

static struct LirValue *lirgen_clz(struct LirGenBuilder *ctx, struct MirType *type, struct LirValue *value,
                                   bool is_zero_poison)
{
    u64 bits = mir_type_bitsof(type);
    u64 size = lir_type_sizeof(value->type) * 8;
    struct mpi sub = u64_to_mpi(size - bits);

    if (is_zero_poison) {
        value = lir_emit_ishl_imm(&ctx->builder, value, sub);
        return lir_emit_clz(&ctx->builder, value);
    }

    value = lirgen_zext(ctx, type, value);
    value = lir_emit_clz(&ctx->builder, value);
    return lir_emit_isub_imm(&ctx->builder, value, sub);
}

static struct LirGenValues *lirgen_emit_clz(struct LirGenBuilder *ctx, struct CountZeroInst *inst)
{
    u32 count = mir_type_lanes(inst->value->type);
    struct MirType *type = mir_type_lane(inst->value->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->value->type);

    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), shape.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lanes[i] = lirgen_clz(ctx, type, lanes[i], inst->is_zero_poison);
    }

    return lirgen_from_lanes(ctx, shape, lanes, count);
}

static struct LirValue *lirgen_ctz(struct LirGenBuilder *ctx, struct MirType *type, struct LirValue *value,
                                   bool is_zero_poison)
{
    u64 bits = mir_type_bitsof(type);
    u64 size = lir_type_sizeof(value->type) * 8;

    if (!is_zero_poison && bits != size) {
        struct mpi bit = mpi_ishl_imm_u(mpi_new(size, 1, 0), bits);
        value = lir_emit_bor_imm(&ctx->builder, value, bit);
    }

    return lir_emit_ctz(&ctx->builder, value);
}

static struct LirGenValues *lirgen_emit_ctz(struct LirGenBuilder *ctx, struct CountZeroInst *inst)
{
    u32 count = mir_type_lanes(inst->value->type);
    struct MirType *type = mir_type_lane(inst->value->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->value->type);

    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), shape.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lanes[i] = lirgen_ctz(ctx, type, lanes[i], inst->is_zero_poison);
    }

    return lirgen_from_lanes(ctx, shape, lanes, count);
}

static bool lirgen_comptime_lane(struct MirValue *index, u32 count, u32 *lane)
{
    if (count == 1) {
        *lane = 0;
        return true;
    }

    // note: an out-of-range index yields poison, so any lane in range is a valid result.
    if (index->kind == MIR_VALUE_INTEGER) {
        struct mpi value = lirgen_integer_constant(index);
        *lane = mpi_to_u64(value) % count;
        return true;
    }

    return false;
}

static struct LirValue *lirgen_spill(struct LirGenBuilder *ctx, struct LirGenValues *values, struct LirGenShape shape)
{
    u64 size = shape.lanes * lir_type_sizeof(shape.elem);
    struct LirValue *slot = lir_emit_alloca(&ctx->builder, shape.parts * size, size);

    for (u32 i = 0; i < shape.parts; i++) {
        struct LirValue *address = lir_emit_iadd_imm(&ctx->builder, slot, u64_to_mpi(i * size));
        lir_emit_store(&ctx->builder, address, values->values[i], size);
    }

    return slot;
}

static struct LirValue *lirgen_lane_address(struct LirGenBuilder *ctx, struct LirValue *slot,
                                            struct MirVectorType *type, struct MirValue *index)
{
    struct LirValue *value = lirgen_zext(ctx, index->type, lirgen_value(ctx, index));
    if (lir_type_sizeof(value->type) > 8) {
        value = lir_emit_ireduce(&ctx->builder, value, lir_type_i64());
    } else {
        value = lir_emit_uextend(&ctx->builder, value, lir_type_i64());
    }

    struct mpi limit = u64_to_mpi(type->count - 1);
    if (is_power_of_2(type->count)) {
        value = lir_emit_band_imm(&ctx->builder, value, limit);
    } else {
        value = lir_emit_umin_imm(&ctx->builder, value, limit);
    }

    u64 size = lir_type_sizeof(lirgen_shape(ctx->module, &type->type).elem);
    value = lir_emit_ishl_imm(&ctx->builder, value, u64_to_mpi(ilog2(size)));
    return lir_emit_iadd(&ctx->builder, slot, value);
}

static struct LirValue *lirgen_emit_extract_element(struct LirGenBuilder *ctx, struct ExtractElementInst *inst)
{
    auto vector = container_of(inst->vector->type, struct MirVectorType, type);
    struct LirType *type = lirgen_scalar_type(vector->elem);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->vector->type);
    struct LirGenValues *values = lirgen_values(ctx, inst->vector);

    u32 lane;
    struct LirValue *value;
    if (lirgen_comptime_lane(inst->index, vector->count, &lane)) {
        value = lirgen_extract(ctx, values, shape.lanes, lane);
    } else {
        struct LirValue *slot = lirgen_spill(ctx, values, shape);
        struct LirValue *address = lirgen_lane_address(ctx, slot, vector, inst->index);
        value = lir_emit_load(&ctx->builder, shape.elem, address, lir_type_alignof(shape.elem));
    }

    return lirgen_integral_cast(ctx, value, type);
}

static size_t lirgen_element_range(struct LirGenBuilder *ctx, struct MirType *type, u32 index, size_t *count)
{
    switch (type->kind) {
    case MIR_TYPE_ARRAY: {
        auto array = container_of(type, struct MirArrayType, type);
        *count = lirgen_num_fields(ctx, array->elem);
        return index * *count;
    }

    case MIR_TYPE_STRUCT: {
        auto record = container_of(type, struct MirStructType, type);

        size_t sum = 0;
        for (size_t i = 0; i < index; i++) {
            sum += lirgen_num_fields(ctx, record->fields[i]);
        }

        *count = lirgen_num_fields(ctx, record->fields[index]);
        return sum;
    }

    default:
        unreachable();
    }
}

static struct LirGenValues *lirgen_emit_fabs(struct LirGenBuilder *ctx, struct UnaryInst *derived)
{
    struct LirGenValues *src = lirgen_values(ctx, derived->value);

    struct LirGenValues *values = lirgen_values_new(ctx, src->count);
    for (size_t i = 0; i < src->count; i++) {
        values->values[i] = lir_emit_fabs(&ctx->builder, src->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_fadd(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *values = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        values->values[i] = lir_emit_fadd(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return values;
}

static struct LirValue *lirgen_shuffle_bytes(struct LirGenBuilder *ctx, struct LirValue *a, struct LirValue *b,
                                             const u8 mask[16])
{
    struct LirType *type = &lir_type_vector(ctx->module->module, lir_type_i8(), 16)->type;
    struct LirValue *lhs = lir_emit_bitcast(&ctx->builder, a, type);
    struct LirValue *rhs = a != b ? lir_emit_bitcast(&ctx->builder, b, type) : lhs;
    return lir_emit_shuffle(&ctx->builder, lhs, rhs, mask);
}

static struct LirValue *lirgen_low_half(struct LirGenBuilder *ctx, struct LirValue *value, struct LirType *type)
{
    struct LirType *i64x2 = &lir_type_vector(ctx->module->module, lir_type_i64(), 2)->type;
    value = lir_emit_bitcast(&ctx->builder, value, i64x2);
    value = lir_emit_extractlane(&ctx->builder, value, 0);
    return lir_emit_bitcast(&ctx->builder, value, type);
}

static struct LirValue *lirgen_narrow(struct LirGenBuilder *ctx, struct LirValue *value, struct LirType *type)
{
    auto vector = container_of(type, struct LirVectorType, type);
    u64 size = lir_type_sizeof(vector->elem);

    u8 mask[16] = {};
    for (u64 i = 0; i < vector->count * size; i++) {
        mask[i] = i / size * size * 2 + i % size;
    }

    value = lirgen_shuffle_bytes(ctx, value, value, mask);
    return lirgen_low_half(ctx, value, type);
}

static struct LirValue *lirgen_widen(struct LirGenBuilder *ctx, struct LirValue *value)
{
    auto type = container_of(value->type, struct LirVectorType, type);
    struct LirVectorType *wide = lir_type_vector(ctx->module->module, type->elem, type->count * 2);
    struct LirVectorType *i64x2 = lir_type_vector(ctx->module->module, lir_type_i64(), 2);

    value = lir_emit_bitcast(&ctx->builder, value, lir_type_i64());
    value = lir_emit_scalar_to_vector(&ctx->builder, value, &i64x2->type);
    return lir_emit_bitcast(&ctx->builder, value, &wide->type);
}

static struct LirValue *lirgen_zext_part(struct LirGenBuilder *ctx, struct LirValue *value, struct LirType *type)
{
    if (lir_type_equal(value->type, type))
        return value;

    if (type->kind != LIR_TYPE_VECTOR)
        return lirgen_integral_cast(ctx, value, type);

    if (lir_type_sizeof(value->type) > lir_type_sizeof(type))
        return lirgen_narrow(ctx, value, type);

    value = lirgen_widen(ctx, value);
    return lir_emit_uwiden_low(&ctx->builder, value);
}

static struct LirGenValues *lirgen_zext_resize(struct LirGenBuilder *ctx, struct LirGenValues *values,
                                               struct LirGenShape src, struct LirGenShape dst, u32 count)
{
    if (src.lanes == dst.lanes) {
        struct LirType *type = lirgen_part_type(ctx->module, dst);

        struct LirGenValues *new = lirgen_values_new(ctx, dst.parts);
        for (u32 i = 0; i < dst.parts; i++) {
            new->values[i] = lirgen_zext_part(ctx, values->values[i], type);
        }

        return new;
    }

    struct LirValue **lanes = lirgen_lanes(ctx, values, src.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lanes[i] = lirgen_integral_cast(ctx, lanes[i], dst.elem);
    }

    return lirgen_from_lanes(ctx, dst, lanes, count);
}

static struct LirValue *lirgen_sext_part(struct LirGenBuilder *ctx, struct LirValue *value, struct LirType *type)
{
    if (lir_type_equal(value->type, type))
        return value;

    if (type->kind != LIR_TYPE_VECTOR)
        return lir_emit_sextend(&ctx->builder, value, type);

    value = lirgen_widen(ctx, value);
    return lir_emit_swiden_low(&ctx->builder, value);
}

static struct LirGenValues *lirgen_sext_resize(struct LirGenBuilder *ctx, struct LirGenValues *values,
                                               struct LirGenShape src, struct LirGenShape dst, u32 count)
{
    if (lir_type_sizeof(src.elem) > lir_type_sizeof(dst.elem))
        return lirgen_zext_resize(ctx, values, src, dst, count);

    if (src.lanes == dst.lanes) {
        struct LirType *type = lirgen_part_type(ctx->module, dst);

        struct LirGenValues *new = lirgen_values_new(ctx, dst.parts);
        for (u32 i = 0; i < dst.parts; i++) {
            new->values[i] = lirgen_sext_part(ctx, values->values[i], type);
        }

        return new;
    }

    struct LirValue **lanes = lirgen_lanes(ctx, values, src.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lanes[i] = lir_emit_sextend(&ctx->builder, lanes[i], dst.elem);
    }

    return lirgen_from_lanes(ctx, dst, lanes, count);
}

static struct LirGenValues *lirgen_compare_mask(struct LirGenBuilder *ctx, struct MirType *type,
                                                struct LirGenValues *masks)
{
    if (!mir_type_is_vector(type))
        return masks;

    struct LirGenShape src = lirgen_shape(ctx->module, type);
    src.elem = lir_type_lane(masks->values[0]->type);

    u32 count = mir_type_lanes(type);
    struct LirGenShape dst = lirgen_vector_shape(ctx->module, mir_type_i1(), count);

    return lirgen_sext_resize(ctx, masks, src, dst, count);
}

static struct LirGenValues *lirgen_emit_fcmp_oeq(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_fcmp_eq(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_fcmp_oge(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_fcmp_ge(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_fcmp_ogt(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_fcmp_gt(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_fcmp_ole(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_fcmp_le(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_fcmp_olt(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_fcmp_lt(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_fcmp_one(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_fcmp_one(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_fcmp_ord(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_fcmp_ord(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_fcmp_ueq(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_fcmp_ueq(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_fcmp_uge(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_fcmp_uge(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_fcmp_ugt(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_fcmp_ugt(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_fcmp_ule(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_fcmp_ule(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_fcmp_ult(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_fcmp_ult(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_fcmp_une(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_fcmp_ne(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_fcmp_uno(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_fcmp_uno(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_fcopysign(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *values = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        values->values[i] = lir_emit_fcopysign(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_sext_values(struct LirGenBuilder *ctx, struct MirValue *value)
{
    struct LirGenValues *values = lirgen_values(ctx, value);

    struct LirGenValues *new = lirgen_values_new(ctx, values->count);
    for (size_t i = 0; i < values->count; i++) {
        new->values[i] = lirgen_sext(ctx, value->type, values->values[i]);
    }

    return new;
}

static struct LirGenValues *lirgen_emit_fcvt_from_sint(struct LirGenBuilder *ctx, struct CastInst *inst)
{
    u32 count = mir_type_lanes(inst->type);
    struct LirGenShape src = lirgen_shape(ctx->module, inst->value->type);
    struct LirGenShape dst = lirgen_shape(ctx->module, inst->type);

    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_sext_values(ctx, inst->value), src.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lanes[i] = lir_emit_fcvt_from_sint(&ctx->builder, lanes[i], dst.elem);
    }

    return lirgen_from_lanes(ctx, dst, lanes, count);
}

static struct LirGenValues *lirgen_zext_values(struct LirGenBuilder *ctx, struct MirValue *value)
{
    struct LirGenValues *values = lirgen_values(ctx, value);

    struct LirGenValues *new = lirgen_values_new(ctx, values->count);
    for (size_t i = 0; i < values->count; i++) {
        new->values[i] = lirgen_zext(ctx, value->type, values->values[i]);
    }

    return new;
}

static struct LirGenValues *lirgen_emit_fcvt_from_uint(struct LirGenBuilder *ctx, struct CastInst *inst)
{
    u32 count = mir_type_lanes(inst->type);
    struct LirGenShape src = lirgen_shape(ctx->module, inst->value->type);
    struct LirGenShape dst = lirgen_shape(ctx->module, inst->type);

    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_zext_values(ctx, inst->value), src.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lanes[i] = lir_emit_fcvt_from_uint(&ctx->builder, lanes[i], dst.elem);
    }

    return lirgen_from_lanes(ctx, dst, lanes, count);
}

static struct LirGenValues *lirgen_emit_fcvt_to_sint(struct LirGenBuilder *ctx, struct CastInst *inst)
{
    u32 count = mir_type_lanes(inst->type);
    struct LirGenShape src = lirgen_shape(ctx->module, inst->value->type);
    struct LirGenShape dst = lirgen_shape(ctx->module, inst->type);

    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), src.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lanes[i] = lir_emit_fcvt_to_sint_sat(&ctx->builder, lanes[i], dst.elem);
    }

    return lirgen_from_lanes(ctx, dst, lanes, count);
}

static struct LirGenValues *lirgen_emit_fcvt_to_uint(struct LirGenBuilder *ctx, struct CastInst *inst)
{
    u32 count = mir_type_lanes(inst->type);
    struct LirGenShape src = lirgen_shape(ctx->module, inst->value->type);
    struct LirGenShape dst = lirgen_shape(ctx->module, inst->type);

    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), src.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lanes[i] = lir_emit_fcvt_to_uint_sat(&ctx->builder, lanes[i], dst.elem);
    }

    return lirgen_from_lanes(ctx, dst, lanes, count);
}

static struct LirGenValues *lirgen_emit_fdemote(struct LirGenBuilder *ctx, struct CastInst *inst)
{
    u32 count = mir_type_lanes(inst->type);
    struct LirGenShape src = lirgen_shape(ctx->module, inst->value->type);
    struct LirGenShape dst = lirgen_shape(ctx->module, inst->type);

    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), src.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lanes[i] = lir_emit_fdemote(&ctx->builder, lanes[i], dst.elem);
    }

    return lirgen_from_lanes(ctx, dst, lanes, count);
}

static struct LirGenValues *lirgen_emit_fdiv(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *values = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        values->values[i] = lir_emit_fdiv(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_floor(struct LirGenBuilder *ctx, struct UnaryInst *derived)
{
    struct LirGenValues *src = lirgen_values(ctx, derived->value);

    struct LirGenValues *values = lirgen_values_new(ctx, src->count);
    for (size_t i = 0; i < src->count; i++) {
        values->values[i] = lir_emit_floor(&ctx->builder, src->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_fma(struct LirGenBuilder *ctx, struct FMulAddInst *inst)
{
    struct LirGenValues *a = lirgen_values(ctx, inst->a);
    struct LirGenValues *b = lirgen_values(ctx, inst->b);
    struct LirGenValues *c = lirgen_values(ctx, inst->c);

    struct LirGenValues *values = lirgen_values_new(ctx, a->count);
    for (size_t i = 0; i < a->count; i++) {
        values->values[i] = lir_emit_fma(&ctx->builder, a->values[i], b->values[i], c->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_fmuladd(struct LirGenBuilder *ctx, struct FMulAddInst *inst)
{
    if (mir_type_lane(inst->a->type) != mir_type_f128())
        return lirgen_emit_fma(ctx, inst);

    struct LirGenValues *a = lirgen_values(ctx, inst->a);
    struct LirGenValues *b = lirgen_values(ctx, inst->b);
    struct LirGenValues *c = lirgen_values(ctx, inst->c);

    struct LirGenValues *values = lirgen_values_new(ctx, a->count);
    for (size_t i = 0; i < a->count; i++) {
        struct LirValue *product = lir_emit_fmul(&ctx->builder, a->values[i], b->values[i]);
        values->values[i] = lir_emit_fadd(&ctx->builder, product, c->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_fmaximum(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *values = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        values->values[i] = lir_emit_fmax(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_fmaxnum(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *values = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        values->values[i] = lirgen_fmaximumnum(ctx, lhs->values[i], rhs->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_fminimum(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *values = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        values->values[i] = lir_emit_fmin(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_fminnum(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *values = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        values->values[i] = lirgen_fminimumnum(ctx, lhs->values[i], rhs->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_fmul(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *values = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        values->values[i] = lir_emit_fmul(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_fneg(struct LirGenBuilder *ctx, struct UnaryInst *derived)
{
    struct LirGenValues *src = lirgen_values(ctx, derived->value);

    struct LirGenValues *values = lirgen_values_new(ctx, src->count);
    for (size_t i = 0; i < src->count; i++) {
        values->values[i] = lir_emit_fneg(&ctx->builder, src->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_fpromote(struct LirGenBuilder *ctx, struct CastInst *inst)
{
    u32 count = mir_type_lanes(inst->type);
    struct LirGenShape src = lirgen_shape(ctx->module, inst->value->type);
    struct LirGenShape dst = lirgen_shape(ctx->module, inst->type);

    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), src.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lanes[i] = lir_emit_fpromote(&ctx->builder, lanes[i], dst.elem);
    }

    return lirgen_from_lanes(ctx, dst, lanes, count);
}

static struct LirValue *lirgen_funnel_left(struct LirGenBuilder *ctx, struct MirType *type, struct LirValue *a,
                                           struct LirValue *b, struct LirValue *shift)
{
    u64 bits = mir_type_bitsof(type);
    shift = lirgen_zext(ctx, type, shift);

    struct LirValue *inverse;
    if (bits == lir_type_sizeof(a->type) * 8) {
        if (a == b)
            return lir_emit_rotl(&ctx->builder, a, shift);

        inverse = lir_emit_bnot(&ctx->builder, shift);
    } else {
        struct LirValue *limit = lir_emit_iconst(&ctx->builder, a->type, u64_to_mpi(bits - 1));
        shift = lir_emit_urem_imm(&ctx->builder, shift, u64_to_mpi(bits));
        inverse = lir_emit_isub(&ctx->builder, limit, shift);
        b = lirgen_zext(ctx, type, b);
    }

    a = lir_emit_ishl(&ctx->builder, a, shift);
    b = lir_emit_ushr_imm(&ctx->builder, b, u64_to_mpi(1));
    b = lir_emit_ushr(&ctx->builder, b, inverse);
    return lir_emit_bor(&ctx->builder, a, b);
}

static struct LirGenValues *lirgen_emit_fshl(struct LirGenBuilder *ctx, struct MirValue *first, struct MirValue *second,
                                             struct MirValue *amount)
{
    u32 count = mir_type_lanes(first->type);
    struct MirType *type = mir_type_lane(first->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, first->type);

    struct LirValue **lhs = lirgen_lanes(ctx, lirgen_values(ctx, first), shape.lanes, count);
    struct LirValue **shift = lirgen_lanes(ctx, lirgen_values(ctx, amount), shape.lanes, count);

    struct LirValue **rhs = lhs;
    if (second != first) {
        rhs = lirgen_lanes(ctx, lirgen_values(ctx, second), shape.lanes, count);
    }

    for (u32 i = 0; i < count; i++) {
        lhs[i] = lirgen_funnel_left(ctx, type, lhs[i], rhs[i], shift[i]);
    }

    return lirgen_from_lanes(ctx, shape, lhs, count);
}

static struct LirValue *lirgen_funnel_right(struct LirGenBuilder *ctx, struct MirType *type, struct LirValue *a,
                                            struct LirValue *b, struct LirValue *shift)
{
    u64 bits = mir_type_bitsof(type);
    shift = lirgen_zext(ctx, type, shift);

    struct LirValue *inverse;
    if (bits == lir_type_sizeof(a->type) * 8) {
        if (a == b)
            return lir_emit_rotr(&ctx->builder, a, shift);

        inverse = lir_emit_bnot(&ctx->builder, shift);
    } else {
        struct LirValue *limit = lir_emit_iconst(&ctx->builder, a->type, u64_to_mpi(bits - 1));
        shift = lir_emit_urem_imm(&ctx->builder, shift, u64_to_mpi(bits));
        inverse = lir_emit_isub(&ctx->builder, limit, shift);
        b = lirgen_zext(ctx, type, b);
    }

    b = lir_emit_ushr(&ctx->builder, b, shift);
    a = lir_emit_ishl_imm(&ctx->builder, a, u64_to_mpi(1));
    a = lir_emit_ishl(&ctx->builder, a, inverse);
    return lir_emit_bor(&ctx->builder, a, b);
}

static struct LirGenValues *lirgen_emit_fshr(struct LirGenBuilder *ctx, struct MirValue *first, struct MirValue *second,
                                             struct MirValue *amount)
{
    u32 count = mir_type_lanes(first->type);
    struct MirType *type = mir_type_lane(first->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, first->type);

    struct LirValue **lhs = lirgen_lanes(ctx, lirgen_values(ctx, first), shape.lanes, count);
    struct LirValue **shift = lirgen_lanes(ctx, lirgen_values(ctx, amount), shape.lanes, count);

    struct LirValue **rhs = lhs;
    if (second != first) {
        rhs = lirgen_lanes(ctx, lirgen_values(ctx, second), shape.lanes, count);
    }

    for (u32 i = 0; i < count; i++) {
        lhs[i] = lirgen_funnel_right(ctx, type, lhs[i], rhs[i], shift[i]);
    }

    return lirgen_from_lanes(ctx, shape, lhs, count);
}

static struct LirGenValues *lirgen_emit_fsub(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *values = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        values->values[i] = lir_emit_fsub(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return values;
}

static struct LirValue *lirgen_emit_gep_index(struct LirGenBuilder *ctx, struct MirValue *index, u64 scale)
{
    struct LirValue *value = lirgen_value(ctx, index);
    value = lirgen_sext(ctx, index->type, value);

    if (lir_type_sizeof(value->type) > 8) {
        value = lir_emit_ireduce(&ctx->builder, value, lir_type_i64());
    } else {
        value = lir_emit_sextend(&ctx->builder, value, lir_type_i64());
    }

    return lir_emit_imul_imm(&ctx->builder, value, u64_to_mpi(scale));
}

static struct LirValue *lirgen_emit_gep(struct LirGenBuilder *ctx, struct GetElementPtrInst *inst)
{
    struct MirType *type = inst->type;
    struct LirValue *ptr = lirgen_value(ctx, inst->addr);

    for (size_t i = 0; i < inst->count; i++) {
        struct MirValue *index = inst->indices[i];
        if (i > 0 && mir_type_is_struct(type)) {
            auto record = container_of(type, struct MirStructType, type);
            struct mpi value = lirgen_integer_constant(index);

            size_t field = mpi_to_u64(value);
            u64 offset = mir_type_offsetof(record, field);

            ptr = lir_emit_iadd_imm(&ctx->builder, ptr, u64_to_mpi(offset));
            type = record->fields[field];
            continue;
        }

        u64 size;
        if (i > 0 && mir_type_is_array(type)) {
            type = container_of(type, struct MirArrayType, type)->elem;
            size = mir_type_sizeof(type);
        } else if (i > 0 && mir_type_is_vector(type)) {
            // note: the lanes of a vector have no padding between them.
            type = container_of(type, struct MirVectorType, type)->elem;
            size = DIV_ROUND_UP(mir_type_bitsof(type), 8);
        } else {
            size = mir_type_sizeof(type);
        }

        if (!size || mir_value_is_zero(index))
            continue;

        if (index->kind == MIR_VALUE_INTEGER) {
            struct mpi offset = lirgen_integer_constant(index);
            if (offset.size < 64) {
                offset = mpi_sextend(offset, 64);
            }

            u64 bytes = mpi_to_u64(offset) * size;
            ptr = lir_emit_iadd_imm(&ctx->builder, ptr, u64_to_mpi(bytes));
            continue;
        }

        struct LirValue *offset = lirgen_emit_gep_index(ctx, index, size);
        ptr = lir_emit_iadd(&ctx->builder, ptr, offset);
    }

    return ptr;
}

static struct LirGenValues *lirgen_emit_iabs(struct LirGenBuilder *ctx, struct IAbsInst *derived)
{
    struct LirGenValues *src = lirgen_sext_values(ctx, derived->value);

    struct LirGenValues *values = lirgen_values_new(ctx, src->count);
    for (size_t i = 0; i < src->count; i++) {
        values->values[i] = lir_emit_iabs(&ctx->builder, src->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_iadd(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *values = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        values->values[i] = lir_emit_iadd(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_icmp_eq(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_zext_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_zext_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_icmp_eq(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_icmp_ne(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_zext_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_zext_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_icmp_ne(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_icmp_sge(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_sext_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_sext_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_icmp_sge(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_icmp_sgt(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_sext_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_sext_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_icmp_sgt(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_icmp_sle(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_sext_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_sext_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_icmp_sle(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_icmp_slt(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_sext_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_sext_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_icmp_slt(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_icmp_uge(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_zext_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_zext_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_icmp_uge(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_icmp_ugt(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_zext_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_zext_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_icmp_ugt(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_icmp_ule(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_zext_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_zext_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_icmp_ule(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_icmp_ult(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_zext_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_zext_values(ctx, derived->rhs);

    struct LirGenValues *masks = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        masks->values[i] = lir_emit_icmp_ult(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return lirgen_compare_mask(ctx, derived->lhs->type, masks);
}

static struct LirGenValues *lirgen_emit_imul(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *values = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        values->values[i] = lir_emit_imul(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_ineg(struct LirGenBuilder *ctx, struct UnaryInst *derived)
{
    struct LirGenValues *src = lirgen_values(ctx, derived->value);

    struct LirGenValues *values = lirgen_values_new(ctx, src->count);
    for (size_t i = 0; i < src->count; i++) {
        values->values[i] = lir_emit_ineg(&ctx->builder, src->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_insert_element(struct LirGenBuilder *ctx, struct InsertElementInst *inst)
{
    auto vector = container_of(inst->vector->type, struct MirVectorType, type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->vector->type);

    struct LirValue *value = lirgen_value(ctx, inst->value);
    value = lirgen_integral_cast(ctx, value, shape.elem);

    struct LirGenValues *src = lirgen_values(ctx, inst->vector);
    struct LirGenValues *dst = lirgen_values_new(ctx, shape.parts);

    u32 lane;
    if (lirgen_comptime_lane(inst->index, vector->count, &lane)) {
        memcpy(dst->values, src->values, shape.parts * sizeof(struct LirValue *));
        lirgen_insert(ctx, dst, shape.lanes, lane, value);
        return dst;
    }

    struct LirValue *slot = lirgen_spill(ctx, src, shape);
    struct LirValue *address = lirgen_lane_address(ctx, slot, vector, inst->index);
    lir_emit_store(&ctx->builder, address, value, lir_type_alignof(shape.elem));

    u64 size = shape.lanes * lir_type_sizeof(shape.elem);
    struct LirType *type = lirgen_part_type(ctx->module, shape);

    for (u32 i = 0; i < shape.parts; i++) {
        struct LirValue *address = lir_emit_iadd_imm(&ctx->builder, slot, u64_to_mpi(i * size));
        dst->values[i] = lir_emit_load(&ctx->builder, type, address, size);
    }

    return dst;
}

static struct LirValue *lirgen_emit_fpclass_range(struct LirGenBuilder *ctx, struct LirValue *bits, struct mpi sign,
                                                  struct mpi low, struct mpi high, u32 mask, struct LirValue *result)
{
    if (!mask)
        return result;

    bool negative = mask & (MPF_FPCLASS_NINF | MPF_FPCLASS_NNORMAL | MPF_FPCLASS_NSUBNORMAL | MPF_FPCLASS_NZERO);
    bool positive = mask & (MPF_FPCLASS_PINF | MPF_FPCLASS_PNORMAL | MPF_FPCLASS_PSUBNORMAL | MPF_FPCLASS_PZERO);

    if ((mask & MPF_FPCLASS_NAN) || (negative && positive)) {
        struct mpi magnitude = mpi_isub_imm_u(sign, 1);
        bits = lir_emit_band_imm(&ctx->builder, bits, magnitude);
    } else if (negative) {
        low = mpi_bor(low, sign);
        high = mpi_bor(high, sign);
    }

    struct LirValue *match;
    if (mpi_eq(low, high)) {
        match = lir_emit_icmp_eq_imm(&ctx->builder, bits, low);
    } else {
        struct LirValue *offset = mpi_usign(low) ? lir_emit_isub_imm(&ctx->builder, bits, low) : bits;
        match = lir_emit_icmp_ule_imm(&ctx->builder, offset, mpi_isub(high, low));
    }

    return result ? lir_emit_bor(&ctx->builder, result, match) : match;
}

static bool lirgen_is_constant(struct MirValue *value)
{
    switch (value->kind) {
    case MIR_VALUE_POISON:
    case MIR_VALUE_UNDEF:
        return false;

    case MIR_VALUE_FLOAT:
    case MIR_VALUE_INTEGER:
        return true;

    case MIR_VALUE_ARRAY: {
        auto derived = container_of(value, struct MirArrayValue, value);
        size_t count = container_of(value->type, struct MirArrayType, type)->count;

        for (size_t i = 0; i < count; i++) {
            if (!lirgen_is_constant(derived->elems[i]))
                return false;
        }

        return true;
    }

    case MIR_VALUE_STRUCT: {
        auto derived = container_of(value, struct MirStructValue, value);
        size_t count = container_of(value->type, struct MirStructType, type)->count;

        for (size_t i = 0; i < count; i++) {
            if (!lirgen_is_constant(derived->fields[i]))
                return false;
        }

        return true;
    }

    case MIR_VALUE_VECTOR: {
        auto derived = container_of(value, struct MirVectorValue, value);
        size_t count = container_of(value->type, struct MirVectorType, type)->count;

        for (size_t i = 0; i < count; i++) {
            if (!lirgen_is_constant(derived->elems[i]))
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

static struct LirValue *lirgen_is_fp_class(struct LirGenBuilder *ctx, struct LirValue *value, u32 mask)
{
    if (!mask || mask == 0x3ff)
        return lir_emit_iconst(&ctx->builder, lir_type_i8(), u64_to_mpi(!!mask));

    if (mask == MPF_FPCLASS_NAN)
        return lir_emit_fcmp_uno(&ctx->builder, value, value);

    if (mask == (0x3ff ^ MPF_FPCLASS_NAN))
        return lir_emit_fcmp_eq(&ctx->builder, value, value);

    if (mask == MPF_FPCLASS_ZERO) {
        struct LirValue *zero = lirgen_zero(ctx, value->type);
        return lir_emit_fcmp_eq(&ctx->builder, value, zero);
    }

    struct mpf_type format = lirgen_float_format(value->type);
    struct LirType *type = lirgen_integer_type(format.exponents + format.mantissas);
    struct LirValue *bits = lir_emit_bitcast(&ctx->builder, value, type);

    struct mpi one = mpi_new(lir_type_sizeof(type) * 8, 1, 0);
    struct mpi sign = mpi_ishl_imm_u(one, format.exponents + format.mantissas - 1);
    struct mpi normal = mpi_ishl_imm_u(one, format.mantissas - 1);
    struct mpi infinity = mpi_isub(sign, normal);
    struct mpi quiet = mpi_iadd(infinity, mpi_ushr_imm_u(normal, 1));
    struct mpi zero = mpi_umin_new(one.size);
    struct mpi max_normal = mpi_isub_imm_u(infinity, 1);

    if (mask == MPF_FPCLASS_FINITE)
        return lirgen_emit_fpclass_range(ctx, bits, sign, zero, max_normal, mask, nullptr);

    struct mpi min_snan = mpi_iadd_imm_u(infinity, 1);
    struct mpi max_snan = mpi_isub_imm_u(quiet, 1);
    struct mpi max_nan = mpi_isub_imm_u(sign, 1);
    struct mpi max_subnormal = mpi_isub_imm_u(normal, 1);

    struct LirValue *result = nullptr;
    result = lirgen_emit_fpclass_range(ctx, bits, sign, min_snan, max_snan, mask & MPF_FPCLASS_SNAN, result);
    result = lirgen_emit_fpclass_range(ctx, bits, sign, quiet, max_nan, mask & MPF_FPCLASS_QNAN, result);
    result = lirgen_emit_fpclass_range(ctx, bits, sign, infinity, infinity, mask & MPF_FPCLASS_INF, result);
    result = lirgen_emit_fpclass_range(ctx, bits, sign, normal, max_normal, mask & MPF_FPCLASS_NORMAL, result);
    result = lirgen_emit_fpclass_range(ctx, bits, sign, one, max_subnormal, mask & MPF_FPCLASS_SUBNORMAL, result);
    return lirgen_emit_fpclass_range(ctx, bits, sign, zero, zero, mask & MPF_FPCLASS_ZERO, result);
}

static struct LirGenValues *lirgen_emit_is_fp_class(struct LirGenBuilder *ctx, struct IsFPClassInst *inst)
{
    struct MirType *type = inst->value->type;
    if (!mir_type_is_vector(type)) {
        struct LirValue *value = lirgen_value(ctx, inst->value);
        return lirgen_single(ctx, lirgen_is_fp_class(ctx, value, inst->mask));
    }

    u32 count = mir_type_lanes(type);
    struct LirGenShape src = lirgen_shape(ctx->module, type);
    struct LirGenShape dst = lirgen_vector_shape(ctx->module, mir_type_i1(), count);

    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), src.lanes, count);
    for (u32 i = 0; i < count; i++) {
        struct LirValue *result = lirgen_is_fp_class(ctx, lanes[i], inst->mask);
        lanes[i] = lirgen_integral_cast(ctx, result, dst.elem);
    }

    return lirgen_from_lanes(ctx, dst, lanes, count);
}

static struct LirValue *lirgen_shift_amount(struct LirGenBuilder *ctx, struct LirValue *amount)
{
    if (amount->type->kind != LIR_TYPE_VECTOR)
        return amount;

    if (amount->inst->kind != LIR_INST_VCONST)
        return nullptr;

    auto derived = container_of(amount->inst, struct LirVConstInst, inst);
    auto type = container_of(amount->type, struct LirVectorType, type);

    u64 size = lir_type_sizeof(type->elem);
    for (u32 i = 1; i < type->count; i++) {
        if (memcmp(derived->bytes, derived->bytes + i * size, size))
            return nullptr;
    }

    return lir_emit_iconst(&ctx->builder, lir_type_i8(), u64_to_mpi(derived->bytes[0]));
}

static struct LirValue *lirgen_ishl(struct LirGenBuilder *ctx, struct LirValue *value, struct LirValue *amount)
{
    struct LirValue *scalar = lirgen_shift_amount(ctx, amount);
    if (scalar)
        return lir_emit_ishl(&ctx->builder, value, scalar);

    auto type = container_of(value->type, struct LirVectorType, type);

    struct LirValue *result = value;
    for (u32 i = 0; i < type->count; i++) {
        struct LirValue *lane = lir_emit_extractlane(&ctx->builder, value, i);
        struct LirValue *shift = lir_emit_extractlane(&ctx->builder, amount, i);
        lane = lir_emit_ishl(&ctx->builder, lane, shift);
        result = lir_emit_insertlane(&ctx->builder, result, lane, i);
    }

    return result;
}

static struct LirGenValues *lirgen_emit_ishl(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_zext_values(ctx, derived->rhs);

    struct LirGenValues *values = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        values->values[i] = lirgen_ishl(ctx, lhs->values[i], rhs->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_isub(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, derived->rhs);

    struct LirGenValues *values = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        values->values[i] = lir_emit_isub(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_ldexp(struct LirGenBuilder *ctx, struct BinaryInst *inst)
{
    u32 count = mir_type_lanes(inst->lhs->type);
    struct LirGenShape lhs_shape = lirgen_shape(ctx->module, inst->lhs->type);
    struct LirGenShape rhs_shape = lirgen_shape(ctx->module, inst->rhs->type);

    struct LirValue **lhs_lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->lhs), lhs_shape.lanes, count);
    struct LirValue **rhs_lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->rhs), rhs_shape.lanes, count);

    u64 bits = lir_type_sizeof(rhs_shape.elem) * 8;
    for (u32 i = 0; i < count; i++) {
        struct LirValue *exp = lirgen_sext(ctx, inst->rhs->type, rhs_lanes[i]);
        if (bits > 32) {
            struct mpi min = mpi_sextend(mpi_smin_new(32), bits);
            struct mpi max = mpi_sextend(mpi_smax_new(32), bits);

            exp = lir_emit_smax_imm(&ctx->builder, exp, min);
            exp = lir_emit_smin_imm(&ctx->builder, exp, max);
            exp = lir_emit_ireduce(&ctx->builder, exp, lir_type_i32());
        } else if (bits < 32) {
            exp = lir_emit_sextend(&ctx->builder, exp, lir_type_i32());
        }

        struct LirValue *args[] = {lhs_lanes[i], exp};
        lhs_lanes[i] = lirgen_emit_math_call(ctx, "ldexp", lhs_shape.elem, args, 2);
    }

    return lirgen_from_lanes(ctx, lhs_shape, lhs_lanes, count);
}

static struct LirValue *lirgen_emit_math_to_int(struct LirGenBuilder *ctx, const char *name, struct LirValue *arg,
                                                struct LirType *type)
{
    struct LirValue *result = lirgen_emit_math_call(ctx, name, lir_type_i64(), &arg, 1);
    return lirgen_integral_cast(ctx, result, type);
}

static struct LirGenValues *lirgen_emit_load(struct LirGenBuilder *ctx, struct LoadInst *inst)
{
    struct LirValue *addr = lirgen_value(ctx, inst->addr);
    if (inst->ordering == MIR_ATOMIC_NONE)
        return lirgen_load_values(ctx, inst->type, addr, inst->alignment);

    struct LirType *type = lirgen_type(ctx->module, inst->type);
    struct LirType *integer = lirgen_integer_type(lir_type_sizeof(type) * 8);
    struct LirValue *bits = lir_emit_atomic_load(&ctx->builder, integer, addr, inst->alignment);

    struct LirValue *value = lir_emit_bitcast(&ctx->builder, bits, type);
    return lirgen_single(ctx, value);
}

static struct LirValue *lirgen_emit_lrint(struct LirGenBuilder *ctx, const char *name, struct CastInst *inst)
{
    struct LirValue *arg = lirgen_value(ctx, inst->value);
    struct LirType *type = lirgen_type(ctx->module, inst->type);

    // note: the library function returns 64 bits, so a wider result rounds the value before converting it.
    if (lir_type_sizeof(type) > 8) {
        struct LirValue *value = lir_emit_nearest(&ctx->builder, arg);
        return lir_emit_fcvt_to_sint_sat(&ctx->builder, value, type);
    }

    return lirgen_emit_math_to_int(ctx, name, arg, type);
}

static struct LirValue *lirgen_emit_lround(struct LirGenBuilder *ctx, const char *name, struct CastInst *inst)
{
    struct LirValue *arg = lirgen_value(ctx, inst->value);
    struct LirType *type = lirgen_type(ctx->module, inst->type);

    // note: the library function returns 64 bits, so a wider result rounds the value before converting it.
    if (lir_type_sizeof(type) > 8) {
        struct LirValue *value = lirgen_emit_math_call(ctx, "round", arg->type, &arg, 1);
        return lir_emit_fcvt_to_sint_sat(&ctx->builder, value, type);
    }

    return lirgen_emit_math_to_int(ctx, name, arg, type);
}

static bool lirgen_memory_is_small(u64 size)
{
    return size / lirgen_alignment(8, size) <= 4;
}

static void lirgen_emit_memcpy_inline(struct LirGenBuilder *ctx, struct LirValue *dst, struct LirValue *src, u64 align,
                                      u64 size)
{
    u64 access = lirgen_alignment(8, size);
    struct LirType *type = lirgen_integer_type(access * 8);

    u64 count = size / access;
    struct LirValue **values = arena_bump(&ctx->arena, count * sizeof(struct LirValue *));

    for (u64 i = 0; i < count; i++) {
        struct LirValue *address = lir_emit_iadd_imm(&ctx->builder, src, u64_to_mpi(i * access));
        values[i] = lir_emit_load(&ctx->builder, type, address, lirgen_alignment(align, i * access));
    }

    for (u64 i = 0; i < count; i++) {
        struct LirValue *address = lir_emit_iadd_imm(&ctx->builder, dst, u64_to_mpi(i * access));
        lir_emit_store(&ctx->builder, address, values[i], lirgen_alignment(align, i * access));
    }
}

static void lirgen_emit_memcpy(struct LirGenBuilder *ctx, struct MemCpyInst *inst)
{
    if (mir_value_is_zero(inst->len))
        return;

    struct LirValue *dst = lirgen_value(ctx, inst->dst);
    struct LirValue *src = lirgen_value(ctx, inst->src);

    if (inst->len->kind == MIR_VALUE_INTEGER) {
        struct mpi value = lirgen_integer_constant(inst->len);
        u64 size = mpi_to_u64(value);

        if (lirgen_memory_is_small(size) || inst->kind == MIR_INST_MEMCPY_INLINE) {
            u64 align = min(inst->dst_alignment, inst->src_alignment);
            lirgen_emit_memcpy_inline(ctx, dst, src, align, size);
            return;
        }
    }

    struct LirValue *len = lirgen_value(ctx, inst->len);
    len = lirgen_zext(ctx, inst->len->type, len);
    len = lirgen_integral_cast(ctx, len, lir_type_i64());

    struct LirValue *result;
    lirgen_emit_libcall(ctx, "memcpy", lir_type_i64(), 1, (struct LirValue *[]){dst, src, len}, 3, &result);
}

static void lirgen_emit_memmove(struct LirGenBuilder *ctx, struct MemCpyInst *inst)
{
    if (mir_value_is_zero(inst->len))
        return;

    struct LirValue *dst = lirgen_value(ctx, inst->dst);
    struct LirValue *src = lirgen_value(ctx, inst->src);

    if (inst->len->kind == MIR_VALUE_INTEGER) {
        struct mpi value = lirgen_integer_constant(inst->len);
        u64 size = mpi_to_u64(value);

        if (lirgen_memory_is_small(size)) {
            u64 align = min(inst->dst_alignment, inst->src_alignment);
            lirgen_emit_memcpy_inline(ctx, dst, src, align, size);
            return;
        }
    }

    struct LirValue *len = lirgen_value(ctx, inst->len);
    len = lirgen_zext(ctx, inst->len->type, len);
    len = lirgen_integral_cast(ctx, len, lir_type_i64());

    struct LirValue *result;
    lirgen_emit_libcall(ctx, "memmove", lir_type_i64(), 1, (struct LirValue *[]){dst, src, len}, 3, &result);
}

static void lirgen_emit_memset_inline(struct LirGenBuilder *ctx, struct LirValue *dst, struct MirValue *val, u64 align,
                                      u64 size)
{
    u64 access = lirgen_alignment(8, size);
    struct LirType *type = lirgen_integer_type(access * 8);
    struct mpi splat = mpi_new(access * 8, 0x0101010101010101ULL, 0);

    struct LirValue *value;
    if (val->kind == MIR_VALUE_INTEGER) {
        auto derived = container_of(val, struct MirIntegerValue, value);
        u8 byte = mpi_to_u64(derived->number);
        value = lir_emit_iconst(&ctx->builder, type, mpi_imul_imm_u(splat, byte));
    } else {
        struct LirValue *byte = lirgen_value(ctx, val);
        value = lir_emit_uextend(&ctx->builder, byte, type);
        value = lir_emit_imul_imm(&ctx->builder, value, splat);
    }

    for (u64 offset = 0; offset < size; offset += access) {
        struct LirValue *address = lir_emit_iadd_imm(&ctx->builder, dst, u64_to_mpi(offset));
        lir_emit_store(&ctx->builder, address, value, lirgen_alignment(align, offset));
    }
}

static void lirgen_emit_memset(struct LirGenBuilder *ctx, struct MemSetInst *inst)
{
    if (mir_value_is_zero(inst->len))
        return;

    struct LirValue *dst = lirgen_value(ctx, inst->dst);
    if (inst->len->kind == MIR_VALUE_INTEGER) {
        struct mpi value = lirgen_integer_constant(inst->len);
        u64 size = mpi_to_u64(value);

        bool small = inst->val->kind == MIR_VALUE_INTEGER && lirgen_memory_is_small(size);
        if (small || inst->kind == MIR_INST_MEMSET_INLINE) {
            lirgen_emit_memset_inline(ctx, dst, inst->val, inst->alignment, size);
            return;
        }
    }

    struct LirValue *val = lirgen_value(ctx, inst->val);
    val = lir_emit_uextend(&ctx->builder, val, lir_type_i32());

    struct LirValue *len = lirgen_value(ctx, inst->len);
    len = lirgen_zext(ctx, inst->len->type, len);
    len = lirgen_integral_cast(ctx, len, lir_type_i64());

    struct LirValue *result;
    lirgen_emit_libcall(ctx, "memset", lir_type_i64(), 1, (struct LirValue *[]){dst, val, len}, 3, &result);
}

static struct LirGenValues *lirgen_emit_nearest(struct LirGenBuilder *ctx, struct UnaryInst *inst)
{
    struct LirGenValues *src = lirgen_values(ctx, inst->value);

    struct LirGenValues *values = lirgen_values_new(ctx, src->count);
    for (size_t i = 0; i < src->count; i++) {
        values->values[i] = lir_emit_nearest(&ctx->builder, src->values[i]);
    }

    return values;
}

static struct mpi lirgen_object_size(struct ObjectSizeInst *inst)
{
    struct mpi zero = mpi_umin_new(64);
    struct mpi unknown = inst->min ? zero : mpi_umax_new(64);

    switch (inst->addr->kind) {
    case MIR_VALUE_POISON:
    case MIR_VALUE_UNDEF:
        return zero;

    case MIR_VALUE_INTEGER:
        return inst->null_unknown || !mir_value_is_zero(inst->addr) ? unknown : zero;

    case MIR_VALUE_GLOBAL: {
        auto derived = container_of(inst->addr, struct MirGlobalValue, value);
        struct MirSymbol *symbol = derived->global->symbol;

        // note: the type of an object defined elsewhere is only a lower bound of its size,
        //       which is not enough for the maximum size and for the dynamic size.
        if (symbol->linkage == MIR_LINKAGE_IMPORT && (!inst->min || inst->dynamic))
            return unknown;

        if (derived->offset < 0)
            return inst->dynamic ? zero : unknown;

        u64 size = mir_type_sizeof(symbol->type);
        u64 offset = min(size, u64(derived->offset));
        return u64_to_mpi(size - offset);
    }

    case MIR_VALUE_FUNCTION:
    case MIR_VALUE_INST:
    case MIR_VALUE_PARAM:
        return unknown;

    default:
        unreachable();
    }
}

static struct LirValue *lirgen_pdep(struct LirGenBuilder *ctx, struct MirType *type, struct LirValue *value,
                                    struct LirValue *mask)
{
    struct LirValue *one = lir_emit_iconst(&ctx->builder, value->type, u64_to_mpi(1));

    struct LirValue *index = lirgen_zero(ctx, value->type);
    struct LirValue *result = index;

    u64 bits = mir_type_bitsof(type);
    for (u64 i = 0; i < bits; i++) {
        struct LirValue *shift = lir_emit_iconst(&ctx->builder, value->type, u64_to_mpi(i));
        struct LirValue *bit = lir_emit_band(&ctx->builder, lir_emit_ushr(&ctx->builder, mask, shift), one);
        struct LirValue *part = lir_emit_band(&ctx->builder, lir_emit_ushr(&ctx->builder, value, index), bit);
        result = lir_emit_bor(&ctx->builder, result, lir_emit_ishl(&ctx->builder, part, shift));
        index = lir_emit_iadd(&ctx->builder, index, bit);
    }

    return result;
}

static struct LirGenValues *lirgen_emit_pdep(struct LirGenBuilder *ctx, struct BinaryInst *inst)
{
    u32 count = mir_type_lanes(inst->lhs->type);
    struct MirType *type = mir_type_lane(inst->lhs->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->lhs->type);

    struct LirValue **lhs = lirgen_lanes(ctx, lirgen_values(ctx, inst->lhs), shape.lanes, count);
    struct LirValue **rhs = lirgen_lanes(ctx, lirgen_values(ctx, inst->rhs), shape.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lhs[i] = lirgen_pdep(ctx, type, lhs[i], rhs[i]);
    }

    return lirgen_from_lanes(ctx, shape, lhs, count);
}

static struct LirValue *lirgen_pext(struct LirGenBuilder *ctx, struct MirType *type, struct LirValue *value,
                                    struct LirValue *mask)
{
    value = lir_emit_band(&ctx->builder, value, mask);
    struct LirValue *one = lir_emit_iconst(&ctx->builder, value->type, u64_to_mpi(1));

    struct LirValue *index = lirgen_zero(ctx, value->type);
    struct LirValue *result = index;

    u64 bits = mir_type_bitsof(type);
    for (u64 i = 0; i < bits; i++) {
        struct LirValue *shift = lir_emit_iconst(&ctx->builder, value->type, u64_to_mpi(i));
        struct LirValue *bit = lir_emit_band(&ctx->builder, lir_emit_ushr(&ctx->builder, mask, shift), one);
        struct LirValue *part = lir_emit_band(&ctx->builder, lir_emit_ushr(&ctx->builder, value, shift), one);
        result = lir_emit_bor(&ctx->builder, result, lir_emit_ishl(&ctx->builder, part, index));
        index = lir_emit_iadd(&ctx->builder, index, bit);
    }

    return result;
}

static struct LirGenValues *lirgen_emit_pext(struct LirGenBuilder *ctx, struct BinaryInst *inst)
{
    u32 count = mir_type_lanes(inst->lhs->type);
    struct MirType *type = mir_type_lane(inst->lhs->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->lhs->type);

    struct LirValue **lhs = lirgen_lanes(ctx, lirgen_values(ctx, inst->lhs), shape.lanes, count);
    struct LirValue **rhs = lirgen_lanes(ctx, lirgen_values(ctx, inst->rhs), shape.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lhs[i] = lirgen_pext(ctx, type, lhs[i], rhs[i]);
    }

    return lirgen_from_lanes(ctx, shape, lhs, count);
}

static struct LirGenValues *lirgen_emit_phi(struct LirGenBuilder *ctx, struct PhiInst *inst)
{
    struct LirGenLayout *layout = lirgen_layout_new(ctx, inst->type);
    struct LirGenValues *values = lirgen_values_new(ctx, layout->count);
    for (size_t i = 0; i < layout->count; i++) {
        values->values[i] = lir_emit_phi(&ctx->builder, lirgen_type(ctx->module, layout->fields[i].type));
    }
    return values;
}

static struct LirGenValues *lirgen_emit_popcnt(struct LirGenBuilder *ctx, struct UnaryInst *derived)
{
    struct LirGenValues *src = lirgen_zext_values(ctx, derived->value);

    struct LirGenValues *values = lirgen_values_new(ctx, src->count);
    for (size_t i = 0; i < src->count; i++) {
        values->values[i] = lir_emit_popcnt(&ctx->builder, src->values[i]);
    }

    return values;
}

static struct LirValue *lirgen_emit_powi(struct LirGenBuilder *ctx, struct BinaryInst *inst)
{
    struct LirValue *lhs = lirgen_value(ctx, inst->lhs);
    struct LirValue *rhs = lirgen_value(ctx, inst->rhs);

    const char *symbol;
    switch (lhs->type->kind) {
    case LIR_TYPE_F32:
        symbol = "__powisf2";
        break;
    case LIR_TYPE_F64:
        symbol = "__powidf2";
        break;
    case LIR_TYPE_F128:
        symbol = "__powitf2";
        break;
    default:
        unreachable();
    }

    struct LirValue *result;
    struct LirValue *args[] = {lhs, rhs};
    lirgen_emit_libcall(ctx, symbol, lhs->type, 1, args, 2, &result);

    return result;
}

static struct LirGenValues *lirgen_emit_ptrmask(struct LirGenBuilder *ctx, struct PtrMaskInst *inst)
{
    struct LirGenValues *addr = lirgen_values(ctx, inst->addr);
    struct LirGenValues *mask = lirgen_values(ctx, inst->mask);

    struct LirGenValues *values = lirgen_values_new(ctx, addr->count);
    for (size_t i = 0; i < addr->count; i++) {
        values->values[i] = lir_emit_band(&ctx->builder, addr->values[i], mask->values[i]);
    }

    return values;
}

static struct LirValue *lirgen_emit_reduce_add(struct LirGenBuilder *ctx, struct UnaryInst *inst)
{
    u32 count = mir_type_lanes(inst->value->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->value->type);
    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), shape.lanes, count);

    struct LirValue *result = lanes[0];
    for (u32 i = 1; i < count; i++) {
        result = lir_emit_iadd(&ctx->builder, result, lanes[i]);
    }

    struct MirType *elem = mir_type_lane(inst->value->type);
    struct LirType *type = lirgen_scalar_type(elem);
    return lirgen_integral_cast(ctx, result, type);
}

static struct LirValue *lirgen_emit_reduce_and(struct LirGenBuilder *ctx, struct UnaryInst *inst)
{
    u32 count = mir_type_lanes(inst->value->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->value->type);
    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), shape.lanes, count);

    struct LirValue *result = lanes[0];
    for (u32 i = 1; i < count; i++) {
        result = lir_emit_band(&ctx->builder, result, lanes[i]);
    }

    struct MirType *elem = mir_type_lane(inst->value->type);
    struct LirType *type = lirgen_scalar_type(elem);
    return lirgen_integral_cast(ctx, result, type);
}

static struct LirValue *lirgen_emit_reduce_fadd(struct LirGenBuilder *ctx, struct BinaryInst *inst)
{
    u32 count = mir_type_lanes(inst->rhs->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->rhs->type);
    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->rhs), shape.lanes, count);

    struct LirValue *result = lirgen_value(ctx, inst->lhs);
    for (u32 i = 0; i < count; i++) {
        result = lir_emit_fadd(&ctx->builder, result, lanes[i]);
    }

    return result;
}

static struct LirValue *lirgen_emit_reduce_fmax(struct LirGenBuilder *ctx, struct UnaryInst *inst)
{
    u32 count = mir_type_lanes(inst->value->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->value->type);
    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), shape.lanes, count);

    struct LirValue *result = lanes[0];
    for (u32 i = 1; i < count; i++) {
        result = lirgen_fmaximumnum(ctx, result, lanes[i]);
    }

    return result;
}

static struct LirValue *lirgen_emit_reduce_fmaximum(struct LirGenBuilder *ctx, struct UnaryInst *inst)
{
    u32 count = mir_type_lanes(inst->value->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->value->type);
    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), shape.lanes, count);

    struct LirValue *result = lanes[0];
    for (u32 i = 1; i < count; i++) {
        result = lir_emit_fmax(&ctx->builder, result, lanes[i]);
    }

    return result;
}

static struct LirValue *lirgen_emit_reduce_fmin(struct LirGenBuilder *ctx, struct UnaryInst *inst)
{
    u32 count = mir_type_lanes(inst->value->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->value->type);
    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), shape.lanes, count);

    struct LirValue *result = lanes[0];
    for (u32 i = 1; i < count; i++) {
        result = lirgen_fminimumnum(ctx, result, lanes[i]);
    }

    return result;
}

static struct LirValue *lirgen_emit_reduce_fminimum(struct LirGenBuilder *ctx, struct UnaryInst *inst)
{
    u32 count = mir_type_lanes(inst->value->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->value->type);
    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), shape.lanes, count);

    struct LirValue *result = lanes[0];
    for (u32 i = 1; i < count; i++) {
        result = lir_emit_fmin(&ctx->builder, result, lanes[i]);
    }

    return result;
}

static struct LirValue *lirgen_emit_reduce_mul(struct LirGenBuilder *ctx, struct UnaryInst *inst)
{
    u32 count = mir_type_lanes(inst->value->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->value->type);
    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), shape.lanes, count);

    struct LirValue *result = lanes[0];
    for (u32 i = 1; i < count; i++) {
        result = lir_emit_imul(&ctx->builder, result, lanes[i]);
    }

    struct MirType *elem = mir_type_lane(inst->value->type);
    struct LirType *type = lirgen_scalar_type(elem);
    return lirgen_integral_cast(ctx, result, type);
}

static struct LirValue *lirgen_emit_reduce_or(struct LirGenBuilder *ctx, struct UnaryInst *inst)
{
    u32 count = mir_type_lanes(inst->value->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->value->type);
    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), shape.lanes, count);

    struct LirValue *result = lanes[0];
    for (u32 i = 1; i < count; i++) {
        result = lir_emit_bor(&ctx->builder, result, lanes[i]);
    }

    struct MirType *elem = mir_type_lane(inst->value->type);
    struct LirType *type = lirgen_scalar_type(elem);
    return lirgen_integral_cast(ctx, result, type);
}

static struct LirValue *lirgen_emit_reduce_smax(struct LirGenBuilder *ctx, struct UnaryInst *inst)
{
    u32 count = mir_type_lanes(inst->value->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->value->type);
    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), shape.lanes, count);

    struct LirValue *result = lirgen_sext(ctx, inst->value->type, lanes[0]);
    for (u32 i = 1; i < count; i++) {
        struct LirValue *lane = lirgen_sext(ctx, inst->value->type, lanes[i]);
        result = lir_emit_smax(&ctx->builder, result, lane);
    }

    struct MirType *elem = mir_type_lane(inst->value->type);
    struct LirType *type = lirgen_scalar_type(elem);
    return lirgen_integral_cast(ctx, result, type);
}

static struct LirValue *lirgen_emit_reduce_smin(struct LirGenBuilder *ctx, struct UnaryInst *inst)
{
    u32 count = mir_type_lanes(inst->value->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->value->type);
    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), shape.lanes, count);

    struct LirValue *result = lirgen_sext(ctx, inst->value->type, lanes[0]);
    for (u32 i = 1; i < count; i++) {
        struct LirValue *lane = lirgen_sext(ctx, inst->value->type, lanes[i]);
        result = lir_emit_smin(&ctx->builder, result, lane);
    }

    struct MirType *elem = mir_type_lane(inst->value->type);
    struct LirType *type = lirgen_scalar_type(elem);
    return lirgen_integral_cast(ctx, result, type);
}

static struct LirValue *lirgen_emit_reduce_umax(struct LirGenBuilder *ctx, struct UnaryInst *inst)
{
    u32 count = mir_type_lanes(inst->value->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->value->type);
    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), shape.lanes, count);

    struct LirValue *result = lirgen_zext(ctx, inst->value->type, lanes[0]);
    for (u32 i = 1; i < count; i++) {
        struct LirValue *lane = lirgen_zext(ctx, inst->value->type, lanes[i]);
        result = lir_emit_umax(&ctx->builder, result, lane);
    }

    struct MirType *elem = mir_type_lane(inst->value->type);
    struct LirType *type = lirgen_scalar_type(elem);
    return lirgen_integral_cast(ctx, result, type);
}

static struct LirValue *lirgen_emit_reduce_umin(struct LirGenBuilder *ctx, struct UnaryInst *inst)
{
    u32 count = mir_type_lanes(inst->value->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->value->type);
    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), shape.lanes, count);

    struct LirValue *result = lirgen_zext(ctx, inst->value->type, lanes[0]);
    for (u32 i = 1; i < count; i++) {
        struct LirValue *lane = lirgen_zext(ctx, inst->value->type, lanes[i]);
        result = lir_emit_umin(&ctx->builder, result, lane);
    }

    struct MirType *elem = mir_type_lane(inst->value->type);
    struct LirType *type = lirgen_scalar_type(elem);
    return lirgen_integral_cast(ctx, result, type);
}

static struct LirValue *lirgen_emit_reduce_xor(struct LirGenBuilder *ctx, struct UnaryInst *inst)
{
    u32 count = mir_type_lanes(inst->value->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->value->type);
    struct LirValue **lanes = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), shape.lanes, count);

    struct LirValue *result = lanes[0];
    for (u32 i = 1; i < count; i++) {
        result = lir_emit_bxor(&ctx->builder, result, lanes[i]);
    }

    struct MirType *elem = mir_type_lane(inst->value->type);
    struct LirType *type = lirgen_scalar_type(elem);
    return lirgen_integral_cast(ctx, result, type);
}

static void lirgen_emit_return(struct LirGenBuilder *ctx, struct ReturnInst *inst)
{
    struct LirBuilder *builder = &ctx->builder;
    if (!inst->value) {
        lir_emit_return(builder, nullptr);
        return;
    }

    struct LirGenValues *values = lirgen_values(ctx, inst->value);
    struct LirGenLayout *layout = lirgen_layout_new(ctx, inst->value->type);

    size_t index = 0;
    struct LirValue **results = arena_bump(&ctx->arena, values->count * sizeof(struct LirValue *));

    struct LirSignatureReturn *it;
    list_for_each_entry (it, &builder->function->signature->returns, node) {
        struct MirType *type = layout->fields[index].type;
        if (it->kind == LIR_ABI_SEXT) {
            results[index] = lirgen_sext(ctx, type, values->values[index]);
        } else if (it->kind == LIR_ABI_UEXT) {
            results[index] = lirgen_zext(ctx, type, values->values[index]);
        } else {
            results[index] = lir_emit_bitcast(&ctx->builder, values->values[index], lirgen_abi_type(ctx->module, type));
        }
        index++;
    }

    lir_emit_return(builder, results);
}

static struct LirValue *lirgen_sadd_sat(struct LirGenBuilder *ctx, struct MirType *type, struct LirValue *lhs,
                                        struct LirValue *rhs)
{
    struct LirValue *overflow;
    struct LirValue *sum = lirgen_sadd_overflow(ctx, type, lhs, rhs, &overflow);

    u64 bits = mir_type_bitsof(type);
    struct LirValue *value = lirgen_sext(ctx, type, lhs);
    struct LirValue *maximum = lir_emit_iconst(&ctx->builder, value->type, mpi_smax_new(bits));
    struct LirValue *minimum = lir_emit_iconst(&ctx->builder, value->type, mpi_smin_new(bits));

    struct LirValue *negative = lir_emit_icmp_slt(&ctx->builder, value, lirgen_zero(ctx, value->type));
    struct LirValue *bound = lir_emit_select(&ctx->builder, negative, minimum, maximum);
    return lir_emit_select(&ctx->builder, overflow, bound, sum);
}

static struct LirGenValues *lirgen_emit_sadd_sat(struct LirGenBuilder *ctx, struct BinaryInst *inst)
{
    u32 count = mir_type_lanes(inst->lhs->type);
    struct MirType *type = mir_type_lane(inst->lhs->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->lhs->type);

    struct LirValue **lhs = lirgen_lanes(ctx, lirgen_values(ctx, inst->lhs), shape.lanes, count);
    struct LirValue **rhs = lirgen_lanes(ctx, lirgen_values(ctx, inst->rhs), shape.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lhs[i] = lirgen_sadd_sat(ctx, type, lhs[i], rhs[i]);
    }

    return lirgen_from_lanes(ctx, shape, lhs, count);
}

static struct LirGenValues *lirgen_emit_sdiv(struct LirGenBuilder *ctx, struct BinaryInst *inst)
{
    u32 count = mir_type_lanes(inst->lhs->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->lhs->type);

    struct LirValue **lhs = lirgen_lanes(ctx, lirgen_sext_values(ctx, inst->lhs), shape.lanes, count);
    struct LirValue **rhs = lirgen_lanes(ctx, lirgen_sext_values(ctx, inst->rhs), shape.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lhs[i] = lir_emit_sdiv(&ctx->builder, lhs[i], rhs[i]);
    }

    return lirgen_from_lanes(ctx, shape, lhs, count);
}

static struct LirGenValues *lirgen_emit_select(struct LirGenBuilder *ctx, struct SelectInst *inst)
{
    struct LirGenValues *cond = lirgen_values(ctx, inst->cond);
    struct LirGenValues *then_value = lirgen_values(ctx, inst->then_value);
    struct LirGenValues *else_value = lirgen_values(ctx, inst->else_value);

    struct LirGenValues *values = lirgen_values_new(ctx, then_value->count);
    if (!mir_type_is_vector(inst->cond->type)) {
        struct LirValue *flag = lirgen_zext(ctx, inst->cond->type, cond->values[0]);
        for (size_t i = 0; i < values->count; i++) {
            values->values[i] = lir_emit_select(&ctx->builder, flag, then_value->values[i], else_value->values[i]);
        }

        return values;
    }

    // note: the mask takes the shape of the selected values, with integer lanes as wide as theirs.
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->then_value->type);
    shape.elem = lirgen_integer_type(lir_type_sizeof(shape.elem) * 8);

    u32 count = mir_type_lanes(inst->cond->type);
    cond = lirgen_sext_values(ctx, inst->cond);
    cond = lirgen_sext_resize(ctx, cond, lirgen_shape(ctx->module, inst->cond->type), shape, count);

    for (size_t i = 0; i < values->count; i++) {
        values->values[i] = lirgen_mask_select(ctx, cond->values[i], then_value->values[i], else_value->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_shuffle_vector(struct LirGenBuilder *ctx, struct ShuffleVectorInst *inst)
{
    auto vector = container_of(inst->lhs->type, struct MirVectorType, type);

    struct LirGenShape src = lirgen_shape(ctx->module, inst->lhs->type);
    struct LirGenShape dst = lirgen_vector_shape(ctx->module, vector->elem, inst->count);

    struct LirGenValues *lhs = lirgen_values(ctx, inst->lhs);
    struct LirGenValues *rhs = lirgen_values(ctx, inst->rhs);

    struct LirValue **lanes = arena_bump(&ctx->arena, inst->count * sizeof(struct LirValue *));
    for (u32 i = 0; i < inst->count; i++) {
        u32 index = max(inst->mask[i], 0);
        struct LirGenValues *values = index < vector->count ? lhs : rhs;

        struct LirValue *lane = lirgen_extract(ctx, values, src.lanes, index % vector->count);
        lanes[i] = lirgen_integral_cast(ctx, lane, dst.elem);
    }

    return lirgen_from_lanes(ctx, dst, lanes, inst->count);
}

static struct LirGenValues *lirgen_emit_sincos_libcall(struct LirGenBuilder *ctx, const char *name,
                                                       struct UnaryInst *inst)
{
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->value->type);
    struct LirType *type = lirgen_math_type(shape.elem);

    u64 size = lir_type_sizeof(type);
    u64 alignment = lir_type_alignof(type);

    struct LirValue *sin = lir_emit_alloca(&ctx->builder, size, alignment);
    struct LirValue *cos = lir_emit_alloca(&ctx->builder, size, alignment);

    u32 count = mir_type_lanes(inst->value->type);
    struct LirValue **sines = lirgen_lanes(ctx, lirgen_values(ctx, inst->value), shape.lanes, count);

    struct LirValue **cosines = arena_bump(&ctx->arena, count * sizeof(struct LirValue *));
    for (u32 i = 0; i < count; i++) {
        struct LirValue *args[] = {sines[i], sin, cos};
        lirgen_emit_math_call(ctx, name, nullptr, args, 3);

        struct LirValue *value = lir_emit_load(&ctx->builder, type, sin, alignment);
        sines[i] = lirgen_math_result(ctx, value, shape.elem);

        value = lir_emit_load(&ctx->builder, type, cos, alignment);
        cosines[i] = lirgen_math_result(ctx, value, shape.elem);
    }

    struct LirGenValues *first = lirgen_from_lanes(ctx, shape, sines, count);
    struct LirGenValues *second = lirgen_from_lanes(ctx, shape, cosines, count);
    lirgen_result_put(ctx, &inst->inst, 1, second);

    return first;
}

static struct LirGenValues *lirgen_emit_smax(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_sext_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_sext_values(ctx, derived->rhs);

    struct LirGenValues *values = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        values->values[i] = lir_emit_smax(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_smin(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_sext_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_sext_values(ctx, derived->rhs);

    struct LirGenValues *values = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        values->values[i] = lir_emit_smin(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return values;
}

static struct LirValue *lirgen_emit_smul_overflow(struct LirGenBuilder *ctx, struct BinaryInst *inst,
                                                  struct LirValue **overflow)
{
    struct LirValue *a = lirgen_sext(ctx, inst->lhs->type, lirgen_value(ctx, inst->lhs));
    struct LirValue *b = lirgen_sext(ctx, inst->rhs->type, lirgen_value(ctx, inst->rhs));

    struct LirValue *value;
    if (a->type != lir_type_i128()) {
        value = lir_emit_smul_overflow(&ctx->builder, a, b, overflow);
    } else {
        struct LirValue *high = lir_emit_smulhi(&ctx->builder, a, b);
        value = lir_emit_imul(&ctx->builder, a, b);

        struct LirValue *sign = lir_emit_sshr_imm(&ctx->builder, value, u64_to_mpi(127));
        *overflow = lir_emit_icmp_ne(&ctx->builder, high, sign);
    }

    auto type = container_of(inst->lhs->type, struct MirIntegerType, type);
    if (type->size != lir_type_sizeof(a->type) * 8) {
        struct LirValue *extended = lirgen_sext(ctx, inst->lhs->type, value);
        struct LirValue *wrapped = lir_emit_icmp_ne(&ctx->builder, value, extended);
        *overflow = lir_emit_bor(&ctx->builder, *overflow, wrapped);
    }

    return value;
}

static struct LirGenValues *lirgen_emit_sqrt(struct LirGenBuilder *ctx, struct UnaryInst *derived)
{
    struct LirGenValues *src = lirgen_values(ctx, derived->value);

    struct LirGenValues *values = lirgen_values_new(ctx, src->count);
    for (size_t i = 0; i < src->count; i++) {
        values->values[i] = lir_emit_sqrt(&ctx->builder, src->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_srem(struct LirGenBuilder *ctx, struct BinaryInst *inst)
{
    u32 count = mir_type_lanes(inst->lhs->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->lhs->type);

    struct LirValue **lhs = lirgen_lanes(ctx, lirgen_sext_values(ctx, inst->lhs), shape.lanes, count);
    struct LirValue **rhs = lirgen_lanes(ctx, lirgen_sext_values(ctx, inst->rhs), shape.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lhs[i] = lir_emit_srem(&ctx->builder, lhs[i], rhs[i]);
    }

    return lirgen_from_lanes(ctx, shape, lhs, count);
}

static struct LirValue *lirgen_sshr(struct LirGenBuilder *ctx, struct LirValue *value, struct LirValue *amount)
{
    struct LirValue *scalar = lirgen_shift_amount(ctx, amount);
    if (scalar)
        return lir_emit_sshr(&ctx->builder, value, scalar);

    auto type = container_of(value->type, struct LirVectorType, type);

    struct LirValue *result = value;
    for (u32 i = 0; i < type->count; i++) {
        struct LirValue *lane = lir_emit_extractlane(&ctx->builder, value, i);
        struct LirValue *shift = lir_emit_extractlane(&ctx->builder, amount, i);
        lane = lir_emit_sshr(&ctx->builder, lane, shift);
        result = lir_emit_insertlane(&ctx->builder, result, lane, i);
    }

    return result;
}

static struct LirGenValues *lirgen_emit_sshr(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_sext_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_zext_values(ctx, derived->rhs);

    struct LirGenValues *values = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        values->values[i] = lirgen_sshr(ctx, lhs->values[i], rhs->values[i]);
    }

    return values;
}

static struct LirValue *lirgen_ssub_sat(struct LirGenBuilder *ctx, struct MirType *type, struct LirValue *lhs,
                                        struct LirValue *rhs)
{
    struct LirValue *overflow;
    struct LirValue *sub = lirgen_ssub_overflow(ctx, type, lhs, rhs, &overflow);

    u64 bits = mir_type_bitsof(type);
    struct LirValue *value = lirgen_sext(ctx, type, lhs);
    struct LirValue *maximum = lir_emit_iconst(&ctx->builder, value->type, mpi_smax_new(bits));
    struct LirValue *minimum = lir_emit_iconst(&ctx->builder, value->type, mpi_smin_new(bits));

    struct LirValue *negative = lir_emit_icmp_slt(&ctx->builder, value, lirgen_zero(ctx, value->type));
    struct LirValue *bound = lir_emit_select(&ctx->builder, negative, minimum, maximum);
    return lir_emit_select(&ctx->builder, overflow, bound, sub);
}

static struct LirGenValues *lirgen_emit_ssub_sat(struct LirGenBuilder *ctx, struct BinaryInst *inst)
{
    u32 count = mir_type_lanes(inst->lhs->type);
    struct MirType *type = mir_type_lane(inst->lhs->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->lhs->type);

    struct LirValue **lhs = lirgen_lanes(ctx, lirgen_values(ctx, inst->lhs), shape.lanes, count);
    struct LirValue **rhs = lirgen_lanes(ctx, lirgen_values(ctx, inst->rhs), shape.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lhs[i] = lirgen_ssub_sat(ctx, type, lhs[i], rhs[i]);
    }

    return lirgen_from_lanes(ctx, shape, lhs, count);
}

static void lirgen_emit_store(struct LirGenBuilder *ctx, struct StoreInst *inst)
{
    struct LirValue *addr = lirgen_value(ctx, inst->dst);
    if (inst->ordering == MIR_ATOMIC_NONE) {
        lirgen_store_values(ctx, inst->src->type, addr, lirgen_values(ctx, inst->src), inst->alignment);
        return;
    }

    struct LirValue *value = lirgen_value(ctx, inst->src);
    struct LirType *integer = lirgen_integer_type(lir_type_sizeof(value->type) * 8);
    struct LirValue *bits = lir_emit_bitcast(&ctx->builder, value, integer);
    lir_emit_atomic_store(&ctx->builder, addr, bits, inst->alignment);
}

static void lirgen_switch_ranges(struct LirGenBuilder *ctx, struct LirValue *cond, struct LirBlock *default_block,
                                 struct LirGenCaseRange ranges[], size_t count)
{
    if (count > 3) {
        size_t half = count / 2;
        struct LirValue *above = lir_emit_icmp_uge_imm(&ctx->builder, cond, ranges[half].first);
        struct LirBlock *left = lir_block_new(&ctx->builder);
        struct LirBlock *right = lir_block_new(&ctx->builder);
        lir_emit_brif(&ctx->builder, above, right, left);

        lir_builder_insert(&ctx->builder, right);
        lirgen_switch_ranges(ctx, cond, default_block, &ranges[half], count - half);

        lir_builder_insert(&ctx->builder, left);
        lirgen_switch_ranges(ctx, cond, default_block, ranges, half);
        return;
    }

    u64 size = lir_type_sizeof(cond->type) * 8;
    for (ssize_t i = count - 1; i >= 0; i--) {
        struct LirGenCaseRange *range = &ranges[i];
        struct LirBlock *next = i > 0 ? lir_block_new(&ctx->builder) : default_block;

        if (range->count == 1) {
            if (mpi_usign(range->first)) {
                struct LirValue *equal = lir_emit_icmp_eq_imm(&ctx->builder, cond, range->first);
                lir_emit_brif(&ctx->builder, equal, range->blocks[0], next);
            } else {
                lir_emit_brif(&ctx->builder, cond, next, range->blocks[0]);
            }
        } else {
            if (mpi_usign(range->first)) {
                struct LirValue *above = lir_emit_icmp_uge_imm(&ctx->builder, cond, range->first);
                struct LirBlock *table = lir_block_new(&ctx->builder);
                lir_emit_brif(&ctx->builder, above, table, next);
                lir_builder_insert(&ctx->builder, table);
            }

            struct LirValue *index = lir_emit_isub_imm(&ctx->builder, cond, range->first);
            if (size > 32) {
                struct mpi max = mpi_uextend(mpi_umax_new(32), size);
                struct LirValue *overflow = lir_emit_icmp_ugt_imm(&ctx->builder, index, max);
                struct LirBlock *table = lir_block_new(&ctx->builder);
                lir_emit_brif(&ctx->builder, overflow, default_block, table);
                lir_builder_insert(&ctx->builder, table);
            }

            struct LirValue *narrow = lirgen_integral_cast(ctx, index, lir_type_i32());
            lir_emit_br_table(&ctx->builder, narrow, default_block, range->blocks, range->count);
        }

        if (i > 0) {
            lir_builder_insert(&ctx->builder, next);
        }
    }
}

static void lirgen_emit_switch(struct LirGenBuilder *ctx, struct SwitchInst *inst)
{
    struct LirBlock *default_block = lirgen_block(ctx, inst->else_block);
    if (list_empty(&inst->cases)) {
        lir_emit_jump(&ctx->builder, default_block);
        return;
    }

    struct LirValue *cond = lirgen_zext(ctx, inst->cond->type, lirgen_value(ctx, inst->cond));
    u64 size = lir_type_sizeof(cond->type) * 8;

    size_t index = 0;
    size_t count = list_count_nodes(&inst->cases);
    struct SwitchCase **cases = arena_bump(&ctx->arena, count * sizeof(struct SwitchCase *));

    struct SwitchCase *it;
    list_for_each_entry (it, &inst->cases, node) {
        cases[index++] = it;
    }

    qsort(cases, count, sizeof(struct SwitchCase *), lirgen_case_compare);

    size_t num_ranges = 0;
    struct LirBlock **blocks = arena_bump(&ctx->arena, count * sizeof(struct LirBlock *));
    struct LirGenCaseRange *ranges = arena_bump(&ctx->arena, count * sizeof(struct LirGenCaseRange));

    for (size_t i = 0; i < count; i++) {
        struct mpi value = mpi_uextend(cases[i]->value, size);
        blocks[i] = lirgen_block(ctx, cases[i]->block);

        if (num_ranges > 0) {
            struct LirGenCaseRange *last = &ranges[num_ranges - 1];
            struct mpi next = mpi_iadd_imm_u(last->first, last->count);
            if (mpi_eq(next, value)) {
                last->count++;
                continue;
            }
        }

        ranges[num_ranges++] = (struct LirGenCaseRange){
            .first = value,
            .count = 1,
            .blocks = &blocks[i],
        };
    }

    lirgen_switch_ranges(ctx, cond, default_block, ranges, num_ranges);
}

static struct LirGenValues *lirgen_emit_trunc(struct LirGenBuilder *ctx, struct UnaryInst *derived)
{
    struct LirGenValues *src = lirgen_values(ctx, derived->value);

    struct LirGenValues *values = lirgen_values_new(ctx, src->count);
    for (size_t i = 0; i < src->count; i++) {
        values->values[i] = lir_emit_trunc(&ctx->builder, src->values[i]);
    }

    return values;
}

static struct LirValue *lirgen_uadd_sat(struct LirGenBuilder *ctx, struct MirType *type, struct LirValue *lhs,
                                        struct LirValue *rhs)
{
    struct LirValue *overflow;
    struct LirValue *sum = lirgen_uadd_overflow(ctx, type, lhs, rhs, &overflow);

    struct LirValue *maximum = lir_emit_iconst(&ctx->builder, sum->type, mpi_umax_new(mir_type_bitsof(type)));
    return lir_emit_select(&ctx->builder, overflow, maximum, sum);
}

static struct LirGenValues *lirgen_emit_uadd_sat(struct LirGenBuilder *ctx, struct BinaryInst *inst)
{
    u32 count = mir_type_lanes(inst->lhs->type);
    struct MirType *type = mir_type_lane(inst->lhs->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->lhs->type);

    struct LirValue **lhs = lirgen_lanes(ctx, lirgen_values(ctx, inst->lhs), shape.lanes, count);
    struct LirValue **rhs = lirgen_lanes(ctx, lirgen_values(ctx, inst->rhs), shape.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lhs[i] = lirgen_uadd_sat(ctx, type, lhs[i], rhs[i]);
    }

    return lirgen_from_lanes(ctx, shape, lhs, count);
}

static struct LirGenValues *lirgen_emit_udiv(struct LirGenBuilder *ctx, struct BinaryInst *inst)
{
    u32 count = mir_type_lanes(inst->lhs->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->lhs->type);

    struct LirValue **lhs = lirgen_lanes(ctx, lirgen_zext_values(ctx, inst->lhs), shape.lanes, count);
    struct LirValue **rhs = lirgen_lanes(ctx, lirgen_zext_values(ctx, inst->rhs), shape.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lhs[i] = lir_emit_udiv(&ctx->builder, lhs[i], rhs[i]);
    }

    return lirgen_from_lanes(ctx, shape, lhs, count);
}

static struct LirGenValues *lirgen_emit_umax(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_zext_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_zext_values(ctx, derived->rhs);

    struct LirGenValues *values = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        values->values[i] = lir_emit_umax(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return values;
}

static struct LirGenValues *lirgen_emit_umin(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_zext_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_zext_values(ctx, derived->rhs);

    struct LirGenValues *values = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        values->values[i] = lir_emit_umin(&ctx->builder, lhs->values[i], rhs->values[i]);
    }

    return values;
}

static struct LirValue *lirgen_emit_umul_overflow(struct LirGenBuilder *ctx, struct BinaryInst *inst,
                                                  struct LirValue **overflow)
{
    struct LirValue *a = lirgen_zext(ctx, inst->lhs->type, lirgen_value(ctx, inst->lhs));
    struct LirValue *b = lirgen_zext(ctx, inst->rhs->type, lirgen_value(ctx, inst->rhs));

    struct LirValue *value;
    if (a->type != lir_type_i128()) {
        value = lir_emit_umul_overflow(&ctx->builder, a, b, overflow);
    } else {
        struct LirValue *high = lir_emit_umulhi(&ctx->builder, a, b);
        value = lir_emit_imul(&ctx->builder, a, b);
        *overflow = lir_emit_icmp_ne(&ctx->builder, high, lirgen_zero(ctx, a->type));
    }

    auto type = container_of(inst->lhs->type, struct MirIntegerType, type);
    if (type->size != lir_type_sizeof(a->type) * 8) {
        struct LirValue *mulhi = lir_emit_ushr_imm(&ctx->builder, value, u64_to_mpi(type->size));
        struct LirValue *wrapped = lir_emit_icmp_ne(&ctx->builder, mulhi, lirgen_zero(ctx, a->type));
        *overflow = lir_emit_bor(&ctx->builder, *overflow, wrapped);
    }

    return value;
}

static struct LirGenValues *lirgen_emit_urem(struct LirGenBuilder *ctx, struct BinaryInst *inst)
{
    u32 count = mir_type_lanes(inst->lhs->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->lhs->type);

    struct LirValue **lhs = lirgen_lanes(ctx, lirgen_zext_values(ctx, inst->lhs), shape.lanes, count);
    struct LirValue **rhs = lirgen_lanes(ctx, lirgen_zext_values(ctx, inst->rhs), shape.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lhs[i] = lir_emit_urem(&ctx->builder, lhs[i], rhs[i]);
    }

    return lirgen_from_lanes(ctx, shape, lhs, count);
}

static struct LirValue *lirgen_ushr(struct LirGenBuilder *ctx, struct LirValue *value, struct LirValue *amount)
{
    struct LirValue *scalar = lirgen_shift_amount(ctx, amount);
    if (scalar)
        return lir_emit_ushr(&ctx->builder, value, scalar);

    auto type = container_of(value->type, struct LirVectorType, type);

    struct LirValue *result = value;
    for (u32 i = 0; i < type->count; i++) {
        struct LirValue *lane = lir_emit_extractlane(&ctx->builder, value, i);
        struct LirValue *shift = lir_emit_extractlane(&ctx->builder, amount, i);
        lane = lir_emit_ushr(&ctx->builder, lane, shift);
        result = lir_emit_insertlane(&ctx->builder, result, lane, i);
    }

    return result;
}

static struct LirGenValues *lirgen_emit_ushr(struct LirGenBuilder *ctx, struct BinaryInst *derived)
{
    struct LirGenValues *lhs = lirgen_zext_values(ctx, derived->lhs);
    struct LirGenValues *rhs = lirgen_zext_values(ctx, derived->rhs);

    struct LirGenValues *values = lirgen_values_new(ctx, lhs->count);
    for (size_t i = 0; i < lhs->count; i++) {
        values->values[i] = lirgen_ushr(ctx, lhs->values[i], rhs->values[i]);
    }

    return values;
}

static struct LirValue *lirgen_usub_sat(struct LirGenBuilder *ctx, struct MirType *type, struct LirValue *lhs,
                                        struct LirValue *rhs)
{
    struct LirValue *overflow;
    struct LirValue *sub = lirgen_usub_overflow(ctx, type, lhs, rhs, &overflow);
    return lir_emit_select(&ctx->builder, overflow, lirgen_zero(ctx, sub->type), sub);
}

static struct LirGenValues *lirgen_emit_usub_sat(struct LirGenBuilder *ctx, struct BinaryInst *inst)
{
    u32 count = mir_type_lanes(inst->lhs->type);
    struct MirType *type = mir_type_lane(inst->lhs->type);
    struct LirGenShape shape = lirgen_shape(ctx->module, inst->lhs->type);

    struct LirValue **lhs = lirgen_lanes(ctx, lirgen_values(ctx, inst->lhs), shape.lanes, count);
    struct LirValue **rhs = lirgen_lanes(ctx, lirgen_values(ctx, inst->rhs), shape.lanes, count);
    for (u32 i = 0; i < count; i++) {
        lhs[i] = lirgen_usub_sat(ctx, type, lhs[i], rhs[i]);
    }

    return lirgen_from_lanes(ctx, shape, lhs, count);
}

static struct LirGenValues *lirgen_inst(struct LirGenBuilder *ctx, struct MirInst *inst)
{
    switch (inst->kind) {
    case MIR_INST_ACOS: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_math_unary(ctx, "acos", derived);
    }

    case MIR_INST_ALLOCA_DYNAMIC: {
        auto derived = container_of(inst, struct AllocaDynamicInst, inst);
        u64 scale = mir_type_sizeof(derived->type);
        struct LirValue *size = lirgen_value(ctx, derived->count);
        size = lir_emit_imul_imm(&ctx->builder, size, u64_to_mpi(scale));
        struct LirValue *result = lir_emit_alloca_dynamic(&ctx->builder, size, derived->alignment);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_ALLOCA: {
        auto derived = container_of(inst, struct AllocaInst, inst);
        struct LirValue *result = lir_emit_alloca(&ctx->builder, mir_type_sizeof(derived->type), derived->alignment);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_ASIN: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_math_unary(ctx, "asin", derived);
    }

    case MIR_INST_ASSUME_ALIGNED:
    case MIR_INST_ASSUME_SEPARATE_STORAGE:
    case MIR_INST_ASSUME:
    case MIR_INST_VA_END:
        return nullptr;

    case MIR_INST_ATAN: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_math_unary(ctx, "atan", derived);
    }

    case MIR_INST_ATAN2: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_math_binary(ctx, "atan2", derived);
    }

    case MIR_INST_ATOMIC_ADD: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *value = lirgen_value(ctx, derived->value);
        struct LirValue *result = lir_emit_atomic_rmw_add(&ctx->builder, addr, value, derived->alignment);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_ATOMIC_AND: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *value = lirgen_value(ctx, derived->value);
        struct LirValue *result = lir_emit_atomic_rmw_and(&ctx->builder, addr, value, derived->alignment);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_ATOMIC_FADD: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *value = lirgen_value(ctx, derived->value);

        struct LirValue *loaded = lirgen_atomic_loop_begin(ctx, derived, addr, value->type);
        struct LirValue *result = lir_emit_fadd(&ctx->builder, loaded, value);
        result = lirgen_atomic_loop_end(ctx, derived, addr, loaded, result);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_ATOMIC_FMAX: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *value = lirgen_value(ctx, derived->value);

        struct LirValue *loaded = lirgen_atomic_loop_begin(ctx, derived, addr, value->type);
        struct LirValue *result = lirgen_fmaximumnum(ctx, loaded, value);
        result = lirgen_atomic_loop_end(ctx, derived, addr, loaded, result);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_ATOMIC_FMAXIMUM: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *value = lirgen_value(ctx, derived->value);

        struct LirValue *loaded = lirgen_atomic_loop_begin(ctx, derived, addr, value->type);
        struct LirValue *result = lir_emit_fmax(&ctx->builder, loaded, value);
        result = lirgen_atomic_loop_end(ctx, derived, addr, loaded, result);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_ATOMIC_FMAXIMUMNUM: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *value = lirgen_value(ctx, derived->value);

        struct LirValue *loaded = lirgen_atomic_loop_begin(ctx, derived, addr, value->type);
        struct LirValue *result = lirgen_fmaximumnum(ctx, loaded, value);
        result = lirgen_atomic_loop_end(ctx, derived, addr, loaded, result);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_ATOMIC_FMIN: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *value = lirgen_value(ctx, derived->value);

        struct LirValue *loaded = lirgen_atomic_loop_begin(ctx, derived, addr, value->type);
        struct LirValue *result = lirgen_fminimumnum(ctx, loaded, value);
        result = lirgen_atomic_loop_end(ctx, derived, addr, loaded, result);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_ATOMIC_FMINIMUM: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *value = lirgen_value(ctx, derived->value);

        struct LirValue *loaded = lirgen_atomic_loop_begin(ctx, derived, addr, value->type);
        struct LirValue *result = lir_emit_fmin(&ctx->builder, loaded, value);
        result = lirgen_atomic_loop_end(ctx, derived, addr, loaded, result);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_ATOMIC_FMINIMUMNUM: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *value = lirgen_value(ctx, derived->value);

        struct LirValue *loaded = lirgen_atomic_loop_begin(ctx, derived, addr, value->type);
        struct LirValue *result = lirgen_fminimumnum(ctx, loaded, value);
        result = lirgen_atomic_loop_end(ctx, derived, addr, loaded, result);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_ATOMIC_FSUB: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *value = lirgen_value(ctx, derived->value);

        struct LirValue *loaded = lirgen_atomic_loop_begin(ctx, derived, addr, value->type);
        struct LirValue *result = lir_emit_fsub(&ctx->builder, loaded, value);
        result = lirgen_atomic_loop_end(ctx, derived, addr, loaded, result);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_ATOMIC_NAND: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *value = lirgen_value(ctx, derived->value);
        struct LirValue *result = lir_emit_atomic_rmw_nand(&ctx->builder, addr, value, derived->alignment);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_ATOMIC_OR: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *value = lirgen_value(ctx, derived->value);
        struct LirValue *result = lir_emit_atomic_rmw_or(&ctx->builder, addr, value, derived->alignment);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_ATOMIC_SMAX: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *value = lirgen_value(ctx, derived->value);
        struct LirValue *result = lir_emit_atomic_rmw_smax(&ctx->builder, addr, value, derived->alignment);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_ATOMIC_SMIN: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *value = lirgen_value(ctx, derived->value);
        struct LirValue *result = lir_emit_atomic_rmw_smin(&ctx->builder, addr, value, derived->alignment);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_ATOMIC_SUB: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *value = lirgen_value(ctx, derived->value);
        struct LirValue *result = lir_emit_atomic_rmw_sub(&ctx->builder, addr, value, derived->alignment);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_ATOMIC_UDEC_WRAP: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *value = lirgen_value(ctx, derived->value);
        struct LirValue *zero = lirgen_zero(ctx, value->type);

        struct LirValue *loaded = lirgen_atomic_loop_begin(ctx, derived, addr, value->type);
        struct LirValue *dec = lir_emit_isub_imm(&ctx->builder, loaded, u64_to_mpi(1));
        struct LirValue *empty = lir_emit_icmp_eq(&ctx->builder, loaded, zero);
        struct LirValue *above = lir_emit_icmp_ugt(&ctx->builder, loaded, value);
        struct LirValue *wrap = lir_emit_bor(&ctx->builder, empty, above);
        struct LirValue *result = lir_emit_select(&ctx->builder, wrap, value, dec);
        result = lirgen_atomic_loop_end(ctx, derived, addr, loaded, result);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_ATOMIC_UINC_WRAP: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *value = lirgen_value(ctx, derived->value);
        struct LirValue *zero = lirgen_zero(ctx, value->type);

        struct LirValue *loaded = lirgen_atomic_loop_begin(ctx, derived, addr, value->type);
        struct LirValue *inc = lir_emit_iadd_imm(&ctx->builder, loaded, u64_to_mpi(1));
        struct LirValue *wrap = lir_emit_icmp_uge(&ctx->builder, loaded, value);
        struct LirValue *result = lir_emit_select(&ctx->builder, wrap, zero, inc);
        result = lirgen_atomic_loop_end(ctx, derived, addr, loaded, result);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_ATOMIC_UMAX: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *value = lirgen_value(ctx, derived->value);
        struct LirValue *result = lir_emit_atomic_rmw_umax(&ctx->builder, addr, value, derived->alignment);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_ATOMIC_UMIN: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *value = lirgen_value(ctx, derived->value);
        struct LirValue *result = lir_emit_atomic_rmw_umin(&ctx->builder, addr, value, derived->alignment);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_ATOMIC_XCHG: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *value = lirgen_value(ctx, derived->value);

        struct LirType *integer = lirgen_integer_type(lir_type_sizeof(value->type) * 8);
        struct LirValue *bits = lir_emit_bitcast(&ctx->builder, value, integer);

        struct LirValue *old = lir_emit_atomic_rmw_xchg(&ctx->builder, addr, bits, derived->alignment);
        struct LirValue *result = lir_emit_bitcast(&ctx->builder, old, value->type);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_ATOMIC_XOR: {
        auto derived = container_of(inst, struct AtomicRMWInst, inst);
        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *value = lirgen_value(ctx, derived->value);
        struct LirValue *result = lir_emit_atomic_rmw_xor(&ctx->builder, addr, value, derived->alignment);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_BAND: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_band(ctx, derived);
    }

    case MIR_INST_BITCAST: {
        auto derived = container_of(inst, struct CastInst, inst);
        return lirgen_emit_bitcast(ctx, derived);
    }

    case MIR_INST_BITREV: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_bitrev(ctx, derived);
    }

    case MIR_INST_BNOT: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_bnot(ctx, derived);
    }

    case MIR_INST_BOR: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_bor(ctx, derived);
    }

    case MIR_INST_BR: {
        auto derived = container_of(inst, struct BrInst, inst);
        lir_emit_jump(&ctx->builder, lirgen_block(ctx, derived->block));
        return nullptr;
    }

    case MIR_INST_BRIF: {
        auto derived = container_of(inst, struct BrIfInst, inst);
        struct LirValue *cond = lirgen_zext(ctx, derived->cond->type, lirgen_value(ctx, derived->cond));
        struct LirBlock *then_block = lirgen_block(ctx, derived->then_block);
        struct LirBlock *else_block = lirgen_block(ctx, derived->else_block);
        lir_emit_brif(&ctx->builder, cond, then_block, else_block);
        return nullptr;
    }

    case MIR_INST_BSWAP: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_bswap(ctx, derived);
    }

    case MIR_INST_BXOR: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_bxor(ctx, derived);
    }

    case MIR_INST_CALL: {
        auto derived = container_of(inst, struct CallInst, inst);
        return lirgen_emit_call(ctx, derived);
    }

    case MIR_INST_CANONICALIZE: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_canonicalize(ctx, derived);
    }

    case MIR_INST_CEIL: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_ceil(ctx, derived);
    }

    case MIR_INST_CLMUL: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_clmul(ctx, derived);
    }

    case MIR_INST_CLZ: {
        auto derived = container_of(inst, struct CountZeroInst, inst);
        return lirgen_emit_clz(ctx, derived);
    }

    case MIR_INST_CMPXCHG_WEAK:
    case MIR_INST_CMPXCHG: {
        auto derived = container_of(inst, struct CmpXchgInst, inst);
        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *expected = lirgen_value(ctx, derived->expected);
        struct LirValue *desired = lirgen_value(ctx, derived->desired);

        struct LirValue *old = lir_emit_atomic_cas(&ctx->builder, addr, expected, desired, derived->alignment);
        struct LirValue *success = lir_emit_icmp_eq(&ctx->builder, old, expected);

        lirgen_result_put(ctx, inst, 1, lirgen_single(ctx, success));
        return lirgen_single(ctx, old);
    }

    case MIR_INST_COS: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_math_unary(ctx, "cos", derived);
    }

    case MIR_INST_COSH: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_math_unary(ctx, "cosh", derived);
    }

    case MIR_INST_CTZ: {
        auto derived = container_of(inst, struct CountZeroInst, inst);
        return lirgen_emit_ctz(ctx, derived);
    }

    case MIR_INST_EXP: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_math_unary(ctx, "exp", derived);
    }

    case MIR_INST_EXP10: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        struct LirType *lane = lirgen_scalar_type(mir_type_lane(derived->value->type));
        struct LirType *type = lirgen_math_type(lane);

        bool darwin = target_darwin(ctx->module->module->target);
        const char *name = darwin && (type == lir_type_f32() || type == lir_type_f64()) ? "__exp10" : "exp10";
        return lirgen_emit_math_unary(ctx, name, derived);
    }

    case MIR_INST_EXP2: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_math_unary(ctx, "exp2", derived);
    }

    case MIR_INST_EXTRACT_ELEMENT: {
        auto derived = container_of(inst, struct ExtractElementInst, inst);
        struct LirValue *result = lirgen_emit_extract_element(ctx, derived);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_EXTRACT_MEMBER: {
        auto derived = container_of(inst, struct ExtractMemberInst, inst);

        size_t count;
        size_t index = lirgen_element_range(ctx, derived->record->type, derived->index, &count);

        struct LirGenValues *src = lirgen_values(ctx, derived->record);
        struct LirGenValues *values = lirgen_values_new(ctx, count);

        memcpy(values->values, src->values + index, count * sizeof(struct LirValue *));
        return values;
    }

    case MIR_INST_FABS: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_fabs(ctx, derived);
    }

    case MIR_INST_FADD: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fadd(ctx, derived);
    }

    case MIR_INST_FCMP_OEQ: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fcmp_oeq(ctx, derived);
    }

    case MIR_INST_FCMP_OGE: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fcmp_oge(ctx, derived);
    }

    case MIR_INST_FCMP_OGT: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fcmp_ogt(ctx, derived);
    }

    case MIR_INST_FCMP_OLE: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fcmp_ole(ctx, derived);
    }

    case MIR_INST_FCMP_OLT: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fcmp_olt(ctx, derived);
    }

    case MIR_INST_FCMP_ONE: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fcmp_one(ctx, derived);
    }

    case MIR_INST_FCMP_ORD: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fcmp_ord(ctx, derived);
    }

    case MIR_INST_FCMP_UEQ: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fcmp_ueq(ctx, derived);
    }

    case MIR_INST_FCMP_UGE: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fcmp_uge(ctx, derived);
    }

    case MIR_INST_FCMP_UGT: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fcmp_ugt(ctx, derived);
    }

    case MIR_INST_FCMP_ULE: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fcmp_ule(ctx, derived);
    }

    case MIR_INST_FCMP_ULT: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fcmp_ult(ctx, derived);
    }

    case MIR_INST_FCMP_UNE: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fcmp_une(ctx, derived);
    }

    case MIR_INST_FCMP_UNO: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fcmp_uno(ctx, derived);
    }

    case MIR_INST_FCOPYSIGN: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fcopysign(ctx, derived);
    }

    case MIR_INST_FCVT_FROM_SINT: {
        auto derived = container_of(inst, struct CastInst, inst);
        return lirgen_emit_fcvt_from_sint(ctx, derived);
    }

    case MIR_INST_FCVT_FROM_UINT: {
        auto derived = container_of(inst, struct CastInst, inst);
        return lirgen_emit_fcvt_from_uint(ctx, derived);
    }

    case MIR_INST_FCVT_TO_SINT: {
        auto derived = container_of(inst, struct CastInst, inst);
        return lirgen_emit_fcvt_to_sint(ctx, derived);
    }

    case MIR_INST_FCVT_TO_UINT: {
        auto derived = container_of(inst, struct CastInst, inst);
        return lirgen_emit_fcvt_to_uint(ctx, derived);
    }

    case MIR_INST_FDEMOTE: {
        auto derived = container_of(inst, struct CastInst, inst);
        return lirgen_emit_fdemote(ctx, derived);
    }

    case MIR_INST_FDIV: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fdiv(ctx, derived);
    }

    case MIR_INST_FENCE_SINGLETHREAD:
        lir_emit_sequence_point(&ctx->builder);
        return nullptr;

    case MIR_INST_FENCE:
        lir_emit_fence(&ctx->builder);
        return nullptr;

    case MIR_INST_FLOOR: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_floor(ctx, derived);
    }

    case MIR_INST_FMA: {
        auto derived = container_of(inst, struct FMulAddInst, inst);
        return lirgen_emit_fma(ctx, derived);
    }

    case MIR_INST_FMAXIMUM: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fmaximum(ctx, derived);
    }

    case MIR_INST_FMAXIMUMNUM:
    case MIR_INST_FMAXNUM: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fmaxnum(ctx, derived);
    }

    case MIR_INST_FMINIMUM: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fminimum(ctx, derived);
    }

    case MIR_INST_FMINIMUMNUM:
    case MIR_INST_FMINNUM: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fminnum(ctx, derived);
    }

    case MIR_INST_FMUL: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fmul(ctx, derived);
    }

    case MIR_INST_FMULADD: {
        auto derived = container_of(inst, struct FMulAddInst, inst);
        return lirgen_emit_fmuladd(ctx, derived);
    }

    case MIR_INST_FNEG: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_fneg(ctx, derived);
    }

    case MIR_INST_FPROMOTE: {
        auto derived = container_of(inst, struct CastInst, inst);
        return lirgen_emit_fpromote(ctx, derived);
    }

    case MIR_INST_FREM: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_math_binary(ctx, "fmod", derived);
    }

    case MIR_INST_FREXP: {
        auto derived = container_of(inst, struct FrexpInst, inst);
        struct LirValue *value = lirgen_value(ctx, derived->value);

        u64 size = lir_type_sizeof(lir_type_i32());
        struct LirValue *slot = lir_emit_alloca(&ctx->builder, size, size);
        value = lirgen_emit_math_call(ctx, "frexp", value->type, (struct LirValue *[]){value, slot}, 2);

        struct LirValue *exp = lir_emit_load(&ctx->builder, lir_type_i32(), slot, size);
        lir_emit_store(&ctx->builder, lirgen_value(ctx, derived->exp), exp, derived->alignment);

        return lirgen_single(ctx, value);
    }

    case MIR_INST_FSHL: {
        auto derived = container_of(inst, struct FunnelShiftInst, inst);
        return lirgen_emit_fshl(ctx, derived->lhs, derived->rhs, derived->amount);
    }

    case MIR_INST_FSHR: {
        auto derived = container_of(inst, struct FunnelShiftInst, inst);
        return lirgen_emit_fshr(ctx, derived->lhs, derived->rhs, derived->amount);
    }

    case MIR_INST_FSUB: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fsub(ctx, derived);
    }

    case MIR_INST_GETELEMENTPTR: {
        auto derived = container_of(inst, struct GetElementPtrInst, inst);
        struct LirValue *result = lirgen_emit_gep(ctx, derived);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_IABS: {
        auto derived = container_of(inst, struct IAbsInst, inst);
        return lirgen_emit_iabs(ctx, derived);
    }

    case MIR_INST_IADD: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_iadd(ctx, derived);
    }

    case MIR_INST_ICMP_EQ: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_icmp_eq(ctx, derived);
    }

    case MIR_INST_ICMP_NE: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_icmp_ne(ctx, derived);
    }

    case MIR_INST_ICMP_SGE: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_icmp_sge(ctx, derived);
    }

    case MIR_INST_ICMP_SGT: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_icmp_sgt(ctx, derived);
    }

    case MIR_INST_ICMP_SLE: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_icmp_sle(ctx, derived);
    }

    case MIR_INST_ICMP_SLT: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_icmp_slt(ctx, derived);
    }

    case MIR_INST_ICMP_UGE: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_icmp_uge(ctx, derived);
    }

    case MIR_INST_ICMP_UGT: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_icmp_ugt(ctx, derived);
    }

    case MIR_INST_ICMP_ULE: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_icmp_ule(ctx, derived);
    }

    case MIR_INST_ICMP_ULT: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_icmp_ult(ctx, derived);
    }

    case MIR_INST_IMUL: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_imul(ctx, derived);
    }

    case MIR_INST_INEG: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_ineg(ctx, derived);
    }

    case MIR_INST_INSERT_ELEMENT: {
        auto derived = container_of(inst, struct InsertElementInst, inst);
        return lirgen_emit_insert_element(ctx, derived);
    }

    case MIR_INST_INSERT_MEMBER: {
        auto derived = container_of(inst, struct InsertMemberInst, inst);
        size_t count;
        size_t first = lirgen_element_range(ctx, derived->record->type, derived->index, &count);

        struct LirGenValues *dst = lirgen_values(ctx, derived->record);
        struct LirGenValues *src = lirgen_values(ctx, derived->value);

        struct LirGenValues *values = lirgen_values_new(ctx, dst->count);
        memcpy(values->values, dst->values, dst->count * sizeof(struct LirValue *));
        memcpy(values->values + first, src->values, count * sizeof(struct LirValue *));
        return values;
    }

    case MIR_INST_IREDUCE:
    case MIR_INST_PTRTOINT: {
        auto derived = container_of(inst, struct CastInst, inst);
        struct LirGenShape src = lirgen_shape(ctx->module, derived->value->type);
        struct LirGenShape dst = lirgen_shape(ctx->module, derived->type);
        struct LirGenValues *values = lirgen_values(ctx, derived->value);
        return lirgen_zext_resize(ctx, values, src, dst, mir_type_lanes(derived->type));
    }

    case MIR_INST_IS_CONSTANT: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        bool constant = lirgen_is_constant(derived->value);
        struct LirValue *result = lir_emit_iconst(&ctx->builder, lir_type_i8(), mpi_new(8, constant, 0));
        return lirgen_single(ctx, result);
    }

    case MIR_INST_IS_FP_CLASS: {
        auto derived = container_of(inst, struct IsFPClassInst, inst);
        return lirgen_emit_is_fp_class(ctx, derived);
    }

    case MIR_INST_ISHL: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_ishl(ctx, derived);
    }

    case MIR_INST_ISUB: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_isub(ctx, derived);
    }

    case MIR_INST_LDEXP: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_ldexp(ctx, derived);
    }

    case MIR_INST_LLRINT: {
        auto derived = container_of(inst, struct CastInst, inst);
        struct LirValue *result = lirgen_emit_lrint(ctx, "llrint", derived);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_LLROUND: {
        auto derived = container_of(inst, struct CastInst, inst);
        struct LirValue *result = lirgen_emit_lround(ctx, "llround", derived);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_LOAD: {
        auto derived = container_of(inst, struct LoadInst, inst);
        return lirgen_emit_load(ctx, derived);
    }

    case MIR_INST_LOG: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_math_unary(ctx, "log", derived);
    }

    case MIR_INST_LOG10: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_math_unary(ctx, "log10", derived);
    }

    case MIR_INST_LOG2: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_math_unary(ctx, "log2", derived);
    }

    case MIR_INST_LRINT: {
        auto derived = container_of(inst, struct CastInst, inst);
        struct LirValue *result = lirgen_emit_lrint(ctx, "lrint", derived);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_LROUND: {
        auto derived = container_of(inst, struct CastInst, inst);
        struct LirValue *result = lirgen_emit_lround(ctx, "lround", derived);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_MEMCPY_INLINE:
    case MIR_INST_MEMCPY: {
        auto derived = container_of(inst, struct MemCpyInst, inst);
        lirgen_emit_memcpy(ctx, derived);
        return nullptr;
    }

    case MIR_INST_MEMMOVE: {
        auto derived = container_of(inst, struct MemCpyInst, inst);
        lirgen_emit_memmove(ctx, derived);
        return nullptr;
    }

    case MIR_INST_MEMSET_INLINE:
    case MIR_INST_MEMSET: {
        auto derived = container_of(inst, struct MemSetInst, inst);
        lirgen_emit_memset(ctx, derived);
        return nullptr;
    }

    case MIR_INST_MODF: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        u32 count = mir_type_lanes(derived->value->type);

        struct LirGenShape shape = lirgen_shape(ctx->module, derived->value->type);
        struct LirType *type = lirgen_math_type(shape.elem);

        u64 size = lir_type_sizeof(type);
        u64 alignment = lir_type_alignof(type);

        struct LirValue *integral = lir_emit_alloca(&ctx->builder, size, alignment);
        struct LirValue **fractions = lirgen_lanes(ctx, lirgen_values(ctx, derived->value), shape.lanes, count);

        struct LirValue **integers = arena_bump(&ctx->arena, count * sizeof(struct LirValue *));
        for (u32 i = 0; i < count; i++) {
            struct LirValue *args[] = {fractions[i], integral};
            fractions[i] = lirgen_emit_math_call(ctx, "modf", shape.elem, args, 2);

            struct LirValue *value = lir_emit_load(&ctx->builder, type, integral, alignment);
            integers[i] = lirgen_math_result(ctx, value, shape.elem);
        }

        struct LirGenValues *first = lirgen_from_lanes(ctx, shape, fractions, count);
        struct LirGenValues *second = lirgen_from_lanes(ctx, shape, integers, count);
        lirgen_result_put(ctx, inst, 1, second);

        return first;
    }

    case MIR_INST_NEARBYINT:
    case MIR_INST_RINT:
    case MIR_INST_ROUNDEVEN: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_nearest(ctx, derived);
    }

    case MIR_INST_OBJECT_SIZE: {
        auto derived = container_of(inst, struct ObjectSizeInst, inst);
        struct mpi size = lirgen_object_size(derived);
        struct LirValue *result = lir_emit_iconst(&ctx->builder, lir_type_i64(), size);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_PDEP: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_pdep(ctx, derived);
    }

    case MIR_INST_PEXT: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_pext(ctx, derived);
    }

    case MIR_INST_PHI: {
        auto derived = container_of(inst, struct PhiInst, inst);
        return lirgen_emit_phi(ctx, derived);
    }

    case MIR_INST_POPCNT: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_popcnt(ctx, derived);
    }

    case MIR_INST_POW: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_math_binary(ctx, "pow", derived);
    }

    case MIR_INST_POWI: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        struct LirValue *result = lirgen_emit_powi(ctx, derived);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_PTRMASK: {
        auto derived = container_of(inst, struct PtrMaskInst, inst);
        return lirgen_emit_ptrmask(ctx, derived);
    }

    case MIR_INST_REDUCE_ADD: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        struct LirValue *result = lirgen_emit_reduce_add(ctx, derived);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_REDUCE_AND: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        struct LirValue *result = lirgen_emit_reduce_and(ctx, derived);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_REDUCE_FADD: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        struct LirValue *result = lirgen_emit_reduce_fadd(ctx, derived);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_REDUCE_FMAX: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        struct LirValue *result = lirgen_emit_reduce_fmax(ctx, derived);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_REDUCE_FMAXIMUM: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        struct LirValue *result = lirgen_emit_reduce_fmaximum(ctx, derived);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_REDUCE_FMIN: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        struct LirValue *result = lirgen_emit_reduce_fmin(ctx, derived);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_REDUCE_FMINIMUM: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        struct LirValue *result = lirgen_emit_reduce_fminimum(ctx, derived);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_REDUCE_MUL: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        struct LirValue *result = lirgen_emit_reduce_mul(ctx, derived);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_REDUCE_OR: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        struct LirValue *result = lirgen_emit_reduce_or(ctx, derived);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_REDUCE_SMAX: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        struct LirValue *result = lirgen_emit_reduce_smax(ctx, derived);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_REDUCE_SMIN: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        struct LirValue *result = lirgen_emit_reduce_smin(ctx, derived);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_REDUCE_UMAX: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        struct LirValue *result = lirgen_emit_reduce_umax(ctx, derived);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_REDUCE_UMIN: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        struct LirValue *result = lirgen_emit_reduce_umin(ctx, derived);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_REDUCE_XOR: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        struct LirValue *result = lirgen_emit_reduce_xor(ctx, derived);
        return lirgen_single(ctx, result);
    }

    case MIR_INST_RETURN: {
        auto derived = container_of(inst, struct ReturnInst, inst);
        lirgen_emit_return(ctx, derived);
        return nullptr;
    }

    case MIR_INST_ROTL: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fshl(ctx, derived->lhs, derived->lhs, derived->rhs);
    }

    case MIR_INST_ROTR: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_fshr(ctx, derived->lhs, derived->lhs, derived->rhs);
    }

    case MIR_INST_ROUND: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_math_unary(ctx, "round", derived);
    }

    case MIR_INST_SADD_OVERFLOW: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        struct LirValue *lhs = lirgen_value(ctx, derived->lhs);
        struct LirValue *rhs = lirgen_value(ctx, derived->rhs);

        struct LirValue *overflow;
        struct LirValue *value = lirgen_sadd_overflow(ctx, derived->lhs->type, lhs, rhs, &overflow);

        lirgen_result_put(ctx, inst, 1, lirgen_single(ctx, overflow));
        return lirgen_single(ctx, value);
    }

    case MIR_INST_SADD_SAT: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_sadd_sat(ctx, derived);
    }

    case MIR_INST_SDIV: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_sdiv(ctx, derived);
    }

    case MIR_INST_SELECT: {
        auto derived = container_of(inst, struct SelectInst, inst);
        return lirgen_emit_select(ctx, derived);
    }

    case MIR_INST_SEXTEND: {
        auto derived = container_of(inst, struct CastInst, inst);
        u32 count = mir_type_lanes(derived->type);
        struct LirGenShape src = lirgen_shape(ctx->module, derived->value->type);
        struct LirGenShape dst = lirgen_shape(ctx->module, derived->type);
        struct LirGenValues *values = lirgen_sext_values(ctx, derived->value);
        values = lirgen_sext_resize(ctx, values, src, dst, count);
        return values;
    }

    case MIR_INST_SHUFFLE_VECTOR: {
        auto derived = container_of(inst, struct ShuffleVectorInst, inst);
        return lirgen_emit_shuffle_vector(ctx, derived);
    }

    case MIR_INST_SIN: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_math_unary(ctx, "sin", derived);
    }

    case MIR_INST_SINCOS: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        struct LirGenShape shape = lirgen_shape(ctx->module, derived->value->type);
        struct LirType *type = lirgen_math_type(shape.elem);

        bool darwin = target_darwin(ctx->module->module->target);
        const char *name = darwin && (type == lir_type_f32() || type == lir_type_f64()) ? "__sincos" : "sincos";
        return lirgen_emit_sincos_libcall(ctx, name, derived);
    }

    case MIR_INST_SINCOSPI: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        struct LirGenShape shape = lirgen_shape(ctx->module, derived->value->type);
        struct LirType *type = lirgen_math_type(shape.elem);

        bool darwin = target_darwin(ctx->module->module->target);
        const char *name = darwin && (type == lir_type_f32() || type == lir_type_f64()) ? "__sincospi" : "sincospi";
        return lirgen_emit_sincos_libcall(ctx, name, derived);
    }

    case MIR_INST_SINH: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_math_unary(ctx, "sinh", derived);
    }

    case MIR_INST_SMAX: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_smax(ctx, derived);
    }

    case MIR_INST_SMIN: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_smin(ctx, derived);
    }

    case MIR_INST_SMUL_OVERFLOW: {
        auto derived = container_of(inst, struct BinaryInst, inst);

        struct LirValue *overflow;
        struct LirValue *value = lirgen_emit_smul_overflow(ctx, derived, &overflow);

        lirgen_result_put(ctx, inst, 1, lirgen_single(ctx, overflow));
        return lirgen_single(ctx, value);
    }

    case MIR_INST_SQRT: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_sqrt(ctx, derived);
    }

    case MIR_INST_SREM: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_srem(ctx, derived);
    }

    case MIR_INST_SSHR: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_sshr(ctx, derived);
    }

    case MIR_INST_SSUB_OVERFLOW: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        struct LirValue *lhs = lirgen_value(ctx, derived->lhs);
        struct LirValue *rhs = lirgen_value(ctx, derived->rhs);

        struct LirValue *overflow;
        struct LirValue *value = lirgen_ssub_overflow(ctx, derived->lhs->type, lhs, rhs, &overflow);

        lirgen_result_put(ctx, inst, 1, lirgen_single(ctx, overflow));
        return lirgen_single(ctx, value);
    }

    case MIR_INST_SSUB_SAT: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_ssub_sat(ctx, derived);
    }

    case MIR_INST_STORE: {
        auto derived = container_of(inst, struct StoreInst, inst);
        lirgen_emit_store(ctx, derived);
        return nullptr;
    }

    case MIR_INST_SWITCH: {
        auto derived = container_of(inst, struct SwitchInst, inst);
        lirgen_emit_switch(ctx, derived);
        return nullptr;
    }

    case MIR_INST_TAN: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_math_unary(ctx, "tan", derived);
    }

    case MIR_INST_TANH: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_math_unary(ctx, "tanh", derived);
    }

    case MIR_INST_TRUNC: {
        auto derived = container_of(inst, struct UnaryInst, inst);
        return lirgen_emit_trunc(ctx, derived);
    }

    case MIR_INST_UADD_OVERFLOW: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        struct LirValue *lhs = lirgen_value(ctx, derived->lhs);
        struct LirValue *rhs = lirgen_value(ctx, derived->rhs);

        struct LirValue *overflow;
        struct LirValue *value = lirgen_uadd_overflow(ctx, derived->lhs->type, lhs, rhs, &overflow);

        lirgen_result_put(ctx, inst, 1, lirgen_single(ctx, overflow));
        return lirgen_single(ctx, value);
    }

    case MIR_INST_UADD_SAT: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_uadd_sat(ctx, derived);
    }

    case MIR_INST_UDIV: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_udiv(ctx, derived);
    }

    case MIR_INST_INTTOPTR:
    case MIR_INST_UEXTEND: {
        auto derived = container_of(inst, struct CastInst, inst);
        struct LirGenShape src = lirgen_shape(ctx->module, derived->value->type);
        struct LirGenShape dst = lirgen_shape(ctx->module, derived->type);
        struct LirGenValues *values = lirgen_zext_values(ctx, derived->value);
        values = lirgen_zext_resize(ctx, values, src, dst, mir_type_lanes(derived->type));
        return values;
    }

    case MIR_INST_UMAX: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_umax(ctx, derived);
    }

    case MIR_INST_UMIN: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_umin(ctx, derived);
    }

    case MIR_INST_UMUL_OVERFLOW: {
        auto derived = container_of(inst, struct BinaryInst, inst);

        struct LirValue *overflow;
        struct LirValue *value = lirgen_emit_umul_overflow(ctx, derived, &overflow);

        lirgen_result_put(ctx, inst, 1, lirgen_single(ctx, overflow));
        return lirgen_single(ctx, value);
    }

    case MIR_INST_UNREACHABLE:
        lir_emit_trap(&ctx->builder);
        return nullptr;

    case MIR_INST_UREM: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_urem(ctx, derived);
    }

    case MIR_INST_USHR: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_ushr(ctx, derived);
    }

    case MIR_INST_USUB_OVERFLOW: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        struct LirValue *lhs = lirgen_value(ctx, derived->lhs);
        struct LirValue *rhs = lirgen_value(ctx, derived->rhs);

        struct LirValue *overflow;
        struct LirValue *value = lirgen_usub_overflow(ctx, derived->lhs->type, lhs, rhs, &overflow);

        lirgen_result_put(ctx, inst, 1, lirgen_single(ctx, overflow));
        return lirgen_single(ctx, value);
    }

    case MIR_INST_USUB_SAT: {
        auto derived = container_of(inst, struct BinaryInst, inst);
        return lirgen_emit_usub_sat(ctx, derived);
    }

    case MIR_INST_VA_ARG: {
        auto derived = container_of(inst, struct VAArgInst, inst);
        u64 size = ALIGN(mir_type_sizeof(derived->type), 8);

        struct LirValue *addr = lirgen_value(ctx, derived->addr);
        struct LirValue *stack = lir_emit_load(&ctx->builder, lir_type_i64(), addr, 8);

        if (derived->alignment > 8) {
            stack = lir_emit_iadd_imm(&ctx->builder, stack, u64_to_mpi(derived->alignment - 1));
            stack = lir_emit_band_imm(&ctx->builder, stack, u64_to_mpi(-derived->alignment));
        }

        struct LirValue *next = lir_emit_iadd_imm(&ctx->builder, stack, u64_to_mpi(size));
        lir_emit_store(&ctx->builder, addr, next, 8);

        return lirgen_load_values(ctx, derived->type, stack, derived->alignment);
    }

    case MIR_INST_VA_COPY: {
        auto derived = container_of(inst, struct VACopyInst, inst);
        struct LirValue *dst = lirgen_value(ctx, derived->dst);
        struct LirValue *src = lirgen_value(ctx, derived->src);
        lirgen_emit_memcpy_inline(ctx, dst, src, 8, ctx->module->module->target->size_valist);
        return nullptr;
    }

    case MIR_INST_VA_START: {
        auto derived = container_of(inst, struct VAInst, inst);
        lir_emit_va_start(&ctx->builder, lirgen_value(ctx, derived->addr));
        return nullptr;
    }

    default:
        unreachable();
    }
}

static void lirgen_emit_param(struct LirGenBuilder *ctx, struct MirParamValue *param, size_t *index)
{
    struct LirGenLayout *layout = lirgen_layout_new(ctx, param->type);
    struct LirGenValues *values = lirgen_values_new(ctx, layout->count);

    for (size_t i = 0; i < layout->count; i++) {
        struct MirType *type = layout->fields[i].type;
        struct LirValue *value = lir_emit_param(&ctx->builder, lirgen_abi_type(ctx->module, type), (*index)++);
        values->values[i] = lir_emit_bitcast(&ctx->builder, value, lirgen_type(ctx->module, type));
    }

    lirgen_result_put(ctx, &param->value, 0, values);
}

static bool lirgen_block_branches_to(struct LirBlock *block, struct LirBlock *target)
{
    auto terminator = list_last_entry(&block->insts, struct LirInst, node);
    switch (terminator->kind) {
    case LIR_INST_JUMP: {
        auto derived = container_of(terminator, struct LirJumpInst, inst);
        return derived->block == target;
    }

    case LIR_INST_BRIF: {
        auto derived = container_of(terminator, struct LirBrIfInst, inst);
        return derived->then_block == target || derived->else_block == target;
    }

    case LIR_INST_BR_TABLE: {
        auto derived = container_of(terminator, struct LirBrTableInst, inst);
        if (derived->else_block == target)
            return true;

        for (size_t i = 0; i < derived->count; i++) {
            if (derived->blocks[i] == target)
                return true;
        }

        return false;
    }

    default:
        return false;
    }
}

static void lirgen_emit_phi_incomings(struct LirGenBuilder *ctx, struct MirFunction *function, struct MirBlock *block,
                                      struct PhiInst *phi)
{
    struct LirBlock *target = lirgen_block(ctx, block);
    struct LirGenValues *results = lirgen_result(ctx, &phi->inst, 0);

    struct MirPhiIncoming *it;
    list_for_each_entry (it, &phi->incomings, node) {
        struct LirBlock *pred = lirgen_block(ctx, it->block);
        lir_builder_switch(&ctx->builder, pred);

        // note: lowering a terminator can split it into several blocks that branch to the same successor,
        //       so every one of them becomes a predecessor of the phi.

        struct list_head *end = &ctx->builder.function->blocks;
        if (!list_is_last(&it->block->node, &function->blocks)) {
            auto next = list_next_entry(it->block, node);
            struct LirBlock *next_block = lirgen_block(ctx, next);
            end = &next_block->node;
        }

        struct LirGenValues *values = lirgen_values(ctx, it->value);
        list_for_each_entry_from (pred, end, node) {
            if (!lirgen_block_branches_to(pred, target))
                continue;

            for (size_t i = 0; i < results->count; i++) {
                lir_phi_add_incoming(&ctx->builder, results->values[i], pred, values->values[i]);
            }
        }
    }
}

static void lirgen_block_insts(struct LirGenBuilder *ctx, struct MirBlock *block)
{
    struct MirInst *inst;
    list_for_each_entry (inst, &block->insts, node) {
        struct LirGenValues *values = lirgen_inst(ctx, inst);
        if (values) {
            lirgen_result_put(ctx, inst, 0, values);
        }
    }
}

static void lirgen_function(struct LirGenBuilder *ctx, struct MirFunction *function)
{
    auto entry = list_first_entry(&function->blocks, struct MirBlock, node);
    lir_builder_append(&ctx->builder, lirgen_block(ctx, entry));

    size_t index = 0;

    struct MirParamValue *param;
    list_for_each_entry (param, &function->params, node) {
        lirgen_emit_param(ctx, param, &index);
    }

    lirgen_block_insts(ctx, entry);

    struct MirBlock *it = entry;
    list_for_each_entry_continue (it, &function->blocks, node) {
        lir_builder_append(&ctx->builder, lirgen_block(ctx, it));
        lirgen_block_insts(ctx, it);
    }

    list_for_each_entry (it, &function->blocks, node) {
        struct MirInst *inst;
        list_for_each_entry (inst, &it->insts, node) {
            if (inst->kind != MIR_INST_PHI)
                break;

            auto phi = container_of(inst, struct PhiInst, inst);
            lirgen_emit_phi_incomings(ctx, function, it, phi);
        }
    }
}

void lirgen_module(struct LirModule *ctx, struct MirModule *module)
{
    lir_module_init(ctx, module->target);

    struct LirGenModule mod;
    lirgen_module_init(&mod, ctx);

    struct MirGlobal *global;
    list_for_each_entry (global, &module->globals, node) {
        const char *name = lirgen_symbol_name(&mod, global->symbol->name, global->symbol->mangling);
        enum LirLinkageKind linkage = lirgen_linkage(global->symbol->linkage);
        struct LirGlobal *new = lir_module_global(ctx, name, linkage, global->constant);
        lirgen_put(&mod, global, new);
    }

    struct MirFunction *function;
    list_for_each_entry (function, &module->functions, node) {
        const char *name = lirgen_symbol_name(&mod, function->symbol->name, function->symbol->mangling);
        enum LirLinkageKind linkage = lirgen_linkage(function->symbol->linkage);

        auto type = container_of(function->symbol->type, struct MirFunctionType, type);
        struct LirSignature *signature = lirgen_signature(&mod, type);

        struct LirFunction *new = lir_module_function(ctx, signature, name, linkage);
        lirgen_put(&mod, function, new);
    }

    list_for_each_entry (global, &module->globals, node) {
        if (global->value) {
            struct LirGlobal *new = lirgen_get(&mod, global);
            new->init = lir_data_new(ctx, mir_type_sizeof(global->symbol->type), global->alignment);
            lirgen_data(&mod, new->init, 0, global->value);
        }
    }

    list_for_each_entry (function, &module->functions, node) {
        if (list_empty(&function->blocks))
            continue;

        struct LirGenBuilder ctx;
        lirgen_builder_init(&ctx, &mod, function);

        lirgen_function(&ctx, function);
        lirgen_builder_dispose(&ctx);
    }

    lirgen_module_dispose(&mod);
}
