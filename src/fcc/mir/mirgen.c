#include "mirgen.h"

#include "aarch64.h"
#include "abi.h"
#include "report.h"
#include "target.h"
#include "x86_64.h"

#include "linux/align.h"
#include "linux/ilog2.h"
#include "linux/math.h"
#include "linux/minmax.h"
#include "linux/overflow.h"

#include <assert.h>
#include <string.h>

static void mirgen_init(struct Mirgen *ctx, struct MirModule *module, struct HirModule *source)
{
    ctx->source = source;
    ctx->module = module;
    hash_init(ctx->entries);
    hash_init(ctx->results);
    arena_init(&ctx->arena);
}

static void mirgen_dispose(struct Mirgen *ctx)
{
    arena_dispose(&ctx->arena);
}

struct MirgenEntry {
    const void *key;
    void *value;
    struct hlist_node node;
};

static void mirgen_put(struct Mirgen *ctx, const void *key, void *value)
{
    struct MirgenEntry *new = arena_bump(&ctx->arena, sizeof *new);
    new->key = key;
    new->value = value;
    hash_add(ctx->entries, &new->node, (uintptr_t)key);
}

static void *mirgen_lookup(struct Mirgen *ctx, const void *key)
{
    struct hlist_node *node = ctx->entries[hash_min((uintptr_t)key, HASH_BITS(ctx->entries))].first;
    while (node) {
        auto entry = hlist_entry(node, struct MirgenEntry, node);
        if (entry->key == key)
            return entry->value;

        node = node->next;
    }

    return nullptr;
}

static void *mirgen_get(struct Mirgen *ctx, const void *key)
{
    void *value = mirgen_lookup(ctx, key);
    assert(value);
    return value;
}

struct MirgenResult {
    size_t index;
    const struct HirInst *inst;
    struct MirgenValue *value;
    struct hlist_node node;
};

static void mirgen_result_put(struct Mirgen *ctx, struct HirInst *inst, size_t index, struct MirgenValue *value)
{
    struct MirgenResult *new = arena_bump(&ctx->arena, sizeof *new);
    new->inst = inst;
    new->index = index;
    new->value = value;
    hash_add(ctx->results, &new->node, (uintptr_t)inst);
}

static struct MirgenValue *mirgen_result(struct Mirgen *ctx, struct HirInst *inst, size_t index)
{
    struct MirgenResult *it;
    hash_for_each_possible (ctx->results, it, node, (uintptr_t)inst) {
        if (it->inst == inst && it->index == index)
            return it->value;
    }

    unreachable();
}

static enum MirLinkageKind mirgen_linkage(enum HirLinkageKind linkage)
{
    switch (linkage) {
    case HIR_LINKAGE_LOCAL:
        return MIR_LINKAGE_LOCAL;
    case HIR_LINKAGE_EXPORT:
        return MIR_LINKAGE_EXPORT;
    case HIR_LINKAGE_IMPORT:
        return MIR_LINKAGE_IMPORT;
    default:
        unreachable();
    }
}

static enum MirAtomicOrdering mirgen_ordering(enum HirAtomicOrdering ordering)
{
    switch (ordering) {
    case HIR_ATOMIC_NONE:
        return MIR_ATOMIC_NONE;
    case HIR_ATOMIC_RELAXED:
        return MIR_ATOMIC_RELAXED;
    case HIR_ATOMIC_ACQUIRE:
        return MIR_ATOMIC_ACQUIRE;
    case HIR_ATOMIC_RELEASE:
        return MIR_ATOMIC_RELEASE;
    case HIR_ATOMIC_ACQ_REL:
        return MIR_ATOMIC_ACQ_REL;
    case HIR_ATOMIC_SEQ_CST:
        return MIR_ATOMIC_SEQ_CST;
    default:
        unreachable();
    }
}

static struct MirType *mirgen_memory_type(struct Mirgen *ctx, struct HirType *type);

static struct MirType *mirgen_integer_type(struct Mirgen *ctx, u64 size)
{
    switch (size) {
    case 1:
        return mir_type_i1();
    case 8:
        return mir_type_i8();
    case 16:
        return mir_type_i16();
    case 32:
        return mir_type_i32();
    case 64:
        return mir_type_i64();
    case 128:
        return mir_type_i128();
    default:
        return &mir_type_integer(ctx->module, size)->type;
    }
}

static u64 integer_memory_size(struct HirType *type)
{
    if (container_of(type, struct HirIntegerType, type)->IsBitInt)
        return hir_type_sizeof(type) * 8;

    return type->size;
}

static bool integer_has_padding(struct HirType *type)
{
    return hir_type_is_integer(type) && integer_memory_size(type) != type->size;
}

static struct HirFieldInfo *hir_type_field_at(struct HirRecordType *type, size_t index)
{
    struct HirFieldInfo *it;
    list_for_each_entry (it, &type->fields, node) {
        if (index-- == 0)
            return it;
    }

    unreachable();
}

static bool hir_type_signed(struct HirType *type)
{
    if (hir_type_is_bool(type))
        return false;

    if (!hir_type_is_integer(type))
        return false;

    return container_of(type, struct HirIntegerType, type)->IsSigned;
}

static struct HirType *hir_type_scalar(struct HirType *type)
{
    if (!hir_type_is_vector(type))
        return type;

    return container_of(type, struct HirVectorType, type)->elem;
}

static struct HirType *hir_type_pointee(struct HirType *type)
{
    if (!hir_type_is_pointer(type))
        return nullptr;

    return container_of(type, struct HirPointerType, type)->pointee;
}

static struct MirType *mirgen_complex_type(struct Mirgen *ctx, struct HirComplexType *type)
{
    struct MirType *elem = mirgen_memory_type(ctx, type->elem);
    struct MirType *fields[] = {elem, elem};
    return &mir_type_struct(ctx->module, fields, 2, false)->type;
}

static struct MirType *mirgen_array_type(struct Mirgen *ctx, struct HirArrayType *type)
{
    struct MirType *elem = mirgen_memory_type(ctx, type->elem);
    return &mir_type_array(ctx->module, elem, type->count)->type;
}

static struct MirType *mirgen_vector_type(struct Mirgen *ctx, struct HirVectorType *type)
{
    if (hir_type_is_bool(type->elem)) {
        u32 size = max(type->count, u32(8));
        return &mir_type_integer(ctx->module, size)->type;
    }

    struct MirType *elem = mirgen_type(ctx, type->elem);
    return &mir_type_vector(ctx->module, elem, type->count)->type;
}

static struct MirType *mirgen_padding_type(struct Mirgen *ctx, u64 size)
{
    if (size == 1)
        return mir_type_i8();

    return &mir_type_array(ctx->module, mir_type_i8(), size)->type;
}

static struct HirFieldInfo *union_largest_field(struct HirRecordType *type)
{
    u64 max = 0;
    struct HirFieldInfo *field = nullptr;

    struct HirFieldInfo *it;
    list_for_each_entry (it, &type->fields, node) {
        u64 size = hir_type_sizeof(it->type);
        if (field == nullptr || size > max || (size == max && it->type->alignment > field->type->alignment)) {
            field = it;
            max = size;
        }
    }

    return field;
}

static struct MirStructType *mirgen_union_type(struct Mirgen *ctx, struct HirRecordType *type)
{
    if (list_empty(&type->fields))
        return mir_type_struct(ctx->module, nullptr, 0, false);

    struct HirFieldInfo *field = union_largest_field(type);
    struct MirType *fields[2] = {mirgen_memory_type(ctx, field->type)};

    size_t num_fields = 1;
    u64 field_size = hir_type_sizeof(field->type);

    u64 record_size = hir_type_sizeof(&type->type);
    if (field_size < record_size) {
        u64 pad_size = record_size - field_size;
        fields[num_fields++] = &mir_type_array(ctx->module, mir_type_i8(), pad_size)->type;
    }

    return mir_type_struct(ctx->module, fields, num_fields, false);
}

static void struct_type_add_padding(struct Mirgen *ctx, struct MirType *fields[], size_t *index, u64 *offset,
                                    u64 target)
{
    if (*offset == target)
        return;

    assert(*offset < target && IS_ALIGNED(target - *offset, 8));

    u64 size = (target - *offset) / 8;
    fields[(*index)++] = mirgen_padding_type(ctx, size);
    *offset = target;
}

struct StructLayout {
    struct MirType *type;
    u64 offset;
};

static struct MirStructType *mirgen_struct_type(struct Mirgen *ctx, struct HirRecordType *type, size_t indexes[])
{
    size_t count = list_count_nodes(&type->fields);

    size_t num_indexes = 0, num_fields = 0;
    struct StructLayout *mir_fields = arena_bump(&ctx->arena, count * sizeof(struct StructLayout));

    bool packed = false;
    struct BitFieldStorage storage = {};

    struct HirFieldInfo *it;
    list_for_each_entry (it, &type->fields, node) {
        if (it->IsBitField && it->size != 0) {
            if (it->offset + it->size > storage.offset + storage.size) {
                storage = hir_bitfield_storage(type, it);

                struct MirType *field = &mir_type_integer(ctx->module, storage.size)->type;
                mir_fields[num_fields++] = (struct StructLayout){.type = field, .offset = storage.offset};
            }

            indexes[num_indexes++] = num_fields - 1;
            continue;
        }

        storage = (struct BitFieldStorage){};
        if (it->IsBitField) {
            indexes[num_indexes++] = 0;
            continue;
        }

        struct MirType *field = mirgen_memory_type(ctx, it->type);
        mir_fields[num_fields++] = (struct StructLayout){.type = field, .offset = it->offset};
        indexes[num_indexes++] = num_fields - 1;
    }

    u64 natural = 0;
    for (size_t i = 0; i < num_fields; i++) {
        struct MirType *field = mir_fields[i].type;
        natural = ALIGN(natural, mir_type_alignof(field) * 8);

        if (natural != mir_fields[i].offset) {
            packed = true;
            break;
        }

        natural += mir_type_sizeof(field) * 8;
    }

    size_t mir_index = 0;
    size_t *positions = arena_bump(&ctx->arena, num_fields * sizeof(size_t));
    struct MirType **fields = arena_bump(&ctx->arena, (num_fields * 2 + 1) * sizeof(struct MirType *));

    u64 offset = 0;
    for (size_t i = 0; i < num_fields; i++) {
        if (packed)
            struct_type_add_padding(ctx, fields, &mir_index, &offset, mir_fields[i].offset);

        positions[i] = mir_index;
        fields[mir_index++] = mir_fields[i].type;
        offset = mir_fields[i].offset + mir_type_sizeof(mir_fields[i].type) * 8;
    }

    for (size_t i = 0; i < count; i++) {
        indexes[i] = positions[indexes[i]];
    }

    u64 size = hir_type_sizeof(&type->type);
    if (packed && offset != size * 8)
        struct_type_add_padding(ctx, fields, &mir_index, &offset, size * 8);

    return mir_type_struct(ctx->module, fields, mir_index, packed);
}

struct MirgenRecord {
    struct MirStructType *type;
    size_t indexes[];
};

static struct MirgenRecord *mirgen_record_type(struct Mirgen *ctx, struct HirRecordType *type)
{
    struct MirgenRecord *found = mirgen_lookup(ctx, type);
    if (found)
        return found;

    size_t count = !type->IsUnion ? list_count_nodes(&type->fields) : 0;
    struct MirgenRecord *new = arena_bump(&ctx->arena, struct_size(new, indexes, count));

    if (type->IsUnion) {
        new->type = mirgen_union_type(ctx, type);
    } else {
        new->type = mirgen_struct_type(ctx, type, new->indexes);
    }

    mirgen_put(ctx, type, new);
    return new;
}

static struct MirType *mirgen_memory_type(struct Mirgen *ctx, struct HirType *type)
{
    switch (type->kind) {
    case HIR_TYPE_ARRAY: {
        auto derived = container_of(type, struct HirArrayType, type);
        return mirgen_array_type(ctx, derived);
    }

    case HIR_TYPE_BOOL:
        return mir_type_i8();

    case HIR_TYPE_COMPLEX: {
        auto derived = container_of(type, struct HirComplexType, type);
        return mirgen_complex_type(ctx, derived);
    }

    case HIR_TYPE_F16:
        return mir_type_f16();

    case HIR_TYPE_F32:
        return mir_type_f32();

    case HIR_TYPE_F64:
        return mir_type_f64();

    case HIR_TYPE_F80:
        return mir_type_f80();

    case HIR_TYPE_F128:
        return mir_type_f128();

    case HIR_TYPE_FUNCTION:
        unreachable();

    case HIR_TYPE_INTEGER:
        return mirgen_integer_type(ctx, integer_memory_size(type));

    case HIR_TYPE_POINTER:
        return mir_type_ptr();

    case HIR_TYPE_RECORD: {
        auto derived = container_of(type, struct HirRecordType, type);
        return &mirgen_record_type(ctx, derived)->type->type;
    }

    case HIR_TYPE_VECTOR: {
        auto derived = container_of(type, struct HirVectorType, type);
        return mirgen_vector_type(ctx, derived);
    }

    case HIR_TYPE_VOID:
        return nullptr;
    }
}

static struct MirAbiType mirgen_result_type(struct Mirgen *ctx, struct ArgEntry *entry)
{
    struct ArgInfo *abi = &entry->info;
    switch (abi->kind) {
    case Direct: {
        struct HirType *coercion = abi->coercion ? abi->coercion : entry->type;
        return mir_abi_type(mirgen_type(ctx, coercion));
    }

    case Extend: {
        struct MirType *type = mirgen_type(ctx, abi->coercion);
        return abi->SignExt ? mir_abi_type_sext(type) : mir_abi_type_uext(type);
    }

    case Indirect:
    case Ignore:
        return mir_abi_type(nullptr);
    }
}

static struct HirRecordType *argument_expansion(struct ArgEntry *entry)
{
    struct ArgInfo *abi = &entry->info;
    struct HirType *type = entry->type;

    if (abi->coercion == nullptr || abi->coercion == type)
        return nullptr;

    if (!hir_type_is_record(abi->coercion))
        return nullptr;

    return container_of(abi->coercion, struct HirRecordType, type);
}

static size_t argument_num_params(struct ArgEntry *entry)
{
    if (entry->info.kind == Ignore)
        return 0;

    if (entry->info.kind == Direct) {
        struct HirRecordType *expansion = argument_expansion(entry);
        if (expansion)
            return list_count_nodes(&expansion->fields);
    }

    return 1;
}

static size_t argument_types(struct Mirgen *ctx, struct ArgEntry *entry, struct MirAbiType params[])
{
    struct ArgInfo *abi = &entry->info;
    switch (abi->kind) {
    case Direct: {
        struct HirRecordType *expansion = argument_expansion(entry);
        if (!expansion) {
            struct HirType *coercion = abi->coercion ? abi->coercion : entry->type;
            params[0] = mir_abi_type(mirgen_type(ctx, coercion));
            return 1;
        }

        size_t index = 0;

        struct HirFieldInfo *it;
        list_for_each_entry (it, &expansion->fields, node) {
            params[index++] = mir_abi_type(mirgen_type(ctx, it->type));
        }

        return index;
    }

    case Extend: {
        struct MirType *type = mirgen_type(ctx, abi->coercion);
        params[0] = abi->SignExt ? mir_abi_type_sext(type) : mir_abi_type_uext(type);
        return 1;
    }

    case Indirect:
        if (abi->IndirectByVal) {
            params[0] = mir_abi_type_byval(mirgen_type(ctx, entry->type));
        } else {
            params[0] = mir_abi_type(mir_type_ptr());
        }

        return 1;

    case Ignore:
        return 0;
    }
}

static struct MirFunctionType *mirgen_function_type(struct Mirgen *ctx, struct FunctionInfo *info, bool variadic)
{
    size_t count = info->result.info.kind == Indirect;
    for (size_t i = 0; i < info->num_required; i++) {
        count += argument_num_params(&info->args[i]);
    }

    size_t index = 0;
    struct MirAbiType *params = arena_bump(&ctx->arena, count * sizeof(struct MirAbiType));

    if (info->result.info.kind == Indirect) {
        params[index++] = mir_abi_type_sret(mirgen_type(ctx, info->result.type));
    }

    for (size_t i = 0; i < info->num_required; i++) {
        index += argument_types(ctx, &info->args[i], params + index);
    }

    struct MirAbiType result = mirgen_result_type(ctx, &info->result);
    return mir_type_function(ctx->module, result, params, count, variadic);
}

struct MirType *mirgen_type(struct Mirgen *ctx, struct HirType *type)
{
    if (hir_type_is_bool(type))
        return mir_type_i1();

    if (hir_type_is_integer(type))
        return mirgen_integer_type(ctx, type->size);

    if (hir_type_is_vector(type)) {
        auto vector = container_of(type, struct HirVectorType, type);
        if (hir_type_is_bool(vector->elem))
            return &mir_type_vector(ctx->module, mir_type_i1(), vector->count)->type;
    }

    if (hir_type_is_function(type)) {
        auto derived = container_of(type, struct HirFunctionType, type);
        struct FunctionInfo *info =
            abi_function_info(ctx->source, derived->result, derived->params, derived->count, derived->count);
        return &mirgen_function_type(ctx, info, derived->variadic)->type;
    }

    if (hir_type_is_pointer(type)) {
        auto derived = container_of(type, struct HirPointerType, type);
        if (hir_type_is_function(derived->pointee))
            return mirgen_type(ctx, derived->pointee);
    }

    return mirgen_memory_type(ctx, type);
}

static struct MirValue *mirgen_zero(struct Mirgen *ctx, struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_PTR:
    case MIR_TYPE_FUNCTION:
        return mir_emit_integer(ctx->module, type, u64_to_mpi(0));

    case MIR_TYPE_F16:
        return mir_emit_float(ctx->module, type, f64_to_mpf(0.0, mpf_f16));

    case MIR_TYPE_F32:
        return mir_emit_float(ctx->module, type, f64_to_mpf(0.0, mpf_f32));

    case MIR_TYPE_F64:
        return mir_emit_float(ctx->module, type, f64_to_mpf(0.0, mpf_f64));

    case MIR_TYPE_F80:
        return mir_emit_float(ctx->module, type, f64_to_mpf(0.0, mpf_f80));

    case MIR_TYPE_F128:
        return mir_emit_float(ctx->module, type, f64_to_mpf(0.0, mpf_f128));

    case MIR_TYPE_INTEGER: {
        auto derived = container_of(type, struct MirIntegerType, type);
        return mir_emit_integer(ctx->module, type, mpi_umin_new(derived->size));
    }

    case MIR_TYPE_ARRAY: {
        auto derived = container_of(type, struct MirArrayType, type);
        struct MirValue *elem = mirgen_zero(ctx, derived->elem);
        struct MirValue **elems = arena_bump(&ctx->arena, derived->count * sizeof(struct MirValue *));

        for (size_t i = 0; i < derived->count; i++) {
            elems[i] = elem;
        }

        return mir_emit_array(ctx->module, derived, elems);
    }

    case MIR_TYPE_STRUCT: {
        auto derived = container_of(type, struct MirStructType, type);
        struct MirValue **fields = arena_bump(&ctx->arena, derived->count * sizeof(struct MirValue *));

        for (size_t i = 0; i < derived->count; i++) {
            fields[i] = mirgen_zero(ctx, derived->fields[i]);
        }

        return mir_emit_struct(ctx->module, derived, fields);
    }

    case MIR_TYPE_VECTOR: {
        auto derived = container_of(type, struct MirVectorType, type);
        struct MirValue *elem = mirgen_zero(ctx, derived->elem);
        struct MirValue **elems = arena_bump(&ctx->arena, derived->count * sizeof(struct MirValue *));

        for (size_t i = 0; i < derived->count; i++) {
            elems[i] = elem;
        }

        return mir_emit_vector(ctx->module, derived, elems);
    }
    }
}

static struct MirValue *mirgen_constant(struct Mirgen *ctx, struct HirValue *value);

static struct mpi mir_integer_constant(struct MirValue *value)
{
    assert(value->kind == MIR_VALUE_INTEGER);
    return container_of(value, struct MirIntegerValue, value)->number;
}

static struct MirValue *mirgen_storage_constant(struct Mirgen *ctx, struct HirType *type, struct HirValue *value)
{
    if (value->kind == HIR_VALUE_POISON)
        return mir_emit_poison(ctx->module, mirgen_memory_type(ctx, type));

    if (value->kind == HIR_VALUE_UNDEF)
        return mir_emit_undef(ctx->module, mirgen_memory_type(ctx, type));

    struct MirValue *constant = mirgen_constant(ctx, value);
    if (hir_type_is_bool(type))
        return mir_emit_integer(ctx->module, mir_type_i8(), mir_integer_constant(constant));

    if (integer_has_padding(type)) {
        u64 size = integer_memory_size(type);
        struct mpi number = mir_integer_constant(constant);

        if (hir_type_signed(type)) {
            number = mpi_sextend(number, size);
        } else {
            number = mpi_uextend(number, size);
        }

        return mir_emit_integer(ctx->module, mirgen_memory_type(ctx, type), number);
    }

    return constant;
}

static struct MirValue *mirgen_array_constant(struct Mirgen *ctx, struct HirArrayValue *value)
{
    auto type = container_of(value->type, struct HirArrayType, type);

    size_t count = value->count;
    size_t num_elems = type->count;

