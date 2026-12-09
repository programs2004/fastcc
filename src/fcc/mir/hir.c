#include "hir.h"

#include "aarch64.h"
#include "abi.h"
#include "printf.h"
#include "target.h"
#include "x86_64.h"

#include "linux/align.h"
#include "linux/ilog2.h"
#include "linux/math.h"
#include "linux/minmax.h"
#include "linux/overflow.h"
#include "linux/stringhash.h"

#include <assert.h>
#include <string.h>

void hir_module_init(struct HirModule *ctx, struct target *target)
{
    hash_init(ctx->symbols);
    arena_init(&ctx->arena);
    mir_module_init(&ctx->module, target);
}

void hir_module_dispose(struct HirModule *ctx)
{
    arena_dispose(&ctx->arena);
    mir_module_dispose(&ctx->module);
}

struct HirType *hir_type_bool(void)
{
    static struct HirType type = {HIR_TYPE_BOOL, 1, 1};
    return &type;
}

struct HirType *hir_type_void(void)
{
    static struct HirType type = {HIR_TYPE_VOID, 0, 1};
    return &type;
}

struct HirType *hir_type_f16(void)
{
    static struct HirType type = {HIR_TYPE_F16, 16, 2};
    return &type;
}

struct HirType *hir_type_f32(void)
{
    static struct HirType type = {HIR_TYPE_F32, 32, 4};
    return &type;
}

struct HirType *hir_type_f64(void)
{
    static struct HirType type = {HIR_TYPE_F64, 64, 8};
    return &type;
}

struct HirType *hir_type_f80(void)
{
    static struct HirType type = {HIR_TYPE_F80, 80, 16};
    return &type;
}

struct HirType *hir_type_f128(void)
{
    static struct HirType type = {HIR_TYPE_F128, 128, 16};
    return &type;
}

struct HirType *hir_type_pointer(struct HirModule *ctx, struct HirType *pointee)
{
    struct HirPointerType *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = HIR_TYPE_POINTER;
    new->size = 64;
    new->alignment = 8;
    new->pointee = pointee;
    return &new->type;
}

struct HirType *hir_type_i8(void)
{
    static struct HirIntegerType type = {
        .type = {HIR_TYPE_INTEGER, 8, 1},
        .IsBitInt = false,
        .IsSigned = true,
    };
    return &type.type;
}

struct HirType *hir_type_u8(void)
{
    static struct HirIntegerType type = {
        .type = {HIR_TYPE_INTEGER, 8, 1},
        .IsBitInt = false,
        .IsSigned = false,
    };
    return &type.type;
}

struct HirType *hir_type_i16(void)
{
    static struct HirIntegerType type = {
        .type = {HIR_TYPE_INTEGER, 16, 2},
        .IsBitInt = false,
        .IsSigned = true,
    };
    return &type.type;
}

struct HirType *hir_type_u16(void)
{
    static struct HirIntegerType type = {
        .type = {HIR_TYPE_INTEGER, 16, 2},
        .IsBitInt = false,
        .IsSigned = false,
    };
    return &type.type;
}

struct HirType *hir_type_i32(void)
{
    static struct HirIntegerType type = {
        .type = {HIR_TYPE_INTEGER, 32, 4},
        .IsBitInt = false,
        .IsSigned = true,
    };
    return &type.type;
}

struct HirType *hir_type_u32(void)
{
    static struct HirIntegerType type = {
        .type = {HIR_TYPE_INTEGER, 32, 4},
        .IsBitInt = false,
        .IsSigned = false,
    };
    return &type.type;
}

struct HirType *hir_type_i64(void)
{
    static struct HirIntegerType type = {
        .type = {HIR_TYPE_INTEGER, 64, 8},
        .IsBitInt = false,
        .IsSigned = true,
    };
    return &type.type;
}

struct HirType *hir_type_u64(void)
{
    static struct HirIntegerType type = {
        .type = {HIR_TYPE_INTEGER, 64, 8},
        .IsBitInt = false,
        .IsSigned = false,
    };
    return &type.type;
}

struct HirType *hir_type_i128(void)
{
    static struct HirIntegerType type = {
        .type = {HIR_TYPE_INTEGER, 128, 16},
        .IsBitInt = false,
        .IsSigned = true,
    };
    return &type.type;
}

struct HirType *hir_type_u128(void)
{
    static struct HirIntegerType type = {
        .type = {HIR_TYPE_INTEGER, 128, 16},
        .IsBitInt = false,
        .IsSigned = false,
    };
    return &type.type;
}

struct HirType *hir_type_integer(struct HirModule *ctx, u64 size, u64 alignment, bool IsBitInt, bool IsSigned)
{
    struct HirIntegerType *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = HIR_TYPE_INTEGER;
    new->size = size;
    new->alignment = alignment;
    new->IsBitInt = IsBitInt;
    new->IsSigned = IsSigned;
    return &new->type;
}

struct HirType *hir_type_complex(struct HirModule *ctx, struct HirType *elem)
{
    struct HirComplexType *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = HIR_TYPE_COMPLEX;
    new->size = elem->size * 2;
    new->alignment = elem->alignment;
    new->elem = elem;
    return &new->type;
}

struct HirType *hir_type_array(struct HirModule *ctx, struct HirType *elem, u64 count)
{
    u64 bytes = ALIGN(DIV_ROUND_UP(elem->size, 8), elem->alignment) * 8;
    struct HirArrayType *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = HIR_TYPE_ARRAY;
    new->size = bytes * count;
    new->elem = elem;
    new->count = count;
    new->alignment = elem->alignment;
    return &new->type;
}

struct HirFieldInfo *hir_type_field(struct HirModule *ctx, struct HirType *type, u64 size, u64 offset, bool IsBitField,
                                    bool IsUnnamedBitField)
{
    struct HirFieldInfo *new = arena_bump(&ctx->arena, sizeof *new);
    new->size = size;
    new->type = type;
    new->offset = offset;
    new->IsBitField = IsBitField;
    new->IsUnnamedBitField = IsUnnamedBitField;
    INIT_LIST_HEAD(&new->node);
    return new;
}

static struct HirFieldInfo *type_field_at(struct HirRecordType *type, size_t index)
{
    struct HirFieldInfo *it;
    list_for_each_entry (it, &type->fields, node) {
        if (index-- == 0)
            return it;
    }

    unreachable();
}

static bool hir_type_is_signed(struct HirType *type)
{
    if (hir_type_is_bool(type))
        return false;

    if (!hir_type_is_integer(type))
        return false;

    return container_of(type, struct HirIntegerType, type)->IsSigned;
}

static struct BitFieldInfo *hir_union_bitfield(struct HirModule *ctx, struct HirRecordType *type,
                                               struct HirFieldInfo *field)
{
    u64 size = ALIGN(field->size, 8);
    struct HirType *storage = hir_type_integer(ctx, size, type->alignment, false, hir_type_is_signed(field->type));

    struct BitFieldInfo *new = arena_bump(&ctx->arena, sizeof *new);
    new->size = field->size;
    new->offset = 0;
    new->type = field->type;
    new->storage = storage;

    return new;
}

struct BitFieldStorage {
    u64 size;
    u64 offset;
};

static u64 type_sizeof(struct HirType *type)
{
    return ALIGN(DIV_ROUND_UP(type->size, 8), type->alignment);
}

static bool bitfield_nonzero(struct HirFieldInfo *field)
{
    return field->IsBitField && field->size != 0;
}

static struct BitFieldStorage bitfield_storage_type(struct HirRecordType *type, struct HirFieldInfo *field)
{
    u64 lo = field->offset;

    struct HirFieldInfo *it = field;
    list_for_each_entry_continue_reverse (it, &type->fields, node) {
        if (!bitfield_nonzero(it) || it->size + it->offset != lo)
            break;

        lo = it->offset;
    }

    lo = ALIGN_DOWN(lo, 8);

    u64 hi = field->size + field->offset;
    u64 boundary = type_sizeof(&type->type) * 8;

    it = field;
    list_for_each_entry_continue (it, &type->fields, node) {
        if (!bitfield_nonzero(it) || it->offset != hi) {
            boundary = it->offset;
            break;
        }

        hi = it->size + it->offset;
    }

    while (lo < hi) {
        u64 available = boundary - lo;
        assert(available >= 8);

        u64 size = max(zu(8), min(roundup_pow_of_two(hi - lo), rounddown_pow_of_two(available)));
        if (field->offset < size + lo)
            return (struct BitFieldStorage){size, lo};

        lo += size;
    }

    unreachable();
}

static struct BitFieldInfo *hir_struct_bitfield(struct HirModule *ctx, struct HirRecordType *record,
                                                struct HirFieldInfo *field)
{
    struct BitFieldStorage layout = bitfield_storage_type(record, field);
    u64 offset = layout.offset / 8;

    u64 alignment = record->alignment;
    if (offset > 0) {
        alignment = min(alignment, offset & -offset);
    }

    struct HirType *storage = hir_type_integer(ctx, layout.size, alignment, false, hir_type_is_signed(field->type));

    struct BitFieldInfo *new = arena_bump(&ctx->arena, sizeof *new);
    new->size = field->size;
    new->offset = field->offset - layout.offset;
    new->type = field->type;
    new->storage = storage;

    return new;
}

struct BitFieldInfo *hir_type_bitfield(struct HirModule *ctx, struct HirType *type, size_t index)
{
    assert(hir_type_is_record(type));
    auto record = container_of(type, struct HirRecordType, type);

    struct HirFieldInfo *field = type_field_at(record, index);
    if (!field->IsBitField || field->size == 0)
        return nullptr;

    if (record->IsUnion)
        return hir_union_bitfield(ctx, record, field);

    return hir_struct_bitfield(ctx, record, field);
}

struct HirType *hir_type_struct(struct HirModule *ctx, u64 size, u64 alignment)
{
    struct HirRecordType *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = HIR_TYPE_RECORD;
    new->size = size;
    new->IsUnion = false;
    new->alignment = alignment;
    INIT_LIST_HEAD(&new->fields);
    return &new->type;
}

struct HirType *hir_type_union(struct HirModule *ctx, u64 size, u64 alignment)
{
    struct HirRecordType *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = HIR_TYPE_RECORD;
    new->size = size;
    new->IsUnion = true;
    new->alignment = alignment;
    INIT_LIST_HEAD(&new->fields);
    return &new->type;
}

struct HirType *hir_type_vector(struct HirModule *ctx, struct HirType *elem, u32 count)
{
    struct target *target = ctx->module.target;
    u64 bits = hir_type_is_bool(elem) ? max(count, u32(8)) : type_sizeof(elem) * 8 * count;
    u64 size = roundup_pow_of_two(bits);

    struct HirVectorType *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = HIR_TYPE_VECTOR;
    new->size = size;
    new->alignment = target_aarch64(target) || target_darwin(target) ? min(size / 8, u64(16)) : size / 8;
    new->elem = elem;
    new->count = count;
    return &new->type;
}

struct HirType *hir_type_function(struct HirModule *ctx, struct HirType *result, struct HirType *params[], size_t count,
                                  bool variadic)
{
    struct HirFunctionType *new = arena_bump(&ctx->arena, struct_size(new, params, count));
    new->kind = HIR_TYPE_FUNCTION;
    new->size = 0;
    new->alignment = 1;
    new->count = count;
    new->result = result;
    new->variadic = variadic;

    for (size_t i = 0; i < count; i++) {
        new->params[i] = params[i];
    }

    return &new->type;
}

static struct MirType *hir_memory_type(struct HirModule *ctx, struct HirType *type);

static struct MirType *type_convert_integer(struct HirModule *ctx, u64 size)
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
        return &mir_type_integer(&ctx->module, size)->type;
    }
}

static u64 integer_memory_size(struct HirType *type)
{
    if (container_of(type, struct HirIntegerType, type)->IsBitInt)
        return type_sizeof(type) * 8;

    return type->size;
}

static bool integer_has_padding(struct HirType *type)
{
    return hir_type_is_integer(type) && integer_memory_size(type) != type->size;
}

static struct MirType *hir_complex_convert(struct HirModule *ctx, struct HirComplexType *type)
{
    struct MirType *elem = hir_memory_type(ctx, type->elem);
    struct MirType *fields[] = {elem, elem};
    return &mir_type_struct(&ctx->module, fields, 2, false)->type;
}

static struct MirType *hir_array_convert(struct HirModule *ctx, struct HirArrayType *type)
{
    struct MirType *elem = hir_memory_type(ctx, type->elem);
    return &mir_type_array(&ctx->module, elem, type->count)->type;
}

static struct MirType *hir_vector_convert(struct HirModule *ctx, struct HirVectorType *type)
{
    if (hir_type_is_bool(type->elem)) {
        u32 size = max(type->count, u32(8));
        return &mir_type_integer(&ctx->module, size)->type;
    }

    struct MirType *elem = hir_type_convert(ctx, type->elem);
    return &mir_type_vector(&ctx->module, elem, type->count)->type;
}

static struct MirType *type_convert_union(struct HirModule *ctx, struct HirRecordType *type, struct HirType *field)
{
    u64 field_size = type_sizeof(field);
    u64 record_size = type_sizeof(&type->type);

    size_t num_fields = 1;
    struct MirType *fields[2] = {hir_memory_type(ctx, field)};

    if (field_size < record_size) {
        u64 pad_size = record_size - field_size;
        fields[num_fields++] = &mir_type_array(&ctx->module, mir_type_i8(), pad_size)->type;
    }

    return &mir_type_struct(&ctx->module, fields, num_fields, false)->type;
}

static struct MirType *mir_padding_type(struct HirModule *ctx, u64 size)
{
    if (size == 1)
        return mir_type_i8();

    return &mir_type_array(&ctx->module, mir_type_i8(), size)->type;
}

static void struct_type_add_padding(struct HirModule *ctx, struct MirType *fields[], size_t *index, u64 *offset,
                                    u64 target)
{
    if (*offset == target)
        return;

    assert(*offset < target && IS_ALIGNED(target - *offset, 8));

    u64 size = (target - *offset) / 8;
    fields[(*index)++] = mir_padding_type(ctx, size);
    *offset = target;
}

struct StructLayout {
    struct MirType *type;
    u64 offset;
};

static struct MirStructType *type_convert_struct(struct HirModule *ctx, struct HirRecordType *type, size_t **indexes)
{
    size_t count = list_count_nodes(&type->fields);

    size_t num_indexes = 0;
    size_t *mir_indexes = arena_bump(&ctx->arena, count * sizeof(size_t));

    size_t num_fields = 0;
    struct StructLayout *mir_fields = arena_bump(&ctx->arena, count * sizeof(struct StructLayout));

    bool packed = false;
    struct BitFieldStorage storage = {};

    struct HirFieldInfo *it;
    list_for_each_entry (it, &type->fields, node) {
        if (bitfield_nonzero(it)) {
            if (it->offset + it->size > storage.offset + storage.size) {
                storage = bitfield_storage_type(type, it);

                struct MirType *field = &mir_type_integer(&ctx->module, storage.size)->type;
                mir_fields[num_fields++] = (struct StructLayout){.type = field, .offset = storage.offset};
            }

            mir_indexes[num_indexes++] = num_fields - 1;
            continue;
        }

        storage = (struct BitFieldStorage){};
        if (it->IsBitField) {
            mir_indexes[num_indexes++] = 0;
            continue;
        }

        struct MirType *field = hir_memory_type(ctx, it->type);
        mir_fields[num_fields++] = (struct StructLayout){.type = field, .offset = it->offset};
        mir_indexes[num_indexes++] = num_fields - 1;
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

    *indexes = arena_bump(&ctx->arena, num_fields * sizeof(size_t));

    size_t mir_index = 0;
    struct MirType **fields = arena_bump(&ctx->arena, (num_fields * 2 + 1) * sizeof(struct MirType *));

    u64 offset = 0;
    for (size_t i = 0; i < num_fields; i++) {
        if (packed)
            struct_type_add_padding(ctx, fields, &mir_index, &offset, mir_fields[i].offset);

        (*indexes)[i] = mir_index;
        fields[mir_index++] = mir_fields[i].type;
        offset = mir_fields[i].offset + mir_type_sizeof(mir_fields[i].type) * 8;
    }

    for (size_t i = 0; i < count; i++)
        mir_indexes[i] = (*indexes)[mir_indexes[i]];

    *indexes = mir_indexes;

    u64 size = type_sizeof(&type->type);
    if (packed && offset != size * 8)
        struct_type_add_padding(ctx, fields, &mir_index, &offset, size * 8);

    return mir_type_struct(&ctx->module, fields, mir_index, packed);
}

static struct HirFieldInfo *type_largest_field(struct HirRecordType *type)
{
    u64 max = 0;
    struct HirFieldInfo *field = nullptr;

    struct HirFieldInfo *it;
    list_for_each_entry (it, &type->fields, node) {
        u64 size = type_sizeof(it->type);
        if (field == nullptr || size > max || (size == max && it->type->alignment > field->type->alignment)) {
            field = it;
            max = size;
        }
    }

