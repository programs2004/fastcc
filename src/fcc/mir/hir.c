#include "hir.h"
#include "target.h"

#include "aarch64.h"
#include "abi.h"
#include "x86_64.h"

#include "align.h"
#include "ilog2.h"
#include "minmax.h"
#include "overflow.h"
#include "printf.h"

#include <assert.h>
#include <string.h>

void hir_module_init(struct HirModule *ctx, struct target *target)
{
    ctx->symbols = RB_ROOT;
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
    u64 bytes = ALIGN((elem->size + 7) / 8, elem->alignment) * 8;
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

static inline bool type_signed(struct HirType *type)
{
    if (type_bool(type))
        return false;

    if (!type_integer(type))
        return false;

    return container_of(type, struct HirIntegerType, type)->IsSigned;
}

static struct BitFieldInfo *hir_union_bitfield(struct HirModule *ctx, struct HirRecordType *type,
                                               struct HirFieldInfo *field)
{
    u64 size = ALIGN(field->size, 8);
    struct HirType *storage = hir_type_integer(ctx, size, type->alignment, false, type_signed(field->type));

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

static inline u64 type_sizeof(struct HirType *type)
{
    return ALIGN((type->size + 7) / 8, type->alignment);
}

static inline bool bitfield_nonzero(struct HirFieldInfo *field)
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

    struct HirType *storage = hir_type_integer(ctx, layout.size, alignment, false, type_signed(field->type));

    struct BitFieldInfo *new = arena_bump(&ctx->arena, sizeof *new);
    new->size = field->size;
    new->offset = field->offset - layout.offset;
    new->type = field->type;
    new->storage = storage;

    return new;
}

struct BitFieldInfo *hir_type_bitfield(struct HirModule *ctx, struct HirType *type, size_t index)
{
    assert(type_record(type));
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
    struct HirVectorType *new = arena_bump(&ctx->arena, sizeof *new);
    new->kind = HIR_TYPE_VECTOR;
    new->size = elem->size * count;
    new->alignment = (new->size + 7) / 8;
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

static struct MirType *type_convert(struct HirModule *ctx, struct HirType *type);

static struct MirType *type_convert_integer(struct HirModule *ctx, struct HirIntegerType *type)
{
    switch (type->size) {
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
        return &mir_type_integer(&ctx->module, type->size)->type;
    }
}

static struct MirType *hir_complex_convert(struct HirModule *ctx, struct HirComplexType *type)
{
    struct MirType *elem = type_convert(ctx, type->elem);
    struct MirType *fields[] = {elem, elem};
    return &mir_type_struct(&ctx->module, fields, 2, false)->type;
}

static struct MirType *hir_array_convert(struct HirModule *ctx, struct HirArrayType *type)
{
    struct MirType *elem = type_convert(ctx, type->elem);
    return &mir_type_array(&ctx->module, elem, type->count)->type;
}

static struct MirType *hir_vector_convert(struct HirModule *ctx, struct HirVectorType *type)
{
    struct MirType *elem = type_convert(ctx, type->elem);
    return &mir_type_vector(&ctx->module, elem, type->count)->type;
}

static struct MirType *type_convert_union(struct HirModule *ctx, struct HirRecordType *type, struct HirType *field)
{
    u64 field_size = type_sizeof(field);
    u64 record_size = type_sizeof(&type->type);

    size_t num_fields = 1;
    struct MirType *fields[2] = {type_convert(ctx, field)};

    if (field_size < record_size) {
        u64 pad_size = record_size - field_size;
        fields[num_fields++] = &mir_type_array(&ctx->module, mir_type_i8(), pad_size)->type;
    }

    return &mir_type_struct(&ctx->module, fields, num_fields, false)->type;
}

static inline struct MirType *mir_padding_type(struct HirModule *ctx, u64 size)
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
    size_t *mir_indexes = arena_bump(&ctx->arena, count * sizeof(*mir_indexes));

    size_t num_fields = 0;
    struct StructLayout *mir_fields = arena_bump(&ctx->arena, count * sizeof(*mir_fields));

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

        struct MirType *field = type_convert(ctx, it->type);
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

    *indexes = arena_bump(&ctx->arena, num_fields * sizeof(**indexes));

    size_t mir_index = 0;
    struct MirType **fields = arena_bump(&ctx->arena, (num_fields * 2 + 1) * sizeof(*fields));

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

static struct MirType *type_convert(struct HirModule *ctx, struct HirType *type)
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

    case HIR_TYPE_INTEGER: {
        auto derived = container_of(type, struct HirIntegerType, type);
        return type_convert_integer(ctx, derived);
    }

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

static inline struct HirRecordType *argument_expansion(struct ArgEntry *entry)
{
    struct ArgInfo *abi = &entry->info;
    struct HirType *type = entry->type;

    if (abi->coercion == nullptr || abi->coercion == type)
        return nullptr;

    if (!type_record(abi->coercion))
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
    struct MirAbiType *params = arena_bump(&ctx->arena, count * sizeof *params);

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

    if (type_function(type)) {
        auto derived = container_of(type, struct HirFunctionType, type);
        struct FunctionInfo *info =
            abi_function_info(ctx, derived->result, derived->params, derived->count, derived->count);
        return &function_type_convert(ctx, derived, info)->type;
    }

    if (type_pointer(type)) {
        auto derived = container_of(type, struct HirPointerType, type);
        if (type_function(derived->pointee))
            return hir_type_convert(ctx, derived->pointee);
    }

    return type_convert(ctx, type);
}

static inline struct HirValue hir_value(struct MirValue *value, struct HirType *type)
{
    return (struct HirValue){type, value};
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

        struct MirValue **elems = arena_bump(&ctx->arena, derived->count * sizeof(*elems));
        for (size_t i = 0; i < derived->count; i++)
            elems[i] = elem;

        return mir_emit_array(&ctx->module, derived, elems);
    }

    case MIR_TYPE_STRUCT: {
        auto derived = container_of(type, struct MirStructType, type);

        struct MirValue **fields = arena_bump(&ctx->arena, derived->count * sizeof(*fields));
        for (size_t i = 0; i < derived->count; i++)
            fields[i] = hir_zero_value(ctx, derived->fields[i]);

        return mir_emit_struct(&ctx->module, derived, fields);
    }

    case MIR_TYPE_VECTOR:
        unreachable();
    }
}

struct HirValue hir_emit_zero(struct HirModule *ctx, struct HirType *type)
{
    return hir_value(hir_zero_value(ctx, hir_type_convert(ctx, type)), type);
}

struct HirValue hir_emit_bool(struct HirModule *ctx, bool value)
{
    return hir_value(mir_emit_integer(&ctx->module, mir_type_i1(), u64_to_mpi(value)), hir_type_bool());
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

struct HirValue hir_emit_complex(struct HirModule *ctx, struct HirType *type, struct HirValue real, struct HirValue imag)
{
    auto struct_ty = container_of(hir_type_convert(ctx, type), struct MirStructType, type);
    struct MirValue *fields[] = {real.value, imag.value};
    return hir_value(mir_emit_struct(&ctx->module, struct_ty, fields), type);
}

struct HirValue hir_emit_string(struct HirModule *ctx, struct sv value)
{
    struct HirType *type = hir_type_array(ctx, hir_type_i8(), value.size + 1);
    return hir_value(mir_emit_string(&ctx->module, value), type);
}

static struct MirValue **hir_values_convert(struct HirModule *ctx, struct HirValue values[], size_t num_values)
{
    if (num_values == 0)
        return nullptr;

    struct MirValue **result = arena_bump(&ctx->arena, num_values * sizeof(*result));
    for (size_t i = 0; i < num_values; i++) {
        result[i] = values[i].value;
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
    if (!type_bool(type))
        return value;

    return mir_emit_integer(&ctx->module, mir_type_i8(), mir_integer_constant(value));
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
        struct MirType **types = arena_bump(&ctx->arena, num_fields * sizeof(*types));
        struct MirValue **fields = arena_bump(&ctx->arena, num_fields * sizeof(*fields));

        for (size_t i = 0; i < num_nonzero; i++) {
            types[i] = values[i]->type;
            fields[i] = values[i];
        }

        auto trailing = mir_type_array(&ctx->module, type_convert(ctx, array_ty->elem), num_trailing);
        types[num_fields - 1] = &trailing->type;
        fields[num_fields - 1] = hir_zero_value(ctx, &trailing->type);

        auto struct_ty = mir_type_struct(&ctx->module, types, num_fields, true);
        return hir_value(mir_emit_struct(&ctx->module, struct_ty, fields), type);
    }