    struct MirValue **values = arena_bump(&ctx->arena, count * sizeof(struct MirValue *));
    for (size_t i = 0; i < count; i++) {
        values[i] = mirgen_storage_constant(ctx, type->elem, value->elems[i]);
    }

    size_t num_nonzero = count;
    while (num_nonzero > 0 && mir_value_is_zero(values[num_nonzero - 1])) {
        num_nonzero--;
    }

    if (num_nonzero == 0)
        return mirgen_zero(ctx, mirgen_type(ctx, value->type));

    struct MirType *common = values[0]->type;
    for (size_t i = 1; i < count; i++) {
        if (!mir_type_equal(common, values[i]->type)) {
            common = nullptr;
            break;
        }
    }

    u64 num_trailing = num_elems - num_nonzero;
    if (num_trailing >= 8) {
        if (common && num_nonzero >= 8) {
            struct MirArrayType *leading = mir_type_array(ctx->module, common, num_nonzero);
            struct MirArrayType *trailing = mir_type_array(ctx->module, common, num_trailing);

            struct MirType *types[2] = {
                &leading->type,
                &trailing->type,
            };

            struct MirValue *fields[2] = {
                mir_emit_array(ctx->module, leading, values),
                mirgen_zero(ctx, &trailing->type),
            };

            struct MirStructType *struct_ty = mir_type_struct(ctx->module, types, 2, true);
            return mir_emit_struct(ctx->module, struct_ty, fields);
        }

        size_t num_fields = num_nonzero + 1;
        struct MirType **types = arena_bump(&ctx->arena, num_fields * sizeof(struct MirType *));
        struct MirValue **fields = arena_bump(&ctx->arena, num_fields * sizeof(struct MirValue *));

        for (size_t i = 0; i < num_nonzero; i++) {
            types[i] = values[i]->type;
            fields[i] = values[i];
        }

        struct MirType *elem = common ?: mirgen_memory_type(ctx, type->elem);
        struct MirArrayType *trailing = mir_type_array(ctx->module, elem, num_trailing);
        types[num_fields - 1] = &trailing->type;
        fields[num_fields - 1] = mirgen_zero(ctx, &trailing->type);

        struct MirStructType *struct_ty = mir_type_struct(ctx->module, types, num_fields, true);
        return mir_emit_struct(ctx->module, struct_ty, fields);
    }

    struct MirValue **new = values;
    if (count < num_elems) {
        struct MirValue *filler = mirgen_zero(ctx, mirgen_memory_type(ctx, type->elem));
        if (common && !mir_type_equal(common, filler->type)) {
            common = nullptr;
        }

        new = arena_bump(&ctx->arena, num_elems * sizeof(struct MirValue *));
        for (size_t i = 0; i < num_elems; i++) {
            new[i] = i < count ? values[i] : filler;
        }
    }

    if (common) {
        struct MirArrayType *array_ty = mir_type_array(ctx->module, common, num_elems);
        return mir_emit_array(ctx->module, array_ty, new);
    }

    struct MirType **types = arena_bump(&ctx->arena, num_elems * sizeof(struct MirType *));
    for (size_t i = 0; i < num_elems; i++) {
        types[i] = new[i]->type;
    }

    struct MirStructType *struct_ty = mir_type_struct(ctx->module, types, num_elems, true);
    return mir_emit_struct(ctx->module, struct_ty, new);
}

static void struct_constant_add_padding(struct Mirgen *ctx, struct MirType *types[], struct MirValue *values[],
                                        size_t *index, u64 size)
{
    if (size == 0)
        return;

    struct MirType *type = mirgen_padding_type(ctx, size);
    types[*index] = type;
    values[(*index)++] = mirgen_zero(ctx, type);
}

static struct MirValue *mirgen_union_constant(struct Mirgen *ctx, struct HirUnionValue *value)
{
    struct HirValue *member = value->member;
    struct MirValue *fields[2] = {mirgen_storage_constant(ctx, member->type, member)};

    u64 record_size = hir_type_sizeof(value->type);
    u64 field_size = mir_type_sizeof(fields[0]->type);

    size_t num_fields = 1;
    struct MirType *types[2] = {fields[0]->type};
    struct_constant_add_padding(ctx, types, fields, &num_fields, max(record_size, field_size) - field_size);

    struct MirStructType *struct_ty = mir_type_struct(ctx->module, types, num_fields, false);
    return mir_emit_struct(ctx->module, struct_ty, fields);
}

static struct MirValue *mirgen_struct_constant(struct Mirgen *ctx, struct HirStructValue *value)
{
    auto record = container_of(value->type, struct HirRecordType, type);

    struct MirgenRecord *layout = mirgen_record_type(ctx, record);
    struct MirStructType *struct_ty = layout->type;

    size_t num_fields = struct_ty->count;
    struct MirValue **values = arena_bump(&ctx->arena, num_fields * sizeof(struct MirValue *));

    for (size_t i = 0; i < num_fields; i++) {
        values[i] = mirgen_zero(ctx, struct_ty->fields[i]);
    }

    size_t hir_index = 0;

    struct HirFieldInfo *it;
    list_for_each_entry (it, &record->fields, node) {
        size_t mir_index = layout->indexes[hir_index];
        struct HirValue *field = value->fields[hir_index++];

        if (!it->IsBitField) {
            values[mir_index] = mirgen_storage_constant(ctx, it->type, field);
            continue;
        }

        if (field->kind == HIR_VALUE_POISON || field->kind == HIR_VALUE_UNDEF)
            continue;

        struct BitFieldStorage storage = hir_bitfield_storage(record, it);
        auto storage_type = container_of(struct_ty->fields[mir_index], struct MirIntegerType, type);

        struct mpi number = mir_integer_constant(mirgen_constant(ctx, field));
        number = mpi_uextend(mpi_ireduce(number, it->size), storage_type->size);
        number = mpi_ishl_imm_u(number, it->offset - storage.offset);
        number = mpi_bor(mir_integer_constant(values[mir_index]), number);
        values[mir_index] = mir_emit_integer(ctx->module, &storage_type->type, number);
    }

    size_t mir_index = 0;
    size_t capacity = num_fields * 2 + 1;

    struct MirType **constant_types = arena_bump(&ctx->arena, capacity * sizeof(struct MirType *));
    struct MirValue **constant_values = arena_bump(&ctx->arena, capacity * sizeof(struct MirValue *));

    u64 offset = 0;
    for (size_t i = 0; i < num_fields; i++) {
        struct MirType *field_type = struct_ty->fields[i];

        u64 field_offset = offset;
        if (!struct_ty->packed) {
            field_offset = ALIGN(offset, mir_type_alignof(field_type));
        }

        struct_constant_add_padding(ctx, constant_types, constant_values, &mir_index, field_offset - offset);
        constant_types[mir_index] = values[i]->type;
        constant_values[mir_index++] = values[i];
        offset = field_offset + mir_type_sizeof(field_type);
    }

    struct_constant_add_padding(ctx, constant_types, constant_values, &mir_index,
                                mir_type_sizeof(&struct_ty->type) - offset);

    struct_ty = mir_type_struct(ctx->module, constant_types, mir_index, struct_ty->packed);
    return mir_emit_struct(ctx->module, struct_ty, constant_values);
}

static struct MirValue *mirgen_constant(struct Mirgen *ctx, struct HirValue *value)
{
    switch (value->kind) {
    case HIR_VALUE_POISON:
        return mir_emit_poison(ctx->module, mirgen_type(ctx, value->type));

    case HIR_VALUE_UNDEF:
        return mir_emit_undef(ctx->module, mirgen_type(ctx, value->type));

    case HIR_VALUE_ZERO:
        return mirgen_zero(ctx, mirgen_type(ctx, value->type));

    case HIR_VALUE_FLOAT: {
        auto derived = container_of(value, struct HirFloatValue, value);
        return mir_emit_float(ctx->module, mirgen_type(ctx, value->type), derived->number);
    }

    case HIR_VALUE_INTEGER: {
        auto derived = container_of(value, struct HirIntegerValue, value);
        return mir_emit_integer(ctx->module, mirgen_type(ctx, value->type), derived->number);
    }

    case HIR_VALUE_COMPLEX: {
        auto derived = container_of(value, struct HirComplexValue, value);
        auto type = container_of(mirgen_type(ctx, value->type), struct MirStructType, type);

        struct MirValue *fields[] = {
            mirgen_constant(ctx, derived->real),
            mirgen_constant(ctx, derived->imag),
        };

        return mir_emit_struct(ctx->module, type, fields);
    }

    case HIR_VALUE_ARRAY: {
        auto derived = container_of(value, struct HirArrayValue, value);
        return mirgen_array_constant(ctx, derived);
    }

    case HIR_VALUE_STRUCT: {
        auto derived = container_of(value, struct HirStructValue, value);
        return mirgen_struct_constant(ctx, derived);
    }

    case HIR_VALUE_UNION: {
        auto derived = container_of(value, struct HirUnionValue, value);
        return mirgen_union_constant(ctx, derived);
    }

    case HIR_VALUE_VECTOR: {
        auto derived = container_of(value, struct HirVectorValue, value);
        auto type = container_of(mirgen_type(ctx, value->type), struct MirVectorType, type);

        struct MirValue **elems = arena_bump(&ctx->arena, type->count * sizeof(struct MirValue *));
        for (u32 i = 0; i < type->count; i++) {
            elems[i] = mirgen_constant(ctx, derived->elems[i]);
        }

        return mir_emit_vector(ctx->module, type, elems);
    }

    case HIR_VALUE_GLOBAL: {
        auto derived = container_of(value, struct HirGlobalValue, value);
        return mir_emit_global(ctx->module, mirgen_get(ctx, derived->global), derived->offset);
    }

    case HIR_VALUE_FUNCTION: {
        auto derived = container_of(value, struct HirFunctionValue, value);
        return mir_emit_function(ctx->module, mirgen_get(ctx, derived->function));
    }

    case HIR_VALUE_RESULT:
    case HIR_VALUE_INST:
        unreachable();
    }
}

struct MirgenValue *mirgen_value_new(struct Mirgen *ctx, struct MirValue *value, struct HirType *type)
{
    struct MirgenValue *new = arena_bump(&ctx->arena, sizeof *new);
    new->type = type;
    new->real = value;
    new->imag = nullptr;
    return new;
}

static struct MirgenValue *mirgen_complex_new(struct Mirgen *ctx, struct MirValue *real, struct MirValue *imag,
                                              struct HirType *type)
{
    struct MirgenValue *new = mirgen_value_new(ctx, real, type);
    new->imag = imag;
    return new;
}

static struct MirgenValue *mirgen_value(struct Mirgen *ctx, struct HirValue *value)
{
    switch (value->kind) {
    case HIR_VALUE_POISON:
        if (hir_type_is_complex(value->type)) {
            auto complex = container_of(value->type, struct HirComplexType, type);
            struct MirValue *poison = mir_emit_poison(ctx->module, mirgen_type(ctx, complex->elem));
            return mirgen_complex_new(ctx, poison, poison, value->type);
        }
        break;

    case HIR_VALUE_UNDEF:
        if (hir_type_is_complex(value->type)) {
            auto complex = container_of(value->type, struct HirComplexType, type);
            struct MirValue *undef = mir_emit_undef(ctx->module, mirgen_type(ctx, complex->elem));
            return mirgen_complex_new(ctx, undef, undef, value->type);
        }
        break;

    case HIR_VALUE_COMPLEX: {
        auto derived = container_of(value, struct HirComplexValue, value);
        struct MirgenValue *real = mirgen_value(ctx, derived->real);
        struct MirgenValue *imag = mirgen_value(ctx, derived->imag);
        return mirgen_complex_new(ctx, real->real, imag->real, value->type);
    }

    case HIR_VALUE_RESULT:
        return ctx->result;

    case HIR_VALUE_INST: {
        auto derived = container_of(value, struct HirInstValue, value);
        return mirgen_result(ctx, derived->inst, derived->index);
    }

    default:
        break;
    }

    return mirgen_value_new(ctx, mirgen_constant(ctx, value), value->type);
}

static struct MirValue *mirgen_scalar(struct Mirgen *ctx, struct HirValue *value)
{
    return mirgen_value(ctx, value)->real;
}

static struct MirValue *mirgen_record(struct Mirgen *ctx, struct MirgenValue *value)
{
    if (!value->imag)
        return value->real;

    struct MirValue *record = mir_emit_poison(ctx->module, mirgen_type(ctx, value->type));
    record = mir_emit_insert_member(&ctx->builder, record, value->real, 0);
    return mir_emit_insert_member(&ctx->builder, record, value->imag, 1);
}

struct MirgenValue *mirgen_alloca(struct Mirgen *ctx, struct HirType *type)
{
    struct MirValue *addr = mir_emit_alloca(&ctx->builder, mirgen_memory_type(ctx, type), type->alignment);
    return mirgen_value_new(ctx, addr, hir_type_pointer(ctx->source, type));
}

void mirgen_memcpy(struct Mirgen *ctx, struct MirgenValue *dst, struct MirgenValue *src, u64 size)
{
    u64 dst_alignment = hir_type_pointee(dst->type)->alignment;
    u64 src_alignment = hir_type_pointee(src->type)->alignment;
    struct MirValue *len = mir_emit_integer(ctx->module, mir_type_i64(), u64_to_mpi(size));
    mir_emit_memcpy(&ctx->builder, dst->real, dst_alignment, src->real, src_alignment, len);
}

static struct MirValue *mirgen_member_ptr(struct Mirgen *ctx, struct MirType *type, struct MirValue *addr, size_t index)
{
    struct MirValue *indices[] = {
        mir_emit_integer(ctx->module, mir_type_i32(), u64_to_mpi(0)),
        mir_emit_integer(ctx->module, mir_type_i32(), u64_to_mpi(index)),
    };

    return mir_emit_getelementptr(&ctx->builder, type, addr, indices, 2);
}

static struct MirgenValue *mirgen_complex_ptr(struct Mirgen *ctx, struct MirgenValue *addr, size_t index)
{
    struct HirType *pointee = hir_type_pointee(addr->type);
    auto complex = container_of(pointee, struct HirComplexType, type);

    struct MirValue *part = mirgen_member_ptr(ctx, mirgen_type(ctx, pointee), addr->real, index);
    return mirgen_value_new(ctx, part, hir_type_pointer(ctx->source, complex->elem));
}

static struct MirgenValue *mirgen_addr_offset(struct Mirgen *ctx, struct MirgenValue *addr, u64 offset)
{
    if (offset == 0)
        return addr;

    struct MirValue *index = mir_emit_integer(ctx->module, mir_type_i64(), u64_to_mpi(offset));
    struct MirValue *result = mir_emit_ptradd(&ctx->builder, addr->real, index);
    return mirgen_value_new(ctx, result, addr->type);
}

struct MirgenValue *mirgen_bitcast(struct Mirgen *ctx, struct MirgenValue *value, struct HirType *type)
{
    struct MirValue *result = mir_emit_bitcast(&ctx->builder, value->real, mirgen_type(ctx, type));
    return mirgen_value_new(ctx, result, type);
}

static struct MirValue *bool_vector_from_memory(struct Mirgen *ctx, struct MirValue *value, struct HirVectorType *type)
{
    u32 size = max(type->count, u32(8));
    struct MirType *padded = &mir_type_vector(ctx->module, mir_type_i1(), size)->type;
    value = mir_emit_bitcast(&ctx->builder, value, padded);

    if (size == type->count)
        return value;

    s32 mask[] = {0, 1, 2, 3, 4, 5, 6, 7};
    struct MirValue *poison = mir_emit_poison(ctx->module, padded);
    return mir_emit_shuffle_vector(&ctx->builder, value, poison, mask, type->count);
}

static struct MirValue *bool_vector_to_memory(struct Mirgen *ctx, struct MirValue *value, struct HirVectorType *type)
{
    u32 size = max(type->count, u32(8));
    if (size != type->count) {
        s32 mask[] = {0, 1, 2, 3, 4, 5, 6, 7};
        for (u32 i = type->count; i < size; i++) {
            mask[i] = -1;
        }

        struct MirValue *poison = mir_emit_poison(ctx->module, mirgen_type(ctx, &type->type));
        value = mir_emit_shuffle_vector(&ctx->builder, value, poison, mask, size);
    }

    return mir_emit_bitcast(&ctx->builder, value, mirgen_memory_type(ctx, &type->type));
}

static struct MirValue *integer_from_memory(struct Mirgen *ctx, struct MirValue *value, struct HirType *type)
{
    if (type->size == 1)
        return mir_emit_icmp_ne_imm(&ctx->builder, value, u64_to_mpi(0));

    return mir_emit_ireduce(&ctx->builder, value, mirgen_type(ctx, type));
}

static struct MirgenValue *mirgen_load_type(struct Mirgen *ctx, struct MirgenValue *addr, struct HirType *type,
                                            enum MirAtomicOrdering ordering)
{
    u64 alignment = hir_type_pointee(addr->type)->alignment;
    struct MirType *mir_type = hir_type_is_pointer(type) ? mirgen_type(ctx, type) : mirgen_memory_type(ctx, type);
    struct MirValue *value = mir_emit_load(&ctx->builder, mir_type, addr->real, alignment);

    if (ordering != MIR_ATOMIC_NONE)
        mir_set_ordering(mir_emit_inst(value), ordering);

    if (hir_type_is_bool(type) || integer_has_padding(type)) {
        value = integer_from_memory(ctx, value, type);
    }

    if (hir_type_is_vector(type)) {
        auto vector = container_of(type, struct HirVectorType, type);
        if (hir_type_is_bool(vector->elem)) {
            value = bool_vector_from_memory(ctx, value, vector);
        }
    }

    return mirgen_value_new(ctx, value, type);
}

static struct MirgenValue *mirgen_load_ordered(struct Mirgen *ctx, struct MirgenValue *addr,
                                               enum MirAtomicOrdering ordering)
{
    struct HirType *type = hir_type_pointee(addr->type);
    if (hir_type_is_complex(type)) {
        struct MirgenValue *real = mirgen_load_ordered(ctx, mirgen_complex_ptr(ctx, addr, 0), ordering);
        struct MirgenValue *imag = mirgen_load_ordered(ctx, mirgen_complex_ptr(ctx, addr, 1), ordering);
        return mirgen_complex_new(ctx, real->real, imag->real, type);
    }

    return mirgen_load_type(ctx, addr, type, ordering);
}

struct MirgenValue *mirgen_load(struct Mirgen *ctx, struct MirgenValue *addr)
{
    return mirgen_load_ordered(ctx, addr, MIR_ATOMIC_NONE);
}

static struct MirInst *mirgen_store_value(struct Mirgen *ctx, struct MirgenValue *addr, struct MirgenValue *value)
{
    struct MirValue *src = value->real;

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (hir_type_is_bool(pointee)) {
        src = mir_emit_uextend(&ctx->builder, src, mir_type_i8());
    }

    if (integer_has_padding(pointee) && value->type->size == pointee->size) {
        struct MirType *memory = mirgen_memory_type(ctx, pointee);
        if (hir_type_signed(pointee)) {
            src = mir_emit_sextend(&ctx->builder, src, memory);
        } else {
            src = mir_emit_uextend(&ctx->builder, src, memory);
        }
    }

    if (hir_type_is_vector(value->type)) {
        auto vector = container_of(value->type, struct HirVectorType, type);
        if (hir_type_is_bool(vector->elem)) {
            src = bool_vector_to_memory(ctx, src, vector);
        }
    }

    return mir_emit_store(&ctx->builder, addr->real, src, pointee->alignment);
}

struct MirInst *mirgen_store(struct Mirgen *ctx, struct MirgenValue *addr, struct MirgenValue *value)
{
    if (!value->imag)
        return mirgen_store_value(ctx, addr, value);

    struct HirType *elem = container_of(value->type, struct HirComplexType, type)->elem;
    struct MirgenValue *real_ptr = mirgen_complex_ptr(ctx, addr, 0);
    struct MirgenValue *imag_ptr = mirgen_complex_ptr(ctx, addr, 1);
    mirgen_store_value(ctx, real_ptr, mirgen_value_new(ctx, value->real, elem));
    return mirgen_store_value(ctx, imag_ptr, mirgen_value_new(ctx, value->imag, elem));
}

static bool hir_type_is_vec3(struct HirType *type)
{
    if (!hir_type_is_vector(type))
        return false;

    auto vector = container_of(type, struct HirVectorType, type);
    return vector->count == 3 && !hir_type_is_bool(vector->elem);
}

static struct MirgenValue *mirgen_vec3_ptr(struct Mirgen *ctx, struct MirgenValue *addr)
{
    auto vector = container_of(hir_type_pointee(addr->type), struct HirVectorType, type);
    struct HirType *memory = hir_type_vector(ctx->source, vector->elem, 4);
    return mirgen_bitcast(ctx, addr, hir_type_pointer(ctx->source, memory));
}

static struct MirgenValue *mirgen_load_scalar(struct Mirgen *ctx, struct MirgenValue *addr)
{
    struct HirType *type = hir_type_pointee(addr->type);
    if (!hir_type_is_vec3(type))
        return mirgen_load(ctx, addr);

    struct MirValue *value = mirgen_load(ctx, mirgen_vec3_ptr(ctx, addr))->real;
    struct MirValue *poison = mir_emit_poison(ctx->module, value->type);
    value = mir_emit_shuffle_vector(&ctx->builder, value, poison, (s32[]){0, 1, 2}, 3);