    return field;
}

static struct MirType *hir_memory_type(struct HirModule *ctx, struct HirType *type)
{
    switch (type->kind) {
    case HIR_TYPE_ARRAY: {
        auto derived = container_of(type, struct HirArrayType, type);
        return hir_array_convert(ctx, derived);
    }

    case HIR_TYPE_BOOL:
        return mir_type_i8();

    case HIR_TYPE_COMPLEX: {
        auto derived = container_of(type, struct HirComplexType, type);
        return hir_complex_convert(ctx, derived);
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
        return type_convert_integer(ctx, integer_memory_size(type));

    case HIR_TYPE_POINTER:
        return mir_type_ptr();

    case HIR_TYPE_RECORD: {
        auto derived = container_of(type, struct HirRecordType, type);
        if (!derived->IsUnion) {
            size_t *indexes;
            return &type_convert_struct(ctx, derived, &indexes)->type;
        }

        if (list_empty(&derived->fields))
            return &mir_type_struct(&ctx->module, nullptr, 0, false)->type;

        struct HirFieldInfo *field = type_largest_field(derived);
        return type_convert_union(ctx, derived, field->type);
    }

    case HIR_TYPE_VECTOR: {
        auto derived = container_of(type, struct HirVectorType, type);
        return hir_vector_convert(ctx, derived);
    }

    case HIR_TYPE_VOID:
        return nullptr;
    }
}

static struct MirAbiType function_result_type(struct HirModule *ctx, struct ArgEntry *entry)
{
    struct ArgInfo *abi = &entry->info;
    switch (abi->kind) {
    case Direct: {
        struct HirType *coercion = abi->coercion ? abi->coercion : entry->type;
        return mir_abi_type(hir_type_convert(ctx, coercion));
    }
    case Extend: {
        struct MirType *type = hir_type_convert(ctx, abi->coercion);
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

static size_t argument_types(struct HirModule *ctx, struct ArgEntry *entry, struct MirAbiType params[])
{
    struct ArgInfo *abi = &entry->info;
    switch (abi->kind) {
    case Direct: {
        struct HirRecordType *expansion = argument_expansion(entry);
        if (!expansion) {
            struct HirType *coercion = abi->coercion ? abi->coercion : entry->type;
            params[0] = mir_abi_type(hir_type_convert(ctx, coercion));
            return 1;
        }

        size_t index = 0;
        struct HirFieldInfo *it;
        list_for_each_entry (it, &expansion->fields, node) {
            params[index++] = mir_abi_type(hir_type_convert(ctx, it->type));
        }

        return index;
    }

    case Extend: {
        struct MirType *type = hir_type_convert(ctx, abi->coercion);
        params[0] = abi->SignExt ? mir_abi_type_sext(type) : mir_abi_type_uext(type);
        return 1;
    }

    case Indirect:
        if (abi->IndirectByVal)
            params[0] = mir_abi_type_byval(hir_type_convert(ctx, entry->type));
        else
            params[0] = mir_abi_type(mir_type_ptr());

        return 1;

    case Ignore:
        return 0;
    }
}

static struct MirFunctionType *function_type_convert(struct HirModule *ctx, struct HirFunctionType *type,
                                                     struct FunctionInfo *info)
{
    size_t count = (info->result.info.kind == Indirect);
    for (size_t i = 0; i < info->num_required; i++)
        count += argument_num_params(&info->args[i]);

    size_t index = 0;
    struct MirAbiType *params = arena_bump(&ctx->arena, count * sizeof(struct MirAbiType));

    if (info->result.info.kind == Indirect)
        params[index++] = mir_abi_type_sret(hir_type_convert(ctx, info->result.type));

    for (size_t i = 0; i < info->num_required; i++)
        index += argument_types(ctx, &info->args[i], params + index);

    struct MirAbiType result = function_result_type(ctx, &info->result);
    return mir_type_function(&ctx->module, result, params, count, type->variadic);
}

struct MirType *hir_type_convert(struct HirModule *ctx, struct HirType *type)
{
    if (type == hir_type_bool())
        return mir_type_i1();

    if (hir_type_is_integer(type))
        return type_convert_integer(ctx, type->size);

    if (hir_type_is_vector(type)) {
        auto vector = container_of(type, struct HirVectorType, type);
        if (hir_type_is_bool(vector->elem))
            return &mir_type_vector(&ctx->module, mir_type_i1(), vector->count)->type;
    }

    if (hir_type_is_function(type)) {
        auto derived = container_of(type, struct HirFunctionType, type);
        struct FunctionInfo *info =
            abi_function_info(ctx, derived->result, derived->params, derived->count, derived->count);
        return &function_type_convert(ctx, derived, info)->type;
    }

    if (hir_type_is_pointer(type)) {
        auto derived = container_of(type, struct HirPointerType, type);
        if (hir_type_is_function(derived->pointee))
            return hir_type_convert(ctx, derived->pointee);
    }

    return hir_memory_type(ctx, type);
}

static struct HirValue hir_value(struct MirValue *value, struct HirType *type)
{
    return (struct HirValue){.type = type, .real = value};
}

static struct MirValue *hir_value_convert(struct HirBuilder *ctx, struct HirValue value)
{
    if (!value.imag)
        return value.real;

    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct MirValue *record = mir_emit_poison(&module->module, hir_type_convert(module, value.type));
    record = mir_emit_insert_member(&ctx->builder, record, value.real, 0);
    return mir_emit_insert_member(&ctx->builder, record, value.imag, 1);
}

static struct MirValue *hir_zero_value(struct HirModule *ctx, struct MirType *type)
{
    switch (type->kind) {
    case MIR_TYPE_PTR:
    case MIR_TYPE_FUNCTION:
        return mir_emit_integer(&ctx->module, type, u64_to_mpi(0));

    case MIR_TYPE_F16:
        return mir_emit_float(&ctx->module, type, f64_to_mpf(0.0, mpf_f16));
    case MIR_TYPE_F32:
        return mir_emit_float(&ctx->module, type, f64_to_mpf(0.0, mpf_f32));
    case MIR_TYPE_F64:
        return mir_emit_float(&ctx->module, type, f64_to_mpf(0.0, mpf_f64));
    case MIR_TYPE_F80:
        return mir_emit_float(&ctx->module, type, f64_to_mpf(0.0, mpf_f80));
    case MIR_TYPE_F128:
        return mir_emit_float(&ctx->module, type, f64_to_mpf(0.0, mpf_f128));

    case MIR_TYPE_INTEGER: {
        auto derived = container_of(type, struct MirIntegerType, type);
        return mir_emit_integer(&ctx->module, type, mpi_umin_new(derived->size));
    }

    case MIR_TYPE_ARRAY: {
        auto derived = container_of(type, struct MirArrayType, type);

        struct MirValue *elem = hir_zero_value(ctx, derived->elem);
        struct MirValue **elems = arena_bump(&ctx->arena, derived->count * sizeof(struct MirValue *));

        for (size_t i = 0; i < derived->count; i++)
            elems[i] = elem;

        return mir_emit_array(&ctx->module, derived, elems);
    }

    case MIR_TYPE_STRUCT: {
        auto derived = container_of(type, struct MirStructType, type);
        struct MirValue **fields = arena_bump(&ctx->arena, derived->count * sizeof(struct MirValue *));

        for (size_t i = 0; i < derived->count; i++)
            fields[i] = hir_zero_value(ctx, derived->fields[i]);

        return mir_emit_struct(&ctx->module, derived, fields);
    }

    case MIR_TYPE_VECTOR: {
        auto derived = container_of(type, struct MirVectorType, type);

        struct MirValue *elem = hir_zero_value(ctx, derived->elem);
        struct MirValue **elems = arena_bump(&ctx->arena, derived->count * sizeof(struct MirValue *));

        for (size_t i = 0; i < derived->count; i++)
            elems[i] = elem;

        return mir_emit_vector(&ctx->module, derived, elems);
    }
    }
}

struct HirValue hir_emit_zero(struct HirModule *ctx, struct HirType *type)
{
    return hir_value(hir_zero_value(ctx, hir_type_convert(ctx, type)), type);
}

struct HirValue hir_emit_undef(struct HirModule *ctx, struct HirType *type)
{
    return hir_value(mir_emit_undef(&ctx->module, hir_type_convert(ctx, type)), type);
}

struct HirValue hir_emit_poison(struct HirModule *ctx, struct HirType *type)
{
    return hir_value(mir_emit_poison(&ctx->module, hir_type_convert(ctx, type)), type);
}

struct HirValue hir_emit_bool(struct HirModule *ctx, bool value)
{
    return hir_emit_integer(ctx, hir_type_bool(), mpi_new(1, value, 0));
}

struct HirValue hir_emit_integer(struct HirModule *ctx, struct HirType *type, struct mpi value)
{
    return hir_value(mir_emit_integer(&ctx->module, hir_type_convert(ctx, type), value), type);
}

struct HirValue hir_emit_float(struct HirModule *ctx, struct HirType *type, struct mpf value)
{
    switch (type->kind) {
    case HIR_TYPE_F16:
        value = mpf_convert(value, mpf_f16);
        break;
    case HIR_TYPE_F32:
        value = mpf_convert(value, mpf_f32);
        break;
    case HIR_TYPE_F64:
        value = mpf_convert(value, mpf_f64);
        break;
    case HIR_TYPE_F80:
        value = mpf_convert(value, mpf_f80);
        break;
    case HIR_TYPE_F128:
        value = mpf_convert(value, mpf_f128);
        break;
    default:
        unreachable();
    }

    return hir_value(mir_emit_float(&ctx->module, hir_type_convert(ctx, type), value), type);
}

struct HirValue hir_emit_complex(struct HirModule *ctx, struct HirValue real, struct HirValue imag)
{
    struct HirType *type = hir_type_complex(ctx, real.type);
    auto record = container_of(hir_type_convert(ctx, type), struct MirStructType, type);
    struct MirValue *fields[] = {real.real, imag.real};
    return hir_value(mir_emit_struct(&ctx->module, record, fields), type);
}

static struct MirValue **hir_values_convert(struct HirModule *ctx, struct HirValue values[], size_t num_values)
{
    if (num_values == 0)
        return nullptr;

    struct MirValue **result = arena_bump(&ctx->arena, num_values * sizeof(struct MirValue *));
    for (size_t i = 0; i < num_values; i++) {
        result[i] = values[i].real;
    }

    return result;
}

static struct mpi mir_integer_constant(struct MirValue *value)
{
    assert(value->kind == MIR_VALUE_INTEGER);
    return container_of(value, struct MirIntegerValue, value)->number;
}

static struct MirValue *mir_storage_value(struct HirModule *ctx, struct HirType *type, struct MirValue *value)
{
    if (hir_type_is_bool(type))
        return mir_emit_integer(&ctx->module, mir_type_i8(), mir_integer_constant(value));

    if (integer_has_padding(type)) {
        u64 size = integer_memory_size(type);
        struct mpi number = mir_integer_constant(value);

        if (hir_type_is_signed(type)) {
            number = mpi_sextend(number, size);
        } else {
            number = mpi_uextend(number, size);
        }

        return mir_emit_integer(&ctx->module, hir_memory_type(ctx, type), number);
    }

    return value;
}

struct HirValue hir_emit_array(struct HirModule *ctx, struct HirType *type, struct HirValue elems[], size_t count)
{
    auto array_ty = container_of(type, struct HirArrayType, type);
    size_t num_elems = array_ty->count;

    struct MirValue **values = hir_values_convert(ctx, elems, count);
    for (size_t i = 0; i < count; i++)
        values[i] = mir_storage_value(ctx, array_ty->elem, values[i]);

    size_t num_nonzero = count;
    while (num_nonzero > 0 && mir_value_is_zero(values[num_nonzero - 1]))
        num_nonzero--;

    if (num_nonzero == 0)
        return hir_emit_zero(ctx, type);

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
            auto leading = mir_type_array(&ctx->module, common, num_nonzero);
            auto trailing = mir_type_array(&ctx->module, common, num_trailing);

            struct MirType *types[2] = {
                &leading->type,
                &trailing->type,
            };

            struct MirValue *fields[2] = {
                mir_emit_array(&ctx->module, leading, values),
                hir_zero_value(ctx, &trailing->type),
            };

            auto struct_ty = mir_type_struct(&ctx->module, types, 2, true);
            return hir_value(mir_emit_struct(&ctx->module, struct_ty, fields), type);
        }

        size_t num_fields = num_nonzero + 1;
        struct MirType **types = arena_bump(&ctx->arena, num_fields * sizeof(struct MirType *));
        struct MirValue **fields = arena_bump(&ctx->arena, num_fields * sizeof(struct MirValue *));

        for (size_t i = 0; i < num_nonzero; i++) {
            types[i] = values[i]->type;
            fields[i] = values[i];
        }

        auto trailing = mir_type_array(&ctx->module, common ?: hir_memory_type(ctx, array_ty->elem), num_trailing);
        types[num_fields - 1] = &trailing->type;
        fields[num_fields - 1] = hir_zero_value(ctx, &trailing->type);

        auto struct_ty = mir_type_struct(&ctx->module, types, num_fields, true);
        return hir_value(mir_emit_struct(&ctx->module, struct_ty, fields), type);
    }

    struct MirValue **new = values;
    if (count < num_elems) {
        struct MirValue *filler = hir_zero_value(ctx, hir_memory_type(ctx, array_ty->elem));
        if (common && !mir_type_equal(common, filler->type))
            common = nullptr;

        new = arena_bump(&ctx->arena, num_elems * sizeof(struct MirValue *));
        for (size_t i = 0; i < num_elems; i++) {
            new[i] = i < count ? values[i] : filler;
        }
    }

    if (common) {
        struct MirArrayType *array_ty = mir_type_array(&ctx->module, common, num_elems);
        return hir_value(mir_emit_array(&ctx->module, array_ty, new), type);
    }

    struct MirType **types = arena_bump(&ctx->arena, num_elems * sizeof(struct MirType *));
    for (size_t i = 0; i < num_elems; i++) {
        types[i] = new[i]->type;
    }

    struct MirStructType *struct_ty = mir_type_struct(&ctx->module, types, num_elems, true);
    return hir_value(mir_emit_struct(&ctx->module, struct_ty, new), type);
}

static void struct_constant_add_padding(struct HirModule *ctx, struct MirType *types[], struct MirValue *values[],
                                        size_t *index, u64 size)
{
    if (size == 0)
        return;

    struct MirType *type = mir_padding_type(ctx, size);
    types[*index] = type;
    values[(*index)++] = hir_zero_value(ctx, type);
}

struct HirValue hir_emit_union(struct HirModule *ctx, struct HirType *type, struct HirValue value)
{
    auto record_ty = container_of(type, struct HirRecordType, type);
    assert(record_ty->IsUnion);

    struct MirValue *fields[2] = {mir_storage_value(ctx, value.type, value.real)};

    u64 record_size = type_sizeof(type);
    u64 field_size = mir_type_sizeof(fields[0]->type);

    size_t num_fields = 1;
    struct MirType *types[2] = {fields[0]->type};

    struct_constant_add_padding(ctx, types, fields, &num_fields, record_size - field_size);

    struct MirStructType *struct_ty = mir_type_struct(&ctx->module, types, num_fields, false);
    return hir_value(mir_emit_struct(&ctx->module, struct_ty, fields), type);
}

struct HirValue hir_emit_struct(struct HirModule *ctx, struct HirType *type, struct HirValue fields[])
{
    auto record = container_of(type, struct HirRecordType, type);
    assert(!record->IsUnion);

    size_t *indexes;
    auto struct_ty = type_convert_struct(ctx, record, &indexes);

    size_t num_fields = struct_ty->count;
    struct MirValue **values = arena_bump(&ctx->arena, num_fields * sizeof(struct MirValue *));

    for (size_t i = 0; i < num_fields; i++)
        values[i] = hir_zero_value(ctx, struct_ty->fields[i]);

    size_t mir_index = 0;
    size_t hir_index = 0;

    struct HirFieldInfo *it;
    list_for_each_entry (it, &record->fields, node) {
        size_t mir_index = indexes[hir_index];
        struct MirValue *field = fields[hir_index++].real;
        if (!it->IsBitField) {
            values[mir_index] = mir_storage_value(ctx, it->type, field);
            continue;
        }

        struct BitFieldStorage storage = bitfield_storage_type(record, it);
        auto storage_type = container_of(struct_ty->fields[mir_index], struct MirIntegerType, type);
        struct mpi value = mpi_uextend(mpi_ireduce(mir_integer_constant(field), it->size), storage_type->size);
        value = mpi_ishl_imm_u(value, it->offset - storage.offset);
        value = mpi_bor(mir_integer_constant(values[mir_index]), value);
        values[mir_index] = mir_emit_integer(&ctx->module, &storage_type->type, value);
    }

    size_t capacity = num_fields * 2 + 1;
    struct MirType **constant_types = arena_bump(&ctx->arena, capacity * sizeof(struct MirType *));
    struct MirValue **constant_values = arena_bump(&ctx->arena, capacity * sizeof(struct MirValue *));

    u64 offset = 0;
    for (size_t i = 0; i < num_fields; i++) {
        struct MirType *field_type = struct_ty->fields[i];

        u64 field_offset = struct_ty->packed ? offset : ALIGN(offset, mir_type_alignof(field_type));
        struct_constant_add_padding(ctx, constant_types, constant_values, &mir_index, field_offset - offset);

        constant_types[mir_index] = values[i]->type;
        constant_values[mir_index++] = values[i];
        offset = field_offset + mir_type_sizeof(field_type);
    }

    struct_constant_add_padding(ctx, constant_types, constant_values, &mir_index,
                                mir_type_sizeof(&struct_ty->type) - offset);

    struct_ty = mir_type_struct(&ctx->module, constant_types, mir_index, struct_ty->packed);
    return hir_value(mir_emit_struct(&ctx->module, struct_ty, constant_values), type);
}

struct HirValue hir_emit_vector(struct HirModule *ctx, struct HirType *type, struct HirValue elems[])
{
    auto vector = container_of(hir_type_convert(ctx, type), struct MirVectorType, type);
    struct MirValue **values = hir_values_convert(ctx, elems, vector->count);
    return hir_value(mir_emit_vector(&ctx->module, vector, values), type);
}

struct HirValue hir_emit_global(struct HirModule *ctx, struct HirGlobal *global, s64 offset)
{
    return hir_value(mir_emit_global(&ctx->module, global->global, offset), hir_type_pointer(ctx, global->type));
}

struct symbol_entry {
    size_t index;
    const char *symbol;
    struct hlist_node node;
};

static struct symbol_entry *symbol_get_or_create(struct HirModule *ctx, const char *symbol)
{
    u32 hash = full_name_hash(nullptr, symbol, strlen(symbol));

    struct symbol_entry *it;
    hash_for_each_possible (ctx->symbols, it, node, hash) {
        if (!strcmp(it->symbol, symbol))
            return it;
    }

    struct symbol_entry *new = arena_bump(&ctx->arena, sizeof *new);
    new->index = 0;
    new->symbol = arena_strdup(&ctx->arena, symbol);

    hash_add(ctx->symbols, &new->node, hash);
    return new;
}

static const char *hir_unique_symbol(struct HirModule *ctx, const char *symbol)
{
    struct symbol_entry *entry = symbol_get_or_create(ctx, symbol);
    if (!entry->index) {
        entry->index = 1;
        return entry->symbol;
    }

    return fcc_aprintf(&ctx->arena, "%s.%zu", entry->symbol, entry->index++);
}

struct HirGlobal *hir_module_global(struct HirModule *ctx, const char *name, struct HirType *type, struct HirValue init,
                                    enum MirLinkageKind linkage, bool constant, bool unnamed_addr, bool mangling)
{
    if (linkage == MIR_LINKAGE_LOCAL) {
        name = hir_unique_symbol(ctx, name);
    }

    struct MirValue *value = init.real;
    if (value) {
        value = mir_storage_value(ctx, type, value);
    } else if (linkage != MIR_LINKAGE_IMPORT) {
        value = hir_zero_value(ctx, hir_memory_type(ctx, type));
    }

    struct MirType *global_type = value ? value->type : hir_memory_type(ctx, type);
    struct MirSymbol *symbol = mir_symbol_new(&ctx->module, global_type, linkage, name, mangling);

    struct HirGlobal *new = arena_bump(&ctx->arena, sizeof *new);
    new->type = type;
    new->global = mir_module_global(&ctx->module, symbol, value, type->alignment, constant, unnamed_addr);

    return new;
}

struct HirValue hir_emit_function(struct HirModule *ctx, struct HirFunction *function)
{
    return hir_value(mir_emit_function(&ctx->module, function->function), hir_type_pointer(ctx, &function->type->type));
}

struct HirFunction *hir_module_function(struct HirModule *ctx, struct HirFunctionType *type, const char *name,
                                        enum MirLinkageKind linkage, bool always_inline, bool mangling)
{
    struct HirFunction *new = arena_bump(&ctx->arena, sizeof *new);
    new->type = type;
    new->bb_return = nullptr;
    new->result = (struct HirValue){};
    new->abi = abi_function_info(ctx, type->result, type->params, type->count, type->count);

    struct MirFunctionType *function_type = function_type_convert(ctx, type, new->abi);
    struct MirSymbol *symbol = mir_symbol_new(&ctx->module, &function_type->type, linkage, name, mangling);
    new->function = mir_module_function(&ctx->module, symbol, always_inline);

    return new;
}

static void emit_return_block(struct HirBuilder *ctx)
{
    struct MirBlock *bb_return = ctx->function->bb_return;
    if (list_empty(&bb_return->preds))
        return;

    struct MirBlock *current = ctx->builder.current;
    if (current != nullptr) {
        if (list_empty(&current->insts)) {
            mir_block_replace(bb_return, current);
            return;
        }

        hir_emit_br(ctx, bb_return);
        hir_builder_append(ctx, bb_return);
        return;
    }

    if (list_is_singular(&bb_return->preds)) {
        auto pred = list_first_entry(&bb_return->preds, struct MirBlockPred, node);
        mir_builder_switch(&ctx->builder, pred->block);

        auto inst = list_last_entry_or_null(&pred->block->insts, struct MirInst, node);
        mir_builder_unlink(&ctx->builder, pred->block, inst);
        return;
    }

    hir_builder_append(ctx, bb_return);
}

static struct HirValue cast_coerce_int_or_ptr(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *from = value.type;
    if (hir_type_is_bool(from) && hir_type_is_bool(type))
        return value;

    if (hir_type_is_bool(from) && hir_type_is_integer(type))
        return hir_emit_bool_to_int(ctx, value, type);

    if (hir_type_is_integer(from) && hir_type_is_bool(type))
        return hir_emit_int_to_bool(ctx, value);

    if (hir_type_is_integer(from) && hir_type_is_integer(type)) {
        if (from->size < type->size) {
            struct MirType *mir_type = hir_type_convert(module, type);
            return hir_value(mir_emit_uextend(&ctx->builder, value.real, mir_type), type);
        }

        return hir_emit_integral(ctx, value, type);
    }

    if (hir_type_is_integer(from) && hir_type_is_pointer(type))
        return hir_emit_int_to_ptr(ctx, value, type);

    if (hir_type_is_pointer(from) && hir_type_is_bool(type))
        return hir_emit_ptr_to_bool(ctx, value);

    if (hir_type_is_pointer(from) && hir_type_is_integer(type))
        return hir_emit_ptr_to_int(ctx, value, type);

    if (hir_type_is_pointer(from) && hir_type_is_pointer(type))
        return hir_emit_bitcast(ctx, value, type);

    assert(from == type);
    return value;
}

static struct HirValue function_coerce_struct_addr(struct HirBuilder *ctx, struct HirValue addr, u64 size)
{
    struct HirType *type = container_of(addr.type, struct HirPointerType, type)->pointee;
    if (!hir_type_is_record(type))
        return addr;

    auto record_ty = container_of(type, struct HirRecordType, type);
    if (list_empty(&record_ty->fields))
        return addr;

    auto field = record_ty->IsUnion ? type_largest_field(record_ty)
                                    : list_first_entry(&record_ty->fields, struct HirFieldInfo, node);

    struct HirType *field_ty = field->type;
    u64 field_size = DIV_ROUND_UP(field_ty->size, 8);
    u64 record_size = DIV_ROUND_UP(record_ty->size, 8);

    if (field_size < size && field_size < record_size)
        return addr;

    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct MirType *mir_type = hir_type_convert(module, type);

    struct MirValue *indices[] = {
        mir_emit_integer(&module->module, mir_type_i32(), u64_to_mpi(0)),
        mir_emit_integer(&module->module, mir_type_i32(), u64_to_mpi(0)),
    };