    struct MirValue **new = values;
    if (count < num_elems) {
        struct MirValue *filler = hir_zero_value(ctx, type_convert(ctx, array_ty->elem));

        new = arena_bump(&ctx->arena, num_elems * sizeof(*new));
        for (size_t i = 0; i < num_elems; i++) {
            new[i] = i < count ? values[i] : filler;
        }
    }

    if (common) {
        struct MirArrayType *array_ty = mir_type_array(&ctx->module, common, num_elems);
        return hir_value(mir_emit_array(&ctx->module, array_ty, new), type);
    }

    struct MirType **types = arena_bump(&ctx->arena, num_elems * sizeof(*types));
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

    struct MirValue *fields[2] = {mir_storage_value(ctx, value.type, value.value)};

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
    struct MirValue **values = arena_bump(&ctx->arena, num_fields * sizeof(*values));

    for (size_t i = 0; i < num_fields; i++)
        values[i] = hir_zero_value(ctx, struct_ty->fields[i]);

    size_t mir_index = 0;
    size_t hir_index = 0;

    struct HirFieldInfo *it;
    list_for_each_entry (it, &record->fields, node) {
        size_t mir_index = indexes[hir_index];
        struct MirValue *field = fields[hir_index++].value;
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
    struct MirType **constant_types = arena_bump(&ctx->arena, capacity * sizeof(*constant_types));
    struct MirValue **constant_values = arena_bump(&ctx->arena, capacity * sizeof(*constant_values));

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

struct HirValue hir_emit_global(struct HirModule *ctx, struct HirGlobal *global, s64 offset)
{
    return hir_value(mir_emit_global(&ctx->module, global->global, offset), hir_type_pointer(ctx, global->type));
}

struct symbol_entry {
    size_t index;
    const char *symbol;
    struct rb_node node;
};

static struct symbol_entry *symbol_get_or_create(struct HirModule *ctx, const char *symbol)
{
    struct rb_node **cur = &ctx->symbols.rb_node;
    struct rb_node *parent = nullptr;

    while (*cur) {
        parent = *cur;
        auto entry = rb_entry(*cur, struct symbol_entry, node);

        int c = strcmp(symbol, entry->symbol);
        if (c < 0)
            cur = &(*cur)->rb_left;
        else if (c > 0)
            cur = &(*cur)->rb_right;
        else
            return entry;
    }

    struct symbol_entry *new = arena_bump(&ctx->arena, sizeof *new);
    new->index = 0;
    new->symbol = arena_strdup(&ctx->arena, symbol);

    rb_link_node(&new->node, parent, cur);
    rb_insert_color(&new->node, &ctx->symbols);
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

    struct MirValue *global_init = init.value;
    struct MirType *global_type = global_init ? global_init->type : type_convert(ctx, type);
    struct MirSymbol *symbol = mir_symbol_new(&ctx->module, global_type, linkage, name, mangling);

    struct HirGlobal *new = arena_bump(&ctx->arena, sizeof *new);
    new->type = type;
    new->global = mir_module_global(&ctx->module, symbol, global_init, type->alignment, constant, unnamed_addr);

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
    new->result = (struct HirValue){type->result, nullptr};
    new->abi = abi_function_info(ctx, type->result, type->params, type->count, type->count);

    struct MirFunctionType *function_type = function_type_convert(ctx, type, new->abi);
    struct MirSymbol *symbol = mir_symbol_new(&ctx->module, &function_type->type, linkage, name, mangling);
    new->function = mir_module_function(&ctx->module, symbol, always_inline);

    return new;
}

void hir_builder_init(struct HirBuilder *ctx, struct HirModule *module, struct HirFunction *function)
{
    ctx->function = function;
    mir_builder_init(&ctx->builder, &module->module, function->function);
    function->bb_return = hir_block_new(ctx);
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
    struct HirType *from = value.type;
    if (type_bool(from) && type_bool(type))
        return value;

    if (type_bool(from) && type_integer(type))
        return hir_emit_bool_to_int(ctx, value, type);

    if (type_integer(from) && type_bool(type))
        return hir_emit_int_to_bool(ctx, value);

    if (type_integer(from) && type_integer(type))
        return hir_emit_integral(ctx, value, type);

    if (type_integer(from) && type_pointer(type))
        return hir_emit_int_to_ptr(ctx, value, type);

    if (type_pointer(from) && type_bool(type))
        return hir_emit_ptr_to_bool(ctx, value);

    if (type_pointer(from) && type_integer(type))
        return hir_emit_ptr_to_int(ctx, value, type);

    if (type_pointer(from) && type_pointer(type))
        return hir_emit_bitcast(ctx, value, type);

    assert(from == type);
    return value;
}

static struct HirValue function_coerce_struct_addr(struct HirBuilder *ctx, struct HirValue addr, u64 size)
{
    struct HirType *type = container_of(addr.type, struct HirPointerType, type)->pointee;
    if (!type_record(type))
        return addr;

    auto record_ty = container_of(type, struct HirRecordType, type);
    if (list_empty(&record_ty->fields))
        return addr;

    auto field = record_ty->IsUnion ? type_largest_field(record_ty)
                                    : list_first_entry(&record_ty->fields, struct HirFieldInfo, node);

    struct HirType *field_ty = field->type;
    u64 field_size = (field_ty->size + 7) / 8;
    u64 record_size = (record_ty->size + 7) / 8;

    if (field_size < size && field_size < record_size)
        return addr;

    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct MirType *mir_type = hir_type_convert(module, type);

    struct MirValue *indices[] = {
        mir_emit_integer(&module->module, mir_type_i32(), u64_to_mpi(0)),
        mir_emit_integer(&module->module, mir_type_i32(), u64_to_mpi(0)),
    };

    auto struct_ty = container_of(mir_type, struct MirStructType, type);
    struct MirValue *gep = mir_emit_getelementptr_nuw(&ctx->builder, &struct_ty->type, addr.value, indices, 2);

    addr = hir_value(gep, hir_type_pointer(module, field_ty));
    return function_coerce_struct_addr(ctx, addr, size);
}

static struct HirValue emit_addr_offset(struct HirBuilder *ctx, struct HirValue addr, u64 offset)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    if (offset != 0) {
        struct MirValue *index = mir_emit_integer(&module->module, mir_type_i64(), u64_to_mpi(offset));
        addr.value = mir_emit_ptradd(&ctx->builder, addr.value, index);
    }

    return addr;
}

static struct HirValue emit_load_impl(struct HirBuilder *ctx, enum MirInstKind kind, struct HirValue addr,
                                      struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    auto ptr_ty = container_of(addr.type, struct HirPointerType, type);

    u64 alignment = ptr_ty->pointee->alignment;
    struct MirType *mir_type = type_bool(type) ? mir_type_i8() : hir_type_convert(module, type);

    struct MirValue *value;
    switch (kind) {
    case MIR_INST_LOAD:
        value = mir_emit_load(&ctx->builder, mir_type, addr.value, alignment);
        break;
    case MIR_INST_LOAD_RELAXED:
        value = mir_emit_load_relaxed(&ctx->builder, mir_type, addr.value, alignment);
        break;
    case MIR_INST_LOAD_CONSUME:
        value = mir_emit_load_consume(&ctx->builder, mir_type, addr.value, alignment);
        break;
    case MIR_INST_LOAD_ACQUIRE:
        value = mir_emit_load_acquire(&ctx->builder, mir_type, addr.value, alignment);
        break;
    case MIR_INST_LOAD_SEQ_CST:
        value = mir_emit_load_seq_cst(&ctx->builder, mir_type, addr.value, alignment);
        break;
    default:
        unreachable();
    }

    if (type_bool(type))
        return hir_emit_int_to_bool(ctx, hir_value(value, hir_type_i8()));

    return hir_value(value, type);
}

static struct HirValue emit_load(struct HirBuilder *ctx, struct HirValue addr, struct HirType *type)
{
    return emit_load_impl(ctx, MIR_INST_LOAD, addr, type);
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

    if (type_record(type)) {
        addr = function_coerce_struct_addr(ctx, addr, dst_size);
        type = container_of(addr.type, struct HirPointerType, type)->pointee;
    }

    if ((type_bool_or_integer(type) || type_pointer(type)) &&
        (type_bool_or_integer(coercion) || type_pointer(coercion))) {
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
        if (store->dst == alloca.value) {
            mir_builder_unlink(&ctx->builder, current, last);
            if (alloca.value->num_uses == 0) {
                auto value = container_of(alloca.value, struct MirInstValue, value);
                auto block = list_first_entry(&ctx->builder.function->blocks, struct MirBlock, node);
                mir_builder_unlink(&ctx->builder, block, value->inst);
            }

            return hir_value(store->src, type);
        }
    }