    return mirgen_value_new(ctx, value, type);
}

static struct MirInst *mirgen_store_scalar(struct Mirgen *ctx, struct MirgenValue *addr, struct MirgenValue *value)
{
    if (!hir_type_is_vec3(value->type))
        return mirgen_store(ctx, addr, value);

    struct MirValue *undef = mir_emit_undef(ctx->module, value->real->type);
    struct MirValue *padded = mir_emit_shuffle_vector(&ctx->builder, value->real, undef, (s32[]){0, 1, 2, 3}, 4);

    addr = mirgen_vec3_ptr(ctx, addr);
    return mirgen_store(ctx, addr, mirgen_value_new(ctx, padded, hir_type_pointee(addr->type)));
}

static struct MirValue *mirgen_add(struct Mirgen *ctx, struct HirType *lane, struct MirValue *lhs, struct MirValue *rhs)
{
    if (hir_type_is_floating(lane))
        return mir_emit_fadd(&ctx->builder, lhs, rhs);

    return mir_emit_iadd(&ctx->builder, lhs, rhs);
}

static struct MirValue *mirgen_sub(struct Mirgen *ctx, struct HirType *lane, struct MirValue *lhs, struct MirValue *rhs)
{
    if (hir_type_is_floating(lane))
        return mir_emit_fsub(&ctx->builder, lhs, rhs);

    return mir_emit_isub(&ctx->builder, lhs, rhs);
}

static struct MirValue *mirgen_div(struct Mirgen *ctx, struct HirType *lane, struct MirValue *lhs, struct MirValue *rhs)
{
    if (hir_type_is_floating(lane))
        return mir_emit_fdiv(&ctx->builder, lhs, rhs);

    if (hir_type_signed(lane))
        return mir_emit_sdiv(&ctx->builder, lhs, rhs);

    return mir_emit_udiv(&ctx->builder, lhs, rhs);
}

static struct MirValue *mirgen_minus(struct Mirgen *ctx, struct HirType *lane, struct MirValue *value)
{
    if (hir_type_is_floating(lane))
        return mir_emit_fneg(&ctx->builder, value);

    return mir_emit_ineg(&ctx->builder, value);
}

static struct MirValue *mirgen_eq(struct Mirgen *ctx, struct HirType *lane, struct MirValue *lhs, struct MirValue *rhs)
{
    if (hir_type_is_floating(lane))
        return mir_emit_fcmp_oeq(&ctx->builder, lhs, rhs);

    return mir_emit_icmp_eq(&ctx->builder, lhs, rhs);
}

static struct MirValue *mirgen_ne(struct Mirgen *ctx, struct HirType *lane, struct MirValue *lhs, struct MirValue *rhs)
{
    if (hir_type_is_floating(lane))
        return mir_emit_fcmp_une(&ctx->builder, lhs, rhs);

    return mir_emit_icmp_ne(&ctx->builder, lhs, rhs);
}

static struct MirValue *mirgen_int_to_bool(struct Mirgen *ctx, struct MirValue *value)
{
    struct MirInst *inst = mir_emit_inst(value);
    if (inst && inst->kind == MIR_INST_UEXTEND) {
        struct MirValue *operand = mir_get_operand(inst, 0);
        if (operand->type == mir_type_i1()) {
            if (value->num_uses == 0)
                mir_builder_unlink(&ctx->builder, ctx->builder.current, inst);

            return operand;
        }
    }

    return mir_emit_icmp_ne_imm(&ctx->builder, value, u64_to_mpi(0));
}

static struct MirValue *mirgen_integral(struct Mirgen *ctx, struct MirgenValue *value, struct HirType *type)
{
    struct HirType *src = hir_type_scalar(value->type);
    struct HirType *dst = hir_type_scalar(type);

    if (src->size == dst->size)
        return value->real;

    struct MirType *mir_type = mirgen_type(ctx, type);
    if (src->size > dst->size)
        return mir_emit_ireduce(&ctx->builder, value->real, mir_type);

    if (hir_type_signed(src))
        return mir_emit_sextend(&ctx->builder, value->real, mir_type);

    return mir_emit_uextend(&ctx->builder, value->real, mir_type);
}

static struct MirValue *mirgen_floating(struct Mirgen *ctx, struct MirgenValue *value, struct HirType *type)
{
    struct HirType *src = hir_type_scalar(value->type);
    struct HirType *dst = hir_type_scalar(type);

    if (src->size == dst->size)
        return value->real;

    struct MirType *mir_type = mirgen_type(ctx, type);
    if (src->size > dst->size)
        return mir_emit_fdemote(&ctx->builder, value->real, mir_type);

    return mir_emit_fpromote(&ctx->builder, value->real, mir_type);
}

static struct MirValue *mirgen_int_to_float(struct Mirgen *ctx, struct MirgenValue *value, struct HirType *type)
{
    struct MirType *mir_type = mirgen_type(ctx, type);
    struct HirType *src = hir_type_scalar(value->type);

    if (hir_type_signed(src))
        return mir_emit_fcvt_from_sint(&ctx->builder, value->real, mir_type);

    return mir_emit_fcvt_from_uint(&ctx->builder, value->real, mir_type);
}

static struct MirValue *mirgen_float_to_int(struct Mirgen *ctx, struct MirgenValue *value, struct HirType *type)
{
    struct MirType *mir_type = mirgen_type(ctx, type);
    struct HirType *dst = hir_type_scalar(type);

    if (hir_type_signed(dst))
        return mir_emit_fcvt_to_sint(&ctx->builder, value->real, mir_type);

    return mir_emit_fcvt_to_uint(&ctx->builder, value->real, mir_type);
}

static struct MirValue *mirgen_int_to_ptr(struct Mirgen *ctx, struct MirgenValue *value, struct HirType *type)
{
    struct HirType *intptr = hir_type_signed(value->type) ? hir_type_i64() : hir_type_u64();
    struct MirValue *addr = mir_emit_inttoptr(&ctx->builder, mirgen_integral(ctx, value, intptr));
    return mir_emit_bitcast(&ctx->builder, addr, mirgen_type(ctx, type));
}

static struct MirValue *coerce_int_or_ptr(struct Mirgen *ctx, struct MirgenValue *value, struct HirType *type)
{
    struct HirType *from = value->type;
    struct MirType *mir_type = mirgen_type(ctx, type);

    if (hir_type_is_bool(from) && hir_type_is_bool(type))
        return value->real;

    if (hir_type_is_integer(from) && hir_type_is_bool(type))
        return mirgen_int_to_bool(ctx, value->real);

    if (hir_type_is_bool_or_integer(from) && hir_type_is_integer(type)) {
        if (from->size < type->size)
            return mir_emit_uextend(&ctx->builder, value->real, mir_type);

        return mirgen_integral(ctx, value, type);
    }

    if (hir_type_is_integer(from) && hir_type_is_pointer(type))
        return mirgen_int_to_ptr(ctx, value, type);

    if (hir_type_is_pointer(from) && hir_type_is_bool(type))
        return mir_emit_icmp_ne_imm(&ctx->builder, value->real, u64_to_mpi(0));

    if (hir_type_is_pointer(from) && hir_type_is_integer(type))
        return mir_emit_ptrtoint(&ctx->builder, value->real, mir_type);

    assert(hir_type_is_pointer(from) && hir_type_is_pointer(type));
    return mir_emit_bitcast(&ctx->builder, value->real, mir_type);
}

static struct MirgenValue *coerce_struct_addr(struct Mirgen *ctx, struct MirgenValue *addr, u64 size)
{
    struct HirType *type = hir_type_pointee(addr->type);
    if (!hir_type_is_record(type))
        return addr;

    auto record_ty = container_of(type, struct HirRecordType, type);
    if (list_empty(&record_ty->fields))
        return addr;

    auto field = record_ty->IsUnion ? union_largest_field(record_ty)
                                    : list_first_entry(&record_ty->fields, struct HirFieldInfo, node);

    struct HirType *field_ty = field->type;
    u64 field_size = DIV_ROUND_UP(field_ty->size, 8);
    u64 record_size = DIV_ROUND_UP(record_ty->size, 8);

    if (field_size < size && field_size < record_size)
        return addr;

    struct MirValue *member = mirgen_member_ptr(ctx, mirgen_type(ctx, type), addr->real, 0);
    addr = mirgen_value_new(ctx, member, hir_type_pointer(ctx->source, field_ty));
    return coerce_struct_addr(ctx, addr, size);
}

static bool hir_type_is_int_or_ptr(struct HirType *type)
{
    return hir_type_is_bool_or_integer(type) || hir_type_is_pointer(type);
}

static struct MirValue *mirgen_coerced_load(struct Mirgen *ctx, struct MirgenValue *addr, struct ArgEntry *entry)
{
    struct ArgInfo *abi = &entry->info;
    struct HirType *type = entry->type;

    struct HirType *coercion = abi->coercion ? abi->coercion : type;
    if (type == coercion || abi->offset != 0) {
        addr = mirgen_addr_offset(ctx, addr, abi->offset);
        return mirgen_load_type(ctx, addr, coercion, MIR_ATOMIC_NONE)->real;
    }

    u64 src_size = hir_type_sizeof(type);
    u64 dst_size = hir_type_sizeof(coercion);

    if (hir_type_is_vector(type)) {
        src_size = mir_type_sizeof(mirgen_type(ctx, type));
    }

    if (hir_type_is_record(type)) {
        addr = coerce_struct_addr(ctx, addr, dst_size);
        type = hir_type_pointee(addr->type);
    }

    if (hir_type_is_int_or_ptr(type) && hir_type_is_int_or_ptr(coercion)) {
        struct HirType *pointee = hir_type_pointee(addr->type);
        if (integer_has_padding(pointee)) {
            u64 size = integer_memory_size(pointee);
            struct HirType *memory = hir_type_integer(ctx->source, size, pointee->alignment, false, false);
            addr = mirgen_bitcast(ctx, addr, hir_type_pointer(ctx->source, memory));
        }

        return coerce_int_or_ptr(ctx, mirgen_load(ctx, addr), coercion);
    }

    if (src_size < dst_size) {
        struct MirgenValue *tmp = mirgen_alloca(ctx, coercion);
        mirgen_memcpy(ctx, tmp, addr, src_size);
        addr = tmp;
    }

    return mirgen_load_type(ctx, addr, coercion, MIR_ATOMIC_NONE)->real;
}

static void mirgen_coerced_store(struct Mirgen *ctx, struct MirgenValue *dst, struct MirgenValue *value,
                                 struct ArgEntry *entry)
{
    struct ArgInfo *abi = &entry->info;
    struct HirType *type = entry->type;
    struct HirType *coercion = abi->coercion ? abi->coercion : type;

    u64 dst_size = hir_type_sizeof(type) - abi->offset;
    u64 src_size = hir_type_sizeof(coercion);

    if (abi->offset == 0 && type != coercion) {
        dst = coerce_struct_addr(ctx, dst, src_size);
    }

    if (src_size <= dst_size) {
        mirgen_store_value(ctx, mirgen_addr_offset(ctx, dst, abi->offset), value);
        return;
    }

    if (hir_type_is_bool_or_integer(coercion)) {
        struct HirType *narrow = hir_type_integer(ctx->source, dst_size * 8, type->alignment, false, false);
        value = mirgen_value_new(ctx, coerce_int_or_ptr(ctx, value, narrow), narrow);
        mirgen_store_value(ctx, mirgen_addr_offset(ctx, dst, abi->offset), value);
        return;
    }

    struct MirgenValue *tmp = mirgen_alloca(ctx, coercion);
    mirgen_store(ctx, tmp, value);
    mirgen_memcpy(ctx, dst, tmp, dst_size);
}

static struct MirgenValue *function_param_store(struct Mirgen *ctx, struct MirParamValue *param, struct ArgEntry *entry)
{
    struct HirType *type = entry->type;
    struct ArgInfo *abi = &entry->info;

    struct HirRecordType *expansion = argument_expansion(entry);
    if (expansion != nullptr) {
        size_t index = 0;
        struct MirgenValue *dst = mirgen_alloca(ctx, type);

        u64 dst_size = hir_type_sizeof(type) - abi->offset;
        u64 src_size = hir_type_sizeof(&expansion->type);

        bool use_temporary = src_size > dst_size;
        struct MirgenValue *record = use_temporary ? mirgen_alloca(ctx, &expansion->type) : dst;
        record = mirgen_bitcast(ctx, record, hir_type_pointer(ctx->source, &expansion->type));

        struct HirFieldInfo *it;
        list_for_each_entry (it, &expansion->fields, node) {
            struct MirgenValue *src = mirgen_value_new(ctx, &param->value, it->type);
            struct MirgenValue *field = mirgen_get_member(ctx, record, index++);
            mirgen_store(ctx, mirgen_addr_offset(ctx, field, use_temporary ? 0 : abi->offset), src);
            param = list_next_entry(param, node);
        }

        if (use_temporary)
            mirgen_memcpy(ctx, dst, record, dst_size);

        return hir_type_is_scalar(type) ? mirgen_load_scalar(ctx, dst) : dst;
    }

    switch (abi->kind) {
    case Direct: {
        struct HirType *coercion = abi->coercion ? abi->coercion : type;
        struct MirgenValue *src = mirgen_value_new(ctx, &param->value, coercion);
        struct MirgenValue *dst = mirgen_alloca(ctx, type);

        if (hir_type_is_vector(type) && coercion == type) {
            mirgen_store_scalar(ctx, dst, src);
            return dst;
        }

        mirgen_coerced_store(ctx, dst, src, entry);
        return coercion != type && hir_type_is_scalar(type) ? mirgen_load_scalar(ctx, dst) : dst;
    }

    case Extend: {
        struct MirgenValue *src = mirgen_value_new(ctx, &param->value, abi->coercion);
        struct MirgenValue *dst = mirgen_alloca(ctx, type);
        mirgen_store(ctx, dst, src);
        return dst;
    }

    case Indirect: {
        struct HirType *pointer = hir_type_pointer(ctx->source, type);
        struct MirgenValue *src = mirgen_value_new(ctx, &param->value, pointer);

        if (hir_type_is_vector(type))
            return mirgen_load_scalar(ctx, src);

        if (!abi->IndirectByVal) {
            struct MirgenValue *dst = mirgen_alloca(ctx, pointer);
            mirgen_store(ctx, dst, src);
        }

        return src;
    }

    case Ignore:
        return mirgen_alloca(ctx, type);
    }
}

static bool function_param_in_prolog(struct ArgEntry *entry)
{
    struct ArgInfo *abi = &entry->info;
    bool coerced = abi->kind == Direct && abi->coercion != nullptr && abi->coercion != entry->type;
    return coerced || (abi->kind == Indirect && hir_type_is_vector(entry->type));
}

static void function_prolog(struct Mirgen *ctx, struct MirgenValue *result[])
{
    struct FunctionInfo *info = ctx->abi;

    auto it = list_first_entry_or_null(&ctx->builder.function->params, struct MirParamValue, node);
    if (it && info->result.info.kind == Indirect) {
        it = list_next_entry(it, node);
    }

    for (size_t i = 0; i < info->num_args; i++) {
        struct ArgEntry *entry = &info->args[i];
        if (function_param_in_prolog(entry)) {
            result[i] = function_param_store(ctx, it, entry);
        }

        size_t count = argument_num_params(entry);
        while (count--) {
            it = list_next_entry(it, node);
        }
    }
}

static void function_params_decl(struct Mirgen *ctx, struct MirgenValue *result[])
{
    struct FunctionInfo *info = ctx->abi;

    auto it = list_first_entry_or_null(&ctx->builder.function->params, struct MirParamValue, node);
    if (it && info->result.info.kind == Indirect) {
        it = list_next_entry(it, node);
    }

    for (size_t i = 0; i < info->num_args; i++) {
        struct ArgEntry *entry = &info->args[i];
        if (!function_param_in_prolog(entry)) {
            result[i] = function_param_store(ctx, it, entry);
        } else if (hir_type_is_scalar(entry->type)) {
            struct MirgenValue *dst = mirgen_alloca(ctx, entry->type);
            mirgen_store_scalar(ctx, dst, result[i]);
            result[i] = dst;
        }

        size_t count = argument_num_params(entry);
        while (count--) {
            it = list_next_entry(it, node);
        }
    }
}

static void mirgen_emit_params(struct Mirgen *ctx, struct HirInst *inst)
{
    size_t count = ctx->abi->num_args;
    struct MirgenValue **params = arena_bump(&ctx->arena, count * sizeof(struct MirgenValue *));
    function_prolog(ctx, params);
    function_params_decl(ctx, params);

    for (size_t i = 0; i < count; i++) {
        mirgen_result_put(ctx, inst, i, params[i]);
    }
}

static struct MirgenValue *function_result_init(struct Mirgen *ctx)
{
    struct ArgEntry *entry = &ctx->abi->result;
    struct HirType *type = entry->type;

    if (entry->info.kind == Indirect) {
        auto param = list_first_entry(&ctx->builder.function->params, struct MirParamValue, node);
        return mirgen_value_new(ctx, &param->value, hir_type_pointer(ctx->source, type));
    }

    if (hir_type_is_void(type))
        return nullptr;

    if (hir_type_is_bool(type) || integer_has_padding(type)) {
        type = hir_type_integer(ctx->source, type->size, type->alignment, false, hir_type_signed(type));
    }

    return mirgen_alloca(ctx, type);
}

static struct MirValue *function_return_value(struct Mirgen *ctx)
{
    struct ArgEntry *entry = &ctx->abi->result;
    struct ArgInfo *abi = &entry->info;
    struct HirType *type = entry->type;

    if ((abi->coercion != nullptr && abi->coercion != type) || abi->offset != 0)
        return mirgen_coerced_load(ctx, ctx->result, entry);

    struct MirValue *alloca = ctx->result->real;
    struct MirBlock *current = ctx->builder.current;

    struct MirInst *last = list_last_entry_or_null(&current->insts, struct MirInst, node);
    if (last != nullptr && last->kind == MIR_INST_STORE) {
        auto store = container_of(last, struct StoreInst, inst);
        if (store->dst == alloca) {
            mir_builder_unlink(&ctx->builder, current, last);
            return store->src;
        }
    }

    return mir_emit_load(&ctx->builder, mirgen_type(ctx, type), alloca, type->alignment);
}

static void function_epilog(struct Mirgen *ctx)
{
    struct ArgEntry *entry = &ctx->abi->result;

    struct ArgInfo *abi = &entry->info;
    if (abi->kind == Ignore) {
        mir_emit_return(&ctx->builder, nullptr);
        return;
    }

    if (abi->kind == Indirect) {
        if (hir_type_is_complex(entry->type)) {
            struct MirgenValue *value = mirgen_load(ctx, ctx->result);
            mirgen_store(ctx, ctx->result, value);
        }

        if (hir_type_is_vector(entry->type)) {
            struct MirgenValue *value = mirgen_load_scalar(ctx, ctx->result);
            mirgen_store_scalar(ctx, ctx->result, value);
        }

        mir_emit_return(&ctx->builder, nullptr);
        return;
    }

    mir_emit_return(&ctx->builder, function_return_value(ctx));
}

static void function_return_block(struct Mirgen *ctx)
{
    struct MirBlock *bb_return = ctx->epilog;
    if (!list_empty(&bb_return->node)) {
        mir_builder_switch(&ctx->builder, bb_return);
        return;
    }

    if (list_empty(&bb_return->preds))
        return;

    if (list_is_singular(&bb_return->preds)) {
        auto pred = list_first_entry(&bb_return->preds, struct MirBlockPred, node);
        mir_builder_switch(&ctx->builder, pred->block);

        auto inst = list_last_entry(&pred->block->insts, struct MirInst, node);
        mir_builder_unlink(&ctx->builder, pred->block, inst);
        return;
    }

    mir_builder_append(&ctx->builder, bb_return);
}

static void function_end(struct Mirgen *ctx)
{
    function_return_block(ctx);

    if (ctx->builder.current != nullptr)
        function_epilog(ctx);

    struct MirValue *alloca = ctx->result ? ctx->result->real : nullptr;
    if (alloca != nullptr && mir_emit_inst(alloca) != nullptr && alloca->num_uses == 0) {
        auto block = list_first_entry(&ctx->builder.function->blocks, struct MirBlock, node);
        mir_builder_unlink(&ctx->builder, block, mir_emit_inst(alloca));
    }

    mir_builder_dispose(&ctx->builder);
}

static bool eval_integer_constant(struct MirValue *value, s64 *result)
{
    if (value->kind != MIR_VALUE_INTEGER)
        return false;

    *result = mpi_to_u64(mir_integer_constant(value));
    return true;
}

static bool eval_constant_global(struct MirValue *value, struct MirGlobal **global, s64 *offset)
{
    if (value->kind == MIR_VALUE_GLOBAL) {
        auto base = container_of(value, struct MirGlobalValue, value);
        *global = base->global;
        *offset = base->offset;
        return true;
    }

    struct MirInst *inst = mir_emit_inst(value);
    if (!inst || inst->kind != MIR_INST_GETELEMENTPTR)
        return false;

    auto gep = container_of(inst, struct GetElementPtrInst, inst);
    if (gep->type != mir_type_i8() || gep->count != 1)
        return false;

    s64 index;
    if (!eval_integer_constant(gep->indices[0], &index))
        return false;

    if (!eval_constant_global(gep->addr, global, offset))
        return false;

    *offset += index;
    return true;
}