    auto struct_ty = container_of(mir_type, struct MirStructType, type);
    struct MirValue *gep = mir_emit_getelementptr_nuw(&ctx->builder, &struct_ty->type, addr.real, indices, 2);

    addr = hir_value(gep, hir_type_pointer(module, field_ty));
    return function_coerce_struct_addr(ctx, addr, size);
}

static struct HirValue emit_addr_offset(struct HirBuilder *ctx, struct HirValue addr, u64 offset)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    if (offset != 0) {
        struct MirValue *index = mir_emit_integer(&module->module, mir_type_i64(), u64_to_mpi(offset));
        addr.real = mir_emit_ptradd(&ctx->builder, addr.real, index);
    }

    return addr;
}

static bool hir_type_is_vec3(struct HirType *type)
{
    if (!hir_type_is_vector(type))
        return false;

    auto vector = container_of(type, struct HirVectorType, type);
    return vector->count == 3 && !hir_type_is_bool(vector->elem);
}

static struct HirValue emit_scalar_load(struct HirBuilder *ctx, struct HirValue addr)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    auto pointer = container_of(addr.type, struct HirPointerType, type);

    if (!hir_type_is_vec3(pointer->pointee))
        return hir_emit_load(ctx, addr);

    auto vector = container_of(pointer->pointee, struct HirVectorType, type);
    struct HirType *memory = hir_type_vector(module, vector->elem, 4);
    struct HirType *memory_ptr = hir_type_pointer(module, memory);

    addr = hir_emit_bitcast(ctx, addr, memory_ptr);
    struct HirValue value = hir_emit_load(ctx, addr);

    struct HirValue poison = hir_emit_poison(module, memory);
    return hir_emit_vec_shuffle(ctx, value, poison, (s32[]){0, 1, 2}, 3);
}

static struct MirInst *emit_scalar_store(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    if (!hir_type_is_vec3(value.type))
        return hir_emit_store(ctx, addr, value);

    auto vector = container_of(value.type, struct HirVectorType, type);
    struct HirType *memory = hir_type_vector(module, vector->elem, 4);
    struct HirType *memory_ptr = hir_type_pointer(module, memory);

    struct HirValue undef = hir_emit_undef(module, value.type);
    value = hir_emit_vec_shuffle(ctx, value, undef, (s32[]){0, 1, 2, 3}, 4);

    addr = hir_emit_bitcast(ctx, addr, memory_ptr);
    return hir_emit_store(ctx, addr, value);
}

static struct MirValue *bool_vector_from_memory(struct HirBuilder *ctx, struct MirValue *value,
                                                struct HirVectorType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    u32 size = max(type->count, u32(8));
    struct MirType *padded = &mir_type_vector(&module->module, mir_type_i1(), size)->type;

    value = mir_emit_bitcast(&ctx->builder, value, padded);
    if (size == type->count)
        return value;

    s32 mask[] = {0, 1, 2, 3, 4, 5, 6, 7};
    struct MirValue *poison = mir_emit_poison(&module->module, padded);
    return mir_emit_shuffle_vector(&ctx->builder, value, poison, mask, type->count);
}

static struct MirValue *bool_vector_to_memory(struct HirBuilder *ctx, struct MirValue *value,
                                              struct HirVectorType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    u32 size = max(type->count, u32(8));
    if (size != type->count) {
        s32 mask[] = {0, 1, 2, 3, 4, 5, 6, 7};
        for (u32 i = type->count; i < size; i++)
            mask[i] = -1;

        struct MirValue *poison = mir_emit_poison(&module->module, hir_type_convert(module, &type->type));
        value = mir_emit_shuffle_vector(&ctx->builder, value, poison, mask, size);
    }

    return mir_emit_bitcast(&ctx->builder, value, hir_memory_type(module, &type->type));
}

static struct MirValue *integer_from_memory(struct HirBuilder *ctx, struct MirValue *value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    if (type->size == 1) {
        struct MirValue *zero = mir_emit_integer(&module->module, value->type, u64_to_mpi(0));
        return mir_emit_icmp_ne(&ctx->builder, value, zero);
    }

    return mir_emit_ireduce(&ctx->builder, value, hir_type_convert(module, type));
}

static struct HirValue emit_load(struct HirBuilder *ctx, struct HirValue addr, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    auto pointer = container_of(addr.type, struct HirPointerType, type);

    struct MirType *mir_type;
    if (hir_type_is_bool(type)) {
        mir_type = mir_type_i8();
    } else if (hir_type_is_vector(type) || hir_type_is_integer(type)) {
        mir_type = hir_memory_type(module, type);
    } else {
        mir_type = hir_type_convert(module, type);
    }

    struct MirValue *value = mir_emit_load(&ctx->builder, mir_type, addr.real, pointer->pointee->alignment);
    if (hir_type_is_bool(type))
        return hir_emit_int_to_bool(ctx, hir_value(value, hir_type_i8()));

    if (integer_has_padding(type))
        value = integer_from_memory(ctx, value, type);

    if (hir_type_is_vector(type)) {
        struct HirVectorType *vector = container_of(type, struct HirVectorType, type);
        if (hir_type_is_bool(vector->elem))
            value = bool_vector_from_memory(ctx, value, vector);
    }

    return hir_value(value, type);
}

static struct MirInst *emit_complex_store(struct HirBuilder *ctx, struct HirValue dst, struct HirValue value)
{
    struct HirValue real = hir_emit_complex_real_ptr(ctx, dst);
    struct HirValue imag = hir_emit_complex_imag_ptr(ctx, dst);
    hir_emit_store(ctx, real, hir_emit_complex_real(ctx, value));
    return hir_emit_store(ctx, imag, hir_emit_complex_imag(ctx, value));
}

static struct HirValue emit_coerced_load(struct HirBuilder *ctx, struct HirValue addr, struct ArgEntry *entry)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct ArgInfo *abi = &entry->info;
    struct HirType *type = entry->type;
    struct HirType *coercion = abi->coercion ? abi->coercion : type;

    if (type == coercion || abi->offset != 0)
        return emit_load(ctx, emit_addr_offset(ctx, addr, abi->offset), coercion);

    u64 src_size = type_sizeof(type);
    u64 dst_size = type_sizeof(coercion);

    if (hir_type_is_vector(type)) {
        struct MirType *conv = hir_type_convert(module, type);
        src_size = mir_type_sizeof(conv);
    }

    if (hir_type_is_record(type)) {
        addr = function_coerce_struct_addr(ctx, addr, dst_size);
        type = container_of(addr.type, struct HirPointerType, type)->pointee;
    }

    if ((hir_type_is_bool_or_integer(type) || hir_type_is_pointer(type)) &&
        (hir_type_is_bool_or_integer(coercion) || hir_type_is_pointer(coercion))) {
        struct HirType *pointee = container_of(addr.type, struct HirPointerType, type)->pointee;
        if (integer_has_padding(pointee)) {
            u64 size = integer_memory_size(pointee);
            struct HirType *memory = hir_type_integer(module, size, pointee->alignment, false, false);
            addr = hir_emit_bitcast(ctx, addr, hir_type_pointer(module, memory));
        }

        struct HirValue value = hir_emit_load(ctx, addr);
        return cast_coerce_int_or_ptr(ctx, value, coercion);
    }

    if (src_size < dst_size) {
        struct HirValue tmp = hir_emit_alloca(ctx, coercion);
        struct HirValue len = hir_emit_integer(module, hir_type_i64(), u64_to_mpi(src_size));
        hir_emit_memcpy(ctx, tmp, addr, len);
        return emit_load(ctx, tmp, coercion);
    }

    return emit_load(ctx, addr, coercion);
}

static struct HirValue function_return_value(struct HirBuilder *ctx)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirValue alloca = ctx->function->result;
    struct ArgEntry *entry = &ctx->function->abi->result;

    struct ArgInfo *abi = &entry->info;
    struct HirType *type = entry->type;

    if ((abi->coercion != nullptr && abi->coercion != type) || abi->offset != 0)
        return emit_coerced_load(ctx, alloca, entry);

    struct MirBlock *current = ctx->builder.current;
    struct MirInst *last = list_last_entry_or_null(&current->insts, struct MirInst, node);
    if (last != nullptr && last->kind == MIR_INST_STORE) {
        auto store = container_of(last, struct StoreInst, inst);
        if (store->dst == alloca.real) {
            mir_builder_unlink(&ctx->builder, current, last);
            return hir_value(store->src, type);
        }
    }

    struct MirType *mir_type = hir_type_convert(module, type);
    return hir_value(mir_emit_load(&ctx->builder, mir_type, alloca.real, type->alignment), type);
}

static void emit_function_epilog(struct HirBuilder *ctx)
{
    struct HirValue alloca = ctx->function->result;
    struct ArgInfo *abi = &ctx->function->abi->result.info;

    if (abi->kind == Ignore) {
        mir_emit_return(&ctx->builder, nullptr);
        return;
    }

    if (abi->kind == Indirect) {
        struct HirType *type = ctx->function->type->result;
        if (hir_type_is_complex(type)) {
            struct HirValue value = hir_emit_load(ctx, alloca);
            emit_complex_store(ctx, alloca, value);
        }

        if (hir_type_is_vector(type)) {
            struct HirValue value = emit_scalar_load(ctx, alloca);
            emit_scalar_store(ctx, alloca, value);
        }

        mir_emit_return(&ctx->builder, nullptr);
        return;
    }

    struct HirValue result = function_return_value(ctx);
    mir_emit_return(&ctx->builder, result.real);
}

void hir_builder_dispose(struct HirBuilder *ctx)
{
    emit_return_block(ctx);

    if (ctx->builder.current != nullptr)
        emit_function_epilog(ctx);

    struct MirValue *result = ctx->function->result.real;
    struct MirInst *alloca = mir_emit_inst(result);

    if (alloca != nullptr && result->num_uses == 0) {
        auto block = list_first_entry(&ctx->builder.function->blocks, struct MirBlock, node);
        mir_builder_unlink(&ctx->builder, block, alloca);
    }

    mir_builder_dispose(&ctx->builder);
    ctx->function = nullptr;
}

static struct MirInst *emit_store(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    auto type = container_of(addr.type, struct HirPointerType, type);

    if (hir_type_is_bool(type->pointee))
        value = hir_emit_bool_to_int(ctx, value, hir_type_i8());

    struct MirValue *src = hir_value_convert(ctx, value);
    struct HirType *pointee = type->pointee;
    if (integer_has_padding(pointee) && value.type->size == pointee->size) {
        struct MirType *memory = hir_memory_type(module, pointee);
        if (hir_type_is_signed(pointee)) {
            src = mir_emit_sextend(&ctx->builder, src, memory);
        } else {
            src = mir_emit_uextend(&ctx->builder, src, memory);
        }
    }

    if (hir_type_is_vector(value.type)) {
        auto vector = container_of(value.type, struct HirVectorType, type);
        if (hir_type_is_bool(vector->elem))
            src = bool_vector_to_memory(ctx, src, vector);
    }

    return mir_emit_store(&ctx->builder, addr.real, src, type->pointee->alignment);
}

static void emit_coerced_store(struct HirBuilder *ctx, struct HirValue dst, struct HirValue value,
                               struct ArgEntry *entry)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct ArgInfo *abi = &entry->info;
    struct HirType *type = entry->type;
    struct HirType *coercion = abi->coercion ? abi->coercion : type;

    u64 dst_size = type_sizeof(type) - abi->offset;
    u64 src_size = type_sizeof(coercion);

    if (abi->offset == 0 && type != coercion) {
        dst = function_coerce_struct_addr(ctx, dst, src_size);
    }

    if (src_size <= dst_size) {
        emit_store(ctx, emit_addr_offset(ctx, dst, abi->offset), value);
        return;
    }

    if (hir_type_is_bool_or_integer(coercion)) {
        struct HirType *narrow = hir_type_integer(module, dst_size * 8, type->alignment, false, false);
        value = cast_coerce_int_or_ptr(ctx, value, narrow);
        emit_store(ctx, emit_addr_offset(ctx, dst, abi->offset), value);
        return;
    }

    struct HirValue tmp = hir_emit_alloca(ctx, coercion);
    hir_emit_store(ctx, tmp, value);

    struct HirValue len = hir_emit_integer(module, hir_type_i64(), u64_to_mpi(dst_size));
    hir_emit_memcpy(ctx, dst, tmp, len);
}

static struct HirValue function_param_store(struct HirBuilder *ctx, struct MirParamValue *param, struct ArgEntry *entry)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirType *type = entry->type;
    struct ArgInfo *abi = &entry->info;

    struct HirRecordType *expansion = argument_expansion(entry);
    if (expansion != nullptr) {
        size_t index = 0;
        struct HirValue dst = hir_emit_alloca(ctx, type);

        u64 dst_size = type_sizeof(type) - abi->offset;
        u64 src_size = type_sizeof(&expansion->type);

        bool use_temporary = src_size > dst_size;
        struct HirValue store = use_temporary ? hir_emit_alloca(ctx, &expansion->type) : dst;
        store = hir_emit_bitcast(ctx, store, hir_type_pointer(module, &expansion->type));

        struct HirFieldInfo *it;
        list_for_each_entry (it, &expansion->fields, node) {
            struct HirValue src = hir_value(&param->value, it->type);
            struct HirValue dst = hir_emit_get_member(ctx, store, index++);
            hir_emit_store(ctx, emit_addr_offset(ctx, dst, use_temporary ? 0 : abi->offset), src);
            param = list_next_entry(param, node);
        }

        if (use_temporary) {
            struct HirValue len = hir_emit_integer(module, hir_type_i64(), u64_to_mpi(dst_size));
            hir_emit_memcpy(ctx, dst, store, len);
        }

        return hir_type_is_scalar(type) ? emit_scalar_load(ctx, dst) : dst;
    }

    switch (abi->kind) {
    case Direct: {
        struct HirType *coercion = abi->coercion ? abi->coercion : type;
        struct HirValue src = hir_value(&param->value, coercion);
        struct HirValue dst = hir_emit_alloca(ctx, type);

        if (hir_type_is_vector(type) && coercion == type) {
            emit_scalar_store(ctx, dst, src);
            return dst;
        }

        emit_coerced_store(ctx, dst, src, entry);
        return coercion != type && hir_type_is_scalar(type) ? emit_scalar_load(ctx, dst) : dst;
    }

    case Extend: {
        struct HirValue src = hir_value(&param->value, abi->coercion);
        struct HirValue dst = hir_emit_alloca(ctx, type);
        hir_emit_store(ctx, dst, src);
        return dst;
    }

    case Indirect: {
        struct HirType *pointer = hir_type_pointer(module, type);
        struct HirValue src = hir_value(&param->value, pointer);

        if (hir_type_is_vector(type))
            return emit_scalar_load(ctx, src);

        if (!abi->IndirectByVal) {
            struct HirValue dst = hir_emit_alloca(ctx, pointer);
            hir_emit_store(ctx, dst, src);
        }

        return src;
    }

    case Ignore:
        return hir_emit_alloca(ctx, type);
    }
}

static bool function_param_in_prolog(struct ArgEntry *entry)
{
    struct ArgInfo *abi = &entry->info;
    bool coerced = abi->kind == Direct && abi->coercion != nullptr && abi->coercion != entry->type;
    return coerced || (abi->kind == Indirect && hir_type_is_vector(entry->type));
}

static void emit_function_prolog(struct HirBuilder *ctx, struct HirValue result[])
{
    struct FunctionInfo *info = ctx->function->abi;
    auto it = list_first_entry_or_null(&ctx->function->function->params, struct MirParamValue, node);

    if (it && info->result.info.kind == Indirect)
        it = list_next_entry(it, node);

    for (size_t i = 0; i < info->num_args; i++) {
        struct ArgEntry *entry = &info->args[i];
        if (function_param_in_prolog(entry))
            result[i] = function_param_store(ctx, it, entry);

        size_t count = argument_num_params(entry);
        while (count--) {
            it = list_next_entry(it, node);
        }
    }
}

static void emit_params_decl(struct HirBuilder *ctx, struct HirValue result[])
{
    struct FunctionInfo *info = ctx->function->abi;
    auto it = list_first_entry_or_null(&ctx->function->function->params, struct MirParamValue, node);

    if (it && info->result.info.kind == Indirect)
        it = list_next_entry(it, node);

    for (size_t i = 0; i < info->num_args; i++) {
        struct ArgEntry *entry = &info->args[i];
        if (!function_param_in_prolog(entry)) {
            result[i] = function_param_store(ctx, it, entry);
        } else if (hir_type_is_scalar(entry->type)) {
            struct HirValue dst = hir_emit_alloca(ctx, entry->type);
            emit_scalar_store(ctx, dst, result[i]);
            result[i] = dst;
        }

        size_t count = argument_num_params(entry);
        while (count--) {
            it = list_next_entry(it, node);
        }
    }
}

struct HirValue *hir_function_params(struct HirBuilder *ctx)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirFunctionType *type = ctx->function->type;
    struct HirValue *result = arena_bump(&module->arena, type->count * sizeof(struct HirValue));

    emit_function_prolog(ctx, result);
    emit_params_decl(ctx, result);
    return result;
}

struct HirValue hir_function_result(struct HirBuilder *ctx)
{
    return ctx->function->result;
}

struct MirBlock *hir_block_new(struct HirBuilder *ctx)
{
    return mir_block_new(&ctx->builder);
}

static void function_return_init(struct HirBuilder *ctx)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *type = ctx->function->type->result;
    struct ArgInfo *abi = &ctx->function->abi->result.info;

    if (abi->kind == Indirect) {
        auto param = list_first_entry(&ctx->function->function->params, struct MirParamValue, node);
        ctx->function->result = hir_value(&param->value, hir_type_pointer(module, type));
        return;
    }

    if (hir_type_is_void(type))
        return;

    if (hir_type_is_bool(type) || integer_has_padding(type))
        type = hir_type_integer(module, type->size, type->alignment, false, hir_type_is_signed(type));

    ctx->function->result = hir_emit_alloca(ctx, type);
}

void hir_builder_init(struct HirBuilder *ctx, struct HirModule *module, struct HirFunction *function)
{
    ctx->function = function;
    mir_builder_init(&ctx->builder, &module->module, function->function);
    function->bb_return = hir_block_new(ctx);

    struct MirBlock *entry = hir_block_new(ctx);
    mir_builder_append(&ctx->builder, entry);
    function_return_init(ctx);
}

void hir_builder_append(struct HirBuilder *ctx, struct MirBlock *block)
{
    if (!list_empty(&block->preds))
        mir_builder_append(&ctx->builder, block);
}

struct MirInst *hir_value_inst(struct HirValue value)
{
    return mir_emit_inst(value.real);
}

void hir_set_ordering(struct MirInst *inst, enum MirAtomicOrdering ordering)
{
    mir_set_ordering(inst, ordering);
}

struct MirInst *hir_emit_fence(struct HirBuilder *ctx, enum MirAtomicOrdering ordering)
{
    return mir_emit_fence(&ctx->builder, ordering);
}

struct MirInst *hir_emit_fence_singlethread(struct HirBuilder *ctx, enum MirAtomicOrdering ordering)
{
    return mir_emit_fence_singlethread(&ctx->builder, ordering);
}

struct MirInst *hir_emit_unreachable(struct HirBuilder *ctx)
{
    return mir_emit_unreachable(&ctx->builder);
}

struct HirValue hir_emit_alloca(struct HirBuilder *ctx, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct MirValue *inst = mir_emit_alloca(&ctx->builder, hir_memory_type(module, type), type->alignment);
    return hir_value(inst, hir_type_pointer(module, type));
}

struct HirValue hir_emit_alloca_dynamic(struct HirBuilder *ctx, struct HirType *type, struct HirValue count,
                                        u64 alignment)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct MirType *memory = hir_memory_type(module, type);
    struct MirValue *inst = mir_emit_alloca_dynamic(&ctx->builder, memory, count.real, alignment);
    return hir_value(inst, hir_type_pointer(module, type));
}

struct HirValue hir_emit_get_bitfield(struct HirBuilder *ctx, struct HirValue addr, struct BitFieldInfo *field)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    addr = hir_emit_bitcast(ctx, addr, hir_type_pointer(module, field->storage));
    struct HirValue value = hir_emit_load(ctx, addr);

    u64 size = field->storage->size;
    if (hir_type_is_signed(field->type)) {
        u64 left = size - (field->size + field->offset);
        if (left > 0) {
            struct HirValue shift = hir_emit_integer(module, field->storage, u64_to_mpi(left));
            value = hir_emit_shl(ctx, value, shift);
        }

        u64 right = size - field->size;
        if (right > 0) {
            struct HirValue shift = hir_emit_integer(module, field->storage, u64_to_mpi(right));
            value = hir_emit_shr(ctx, value, shift);
        }
    } else {
        if (field->offset > 0) {
            struct HirValue shift = hir_emit_integer(module, field->storage, u64_to_mpi(field->offset));
            value = hir_emit_shr(ctx, value, shift);
        }

        if (field->size + field->offset < size) {
            struct mpi mask = mpi_uextend(mpi_umax_new(field->size), size);
            value = hir_emit_and(ctx, value, hir_emit_integer(module, field->storage, mask));
        }
    }

    if (hir_type_is_bool(field->type))
        return hir_value(mir_emit_ireduce(&ctx->builder, value.real, mir_type_i1()), field->type);

    return hir_emit_integral(ctx, value, field->type);
}