    struct MirType *mir_type = hir_type_convert(module, type);
    return hir_value(mir_emit_load(&ctx->builder, mir_type, alloca.value, type->alignment), type);
}

static void emit_function_epilog(struct HirBuilder *ctx)
{
    struct HirValue alloca = ctx->function->result;
    struct ArgInfo *abi = &ctx->function->abi->result.info;

    if (ctx->builder.current == nullptr) {
        if (abi->kind == Ignore || abi->kind == Indirect)
            return;

        if (alloca.value->num_uses == 0) {
            auto value = container_of(alloca.value, struct MirInstValue, value);
            auto block = list_first_entry(&ctx->builder.function->blocks, struct MirBlock, node);
            mir_builder_unlink(&ctx->builder, block, value->inst);
        }

        return;
    }

    if (alloca.value == nullptr) {
        mir_emit_return(&ctx->builder, nullptr);
        return;
    }

    if (abi->kind == Ignore || abi->kind == Indirect) {
        mir_emit_return(&ctx->builder, nullptr);
        return;
    }

    struct HirValue result = function_return_value(ctx);
    mir_emit_return(&ctx->builder, result.value);
}

void hir_builder_dispose(struct HirBuilder *ctx)
{
    emit_return_block(ctx);
    emit_function_epilog(ctx);
    mir_builder_dispose(&ctx->builder);
    ctx->function = nullptr;
}

static struct MirInst *emit_store_impl(struct HirBuilder *ctx, enum MirInstKind kind, struct HirValue addr,
                                       struct HirValue value)
{
    auto type = container_of(addr.type, struct HirPointerType, type);
    if (type_bool(type->pointee)) {
        value = hir_emit_bool_to_int(ctx, value, hir_type_i8());
    }

    u64 alignment = type->pointee->alignment;
    switch (kind) {
    case MIR_INST_STORE:
        return mir_emit_store(&ctx->builder, addr.value, value.value, alignment);
    case MIR_INST_STORE_RELAXED:
        return mir_emit_store_relaxed(&ctx->builder, addr.value, value.value, alignment);
    case MIR_INST_STORE_RELEASE:
        return mir_emit_store_release(&ctx->builder, addr.value, value.value, alignment);
    case MIR_INST_STORE_SEQ_CST:
        return mir_emit_store_seq_cst(&ctx->builder, addr.value, value.value, alignment);
    default:
        unreachable();
    }
}

static struct MirInst *emit_store(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value)
{
    return emit_store_impl(ctx, MIR_INST_STORE, addr, value);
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

    if (type_bool_or_integer(coercion)) {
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

        struct MirType *mir_type = hir_type_convert(module, &expansion->type);
        auto struct_ty = container_of(mir_type, struct MirStructType, type);

        struct HirFieldInfo *it;
        list_for_each_entry (it, &expansion->fields, node) {
            struct MirValue *indices[] = {
                mir_emit_integer(&module->module, mir_type_i32(), u64_to_mpi(0)),
                mir_emit_integer(&module->module, mir_type_i32(), u64_to_mpi(index++)),
            };

            struct HirValue value = hir_value(&param->value, it->type);
            struct MirValue *field =
                mir_emit_getelementptr_nuw(&ctx->builder, &struct_ty->type, store.value, indices, 2);

            struct HirValue addr = hir_value(field, hir_type_pointer(module, it->type));
            emit_store(ctx, emit_addr_offset(ctx, addr, use_temporary ? 0 : abi->offset), value);
            param = list_next_entry(param, node);
        }

        if (use_temporary) {
            struct HirValue len = hir_emit_integer(module, hir_type_i64(), u64_to_mpi(dst_size));
            hir_emit_memcpy(ctx, dst, store, len);
        }

        return dst;
    }

    switch (abi->kind) {
    case Direct: {
        struct HirType *coercion = abi->coercion ? abi->coercion : type;
        struct HirValue value = hir_value(&param->value, coercion);
        struct HirValue dst = hir_emit_alloca(ctx, type);
        emit_coerced_store(ctx, dst, value, entry);
        return dst;
    }

    case Extend: {
        struct HirValue value = hir_value(&param->value, abi->coercion);
        struct HirValue dst = hir_emit_alloca(ctx, type);
        hir_emit_store(ctx, dst, value);
        return dst;
    }

    case Indirect: {
        struct HirType *ptr_ty = hir_type_pointer(module, type);
        struct HirValue value = hir_value(&param->value, ptr_ty);
        if (!abi->IndirectByVal) {
            struct HirValue dst = hir_emit_alloca(ctx, ptr_ty);
            hir_emit_store(ctx, dst, value);
        }
        return value;
    }

    case Ignore:
        return hir_emit_alloca(ctx, type);
    }
}

static inline size_t function_param_count(struct ArgEntry *entry)
{
    struct ArgInfo *abi = &entry->info;
    if (abi->kind == Ignore)
        return 0;

    struct HirRecordType *expansion = argument_expansion(entry);
    return expansion != nullptr ? list_count_nodes(&expansion->fields) : 1;
}

static void function_params_init(struct HirBuilder *ctx, struct HirValue result[], bool coerce)
{
    struct FunctionInfo *info = ctx->function->abi;
    auto it = list_first_entry_or_null(&ctx->function->function->params, struct MirParamValue, node);

    if (it && info->result.info.kind == Indirect)
        it = list_next_entry(it, node);

    for (size_t i = 0; i < info->num_args; i++) {
        struct ArgEntry *entry = &info->args[i];
        struct ArgInfo *abi = &entry->info;

        bool is_coerce = (abi->kind == Direct && abi->coercion != nullptr && abi->coercion != entry->type);
        if (is_coerce == coerce) {
            result[i] = function_param_store(ctx, it, entry);
        }

        size_t count = function_param_count(entry);
        while (count--) {
            it = list_next_entry(it, node);
        }
    }
}

struct HirValue *hir_function_params(struct HirBuilder *ctx)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirFunctionType *type = ctx->function->type;
    struct HirValue *result = arena_bump(&module->arena, type->count * sizeof(*result));

    function_params_init(ctx, result, true);
    function_params_init(ctx, result, false);
    return result;
}

struct MirBlock *hir_block_new(struct HirBuilder *ctx)
{
    return mir_block_new(&ctx->builder);
}

static void function_return_init(struct HirBuilder *ctx)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct ArgInfo *abi = &ctx->function->abi->result.info;
    if (abi->kind == Indirect) {
        auto param = list_first_entry(&ctx->function->function->params, struct MirParamValue, node);
        ctx->function->result = hir_value(&param->value, hir_type_pointer(module, ctx->function->result.type));
    } else if (abi->kind == Ignore) {
        ctx->function->result = (struct HirValue){};
    } else {
        struct HirType *type = ctx->function->type->result;
        struct MirValue *inst = mir_emit_alloca(&ctx->builder, hir_type_convert(module, type), type->alignment);
        ctx->function->result = hir_value(inst, hir_type_pointer(module, type));
    }
}

void hir_builder_append(struct HirBuilder *ctx, struct MirBlock *block)
{
    bool entry = list_empty(&ctx->function->function->blocks);
    if (entry) {
        mir_builder_append(&ctx->builder, block);
        function_return_init(ctx);
        return;
    }

    if (!list_empty(&block->preds))
        mir_builder_append(&ctx->builder, block);
}

struct MirInst *hir_emit_fence(struct HirBuilder *ctx)
{
    return mir_emit_fence(&ctx->builder);
}

struct MirInst *hir_emit_unreachable(struct HirBuilder *ctx)
{
    return mir_emit_unreachable(&ctx->builder);
}

struct HirValue hir_emit_alloca(struct HirBuilder *ctx, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    if (type_bool(type)) {
        struct MirValue *inst = mir_emit_alloca(&ctx->builder, mir_type_i8(), type->alignment);
        return hir_value(inst, hir_type_pointer(module, type));
    }

    struct MirValue *inst = mir_emit_alloca(&ctx->builder, hir_type_convert(module, type), type->alignment);
    return hir_value(inst, hir_type_pointer(module, type));
}

struct HirValue hir_emit_get_bitfield(struct HirBuilder *ctx, struct HirValue addr, struct BitFieldInfo *field)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    addr = hir_emit_bitcast(ctx, addr, hir_type_pointer(module, field->storage));
    struct HirValue value = hir_emit_load(ctx, addr);

    u64 size = field->storage->size;
    if (type_signed(field->type)) {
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

    if (type_bool(field->type))
        return hir_value(mir_emit_ireduce(&ctx->builder, value.value, mir_type_i1()), field->type);

    return hir_emit_integral(ctx, value, field->type);
}

struct HirValue hir_emit_load(struct HirBuilder *ctx, struct HirValue addr)
{
    auto type = container_of(addr.type, struct HirPointerType, type);
    return emit_load(ctx, addr, type->pointee);
}