static struct MirgenValue *mirgen_global_ptr(struct Mirgen *ctx, struct MirgenValue *addr, struct MirGlobal *global,
                                             s64 offset, struct HirType *type)
{
    struct MirInst *inst = mir_emit_inst(addr->real);
    if (inst && addr->real->num_uses == 0)
        mir_builder_unlink(&ctx->builder, ctx->builder.current, inst);

    struct HirType *pointer = hir_type_pointer(ctx->source, type);
    struct MirgenValue *base = mirgen_value_new(ctx, mir_emit_global(ctx->module, global, 0), pointer);
    return mirgen_addr_offset(ctx, base, offset);
}

struct MirgenValue *mirgen_get_element(struct Mirgen *ctx, struct MirgenValue *addr, struct MirValue *index)
{
    struct HirType *pointee = hir_type_pointee(addr->type);
    struct HirType *elem = container_of(pointee, struct HirArrayType, type)->elem;

    s64 value, offset;
    struct MirGlobal *global;

    if (eval_integer_constant(index, &value) && eval_constant_global(addr->real, &global, &offset))
        return mirgen_global_ptr(ctx, addr, global, offset + value * hir_type_sizeof(elem), elem);

    struct MirValue *indices[] = {
        mir_emit_integer(ctx->module, mir_type_i64(), u64_to_mpi(0)),
        index,
    };

    struct MirType *type = mirgen_type(ctx, pointee);
    struct MirValue *result = mir_emit_getelementptr(&ctx->builder, type, addr->real, indices, 2);
    return mirgen_value_new(ctx, result, hir_type_pointer(ctx->source, elem));
}

struct MirgenValue *mirgen_get_member(struct Mirgen *ctx, struct MirgenValue *addr, size_t index)
{
    auto record = container_of(hir_type_pointee(addr->type), struct HirRecordType, type);
    struct HirFieldInfo *field = hir_type_field_at(record, index);
    struct BitFieldInfo *bitfield = hir_type_bitfield(ctx->source, &record->type, index);
    struct HirType *type = bitfield ? bitfield->storage : field->type;

    if (record->IsUnion)
        return mirgen_value_new(ctx, addr->real, hir_type_pointer(ctx->source, type));

    u64 value = field->offset - (bitfield ? bitfield->offset : 0);

    s64 offset;
    struct MirGlobal *global;

    if (eval_constant_global(addr->real, &global, &offset))
        return mirgen_global_ptr(ctx, addr, global, offset + value / 8, type);

    struct MirgenRecord *layout = mirgen_record_type(ctx, record);
    size_t mir_index = layout->indexes[index];

    if (bitfield && mir_index == 0)
        return mirgen_value_new(ctx, addr->real, hir_type_pointer(ctx->source, type));

    struct MirValue *result = mirgen_member_ptr(ctx, &layout->type->type, addr->real, mir_index);
    return mirgen_value_new(ctx, result, hir_type_pointer(ctx->source, type));
}

static struct MirgenValue *mirgen_ptr_stride(struct Mirgen *ctx, struct MirgenValue *addr, struct MirValue *index)
{
    struct HirType *type = hir_type_pointee(addr->type);

    s64 value, offset;
    struct MirGlobal *global;

    if (eval_integer_constant(index, &value) && eval_constant_global(addr->real, &global, &offset))
        return mirgen_global_ptr(ctx, addr, global, offset + value * hir_type_sizeof(type), type);

    struct MirType *mir_type = mirgen_type(ctx, type);
    struct MirValue *result = mir_emit_getelementptr(&ctx->builder, mir_type, addr->real, &index, 1);
    return mirgen_value_new(ctx, result, addr->type);
}

static void call_store_record(struct Mirgen *ctx, struct MirgenValue *addr, struct MirValue *value,
                              struct HirRecordType *type)
{
    size_t index = 0;
    addr = mirgen_bitcast(ctx, addr, hir_type_pointer(ctx->source, &type->type));

    struct HirFieldInfo *it;
    list_for_each_entry (it, &type->fields, node) {
        struct MirgenValue *field = mirgen_get_member(ctx, addr, index);
        struct MirValue *member = mir_emit_extract_member(&ctx->builder, value, index++);
        mirgen_store(ctx, field, mirgen_value_new(ctx, member, it->type));
    }
}

static void call_store_result(struct Mirgen *ctx, struct MirgenValue *addr, struct MirgenValue *value,
                              struct ArgInfo *abi)
{
    struct HirType *type = hir_type_pointee(addr->type);
    struct HirType *coercion = abi->coercion ? abi->coercion : type;

    u64 size = hir_type_sizeof(type);
    if (hir_type_sizeof(coercion) > size) {
        struct MirgenValue *tmp = mirgen_alloca(ctx, coercion);
        mirgen_store_value(ctx, tmp, value);
        mirgen_memcpy(ctx, addr, tmp, size);
        return;
    }

    if (hir_type_is_record(coercion)) {
        auto record_ty = container_of(coercion, struct HirRecordType, type);
        call_store_record(ctx, addr, value->real, record_ty);
        return;
    }

    if (hir_type_is_record(type) && hir_type_is_vector(coercion)) {
        auto record_ty = container_of(type, struct HirRecordType, type);

        auto field = list_first_entry_or_null(&record_ty->fields, struct HirFieldInfo, node);
        if (field && hir_type_sizeof(field->type) == size) {
            mirgen_store_value(ctx, mirgen_get_member(ctx, addr, 0), value);
            return;
        }
    }

    mirgen_store_value(ctx, mirgen_addr_offset(ctx, addr, abi->offset), value);
}

static struct FunctionInfo *call_function_info(struct Mirgen *ctx, struct HirFunctionType *type,
                                               struct MirgenValue *args[], size_t num_args)
{
    struct HirType **types = arena_bump(&ctx->arena, num_args * sizeof(struct HirType *));
    for (size_t i = 0; i < num_args; i++) {
        types[i] = i < type->count ? type->params[i] : args[i]->type;
    }

    return abi_function_info(ctx->source, type->result, types, num_args, type->count);
}

static size_t call_argument(struct Mirgen *ctx, struct MirValue *result[], struct MirgenValue *value, bool hasLV,
                            struct ArgEntry *entry)
{
    struct HirType *type = value->type;

    struct MirgenValue *addr = nullptr;
    if (hir_type_is_aggregate(type)) {
        struct MirInst *load = mir_emit_inst(value->real);
        assert(load->kind == MIR_INST_LOAD && value->real->num_uses == 0);

        addr = mirgen_value_new(ctx, mir_get_operand(load, 0), hir_type_pointer(ctx->source, type));
        mir_builder_unlink(&ctx->builder, ctx->builder.current, load);
    }

    struct ArgInfo *abi = &entry->info;
    switch (abi->kind) {
    case Direct: {
        if (hir_type_is_complex(type)) {
            addr = mirgen_alloca(ctx, type);
            mirgen_store(ctx, addr, value);
        }

        if (hir_type_is_scalar(type) && abi->coercion != nullptr && abi->coercion != entry->type) {
            auto vector = container_of(type, struct HirVectorType, type);
            if (hir_type_is_vector(type) && hir_type_is_bool(vector->elem)) {
                u64 size = max(vector->count, u32(8));
                struct HirType *memory = hir_type_integer(ctx->source, size, vector->alignment, false, false);

                addr = mirgen_alloca(ctx, memory);
                mirgen_store_value(ctx, addr, value);

                if (hir_type_is_integer(abi->coercion)) {
                    result[0] = coerce_int_or_ptr(ctx, mirgen_load(ctx, addr), abi->coercion);
                } else {
                    result[0] = mirgen_load_type(ctx, addr, abi->coercion, MIR_ATOMIC_NONE)->real;
                }

                return 1;
            }

            addr = mirgen_alloca(ctx, type);
            mirgen_store_scalar(ctx, addr, value);
        }

        struct HirRecordType *expansion = argument_expansion(entry);
        if (expansion != nullptr) {
            u64 size = hir_type_sizeof(type);
            if (hir_type_sizeof(&expansion->type) > size) {
                struct MirgenValue *tmp = mirgen_alloca(ctx, &expansion->type);
                mirgen_memcpy(ctx, tmp, addr, size);
                addr = tmp;
            }

            size_t index = 0;
            addr = mirgen_bitcast(ctx, addr, hir_type_pointer(ctx->source, &expansion->type));

            struct HirFieldInfo *it;
            list_for_each_entry (it, &expansion->fields, node) {
                struct MirgenValue *field = mirgen_get_member(ctx, addr, index);
                result[index++] = mirgen_load(ctx, mirgen_addr_offset(ctx, field, abi->offset))->real;
            }

            return index;
        }

        if (abi->coercion != nullptr && abi->coercion != entry->type) {
            result[0] = mirgen_coerced_load(ctx, addr, entry);
        } else {
            result[0] = hir_type_is_aggregate(type) ? mirgen_load(ctx, addr)->real : value->real;
        }

        return 1;
    }

    case Extend:
        result[0] = value->real;
        return 1;

    case Indirect: {
        if (hir_type_is_aggregate(type) && (!hasLV || abi->IndirectByVal)) {
            result[0] = addr->real;
            return 1;
        }

        struct MirgenValue *dst = mirgen_alloca(ctx, type);
        if (hir_type_is_aggregate(type)) {
            mirgen_memcpy(ctx, dst, addr, hir_type_sizeof(type));
        } else {
            mirgen_store_scalar(ctx, dst, value);
        }

        result[0] = dst->real;
        return 1;
    }

    case Ignore:
        return 0;
    }
}

static struct MirgenValue *mirgen_call(struct Mirgen *ctx, struct HirFunctionType *type, struct MirValue *callee,
                                       struct MirgenValue *args[], const bool hasLV[], size_t count)
{
    struct FunctionInfo *info = call_function_info(ctx, type, args, count);
    struct MirFunctionType *mir_type = mirgen_function_type(ctx, info, type->variadic);
    callee = mir_emit_bitcast(&ctx->builder, callee, &mir_type->type);

    size_t num_varargs = 0;
    for (size_t i = info->num_required; i < info->num_args; i++) {
        num_varargs += argument_num_params(&info->args[i]);
    }

    struct ArgInfo *abi = &info->result.info;
    struct MirgenValue *sret = nullptr;

    if (abi->kind == Indirect) {
        sret = mirgen_alloca(ctx, type->result);
    }

    if (hir_type_is_aggregate(type->result) && abi->kind == Ignore)
        mirgen_alloca(ctx, type->result);

    size_t num_params = mir_type->count + num_varargs;
    struct MirValue **params = arena_bump(&ctx->arena, num_params * sizeof(struct MirValue *));

    size_t index = 0;
    if (sret) {
        params[index++] = sret->real;
    }

    for (size_t i = 0; i < info->num_args; i++) {
        index += call_argument(ctx, &params[index], args[i], hasLV[i], &info->args[i]);
    }

    size_t varargs_index = 0;
    struct MirAbiType *varargs = arena_bump(&ctx->arena, num_varargs * sizeof(struct MirAbiType));

    for (size_t i = info->num_required; i < info->num_args; i++) {
        varargs_index += argument_types(ctx, &info->args[i], varargs + varargs_index);
    }

    struct MirValue *result = mir_emit_call(&ctx->builder, callee, params, num_params, varargs);
    if (hir_type_is_aggregate(type->result) || hir_type_is_void(type->result))
        return mirgen_value_new(ctx, result, type->result);

    if (abi->kind == Indirect)
        return mirgen_load_scalar(ctx, sret);

    if (hir_type_is_complex(type->result) && mir_type_is_struct(result->type)) {
        struct MirValue *real = mir_emit_extract_member(&ctx->builder, result, 0);
        struct MirValue *imag = mir_emit_extract_member(&ctx->builder, result, 1);
        return mirgen_complex_new(ctx, real, imag, type->result);
    }

    struct MirgenValue *value = mirgen_value_new(ctx, result, abi->coercion ? abi->coercion : type->result);
    if (hir_type_is_complex(type->result) || (abi->kind == Direct && value->type != type->result)) {
        struct MirgenValue *addr = mirgen_alloca(ctx, type->result);
        call_store_result(ctx, addr, value, abi);
        return mirgen_load_scalar(ctx, addr);
    }

    return mirgen_value_new(ctx, result, type->result);
}

static struct MirgenValue *mirgen_emit_call(struct Mirgen *ctx, struct HirCallInst *inst)
{
    bool *hasLV = arena_bump(&ctx->arena, inst->count * sizeof(bool));
    struct MirgenValue **args = arena_bump(&ctx->arena, inst->count * sizeof(struct MirgenValue *));

    for (size_t i = 0; i < inst->count; i++) {
        hasLV[i] = inst->args[i].hasLV;
        args[i] = mirgen_value(ctx, inst->args[i].value);
    }

    struct HirType *pointee = hir_type_pointee(inst->callee->type);
    auto type = container_of(pointee, struct HirFunctionType, type);

    struct MirValue *callee = mirgen_scalar(ctx, inst->callee);
    struct MirgenValue *value = mirgen_call(ctx, type, callee, args, hasLV, inst->count);

    // note: an aggregate result that nothing uses still gets its storage.
    if (hir_type_is_aggregate(value->type) && inst->num_uses == 0 && value->real->type != nullptr) {
        struct ArgInfo abi = abi_return_info(ctx->source, value->type);
        call_store_result(ctx, mirgen_alloca(ctx, value->type), value, &abi);
    }

    return value;
}

struct MirgenBlock {
    struct MirBlock *first;
    struct MirBlock *last;
};

static struct MirBlock *mirgen_block(struct Mirgen *ctx, struct HirBlock *block)
{
    struct MirgenBlock *found = mirgen_lookup(ctx, block);
    if (found)
        return found->first;

    struct MirgenBlock *new = arena_bump(&ctx->arena, sizeof *new);
    new->first = mir_block_new(&ctx->builder);
    new->last = new->first;

    mirgen_put(ctx, block, new);
    return new->first;
}

static void mirgen_emit_atomic_clear(struct Mirgen *ctx, struct HirAtomicFlagInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;

    struct MirValue *zero = mir_emit_integer(ctx->module, mir_type_i8(), u64_to_mpi(0));
    struct MirInst *store = mir_emit_store(&ctx->builder, addr, zero, alignment);
    mir_set_ordering(store, mirgen_ordering(inst->ordering));
}

static struct MirgenValue *mirgen_emit_atomic_test_and_set(struct Mirgen *ctx, struct HirAtomicFlagInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;
    enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);

    struct MirValue *one = mir_emit_integer(ctx->module, mir_type_i8(), u64_to_mpi(1));
    struct MirValue *old = mir_emit_atomic_xchg(&ctx->builder, addr, one, alignment, ordering);
    return mirgen_value_new(ctx, mirgen_int_to_bool(ctx, old), hir_type_bool());
}

static struct MirgenValue *mirgen_emit_atomic_cmpxchg(struct Mirgen *ctx, struct HirCmpXchgInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    struct MirValue *expected = mirgen_scalar(ctx, inst->expected);
    struct MirValue *desired = mirgen_scalar(ctx, inst->desired);

    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;
    enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);
    enum MirAtomicOrdering failure = mirgen_ordering(inst->failure_ordering);

    struct MirValue *success;
    struct MirValue *old =
        mir_emit_cmpxchg(&ctx->builder, addr, expected, desired, alignment, ordering, failure, &success);

    mirgen_result_put(ctx, &inst->inst, 1, mirgen_value_new(ctx, success, hir_type_bool()));
    return mirgen_value_new(ctx, old, inst->expected->type);
}

static struct MirgenValue *mirgen_emit_atomic_cmpxchg_weak(struct Mirgen *ctx, struct HirCmpXchgInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    struct MirValue *expected = mirgen_scalar(ctx, inst->expected);
    struct MirValue *desired = mirgen_scalar(ctx, inst->desired);

    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;
    enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);
    enum MirAtomicOrdering failure = mirgen_ordering(inst->failure_ordering);

    struct MirValue *success;
    struct MirValue *old =
        mir_emit_cmpxchg_weak(&ctx->builder, addr, expected, desired, alignment, ordering, failure, &success);

    mirgen_result_put(ctx, &inst->inst, 1, mirgen_value_new(ctx, success, hir_type_bool()));
    return mirgen_value_new(ctx, old, inst->expected->type);
}

static struct MirValue *mirgen_atomic_add(struct Mirgen *ctx, struct HirAtomicRMWInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    struct MirValue *value = mirgen_scalar(ctx, inst->value);

    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;
    enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);

    if (hir_type_is_floating(inst->value->type))
        return mir_emit_atomic_fadd(&ctx->builder, addr, value, alignment, ordering);

    return mir_emit_atomic_add(&ctx->builder, addr, value, alignment, ordering);
}

static struct MirValue *mirgen_atomic_sub(struct Mirgen *ctx, struct HirAtomicRMWInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    struct MirValue *value = mirgen_scalar(ctx, inst->value);

    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;
    enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);

    if (hir_type_is_floating(inst->value->type))
        return mir_emit_atomic_fsub(&ctx->builder, addr, value, alignment, ordering);

    return mir_emit_atomic_sub(&ctx->builder, addr, value, alignment, ordering);
}

static struct MirValue *mirgen_atomic_and(struct Mirgen *ctx, struct HirAtomicRMWInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    struct MirValue *value = mirgen_scalar(ctx, inst->value);
    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;
    return mir_emit_atomic_and(&ctx->builder, addr, value, alignment, mirgen_ordering(inst->ordering));
}

static struct MirValue *mirgen_atomic_xor(struct Mirgen *ctx, struct HirAtomicRMWInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    struct MirValue *value = mirgen_scalar(ctx, inst->value);
    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;
    return mir_emit_atomic_xor(&ctx->builder, addr, value, alignment, mirgen_ordering(inst->ordering));
}

static struct MirValue *mirgen_atomic_or(struct Mirgen *ctx, struct HirAtomicRMWInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    struct MirValue *value = mirgen_scalar(ctx, inst->value);
    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;
    return mir_emit_atomic_or(&ctx->builder, addr, value, alignment, mirgen_ordering(inst->ordering));
}

static struct MirValue *mirgen_atomic_nand(struct Mirgen *ctx, struct HirAtomicRMWInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    struct MirValue *value = mirgen_scalar(ctx, inst->value);
    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;
    return mir_emit_atomic_nand(&ctx->builder, addr, value, alignment, mirgen_ordering(inst->ordering));
}

static struct MirValue *mirgen_atomic_max(struct Mirgen *ctx, struct HirAtomicRMWInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    struct MirValue *value = mirgen_scalar(ctx, inst->value);

    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;
    enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);

    if (hir_type_is_floating(inst->value->type))
        return mir_emit_atomic_fmax(&ctx->builder, addr, value, alignment, ordering);

    if (hir_type_signed(inst->value->type))
        return mir_emit_atomic_smax(&ctx->builder, addr, value, alignment, ordering);

    return mir_emit_atomic_umax(&ctx->builder, addr, value, alignment, ordering);
}

static struct MirValue *mirgen_atomic_min(struct Mirgen *ctx, struct HirAtomicRMWInst *inst)
{
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);
    struct MirValue *value = mirgen_scalar(ctx, inst->value);

    u64 alignment = hir_type_pointee(inst->addr->type)->alignment;
    enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);

    if (hir_type_is_floating(inst->value->type))
        return mir_emit_atomic_fmin(&ctx->builder, addr, value, alignment, ordering);

    if (hir_type_signed(inst->value->type))
        return mir_emit_atomic_smin(&ctx->builder, addr, value, alignment, ordering);

    return mir_emit_atomic_umin(&ctx->builder, addr, value, alignment, ordering);
}

static struct MirgenValue *mirgen_emit_atomic_max_fetch(struct Mirgen *ctx, struct HirAtomicRMWInst *inst)
{
    struct HirType *type = inst->value->type;
    struct MirValue *old = mirgen_atomic_max(ctx, inst);
    struct MirValue *value = mirgen_scalar(ctx, inst->value);

    if (hir_type_is_floating(type))
        return mirgen_value_new(ctx, mir_emit_fmaxnum(&ctx->builder, old, value), type);

    struct MirValue *cond;
    if (hir_type_signed(type)) {
        cond = mir_emit_icmp_sgt(&ctx->builder, old, value);
    } else {
        cond = mir_emit_icmp_ugt(&ctx->builder, old, value);
    }

    return mirgen_value_new(ctx, mir_emit_select(&ctx->builder, cond, old, value), type);
}

static struct MirgenValue *mirgen_emit_atomic_min_fetch(struct Mirgen *ctx, struct HirAtomicRMWInst *inst)
{
    struct HirType *type = inst->value->type;
    struct MirValue *old = mirgen_atomic_min(ctx, inst);
    struct MirValue *value = mirgen_scalar(ctx, inst->value);

    if (hir_type_is_floating(type))
        return mirgen_value_new(ctx, mir_emit_fminnum(&ctx->builder, old, value), type);

    struct MirValue *cond;
    if (hir_type_signed(type)) {
        cond = mir_emit_icmp_slt(&ctx->builder, old, value);
    } else {
        cond = mir_emit_icmp_ult(&ctx->builder, old, value);
    }