struct HirValue hir_emit_load(struct HirBuilder *ctx, struct HirValue addr)
{
    auto type = container_of(addr.type, struct HirPointerType, type);
    if (hir_type_is_complex(type->pointee)) {
        struct HirValue real = hir_emit_load(ctx, hir_emit_complex_real_ptr(ctx, addr));
        struct HirValue imag = hir_emit_load(ctx, hir_emit_complex_imag_ptr(ctx, addr));
        return hir_emit_complex_create(ctx, real, imag);
    }

    return emit_load(ctx, addr, type->pointee);
}

static void call_store_aggregate_coercion(struct HirBuilder *ctx, struct HirValue result, struct HirValue value,
                                          struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    auto record = container_of(type, struct HirRecordType, type);

    size_t index = 0;
    result = hir_emit_bitcast(ctx, result, hir_type_pointer(module, type));

    struct HirFieldInfo *it;
    list_for_each_entry (it, &record->fields, node) {
        struct HirValue addr = hir_emit_get_member(ctx, result, index);
        struct HirValue inst = hir_value(mir_emit_extract_member(&ctx->builder, value.real, index++), it->type);
        hir_emit_store(ctx, addr, inst);
    }
}

static void call_store_return(struct HirBuilder *ctx, struct HirValue result, struct HirValue value,
                              struct ArgInfo *abi)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirType *type = container_of(result.type, struct HirPointerType, type)->pointee;

    u64 size = type_sizeof(type);
    struct HirType *coercion = abi->coercion ? abi->coercion : type;

    if (type_sizeof(coercion) > size) {
        struct HirValue tmp = hir_emit_alloca(ctx, coercion);
        struct HirValue len = hir_emit_integer(module, hir_type_i64(), u64_to_mpi(size));
        emit_store(ctx, tmp, value);
        hir_emit_memcpy(ctx, result, tmp, len);
        return;
    }

    if (hir_type_is_record(coercion)) {
        call_store_aggregate_coercion(ctx, result, value, coercion);
        return;
    }

    if (hir_type_is_record(type)) {
        auto record_ty = container_of(type, struct HirRecordType, type);
        if (hir_type_is_vector(coercion) && !list_empty(&record_ty->fields)) {
            auto field = list_first_entry(&record_ty->fields, struct HirFieldInfo, node);
            if (type_sizeof(field->type) == type_sizeof(type)) {
                struct HirValue addr = hir_emit_get_member(ctx, result, 0);
                emit_store(ctx, addr, value);
                return;
            }
        }
    }

    emit_store(ctx, emit_addr_offset(ctx, result, abi->offset), value);
}

static struct MirInst *call_store_value(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct MirInst *inst = mir_emit_inst(value.real);
    auto call = container_of(inst, struct CallInst, inst);

    auto type = container_of(call->callee->type, struct MirFunctionType, type);
    if (type->count > 0 && type->params[0].kind == MIR_ABI_SRET) {
        struct MirValue *result = mir_get_operand(&call->inst, 0);
        mir_set_operand(&call->inst, 0, addr.real);
        auto block = list_first_entry(&ctx->builder.function->blocks, struct MirBlock, node);
        mir_builder_unlink(&ctx->builder, block, mir_emit_inst(result));
        return &call->inst;
    }

    struct ArgInfo abi = abi_return_info(module, value.type);
    call_store_return(ctx, addr, value, &abi);
    return list_last_entry(&ctx->builder.current->insts, struct MirInst, node);
}

struct MirInst *hir_emit_store(struct HirBuilder *ctx, struct HirValue dst, struct HirValue src)
{
    if (src.imag)
        return emit_complex_store(ctx, dst, src);

    if (hir_type_is_aggregate(src.type)) {
        struct MirInst *inst = mir_emit_inst(src.real);
        if (inst && inst->kind == MIR_INST_CALL)
            return call_store_value(ctx, dst, src);
    }

    return emit_store(ctx, dst, src);
}

struct HirValue hir_emit_atomic_xchg(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                     enum MirAtomicOrdering ordering)
{
    auto pointer = container_of(addr.type, struct HirPointerType, type);
    u64 alignment = pointer->pointee->alignment;
    return hir_value(mir_emit_atomic_xchg(&ctx->builder, addr.real, value.real, alignment, ordering), value.type);
}

struct HirValue hir_emit_atomic_fetch_and(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                          enum MirAtomicOrdering ordering)
{
    auto pointer = container_of(addr.type, struct HirPointerType, type);
    u64 alignment = pointer->pointee->alignment;
    return hir_value(mir_emit_atomic_and(&ctx->builder, addr.real, value.real, alignment, ordering), value.type);
}

struct HirValue hir_emit_atomic_fetch_nand(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                           enum MirAtomicOrdering ordering)
{
    auto pointer = container_of(addr.type, struct HirPointerType, type);
    u64 alignment = pointer->pointee->alignment;
    return hir_value(mir_emit_atomic_nand(&ctx->builder, addr.real, value.real, alignment, ordering), value.type);
}

struct HirValue hir_emit_atomic_fetch_or(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                         enum MirAtomicOrdering ordering)
{
    auto pointer = container_of(addr.type, struct HirPointerType, type);
    u64 alignment = pointer->pointee->alignment;
    return hir_value(mir_emit_atomic_or(&ctx->builder, addr.real, value.real, alignment, ordering), value.type);
}

struct HirValue hir_emit_atomic_fetch_xor(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                          enum MirAtomicOrdering ordering)
{
    auto pointer = container_of(addr.type, struct HirPointerType, type);
    u64 alignment = pointer->pointee->alignment;
    return hir_value(mir_emit_atomic_xor(&ctx->builder, addr.real, value.real, alignment, ordering), value.type);
}

struct HirValue hir_emit_atomic_fetch_fminimum(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                               enum MirAtomicOrdering ordering)
{
    auto pointer = container_of(addr.type, struct HirPointerType, type);
    u64 alignment = pointer->pointee->alignment;
    return hir_value(mir_emit_atomic_fminimum(&ctx->builder, addr.real, value.real, alignment, ordering), value.type);
}

struct HirValue hir_emit_atomic_fetch_fmaximum(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                               enum MirAtomicOrdering ordering)
{
    auto pointer = container_of(addr.type, struct HirPointerType, type);
    u64 alignment = pointer->pointee->alignment;
    return hir_value(mir_emit_atomic_fmaximum(&ctx->builder, addr.real, value.real, alignment, ordering), value.type);
}

struct HirValue hir_emit_atomic_fetch_fminimum_num(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                                   enum MirAtomicOrdering ordering)
{
    auto pointer = container_of(addr.type, struct HirPointerType, type);
    u64 alignment = pointer->pointee->alignment;
    return hir_value(mir_emit_atomic_fminimumnum(&ctx->builder, addr.real, value.real, alignment, ordering),
                     value.type);
}

struct HirValue hir_emit_atomic_fetch_fmaximum_num(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                                   enum MirAtomicOrdering ordering)
{
    auto pointer = container_of(addr.type, struct HirPointerType, type);
    u64 alignment = pointer->pointee->alignment;
    return hir_value(mir_emit_atomic_fmaximumnum(&ctx->builder, addr.real, value.real, alignment, ordering),
                     value.type);
}

struct HirValue hir_emit_atomic_fetch_uinc(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                           enum MirAtomicOrdering ordering)
{
    auto pointer = container_of(addr.type, struct HirPointerType, type);
    u64 alignment = pointer->pointee->alignment;
    return hir_value(mir_emit_atomic_uinc_wrap(&ctx->builder, addr.real, value.real, alignment, ordering), value.type);
}

struct HirValue hir_emit_atomic_fetch_udec(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                           enum MirAtomicOrdering ordering)
{
    auto pointer = container_of(addr.type, struct HirPointerType, type);
    u64 alignment = pointer->pointee->alignment;
    return hir_value(mir_emit_atomic_udec_wrap(&ctx->builder, addr.real, value.real, alignment, ordering), value.type);
}

struct HirValue hir_emit_atomic_fetch_add(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                          enum MirAtomicOrdering ordering)
{
    auto pointer = container_of(addr.type, struct HirPointerType, type);
    u64 alignment = pointer->pointee->alignment;

    struct MirValue *result;
    if (hir_type_is_floating(value.type)) {
        result = mir_emit_atomic_fadd(&ctx->builder, addr.real, value.real, alignment, ordering);
    } else {
        result = mir_emit_atomic_add(&ctx->builder, addr.real, value.real, alignment, ordering);
    }

    return hir_value(result, value.type);
}

struct HirValue hir_emit_atomic_fetch_sub(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                          enum MirAtomicOrdering ordering)
{
    auto pointer = container_of(addr.type, struct HirPointerType, type);
    u64 alignment = pointer->pointee->alignment;

    struct MirValue *result;
    if (hir_type_is_floating(value.type)) {
        result = mir_emit_atomic_fsub(&ctx->builder, addr.real, value.real, alignment, ordering);
    } else {
        result = mir_emit_atomic_sub(&ctx->builder, addr.real, value.real, alignment, ordering);
    }

    return hir_value(result, value.type);
}

struct HirValue hir_emit_atomic_fetch_max(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                          enum MirAtomicOrdering ordering)
{
    auto pointer = container_of(addr.type, struct HirPointerType, type);
    u64 alignment = pointer->pointee->alignment;

    struct MirValue *result;
    if (hir_type_is_floating(value.type)) {
        result = mir_emit_atomic_fmax(&ctx->builder, addr.real, value.real, alignment, ordering);
    } else if (hir_type_is_signed(value.type)) {
        result = mir_emit_atomic_smax(&ctx->builder, addr.real, value.real, alignment, ordering);
    } else {
        result = mir_emit_atomic_umax(&ctx->builder, addr.real, value.real, alignment, ordering);
    }

    return hir_value(result, value.type);
}

struct HirValue hir_emit_atomic_fetch_min(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                          enum MirAtomicOrdering ordering)
{
    auto pointer = container_of(addr.type, struct HirPointerType, type);
    u64 alignment = pointer->pointee->alignment;

    struct MirValue *result;
    if (hir_type_is_floating(value.type)) {
        result = mir_emit_atomic_fmin(&ctx->builder, addr.real, value.real, alignment, ordering);
    } else if (hir_type_is_signed(value.type)) {
        result = mir_emit_atomic_smin(&ctx->builder, addr.real, value.real, alignment, ordering);
    } else {
        result = mir_emit_atomic_umin(&ctx->builder, addr.real, value.real, alignment, ordering);
    }

    return hir_value(result, value.type);
}

struct HirValue hir_emit_atomic_add_fetch(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                          enum MirAtomicOrdering ordering)
{
    struct HirValue old = hir_emit_atomic_fetch_add(ctx, addr, value, ordering);

    struct MirValue *result;
    if (hir_type_is_floating(value.type)) {
        result = mir_emit_fadd(&ctx->builder, old.real, value.real);
    } else {
        result = mir_emit_iadd(&ctx->builder, old.real, value.real);
    }

    return hir_value(result, value.type);
}

struct HirValue hir_emit_atomic_sub_fetch(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                          enum MirAtomicOrdering ordering)
{
    struct HirValue old = hir_emit_atomic_fetch_sub(ctx, addr, value, ordering);

    struct MirValue *result;
    if (hir_type_is_floating(value.type)) {
        result = mir_emit_fsub(&ctx->builder, old.real, value.real);
    } else {
        result = mir_emit_isub(&ctx->builder, old.real, value.real);
    }

    return hir_value(result, value.type);
}

struct HirValue hir_emit_atomic_and_fetch(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                          enum MirAtomicOrdering ordering)
{
    struct HirValue old = hir_emit_atomic_fetch_and(ctx, addr, value, ordering);
    return hir_value(mir_emit_band(&ctx->builder, old.real, value.real), value.type);
}

struct HirValue hir_emit_atomic_or_fetch(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                         enum MirAtomicOrdering ordering)
{
    struct HirValue old = hir_emit_atomic_fetch_or(ctx, addr, value, ordering);
    return hir_value(mir_emit_bor(&ctx->builder, old.real, value.real), value.type);
}

struct HirValue hir_emit_atomic_xor_fetch(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                          enum MirAtomicOrdering ordering)
{
    struct HirValue old = hir_emit_atomic_fetch_xor(ctx, addr, value, ordering);
    return hir_value(mir_emit_bxor(&ctx->builder, old.real, value.real), value.type);
}

struct HirValue hir_emit_atomic_nand_fetch(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                           enum MirAtomicOrdering ordering)
{
    struct HirValue old = hir_emit_atomic_fetch_nand(ctx, addr, value, ordering);
    struct MirValue *result = mir_emit_band(&ctx->builder, old.real, value.real);
    return hir_value(mir_emit_bnot(&ctx->builder, result), value.type);
}

struct HirValue hir_emit_atomic_max_fetch(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                          enum MirAtomicOrdering ordering)
{
    struct HirValue old = hir_emit_atomic_fetch_max(ctx, addr, value, ordering);

    if (hir_type_is_floating(value.type))
        return hir_value(mir_emit_fmaxnum(&ctx->builder, old.real, value.real), value.type);

    struct MirValue *cond;
    if (hir_type_is_signed(value.type)) {
        cond = mir_emit_icmp_sgt(&ctx->builder, old.real, value.real);
    } else {
        cond = mir_emit_icmp_ugt(&ctx->builder, old.real, value.real);
    }

    return hir_value(mir_emit_select(&ctx->builder, cond, old.real, value.real), value.type);
}

struct HirValue hir_emit_atomic_min_fetch(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                          enum MirAtomicOrdering ordering)
{
    struct HirValue old = hir_emit_atomic_fetch_min(ctx, addr, value, ordering);

    if (hir_type_is_floating(value.type))
        return hir_value(mir_emit_fminnum(&ctx->builder, old.real, value.real), value.type);

    struct MirValue *cond;
    if (hir_type_is_signed(value.type)) {
        cond = mir_emit_icmp_slt(&ctx->builder, old.real, value.real);
    } else {
        cond = mir_emit_icmp_ult(&ctx->builder, old.real, value.real);
    }

    return hir_value(mir_emit_select(&ctx->builder, cond, old.real, value.real), value.type);
}

static struct HirValue emit_cmpxchg_result(struct HirBuilder *ctx, struct MirValue *pair, struct HirType *type,
                                           struct HirValue *success)
{
    struct HirValue old = hir_value(mir_emit_extract_member(&ctx->builder, pair, 0), type);
    *success = hir_value(mir_emit_extract_member(&ctx->builder, pair, 1), hir_type_bool());
    return old;
}

struct HirValue hir_emit_atomic_cmpxchg(struct HirBuilder *ctx, struct HirValue addr, struct HirValue expected,
                                        struct HirValue desired, enum MirAtomicOrdering success_ordering,
                                        enum MirAtomicOrdering failure_ordering, struct HirValue *success)
{
    auto pointer = container_of(addr.type, struct HirPointerType, type);
    u64 alignment = pointer->pointee->alignment;
    struct MirValue *pair = mir_emit_cmpxchg(&ctx->builder, addr.real, expected.real, desired.real, alignment,
                                             success_ordering, failure_ordering);
    return emit_cmpxchg_result(ctx, pair, expected.type, success);
}

struct HirValue hir_emit_atomic_cmpxchg_weak(struct HirBuilder *ctx, struct HirValue addr, struct HirValue expected,
                                             struct HirValue desired, enum MirAtomicOrdering success_ordering,
                                             enum MirAtomicOrdering failure_ordering, struct HirValue *success)
{
    auto pointer = container_of(addr.type, struct HirPointerType, type);
    u64 alignment = pointer->pointee->alignment;
    struct MirValue *pair = mir_emit_cmpxchg_weak(&ctx->builder, addr.real, expected.real, desired.real, alignment,
                                                  success_ordering, failure_ordering);
    return emit_cmpxchg_result(ctx, pair, expected.type, success);
}

struct HirValue hir_emit_atomic_test_and_set(struct HirBuilder *ctx, struct HirValue addr,
                                             enum MirAtomicOrdering ordering)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    auto pointer = container_of(addr.type, struct HirPointerType, type);
    u64 alignment = pointer->pointee->alignment;

    struct HirValue one = hir_emit_integer(module, hir_type_i8(), u64_to_mpi(1));
    struct MirValue *old = mir_emit_atomic_xchg(&ctx->builder, addr.real, one.real, alignment, ordering);
    return hir_emit_int_to_bool(ctx, hir_value(old, hir_type_i8()));
}

struct MirInst *hir_emit_atomic_clear(struct HirBuilder *ctx, struct HirValue addr, enum MirAtomicOrdering ordering)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    auto pointer = container_of(addr.type, struct HirPointerType, type);
    u64 alignment = pointer->pointee->alignment;

    struct HirValue zero = hir_emit_integer(module, hir_type_i8(), u64_to_mpi(0));
    struct MirInst *inst = mir_emit_store(&ctx->builder, addr.real, zero.real, alignment);
    mir_set_ordering(inst, ordering);
    return inst;
}

struct HirValue hir_emit_set_bitfield(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                      struct BitFieldInfo *field)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    addr = hir_emit_bitcast(ctx, addr, hir_type_pointer(module, field->storage));

    if (value.type->size < field->storage->size) {
        struct MirType *mir_type = hir_type_convert(module, field->storage);
        value = hir_value(mir_emit_uextend(&ctx->builder, value.real, mir_type), field->storage);
    } else {
        value = hir_emit_integral(ctx, value, field->storage);
    }

    if (field->size == field->storage->size) {
        hir_emit_store(ctx, addr, value);
        return hir_emit_integral(ctx, value, field->type);
    }

    struct HirValue old = hir_emit_load(ctx, addr);
    struct mpi mask = mpi_uextend(mpi_umax_new(field->size), field->storage->size);

    if (!hir_type_is_bool(field->type)) {
        value = hir_emit_and(ctx, value, hir_emit_integer(module, field->storage, mask));
    }

    struct HirValue result = value;
    if (field->offset > 0) {
        struct HirValue shift = hir_emit_integer(module, field->storage, u64_to_mpi(field->offset));
        value = hir_emit_shl(ctx, value, shift);
        mask = mpi_ishl_imm_u(mask, field->offset);
    }

    old = hir_emit_and(ctx, old, hir_emit_integer(module, field->storage, mpi_bnot(mask)));
    value = hir_emit_or(ctx, old, value);
    hir_emit_store(ctx, addr, value);

    if (hir_type_is_bool(field->type)) {
        result = hir_emit_integral(ctx, result, hir_type_u8());
        return hir_emit_ne(ctx, result, hir_emit_zero(module, result.type));
    }

    if (hir_type_is_signed(field->type)) {
        u64 high = field->storage->size - field->size;
        struct HirValue shift = hir_emit_integer(module, field->storage, u64_to_mpi(high));
        result = hir_emit_shr(ctx, hir_emit_shl(ctx, result, shift), shift);
    }

    return hir_emit_integral(ctx, result, field->type);
}

struct MirInst *hir_emit_memcpy(struct HirBuilder *ctx, struct HirValue dst, struct HirValue src, struct HirValue len)
{
    auto to = container_of(dst.type, struct HirPointerType, type);
    auto from = container_of(src.type, struct HirPointerType, type);
    return mir_emit_memcpy(&ctx->builder, dst.real, to->pointee->alignment, src.real, from->pointee->alignment,
                           len.real);
}

struct MirInst *hir_emit_memcpy_inline(struct HirBuilder *ctx, struct HirValue dst, struct HirValue src, u64 len)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    auto to = container_of(dst.type, struct HirPointerType, type);
    auto from = container_of(src.type, struct HirPointerType, type);

    struct MirValue *size = mir_emit_integer(&module->module, mir_type_i64(), u64_to_mpi(len));
    return mir_emit_memcpy_inline(&ctx->builder, dst.real, to->pointee->alignment, src.real, from->pointee->alignment,
                                  size);
}

struct MirInst *hir_emit_memmove(struct HirBuilder *ctx, struct HirValue dst, struct HirValue src, struct HirValue len)
{
    auto to = container_of(dst.type, struct HirPointerType, type);
    auto from = container_of(src.type, struct HirPointerType, type);
    return mir_emit_memmove(&ctx->builder, dst.real, to->pointee->alignment, src.real, from->pointee->alignment,
                            len.real);
}