struct HirValue hir_emit_load_relaxed(struct HirBuilder *ctx, struct HirValue addr)
{
    auto type = container_of(addr.type, struct HirPointerType, type);
    return emit_load_impl(ctx, MIR_INST_LOAD_RELAXED, addr, type->pointee);
}

struct HirValue hir_emit_load_consume(struct HirBuilder *ctx, struct HirValue addr)
{
    auto type = container_of(addr.type, struct HirPointerType, type);
    return emit_load_impl(ctx, MIR_INST_LOAD_CONSUME, addr, type->pointee);
}

struct HirValue hir_emit_load_acquire(struct HirBuilder *ctx, struct HirValue addr)
{
    auto type = container_of(addr.type, struct HirPointerType, type);
    return emit_load_impl(ctx, MIR_INST_LOAD_ACQUIRE, addr, type->pointee);
}

struct HirValue hir_emit_load_seq_cst(struct HirBuilder *ctx, struct HirValue addr)
{
    auto type = container_of(addr.type, struct HirPointerType, type);
    return emit_load_impl(ctx, MIR_INST_LOAD_SEQ_CST, addr, type->pointee);
}

static inline bool block_terminated(struct HirBuilder *ctx)
{
    return ctx->builder.current == nullptr;
}

static void call_store_aggregate_coercion(struct HirBuilder *ctx, struct HirValue result, struct HirValue value,
                                          struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    auto record_ty = container_of(type, struct HirRecordType, type);

    struct MirType *coercion = hir_type_convert(module, type);
    auto struct_ty = container_of(coercion, struct MirStructType, type);

    size_t index = 0;
    struct HirFieldInfo *it;
    list_for_each_entry (it, &record_ty->fields, node) {
        struct MirValue *indices[] = {
            mir_emit_integer(&module->module, mir_type_i32(), u64_to_mpi(0)),
            mir_emit_integer(&module->module, mir_type_i32(), u64_to_mpi(index)),
        };
        struct MirValue *addr = mir_emit_getelementptr_nuw(&ctx->builder, &struct_ty->type, result.value, indices, 2);

        struct HirValue ptr = hir_value(addr, hir_type_pointer(module, it->type));
        struct HirValue inst = hir_value(mir_emit_extract_member(&ctx->builder, value.value, index++), it->type);
        emit_store(ctx, ptr, inst);
    }
}

static void call_store_return(struct HirBuilder *ctx, struct HirValue result, struct HirValue value,
                              struct ArgInfo *abi)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirType *type = container_of(result.type, struct HirPointerType, type)->pointee;

    struct HirType *coercion = abi->coercion ? abi->coercion : type;
    if (type_record(type)) {
        auto record_ty = container_of(type, struct HirRecordType, type);
        if (type_record(coercion)) {
            call_store_aggregate_coercion(ctx, result, value, coercion);
            return;
        }

        if (type_vector(coercion) && !list_empty(&record_ty->fields)) {
            auto field = list_first_entry(&record_ty->fields, struct HirFieldInfo, node);
            if (type_sizeof(field->type) == type_sizeof(type)) {
                struct HirValue addr = hir_emit_get_member(ctx, result, 0);
                emit_store(ctx, addr, value);
                return;
            }
        }
    }

    u64 size = type_sizeof(type);
    if (type_sizeof(coercion) > size) {
        struct HirValue tmp = hir_emit_alloca(ctx, coercion);
        struct HirValue len = hir_emit_integer(module, hir_type_i64(), u64_to_mpi(size));
        emit_store(ctx, tmp, value);
        hir_emit_memcpy(ctx, result, tmp, len);
        return;
    }

    emit_store(ctx, emit_addr_offset(ctx, result, abi->offset), value);
}