    return mirgen_value_new(ctx, mir_emit_select(&ctx->builder, cond, old, value), type);
}

static struct MirFunction *runtime_function(struct Mirgen *ctx, const char *name, struct HirFunctionType *type)
{
    struct MirFunction *it;
    list_for_each_entry (it, &ctx->module->functions, node) {
        if (!strcmp(it->symbol->name, name))
            return it;
    }

    struct MirType *mir_type = mirgen_type(ctx, &type->type);
    struct MirSymbol *symbol = mir_symbol_new(ctx->module, mir_type, MIR_LINKAGE_IMPORT, name, false);
    return mir_module_function(ctx->module, symbol, false);
}

static struct MirgenValue *complex_runtime_call(struct Mirgen *ctx, const char *name, struct MirgenValue *lhs,
                                                struct MirgenValue *rhs)
{
    struct HirType *elem = container_of(lhs->type, struct HirComplexType, type)->elem;
    struct HirType *params[] = {elem, elem, elem, elem};

    struct HirType *new = hir_type_function(ctx->source, lhs->type, params, 4, false);
    auto type = container_of(new, struct HirFunctionType, type);
    struct MirValue *callee = mir_emit_function(ctx->module, runtime_function(ctx, name, type));

    bool hasLV[] = {false, false, false, false};
    struct MirgenValue *args[] = {
        mirgen_value_new(ctx, lhs->real, elem),
        mirgen_value_new(ctx, lhs->imag, elem),
        mirgen_value_new(ctx, rhs->real, elem),
        mirgen_value_new(ctx, rhs->imag, elem),
    };

    return mirgen_call(ctx, type, callee, args, hasLV, 4);
}

static const char *complex_mul_name(struct HirType *elem)
{
    switch (elem->kind) {
    case HIR_TYPE_F16:
        return "__mulhc3";
    case HIR_TYPE_F32:
        return "__mulsc3";
    case HIR_TYPE_F64:
        return "__muldc3";
    case HIR_TYPE_F80:
        return "__mulxc3";
    case HIR_TYPE_F128:
        return "__multc3";
    default:
        unreachable();
    }
}

static struct MirgenValue *mirgen_complex_fmul(struct Mirgen *ctx, struct MirgenValue *lhs, struct MirgenValue *rhs)
{
    struct MirValue *ac = mir_emit_fmul(&ctx->builder, lhs->real, rhs->real);
    struct MirValue *bd = mir_emit_fmul(&ctx->builder, lhs->imag, rhs->imag);
    struct MirValue *ad = mir_emit_fmul(&ctx->builder, lhs->real, rhs->imag);
    struct MirValue *bc = mir_emit_fmul(&ctx->builder, lhs->imag, rhs->real);

    struct MirValue *real = mir_emit_fsub(&ctx->builder, ac, bd);
    struct MirValue *imag = mir_emit_fadd(&ctx->builder, ad, bc);

    struct MirBlock *bb_current = ctx->builder.current;
    struct MirBlock *bb_imag = mir_block_new(&ctx->builder);
    struct MirBlock *bb_libm = mir_block_new(&ctx->builder);
    struct MirBlock *bb_cont = mir_block_new(&ctx->builder);

    struct MirValue *real_nan = mir_emit_fcmp_uno(&ctx->builder, real, real);
    mir_emit_brif(&ctx->builder, real_nan, bb_imag, bb_cont);

    mir_builder_append(&ctx->builder, bb_imag);
    struct MirValue *imag_nan = mir_emit_fcmp_uno(&ctx->builder, imag, imag);
    mir_emit_brif(&ctx->builder, imag_nan, bb_libm, bb_cont);

    mir_builder_append(&ctx->builder, bb_libm);
    struct HirType *elem = container_of(lhs->type, struct HirComplexType, type)->elem;
    struct MirgenValue *libm = complex_runtime_call(ctx, complex_mul_name(elem), lhs, rhs);
    mir_emit_br(&ctx->builder, bb_cont);

    mir_builder_append(&ctx->builder, bb_cont);
    struct MirValue *phi_real = mir_emit_phi(&ctx->builder, real->type);
    struct MirValue *phi_imag = mir_emit_phi(&ctx->builder, imag->type);

    mir_phi_add_incoming(&ctx->builder, phi_real, bb_current, real);
    mir_phi_add_incoming(&ctx->builder, phi_imag, bb_current, imag);
    mir_phi_add_incoming(&ctx->builder, phi_real, bb_imag, real);
    mir_phi_add_incoming(&ctx->builder, phi_imag, bb_imag, imag);
    mir_phi_add_incoming(&ctx->builder, phi_real, bb_libm, libm->real);
    mir_phi_add_incoming(&ctx->builder, phi_imag, bb_libm, libm->imag);

    return mirgen_complex_new(ctx, phi_real, phi_imag, lhs->type);
}

static struct MirgenValue *mirgen_complex_imul(struct Mirgen *ctx, struct MirgenValue *lhs, struct MirgenValue *rhs)
{
    struct MirValue *ac = mir_emit_imul(&ctx->builder, lhs->real, rhs->real);
    struct MirValue *bd = mir_emit_imul(&ctx->builder, lhs->imag, rhs->imag);
    struct MirValue *real = mir_emit_isub(&ctx->builder, ac, bd);

    struct MirValue *bc = mir_emit_imul(&ctx->builder, lhs->imag, rhs->real);
    struct MirValue *ad = mir_emit_imul(&ctx->builder, lhs->real, rhs->imag);
    struct MirValue *imag = mir_emit_iadd(&ctx->builder, bc, ad);

    return mirgen_complex_new(ctx, real, imag, lhs->type);
}

static struct MirgenValue *mirgen_emit_mul(struct Mirgen *ctx, struct HirBinaryInst *inst)
{
    struct MirgenValue *lhs = mirgen_value(ctx, inst->lhs);
    struct MirgenValue *rhs = mirgen_value(ctx, inst->rhs);

    struct HirType *type = inst->lhs->type;
    if (hir_type_is_complex(type)) {
        struct HirType *elem = container_of(type, struct HirComplexType, type)->elem;
        if (hir_type_is_floating(elem))
            return mirgen_complex_fmul(ctx, lhs, rhs);

        return mirgen_complex_imul(ctx, lhs, rhs);
    }

    if (hir_type_is_floating(hir_type_scalar(type)))
        return mirgen_value_new(ctx, mir_emit_fmul(&ctx->builder, lhs->real, rhs->real), type);

    return mirgen_value_new(ctx, mir_emit_imul(&ctx->builder, lhs->real, rhs->real), type);
}

static const char *complex_div_name(struct HirType *elem)
{
    switch (elem->kind) {
    case HIR_TYPE_F16:
        return "__divhc3";
    case HIR_TYPE_F32:
        return "__divsc3";
    case HIR_TYPE_F64:
        return "__divdc3";
    case HIR_TYPE_F80:
        return "__divxc3";
    case HIR_TYPE_F128:
        return "__divtc3";
    default:
        unreachable();
    }
}

static struct MirgenValue *mirgen_complex_idiv(struct Mirgen *ctx, struct MirgenValue *lhs, struct MirgenValue *rhs)
{
    struct MirValue *ac = mir_emit_imul(&ctx->builder, lhs->real, rhs->real);
    struct MirValue *bd = mir_emit_imul(&ctx->builder, lhs->imag, rhs->imag);
    struct MirValue *real = mir_emit_iadd(&ctx->builder, ac, bd);

    struct MirValue *cc = mir_emit_imul(&ctx->builder, rhs->real, rhs->real);
    struct MirValue *dd = mir_emit_imul(&ctx->builder, rhs->imag, rhs->imag);
    struct MirValue *denominator = mir_emit_iadd(&ctx->builder, cc, dd);

    struct MirValue *bc = mir_emit_imul(&ctx->builder, lhs->imag, rhs->real);
    struct MirValue *ad = mir_emit_imul(&ctx->builder, lhs->real, rhs->imag);
    struct MirValue *imag = mir_emit_isub(&ctx->builder, bc, ad);

    struct HirType *elem = container_of(lhs->type, struct HirComplexType, type)->elem;
    real = mirgen_div(ctx, elem, real, denominator);
    imag = mirgen_div(ctx, elem, imag, denominator);

    return mirgen_complex_new(ctx, real, imag, lhs->type);
}

static struct MirgenValue *mirgen_emit_div(struct Mirgen *ctx, struct HirBinaryInst *inst)
{
    struct MirgenValue *lhs = mirgen_value(ctx, inst->lhs);
    struct MirgenValue *rhs = mirgen_value(ctx, inst->rhs);

    struct HirType *type = inst->lhs->type;
    if (hir_type_is_complex(type)) {
        struct HirType *elem = container_of(type, struct HirComplexType, type)->elem;
        if (hir_type_is_floating(elem))
            return complex_runtime_call(ctx, complex_div_name(elem), lhs, rhs);

        return mirgen_complex_idiv(ctx, lhs, rhs);
    }

    struct HirType *lane = hir_type_scalar(type);
    return mirgen_value_new(ctx, mirgen_div(ctx, lane, lhs->real, rhs->real), type);
}

static struct MirgenValue *mirgen_emit_add(struct Mirgen *ctx, struct HirBinaryInst *inst)
{
    struct MirgenValue *lhs = mirgen_value(ctx, inst->lhs);
    struct MirgenValue *rhs = mirgen_value(ctx, inst->rhs);

    struct HirType *type = inst->lhs->type;
    if (hir_type_is_complex(type)) {
        struct HirType *elem = container_of(type, struct HirComplexType, type)->elem;
        struct MirValue *real = mirgen_add(ctx, elem, lhs->real, rhs->real);
        struct MirValue *imag = mirgen_add(ctx, elem, lhs->imag, rhs->imag);
        return mirgen_complex_new(ctx, real, imag, type);
    }

    struct HirType *lane = hir_type_scalar(type);
    return mirgen_value_new(ctx, mirgen_add(ctx, lane, lhs->real, rhs->real), type);
}

static struct MirgenValue *mirgen_emit_sub(struct Mirgen *ctx, struct HirBinaryInst *inst)
{
    struct MirgenValue *lhs = mirgen_value(ctx, inst->lhs);
    struct MirgenValue *rhs = mirgen_value(ctx, inst->rhs);

    struct HirType *type = inst->lhs->type;
    if (hir_type_is_complex(type)) {
        struct HirType *elem = container_of(type, struct HirComplexType, type)->elem;
        struct MirValue *real = mirgen_sub(ctx, elem, lhs->real, rhs->real);
        struct MirValue *imag = mirgen_sub(ctx, elem, lhs->imag, rhs->imag);
        return mirgen_complex_new(ctx, real, imag, type);
    }

    struct HirType *lane = hir_type_scalar(type);
    return mirgen_value_new(ctx, mirgen_sub(ctx, lane, lhs->real, rhs->real), type);
}

static struct MirgenValue *mirgen_emit_clrsb(struct Mirgen *ctx, struct HirUnaryInst *inst)
{
    struct MirValue *value = mirgen_scalar(ctx, inst->value);
    struct MirValue *negative = mir_emit_icmp_slt_imm(&ctx->builder, value, u64_to_mpi(0));
    struct MirValue *inverted = mir_emit_bxor_imm(&ctx->builder, value, u64_to_mpi(-1));
    struct MirValue *magnitude = mir_emit_select(&ctx->builder, negative, inverted, value);
    struct MirValue *count = mir_emit_clz(&ctx->builder, magnitude, false);
    return mirgen_value_new(ctx, mir_emit_isub_imm(&ctx->builder, count, u64_to_mpi(1)), inst->value->type);
}

static struct MirgenValue *mirgen_emit_ffs(struct Mirgen *ctx, struct HirUnaryInst *inst)
{
    struct HirType *type = hir_type_i32();
    struct MirValue *value = mirgen_scalar(ctx, inst->value);

    if (mir_value_is_zero(value))
        return mirgen_value_new(ctx, mirgen_zero(ctx, mirgen_type(ctx, type)), type);

    struct MirValue *count = mir_emit_ctz(&ctx->builder, value, true);
    struct MirValue *index = mir_emit_iadd_imm(&ctx->builder, count, u64_to_mpi(1));

    struct MirValue *zero = mirgen_zero(ctx, value->type);
    struct MirValue *is_zero = mir_emit_icmp_eq(&ctx->builder, value, zero);
    struct MirValue *result = mir_emit_select(&ctx->builder, is_zero, zero, index);

    struct MirgenValue *wide = mirgen_value_new(ctx, result, inst->value->type);
    return mirgen_value_new(ctx, mirgen_integral(ctx, wide, type), type);
}

static struct MirgenValue *mirgen_emit_parity(struct Mirgen *ctx, struct HirUnaryInst *inst)
{
    struct MirValue *popcount = mir_emit_popcnt(&ctx->builder, mirgen_scalar(ctx, inst->value));
    return mirgen_value_new(ctx, mir_emit_band_imm(&ctx->builder, popcount, u64_to_mpi(1)), inst->value->type);
}

static struct MirgenValue *mirgen_emit_float_complex_to_bool(struct Mirgen *ctx, struct HirUnaryInst *inst)
{
    struct HirType *elem = container_of(inst->value->type, struct HirComplexType, type)->elem;
    struct MirValue *zero = mirgen_zero(ctx, mirgen_type(ctx, elem));

    struct MirgenValue *value = mirgen_value(ctx, inst->value);
    struct MirValue *real = mir_emit_fcmp_une(&ctx->builder, value->real, zero);
    struct MirValue *imag = mir_emit_fcmp_une(&ctx->builder, value->imag, zero);
    return mirgen_value_new(ctx, mir_emit_bor(&ctx->builder, real, imag), hir_type_bool());
}

static struct MirgenValue *mirgen_emit_int_complex_to_bool(struct Mirgen *ctx, struct HirUnaryInst *inst)
{
    struct MirgenValue *value = mirgen_value(ctx, inst->value);
    struct MirValue *real = mirgen_int_to_bool(ctx, value->real);
    struct MirValue *imag = mirgen_int_to_bool(ctx, value->imag);
    return mirgen_value_new(ctx, mir_emit_bor(&ctx->builder, real, imag), hir_type_bool());
}

static struct MirgenValue *mirgen_complex_part(struct Mirgen *ctx, struct MirgenValue *value, struct MirValue *part)
{
    struct HirType *elem = container_of(value->type, struct HirComplexType, type)->elem;
    return mirgen_value_new(ctx, part, elem);
}

static struct MirgenValue *mirgen_emit_float_complex(struct Mirgen *ctx, struct HirCastInst *inst)
{
    struct HirType *elem = container_of(inst->type, struct HirComplexType, type)->elem;
    struct MirgenValue *value = mirgen_value(ctx, inst->value);
    struct MirValue *real = mirgen_floating(ctx, mirgen_complex_part(ctx, value, value->real), elem);
    struct MirValue *imag = mirgen_floating(ctx, mirgen_complex_part(ctx, value, value->imag), elem);
    return mirgen_complex_new(ctx, real, imag, inst->type);
}

static struct MirgenValue *mirgen_emit_float_complex_to_int_complex(struct Mirgen *ctx, struct HirCastInst *inst)
{
    struct HirType *elem = container_of(inst->type, struct HirComplexType, type)->elem;
    struct MirgenValue *value = mirgen_value(ctx, inst->value);
    struct MirValue *real = mirgen_float_to_int(ctx, mirgen_complex_part(ctx, value, value->real), elem);
    struct MirValue *imag = mirgen_float_to_int(ctx, mirgen_complex_part(ctx, value, value->imag), elem);
    return mirgen_complex_new(ctx, real, imag, inst->type);
}

static struct MirgenValue *mirgen_emit_int_complex(struct Mirgen *ctx, struct HirCastInst *inst)
{
    struct HirType *elem = container_of(inst->type, struct HirComplexType, type)->elem;
    struct MirgenValue *value = mirgen_value(ctx, inst->value);
    struct MirValue *real = mirgen_integral(ctx, mirgen_complex_part(ctx, value, value->real), elem);
    struct MirValue *imag = mirgen_integral(ctx, mirgen_complex_part(ctx, value, value->imag), elem);
    return mirgen_complex_new(ctx, real, imag, inst->type);
}

static struct MirgenValue *mirgen_emit_int_complex_to_float_complex(struct Mirgen *ctx, struct HirCastInst *inst)
{
    struct HirType *elem = container_of(inst->type, struct HirComplexType, type)->elem;
    struct MirgenValue *value = mirgen_value(ctx, inst->value);
    struct MirValue *real = mirgen_int_to_float(ctx, mirgen_complex_part(ctx, value, value->real), elem);
    struct MirValue *imag = mirgen_int_to_float(ctx, mirgen_complex_part(ctx, value, value->imag), elem);
    return mirgen_complex_new(ctx, real, imag, inst->type);
}

static struct MirgenValue *mirgen_emit_eq(struct Mirgen *ctx, struct HirBinaryInst *inst)
{
    struct MirgenValue *lhs = mirgen_value(ctx, inst->lhs);
    struct MirgenValue *rhs = mirgen_value(ctx, inst->rhs);

    struct HirType *type = inst->lhs->type;
    if (hir_type_is_complex(type)) {
        struct HirType *elem = container_of(type, struct HirComplexType, type)->elem;
        struct MirValue *real = mirgen_eq(ctx, elem, lhs->real, rhs->real);
        struct MirValue *imag = mirgen_eq(ctx, elem, lhs->imag, rhs->imag);
        return mirgen_value_new(ctx, mir_emit_band(&ctx->builder, real, imag), hir_type_bool());
    }

    return mirgen_value_new(ctx, mirgen_eq(ctx, type, lhs->real, rhs->real), hir_type_bool());
}

static struct MirgenValue *mirgen_emit_ne(struct Mirgen *ctx, struct HirBinaryInst *inst)
{
    struct MirgenValue *lhs = mirgen_value(ctx, inst->lhs);
    struct MirgenValue *rhs = mirgen_value(ctx, inst->rhs);

    struct HirType *type = inst->lhs->type;
    if (hir_type_is_complex(type)) {
        struct HirType *elem = container_of(type, struct HirComplexType, type)->elem;
        struct MirValue *real = mirgen_ne(ctx, elem, lhs->real, rhs->real);
        struct MirValue *imag = mirgen_ne(ctx, elem, lhs->imag, rhs->imag);
        return mirgen_value_new(ctx, mir_emit_bor(&ctx->builder, real, imag), hir_type_bool());
    }

    return mirgen_value_new(ctx, mirgen_ne(ctx, type, lhs->real, rhs->real), hir_type_bool());
}

static u32 struct_member_index(struct MirStructType *type, struct HirFieldInfo *field)
{
    u64 offset = 0;
    for (u32 index = 0; index < type->count; index++) {
        struct MirType *member = type->fields[index];
        if (!type->packed) {
            offset = ALIGN(offset, mir_type_alignof(member));
        }

        if (offset * 8 == field->offset)
            return index;

        offset += mir_type_sizeof(member);
    }

    unreachable();
}

static struct MirgenValue *mirgen_emit_extract_member(struct Mirgen *ctx, struct HirExtractMemberInst *inst)
{
    struct MirValue *record = mirgen_scalar(ctx, inst->record);
    auto struct_ty = container_of(record->type, struct MirStructType, type);
    auto record_ty = container_of(inst->record->type, struct HirRecordType, type);

    struct HirFieldInfo *field = hir_type_field_at(record_ty, inst->index);
    u32 index = struct_member_index(struct_ty, field);

    struct MirValue *member = mir_emit_extract_member(&ctx->builder, record, index);
    if (hir_type_is_bool(field->type) && member->type != mir_type_i1()) {
        member = mirgen_int_to_bool(ctx, member);
    }

    if (hir_type_is_complex(field->type)) {
        struct MirValue *real = mir_emit_extract_member(&ctx->builder, member, 0);
        struct MirValue *imag = mir_emit_extract_member(&ctx->builder, member, 1);
        return mirgen_complex_new(ctx, real, imag, field->type);
    }

    return mirgen_value_new(ctx, member, field->type);
}

static struct MirgenValue *mirgen_emit_get_bitfield(struct Mirgen *ctx, struct HirGetBitfieldInst *inst)
{
    struct BitFieldInfo *field = inst->field;
    u64 size = field->storage->size;

    struct MirgenValue *addr = mirgen_value(ctx, inst->addr);
    addr = mirgen_bitcast(ctx, addr, hir_type_pointer(ctx->source, field->storage));

    struct MirValue *value = mirgen_load(ctx, addr)->real;
    if (hir_type_signed(field->type)) {
        u64 left = size - (field->size + field->offset);
        value = mir_emit_ishl_imm(&ctx->builder, value, u64_to_mpi(left));

        u64 right = size - field->size;
        value = mir_emit_sshr_imm(&ctx->builder, value, u64_to_mpi(right));
    } else {
        value = mir_emit_ushr_imm(&ctx->builder, value, u64_to_mpi(field->offset));
        if (field->size + field->offset < size) {
            struct mpi mask = mpi_uextend(mpi_umax_new(field->size), size);
            value = mir_emit_band_imm(&ctx->builder, value, mask);
        }
    }

    if (hir_type_is_bool(field->type))
        return mirgen_value_new(ctx, mir_emit_ireduce(&ctx->builder, value, mir_type_i1()), field->type);