struct MirInst *hir_emit_memset(struct HirBuilder *ctx, struct HirValue dst, struct HirValue val, struct HirValue len)
{
    auto to = container_of(dst.type, struct HirPointerType, type);
    return mir_emit_memset(&ctx->builder, dst.real, val.real, len.real, to->pointee->alignment);
}

struct MirInst *hir_emit_memset_inline(struct HirBuilder *ctx, struct HirValue dst, struct HirValue val, u64 len)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    auto to = container_of(dst.type, struct HirPointerType, type);

    struct MirValue *size = mir_emit_integer(&module->module, mir_type_i64(), u64_to_mpi(len));
    return mir_emit_memset_inline(&ctx->builder, dst.real, val.real, size, to->pointee->alignment);
}

static bool eval_integer_constant(struct MirValue *value, s64 *result)
{
    if (value && value->kind == MIR_VALUE_INTEGER) {
        auto base = container_of(value, struct MirIntegerValue, value);
        *result = mpi_to_u64(base->number);
        return true;
    }

    return false;
}

static bool eval_constant_global(struct MirValue *value, struct MirGlobal **global, s64 *offset)
{
    if (value && value->kind == MIR_VALUE_GLOBAL) {
        auto base = container_of(value, struct MirGlobalValue, value);
        *global = base->global;
        *offset = base->offset;
        return true;
    }

    struct MirInst *inst = mir_emit_inst(value);
    if (!inst || (inst->kind != MIR_INST_GETELEMENTPTR && inst->kind != MIR_INST_GETELEMENTPTR_NUW))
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

static void mir_inst_unlink(struct HirBuilder *ctx, struct HirValue value)
{
    struct MirInst *inst = mir_emit_inst(value.real);
    if (!inst || value.real->num_uses != 0)
        return;

    mir_builder_unlink(&ctx->builder, ctx->builder.current, inst);
}

static struct HirValue hir_emit_ptradd(struct HirBuilder *ctx, struct HirType *type, struct MirGlobal *global,
                                       s64 offset)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *pointer = hir_type_pointer(module, type);
    struct MirValue *new = mir_emit_global(&module->module, global, 0);

    if (offset == 0)
        return hir_value(new, pointer);

    struct MirValue *byte_offset = mir_emit_integer(&module->module, mir_type_i64(), u64_to_mpi(offset));
    struct MirValue *inst = mir_emit_ptradd(&ctx->builder, new, byte_offset);
    return hir_value(inst, pointer);
}

struct HirValue hir_emit_ptr_stride(struct HirBuilder *ctx, struct HirValue addr, struct HirValue index)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirType *type = container_of(addr.type, struct HirPointerType, type)->pointee;

    s64 value, offset;
    struct MirGlobal *global;
    if (eval_integer_constant(index.real, &value) && eval_constant_global(addr.real, &global, &offset)) {
        mir_inst_unlink(ctx, addr);
        return hir_emit_ptradd(ctx, type, global, offset + value * type_sizeof(type));
    }

    struct MirType *mir_type = hir_type_convert(module, type);
    return hir_value(mir_emit_getelementptr(&ctx->builder, mir_type, addr.real, &index.real, 1),
                     hir_type_pointer(module, type));
}

struct HirValue hir_emit_get_element(struct HirBuilder *ctx, struct HirValue addr, struct HirValue index)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    auto pointer = container_of(addr.type, struct HirPointerType, type);
    auto array = container_of(pointer->pointee, struct HirArrayType, type);

    s64 value, offset;
    struct MirGlobal *global;
    if (eval_integer_constant(index.real, &value) && eval_constant_global(addr.real, &global, &offset)) {
        mir_inst_unlink(ctx, addr);
        return hir_emit_ptradd(ctx, array->elem, global, offset + value * type_sizeof(array->elem));
    }

    struct MirValue *indices[] = {
        mir_emit_integer(&module->module, mir_type_i64(), u64_to_mpi(0)),
        index.real,
    };

    struct MirType *type = hir_type_convert(module, pointer->pointee);
    struct MirValue *inst = mir_emit_getelementptr(&ctx->builder, type, addr.real, indices, 2);
    return hir_value(inst, hir_type_pointer(module, array->elem));
}

struct HirValue hir_emit_get_member(struct HirBuilder *ctx, struct HirValue addr, size_t index)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    auto pointer = container_of(addr.type, struct HirPointerType, type);
    auto record = container_of(pointer->pointee, struct HirRecordType, type);

    struct HirFieldInfo *field = type_field_at(record, index);
    struct BitFieldInfo *bitfield = hir_type_bitfield(module, &record->type, index);

    struct HirType *type = bitfield ? bitfield->storage : field->type;
    if (record->IsUnion)
        return hir_value(addr.real, hir_type_pointer(module, type));

    s64 offset;
    u64 value = field->offset - (bitfield ? bitfield->offset : 0);

    struct MirGlobal *global;
    if (eval_constant_global(addr.real, &global, &offset)) {
        mir_inst_unlink(ctx, addr);
        return hir_emit_ptradd(ctx, type, global, offset + value / 8);
    }

    size_t *indexes;
    struct MirStructType *struct_ty = type_convert_struct(module, record, &indexes);

    if (bitfield && indexes[index] == 0)
        return hir_value(addr.real, hir_type_pointer(module, type));

    struct MirValue *indices[] = {
        mir_emit_integer(&module->module, mir_type_i32(), u64_to_mpi(0)),
        mir_emit_integer(&module->module, mir_type_i32(), u64_to_mpi(indexes[index])),
    };

    struct MirValue *inst = mir_emit_getelementptr_nuw(&ctx->builder, &struct_ty->type, addr.real, indices, 2);
    return hir_value(inst, hir_type_pointer(module, type));
}

struct HirValue hir_emit_complex_real(struct HirBuilder *ctx, struct HirValue value)
{
    auto complex = container_of(value.type, struct HirComplexType, type);

    struct MirValue *real = value.real;
    if (real && !value.imag && mir_type_is_struct(real->type))
        real = mir_emit_extract_member(&ctx->builder, value.real, 0);

    return hir_value(real, complex->elem);
}

struct HirValue hir_emit_complex_imag(struct HirBuilder *ctx, struct HirValue value)
{
    auto complex = container_of(value.type, struct HirComplexType, type);

    struct MirValue *imag = value.imag;
    if (!imag && value.real && mir_type_is_struct(value.real->type))
        imag = mir_emit_extract_member(&ctx->builder, value.real, 1);

    return hir_value(imag, complex->elem);
}

struct HirValue hir_emit_complex_real_ptr(struct HirBuilder *ctx, struct HirValue addr)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct MirValue *indices[] = {
        mir_emit_integer(&module->module, mir_type_i32(), u64_to_mpi(0)),
        mir_emit_integer(&module->module, mir_type_i32(), u64_to_mpi(0)),
    };

    auto pointer = container_of(addr.type, struct HirPointerType, type);
    struct MirType *type = hir_type_convert(module, pointer->pointee);
    struct MirValue *part = mir_emit_getelementptr_nuw(&ctx->builder, type, addr.real, indices, 2);

    auto complex = container_of(pointer->pointee, struct HirComplexType, type);
    return hir_value(part, hir_type_pointer(module, complex->elem));
}

struct HirValue hir_emit_complex_imag_ptr(struct HirBuilder *ctx, struct HirValue addr)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct MirValue *indices[] = {
        mir_emit_integer(&module->module, mir_type_i32(), u64_to_mpi(0)),
        mir_emit_integer(&module->module, mir_type_i32(), u64_to_mpi(1)),
    };

    auto pointer = container_of(addr.type, struct HirPointerType, type);
    struct MirType *type = hir_type_convert(module, pointer->pointee);
    struct MirValue *part = mir_emit_getelementptr_nuw(&ctx->builder, type, addr.real, indices, 2);

    auto complex = container_of(pointer->pointee, struct HirComplexType, type);
    return hir_value(part, hir_type_pointer(module, complex->elem));
}

struct HirValue hir_emit_complex_create(struct HirBuilder *ctx, struct HirValue real, struct HirValue imag)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirType *type = hir_type_complex(module, real.type);
    return (struct HirValue){.type = type, .real = real.real, .imag = imag.real};
}

struct HirValue hir_emit_ptrmask(struct HirBuilder *ctx, struct HirValue addr, struct HirValue mask)
{
    return hir_value(mir_emit_ptrmask(&ctx->builder, addr.real, mask.real), addr.type);
}

struct HirValue hir_emit_object_size(struct HirBuilder *ctx, struct HirValue addr, bool min, bool dynamic)
{
    return hir_value(mir_emit_object_size(&ctx->builder, addr.real, min, true, dynamic), hir_type_u64());
}

struct MirInst *hir_emit_va_start(struct HirBuilder *ctx, struct HirValue addr)
{
    return mir_emit_va_start(&ctx->builder, addr.real);
}

struct MirInst *hir_emit_va_end(struct HirBuilder *ctx, struct HirValue addr)
{
    return mir_emit_va_end(&ctx->builder, addr.real);
}

struct MirInst *hir_emit_va_copy(struct HirBuilder *ctx, struct HirValue dst, struct HirValue src)
{
    return mir_emit_va_copy(&ctx->builder, dst.real, src.real);
}

struct HirValue hir_emit_va_arg(struct HirBuilder *ctx, struct HirValue addr, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirValue result;
    if (target_x86_64(module->module.target))
        result = x86_emit_va_arg(ctx, addr, type);
    else if (target_aarch64(module->module.target))
        result = aarch64_emit_va_arg(ctx, addr, type);
    else
        unreachable();

    return hir_type_is_aggregate(type) ? result : emit_scalar_load(ctx, result);
}

static u32 hir_member_index(struct HirValue record, struct HirFieldInfo *field)
{
    auto type = container_of(record.real->type, struct MirStructType, type);

    u64 offset = 0;
    for (u32 index = 0; index < type->count; index++) {
        struct MirType *member = type->fields[index];
        if (!type->packed)
            offset = ALIGN(offset, mir_type_alignof(member));

        if (offset * 8 == field->offset)
            return index;

        offset += mir_type_sizeof(member);
    }

    unreachable();
}

struct HirValue hir_emit_extract_member(struct HirBuilder *ctx, struct HirValue record, u32 index)
{
    auto type = container_of(record.type, struct HirRecordType, type);

    struct HirFieldInfo *field = type_field_at(type, index);
    assert(!type->IsUnion && !field->IsBitField);

    struct MirValue *value = mir_emit_extract_member(&ctx->builder, record.real, hir_member_index(record, field));
    if (hir_type_is_bool(field->type) && value->type != mir_type_i1()) {
        struct HirValue storage = hir_value(value, hir_type_u8());
        value = hir_emit_int_to_bool(ctx, storage).real;
    }

    struct HirValue result = hir_value(value, field->type);
    if (hir_type_is_complex(field->type)) {
        struct HirValue real = hir_emit_complex_real(ctx, result);
        struct HirValue imag = hir_emit_complex_imag(ctx, result);
        return hir_emit_complex_create(ctx, real, imag);
    }

    return result;
}

struct HirValue hir_emit_insert_member(struct HirBuilder *ctx, struct HirValue record, struct HirValue value, u32 index)
{
    auto type = container_of(record.type, struct HirRecordType, type);

    struct HirFieldInfo *field = type_field_at(type, index);
    assert(!type->IsUnion && !field->IsBitField);

    u32 member_index = hir_member_index(record, field);
    auto struct_ty = container_of(record.real->type, struct MirStructType, type);
    struct MirType *member_type = struct_ty->fields[member_index];

    struct MirValue *member = hir_value_convert(ctx, value);
    if (hir_type_is_bool(field->type) && member_type != mir_type_i1()) {
        member = hir_emit_bool_to_int(ctx, value, hir_type_u8()).real;
    }

    return hir_value(mir_emit_insert_member(&ctx->builder, record.real, member, member_index), record.type);
}

static struct HirValue hir_vec_cmp(struct HirBuilder *ctx, struct MirValue *value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    auto vector = container_of(type, struct HirVectorType, type);

    if (hir_type_is_bool(vector->elem))
        return hir_value(value, type);

    struct MirType *conv = hir_type_convert(module, type);
    return hir_value(mir_emit_sextend(&ctx->builder, value, conv), type);
}

struct HirValue hir_emit_vec_eq(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs, struct HirType *type)
{
    auto vector = container_of(lhs.type, struct HirVectorType, type);

    struct MirValue *result;
    if (hir_type_is_floating(vector->elem))
        result = mir_emit_fcmp_oeq(&ctx->builder, lhs.real, rhs.real);
    else
        result = mir_emit_icmp_eq(&ctx->builder, lhs.real, rhs.real);

    return hir_vec_cmp(ctx, result, type);
}

struct HirValue hir_emit_vec_ne(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs, struct HirType *type)
{
    auto vector = container_of(lhs.type, struct HirVectorType, type);

    struct MirValue *result;
    if (hir_type_is_floating(vector->elem))
        result = mir_emit_fcmp_une(&ctx->builder, lhs.real, rhs.real);
    else
        result = mir_emit_icmp_ne(&ctx->builder, lhs.real, rhs.real);

    return hir_vec_cmp(ctx, result, type);
}

struct HirValue hir_emit_vec_lt(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs, struct HirType *type)
{
    auto vector = container_of(lhs.type, struct HirVectorType, type);

    struct MirValue *result;
    if (hir_type_is_floating(vector->elem))
        result = mir_emit_fcmp_olt(&ctx->builder, lhs.real, rhs.real);
    else if (hir_type_is_signed(vector->elem))
        result = mir_emit_icmp_slt(&ctx->builder, lhs.real, rhs.real);
    else
        result = mir_emit_icmp_ult(&ctx->builder, lhs.real, rhs.real);

    return hir_vec_cmp(ctx, result, type);
}

struct HirValue hir_emit_vec_le(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs, struct HirType *type)
{
    auto vector = container_of(lhs.type, struct HirVectorType, type);

    struct MirValue *result;
    if (hir_type_is_floating(vector->elem))
        result = mir_emit_fcmp_ole(&ctx->builder, lhs.real, rhs.real);
    else if (hir_type_is_signed(vector->elem))
        result = mir_emit_icmp_sle(&ctx->builder, lhs.real, rhs.real);
    else
        result = mir_emit_icmp_ule(&ctx->builder, lhs.real, rhs.real);

    return hir_vec_cmp(ctx, result, type);
}

struct HirValue hir_emit_vec_gt(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs, struct HirType *type)
{
    auto vector = container_of(lhs.type, struct HirVectorType, type);

    struct MirValue *result;
    if (hir_type_is_floating(vector->elem))
        result = mir_emit_fcmp_ogt(&ctx->builder, lhs.real, rhs.real);
    else if (hir_type_is_signed(vector->elem))
        result = mir_emit_icmp_sgt(&ctx->builder, lhs.real, rhs.real);
    else
        result = mir_emit_icmp_ugt(&ctx->builder, lhs.real, rhs.real);

    return hir_vec_cmp(ctx, result, type);
}

struct HirValue hir_emit_vec_ge(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs, struct HirType *type)
{
    auto vector = container_of(lhs.type, struct HirVectorType, type);

    struct MirValue *result;
    if (hir_type_is_floating(vector->elem))
        result = mir_emit_fcmp_oge(&ctx->builder, lhs.real, rhs.real);
    else if (hir_type_is_signed(vector->elem))
        result = mir_emit_icmp_sge(&ctx->builder, lhs.real, rhs.real);
    else
        result = mir_emit_icmp_uge(&ctx->builder, lhs.real, rhs.real);

    return hir_vec_cmp(ctx, result, type);
}

struct HirValue hir_emit_vec_extract(struct HirBuilder *ctx, struct HirValue vec, struct HirValue index)
{
    auto vector = container_of(vec.type, struct HirVectorType, type);
    return hir_value(mir_emit_extract_element(&ctx->builder, vec.real, index.real), vector->elem);
}

struct HirValue hir_emit_vec_insert(struct HirBuilder *ctx, struct HirValue vec, struct HirValue value,
                                    struct HirValue index)
{
    return hir_value(mir_emit_insert_element(&ctx->builder, vec.real, value.real, index.real), vec.type);
}

struct HirValue hir_emit_vec_splat(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    auto vector = container_of(type, struct HirVectorType, type);

    struct MirValue *poison = mir_emit_poison(&module->module, hir_type_convert(module, type));
    struct MirValue *index = mir_emit_integer(&module->module, mir_type_i64(), u64_to_mpi(0));
    struct MirValue *result = mir_emit_insert_element(&ctx->builder, poison, value.real, index);

    s32 *mask = arena_bump(&module->arena, vector->count * sizeof(s32));
    memset(mask, 0, vector->count * sizeof(s32));

    return hir_value(mir_emit_shuffle_vector(&ctx->builder, result, poison, mask, vector->count), type);
}

struct HirValue hir_emit_vec_shuffle(struct HirBuilder *ctx, struct HirValue vec1, struct HirValue vec2, s32 indices[],
                                     u32 count)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    auto vector = container_of(vec1.type, struct HirVectorType, type);

    struct HirType *type = hir_type_vector(module, vector->elem, count);
    return hir_value(mir_emit_shuffle_vector(&ctx->builder, vec1.real, vec2.real, indices, count), type);
}

struct HirValue hir_emit_vec_shuffle_dynamic(struct HirBuilder *ctx, struct HirValue vec, struct HirValue indices)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    auto vector = container_of(vec.type, struct HirVectorType, type);
    auto mask = container_of(indices.type, struct HirVectorType, type);

    u64 bound = roundup_pow_of_two(vector->count);
    struct mpi bits = mpi_new(mask->elem->size, bound - 1, 0);

    struct HirValue *elems = arena_bump(&module->arena, mask->count * sizeof(struct HirValue));
    for (u32 i = 0; i < mask->count; i++) {
        elems[i] = hir_emit_integer(module, mask->elem, bits);
    }

    struct HirValue wrap = hir_emit_vector(module, indices.type, elems);
    indices = hir_emit_and(ctx, indices, wrap);

    struct HirValue result = hir_emit_poison(module, vec.type);
    for (u32 i = 0; i < vector->count; i++) {
        struct HirValue lane = hir_emit_integer(module, hir_type_i64(), u64_to_mpi(i));
        struct HirValue index = hir_emit_vec_extract(ctx, indices, lane);
        struct HirValue value = hir_emit_vec_extract(ctx, vec, index);
        result = hir_emit_vec_insert(ctx, result, value, lane);
    }

    return result;
}

struct HirValue hir_emit_vec_ternary(struct HirBuilder *ctx, struct HirValue cond, struct HirValue lhs,
                                     struct HirValue rhs)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    auto vector = container_of(cond.type, struct HirVectorType, type);

    struct MirValue *mask = cond.real;
    if (!hir_type_is_bool(vector->elem)) {
        struct MirValue *zero = hir_emit_zero(module, cond.type).real;
        mask = mir_emit_icmp_slt(&ctx->builder, cond.real, zero);
    }

    return hir_value(mir_emit_select(&ctx->builder, mask, lhs.real, rhs.real), lhs.type);
}

static struct HirType *hir_scalar_type(struct HirType *type)
{
    if (!hir_type_is_vector(type))
        return type;

    return container_of(type, struct HirVectorType, type)->elem;
}

struct HirValue hir_emit_reduce_add(struct HirBuilder *ctx, struct HirValue vec)
{
    return hir_value(mir_emit_reduce_add(&ctx->builder, vec.real), hir_scalar_type(vec.type));
}

struct HirValue hir_emit_reduce_mul(struct HirBuilder *ctx, struct HirValue vec)
{
    return hir_value(mir_emit_reduce_mul(&ctx->builder, vec.real), hir_scalar_type(vec.type));
}

struct HirValue hir_emit_reduce_and(struct HirBuilder *ctx, struct HirValue vec)
{
    return hir_value(mir_emit_reduce_and(&ctx->builder, vec.real), hir_scalar_type(vec.type));
}

struct HirValue hir_emit_reduce_or(struct HirBuilder *ctx, struct HirValue vec)
{
    return hir_value(mir_emit_reduce_or(&ctx->builder, vec.real), hir_scalar_type(vec.type));
}

struct HirValue hir_emit_reduce_xor(struct HirBuilder *ctx, struct HirValue vec)
{
    return hir_value(mir_emit_reduce_xor(&ctx->builder, vec.real), hir_scalar_type(vec.type));
}

struct HirValue hir_emit_reduce_max(struct HirBuilder *ctx, struct HirValue vec)
{
    struct HirType *type = hir_scalar_type(vec.type);