static struct MirInst *call_store_value(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct MirInst *inst = mir_emit_inst(value.value);
    auto call = container_of(inst, struct CallInst, inst);

    auto type = container_of(call->callee->type, struct MirFunctionType, type);
    if (type->count > 0 && type->params[0].kind == MIR_ABI_SRET) {
        struct MirValue *result = mir_get_operand(&call->inst, 0);
        mir_set_operand(&call->inst, 0, addr.value);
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
    if (block_terminated(ctx))
        return nullptr;

    if (type_aggregate(src.type)) {
        struct MirInst *inst = mir_emit_inst(src.value);
        if (inst && inst->kind == MIR_INST_CALL)
            return call_store_value(ctx, dst, src);
    }

    return emit_store(ctx, dst, src);
}

struct MirInst *hir_emit_store_relaxed(struct HirBuilder *ctx, struct HirValue dst, struct HirValue src)
{
    return emit_store_impl(ctx, MIR_INST_STORE_RELAXED, dst, src);
}

struct MirInst *hir_emit_store_release(struct HirBuilder *ctx, struct HirValue dst, struct HirValue src)
{
    return emit_store_impl(ctx, MIR_INST_STORE_RELEASE, dst, src);
}

struct MirInst *hir_emit_store_seq_cst(struct HirBuilder *ctx, struct HirValue dst, struct HirValue src)
{
    return emit_store_impl(ctx, MIR_INST_STORE_SEQ_CST, dst, src);
}

struct HirValue hir_emit_set_bitfield(struct HirBuilder *ctx, struct HirValue addr, struct HirValue value,
                                      struct BitFieldInfo *field)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    addr = hir_emit_bitcast(ctx, addr, hir_type_pointer(module, field->storage));

    if (value.type->size < field->storage->size) {
        struct MirType *mir_type = hir_type_convert(module, field->storage);
        value = hir_value(mir_emit_uextend(&ctx->builder, value.value, mir_type), field->storage);
    } else {
        value = hir_emit_integral(ctx, value, field->storage);
    }

    if (field->size == field->storage->size) {
        hir_emit_store(ctx, addr, value);
        return hir_emit_integral(ctx, value, field->type);
    }

    struct HirValue old = hir_emit_load(ctx, addr);
    struct mpi mask = mpi_uextend(mpi_umax_new(field->size), field->storage->size);

    if (!type_bool(field->type)) {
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

    if (type_bool(field->type)) {
        result = hir_emit_integral(ctx, result, hir_type_u8());
        return hir_emit_ne(ctx, result, hir_emit_zero(module, result.type));
    }

    if (type_signed(field->type)) {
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
    return mir_emit_memcpy(&ctx->builder, dst.value, to->pointee->alignment, src.value, from->pointee->alignment,
                           len.value);
}

struct MirInst *hir_emit_memmove(struct HirBuilder *ctx, struct HirValue dst, struct HirValue src, struct HirValue len)
{
    auto to = container_of(dst.type, struct HirPointerType, type);
    auto from = container_of(src.type, struct HirPointerType, type);
    return mir_emit_memmove(&ctx->builder, dst.value, to->pointee->alignment, src.value, from->pointee->alignment,
                            len.value);
}

struct MirInst *hir_emit_memset(struct HirBuilder *ctx, struct HirValue dst, struct HirValue val, struct HirValue len)
{
    auto to = container_of(dst.type, struct HirPointerType, type);
    return mir_emit_memset(&ctx->builder, dst.value, val.value, len.value, to->pointee->alignment);
}

static bool eval_integer_constant(struct MirValue *value, s64 *result)
{
    if (value->kind == MIR_VALUE_INTEGER) {
        auto base = container_of(value, struct MirIntegerValue, value);
        *result = mpi_to_u64(base->number);
        return true;
    }

    return false;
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
    struct MirInst *inst = mir_emit_inst(value.value);
    if (!inst || value.value->num_uses != 0)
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
    if (eval_integer_constant(index.value, &value) && eval_constant_global(addr.value, &global, &offset)) {
        mir_inst_unlink(ctx, addr);
        return hir_emit_ptradd(ctx, type, global, offset + value * type_sizeof(type));
    }

    struct MirType *mir_type = hir_type_convert(module, type);
    return hir_value(mir_emit_getelementptr(&ctx->builder, mir_type, addr.value, &index.value, 1),
                     hir_type_pointer(module, type));
}

struct HirValue hir_emit_get_element(struct HirBuilder *ctx, struct HirValue addr, struct HirValue index)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    auto pointer = container_of(addr.type, struct HirPointerType, type);
    auto array = container_of(pointer->pointee, struct HirArrayType, type);

    s64 value, offset;
    struct MirGlobal *global;
    if (eval_integer_constant(index.value, &value) && eval_constant_global(addr.value, &global, &offset)) {
        mir_inst_unlink(ctx, addr);
        return hir_emit_ptradd(ctx, array->elem, global, offset + value * type_sizeof(array->elem));
    }

    struct MirValue *indices[] = {
        mir_emit_integer(&module->module, mir_type_i64(), u64_to_mpi(0)),
        index.value,
    };

    struct MirType *type = hir_type_convert(module, pointer->pointee);
    struct MirValue *inst = mir_emit_getelementptr(&ctx->builder, type, addr.value, indices, 2);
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
        return hir_value(addr.value, hir_type_pointer(module, type));

    s64 offset;
    u64 value = field->offset - (bitfield ? bitfield->offset : 0);

    struct MirGlobal *global;
    if (eval_constant_global(addr.value, &global, &offset)) {
        mir_inst_unlink(ctx, addr);
        return hir_emit_ptradd(ctx, type, global, offset + value / 8);
    }

    size_t *indexes;
    struct MirStructType *struct_ty = type_convert_struct(module, record, &indexes);

    if (bitfield && indexes[index] == 0)
        return hir_value(addr.value, hir_type_pointer(module, type));

    struct MirValue *indices[] = {
        mir_emit_integer(&module->module, mir_type_i32(), u64_to_mpi(0)),
        mir_emit_integer(&module->module, mir_type_i32(), u64_to_mpi(indexes[index])),
    };

    struct MirValue *inst = mir_emit_getelementptr_nuw(&ctx->builder, &struct_ty->type, addr.value, indices, 2);
    return hir_value(inst, hir_type_pointer(module, type));
}

struct HirValue hir_emit_ptrmask(struct HirBuilder *ctx, struct HirValue addr, struct HirValue mask)
{
    return hir_value(mir_emit_ptrmask(&ctx->builder, addr.value, mask.value), addr.type);
}

struct HirValue hir_emit_object_size(struct HirBuilder *ctx, struct HirValue addr, bool min, bool dynamic)
{
    return hir_value(mir_emit_object_size(&ctx->builder, addr.value, min, true, dynamic), hir_type_u64());
}

struct MirInst *hir_emit_va_start(struct HirBuilder *ctx, struct HirValue addr)
{
    return mir_emit_va_start(&ctx->builder, addr.value);
}

struct MirInst *hir_emit_va_end(struct HirBuilder *ctx, struct HirValue addr)
{
    return mir_emit_va_end(&ctx->builder, addr.value);
}

struct MirInst *hir_emit_va_copy(struct HirBuilder *ctx, struct HirValue dst, struct HirValue src)
{
    return mir_emit_va_copy(&ctx->builder, dst.value, src.value);
}

struct HirValue hir_emit_va_arg(struct HirBuilder *ctx, struct HirValue addr, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    if (type_scalar(type) && !type_vector(type) && target_apple_aarch64(module->module.target)) {
        struct MirType *mir_type = hir_type_convert(module, type);
        struct MirValue *value = mir_emit_va_arg(&ctx->builder, addr.value, mir_type, type->alignment);
        struct MirValue *alloca = mir_emit_alloca(&ctx->builder, mir_type, type->alignment);
        mir_emit_store(&ctx->builder, alloca, value, type->alignment);
        return hir_value(mir_emit_load(&ctx->builder, mir_type, alloca, type->alignment), type);
    }

    if (target_x86_64(module->module.target))
        return x86_emit_va_arg(ctx, addr, type);

    if (target_aarch64(module->module.target))
        return aarch64_emit_va_arg(ctx, addr, type);

    unreachable();
}

static u32 hir_member_index(struct HirValue record, struct HirFieldInfo *field)
{
    auto type = container_of(record.value->type, struct MirStructType, type);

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

    struct MirValue *value = mir_emit_extract_member(&ctx->builder, record.value, hir_member_index(record, field));
    if (type_bool(field->type) && value->type != mir_type_i1()) {
        struct MirValue *zero = mir_emit_integer(ctx->builder.module, value->type, u64_to_mpi(0));
        value = mir_emit_icmp_ne(&ctx->builder, value, zero);
    }

    return hir_value(value, field->type);
}

struct HirValue hir_emit_insert_member(struct HirBuilder *ctx, struct HirValue record, struct HirValue value, u32 index)
{
    auto type = container_of(record.type, struct HirRecordType, type);

    struct HirFieldInfo *field = type_field_at(type, index);
    assert(!type->IsUnion && !field->IsBitField);

    u32 member_index = hir_member_index(record, field);
    auto struct_ty = container_of(record.value->type, struct MirStructType, type);
    struct MirType *member_type = struct_ty->fields[member_index];

    struct MirValue *member = value.value;
    if (type_bool(field->type) && member_type != mir_type_i1()) {
        member = mir_emit_uextend(&ctx->builder, member, member_type);
    }

    return hir_value(mir_emit_insert_member(&ctx->builder, record.value, member, member_index), record.type);
}

struct HirValue hir_emit_minus(struct HirBuilder *ctx, struct HirValue value)
{
    struct MirValue *inst;
    if (type_floating(value.type))
        inst = mir_emit_fneg(&ctx->builder, value.value);
    else if (type_signed(value.type))
        inst = mir_emit_ineg_nsw(&ctx->builder, value.value);
    else
        inst = mir_emit_ineg(&ctx->builder, value.value);

    return hir_value(inst, value.type);
}

struct HirValue hir_emit_not(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_bnot(&ctx->builder, value.value), value.type);
}

struct HirValue hir_emit_popcnt(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_popcnt(&ctx->builder, value.value), value.type);
}

struct HirValue hir_emit_clrsb(struct HirBuilder *ctx, struct HirValue value)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue zero = hir_emit_zero(module, value.type);
    struct HirValue negative = hir_emit_lt(ctx, value, zero);
    struct HirValue inverted = hir_emit_xor(ctx, value, hir_emit_integer(module, value.type, u64_to_mpi(-1)));
    struct HirValue magnitude = hir_emit_select(ctx, negative, inverted, value);
    struct HirValue count = hir_value(mir_emit_clz(&ctx->builder, magnitude.value, false), value.type);
    struct HirValue one = hir_emit_integer(module, value.type, u64_to_mpi(1));
    return hir_value(mir_emit_isub_nuw(&ctx->builder, count.value, one.value), value.type);
}

struct HirValue hir_emit_ffs(struct HirBuilder *ctx, struct HirValue value)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    if (mir_value_is_zero(value.value))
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
    return hir_value(mir_emit_bswap(&ctx->builder, value.value), value.type);
}

struct HirValue hir_emit_bitrev(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_bitrev(&ctx->builder, value.value), value.type);
}

struct HirValue hir_emit_is_constant(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_is_constant(&ctx->builder, value.value), hir_type_bool());
}

struct HirValue hir_emit_fabs(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_fabs(&ctx->builder, value.value), value.type);
}

struct HirValue hir_emit_floor(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_floor(&ctx->builder, value.value), value.type);
}

struct HirValue hir_emit_ceil(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_ceil(&ctx->builder, value.value), value.type);
}

struct HirValue hir_emit_sin(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_sin(&ctx->builder, value.value), value.type);
}

struct HirValue hir_emit_cos(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_cos(&ctx->builder, value.value), value.type);
}

struct HirValue hir_emit_tan(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_tan(&ctx->builder, value.value), value.type);
}

struct HirValue hir_emit_asin(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_asin(&ctx->builder, value.value), value.type);
}

struct HirValue hir_emit_acos(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_acos(&ctx->builder, value.value), value.type);
}

struct HirValue hir_emit_atan(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_atan(&ctx->builder, value.value), value.type);
}

struct HirValue hir_emit_sinh(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_sinh(&ctx->builder, value.value), value.type);
}

struct HirValue hir_emit_cosh(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_cosh(&ctx->builder, value.value), value.type);
}

struct HirValue hir_emit_tanh(struct HirBuilder *ctx, struct HirValue value)
{
    return hir_value(mir_emit_tanh(&ctx->builder, value.value), value.type);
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
    struct MirValue *result = mir_emit_sincos(&ctx->builder, value.value);
    return hir_emit_sincos_result(ctx, value, cos, result);
}

struct HirValue hir_emit_sincospi(struct HirBuilder *ctx, struct HirValue value, struct HirValue *cos)
{
    struct MirValue *result = mir_emit_sincospi(&ctx->builder, value.value);
    return hir_emit_sincos_result(ctx, value, cos, result);
}

struct HirValue hir_emit_abs(struct HirBuilder *ctx, struct HirValue value, bool poison)
{
    return hir_value(mir_emit_iabs(&ctx->builder, value.value, poison), value.type);
}

struct HirValue hir_emit_clz(struct HirBuilder *ctx, struct HirValue value, bool is_zero_poison)
{
    return hir_value(mir_emit_clz(&ctx->builder, value.value, is_zero_poison), value.type);
}

struct HirValue hir_emit_ctz(struct HirBuilder *ctx, struct HirValue value, bool is_zero_poison)
{
    return hir_value(mir_emit_ctz(&ctx->builder, value.value, is_zero_poison), value.type);
}