    struct MirgenValue *wide = mirgen_value_new(ctx, value, field->storage);
    return mirgen_value_new(ctx, mirgen_integral(ctx, wide, field->type), field->type);
}

static struct MirgenValue *mirgen_emit_insert_member(struct Mirgen *ctx, struct HirInsertMemberInst *inst)
{
    struct MirValue *record = mirgen_scalar(ctx, inst->record);
    auto struct_ty = container_of(record->type, struct MirStructType, type);
    auto record_ty = container_of(inst->record->type, struct HirRecordType, type);

    u32 index = struct_member_index(struct_ty, hir_type_field_at(record_ty, inst->index));
    struct MirValue *member = mirgen_record(ctx, mirgen_value(ctx, inst->value));

    struct MirType *type = struct_ty->fields[index];
    if (hir_type_is_bool(inst->value->type) && type != mir_type_i1()) {
        member = mir_emit_uextend(&ctx->builder, member, type);
    }

    return mirgen_value_new(ctx, mir_emit_insert_member(&ctx->builder, record, member, index), inst->record->type);
}

static struct MirgenValue *mirgen_emit_phi(struct Mirgen *ctx, struct HirPhiInst *inst)
{
    if (hir_type_is_complex(inst->type)) {
        struct HirType *elem = container_of(inst->type, struct HirComplexType, type)->elem;
        struct MirValue *real = mir_emit_phi(&ctx->builder, mirgen_type(ctx, elem));
        struct MirValue *imag = mir_emit_phi(&ctx->builder, mirgen_type(ctx, elem));
        return mirgen_complex_new(ctx, real, imag, inst->type);
    }

    struct MirType *type = mirgen_type(ctx, inst->type);
    return mirgen_value_new(ctx, mir_emit_phi(&ctx->builder, type), inst->type);
}

static void mirgen_emit_return(struct Mirgen *ctx, struct HirReturnInst *inst)
{
    if (!inst->value || hir_type_is_void(inst->value->type)) {
        mir_emit_br(&ctx->builder, ctx->epilog);
        return;
    }

    struct MirgenValue *result = ctx->result;
    struct MirgenValue *value = mirgen_value(ctx, inst->value);

    if (hir_type_is_aggregate(value->type)) {
        struct MirInst *load = mir_emit_inst(value->real);
        assert(load->kind == MIR_INST_LOAD && value->real->num_uses == 0);
        assert(mir_get_operand(load, 0) == result->real);
        mir_builder_unlink(&ctx->builder, ctx->builder.current, load);
    } else if (hir_type_is_vector(value->type) && ctx->abi->result.info.kind != Indirect) {
        u64 alignment = hir_type_pointee(result->type)->alignment;
        mir_emit_store(&ctx->builder, result->real, value->real, alignment);
    } else if (hir_type_is_complex(value->type)) {
        mirgen_store(ctx, result, value);
    } else {
        struct HirType *storage = hir_type_pointee(result->type);
        mirgen_store_scalar(ctx, result, mirgen_value_new(ctx, value->real, storage));
    }

    mir_emit_br(&ctx->builder, ctx->epilog);
}

static void mirgen_emit_return_implicit(struct Mirgen *ctx)
{
    // todo: remove the return_implicit instruction.
    // note: Clang uses an empty block at the end of the function body as the return block.

    struct MirBlock *current = ctx->builder.current;
    if (list_empty(&current->insts) && list_empty(&ctx->epilog->node)) {
        mir_block_replace(ctx->epilog, current);
        ctx->epilog = current;
        return;
    }

    mir_emit_br(&ctx->builder, ctx->epilog);
}

static struct MirValue *rotate_amount(struct Mirgen *ctx, struct HirBinaryInst *inst)
{
    struct HirType *type = inst->lhs->type;
    struct MirValue *amount = mirgen_integral(ctx, mirgen_value(ctx, inst->rhs), type);

    if (hir_type_signed(type))
        return mir_emit_srem_imm(&ctx->builder, amount, u64_to_mpi(type->size));

    return mir_emit_urem_imm(&ctx->builder, amount, u64_to_mpi(type->size));
}

static struct MirgenValue *mirgen_emit_select(struct Mirgen *ctx, struct HirSelectInst *inst)
{
    struct MirValue *cond = mirgen_scalar(ctx, inst->cond);
    struct MirgenValue *then_value = mirgen_value(ctx, inst->then_value);
    struct MirgenValue *else_value = mirgen_value(ctx, inst->else_value);

    struct MirValue *real = mir_emit_select(&ctx->builder, cond, then_value->real, else_value->real);
    if (hir_type_is_complex(inst->then_value->type)) {
        struct MirValue *imag = mir_emit_select(&ctx->builder, cond, then_value->imag, else_value->imag);
        return mirgen_complex_new(ctx, real, imag, inst->then_value->type);
    }

    return mirgen_value_new(ctx, real, inst->then_value->type);
}

static struct MirgenValue *mirgen_emit_set_bitfield(struct Mirgen *ctx, struct HirSetBitfieldInst *inst)
{
    struct BitFieldInfo *field = inst->field;
    struct HirType *storage = field->storage;

    struct MirgenValue *source = mirgen_value(ctx, inst->value);
    struct MirgenValue *addr = mirgen_value(ctx, inst->addr);
    addr = mirgen_bitcast(ctx, addr, hir_type_pointer(ctx->source, storage));

    struct MirValue *value;
    if (source->type->size < storage->size) {
        value = mir_emit_uextend(&ctx->builder, source->real, mirgen_type(ctx, storage));
    } else {
        value = mirgen_integral(ctx, source, storage);
    }

    if (field->size == storage->size) {
        struct MirgenValue *wide = mirgen_value_new(ctx, value, storage);
        mirgen_store(ctx, addr, wide);
        return mirgen_value_new(ctx, mirgen_integral(ctx, wide, field->type), field->type);
    }

    struct MirValue *old = mirgen_load(ctx, addr)->real;
    struct mpi mask = mpi_uextend(mpi_umax_new(field->size), storage->size);

    if (!hir_type_is_bool(field->type)) {
        value = mir_emit_band_imm(&ctx->builder, value, mask);
    }

    struct MirValue *result = value;
    value = mir_emit_ishl_imm(&ctx->builder, value, u64_to_mpi(field->offset));
    mask = mpi_ishl_imm_u(mask, field->offset);

    old = mir_emit_band_imm(&ctx->builder, old, mpi_bnot(mask));
    value = mir_emit_bor(&ctx->builder, old, value);
    mirgen_store(ctx, addr, mirgen_value_new(ctx, value, storage));

    if (hir_type_is_bool(field->type)) {
        struct MirgenValue *wide = mirgen_value_new(ctx, result, storage);
        result = mirgen_integral(ctx, wide, hir_type_u8());
        return mirgen_value_new(ctx, mir_emit_icmp_ne_imm(&ctx->builder, result, u64_to_mpi(0)), field->type);
    }

    if (hir_type_signed(field->type)) {
        u64 high = storage->size - field->size;
        result = mir_emit_ishl_imm(&ctx->builder, result, u64_to_mpi(high));
        result = mir_emit_sshr_imm(&ctx->builder, result, u64_to_mpi(high));
    }

    struct MirgenValue *wide = mirgen_value_new(ctx, result, storage);
    return mirgen_value_new(ctx, mirgen_integral(ctx, wide, field->type), field->type);
}

static struct MirValue *shift_amount(struct Mirgen *ctx, struct HirBinaryInst *inst)
{
    u64 size = inst->lhs->type->size;
    struct MirType *type = mirgen_type(ctx, inst->lhs->type);
    struct MirValue *amount = mirgen_scalar(ctx, inst->rhs);

    if (inst->rhs->type->size > size)
        return mir_emit_ireduce(&ctx->builder, amount, type);

    if (inst->rhs->type->size < size)
        return mir_emit_uextend(&ctx->builder, amount, type);

    return amount;
}

static bool hir_value_is_constant(struct HirValue *value)
{
    if (value->kind == HIR_VALUE_COMPLEX) {
        auto complex = container_of(value, struct HirComplexValue, value);
        return hir_value_is_constant(complex->real) && hir_value_is_constant(complex->imag);
    }

    return value->kind != HIR_VALUE_RESULT && value->kind != HIR_VALUE_INST;
}

static void mirgen_emit_store(struct Mirgen *ctx, struct HirStoreInst *inst)
{
    struct MirgenValue *dst = mirgen_value(ctx, inst->dst);

    struct MirgenValue *src;
    if (hir_value_is_constant(inst->src)) {
        // note: a complex constant is stored whole, while mirgen_value splits it into parts.
        src = mirgen_value_new(ctx, mirgen_constant(ctx, inst->src), inst->src->type);
    } else {
        src = mirgen_value(ctx, inst->src);
    }

    struct MirInst *call = mir_emit_inst(src->real);
    if (hir_type_is_aggregate(src->type) && call && call->kind == MIR_INST_CALL) {
        struct ArgInfo abi = abi_return_info(ctx->source, src->type);
        if (abi.kind == Indirect) {
            struct MirValue *result = mir_get_operand(call, 0);
            mir_set_operand(call, 0, dst->real);

            auto entry = list_first_entry(&ctx->builder.function->blocks, struct MirBlock, node);
            mir_builder_unlink(&ctx->builder, entry, mir_emit_inst(result));
            return;
        }

        call_store_result(ctx, dst, src, &abi);
        return;
    }

    struct MirInst *store = mirgen_store(ctx, dst, src);
    if (inst->ordering != HIR_ATOMIC_NONE)
        mir_set_ordering(store, mirgen_ordering(inst->ordering));
}

static void mirgen_emit_switch(struct Mirgen *ctx, struct HirSwitchInst *inst)
{
    struct MirValue *cond = mirgen_scalar(ctx, inst->cond);
    struct MirInst *new = mir_emit_switch(&ctx->builder, cond, mirgen_block(ctx, inst->else_block));
    auto derived = container_of(new, struct SwitchInst, inst);

    struct HirSwitchCase *it;
    list_for_each_entry (it, &inst->cases, node) {
        mir_switch_add_case(&ctx->builder, derived, it->value, mirgen_block(ctx, it->block));
    }
}

static struct MirgenValue *mirgen_emit_minus(struct Mirgen *ctx, struct HirUnaryInst *inst)
{
    struct MirgenValue *value = mirgen_value(ctx, inst->value);

    struct HirType *type = inst->value->type;
    if (hir_type_is_complex(type)) {
        struct HirType *elem = container_of(type, struct HirComplexType, type)->elem;
        struct MirValue *real = mirgen_minus(ctx, elem, value->real);
        struct MirValue *imag = mirgen_minus(ctx, elem, value->imag);
        return mirgen_complex_new(ctx, real, imag, type);
    }

    return mirgen_value_new(ctx, mirgen_minus(ctx, hir_type_scalar(type), value->real), type);
}

static struct MirgenValue *mirgen_emit_not(struct Mirgen *ctx, struct HirUnaryInst *inst)
{
    struct MirgenValue *value = mirgen_value(ctx, inst->value);

    struct HirType *type = inst->value->type;
    if (hir_type_is_complex(type)) {
        struct HirType *elem = container_of(type, struct HirComplexType, type)->elem;
        return mirgen_complex_new(ctx, value->real, mirgen_minus(ctx, elem, value->imag), type);
    }

    return mirgen_value_new(ctx, mir_emit_bnot(&ctx->builder, value->real), type);
}

static struct MirgenValue *mirgen_emit_va_arg(struct Mirgen *ctx, struct HirVAArgInst *inst)
{
    struct MirgenValue *addr = mirgen_value(ctx, inst->addr);

    struct MirgenValue *result;
    if (target_x86_64(ctx->module->target)) {
        result = x86_emit_va_arg(ctx, addr, inst->type);
    } else if (target_aarch64(ctx->module->target)) {
        result = aarch64_emit_va_arg(ctx, addr, inst->type);
    } else {
        unreachable();
    }

    if (!hir_type_is_aggregate(inst->type))
        return mirgen_load_scalar(ctx, result);

    if (!result) {
        struct HirType *type = hir_type_pointer(ctx->source, inst->type);
        return mirgen_value_new(ctx, mir_emit_poison(ctx->module, mirgen_type(ctx, type)), type);
    }

    return result;
}

static struct MirgenValue *vec_compare_result(struct Mirgen *ctx, struct HirVecCompareInst *inst, struct MirValue *mask)
{
    if (!hir_type_is_bool(hir_type_scalar(inst->type))) {
        mask = mir_emit_sextend(&ctx->builder, mask, mirgen_type(ctx, inst->type));
    }

    return mirgen_value_new(ctx, mask, inst->type);
}

static struct MirgenValue *mirgen_emit_vec_shuffle_dynamic(struct Mirgen *ctx, struct HirBinaryInst *inst)
{
    struct MirValue *vec = mirgen_scalar(ctx, inst->lhs);
    struct MirValue *indices = mirgen_scalar(ctx, inst->rhs);

    auto vector = container_of(vec->type, struct MirVectorType, type);
    auto mask = container_of(indices->type, struct MirVectorType, type);

    struct mpi bound = u64_to_mpi(roundup_pow_of_two(vector->count) - 1);
    struct MirValue **elems = arena_bump(&ctx->arena, mask->count * sizeof(struct MirValue *));

    for (u32 i = 0; i < mask->count; i++) {
        elems[i] = mir_emit_integer(ctx->module, mask->elem, bound);
    }

    struct MirValue *wrap = mir_emit_vector(ctx->module, mask, elems);
    indices = mir_emit_band(&ctx->builder, indices, wrap);

    struct MirValue *result = mir_emit_poison(ctx->module, vec->type);
    for (u32 i = 0; i < vector->count; i++) {
        struct MirValue *lane = mir_emit_integer(ctx->module, mir_type_i64(), u64_to_mpi(i));
        struct MirValue *index = mir_emit_extract_element(&ctx->builder, indices, lane);
        struct MirValue *value = mir_emit_extract_element(&ctx->builder, vec, index);
        result = mir_emit_insert_element(&ctx->builder, result, value, lane);
    }

    return mirgen_value_new(ctx, result, inst->lhs->type);
}

static struct MirgenValue *mirgen_emit_vec_splat(struct Mirgen *ctx, struct HirCastInst *inst)
{
    auto vector = container_of(inst->type, struct HirVectorType, type);

    struct MirValue *poison = mir_emit_poison(ctx->module, mirgen_type(ctx, inst->type));
    struct MirValue *index = mir_emit_integer(ctx->module, mir_type_i64(), u64_to_mpi(0));
    struct MirValue *lane = mirgen_scalar(ctx, inst->value);
    struct MirValue *result = mir_emit_insert_element(&ctx->builder, poison, lane, index);

    s32 *mask = arena_bump(&ctx->arena, vector->count * sizeof(s32));
    memset(mask, 0, vector->count * sizeof(s32));

    result = mir_emit_shuffle_vector(&ctx->builder, result, poison, mask, vector->count);
    return mirgen_value_new(ctx, result, inst->type);
}

static struct MirgenValue *mirgen_emit_vec_ternary(struct Mirgen *ctx, struct HirSelectInst *inst)
{
    struct MirValue *cond = mirgen_scalar(ctx, inst->cond);
    if (!hir_type_is_bool(hir_type_scalar(inst->cond->type))) {
        cond = mir_emit_icmp_slt(&ctx->builder, cond, mirgen_zero(ctx, cond->type));
    }

    struct MirValue *lhs = mirgen_scalar(ctx, inst->then_value);
    struct MirValue *rhs = mirgen_scalar(ctx, inst->else_value);
    return mirgen_value_new(ctx, mir_emit_select(&ctx->builder, cond, lhs, rhs), inst->then_value->type);
}

static struct MirgenValue *mirgen_inst(struct Mirgen *ctx, struct HirInst *inst)
{
    switch (inst->kind) {
    case HIR_INST_ABS: {
        auto derived = container_of(inst, struct HirAbsInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_iabs(&ctx->builder, value, derived->poison), derived->value->type);
    }

    case HIR_INST_ACOS: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_acos(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_ADD: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        return mirgen_emit_add(ctx, derived);
    }

    case HIR_INST_ADD_OVERFLOW: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = derived->lhs->type;
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value, *overflow;
        if (hir_type_signed(type)) {
            value = mir_emit_sadd_overflow(&ctx->builder, lhs, rhs, &overflow);
        } else {
            value = mir_emit_uadd_overflow(&ctx->builder, lhs, rhs, &overflow);
        }

        mirgen_result_put(ctx, inst, 1, mirgen_value_new(ctx, overflow, hir_type_bool()));
        return mirgen_value_new(ctx, value, type);
    }