    struct MirValue *inst;
    if (hir_type_is_floating(type)) {
        inst = mir_emit_reduce_fmax(&ctx->builder, vec.real);
    } else if (hir_type_is_signed(type)) {
        inst = mir_emit_reduce_smax(&ctx->builder, vec.real);
    } else {
        inst = mir_emit_reduce_umax(&ctx->builder, vec.real);
    }

    return hir_value(inst, type);
}

struct HirValue hir_emit_reduce_min(struct HirBuilder *ctx, struct HirValue vec)
{
    struct HirType *type = hir_scalar_type(vec.type);

    struct MirValue *inst;
    if (hir_type_is_floating(type)) {
        inst = mir_emit_reduce_fmin(&ctx->builder, vec.real);
    } else if (hir_type_is_signed(type)) {
        inst = mir_emit_reduce_smin(&ctx->builder, vec.real);
    } else {
        inst = mir_emit_reduce_umin(&ctx->builder, vec.real);
    }

    return hir_value(inst, type);
}

struct HirValue hir_emit_reduce_fmaximum(struct HirBuilder *ctx, struct HirValue vec)
{
    return hir_value(mir_emit_reduce_fmaximum(&ctx->builder, vec.real), hir_scalar_type(vec.type));
}

struct HirValue hir_emit_reduce_fminimum(struct HirBuilder *ctx, struct HirValue vec)
{
    return hir_value(mir_emit_reduce_fminimum(&ctx->builder, vec.real), hir_scalar_type(vec.type));
}

struct HirValue hir_emit_reduce_fadd(struct HirBuilder *ctx, struct HirValue start, struct HirValue vec)
{
    return hir_value(mir_emit_reduce_fadd(&ctx->builder, start.real, vec.real), start.type);
}

struct HirValue hir_emit_reduce_fadd_reassoc(struct HirBuilder *ctx, struct HirValue start, struct HirValue vec)
{
    return hir_value(mir_emit_reduce_fadd_reassoc(&ctx->builder, start.real, vec.real), start.type);
}

struct HirValue hir_emit_minus(struct HirBuilder *ctx, struct HirValue value)
{
    struct HirType *type = value.type;
    if (hir_type_is_complex(type)) {
        struct HirValue real = hir_emit_complex_real(ctx, value);
        struct HirValue imag = hir_emit_complex_imag(ctx, value);

        if (!hir_type_is_signed(real.type)) {
            real = hir_emit_minus(ctx, real);
            imag = hir_emit_minus(ctx, imag);
        } else {
            real = hir_value(mir_emit_ineg(&ctx->builder, real.real), real.type);
            imag = hir_value(mir_emit_ineg(&ctx->builder, imag.real), imag.type);
        }

        return hir_emit_complex_create(ctx, real, imag);
    }

    struct HirType *elem = hir_scalar_type(type);

    struct MirValue *inst;
    if (hir_type_is_floating(elem))
        inst = mir_emit_fneg(&ctx->builder, value.real);
    else if (hir_type_is_signed(elem))
        inst = mir_emit_ineg_nsw(&ctx->builder, value.real);
    else
        inst = mir_emit_ineg(&ctx->builder, value.real);

    return hir_value(inst, type);
}

struct HirValue hir_emit_not(struct HirBuilder *ctx, struct HirValue value)
{
    struct HirType *type = value.type;
    if (hir_type_is_complex(type)) {
        struct HirValue real = hir_emit_complex_real(ctx, value);
        struct HirValue imag = hir_emit_complex_imag(ctx, value);

        if (hir_type_is_signed(imag.type))
            imag = hir_value(mir_emit_ineg(&ctx->builder, imag.real), imag.type);
        else
            imag = hir_emit_minus(ctx, imag);

        return hir_emit_complex_create(ctx, real, imag);
    }

    return hir_value(mir_emit_bnot(&ctx->builder, value.real), type);
}

struct HirValue hir_emit_popcnt(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_popcnt(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_clrsb(struct HirBuilder *ctx, struct HirValue value)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue zero = hir_emit_zero(module, value.type);
    struct HirValue negative = hir_emit_lt(ctx, value, zero);
    struct HirValue inverted = hir_emit_xor(ctx, value, hir_emit_integer(module, value.type, u64_to_mpi(-1)));
    struct HirValue magnitude = hir_emit_select(ctx, negative, inverted, value);
    struct HirValue count = hir_emit_clz(ctx, magnitude, false);
    struct HirValue one = hir_emit_integer(module, value.type, u64_to_mpi(1));
    return hir_value(mir_emit_isub_nuw(&ctx->builder, count.real, one.real), value.type);
}

struct HirValue hir_emit_ffs(struct HirBuilder *ctx, struct HirValue value)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    if (mir_value_is_zero(value.real))
        return hir_emit_zero(module, hir_type_i32());

    struct HirValue one = hir_emit_integer(module, value.type, u64_to_mpi(1));
    struct HirValue count = hir_emit_ctz(ctx, value, true);
    struct HirValue result = hir_emit_add(ctx, count, one);

    struct HirValue zero = hir_emit_zero(module, value.type);
    struct HirValue is_zero = hir_emit_eq(ctx, value, zero);
    result = hir_emit_select(ctx, is_zero, zero, result);

    return hir_emit_integral(ctx, result, hir_type_i32());
}

struct HirValue hir_emit_parity(struct HirBuilder *ctx, struct HirValue value)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue popcount = hir_emit_popcnt(ctx, value);
    struct HirValue one = hir_emit_integer(module, value.type, u64_to_mpi(1));
    return hir_emit_and(ctx, popcount, one);
}