struct HirValue hir_emit_is_fp_class(struct HirBuilder *ctx, struct HirValue value, u32 mask)
{
    return hir_value(mir_emit_is_fp_class(&ctx->builder, value.value, mask), hir_type_bool());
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
    struct MirValue *inst;
    if (type_floating(lhs.type)) {
        struct MirValue *fmuladd = try_emit_fmuladd(ctx, lhs.value, rhs.value, false);
        inst = fmuladd ?: mir_emit_fadd(&ctx->builder, lhs.value, rhs.value);
    } else if (type_signed(lhs.type)) {
        inst = mir_emit_iadd_nsw(&ctx->builder, lhs.value, rhs.value);
    } else {
        inst = mir_emit_iadd(&ctx->builder, lhs.value, rhs.value);
    }

    return hir_value(inst, lhs.type);
}

struct HirValue hir_emit_sub(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (type_floating(lhs.type)) {
        struct MirValue *fmuladd = try_emit_fmuladd(ctx, lhs.value, rhs.value, true);
        inst = fmuladd ?: mir_emit_fsub(&ctx->builder, lhs.value, rhs.value);
    } else if (type_signed(lhs.type)) {
        inst = mir_emit_isub_nsw(&ctx->builder, lhs.value, rhs.value);
    } else {
        inst = mir_emit_isub(&ctx->builder, lhs.value, rhs.value);
    }

    return hir_value(inst, lhs.type);
}

struct HirValue hir_emit_mul(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (type_floating(lhs.type))
        inst = mir_emit_fmul(&ctx->builder, lhs.value, rhs.value);
    else if (type_signed(lhs.type))
        inst = mir_emit_imul_nsw(&ctx->builder, lhs.value, rhs.value);
    else
        inst = mir_emit_imul(&ctx->builder, lhs.value, rhs.value);

    return hir_value(inst, lhs.type);
}

struct HirValue hir_emit_div(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (type_floating(lhs.type))
        inst = mir_emit_fdiv(&ctx->builder, lhs.value, rhs.value);
    else if (type_signed(lhs.type))
        inst = mir_emit_sdiv(&ctx->builder, lhs.value, rhs.value);
    else
        inst = mir_emit_udiv(&ctx->builder, lhs.value, rhs.value);

    return hir_value(inst, lhs.type);
}

struct HirValue hir_emit_rem(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (type_signed(lhs.type))
        inst = mir_emit_srem(&ctx->builder, lhs.value, rhs.value);
    else
        inst = mir_emit_urem(&ctx->builder, lhs.value, rhs.value);

    return hir_value(inst, lhs.type);
}

struct HirValue hir_emit_add_sat(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (type_signed(lhs.type)) {
        inst = mir_emit_sadd_sat(&ctx->builder, lhs.value, rhs.value);
    } else {
        inst = mir_emit_uadd_sat(&ctx->builder, lhs.value, rhs.value);
    }

    return hir_value(inst, lhs.type);
}

struct HirValue hir_emit_sub_sat(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (type_signed(lhs.type)) {
        inst = mir_emit_ssub_sat(&ctx->builder, lhs.value, rhs.value);
    } else {
        inst = mir_emit_usub_sat(&ctx->builder, lhs.value, rhs.value);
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
    if (type_signed(lhs.type)) {
        inst = mir_emit_sadd_overflow(&ctx->builder, lhs.value, rhs.value);
    } else {
        inst = mir_emit_uadd_overflow(&ctx->builder, lhs.value, rhs.value);
    }

    return hir_overflow_result(ctx, inst, lhs.type);
}

struct HirValue hir_emit_sub_overflow(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (type_signed(lhs.type)) {
        inst = mir_emit_ssub_overflow(&ctx->builder, lhs.value, rhs.value);
    } else {
        inst = mir_emit_usub_overflow(&ctx->builder, lhs.value, rhs.value);
    }

    return hir_overflow_result(ctx, inst, lhs.type);
}

struct HirValue hir_emit_mul_overflow(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (type_signed(lhs.type)) {
        inst = mir_emit_smul_overflow(&ctx->builder, lhs.value, rhs.value);
    } else {
        inst = mir_emit_umul_overflow(&ctx->builder, lhs.value, rhs.value);
    }

    return hir_overflow_result(ctx, inst, lhs.type);
}

struct HirValue hir_emit_min(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (type_floating(lhs.type)) {
        inst = mir_emit_fminimum(&ctx->builder, lhs.value, rhs.value);
    } else if (type_signed(lhs.type)) {
        inst = mir_emit_smin(&ctx->builder, lhs.value, rhs.value);
    } else {
        inst = mir_emit_umin(&ctx->builder, lhs.value, rhs.value);
    }

    return hir_value(inst, lhs.type);
}

struct HirValue hir_emit_max(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (type_floating(lhs.type)) {
        inst = mir_emit_fmaximum(&ctx->builder, lhs.value, rhs.value);
    } else if (type_signed(lhs.type)) {
        inst = mir_emit_smax(&ctx->builder, lhs.value, rhs.value);
    } else {
        inst = mir_emit_umax(&ctx->builder, lhs.value, rhs.value);
    }

    return hir_value(inst, lhs.type);
}

struct HirValue hir_emit_fminnum(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_fminnum(&ctx->builder, lhs.value, rhs.value), lhs.type);
}

struct HirValue hir_emit_fmaxnum(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_fmaxnum(&ctx->builder, lhs.value, rhs.value), lhs.type);
}

struct HirValue hir_emit_fminimum(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_fminimum(&ctx->builder, lhs.value, rhs.value), lhs.type);
}

struct HirValue hir_emit_fmaximum(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_fmaximum(&ctx->builder, lhs.value, rhs.value), lhs.type);
}

struct HirValue hir_emit_fcopysign(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_fcopysign(&ctx->builder, lhs.value, rhs.value), lhs.type);
}

struct HirValue hir_emit_atan2(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_atan2(&ctx->builder, lhs.value, rhs.value), lhs.type);
}

struct HirValue hir_emit_and(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_band(&ctx->builder, lhs.value, rhs.value), lhs.type);
}

struct HirValue hir_emit_or(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_bor(&ctx->builder, lhs.value, rhs.value), lhs.type);
}

struct HirValue hir_emit_xor(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_bxor(&ctx->builder, lhs.value, rhs.value), lhs.type);
}

static struct HirValue hir_shift_cast(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    assert(type_bool_or_integer(lhs.type) && type_bool_or_integer(rhs.type));

    struct MirType *type = hir_type_convert(module, lhs.type);
    if (lhs.type->size < rhs.type->size)
        return hir_value(mir_emit_ireduce(&ctx->builder, rhs.value, type), lhs.type);

    if (lhs.type->size > rhs.type->size)
        return hir_value(mir_emit_uextend(&ctx->builder, rhs.value, type), lhs.type);

    return rhs;
}

struct HirValue hir_emit_shl(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    rhs = hir_shift_cast(ctx, lhs, rhs);
    return hir_value(mir_emit_ishl(&ctx->builder, lhs.value, rhs.value), lhs.type);
}

struct HirValue hir_emit_shr(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    rhs = hir_shift_cast(ctx, lhs, rhs);
    if (type_signed(lhs.type))
        return hir_value(mir_emit_sshr(&ctx->builder, lhs.value, rhs.value), lhs.type);

    return hir_value(mir_emit_ushr(&ctx->builder, lhs.value, rhs.value), lhs.type);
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
    return hir_value(mir_emit_rotl(&ctx->builder, value.value, amount.value), value.type);
}

struct HirValue hir_emit_rotate_right(struct HirBuilder *ctx, struct HirValue value, struct HirValue amount)
{
    amount = hir_emit_rotate_amount(ctx, value, amount);
    return hir_value(mir_emit_rotr(&ctx->builder, value.value, amount.value), value.type);
}

struct HirValue hir_emit_clmul(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_clmul(&ctx->builder, lhs.value, rhs.value), lhs.type);
}

struct HirValue hir_emit_pext(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_pext(&ctx->builder, lhs.value, rhs.value), lhs.type);
}

struct HirValue hir_emit_pdep(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    return hir_value(mir_emit_pdep(&ctx->builder, lhs.value, rhs.value), lhs.type);
}

struct HirValue hir_emit_eq(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (type_floating(lhs.type))
        inst = mir_emit_fcmp_oeq(&ctx->builder, lhs.value, rhs.value);
    else
        inst = mir_emit_icmp_eq(&ctx->builder, lhs.value, rhs.value);

    return hir_value(inst, hir_type_bool());
}