    case HIR_INST_ADD_SAT: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = hir_type_scalar(derived->lhs->type);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_signed(type)) {
            value = mir_emit_sadd_sat(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_uadd_sat(&ctx->builder, lhs, rhs);
        }

        return mirgen_value_new(ctx, value, derived->lhs->type);
    }

    case HIR_INST_ALLOCA: {
        auto derived = container_of(inst, struct HirAllocaInst, inst);
        return mirgen_alloca(ctx, derived->type);
    }

    case HIR_INST_ALLOCA_DYNAMIC: {
        auto derived = container_of(inst, struct HirAllocaDynamicInst, inst);
        struct MirValue *count = mirgen_scalar(ctx, derived->count);
        struct MirType *type = mirgen_memory_type(ctx, derived->type);
        struct MirValue *addr = mir_emit_alloca_dynamic(&ctx->builder, type, count, derived->alignment);
        return mirgen_value_new(ctx, addr, hir_type_pointer(ctx->source, derived->type));
    }

    case HIR_INST_AND: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_band(&ctx->builder, lhs, rhs), derived->lhs->type);
    }

    case HIR_INST_ASIN: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_asin(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_ASSUME: {
        auto derived = container_of(inst, struct HirAssumeInst, inst);
        mir_emit_assume(&ctx->builder, mirgen_scalar(ctx, derived->cond));
        return nullptr;
    }

    case HIR_INST_ASSUME_ALIGNED: {
        auto derived = container_of(inst, struct HirAssumeAlignedInst, inst);
        struct MirValue *addr = mirgen_scalar(ctx, derived->addr);
        struct MirValue *offset = derived->offset ? mirgen_scalar(ctx, derived->offset) : nullptr;
        mir_emit_assume_aligned(&ctx->builder, addr, derived->alignment, offset);
        return nullptr;
    }

    case HIR_INST_ASSUME_SEPARATE_STORAGE: {
        auto derived = container_of(inst, struct HirAssumeSeparateStorageInst, inst);
        struct MirValue *addr1 = mirgen_scalar(ctx, derived->addr1);
        struct MirValue *addr2 = mirgen_scalar(ctx, derived->addr2);
        mir_emit_assume_separate_storage(&ctx->builder, addr1, addr2);
        return nullptr;
    }

    case HIR_INST_ATAN: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_atan(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_ATAN2: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_atan2(&ctx->builder, lhs, rhs), derived->lhs->type);
    }

    case HIR_INST_ATOMIC_ADD_FETCH: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *old = mirgen_atomic_add(ctx, derived);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mirgen_add(ctx, derived->value->type, old, value), derived->value->type);
    }

    case HIR_INST_ATOMIC_AND_FETCH: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *old = mirgen_atomic_and(ctx, derived);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_band(&ctx->builder, old, value), derived->value->type);
    }

    case HIR_INST_ATOMIC_CLEAR: {
        auto derived = container_of(inst, struct HirAtomicFlagInst, inst);
        mirgen_emit_atomic_clear(ctx, derived);
        return nullptr;
    }

    case HIR_INST_ATOMIC_CMPXCHG: {
        auto derived = container_of(inst, struct HirCmpXchgInst, inst);
        return mirgen_emit_atomic_cmpxchg(ctx, derived);
    }

    case HIR_INST_ATOMIC_CMPXCHG_WEAK: {
        auto derived = container_of(inst, struct HirCmpXchgInst, inst);
        return mirgen_emit_atomic_cmpxchg_weak(ctx, derived);
    }

    case HIR_INST_ATOMIC_FETCH_ADD: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        return mirgen_value_new(ctx, mirgen_atomic_add(ctx, derived), derived->value->type);
    }

    case HIR_INST_ATOMIC_FETCH_AND: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        return mirgen_value_new(ctx, mirgen_atomic_and(ctx, derived), derived->value->type);
    }

    case HIR_INST_ATOMIC_FETCH_FMAXIMUM: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *addr = mirgen_scalar(ctx, derived->addr);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        u64 alignment = hir_type_pointee(derived->addr->type)->alignment;
        enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);
        struct MirValue *old = mir_emit_atomic_fmaximum(&ctx->builder, addr, value, alignment, ordering);
        return mirgen_value_new(ctx, old, derived->value->type);
    }

    case HIR_INST_ATOMIC_FETCH_FMAXIMUM_NUM: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *addr = mirgen_scalar(ctx, derived->addr);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        u64 alignment = hir_type_pointee(derived->addr->type)->alignment;
        enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);
        struct MirValue *old = mir_emit_atomic_fmaximumnum(&ctx->builder, addr, value, alignment, ordering);
        return mirgen_value_new(ctx, old, derived->value->type);
    }

    case HIR_INST_ATOMIC_FETCH_FMINIMUM: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *addr = mirgen_scalar(ctx, derived->addr);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        u64 alignment = hir_type_pointee(derived->addr->type)->alignment;
        enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);
        struct MirValue *old = mir_emit_atomic_fminimum(&ctx->builder, addr, value, alignment, ordering);
        return mirgen_value_new(ctx, old, derived->value->type);
    }

    case HIR_INST_ATOMIC_FETCH_FMINIMUM_NUM: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *addr = mirgen_scalar(ctx, derived->addr);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        u64 alignment = hir_type_pointee(derived->addr->type)->alignment;
        enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);
        struct MirValue *old = mir_emit_atomic_fminimumnum(&ctx->builder, addr, value, alignment, ordering);
        return mirgen_value_new(ctx, old, derived->value->type);
    }

    case HIR_INST_ATOMIC_FETCH_MAX: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        return mirgen_value_new(ctx, mirgen_atomic_max(ctx, derived), derived->value->type);
    }

    case HIR_INST_ATOMIC_FETCH_MIN: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        return mirgen_value_new(ctx, mirgen_atomic_min(ctx, derived), derived->value->type);
    }

    case HIR_INST_ATOMIC_FETCH_NAND: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        return mirgen_value_new(ctx, mirgen_atomic_nand(ctx, derived), derived->value->type);
    }

    case HIR_INST_ATOMIC_FETCH_OR: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        return mirgen_value_new(ctx, mirgen_atomic_or(ctx, derived), derived->value->type);
    }

    case HIR_INST_ATOMIC_FETCH_SUB: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        return mirgen_value_new(ctx, mirgen_atomic_sub(ctx, derived), derived->value->type);
    }

    case HIR_INST_ATOMIC_FETCH_UDEC: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *addr = mirgen_scalar(ctx, derived->addr);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        u64 alignment = hir_type_pointee(derived->addr->type)->alignment;
        enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);
        struct MirValue *old = mir_emit_atomic_udec_wrap(&ctx->builder, addr, value, alignment, ordering);
        return mirgen_value_new(ctx, old, derived->value->type);
    }

    case HIR_INST_ATOMIC_FETCH_UINC: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *addr = mirgen_scalar(ctx, derived->addr);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        u64 alignment = hir_type_pointee(derived->addr->type)->alignment;
        enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);
        struct MirValue *old = mir_emit_atomic_uinc_wrap(&ctx->builder, addr, value, alignment, ordering);
        return mirgen_value_new(ctx, old, derived->value->type);
    }

    case HIR_INST_ATOMIC_FETCH_XOR: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        return mirgen_value_new(ctx, mirgen_atomic_xor(ctx, derived), derived->value->type);
    }

    case HIR_INST_ATOMIC_MAX_FETCH: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        return mirgen_emit_atomic_max_fetch(ctx, derived);
    }

    case HIR_INST_ATOMIC_MIN_FETCH: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        return mirgen_emit_atomic_min_fetch(ctx, derived);
    }

    case HIR_INST_ATOMIC_NAND_FETCH: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *old = mirgen_atomic_nand(ctx, derived);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        struct MirValue *result = mir_emit_band(&ctx->builder, old, value);
        return mirgen_value_new(ctx, mir_emit_bnot(&ctx->builder, result), derived->value->type);
    }

    case HIR_INST_ATOMIC_OR_FETCH: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *old = mirgen_atomic_or(ctx, derived);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_bor(&ctx->builder, old, value), derived->value->type);
    }

    case HIR_INST_ATOMIC_SUB_FETCH: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *old = mirgen_atomic_sub(ctx, derived);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mirgen_sub(ctx, derived->value->type, old, value), derived->value->type);
    }

    case HIR_INST_ATOMIC_TEST_AND_SET: {
        auto derived = container_of(inst, struct HirAtomicFlagInst, inst);
        return mirgen_emit_atomic_test_and_set(ctx, derived);
    }

    case HIR_INST_ATOMIC_XCHG: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *addr = mirgen_scalar(ctx, derived->addr);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        u64 alignment = hir_type_pointee(derived->addr->type)->alignment;
        enum MirAtomicOrdering ordering = mirgen_ordering(inst->ordering);
        struct MirValue *old = mir_emit_atomic_xchg(&ctx->builder, addr, value, alignment, ordering);
        return mirgen_value_new(ctx, old, derived->value->type);
    }

    case HIR_INST_ATOMIC_XOR_FETCH: {
        auto derived = container_of(inst, struct HirAtomicRMWInst, inst);
        struct MirValue *old = mirgen_atomic_xor(ctx, derived);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_bxor(&ctx->builder, old, value), derived->value->type);
    }

    case HIR_INST_BITCAST: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        return mirgen_bitcast(ctx, mirgen_value(ctx, derived->value), derived->type);
    }

    case HIR_INST_BITREV: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_bitrev(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_BOOL_TO_FLOAT: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirType *type = mirgen_type(ctx, derived->type);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_fcvt_from_uint(&ctx->builder, value, type), derived->type);
    }

    case HIR_INST_BOOL_TO_INT: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);

        if (hir_type_scalar(derived->type)->size != 1) {
            value = mir_emit_uextend(&ctx->builder, value, mirgen_type(ctx, derived->type));
        }

        return mirgen_value_new(ctx, value, derived->type);
    }

    case HIR_INST_BR: {
        auto derived = container_of(inst, struct HirBrInst, inst);
        mir_emit_br(&ctx->builder, mirgen_block(ctx, derived->block));
        return nullptr;
    }

    case HIR_INST_BRIF: {
        auto derived = container_of(inst, struct HirBrIfInst, inst);
        struct MirValue *cond = mirgen_scalar(ctx, derived->cond);
        struct MirBlock *then_block = mirgen_block(ctx, derived->then_block);
        struct MirBlock *else_block = mirgen_block(ctx, derived->else_block);
        mir_emit_brif(&ctx->builder, cond, then_block, else_block);
        return nullptr;
    }

    case HIR_INST_BSWAP: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_bswap(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_CALL: {
        auto derived = container_of(inst, struct HirCallInst, inst);
        return mirgen_emit_call(ctx, derived);
    }

    case HIR_INST_CANONICALIZE: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_canonicalize(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_CEIL: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_ceil(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_CLMUL: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_clmul(&ctx->builder, lhs, rhs), derived->lhs->type);
    }

    case HIR_INST_CLRSB: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        return mirgen_emit_clrsb(ctx, derived);
    }

    case HIR_INST_CLZ: {
        auto derived = container_of(inst, struct HirCountZeroInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_clz(&ctx->builder, value, derived->is_zero_poison), derived->value->type);
    }

    case HIR_INST_COMPLEX_IMAG: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        auto complex = container_of(derived->value->type, struct HirComplexType, type);
        struct MirgenValue *value = mirgen_value(ctx, derived->value);
        return mirgen_value_new(ctx, value->imag, complex->elem);
    }

    case HIR_INST_COMPLEX_IMAG_PTR: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        return mirgen_complex_ptr(ctx, mirgen_value(ctx, derived->value), 1);
    }

    case HIR_INST_COMPLEX_REAL: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        auto complex = container_of(derived->value->type, struct HirComplexType, type);
        struct MirgenValue *value = mirgen_value(ctx, derived->value);
        return mirgen_value_new(ctx, value->real, complex->elem);
    }

    case HIR_INST_COMPLEX_REAL_PTR: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        return mirgen_complex_ptr(ctx, mirgen_value(ctx, derived->value), 0);
    }

    case HIR_INST_COS: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_cos(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_COSH: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_cosh(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_CTZ: {
        auto derived = container_of(inst, struct HirCountZeroInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_ctz(&ctx->builder, value, derived->is_zero_poison), derived->value->type);
    }

    case HIR_INST_DIV: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        return mirgen_emit_div(ctx, derived);
    }

    case HIR_INST_EQ: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        return mirgen_emit_eq(ctx, derived);
    }

    case HIR_INST_EXP: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_exp(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_EXP10: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_exp10(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_EXP2: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_exp2(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_EXTRACT_MEMBER: {
        auto derived = container_of(inst, struct HirExtractMemberInst, inst);
        return mirgen_emit_extract_member(ctx, derived);
    }

    case HIR_INST_FABS: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_fabs(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_FCOPYSIGN: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fcopysign(&ctx->builder, lhs, rhs), derived->lhs->type);
    }

    case HIR_INST_FENCE:
        mir_emit_fence(&ctx->builder, mirgen_ordering(inst->ordering));
        return nullptr;

    case HIR_INST_FENCE_SINGLETHREAD:
        mir_emit_fence_singlethread(&ctx->builder, mirgen_ordering(inst->ordering));
        return nullptr;

    case HIR_INST_FFS: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        return mirgen_emit_ffs(ctx, derived);
    }

    case HIR_INST_FLOATING: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirgenValue *value = mirgen_value(ctx, derived->value);
        return mirgen_value_new(ctx, mirgen_floating(ctx, value, derived->type), derived->type);
    }

    case HIR_INST_FLOAT_COMPLEX: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        return mirgen_emit_float_complex(ctx, derived);
    }

    case HIR_INST_FLOAT_COMPLEX_TO_BOOL: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        return mirgen_emit_float_complex_to_bool(ctx, derived);
    }

    case HIR_INST_FLOAT_COMPLEX_TO_INT_COMPLEX: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        return mirgen_emit_float_complex_to_int_complex(ctx, derived);
    }

    case HIR_INST_FLOAT_TO_BOOL: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        struct MirValue *zero = mirgen_zero(ctx, value->type);
        return mirgen_value_new(ctx, mir_emit_fcmp_une(&ctx->builder, value, zero), hir_type_bool());
    }

    case HIR_INST_FLOAT_TO_INT: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirgenValue *value = mirgen_value(ctx, derived->value);
        return mirgen_value_new(ctx, mirgen_float_to_int(ctx, value, derived->type), derived->type);
    }

    case HIR_INST_FLOOR: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_floor(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_FMA: {
        auto derived = container_of(inst, struct HirFMulAddInst, inst);
        struct MirValue *a = mirgen_scalar(ctx, derived->a);
        struct MirValue *b = mirgen_scalar(ctx, derived->b);
        struct MirValue *c = mirgen_scalar(ctx, derived->c);
        return mirgen_value_new(ctx, mir_emit_fma(&ctx->builder, a, b, c), derived->a->type);
    }

    case HIR_INST_FMAXIMUM: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fmaximum(&ctx->builder, lhs, rhs), derived->lhs->type);
    }

    case HIR_INST_FMAXIMUMNUM: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fmaximumnum(&ctx->builder, lhs, rhs), derived->lhs->type);
    }

    case HIR_INST_FMAXNUM: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fmaxnum(&ctx->builder, lhs, rhs), derived->lhs->type);
    }

    case HIR_INST_FMINIMUM: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fminimum(&ctx->builder, lhs, rhs), derived->lhs->type);
    }

    case HIR_INST_FMINIMUMNUM: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fminimumnum(&ctx->builder, lhs, rhs), derived->lhs->type);
    }

    case HIR_INST_FMINNUM: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fminnum(&ctx->builder, lhs, rhs), derived->lhs->type);
    }

    case HIR_INST_FMOD: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_frem(&ctx->builder, lhs, rhs), derived->lhs->type);
    }

    case HIR_INST_FMULADD: {
        auto derived = container_of(inst, struct HirFMulAddInst, inst);
        struct MirValue *a = mirgen_scalar(ctx, derived->a);
        struct MirValue *b = mirgen_scalar(ctx, derived->b);
        struct MirValue *c = mirgen_scalar(ctx, derived->c);
        return mirgen_value_new(ctx, mir_emit_fmuladd(&ctx->builder, a, b, c), derived->a->type);
    }

    case HIR_INST_FREXP: {
        auto derived = container_of(inst, struct HirFrexpInst, inst);
        u64 alignment = hir_type_pointee(derived->exp->type)->alignment;
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        struct MirValue *exp = mirgen_scalar(ctx, derived->exp);
        return mirgen_value_new(ctx, mir_emit_frexp(&ctx->builder, value, exp, alignment), derived->value->type);
    }

    case HIR_INST_FSHL: {
        auto derived = container_of(inst, struct HirFunnelShiftInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        struct MirValue *amount = mirgen_scalar(ctx, derived->amount);
        return mirgen_value_new(ctx, mir_emit_fshl(&ctx->builder, lhs, rhs, amount), derived->lhs->type);
    }

    case HIR_INST_FSHR: {
        auto derived = container_of(inst, struct HirFunnelShiftInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        struct MirValue *amount = mirgen_scalar(ctx, derived->amount);
        return mirgen_value_new(ctx, mir_emit_fshr(&ctx->builder, lhs, rhs, amount), derived->lhs->type);
    }

    case HIR_INST_GE: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = derived->lhs->type;
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_fcmp_oge(&ctx->builder, lhs, rhs);
        } else if (hir_type_signed(type)) {
            value = mir_emit_icmp_sge(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_icmp_uge(&ctx->builder, lhs, rhs);
        }

        return mirgen_value_new(ctx, value, hir_type_bool());
    }

    case HIR_INST_GET_BITFIELD: {
        auto derived = container_of(inst, struct HirGetBitfieldInst, inst);
        return mirgen_emit_get_bitfield(ctx, derived);
    }

    case HIR_INST_GET_ELEMENT: {
        auto derived = container_of(inst, struct HirGetElementInst, inst);
        struct MirgenValue *addr = mirgen_value(ctx, derived->addr);
        return mirgen_get_element(ctx, addr, mirgen_scalar(ctx, derived->index));
    }

    case HIR_INST_GET_MEMBER: {
        auto derived = container_of(inst, struct HirGetMemberInst, inst);
        return mirgen_get_member(ctx, mirgen_value(ctx, derived->addr), derived->index);
    }

    case HIR_INST_GT: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = derived->lhs->type;
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_fcmp_ogt(&ctx->builder, lhs, rhs);
        } else if (hir_type_signed(type)) {
            value = mir_emit_icmp_sgt(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_icmp_ugt(&ctx->builder, lhs, rhs);
        }

        return mirgen_value_new(ctx, value, hir_type_bool());
    }

    case HIR_INST_INSERT_MEMBER: {
        auto derived = container_of(inst, struct HirInsertMemberInst, inst);
        return mirgen_emit_insert_member(ctx, derived);
    }

    case HIR_INST_INTEGRAL: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirgenValue *value = mirgen_value(ctx, derived->value);
        return mirgen_value_new(ctx, mirgen_integral(ctx, value, derived->type), derived->type);
    }

    case HIR_INST_INT_COMPLEX: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        return mirgen_emit_int_complex(ctx, derived);
    }

    case HIR_INST_INT_COMPLEX_TO_BOOL: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        return mirgen_emit_int_complex_to_bool(ctx, derived);
    }

    case HIR_INST_INT_COMPLEX_TO_FLOAT_COMPLEX: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        return mirgen_emit_int_complex_to_float_complex(ctx, derived);
    }

    case HIR_INST_INT_TO_BOOL: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mirgen_int_to_bool(ctx, value), hir_type_bool());
    }

    case HIR_INST_INT_TO_FLOAT: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirgenValue *value = mirgen_value(ctx, derived->value);
        return mirgen_value_new(ctx, mirgen_int_to_float(ctx, value, derived->type), derived->type);
    }

    case HIR_INST_INT_TO_PTR: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirgenValue *value = mirgen_value(ctx, derived->value);
        return mirgen_value_new(ctx, mirgen_int_to_ptr(ctx, value, derived->type), derived->type);
    }

    case HIR_INST_IS_CONSTANT: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mirgen_record(ctx, mirgen_value(ctx, derived->value));
        return mirgen_value_new(ctx, mir_emit_is_constant(&ctx->builder, value), hir_type_bool());
    }

    case HIR_INST_IS_FP_CLASS: {
        auto derived = container_of(inst, struct HirIsFPClassInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);

        struct HirType *type = hir_type_bool();
        if (hir_type_is_vector(derived->value->type)) {
            auto vector = container_of(derived->value->type, struct HirVectorType, type);
            type = hir_type_vector(ctx->source, type, vector->count);
        }

        return mirgen_value_new(ctx, mir_emit_is_fp_class(&ctx->builder, value, derived->mask), type);
    }

    case HIR_INST_LDEXP: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *exp = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_ldexp(&ctx->builder, value, exp), derived->lhs->type);
    }

    case HIR_INST_LE: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = derived->lhs->type;
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_fcmp_ole(&ctx->builder, lhs, rhs);
        } else if (hir_type_signed(type)) {
            value = mir_emit_icmp_sle(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_icmp_ule(&ctx->builder, lhs, rhs);
        }

        return mirgen_value_new(ctx, value, hir_type_bool());
    }

    case HIR_INST_LLRINT: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirType *type = mirgen_type(ctx, derived->type);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_llrint(&ctx->builder, value, type), derived->type);
    }

    case HIR_INST_LLROUND: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirType *type = mirgen_type(ctx, derived->type);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_llround(&ctx->builder, value, type), derived->type);
    }

    case HIR_INST_LOAD: {
        auto derived = container_of(inst, struct HirLoadInst, inst);
        struct MirgenValue *addr = mirgen_value(ctx, derived->addr);
        return mirgen_load_ordered(ctx, addr, mirgen_ordering(inst->ordering));
    }

    case HIR_INST_LOG: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_log(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_LOG10: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_log10(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_LOG2: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_log2(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_LRINT: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirType *type = mirgen_type(ctx, derived->type);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_lrint(&ctx->builder, value, type), derived->type);
    }

    case HIR_INST_LROUND: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirType *type = mirgen_type(ctx, derived->type);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_lround(&ctx->builder, value, type), derived->type);
    }

    case HIR_INST_LT: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = derived->lhs->type;
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_fcmp_olt(&ctx->builder, lhs, rhs);
        } else if (hir_type_signed(type)) {
            value = mir_emit_icmp_slt(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_icmp_ult(&ctx->builder, lhs, rhs);
        }

        return mirgen_value_new(ctx, value, hir_type_bool());
    }

    case HIR_INST_MAX: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = hir_type_scalar(derived->lhs->type);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_fmaxnum(&ctx->builder, lhs, rhs);
        } else if (hir_type_signed(type)) {
            value = mir_emit_smax(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_umax(&ctx->builder, lhs, rhs);
        }

        return mirgen_value_new(ctx, value, derived->lhs->type);
    }

    case HIR_INST_MEMCPY: {
        auto derived = container_of(inst, struct HirMemCpyInst, inst);
        struct MirValue *dst = mirgen_scalar(ctx, derived->dst);
        struct MirValue *src = mirgen_scalar(ctx, derived->src);
        struct MirValue *len = mirgen_scalar(ctx, derived->len);
        u64 dst_alignment = hir_type_pointee(derived->dst->type)->alignment;
        u64 src_alignment = hir_type_pointee(derived->src->type)->alignment;
        mir_emit_memcpy(&ctx->builder, dst, dst_alignment, src, src_alignment, len);
        return nullptr;
    }

    case HIR_INST_MEMCPY_INLINE: {
        auto derived = container_of(inst, struct HirMemCpyInst, inst);
        struct MirValue *dst = mirgen_scalar(ctx, derived->dst);
        struct MirValue *src = mirgen_scalar(ctx, derived->src);
        struct MirValue *len = mirgen_scalar(ctx, derived->len);
        u64 dst_alignment = hir_type_pointee(derived->dst->type)->alignment;
        u64 src_alignment = hir_type_pointee(derived->src->type)->alignment;
        mir_emit_memcpy_inline(&ctx->builder, dst, dst_alignment, src, src_alignment, len);
        return nullptr;
    }

    case HIR_INST_MEMMOVE: {
        auto derived = container_of(inst, struct HirMemCpyInst, inst);
        struct MirValue *dst = mirgen_scalar(ctx, derived->dst);
        struct MirValue *src = mirgen_scalar(ctx, derived->src);
        struct MirValue *len = mirgen_scalar(ctx, derived->len);
        u64 dst_alignment = hir_type_pointee(derived->dst->type)->alignment;
        u64 src_alignment = hir_type_pointee(derived->src->type)->alignment;
        mir_emit_memmove(&ctx->builder, dst, dst_alignment, src, src_alignment, len);
        return nullptr;
    }

    case HIR_INST_MEMSET: {
        auto derived = container_of(inst, struct HirMemSetInst, inst);
        struct MirValue *dst = mirgen_scalar(ctx, derived->dst);
        struct MirValue *val = mirgen_scalar(ctx, derived->val);
        struct MirValue *len = mirgen_scalar(ctx, derived->len);
        mir_emit_memset(&ctx->builder, dst, val, len, hir_type_pointee(derived->dst->type)->alignment);
        return nullptr;
    }

    case HIR_INST_MEMSET_INLINE: {
        auto derived = container_of(inst, struct HirMemSetInst, inst);
        struct MirValue *dst = mirgen_scalar(ctx, derived->dst);
        struct MirValue *val = mirgen_scalar(ctx, derived->val);
        struct MirValue *len = mirgen_scalar(ctx, derived->len);
        mir_emit_memset_inline(&ctx->builder, dst, val, len, hir_type_pointee(derived->dst->type)->alignment);
        return nullptr;
    }

    case HIR_INST_MIN: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = hir_type_scalar(derived->lhs->type);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_fminnum(&ctx->builder, lhs, rhs);
        } else if (hir_type_signed(type)) {
            value = mir_emit_smin(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_umin(&ctx->builder, lhs, rhs);
        }

        return mirgen_value_new(ctx, value, derived->lhs->type);
    }

    case HIR_INST_MINUS: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        return mirgen_emit_minus(ctx, derived);
    }

    case HIR_INST_MODF: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);

        struct MirValue *integral;
        struct MirValue *fraction = mir_emit_modf(&ctx->builder, value, &integral);

        mirgen_result_put(ctx, inst, 1, mirgen_value_new(ctx, integral, derived->value->type));
        return mirgen_value_new(ctx, fraction, derived->value->type);
    }

    case HIR_INST_MUL: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        return mirgen_emit_mul(ctx, derived);
    }

    case HIR_INST_MUL_OVERFLOW: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = derived->lhs->type;
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value, *overflow;
        if (hir_type_signed(type)) {
            value = mir_emit_smul_overflow(&ctx->builder, lhs, rhs, &overflow);
        } else {
            value = mir_emit_umul_overflow(&ctx->builder, lhs, rhs, &overflow);
        }

        mirgen_result_put(ctx, inst, 1, mirgen_value_new(ctx, overflow, hir_type_bool()));
        return mirgen_value_new(ctx, value, type);
    }

    case HIR_INST_NE: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        return mirgen_emit_ne(ctx, derived);
    }

    case HIR_INST_NEARBYINT: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_nearbyint(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_NOT: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        return mirgen_emit_not(ctx, derived);
    }

    case HIR_INST_OBJECT_SIZE: {
        auto derived = container_of(inst, struct HirObjectSizeInst, inst);
        struct MirValue *addr = mirgen_scalar(ctx, derived->addr);
        struct MirValue *size = mir_emit_object_size(&ctx->builder, addr, derived->min, true, derived->dynamic);
        return mirgen_value_new(ctx, size, hir_type_u64());
    }

    case HIR_INST_ONE: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fcmp_one(&ctx->builder, lhs, rhs), hir_type_bool());
    }

    case HIR_INST_OR: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_bor(&ctx->builder, lhs, rhs), derived->lhs->type);
    }

    case HIR_INST_ORD: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fcmp_ord(&ctx->builder, lhs, rhs), hir_type_bool());
    }

    case HIR_INST_PARAMS:
        mirgen_emit_params(ctx, inst);
        return nullptr;

    case HIR_INST_PARITY: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        return mirgen_emit_parity(ctx, derived);
    }

    case HIR_INST_PDEP: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_pdep(&ctx->builder, lhs, rhs), derived->lhs->type);
    }

    case HIR_INST_PEXT: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_pext(&ctx->builder, lhs, rhs), derived->lhs->type);
    }

    case HIR_INST_PHI: {
        auto derived = container_of(inst, struct HirPhiInst, inst);
        return mirgen_emit_phi(ctx, derived);
    }

    case HIR_INST_POPCNT: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_popcnt(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_POW: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_pow(&ctx->builder, lhs, rhs), derived->lhs->type);
    }

    case HIR_INST_POWI: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *exp = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_powi(&ctx->builder, value, exp), derived->lhs->type);
    }

    case HIR_INST_PTRMASK: {
        auto derived = container_of(inst, struct HirPtrMaskInst, inst);
        struct MirValue *addr = mirgen_scalar(ctx, derived->addr);
        struct MirValue *mask = mirgen_scalar(ctx, derived->mask);
        return mirgen_value_new(ctx, mir_emit_ptrmask(&ctx->builder, addr, mask), derived->addr->type);
    }

    case HIR_INST_PTR_STRIDE: {
        auto derived = container_of(inst, struct HirGetElementInst, inst);
        struct MirgenValue *addr = mirgen_value(ctx, derived->addr);
        return mirgen_ptr_stride(ctx, addr, mirgen_scalar(ctx, derived->index));
    }

    case HIR_INST_PTR_TO_BOOL: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_icmp_ne_imm(&ctx->builder, value, u64_to_mpi(0)), hir_type_bool());
    }

    case HIR_INST_PTR_TO_INT: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        struct MirType *type = mirgen_type(ctx, derived->type);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        return mirgen_value_new(ctx, mir_emit_ptrtoint(&ctx->builder, value, type), derived->type);
    }

    case HIR_INST_REDUCE_ADD: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_reduce_add(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, hir_type_scalar(derived->value->type));
    }

    case HIR_INST_REDUCE_AND: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_reduce_and(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, hir_type_scalar(derived->value->type));
    }

    case HIR_INST_REDUCE_FADD: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *start = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *vec = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_reduce_fadd(&ctx->builder, start, vec), derived->lhs->type);
    }

    case HIR_INST_REDUCE_FMAXIMUM: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_reduce_fmaximum(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, hir_type_scalar(derived->value->type));
    }

    case HIR_INST_REDUCE_FMINIMUM: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_reduce_fminimum(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, hir_type_scalar(derived->value->type));
    }

    case HIR_INST_REDUCE_MAX: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct HirType *type = hir_type_scalar(derived->value->type);
        struct MirValue *vec = mirgen_scalar(ctx, derived->value);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_reduce_fmax(&ctx->builder, vec);
        } else if (hir_type_signed(type)) {
            value = mir_emit_reduce_smax(&ctx->builder, vec);
        } else {
            value = mir_emit_reduce_umax(&ctx->builder, vec);
        }

        return mirgen_value_new(ctx, value, type);
    }

    case HIR_INST_REDUCE_MIN: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct HirType *type = hir_type_scalar(derived->value->type);
        struct MirValue *vec = mirgen_scalar(ctx, derived->value);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_reduce_fmin(&ctx->builder, vec);
        } else if (hir_type_signed(type)) {
            value = mir_emit_reduce_smin(&ctx->builder, vec);
        } else {
            value = mir_emit_reduce_umin(&ctx->builder, vec);
        }

        return mirgen_value_new(ctx, value, type);
    }

    case HIR_INST_REDUCE_MUL: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_reduce_mul(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, hir_type_scalar(derived->value->type));
    }

    case HIR_INST_REDUCE_OR: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_reduce_or(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, hir_type_scalar(derived->value->type));
    }

    case HIR_INST_REDUCE_XOR: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_reduce_xor(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, hir_type_scalar(derived->value->type));
    }

    case HIR_INST_REM: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = hir_type_scalar(derived->lhs->type);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_signed(type)) {
            value = mir_emit_srem(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_urem(&ctx->builder, lhs, rhs);
        }

        return mirgen_value_new(ctx, value, derived->lhs->type);
    }

    case HIR_INST_RETURN: {
        auto derived = container_of(inst, struct HirReturnInst, inst);
        mirgen_emit_return(ctx, derived);
        return nullptr;
    }

    case HIR_INST_RETURN_IMPLICIT:
        mirgen_emit_return_implicit(ctx);
        return nullptr;

    case HIR_INST_RINT: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_rint(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_ROTATE_LEFT: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *amount = rotate_amount(ctx, derived);
        return mirgen_value_new(ctx, mir_emit_rotl(&ctx->builder, value, amount), derived->lhs->type);
    }

    case HIR_INST_ROTATE_RIGHT: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *amount = rotate_amount(ctx, derived);
        return mirgen_value_new(ctx, mir_emit_rotr(&ctx->builder, value, amount), derived->lhs->type);
    }

    case HIR_INST_ROUND: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_round(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_ROUNDEVEN: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_roundeven(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_SELECT: {
        auto derived = container_of(inst, struct HirSelectInst, inst);
        return mirgen_emit_select(ctx, derived);
    }

    case HIR_INST_SET_BITFIELD: {
        auto derived = container_of(inst, struct HirSetBitfieldInst, inst);
        return mirgen_emit_set_bitfield(ctx, derived);
    }

    case HIR_INST_SHL: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *amount = shift_amount(ctx, derived);
        return mirgen_value_new(ctx, mir_emit_ishl(&ctx->builder, value, amount), derived->lhs->type);
    }

    case HIR_INST_SHR: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = derived->lhs->type;
        struct MirValue *value = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *amount = shift_amount(ctx, derived);

        if (hir_type_signed(hir_type_scalar(type)))
            return mirgen_value_new(ctx, mir_emit_sshr(&ctx->builder, value, amount), type);

        return mirgen_value_new(ctx, mir_emit_ushr(&ctx->builder, value, amount), type);
    }

    case HIR_INST_SIN: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_sin(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_SINCOS: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);

        struct MirValue *cos;
        struct MirValue *sin = mir_emit_sincos(&ctx->builder, value, &cos);

        mirgen_result_put(ctx, inst, 1, mirgen_value_new(ctx, cos, derived->value->type));
        return mirgen_value_new(ctx, sin, derived->value->type);
    }

    case HIR_INST_SINCOSPI: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);

        struct MirValue *cos;
        struct MirValue *sin = mir_emit_sincospi(&ctx->builder, value, &cos);

        mirgen_result_put(ctx, inst, 1, mirgen_value_new(ctx, cos, derived->value->type));
        return mirgen_value_new(ctx, sin, derived->value->type);
    }

    case HIR_INST_SINH: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_sinh(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_SQRT: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_sqrt(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_STORE: {
        auto derived = container_of(inst, struct HirStoreInst, inst);
        mirgen_emit_store(ctx, derived);
        return nullptr;
    }

    case HIR_INST_SUB: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        return mirgen_emit_sub(ctx, derived);
    }

    case HIR_INST_SUB_OVERFLOW: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = derived->lhs->type;
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value, *overflow;
        if (hir_type_signed(type)) {
            value = mir_emit_ssub_overflow(&ctx->builder, lhs, rhs, &overflow);
        } else {
            value = mir_emit_usub_overflow(&ctx->builder, lhs, rhs, &overflow);
        }

        mirgen_result_put(ctx, inst, 1, mirgen_value_new(ctx, overflow, hir_type_bool()));
        return mirgen_value_new(ctx, value, type);
    }

    case HIR_INST_SUB_SAT: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct HirType *type = hir_type_scalar(derived->lhs->type);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_signed(type)) {
            value = mir_emit_ssub_sat(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_usub_sat(&ctx->builder, lhs, rhs);
        }

        return mirgen_value_new(ctx, value, derived->lhs->type);
    }

    case HIR_INST_SWITCH: {
        auto derived = container_of(inst, struct HirSwitchInst, inst);
        mirgen_emit_switch(ctx, derived);
        return nullptr;
    }

    case HIR_INST_TAN: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_tan(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_TANH: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_tanh(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_TRUNC: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        struct MirValue *value = mir_emit_trunc(&ctx->builder, mirgen_scalar(ctx, derived->value));
        return mirgen_value_new(ctx, value, derived->value->type);
    }

    case HIR_INST_UEQ: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fcmp_ueq(&ctx->builder, lhs, rhs), hir_type_bool());
    }

    case HIR_INST_UGE: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fcmp_uge(&ctx->builder, lhs, rhs), hir_type_bool());
    }

    case HIR_INST_UGT: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fcmp_ugt(&ctx->builder, lhs, rhs), hir_type_bool());
    }

    case HIR_INST_ULE: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fcmp_ule(&ctx->builder, lhs, rhs), hir_type_bool());
    }

    case HIR_INST_ULT: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fcmp_ult(&ctx->builder, lhs, rhs), hir_type_bool());
    }

    case HIR_INST_UNO: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_fcmp_uno(&ctx->builder, lhs, rhs), hir_type_bool());
    }

    case HIR_INST_UNREACHABLE:
        mir_emit_unreachable(&ctx->builder);
        return nullptr;

    case HIR_INST_VA_ARG: {
        auto derived = container_of(inst, struct HirVAArgInst, inst);
        return mirgen_emit_va_arg(ctx, derived);
    }

    case HIR_INST_VA_COPY: {
        auto derived = container_of(inst, struct HirVACopyInst, inst);
        struct MirValue *dst = mirgen_scalar(ctx, derived->dst);
        struct MirValue *src = mirgen_scalar(ctx, derived->src);
        mir_emit_va_copy(&ctx->builder, dst, src);
        return nullptr;
    }

    case HIR_INST_VA_END: {
        auto derived = container_of(inst, struct HirVAInst, inst);
        mir_emit_va_end(&ctx->builder, mirgen_scalar(ctx, derived->addr));
        return nullptr;
    }

    case HIR_INST_VA_START: {
        auto derived = container_of(inst, struct HirVAInst, inst);
        mir_emit_va_start(&ctx->builder, mirgen_scalar(ctx, derived->addr));
        return nullptr;
    }

    case HIR_INST_VEC_EQ: {
        auto derived = container_of(inst, struct HirVecCompareInst, inst);
        struct HirType *type = hir_type_scalar(derived->lhs->type);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return vec_compare_result(ctx, derived, mirgen_eq(ctx, type, lhs, rhs));
    }

    case HIR_INST_VEC_EXTRACT: {
        auto derived = container_of(inst, struct HirVecExtractInst, inst);
        struct HirType *elem = hir_type_scalar(derived->vec->type);
        struct MirValue *vec = mirgen_scalar(ctx, derived->vec);
        struct MirValue *index = mirgen_scalar(ctx, derived->index);
        return mirgen_value_new(ctx, mir_emit_extract_element(&ctx->builder, vec, index), elem);
    }

    case HIR_INST_VEC_GE: {
        auto derived = container_of(inst, struct HirVecCompareInst, inst);
        struct HirType *type = hir_type_scalar(derived->lhs->type);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_fcmp_oge(&ctx->builder, lhs, rhs);
        } else if (hir_type_signed(type)) {
            value = mir_emit_icmp_sge(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_icmp_uge(&ctx->builder, lhs, rhs);
        }

        return vec_compare_result(ctx, derived, value);
    }

    case HIR_INST_VEC_GT: {
        auto derived = container_of(inst, struct HirVecCompareInst, inst);
        struct HirType *type = hir_type_scalar(derived->lhs->type);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_fcmp_ogt(&ctx->builder, lhs, rhs);
        } else if (hir_type_signed(type)) {
            value = mir_emit_icmp_sgt(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_icmp_ugt(&ctx->builder, lhs, rhs);
        }

        return vec_compare_result(ctx, derived, value);
    }

    case HIR_INST_VEC_INSERT: {
        auto derived = container_of(inst, struct HirVecInsertInst, inst);
        struct MirValue *vec = mirgen_scalar(ctx, derived->vec);
        struct MirValue *value = mirgen_scalar(ctx, derived->value);
        struct MirValue *index = mirgen_scalar(ctx, derived->index);
        return mirgen_value_new(ctx, mir_emit_insert_element(&ctx->builder, vec, value, index), derived->vec->type);
    }

    case HIR_INST_VEC_LE: {
        auto derived = container_of(inst, struct HirVecCompareInst, inst);
        struct HirType *type = hir_type_scalar(derived->lhs->type);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_fcmp_ole(&ctx->builder, lhs, rhs);
        } else if (hir_type_signed(type)) {
            value = mir_emit_icmp_sle(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_icmp_ule(&ctx->builder, lhs, rhs);
        }

        return vec_compare_result(ctx, derived, value);
    }

    case HIR_INST_VEC_LT: {
        auto derived = container_of(inst, struct HirVecCompareInst, inst);
        struct HirType *type = hir_type_scalar(derived->lhs->type);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);

        struct MirValue *value;
        if (hir_type_is_floating(type)) {
            value = mir_emit_fcmp_olt(&ctx->builder, lhs, rhs);
        } else if (hir_type_signed(type)) {
            value = mir_emit_icmp_slt(&ctx->builder, lhs, rhs);
        } else {
            value = mir_emit_icmp_ult(&ctx->builder, lhs, rhs);
        }

        return vec_compare_result(ctx, derived, value);
    }

    case HIR_INST_VEC_NE: {
        auto derived = container_of(inst, struct HirVecCompareInst, inst);
        struct HirType *type = hir_type_scalar(derived->lhs->type);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return vec_compare_result(ctx, derived, mirgen_ne(ctx, type, lhs, rhs));
    }

    case HIR_INST_VEC_SHUFFLE: {
        auto derived = container_of(inst, struct HirVecShuffleInst, inst);
        struct HirType *elem = hir_type_scalar(derived->vec1->type);
        struct MirValue *vec1 = mirgen_scalar(ctx, derived->vec1);
        struct MirValue *vec2 = mirgen_scalar(ctx, derived->vec2);
        struct MirValue *value = mir_emit_shuffle_vector(&ctx->builder, vec1, vec2, derived->indices, derived->count);
        return mirgen_value_new(ctx, value, hir_type_vector(ctx->source, elem, derived->count));
    }

    case HIR_INST_VEC_SHUFFLE_DYNAMIC: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        return mirgen_emit_vec_shuffle_dynamic(ctx, derived);
    }

    case HIR_INST_VEC_SPLAT: {
        auto derived = container_of(inst, struct HirCastInst, inst);
        return mirgen_emit_vec_splat(ctx, derived);
    }

    case HIR_INST_VEC_TERNARY: {
        auto derived = container_of(inst, struct HirSelectInst, inst);
        return mirgen_emit_vec_ternary(ctx, derived);
    }

    case HIR_INST_XOR: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        struct MirValue *lhs = mirgen_scalar(ctx, derived->lhs);
        struct MirValue *rhs = mirgen_scalar(ctx, derived->rhs);
        return mirgen_value_new(ctx, mir_emit_bxor(&ctx->builder, lhs, rhs), derived->lhs->type);
    }

    default:
        unreachable();
    }
}