struct HirValue hir_emit_bswap(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_bswap(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_bitrev(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_bitrev(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_is_constant(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_is_constant(&ctx->builder, hir_value_convert(ctx, value)), hir_type_bool());
}

struct HirValue hir_emit_fabs(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_fabs(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_floor(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_floor(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_ceil(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_ceil(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_sin(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_sin(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_cos(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_cos(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_tan(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_tan(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_asin(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_asin(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_acos(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_acos(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_atan(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_atan(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_sinh(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_sinh(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_cosh(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_cosh(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_tanh(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_tanh(&ctx->builder, value.real), value.type);
}

static struct HirValue hir_emit_sincos_result(struct HirBuilder *ctx, struct HirValue value, struct HirValue *cos,
                                              struct MirValue *result)
{
    struct HirValue sin = hir_value(mir_emit_extract_member(&ctx->builder, result, 0), value.type);
    *cos = hir_value(mir_emit_extract_member(&ctx->builder, result, 1), value.type);
    return sin;
}

struct HirValue hir_emit_sincos(struct HirBuilder *ctx, struct HirValue value, struct HirValue *cos)
{
    struct MirValue *result = mir_emit_sincos(&ctx->builder, value.real);
    return hir_emit_sincos_result(ctx, value, cos, result);
}

struct HirValue hir_emit_sincospi(struct HirBuilder *ctx, struct HirValue value, struct HirValue *cos)
{
    struct MirValue *result = mir_emit_sincospi(&ctx->builder, value.real);
    return hir_emit_sincos_result(ctx, value, cos, result);
}

struct HirValue hir_emit_exp(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_exp(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_exp2(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_exp2(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_exp10(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_exp10(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_log(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_log(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_log2(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_log2(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_log10(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_log10(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_sqrt(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_sqrt(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_trunc(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_trunc(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_round(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_round(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_roundeven(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_roundeven(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_rint(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_rint(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_nearbyint(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_nearbyint(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_canonicalize(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_canonicalize(&ctx->builder, value.real), value.type);
}

struct HirValue hir_emit_frexp(struct HirBuilder *ctx, struct HirValue value, struct HirValue exp)
{
    struct MirValue *result = mir_emit_frexp(&ctx->builder, value.real);
    struct HirType *type = container_of(exp.type, struct HirPointerType, type)->pointee;
    struct HirValue exponent = hir_value(mir_emit_extract_member(&ctx->builder, result, 1), type);
    hir_emit_store(ctx, exp, exponent);
    return hir_value(mir_emit_extract_member(&ctx->builder, result, 0), value.type);
}

struct HirValue hir_emit_modf(struct HirBuilder *ctx, struct HirValue value, struct HirValue iptr)
{
    struct MirValue *result = mir_emit_modf(&ctx->builder, value.real);
    struct HirValue fraction = hir_value(mir_emit_extract_member(&ctx->builder, result, 0), value.type);
    struct HirValue integral = hir_value(mir_emit_extract_member(&ctx->builder, result, 1), value.type);
    hir_emit_store(ctx, iptr, integral);
    return fraction;
}

struct HirValue hir_emit_abs(struct HirBuilder *ctx, struct HirValue value, bool poison)
{
    return hir_value(mir_emit_iabs(&ctx->builder, value.real, poison), value.type);
}

struct HirValue hir_emit_clz(struct HirBuilder *ctx, struct HirValue value, bool is_zero_poison)
{
    return hir_value(mir_emit_clz(&ctx->builder, value.real, is_zero_poison), value.type);
}

struct HirValue hir_emit_ctz(struct HirBuilder *ctx, struct HirValue value, bool is_zero_poison)
{
    return hir_value(mir_emit_ctz(&ctx->builder, value.real, is_zero_poison), value.type);
}

struct HirValue hir_emit_is_fp_class(struct HirBuilder *ctx, struct HirValue value, u32 mask)
{
    struct HirType *type = hir_type_bool();
    if (hir_type_is_vector(value.type)) {
        auto module = container_of(ctx->builder.module, struct HirModule, module);
        auto vector = container_of(value.type, struct HirVectorType, type);
        type = hir_type_vector(module, type, vector->count);
    }

    return hir_value(mir_emit_is_fp_class(&ctx->builder, value.real, mask), type);
}

static struct MirValue *build_fmuladd(struct HirBuilder *ctx, struct MirInst *mul, struct MirValue *add, bool neg_mul,
                                      bool neg_add)
{
    struct MirValue *lhs = mir_get_operand(mul, 0);
    if (neg_mul)
        lhs = mir_emit_fneg(&ctx->builder, lhs);

    if (neg_add)
        add = mir_emit_fneg(&ctx->builder, add);

    struct MirValue *result = mir_emit_fmuladd(&ctx->builder, lhs, mir_get_operand(mul, 1), add);
    mir_builder_unlink(&ctx->builder, ctx->builder.current, mul);

    return result;
}

static struct MirValue *try_emit_fmuladd(struct HirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs, bool sub)
{
    struct MirValue *LHS = lhs;
    struct MirValue *RHS = rhs;

    bool NegLHS = false;
    struct MirInst *LHSUnOp = mir_emit_inst(LHS);
    if (LHSUnOp != nullptr && LHSUnOp->kind == MIR_INST_FNEG && LHS->num_uses == 0) {
        struct MirValue *operand = mir_get_operand(LHSUnOp, 0);
        if (operand->num_uses == 1) {
            LHS = operand;
            NegLHS = true;
        }
    }

    bool NegRHS = false;
    struct MirInst *RHSUnOp = mir_emit_inst(RHS);
    if (RHSUnOp != nullptr && RHSUnOp->kind == MIR_INST_FNEG && RHS->num_uses == 0) {
        struct MirValue *operand = mir_get_operand(RHSUnOp, 0);
        if (operand->num_uses == 1) {
            RHS = operand;
            NegRHS = true;
        }
    }

    struct MirInst *LHSBinOp = mir_emit_inst(LHS);
    if (LHSBinOp != nullptr && LHSBinOp->kind == MIR_INST_FMUL && (LHS->num_uses == 0 || NegLHS)) {
        if (NegLHS)
            mir_builder_unlink(&ctx->builder, ctx->builder.current, LHSUnOp);

        return build_fmuladd(ctx, LHSBinOp, rhs, NegLHS, sub);
    }

    struct MirInst *RHSBinOp = mir_emit_inst(RHS);
    if (RHSBinOp != nullptr && RHSBinOp->kind == MIR_INST_FMUL && (RHS->num_uses == 0 || NegRHS)) {
        if (NegRHS)
            mir_builder_unlink(&ctx->builder, ctx->builder.current, RHSUnOp);

        return build_fmuladd(ctx, RHSBinOp, lhs, sub != NegRHS, false);
    }

    return nullptr;
}

struct HirValue hir_emit_add(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct HirType *type = lhs.type;
    if (hir_type_is_complex(type)) {
        struct HirValue a = hir_emit_complex_real(ctx, lhs);
        struct HirValue b = hir_emit_complex_imag(ctx, lhs);
        struct HirValue c = hir_emit_complex_real(ctx, rhs);
        struct HirValue d = hir_emit_complex_imag(ctx, rhs);

        struct HirValue real, imag;
        if (hir_type_is_floating(a.type)) {
            real = hir_value(mir_emit_fadd(&ctx->builder, a.real, c.real), a.type);
            imag = hir_value(mir_emit_fadd(&ctx->builder, b.real, d.real), b.type);
        } else {
            real = hir_value(mir_emit_iadd(&ctx->builder, a.real, c.real), a.type);
            imag = hir_value(mir_emit_iadd(&ctx->builder, b.real, d.real), b.type);
        }

        return hir_emit_complex_create(ctx, real, imag);
    }

    struct HirType *elem = hir_scalar_type(type);

    struct MirValue *inst;
    if (hir_type_is_floating(elem)) {
        struct MirValue *fmuladd = try_emit_fmuladd(ctx, lhs.real, rhs.real, false);
        inst = fmuladd ?: mir_emit_fadd(&ctx->builder, lhs.real, rhs.real);
    } else if (hir_type_is_signed(elem)) {
        inst = mir_emit_iadd_nsw(&ctx->builder, lhs.real, rhs.real);
    } else {
        inst = mir_emit_iadd(&ctx->builder, lhs.real, rhs.real);
    }

    return hir_value(inst, type);
}

struct HirValue hir_emit_sub(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct HirType *type = lhs.type;
    if (hir_type_is_complex(type)) {
        struct HirValue a = hir_emit_complex_real(ctx, lhs);
        struct HirValue b = hir_emit_complex_imag(ctx, lhs);
        struct HirValue c = hir_emit_complex_real(ctx, rhs);
        struct HirValue d = hir_emit_complex_imag(ctx, rhs);

        struct HirValue real, imag;
        if (hir_type_is_floating(a.type)) {
            real = hir_value(mir_emit_fsub(&ctx->builder, a.real, c.real), a.type);
            imag = hir_value(mir_emit_fsub(&ctx->builder, b.real, d.real), b.type);
        } else {
            real = hir_value(mir_emit_isub(&ctx->builder, a.real, c.real), a.type);
            imag = hir_value(mir_emit_isub(&ctx->builder, b.real, d.real), b.type);
        }

        return hir_emit_complex_create(ctx, real, imag);
    }

    struct HirType *elem = hir_scalar_type(type);

    struct MirValue *inst;
    if (hir_type_is_floating(elem)) {
        struct MirValue *fmuladd = try_emit_fmuladd(ctx, lhs.real, rhs.real, true);
        inst = fmuladd ?: mir_emit_fsub(&ctx->builder, lhs.real, rhs.real);
    } else if (hir_type_is_signed(elem)) {
        inst = mir_emit_isub_nsw(&ctx->builder, lhs.real, rhs.real);
    } else {
        inst = mir_emit_isub(&ctx->builder, lhs.real, rhs.real);
    }

    return hir_value(inst, type);
}

static struct HirValue complex_runtime_call(struct HirBuilder *ctx, struct HirType *type, struct HirValue a,
                                            struct HirValue b, struct HirValue c, struct HirValue d, bool divide)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    const char *name;
    switch (a.type->kind) {
    case HIR_TYPE_F16:
        name = divide ? "__divhc3" : "__mulhc3";
        break;
    case HIR_TYPE_F32:
        name = divide ? "__divsc3" : "__mulsc3";
        break;
    case HIR_TYPE_F64:
        name = divide ? "__divdc3" : "__muldc3";
        break;
    case HIR_TYPE_F80:
        name = divide ? "__divxc3" : "__mulxc3";
        break;
    case HIR_TYPE_F128:
        name = divide ? "__divtc3" : "__multc3";
        break;
    default:
        unreachable();
    }

    struct HirValue callee = {};
    struct HirType *params[] = {a.type, a.type, a.type, a.type};

    struct HirType *new = hir_type_function(module, type, params, 4, false);
    auto function = container_of(new, struct HirFunctionType, type);

    struct MirFunction *it;
    list_for_each_entry (it, &module->module.functions, node) {
        if (!strcmp(it->symbol->name, name)) {
            callee = hir_value(mir_emit_function(&module->module, it), hir_type_pointer(module, &function->type));
            break;
        }
    }

    if (hir_value_empty(callee)) {
        struct HirFunction *new = hir_module_function(module, function, name, MIR_LINKAGE_IMPORT, false, false);
        callee = hir_emit_function(module, new);
    }

    bool hasLV[] = {false, false, false, false};
    struct HirValue args[] = {a, b, c, d};
    return hir_emit_call(ctx, callee, args, hasLV, 4);
}

static struct HirValue emit_complex_fmul(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct HirValue a = hir_emit_complex_real(ctx, lhs);
    struct HirValue c = hir_emit_complex_real(ctx, rhs);
    struct HirValue b = hir_emit_complex_imag(ctx, lhs);
    struct HirValue d = hir_emit_complex_imag(ctx, rhs);

    struct HirValue ac = hir_emit_mul(ctx, a, c);
    struct HirValue bd = hir_emit_mul(ctx, b, d);
    struct HirValue ad = hir_emit_mul(ctx, a, d);
    struct HirValue bc = hir_emit_mul(ctx, b, c);

    struct HirValue real = hir_value(mir_emit_fsub(&ctx->builder, ac.real, bd.real), a.type);
    struct HirValue imag = hir_value(mir_emit_fadd(&ctx->builder, ad.real, bc.real), b.type);
    struct HirValue result = hir_emit_complex_create(ctx, real, imag);

    struct MirBlock *bb_current = ctx->builder.current;
    struct MirBlock *bb_imag = hir_block_new(ctx);
    struct MirBlock *bb_libm = hir_block_new(ctx);
    struct MirBlock *bb_cont = hir_block_new(ctx);

    struct HirValue real_nan = hir_emit_uno(ctx, real, real);
    hir_emit_brif(ctx, real_nan, bb_imag, bb_cont);

    hir_builder_append(ctx, bb_imag);
    struct HirValue imag_nan = hir_emit_uno(ctx, imag, imag);
    hir_emit_brif(ctx, imag_nan, bb_libm, bb_cont);

    hir_builder_append(ctx, bb_libm);
    struct HirValue libm = complex_runtime_call(ctx, lhs.type, a, b, c, d, false);
    hir_emit_br(ctx, bb_cont);

    hir_builder_append(ctx, bb_cont);
    struct HirValue phi = hir_emit_phi(ctx, lhs.type);
    hir_phi_add_incoming(ctx, phi, bb_current, result);
    hir_phi_add_incoming(ctx, phi, bb_imag, result);
    hir_phi_add_incoming(ctx, phi, bb_libm, libm);

    return phi;
}

static struct HirValue emit_complex_imul(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct HirValue a = hir_emit_complex_real(ctx, lhs);
    struct HirValue c = hir_emit_complex_real(ctx, rhs);
    struct HirValue b = hir_emit_complex_imag(ctx, lhs);
    struct HirValue d = hir_emit_complex_imag(ctx, rhs);

    struct MirValue *ac = mir_emit_imul(&ctx->builder, a.real, c.real);
    struct MirValue *bd = mir_emit_imul(&ctx->builder, b.real, d.real);
    struct HirValue real = hir_value(mir_emit_isub(&ctx->builder, ac, bd), a.type);

    struct MirValue *bc = mir_emit_imul(&ctx->builder, b.real, c.real);
    struct MirValue *ad = mir_emit_imul(&ctx->builder, a.real, d.real);
    struct HirValue imag = hir_value(mir_emit_iadd(&ctx->builder, bc, ad), b.type);

    return hir_emit_complex_create(ctx, real, imag);
}

struct HirValue hir_emit_mul(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    if (hir_type_is_complex(lhs.type)) {
        auto complex = container_of(lhs.type, struct HirComplexType, type);
        if (hir_type_is_floating(complex->elem))
            return emit_complex_fmul(ctx, lhs, rhs);
        else
            return emit_complex_imul(ctx, lhs, rhs);
    }

    struct HirType *elem = hir_scalar_type(lhs.type);

    struct MirValue *inst;
    if (hir_type_is_floating(elem))
        inst = mir_emit_fmul(&ctx->builder, lhs.real, rhs.real);
    else if (hir_type_is_signed(elem))
        inst = mir_emit_imul_nsw(&ctx->builder, lhs.real, rhs.real);
    else
        inst = mir_emit_imul(&ctx->builder, lhs.real, rhs.real);

    return hir_value(inst, lhs.type);
}

static struct HirValue emit_complex_fdiv(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct HirValue a = hir_emit_complex_real(ctx, lhs);
    struct HirValue b = hir_emit_complex_imag(ctx, lhs);
    struct HirValue c = hir_emit_complex_real(ctx, rhs);
    struct HirValue d = hir_emit_complex_imag(ctx, rhs);
    return complex_runtime_call(ctx, lhs.type, a, b, c, d, true);
}

static struct HirValue emit_complex_idiv(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct HirValue a = hir_emit_complex_real(ctx, lhs);
    struct HirValue b = hir_emit_complex_imag(ctx, lhs);
    struct HirValue c = hir_emit_complex_real(ctx, rhs);
    struct HirValue d = hir_emit_complex_imag(ctx, rhs);

    struct MirValue *ac = mir_emit_imul(&ctx->builder, a.real, c.real);
    struct MirValue *bd = mir_emit_imul(&ctx->builder, b.real, d.real);
    struct HirValue real = hir_value(mir_emit_iadd(&ctx->builder, ac, bd), a.type);

    struct MirValue *cc = mir_emit_imul(&ctx->builder, c.real, c.real);
    struct MirValue *dd = mir_emit_imul(&ctx->builder, d.real, d.real);
    struct HirValue denominator = hir_value(mir_emit_iadd(&ctx->builder, cc, dd), c.type);

    struct MirValue *bc = mir_emit_imul(&ctx->builder, b.real, c.real);
    struct MirValue *ad = mir_emit_imul(&ctx->builder, a.real, d.real);
    struct HirValue imag = hir_value(mir_emit_isub(&ctx->builder, bc, ad), b.type);

    real = hir_emit_div(ctx, real, denominator);
    imag = hir_emit_div(ctx, imag, denominator);
    return hir_emit_complex_create(ctx, real, imag);
}

struct HirValue hir_emit_div(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    if (hir_type_is_complex(lhs.type)) {
        auto complex = container_of(lhs.type, struct HirComplexType, type);
        if (hir_type_is_floating(complex->elem))
            return emit_complex_fdiv(ctx, lhs, rhs);
        else
            return emit_complex_idiv(ctx, lhs, rhs);
    }

    struct HirType *elem = hir_scalar_type(lhs.type);

    struct MirValue *inst;
    if (hir_type_is_floating(elem))
        inst = mir_emit_fdiv(&ctx->builder, lhs.real, rhs.real);
    else if (hir_type_is_signed(elem))
        inst = mir_emit_sdiv(&ctx->builder, lhs.real, rhs.real);
    else
        inst = mir_emit_udiv(&ctx->builder, lhs.real, rhs.real);

    return hir_value(inst, lhs.type);
}

struct HirValue hir_emit_rem(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct HirType *elem = hir_scalar_type(lhs.type);

    struct MirValue *inst;
    if (hir_type_is_signed(elem))
        inst = mir_emit_srem(&ctx->builder, lhs.real, rhs.real);
    else
        inst = mir_emit_urem(&ctx->builder, lhs.real, rhs.real);

    return hir_value(inst, lhs.type);
}

struct HirValue hir_emit_add_sat(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct HirType *type = hir_scalar_type(lhs.type);

    struct MirValue *inst;
    if (hir_type_is_signed(type)) {
        inst = mir_emit_sadd_sat(&ctx->builder, lhs.real, rhs.real);
    } else {
        inst = mir_emit_uadd_sat(&ctx->builder, lhs.real, rhs.real);
    }

    return hir_value(inst, lhs.type);
}

struct HirValue hir_emit_sub_sat(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct HirType *type = hir_scalar_type(lhs.type);

    struct MirValue *inst;
    if (hir_type_is_signed(type)) {
        inst = mir_emit_ssub_sat(&ctx->builder, lhs.real, rhs.real);
    } else {
        inst = mir_emit_usub_sat(&ctx->builder, lhs.real, rhs.real);
    }

    return hir_value(inst, lhs.type);
}

static struct HirValue hir_overflow_result(struct HirBuilder *ctx, struct MirValue *value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    u64 offset = type_sizeof(type) * 8;
    u64 size = ALIGN(offset + 8, type->alignment * 8);
    auto record = container_of(hir_type_struct(module, size, type->alignment), struct HirRecordType, type);

    struct HirFieldInfo *result = hir_type_field(module, type, 0, 0, false, false);
    list_add_tail(&result->node, &record->fields);

    struct HirFieldInfo *overflow = hir_type_field(module, hir_type_bool(), 0, offset, false, false);
    list_add_tail(&overflow->node, &record->fields);

    return hir_value(value, &record->type);
}

struct HirValue hir_emit_add_overflow(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (hir_type_is_signed(lhs.type)) {
        inst = mir_emit_sadd_overflow(&ctx->builder, lhs.real, rhs.real);
    } else {
        inst = mir_emit_uadd_overflow(&ctx->builder, lhs.real, rhs.real);
    }

    return hir_overflow_result(ctx, inst, lhs.type);
}

struct HirValue hir_emit_sub_overflow(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (hir_type_is_signed(lhs.type)) {
        inst = mir_emit_ssub_overflow(&ctx->builder, lhs.real, rhs.real);
    } else {
        inst = mir_emit_usub_overflow(&ctx->builder, lhs.real, rhs.real);
    }

    return hir_overflow_result(ctx, inst, lhs.type);
}

struct HirValue hir_emit_mul_overflow(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (hir_type_is_signed(lhs.type)) {
        inst = mir_emit_smul_overflow(&ctx->builder, lhs.real, rhs.real);
    } else {
        inst = mir_emit_umul_overflow(&ctx->builder, lhs.real, rhs.real);
    }

    return hir_overflow_result(ctx, inst, lhs.type);
}

struct HirValue hir_emit_min(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct HirType *type = hir_scalar_type(lhs.type);
    if (hir_type_is_floating(type))
        return hir_emit_fminnum(ctx, lhs, rhs);

    struct MirValue *inst;
    if (hir_type_is_signed(type)) {
        inst = mir_emit_smin(&ctx->builder, lhs.real, rhs.real);
    } else {
        inst = mir_emit_umin(&ctx->builder, lhs.real, rhs.real);
    }

    return hir_value(inst, lhs.type);
}

struct HirValue hir_emit_max(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct HirType *type = hir_scalar_type(lhs.type);
    if (hir_type_is_floating(type))
        return hir_emit_fmaxnum(ctx, lhs, rhs);

    struct MirValue *inst;
    if (hir_type_is_signed(type)) {
        inst = mir_emit_smax(&ctx->builder, lhs.real, rhs.real);
    } else {
        inst = mir_emit_umax(&ctx->builder, lhs.real, rhs.real);
    }

    return hir_value(inst, lhs.type);
}

struct HirValue hir_emit_fminnum(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_fminnum(&ctx->builder, lhs.real, rhs.real), lhs.type);
}

struct HirValue hir_emit_fmaxnum(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_fmaxnum(&ctx->builder, lhs.real, rhs.real), lhs.type);
}

struct HirValue hir_emit_fminimum(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_fminimum(&ctx->builder, lhs.real, rhs.real), lhs.type);
}

struct HirValue hir_emit_fmaximum(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_fmaximum(&ctx->builder, lhs.real, rhs.real), lhs.type);
}

struct HirValue hir_emit_fminimumnum(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_fminimumnum(&ctx->builder, lhs.real, rhs.real), lhs.type);
}

struct HirValue hir_emit_fmaximumnum(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_fmaximumnum(&ctx->builder, lhs.real, rhs.real), lhs.type);
}

struct HirValue hir_emit_fcopysign(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_fcopysign(&ctx->builder, lhs.real, rhs.real), lhs.type);
}

struct HirValue hir_emit_atan2(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_atan2(&ctx->builder, lhs.real, rhs.real), lhs.type);
}

struct HirValue hir_emit_fmod(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_frem(&ctx->builder, lhs.real, rhs.real), lhs.type);
}

struct HirValue hir_emit_pow(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_pow(&ctx->builder, lhs.real, rhs.real), lhs.type);
}

struct HirValue hir_emit_powi(struct HirBuilder *ctx, struct HirValue value, struct HirValue exp)
{
    return hir_value(mir_emit_powi(&ctx->builder, value.real, exp.real), value.type);
}

struct HirValue hir_emit_ldexp(struct HirBuilder *ctx, struct HirValue value, struct HirValue exp)
{
    return hir_value(mir_emit_ldexp(&ctx->builder, value.real, exp.real), value.type);
}

struct HirValue hir_emit_and(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_band(&ctx->builder, lhs.real, rhs.real), lhs.type);
}

struct HirValue hir_emit_or(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_bor(&ctx->builder, lhs.real, rhs.real), lhs.type);
}

struct HirValue hir_emit_xor(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_bxor(&ctx->builder, lhs.real, rhs.real), lhs.type);
}

static struct HirValue hir_shift_cast(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *lhs_elem = hir_scalar_type(lhs.type);
    struct HirType *rhs_elem = hir_scalar_type(rhs.type);
    assert(hir_type_is_bool_or_integer(lhs_elem) && hir_type_is_bool_or_integer(rhs_elem));

    struct MirType *type = hir_type_convert(module, lhs.type);
    if (lhs.type->size < rhs.type->size)
        return hir_value(mir_emit_ireduce(&ctx->builder, rhs.real, type), lhs.type);

    if (lhs.type->size > rhs.type->size)
        return hir_value(mir_emit_uextend(&ctx->builder, rhs.real, type), lhs.type);

    return rhs;
}

struct HirValue hir_emit_shl(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    rhs = hir_shift_cast(ctx, lhs, rhs);
    return hir_value(mir_emit_ishl(&ctx->builder, lhs.real, rhs.real), lhs.type);
}

struct HirValue hir_emit_shr(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    rhs = hir_shift_cast(ctx, lhs, rhs);

    struct HirType *elem = hir_scalar_type(lhs.type);

    if (hir_type_is_signed(elem))
        return hir_value(mir_emit_sshr(&ctx->builder, lhs.real, rhs.real), lhs.type);

    return hir_value(mir_emit_ushr(&ctx->builder, lhs.real, rhs.real), lhs.type);
}

static struct HirValue hir_emit_rotate_amount(struct HirBuilder *ctx, struct HirValue value, struct HirValue amount)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    amount = hir_emit_integral(ctx, amount, value.type);
    struct HirValue width = hir_emit_integer(module, value.type, u64_to_mpi(value.type->size));
    return hir_emit_rem(ctx, amount, width);
}

struct HirValue hir_emit_rotate_left(struct HirBuilder *ctx, struct HirValue value, struct HirValue amount)
{
    amount = hir_emit_rotate_amount(ctx, value, amount);
    return hir_value(mir_emit_rotl(&ctx->builder, value.real, amount.real), value.type);
}

struct HirValue hir_emit_rotate_right(struct HirBuilder *ctx, struct HirValue value, struct HirValue amount)
{
    amount = hir_emit_rotate_amount(ctx, value, amount);
    return hir_value(mir_emit_rotr(&ctx->builder, value.real, amount.real), value.type);
}

struct HirValue hir_emit_clmul(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_clmul(&ctx->builder, lhs.real, rhs.real), lhs.type);
}

struct HirValue hir_emit_pext(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_pext(&ctx->builder, lhs.real, rhs.real), lhs.type);
}

struct HirValue hir_emit_pdep(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_pdep(&ctx->builder, lhs.real, rhs.real), lhs.type);
}

struct HirValue hir_emit_eq(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    if (hir_type_is_complex(lhs.type)) {
        struct HirValue real = hir_emit_eq(ctx, hir_emit_complex_real(ctx, lhs), hir_emit_complex_real(ctx, rhs));
        struct HirValue imag = hir_emit_eq(ctx, hir_emit_complex_imag(ctx, lhs), hir_emit_complex_imag(ctx, rhs));
        return hir_emit_and(ctx, real, imag);
    }

    struct MirValue *inst;
    if (hir_type_is_floating(lhs.type))
        inst = mir_emit_fcmp_oeq(&ctx->builder, lhs.real, rhs.real);
    else
        inst = mir_emit_icmp_eq(&ctx->builder, lhs.real, rhs.real);

    return hir_value(inst, hir_type_bool());
}

struct HirValue hir_emit_ne(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    if (hir_type_is_complex(lhs.type)) {
        struct HirValue real = hir_emit_ne(ctx, hir_emit_complex_real(ctx, lhs), hir_emit_complex_real(ctx, rhs));
        struct HirValue imag = hir_emit_ne(ctx, hir_emit_complex_imag(ctx, lhs), hir_emit_complex_imag(ctx, rhs));
        return hir_emit_or(ctx, real, imag);
    }

    struct MirValue *inst;
    if (hir_type_is_floating(lhs.type))
        inst = mir_emit_fcmp_une(&ctx->builder, lhs.real, rhs.real);
    else
        inst = mir_emit_icmp_ne(&ctx->builder, lhs.real, rhs.real);

    return hir_value(inst, hir_type_bool());
}

struct HirValue hir_emit_lt(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (hir_type_is_floating(lhs.type)) {
        inst = mir_emit_fcmp_olt(&ctx->builder, lhs.real, rhs.real);
    } else if (hir_type_is_signed(lhs.type)) {
        inst = mir_emit_icmp_slt(&ctx->builder, lhs.real, rhs.real);
    } else {
        inst = mir_emit_icmp_ult(&ctx->builder, lhs.real, rhs.real);
    }

    return hir_value(inst, hir_type_bool());
}

struct HirValue hir_emit_le(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (hir_type_is_floating(lhs.type)) {
        inst = mir_emit_fcmp_ole(&ctx->builder, lhs.real, rhs.real);
    } else if (hir_type_is_signed(lhs.type)) {
        inst = mir_emit_icmp_sle(&ctx->builder, lhs.real, rhs.real);
    } else {
        inst = mir_emit_icmp_ule(&ctx->builder, lhs.real, rhs.real);
    }

    return hir_value(inst, hir_type_bool());
}

struct HirValue hir_emit_gt(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (hir_type_is_floating(lhs.type)) {
        inst = mir_emit_fcmp_ogt(&ctx->builder, lhs.real, rhs.real);
    } else if (hir_type_is_signed(lhs.type)) {
        inst = mir_emit_icmp_sgt(&ctx->builder, lhs.real, rhs.real);
    } else {
        inst = mir_emit_icmp_ugt(&ctx->builder, lhs.real, rhs.real);
    }

    return hir_value(inst, hir_type_bool());
}

struct HirValue hir_emit_ge(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (hir_type_is_floating(lhs.type)) {
        inst = mir_emit_fcmp_oge(&ctx->builder, lhs.real, rhs.real);
    } else if (hir_type_is_signed(lhs.type)) {
        inst = mir_emit_icmp_sge(&ctx->builder, lhs.real, rhs.real);
    } else {
        inst = mir_emit_icmp_uge(&ctx->builder, lhs.real, rhs.real);
    }

    return hir_value(inst, hir_type_bool());
}

struct HirValue hir_emit_ueq(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    assert(hir_type_is_floating(lhs.type) && hir_type_is_floating(rhs.type));
    return hir_value(mir_emit_fcmp_ueq(&ctx->builder, lhs.real, rhs.real), hir_type_bool());
}

struct HirValue hir_emit_one(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    assert(hir_type_is_floating(lhs.type) && hir_type_is_floating(rhs.type));
    return hir_value(mir_emit_fcmp_one(&ctx->builder, lhs.real, rhs.real), hir_type_bool());
}

struct HirValue hir_emit_ult(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    assert(hir_type_is_floating(lhs.type) && hir_type_is_floating(rhs.type));
    return hir_value(mir_emit_fcmp_ult(&ctx->builder, lhs.real, rhs.real), hir_type_bool());
}

struct HirValue hir_emit_ule(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    assert(hir_type_is_floating(lhs.type) && hir_type_is_floating(rhs.type));
    return hir_value(mir_emit_fcmp_ule(&ctx->builder, lhs.real, rhs.real), hir_type_bool());
}

struct HirValue hir_emit_ugt(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    assert(hir_type_is_floating(lhs.type) && hir_type_is_floating(rhs.type));
    return hir_value(mir_emit_fcmp_ugt(&ctx->builder, lhs.real, rhs.real), hir_type_bool());
}

struct HirValue hir_emit_uge(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    assert(hir_type_is_floating(lhs.type) && hir_type_is_floating(rhs.type));
    return hir_value(mir_emit_fcmp_uge(&ctx->builder, lhs.real, rhs.real), hir_type_bool());
}

struct HirValue hir_emit_ord(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    assert(hir_type_is_floating(lhs.type) && hir_type_is_floating(rhs.type));
    return hir_value(mir_emit_fcmp_ord(&ctx->builder, lhs.real, rhs.real), hir_type_bool());
}

struct HirValue hir_emit_uno(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    assert(hir_type_is_floating(lhs.type) && hir_type_is_floating(rhs.type));
    return hir_value(mir_emit_fcmp_uno(&ctx->builder, lhs.real, rhs.real), hir_type_bool());
}

struct HirValue hir_emit_fma(struct HirBuilder *ctx, struct HirValue a, struct HirValue b, struct HirValue c)
{
    return hir_value(mir_emit_fma(&ctx->builder, a.real, b.real, c.real), a.type);
}

struct HirValue hir_emit_fshl(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs, struct HirValue amount)
{
    return hir_value(mir_emit_fshl(&ctx->builder, lhs.real, rhs.real, amount.real), lhs.type);
}

struct HirValue hir_emit_fshr(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs, struct HirValue amount)
{
    return hir_value(mir_emit_fshr(&ctx->builder, lhs.real, rhs.real, amount.real), lhs.type);
}

struct HirValue hir_emit_bitcast(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *from = value.type;
    assert(!hir_type_is_bool(from) && !hir_type_is_bool(type));

    return hir_value(mir_emit_bitcast(&ctx->builder, value.real, hir_type_convert(module, type)), type);
}

struct HirValue hir_emit_int_to_ptr(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    struct HirType *from = value.type;
    assert(hir_type_is_integer(from) && hir_type_is_pointer(type));

    struct HirType *intptr = hir_type_is_signed(from) ? hir_type_i64() : hir_type_u64();
    value = hir_emit_integral(ctx, value, intptr);

    return hir_value(mir_emit_inttoptr(&ctx->builder, value.real), type);
}

struct HirValue hir_emit_ptr_to_int(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *from = value.type;
    assert(hir_type_is_pointer(from) && hir_type_is_integer(type));

    return hir_value(mir_emit_ptrtoint(&ctx->builder, value.real, hir_type_convert(module, type)), type);
}

struct HirValue hir_emit_ptr_to_bool(struct HirBuilder *ctx, struct HirValue value)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *from = value.type;
    assert(hir_type_is_pointer(from));

    struct HirValue zero = hir_emit_zero(module, from);
    return hir_emit_ne(ctx, value, zero);
}

struct HirValue hir_emit_integral(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *from = value.type;
    struct HirType *src = hir_scalar_type(from);
    struct HirType *dst = hir_scalar_type(type);
    assert(hir_type_is_integer(dst) && hir_type_is_integer(src));

    if (from == type)
        return value;

    if (src->size == dst->size)
        return hir_value(value.real, type);

    struct MirType *mir_type = hir_type_convert(module, type);
    if (dst->size < src->size)
        return hir_value(mir_emit_ireduce(&ctx->builder, value.real, mir_type), type);

    if (dst->size > src->size) {
        struct MirValue *inst;
        if (hir_type_is_signed(src))
            inst = mir_emit_sextend(&ctx->builder, value.real, mir_type);
        else
            inst = mir_emit_uextend(&ctx->builder, value.real, mir_type);

        return hir_value(inst, type);
    }

    return value;
}

struct HirValue hir_emit_int_to_bool(struct HirBuilder *ctx, struct HirValue value)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *from = value.type;
    assert(hir_type_is_integer(from));

    struct MirInst *inst = mir_emit_inst(value.real);
    if (inst && inst->kind == MIR_INST_UEXTEND) {
        struct MirValue *operand = mir_get_operand(inst, 0);
        if (operand->type == mir_type_i1()) {
            if (value.real->num_uses == 0) {
                mir_builder_unlink(&ctx->builder, ctx->builder.current, inst);
            }

            return hir_value(operand, hir_type_bool());
        }
    }

    struct HirValue zero = hir_emit_zero(module, from);
    return hir_emit_ne(ctx, value, zero);
}

struct HirValue hir_emit_int_to_float(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *src = hir_scalar_type(value.type);
    struct HirType *dst = hir_scalar_type(type);
    assert(hir_type_is_floating(dst) && hir_type_is_integer(src));

    struct MirType *mir_type = hir_type_convert(module, type);
    if (hir_type_is_signed(src))
        return hir_value(mir_emit_fcvt_from_sint(&ctx->builder, value.real, mir_type), type);

    return hir_value(mir_emit_fcvt_from_uint(&ctx->builder, value.real, mir_type), type);
}

struct HirValue hir_emit_float_to_int(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *src = hir_scalar_type(value.type);
    struct HirType *dst = hir_scalar_type(type);
    assert(hir_type_is_floating(src) && hir_type_is_integer(dst));

    struct MirType *mir_type = hir_type_convert(module, type);
    if (hir_type_is_signed(dst))
        return hir_value(mir_emit_fcvt_to_sint(&ctx->builder, value.real, mir_type), type);

    return hir_value(mir_emit_fcvt_to_uint(&ctx->builder, value.real, mir_type), type);
}

struct HirValue hir_emit_lround(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct MirType *mir_type = hir_type_convert(module, type);
    return hir_value(mir_emit_lround(&ctx->builder, value.real, mir_type), type);
}

struct HirValue hir_emit_llround(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct MirType *mir_type = hir_type_convert(module, type);
    return hir_value(mir_emit_llround(&ctx->builder, value.real, mir_type), type);
}

struct HirValue hir_emit_lrint(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct MirType *mir_type = hir_type_convert(module, type);
    return hir_value(mir_emit_lrint(&ctx->builder, value.real, mir_type), type);
}

struct HirValue hir_emit_llrint(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct MirType *mir_type = hir_type_convert(module, type);
    return hir_value(mir_emit_llrint(&ctx->builder, value.real, mir_type), type);
}

struct HirValue hir_emit_float_to_bool(struct HirBuilder *ctx, struct HirValue value)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *from = value.type;
    assert(hir_type_is_floating(from));

    struct HirValue zero = hir_emit_zero(module, from);
    return hir_emit_ne(ctx, value, zero);
}

struct HirValue hir_emit_bool_to_int(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *src = hir_scalar_type(value.type);
    struct HirType *dst = hir_scalar_type(type);
    assert(hir_type_is_bool(src) && hir_type_is_integer(dst));

    struct MirType *mir_type = hir_type_convert(module, type);
    return hir_value(mir_emit_uextend(&ctx->builder, value.real, mir_type), type);
}

struct HirValue hir_emit_floating(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *src = hir_scalar_type(value.type);
    struct HirType *dst = hir_scalar_type(type);
    assert(hir_type_is_floating(src) && hir_type_is_floating(dst));

    struct MirType *mir_type = hir_type_convert(module, type);
    if (src->size < dst->size)
        return hir_value(mir_emit_fpromote(&ctx->builder, value.real, mir_type), type);

    if (src->size > dst->size)
        return hir_value(mir_emit_fdemote(&ctx->builder, value.real, mir_type), type);

    return value;
}

struct HirValue hir_emit_float_to_complex(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    assert(hir_type_is_floating(value.type));

    auto complex = container_of(type, struct HirComplexType, type);
    assert(hir_type_is_complex(&complex->type) && hir_type_is_floating(complex->elem));

    struct HirValue imag = hir_emit_zero(module, complex->elem);
    return hir_emit_complex_create(ctx, value, imag);
}

struct HirValue hir_emit_float_complex_to_real(struct HirBuilder *ctx, struct HirValue value)
{
    auto complex = container_of(value.type, struct HirComplexType, type);
    assert(hir_type_is_complex(&complex->type) && hir_type_is_floating(complex->elem));

    return hir_emit_complex_real(ctx, value);
}

struct HirValue hir_emit_float_complex_to_bool(struct HirBuilder *ctx, struct HirValue value)
{
    auto complex = container_of(value.type, struct HirComplexType, type);
    assert(hir_type_is_complex(&complex->type) && hir_type_is_floating(complex->elem));

    struct HirValue real = hir_emit_float_to_bool(ctx, hir_emit_complex_real(ctx, value));
    struct HirValue imag = hir_emit_float_to_bool(ctx, hir_emit_complex_imag(ctx, value));
    return hir_emit_or(ctx, real, imag);
}

struct HirValue hir_emit_float_complex(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto old = container_of(value.type, struct HirComplexType, type);
    assert(hir_type_is_complex(&old->type) && hir_type_is_floating(old->elem));

    auto new = container_of(type, struct HirComplexType, type);
    assert(hir_type_is_complex(&new->type) && hir_type_is_floating(new->elem));

    struct HirValue real = hir_emit_floating(ctx, hir_emit_complex_real(ctx, value), new->elem);
    struct HirValue imag = hir_emit_floating(ctx, hir_emit_complex_imag(ctx, value), new->elem);
    return hir_emit_complex_create(ctx, real, imag);
}

struct HirValue hir_emit_float_complex_to_int_complex(struct HirBuilder *ctx, struct HirValue value,
                                                      struct HirType *type)
{
    auto old = container_of(value.type, struct HirComplexType, type);
    assert(hir_type_is_complex(&old->type) && hir_type_is_floating(old->elem));

    auto new = container_of(type, struct HirComplexType, type);
    assert(hir_type_is_complex(&new->type) && hir_type_is_integer(new->elem));

    struct HirValue real = hir_emit_float_to_int(ctx, hir_emit_complex_real(ctx, value), new->elem);
    struct HirValue imag = hir_emit_float_to_int(ctx, hir_emit_complex_imag(ctx, value), new->elem);
    return hir_emit_complex_create(ctx, real, imag);
}

struct HirValue hir_emit_int_to_complex(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    assert(hir_type_is_integer(value.type));

    auto complex = container_of(type, struct HirComplexType, type);
    assert(hir_type_is_complex(&complex->type) && hir_type_is_integer(complex->elem));

    struct HirValue imag = hir_emit_zero(module, complex->elem);
    return hir_emit_complex_create(ctx, value, imag);
}

struct HirValue hir_emit_int_complex_to_real(struct HirBuilder *ctx, struct HirValue value)
{
    auto complex = container_of(value.type, struct HirComplexType, type);
    assert(hir_type_is_complex(&complex->type) && hir_type_is_integer(complex->elem));

    return hir_emit_complex_real(ctx, value);
}

struct HirValue hir_emit_int_complex_to_bool(struct HirBuilder *ctx, struct HirValue value)
{
    auto complex = container_of(value.type, struct HirComplexType, type);
    assert(hir_type_is_complex(&complex->type) && hir_type_is_integer(complex->elem));

    struct HirValue real = hir_emit_int_to_bool(ctx, hir_emit_complex_real(ctx, value));
    struct HirValue imag = hir_emit_int_to_bool(ctx, hir_emit_complex_imag(ctx, value));
    return hir_emit_or(ctx, real, imag);
}

struct HirValue hir_emit_int_complex(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto old = container_of(value.type, struct HirComplexType, type);
    assert(hir_type_is_complex(&old->type) && hir_type_is_integer(old->elem));

    auto new = container_of(type, struct HirComplexType, type);
    assert(hir_type_is_complex(&new->type) && hir_type_is_integer(new->elem));

    struct HirValue real = hir_emit_integral(ctx, hir_emit_complex_real(ctx, value), new->elem);
    struct HirValue imag = hir_emit_integral(ctx, hir_emit_complex_imag(ctx, value), new->elem);
    return hir_emit_complex_create(ctx, real, imag);
}

struct HirValue hir_emit_int_complex_to_float_complex(struct HirBuilder *ctx, struct HirValue value,
                                                      struct HirType *type)
{
    auto old = container_of(value.type, struct HirComplexType, type);
    assert(hir_type_is_complex(&old->type) && hir_type_is_integer(old->elem));

    auto new = container_of(type, struct HirComplexType, type);
    assert(hir_type_is_complex(&new->type) && hir_type_is_floating(new->elem));

    struct HirValue real = hir_emit_int_to_float(ctx, hir_emit_complex_real(ctx, value), new->elem);
    struct HirValue imag = hir_emit_int_to_float(ctx, hir_emit_complex_imag(ctx, value), new->elem);
    return hir_emit_complex_create(ctx, real, imag);
}

struct HirValue hir_emit_bool_to_float(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *src = hir_scalar_type(value.type);
    struct HirType *dst = hir_scalar_type(type);
    assert(hir_type_is_bool(src) && hir_type_is_floating(dst));

    struct MirType *mir_type = hir_type_convert(module, type);
    return hir_value(mir_emit_fcvt_from_uint(&ctx->builder, value.real, mir_type), type);
}

struct HirValue hir_emit_select(struct HirBuilder *ctx, struct HirValue cond, struct HirValue then_value,
                                struct HirValue else_value)
{
    if (hir_type_is_complex(then_value.type)) {
        struct HirValue then_real = hir_emit_complex_real(ctx, then_value);
        struct HirValue then_imag = hir_emit_complex_imag(ctx, then_value);
        struct HirValue else_real = hir_emit_complex_real(ctx, else_value);
        struct HirValue else_imag = hir_emit_complex_imag(ctx, else_value);

        struct HirValue real = hir_emit_select(ctx, cond, then_real, else_real);
        struct HirValue imag = hir_emit_select(ctx, cond, then_imag, else_imag);
        return hir_emit_complex_create(ctx, real, imag);
    }

    return hir_value(mir_emit_select(&ctx->builder, cond.real, then_value.real, else_value.real), then_value.type);
}

static struct FunctionInfo *function_call_info(struct HirModule *ctx, struct HirFunctionType *type,
                                               struct HirValue args[], size_t num_args)
{
    struct HirType **types = arena_bump(&ctx->arena, num_args * sizeof(struct HirType *));
    for (size_t i = 0; i < num_args; i++) {
        types[i] = i < type->count ? type->params[i] : args[i].type;
    }

    return abi_function_info(ctx, type->result, types, num_args, type->count);
}

static size_t call_argument(struct HirBuilder *ctx, struct MirValue *result[], struct HirValue value, bool hasLV,
                            struct ArgEntry *entry)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue addr = hir_value(value.real, hir_type_pointer(module, value.type));

    if (hir_type_is_aggregate(value.type)) {
        struct MirInst *load = mir_emit_inst(value.real);
        assert(load->kind == MIR_INST_LOAD && value.real->num_uses == 0);
        addr.real = mir_get_operand(load, 0);
        mir_builder_unlink(&ctx->builder, ctx->builder.current, load);
    }

    struct ArgInfo *abi = &entry->info;
    switch (abi->kind) {
    case Direct: {
        if (hir_type_is_complex(value.type)) {
            addr = hir_emit_alloca(ctx, value.type);
            emit_complex_store(ctx, addr, value);
        }

        if (hir_type_is_scalar(value.type) && abi->coercion != nullptr && abi->coercion != entry->type) {
            auto vector = container_of(value.type, struct HirVectorType, type);
            if (hir_type_is_vector(value.type) && hir_type_is_bool(vector->elem)) {
                u64 size = max(vector->count, u32(8));
                struct HirType *memory = hir_type_integer(module, size, vector->alignment, false, false);

                addr = hir_emit_alloca(ctx, memory);
                hir_emit_store(ctx, addr, value);

                if (hir_type_is_integer(abi->coercion))
                    result[0] = cast_coerce_int_or_ptr(ctx, hir_emit_load(ctx, addr), abi->coercion).real;
                else
                    result[0] = emit_load(ctx, addr, abi->coercion).real;

                return 1;
            }

            addr = hir_emit_alloca(ctx, value.type);
            emit_scalar_store(ctx, addr, value);
        }

        struct HirRecordType *expansion = argument_expansion(entry);
        if (expansion != nullptr) {
            if (type_sizeof(&expansion->type) > type_sizeof(value.type)) {
                struct HirValue tmp = hir_emit_alloca(ctx, &expansion->type);
                struct HirValue len = hir_emit_integer(module, hir_type_i64(), u64_to_mpi(type_sizeof(value.type)));
                hir_emit_memcpy(ctx, tmp, addr, len);
                addr = tmp;
            }

            size_t index = 0;
            addr = hir_emit_bitcast(ctx, addr, hir_type_pointer(module, &expansion->type));

            struct HirFieldInfo *it;
            list_for_each_entry (it, &expansion->fields, node) {
                struct HirValue field = hir_emit_get_member(ctx, addr, index);
                result[index++] = hir_emit_load(ctx, emit_addr_offset(ctx, field, abi->offset)).real;
            }

            return index;
        }

        if (abi->coercion == nullptr || abi->coercion == entry->type) {
            result[0] = hir_type_is_aggregate(value.type) ? hir_emit_load(ctx, addr).real : value.real;
        } else {
            result[0] = emit_coerced_load(ctx, addr, entry).real;
        }
        return 1;
    }

    case Extend:
        result[0] = value.real;
        return 1;

    case Indirect: {
        if (hir_type_is_aggregate(value.type) && (!hasLV || abi->IndirectByVal)) {
            result[0] = addr.real;
            return 1;
        }

        struct HirValue dst = hir_emit_alloca(ctx, value.type);
        if (hir_type_is_aggregate(value.type)) {
            struct HirValue len = hir_emit_integer(module, hir_type_i64(), u64_to_mpi(type_sizeof(value.type)));
            hir_emit_memcpy(ctx, dst, addr, len);
        } else if (hir_type_is_complex(value.type)) {
            emit_complex_store(ctx, dst, value);
        } else {
            emit_scalar_store(ctx, dst, value);
        }

        result[0] = dst.real;
        return 1;
    }

    case Ignore:
        return 0;
    }
}

static struct MirValue **call_arguments(struct HirBuilder *ctx, struct FunctionInfo *info, size_t num_params,
                                        struct HirValue args[], bool hasLV[], struct MirValue *sret)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct MirValue **new = arena_bump(&module->arena, num_params * sizeof(struct MirValue *));

    size_t index = 0;
    if (info->result.info.kind == Indirect) {
        new[index++] = sret;
    }

    for (size_t i = 0; i < info->num_args; i++) {
        index += call_argument(ctx, &new[index], args[i], hasLV[i], &info->args[i]);
    }

    return new;
}

struct HirValue hir_emit_call(struct HirBuilder *ctx, struct HirValue callee, struct HirValue args[], bool hasLV[],
                              size_t count)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    assert(hir_type_is_pointer(callee.type));
    auto pointer_ty = container_of(callee.type, struct HirPointerType, type);

    assert(hir_type_is_function(pointer_ty->pointee));
    auto function_ty = container_of(pointer_ty->pointee, struct HirFunctionType, type);

    struct FunctionInfo *info = function_call_info(module, function_ty, args, count);
    struct MirFunctionType *mir_type = function_type_convert(module, function_ty, info);
    callee.real = mir_emit_bitcast(&ctx->builder, callee.real, &mir_type->type);

    size_t num_varargs = 0;
    for (size_t i = info->num_required; i < info->num_args; i++)
        num_varargs += argument_num_params(&info->args[i]);

    struct MirValue *sret = nullptr;
    if (info->result.info.kind == Indirect)
        sret = hir_emit_alloca(ctx, function_ty->result).real;

    if (hir_type_is_aggregate(function_ty->result) && info->result.info.kind == Ignore)
        hir_emit_alloca(ctx, function_ty->result);

    size_t num_call_args = mir_type->count + num_varargs;
    struct MirValue **call_args = call_arguments(ctx, info, num_call_args, args, hasLV, sret);

    size_t index = 0;
    struct MirAbiType *varargs = arena_bump(&module->arena, num_varargs * sizeof(struct MirAbiType));

    for (size_t i = info->num_required; i < info->num_args; i++)
        index += argument_types(module, &info->args[i], varargs + index);

    struct MirValue *inst = mir_emit_call(&ctx->builder, callee.real, call_args, num_call_args, varargs);
    if (hir_type_is_complex(function_ty->result)) {
        if (info->result.info.kind == Indirect) {
            struct HirValue addr = hir_value(sret, hir_type_pointer(module, function_ty->result));
            return hir_emit_load(ctx, addr);
        }

        struct MirType *result = mir_type->result.type;
        if (mir_type_is_struct(result)) {
            struct HirValue value = hir_value(inst, function_ty->result);
            struct HirValue real = hir_emit_complex_real(ctx, value);
            struct HirValue imag = hir_emit_complex_imag(ctx, value);
            return hir_emit_complex_create(ctx, real, imag);
        }

        struct HirValue addr = hir_emit_alloca(ctx, function_ty->result);
        call_store_return(ctx, addr, hir_value(inst, function_ty->result), &info->result.info);
        return hir_emit_load(ctx, addr);
    }

    if (hir_type_is_scalar(function_ty->result)) {
        struct ArgInfo *abi = &info->result.info;
        if (abi->kind == Indirect) {
            struct HirValue addr = hir_value(sret, hir_type_pointer(module, function_ty->result));
            return emit_scalar_load(ctx, addr);
        }

        if (abi->kind == Direct && abi->coercion != nullptr && abi->coercion != function_ty->result) {
            struct HirValue addr = hir_emit_alloca(ctx, function_ty->result);
            call_store_return(ctx, addr, hir_value(inst, abi->coercion), abi);
            return emit_scalar_load(ctx, addr);
        }
    }

    return hir_value(inst, function_ty->result);
}

struct MirInst *hir_emit_assume(struct HirBuilder *ctx, struct HirValue cond)
{
    return mir_emit_assume(&ctx->builder, cond.real);
}

struct MirInst *hir_emit_assume_aligned(struct HirBuilder *ctx, struct HirValue addr, struct mpi alignment,
                                        struct HirValue offset)
{
    return mir_emit_assume_aligned(&ctx->builder, addr.real, alignment, offset.real);
}

struct MirInst *hir_emit_assume_separate_storage(struct HirBuilder *ctx, struct HirValue addr1, struct HirValue addr2)
{
    return mir_emit_assume_separate_storage(&ctx->builder, addr1.real, addr2.real);
}

struct HirValue hir_emit_phi(struct HirBuilder *ctx, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    if (hir_type_is_complex(type)) {
        auto complex = container_of(type, struct HirComplexType, type);
        struct HirValue real = hir_emit_phi(ctx, complex->elem);
        struct HirValue imag = hir_emit_phi(ctx, complex->elem);
        return hir_emit_complex_create(ctx, real, imag);
    }

    struct MirValue *inst = mir_emit_phi(&ctx->builder, hir_type_convert(module, type));
    return hir_value(inst, type);
}

void hir_phi_add_incoming(struct HirBuilder *ctx, struct HirValue phi, struct MirBlock *block, struct HirValue value)
{
    if (hir_type_is_complex(phi.type)) {
        hir_phi_add_incoming(ctx, hir_emit_complex_real(ctx, phi), block, hir_emit_complex_real(ctx, value));
        hir_phi_add_incoming(ctx, hir_emit_complex_imag(ctx, phi), block, hir_emit_complex_imag(ctx, value));
        return;
    }

    mir_phi_add_incoming(&ctx->builder, phi.real, block, value.real);
}

struct MirInst *hir_emit_br(struct HirBuilder *ctx, struct MirBlock *block)
{
    return mir_emit_br(&ctx->builder, block);
}

struct MirInst *hir_emit_brif(struct HirBuilder *ctx, struct HirValue cond, struct MirBlock *then_block,
                              struct MirBlock *else_block)
{
    return mir_emit_brif(&ctx->builder, cond.real, then_block, else_block);
}

struct MirInst *hir_emit_switch(struct HirBuilder *ctx, struct HirValue cond, struct MirBlock *else_block)
{
    return mir_emit_switch(&ctx->builder, cond.real, else_block);
}

void hir_switch_add_case(struct HirBuilder *ctx, struct SwitchInst *inst, struct mpi value, struct MirBlock *block)
{
    mir_switch_add_case(&ctx->builder, inst, value, block);
}

struct MirInst *hir_emit_return(struct HirBuilder *ctx, struct HirValue value)
{
    if (!hir_value_empty(value)) {
        struct HirValue result = ctx->function->result;
        assert(hir_type_is_pointer(result.type));

        if (hir_type_is_aggregate(value.type)) {
            struct MirInst *load = mir_emit_inst(value.real);
            assert(load->kind == MIR_INST_LOAD && value.real->num_uses == 0);
            assert(mir_get_operand(load, 0) == result.real);
            mir_builder_unlink(&ctx->builder, ctx->builder.current, load);
            return hir_emit_br(ctx, ctx->function->bb_return);
        }

        if (hir_type_is_complex(value.type)) {
            emit_complex_store(ctx, result, value);
            return hir_emit_br(ctx, ctx->function->bb_return);
        }

        struct ArgEntry retabi = ctx->function->abi->result;
        if (hir_type_is_vector(value.type) && retabi.info.kind != Indirect) {
            auto pointer = container_of(result.type, struct HirPointerType, type);
            mir_emit_store(&ctx->builder, result.real, value.real, pointer->pointee->alignment);
            return hir_emit_br(ctx, ctx->function->bb_return);
        }

        emit_scalar_store(ctx, result, value);
        return hir_emit_br(ctx, ctx->function->bb_return);
    }

    return hir_emit_br(ctx, ctx->function->bb_return);
}