struct HirValue hir_emit_ne(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (type_floating(lhs.type))
        inst = mir_emit_fcmp_une(&ctx->builder, lhs.value, rhs.value);
    else
        inst = mir_emit_icmp_ne(&ctx->builder, lhs.value, rhs.value);

    return hir_value(inst, hir_type_bool());
}

struct HirValue hir_emit_lt(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (type_floating(lhs.type)) {
        inst = mir_emit_fcmp_olt(&ctx->builder, lhs.value, rhs.value);
    } else if (type_signed(lhs.type)) {
        inst = mir_emit_icmp_slt(&ctx->builder, lhs.value, rhs.value);
    } else {
        inst = mir_emit_icmp_ult(&ctx->builder, lhs.value, rhs.value);
    }

    return hir_value(inst, hir_type_bool());
}

struct HirValue hir_emit_le(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (type_floating(lhs.type)) {
        inst = mir_emit_fcmp_ole(&ctx->builder, lhs.value, rhs.value);
    } else if (type_signed(lhs.type)) {
        inst = mir_emit_icmp_sle(&ctx->builder, lhs.value, rhs.value);
    } else {
        inst = mir_emit_icmp_ule(&ctx->builder, lhs.value, rhs.value);
    }

    return hir_value(inst, hir_type_bool());
}

struct HirValue hir_emit_gt(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (type_floating(lhs.type)) {
        inst = mir_emit_fcmp_ogt(&ctx->builder, lhs.value, rhs.value);
    } else if (type_signed(lhs.type)) {
        inst = mir_emit_icmp_sgt(&ctx->builder, lhs.value, rhs.value);
    } else {
        inst = mir_emit_icmp_ugt(&ctx->builder, lhs.value, rhs.value);
    }

    return hir_value(inst, hir_type_bool());
}

struct HirValue hir_emit_ge(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    struct MirValue *inst;
    if (type_floating(lhs.type)) {
        inst = mir_emit_fcmp_oge(&ctx->builder, lhs.value, rhs.value);
    } else if (type_signed(lhs.type)) {
        inst = mir_emit_icmp_sge(&ctx->builder, lhs.value, rhs.value);
    } else {
        inst = mir_emit_icmp_uge(&ctx->builder, lhs.value, rhs.value);
    }

    return hir_value(inst, hir_type_bool());
}

struct HirValue hir_emit_ueq(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    assert(type_floating(lhs.type) && type_floating(rhs.type));
    return hir_value(mir_emit_fcmp_ueq(&ctx->builder, lhs.value, rhs.value), hir_type_bool());
}

struct HirValue hir_emit_one(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    assert(type_floating(lhs.type) && type_floating(rhs.type));
    return hir_value(mir_emit_fcmp_one(&ctx->builder, lhs.value, rhs.value), hir_type_bool());
}

struct HirValue hir_emit_ult(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    assert(type_floating(lhs.type) && type_floating(rhs.type));
    return hir_value(mir_emit_fcmp_ult(&ctx->builder, lhs.value, rhs.value), hir_type_bool());
}

struct HirValue hir_emit_ule(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    assert(type_floating(lhs.type) && type_floating(rhs.type));
    return hir_value(mir_emit_fcmp_ule(&ctx->builder, lhs.value, rhs.value), hir_type_bool());
}

struct HirValue hir_emit_ugt(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    assert(type_floating(lhs.type) && type_floating(rhs.type));
    return hir_value(mir_emit_fcmp_ugt(&ctx->builder, lhs.value, rhs.value), hir_type_bool());
}

struct HirValue hir_emit_uge(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    assert(type_floating(lhs.type) && type_floating(rhs.type));
    return hir_value(mir_emit_fcmp_uge(&ctx->builder, lhs.value, rhs.value), hir_type_bool());
}

struct HirValue hir_emit_ord(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    assert(type_floating(lhs.type) && type_floating(rhs.type));
    return hir_value(mir_emit_fcmp_ord(&ctx->builder, lhs.value, rhs.value), hir_type_bool());
}

struct HirValue hir_emit_uno(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs)
{
    assert(type_floating(lhs.type) && type_floating(rhs.type));
    return hir_value(mir_emit_fcmp_uno(&ctx->builder, lhs.value, rhs.value), hir_type_bool());
}

struct HirValue hir_emit_fma(struct HirBuilder *ctx, struct HirValue a, struct HirValue b, struct HirValue c)
{
    return hir_value(mir_emit_fma(&ctx->builder, a.value, b.value, c.value), a.type);
}

struct HirValue hir_emit_fshl(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs, struct HirValue amount)
{
    return hir_value(mir_emit_fshl(&ctx->builder, lhs.value, rhs.value, amount.value), lhs.type);
}

struct HirValue hir_emit_fshr(struct HirBuilder *ctx, struct HirValue lhs, struct HirValue rhs, struct HirValue amount)
{
    return hir_value(mir_emit_fshr(&ctx->builder, lhs.value, rhs.value, amount.value), lhs.type);
}

struct HirValue hir_emit_integral(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *from = value.type;
    assert(type_integer(type) && type_integer(from));

    if (from == type)
        return value;

    if (from->size == type->size)
        return hir_value(value.value, type);

    struct MirType *mir_type = hir_type_convert(module, type);
    if (type->size < from->size)
        return hir_value(mir_emit_ireduce(&ctx->builder, value.value, mir_type), type);

    if (type->size > from->size) {
        struct MirValue *inst;
        if (type_signed(from))
            inst = mir_emit_sextend(&ctx->builder, value.value, mir_type);
        else
            inst = mir_emit_uextend(&ctx->builder, value.value, mir_type);

        return hir_value(inst, type);
    }

    return value;
}

struct HirValue hir_emit_floating(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *from = value.type;
    assert(type_floating(type) && type_floating(from));

    struct MirType *mir_type = hir_type_convert(module, type);
    if (from->size < type->size)
        return hir_value(mir_emit_fpromote(&ctx->builder, value.value, mir_type), type);

    if (from->size > type->size)
        return hir_value(mir_emit_fdemote(&ctx->builder, value.value, mir_type), type);

    return value;
}

struct HirValue hir_emit_int_to_float(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *from = value.type;
    assert(type_floating(type) && type_integer(from));

    struct MirType *mir_type = hir_type_convert(module, type);
    if (type_signed(from))
        return hir_value(mir_emit_fcvt_from_sint(&ctx->builder, value.value, mir_type), type);

    return hir_value(mir_emit_fcvt_from_uint(&ctx->builder, value.value, mir_type), type);
}

struct HirValue hir_emit_float_to_int(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *from = value.type;
    assert(type_floating(from) && type_integer(type));

    struct MirType *mir_type = hir_type_convert(module, type);
    if (type_signed(type))
        return hir_value(mir_emit_fcvt_to_sint(&ctx->builder, value.value, mir_type), type);

    return hir_value(mir_emit_fcvt_to_uint(&ctx->builder, value.value, mir_type), type);
}

struct HirValue hir_emit_ptr_to_int(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *from = value.type;
    assert(type_pointer(from) && type_integer(type));
    return hir_value(mir_emit_ptrtoint(&ctx->builder, value.value, hir_type_convert(module, type)), type);
}

struct HirValue hir_emit_int_to_ptr(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    struct HirType *from = value.type;
    assert(type_integer(from) && type_pointer(type));

    struct HirType *intptr = type_signed(from) ? hir_type_i64() : hir_type_u64();
    value = hir_emit_integral(ctx, value, intptr);

    return hir_value(mir_emit_inttoptr(&ctx->builder, value.value), type);
}

struct HirValue hir_emit_ptr_to_bool(struct HirBuilder *ctx, struct HirValue value)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *from = value.type;
    assert(type_pointer(from));

    struct HirValue zero = hir_emit_zero(module, from);
    return hir_emit_ne(ctx, value, zero);
}

struct HirValue hir_emit_int_to_bool(struct HirBuilder *ctx, struct HirValue value)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *from = value.type;
    assert(type_integer(from));

    struct MirInst *inst = mir_emit_inst(value.value);
    if (inst && inst->kind == MIR_INST_UEXTEND) {
        struct MirValue *operand = mir_get_operand(inst, 0);
        if (operand->type == mir_type_i1()) {
            if (value.value->num_uses == 0) {
                mir_builder_unlink(&ctx->builder, ctx->builder.current, inst);
            }

            return hir_value(operand, hir_type_bool());
        }
    }

    struct HirValue zero = hir_emit_zero(module, from);
    return hir_emit_ne(ctx, value, zero);
}

struct HirValue hir_emit_float_to_bool(struct HirBuilder *ctx, struct HirValue value)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *from = value.type;
    assert(type_floating(from));

    struct HirValue zero = hir_emit_zero(module, from);
    return hir_emit_ne(ctx, value, zero);
}