static void mirgen_block_insts(struct Mirgen *ctx, struct HirBlock *block)
{
    struct MirgenBlock *target = mirgen_get(ctx, block);

    struct HirInst *inst;
    list_for_each_entry (inst, &block->insts, node) {
        struct MirgenValue *value = mirgen_inst(ctx, inst);
        if (value)
            mirgen_result_put(ctx, inst, 0, value);

        if (ctx->builder.current) {
            target->last = ctx->builder.current;
        }
    }
}

static void mirgen_phi_incomings(struct Mirgen *ctx, struct HirPhiInst *phi)
{
    struct MirgenValue *result = mirgen_result(ctx, &phi->inst, 0);

    struct HirPhiIncoming *it;
    list_for_each_entry (it, &phi->incomings, node) {
        struct MirgenBlock *pred = mirgen_get(ctx, it->block);
        struct MirgenValue *value = mirgen_value(ctx, it->value);
        mir_phi_add_incoming(&ctx->builder, result->real, pred->last, value->real);

        if (result->imag)
            mir_phi_add_incoming(&ctx->builder, result->imag, pred->last, value->imag);
    }
}

static void mirgen_function(struct Mirgen *ctx, struct HirFunction *function)
{
    if (list_empty(&function->blocks))
        return;

    struct HirFunctionType *type = function->type;
    ctx->abi = abi_function_info(ctx->source, type->result, type->params, type->count, type->count);
    mir_builder_init(&ctx->builder, ctx->module, mirgen_get(ctx, function));

    auto entry = list_first_entry(&function->blocks, struct HirBlock, node);
    mir_builder_append(&ctx->builder, mirgen_block(ctx, entry));

    ctx->epilog = mir_block_new(&ctx->builder);
    ctx->result = function_result_init(ctx);
    mirgen_block_insts(ctx, entry);

    struct HirBlock *it = entry;
    list_for_each_entry_continue (it, &function->blocks, node) {
        mir_builder_append(&ctx->builder, mirgen_block(ctx, it));
        mirgen_block_insts(ctx, it);
    }

    list_for_each_entry (it, &function->blocks, node) {
        struct HirInst *inst;
        list_for_each_entry (inst, &it->insts, node) {
            if (inst->kind != HIR_INST_PHI)
                break;

            auto phi = container_of(inst, struct HirPhiInst, inst);
            mirgen_phi_incomings(ctx, phi);
        }
    }

    function_end(ctx);
}

void mirgen_module(struct MirModule *ctx, struct HirModule *module)
{
    mir_module_init(ctx, module->target);

    struct Mirgen gen;
    mirgen_init(&gen, ctx, module);

    struct HirFunction *function;
    list_for_each_entry (function, &module->functions, node) {
        struct HirFunctionType *type = function->type;
        struct FunctionInfo *abi = abi_function_info(module, type->result, type->params, type->count, type->count);

        enum MirLinkageKind linkage = mirgen_linkage(function->linkage);
        struct MirType *mir_type = &mirgen_function_type(&gen, abi, type->variadic)->type;
        struct MirSymbol *symbol = mir_symbol_new(ctx, mir_type, linkage, function->name, function->mangling);
        mirgen_put(&gen, function, mir_module_function(ctx, symbol, function->always_inline));
    }

    struct HirGlobal *global;
    list_for_each_entry (global, &module->globals, node) {
        struct MirType *type = mirgen_memory_type(&gen, global->type);

        struct MirValue *value = nullptr;
        if (global->init) {
            value = mirgen_storage_constant(&gen, global->type, global->init);
            type = value->type;
        } else if (global->linkage != HIR_LINKAGE_IMPORT) {
            value = mirgen_zero(&gen, type);
        }

        enum MirLinkageKind linkage = mirgen_linkage(global->linkage);
        struct MirSymbol *symbol = mir_symbol_new(ctx, type, linkage, global->name, global->mangling);
        mirgen_put(&gen, global, mir_module_global(ctx, symbol, value, global->type->alignment, global->constant));
    }

    list_for_each_entry (function, &module->functions, node) {
        mirgen_function(&gen, function);
    }

    mirgen_dispose(&gen);
}