struct HirValue hir_emit_bool_to_int(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *from = value.type;
    assert(type_bool(from) && type_integer(type));

    struct MirType *mir_type = hir_type_convert(module, type);
    return hir_value(mir_emit_uextend(&ctx->builder, value.value, mir_type), type);
}

struct HirValue hir_emit_bool_to_float(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *from = value.type;
    assert(type_bool(from) && type_floating(type));

    struct MirType *mir_type = hir_type_convert(module, type);
    return hir_value(mir_emit_fcvt_from_uint(&ctx->builder, value.value, mir_type), type);
}

struct HirValue hir_emit_bitcast(struct HirBuilder *ctx, struct HirValue value, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    struct HirType *from = value.type;
    assert(!type_bool(from) && !type_bool(type));

    return hir_value(mir_emit_bitcast(&ctx->builder, value.value, hir_type_convert(module, type)), type);
}

struct HirValue hir_emit_select(struct HirBuilder *ctx, struct HirValue cond, struct HirValue then_value,
                                struct HirValue else_value)
{
    return hir_value(mir_emit_select(&ctx->builder, cond.value, then_value.value, else_value.value), then_value.type);
}

static struct FunctionInfo *function_call_info(struct HirModule *ctx, struct HirFunctionType *type,
                                               struct HirValue args[], size_t num_args)
{
    struct HirType **types = arena_bump(&ctx->arena, num_args * sizeof(*types));
    for (size_t i = 0; i < num_args; i++) {
        types[i] = i < type->count ? type->params[i] : args[i].type;
    }

    return abi_function_info(ctx, type->result, types, num_args, type->count);
}

static size_t call_argument(struct HirBuilder *ctx, struct MirValue *result[], struct HirValue value, bool hasLV,
                            struct ArgEntry *entry)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue addr = hir_value(value.value, hir_type_pointer(module, value.type));

    if (type_aggregate(value.type)) {
        struct MirInst *load = mir_emit_inst(value.value);
        assert(load->kind == MIR_INST_LOAD && value.value->num_uses == 0);
        addr.value = mir_get_operand(load, 0);
        mir_builder_unlink(&ctx->builder, ctx->builder.current, load);
    }

    struct ArgInfo *abi = &entry->info;
    struct HirRecordType *expansion = argument_expansion(entry);

    if (expansion != nullptr) {
        size_t index = 0;
        struct MirType *mir_type = hir_type_convert(module, &expansion->type);
        auto struct_ty = container_of(mir_type, struct MirStructType, type);

        struct HirFieldInfo *it;
        list_for_each_entry (it, &expansion->fields, node) {
            struct MirValue *indices[] = {
                mir_emit_integer(&module->module, mir_type_i32(), u64_to_mpi(0)),
                mir_emit_integer(&module->module, mir_type_i32(), u64_to_mpi(index)),
            };
            struct MirValue *inst = mir_emit_getelementptr_nuw(&ctx->builder, &struct_ty->type, addr.value, indices, 2);

            struct HirValue addr = hir_value(inst, hir_type_pointer(module, it->type));
            result[index++] = emit_load(ctx, emit_addr_offset(ctx, addr, abi->offset), it->type).value;
        }

        return index;
    }

    switch (abi->kind) {
    case Direct:
        if (abi->coercion == nullptr || abi->coercion == entry->type) {
            result[0] = type_aggregate(value.type) ? hir_emit_load(ctx, addr).value : value.value;
        } else {
            result[0] = emit_coerced_load(ctx, addr, entry).value;
        }
        return 1;

    case Extend:
        result[0] = value.value;
        return 1;

    case Indirect: {
        if (type_aggregate(value.type)) {
            if (!hasLV || abi->IndirectByVal) {
                result[0] = addr.value;
                return 1;
            }

            struct HirValue dst = hir_emit_alloca(ctx, value.type);
            struct HirValue len = hir_emit_integer(module, hir_type_i64(), u64_to_mpi(type_sizeof(value.type)));
            hir_emit_memcpy(ctx, dst, addr, len);
            result[0] = dst.value;
            return 1;
        }

        struct HirValue dst = hir_emit_alloca(ctx, value.type);
        hir_emit_store(ctx, dst, value);
        result[0] = dst.value;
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
    struct MirValue **new = arena_bump(&module->arena, num_params * sizeof(*new));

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

    assert(type_pointer(callee.type));
    auto pointer_ty = container_of(callee.type, struct HirPointerType, type);

    assert(type_function(pointer_ty->pointee));
    auto function_ty = container_of(pointer_ty->pointee, struct HirFunctionType, type);

    if (!ctx->builder.current)
        return hir_value(nullptr, function_ty->result);

    struct FunctionInfo *info = function_call_info(module, function_ty, args, count);
    if (callee.value->type->kind == MIR_TYPE_PTR) {
        struct MirFunctionType *type = function_type_convert(module, function_ty, info);
        callee.value = mir_emit_bitcast(&ctx->builder, callee.value, &type->type);
    }

    assert(callee.value->type->kind == MIR_TYPE_FUNCTION);
    auto mir_type = container_of(callee.value->type, struct MirFunctionType, type);

    size_t num_varargs = 0;
    for (size_t i = info->num_required; i < info->num_args; i++)
        num_varargs += argument_num_params(&info->args[i]);

    struct MirValue *sret = nullptr;
    if (type_aggregate(function_ty->result) && info->result.info.kind == Indirect)
        sret = hir_emit_alloca(ctx, function_ty->result).value;

    if (type_aggregate(function_ty->result) && info->result.info.kind == Ignore)
        hir_emit_alloca(ctx, function_ty->result);

    size_t num_call_args = mir_type->count + num_varargs;
    struct MirValue **call_args = call_arguments(ctx, info, num_call_args, args, hasLV, sret);

    size_t index = 0;
    struct MirAbiType *varargs = arena_bump(&module->arena, num_varargs * sizeof *varargs);

    for (size_t i = info->num_required; i < info->num_args; i++)
        index += argument_types(module, &info->args[i], varargs + index);

    struct MirValue *inst = mir_emit_call(&ctx->builder, callee.value, call_args, num_call_args, varargs);
    return hir_value(inst, function_ty->result);
}

struct MirInst *hir_emit_assume(struct HirBuilder *ctx, struct HirValue cond)
{
    return mir_emit_assume(&ctx->builder, cond.value);
}

struct MirInst *hir_emit_assume_aligned(struct HirBuilder *ctx, struct HirValue addr, struct mpi alignment,
                                        struct HirValue offset)
{
    return mir_emit_assume_aligned(&ctx->builder, addr.value, alignment, offset.value);
}

struct MirInst *hir_emit_assume_separate_storage(struct HirBuilder *ctx, struct HirValue addr1, struct HirValue addr2)
{
    return mir_emit_assume_separate_storage(&ctx->builder, addr1.value, addr2.value);
}

struct HirValue hir_emit_phi(struct HirBuilder *ctx, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct MirValue *inst = mir_emit_phi(&ctx->builder, hir_type_convert(module, type));
    return hir_value(inst, type);
}

void hir_phi_add_incoming(struct HirBuilder *ctx, struct HirValue phi, struct MirBlock *block, struct HirValue value)
{
    mir_phi_add_incoming(&ctx->builder, phi.value, block, value.value);
}

struct MirInst *hir_emit_br(struct HirBuilder *ctx, struct MirBlock *block)
{
    if (block_terminated(ctx))
        return nullptr;

    return mir_emit_br(&ctx->builder, block);
}

struct MirInst *hir_emit_brif(struct HirBuilder *ctx, struct HirValue cond, struct MirBlock *then_block,
                              struct MirBlock *else_block)
{
    if (block_terminated(ctx))
        return nullptr;

    return mir_emit_brif(&ctx->builder, cond.value, then_block, else_block);
}

struct MirInst *hir_emit_switch(struct HirBuilder *ctx, struct HirValue cond, struct MirBlock *else_block)
{
    if (block_terminated(ctx))
        return nullptr;

    return mir_emit_switch(&ctx->builder, cond.value, else_block);
}

void hir_switch_add_case(struct HirBuilder *ctx, struct SwitchInst *inst, struct mpi value, struct MirBlock *block)
{
    mir_switch_add_case(&ctx->builder, inst, value, block);
}

struct MirInst *hir_emit_return(struct HirBuilder *ctx, struct HirValue value)
{
    if (value.value != nullptr) {
        struct HirValue result = ctx->function->result;
        assert(type_pointer(result.type));

        auto type = container_of(result.type, struct HirPointerType, type);
        mir_emit_store(&ctx->builder, result.value, value.value, type->pointee->alignment);
    }

    return hir_emit_br(ctx, ctx->function->bb_return);
}
