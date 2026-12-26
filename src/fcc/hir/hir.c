#include "hir.h"

#include "mps.h"
#include "printf.h"
#include "report.h"
#include "target.h"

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
    ctx->target = target;
    hash_init(ctx->symbols);
    arena_init(&ctx->arena);
    INIT_LIST_HEAD(&ctx->globals);
    INIT_LIST_HEAD(&ctx->functions);
}

void hir_module_dispose(struct HirModule *ctx)
{
    arena_dispose(&ctx->arena);
}

u64 hir_type_sizeof(struct HirType *type)
{
    return ALIGN(DIV_ROUND_UP(type->size, 8), type->alignment);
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

static bool hir_type_is_integral(struct HirType *type)
{
    struct HirType *lane = hir_type_scalar(type);
    return hir_type_is_integer(lane) || (hir_type_is_vector(type) && hir_type_is_bool(lane));
}

static bool hir_type_is_object(struct HirType *type)
{
    return !hir_type_is_void(type) && !hir_type_is_function(type);
}

static bool hir_type_is_struct(struct HirType *type)
{
    return hir_type_is_record(type) && !container_of(type, struct HirRecordType, type)->IsUnion;
}

static bool hir_type_is_int_complex(struct HirType *type)
{
    return hir_type_is_complex(type) && hir_type_is_integer(container_of(type, struct HirComplexType, type)->elem);
}

static bool hir_type_is_float_complex(struct HirType *type)
{
    return hir_type_is_complex(type) && hir_type_is_floating(container_of(type, struct HirComplexType, type)->elem);
}

static bool hir_type_equal(struct HirType *a, struct HirType *b)
{
    if (a == b)
        return true;

    if (a->kind != b->kind)
        return false;

    switch (a->kind) {
    case HIR_TYPE_INTEGER: {
        auto t1 = container_of(a, struct HirIntegerType, type);
        auto t2 = container_of(b, struct HirIntegerType, type);
        return t1->size == t2->size && t1->IsSigned == t2->IsSigned;
    }

    case HIR_TYPE_COMPLEX: {
        auto t1 = container_of(a, struct HirComplexType, type);
        auto t2 = container_of(b, struct HirComplexType, type);
        return hir_type_equal(t1->elem, t2->elem);
    }

    case HIR_TYPE_ARRAY: {
        auto t1 = container_of(a, struct HirArrayType, type);
        auto t2 = container_of(b, struct HirArrayType, type);
        return t1->count == t2->count && hir_type_equal(t1->elem, t2->elem);
    }

    case HIR_TYPE_VECTOR: {
        auto t1 = container_of(a, struct HirVectorType, type);
        auto t2 = container_of(b, struct HirVectorType, type);
        return t1->count == t2->count && hir_type_equal(t1->elem, t2->elem);
    }

    case HIR_TYPE_RECORD: {
        auto t1 = container_of(a, struct HirRecordType, type);
        auto t2 = container_of(b, struct HirRecordType, type);

        size_t count = list_count_nodes(&t1->fields);
        if (t1->IsUnion != t2->IsUnion || t1->size != t2->size || count != list_count_nodes(&t2->fields))
            return false;

        auto other = list_first_entry(&t2->fields, struct HirFieldInfo, node);

        struct HirFieldInfo *it;
        list_for_each_entry (it, &t1->fields, node) {
            if (it->offset != other->offset || it->size != other->size || it->IsBitField != other->IsBitField)
                return false;

            if (!hir_type_equal(it->type, other->type))
                return false;

            other = list_next_entry(other, node);
        }

        return true;
    }

    case HIR_TYPE_FUNCTION: {
        auto t1 = container_of(a, struct HirFunctionType, type);
        auto t2 = container_of(b, struct HirFunctionType, type);

        if (t1->variadic != t2->variadic || t1->count != t2->count || !hir_type_equal(t1->result, t2->result))
            return false;

        for (size_t i = 0; i < t1->count; i++) {
            if (!hir_type_equal(t1->params[i], t2->params[i]))
                return false;
        }

        return true;
    }

    default:
        return true;
    }
}

static struct BitFieldInfo *hir_union_bitfield(struct HirModule *ctx, struct HirRecordType *type,
                                               struct HirFieldInfo *field)
{
    u64 size = ALIGN(field->size, 8);
    struct HirType *storage = hir_type_integer(ctx, size, type->alignment, false, hir_type_signed(field->type));

    struct BitFieldInfo *new = arena_bump(&ctx->arena, sizeof *new);
    new->size = field->size;
    new->offset = 0;
    new->type = field->type;
    new->storage = storage;

    return new;
}

static bool hir_bitfield_nonzero(struct HirFieldInfo *field)
{
    return field->IsBitField && field->size != 0;
}

struct BitFieldStorage hir_bitfield_storage(struct HirRecordType *type, struct HirFieldInfo *field)
{
    u64 lo = field->offset;

    struct HirFieldInfo *it = field;
    list_for_each_entry_continue_reverse (it, &type->fields, node) {
        if (!hir_bitfield_nonzero(it) || it->size + it->offset != lo)
            break;

        lo = it->offset;
    }

    lo = ALIGN_DOWN(lo, 8);

    u64 hi = field->size + field->offset;
    u64 boundary = hir_type_sizeof(&type->type) * 8;

    it = field;
    list_for_each_entry_continue (it, &type->fields, node) {
        if (!hir_bitfield_nonzero(it) || it->offset != hi) {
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
    struct BitFieldStorage layout = hir_bitfield_storage(record, field);
    u64 offset = layout.offset / 8;

    u64 alignment = record->alignment;
    if (offset > 0) {
        alignment = min(alignment, offset & -offset);
    }

    struct HirType *storage = hir_type_integer(ctx, layout.size, alignment, false, hir_type_signed(field->type));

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

    struct HirFieldInfo *field = hir_type_field_at(record, index);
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
    struct target *target = ctx->target;
    u64 bits = hir_type_is_bool(elem) ? max(count, u32(8)) : hir_type_sizeof(elem) * 8 * count;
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

static void hir_value_init(struct HirValue *new, enum HirValueKind kind, struct HirType *type)
{
    new->kind = kind;
    new->type = type;
    new->num_uses = 0;
}

static struct HirValue *hir_value_new(struct HirModule *ctx, enum HirValueKind kind, struct HirType *type)
{
    struct HirValue *new = arena_bump(&ctx->arena, sizeof *new);
    hir_value_init(new, kind, type);
    return new;
}

static bool hir_value_is_constant(struct HirValue *value)
{
    if (value->kind == HIR_VALUE_COMPLEX) {
        auto complex = container_of(value, struct HirComplexValue, value);
        return hir_value_is_constant(complex->real) && hir_value_is_constant(complex->imag);
    }

    return value->kind != HIR_VALUE_RESULT && value->kind != HIR_VALUE_INST;
}

struct HirValue *hir_emit_zero(struct HirModule *ctx, struct HirType *type)
{
    if (!hir_type_is_object(type))
        report_fatal_error("HIR 'zero' requires an object type");

    if (hir_type_is_pointer(type))
        return hir_emit_pointer(ctx, type, u64_to_mpi(0));

    if (hir_type_is_bool_or_integer(type))
        return hir_emit_integer(ctx, type, mpi_umin_new(type->size));

    if (hir_type_is_floating(type))
        return hir_emit_float(ctx, type, f64_to_mpf(0.0, mpf_f64));

    if (hir_type_is_complex(type)) {
        auto complex = container_of(type, struct HirComplexType, type);
        struct HirValue *zero = hir_emit_zero(ctx, complex->elem);
        return hir_emit_complex(ctx, zero, zero);
    }

    return hir_value_new(ctx, HIR_VALUE_ZERO, type);
}

struct HirValue *hir_emit_undef(struct HirModule *ctx, struct HirType *type)
{
    if (!hir_type_is_object(type))
        report_fatal_error("HIR 'undef' requires an object type");

    return hir_value_new(ctx, HIR_VALUE_UNDEF, type);
}

struct HirValue *hir_emit_poison(struct HirModule *ctx, struct HirType *type)
{
    if (!hir_type_is_object(type))
        report_fatal_error("HIR 'poison' requires an object type");

    return hir_value_new(ctx, HIR_VALUE_POISON, type);
}

struct HirValue *hir_emit_bool(struct HirModule *ctx, bool value)
{
    return hir_emit_integer(ctx, hir_type_bool(), mpi_new(1, value, 0));
}

struct HirValue *hir_emit_pointer(struct HirModule *ctx, struct HirType *type, struct mpi value)
{
    if (!hir_type_is_pointer(type))
        report_fatal_error("HIR 'pointer' requires a pointer type");

    struct HirIntegerValue *new = arena_bump(&ctx->arena, sizeof *new);
    hir_value_init(&new->value, HIR_VALUE_INTEGER, type);
    new->number = value;
    return &new->value;
}

struct HirValue *hir_emit_integer(struct HirModule *ctx, struct HirType *type, struct mpi value)
{
    if (!hir_type_is_bool_or_integer(type))
        report_fatal_error("HIR 'integer' requires a bool or scalar integer type");

    struct HirIntegerValue *new = arena_bump(&ctx->arena, sizeof *new);
    hir_value_init(&new->value, HIR_VALUE_INTEGER, type);
    new->number = value;
    return &new->value;
}

static struct mpf_type hir_float_semantics(struct HirType *type)
{
    switch (type->kind) {
    case HIR_TYPE_F16:
        return mpf_f16;
    case HIR_TYPE_F32:
        return mpf_f32;
    case HIR_TYPE_F64:
        return mpf_f64;
    case HIR_TYPE_F80:
        return mpf_f80;
    case HIR_TYPE_F128:
        return mpf_f128;
    default:
        unreachable();
    }
}

struct HirValue *hir_emit_float(struct HirModule *ctx, struct HirType *type, struct mpf value)
{
    if (!hir_type_is_floating(type))
        report_fatal_error("HIR 'float' requires a scalar floating-point type");

    struct HirFloatValue *new = arena_bump(&ctx->arena, sizeof *new);
    hir_value_init(&new->value, HIR_VALUE_FLOAT, type);
    new->number = mpf_convert(value, hir_float_semantics(type));
    return &new->value;
}

struct HirValue *hir_emit_complex(struct HirModule *ctx, struct HirValue *real, struct HirValue *imag)
{
    if (!hir_type_is_integer(real->type) && !hir_type_is_floating(real->type))
        report_fatal_error("HIR 'complex' requires integer or floating-point parts");

    if (!hir_type_equal(real->type, imag->type))
        report_fatal_error("HIR 'complex' requires parts of the same type");

    struct HirComplexValue *new = arena_bump(&ctx->arena, sizeof *new);
    hir_value_init(&new->value, HIR_VALUE_COMPLEX, hir_type_complex(ctx, real->type));
    new->real = real;
    new->imag = imag;
    return &new->value;
}

struct HirValue *hir_emit_array(struct HirModule *ctx, struct HirType *type, struct HirValue *elems[], size_t count)
{
    if (!hir_type_is_array(type))
        report_fatal_error("HIR 'array' requires an array type");

    auto array = container_of(type, struct HirArrayType, type);
    if (count > array->count)
        report_fatal_error("HIR 'array' requires no more elements than the array type");

    for (size_t i = 0; i < count; i++) {
        if (!hir_value_is_constant(elems[i]) || !hir_type_equal(elems[i]->type, array->elem))
            report_fatal_error("HIR 'array' requires constants of the array element type");
    }

    struct HirArrayValue *new = arena_bump(&ctx->arena, struct_size(new, elems, count));
    hir_value_init(&new->value, HIR_VALUE_ARRAY, type);
    new->count = count;
    memcpy(new->elems, elems, count * sizeof(struct HirValue *));
    return &new->value;
}

static bool hir_member_accepts(struct HirType *member, struct HirType *type)
{
    if (!hir_type_is_array(member) || !hir_type_is_array(type))
        return hir_type_equal(member, type);

    auto t1 = container_of(member, struct HirArrayType, type);
    auto t2 = container_of(type, struct HirArrayType, type);
    return (t1->count == 0 || t1->count == t2->count) && hir_type_equal(t1->elem, t2->elem);
}

struct HirValue *hir_emit_union(struct HirModule *ctx, struct HirType *type, struct HirValue *value)
{
    if (!hir_type_is_record(type) || hir_type_is_struct(type))
        report_fatal_error("HIR 'union' requires a union type");

    auto record = container_of(type, struct HirRecordType, type);
    bool has_member = false;

    struct HirFieldInfo *it;
    list_for_each_entry (it, &record->fields, node) {
        if (hir_member_accepts(it->type, value->type)) {
            has_member = true;
            break;
        }
    }

    if (!hir_value_is_constant(value) || !has_member)
        report_fatal_error("HIR 'union' requires a constant of a member type");

    struct HirUnionValue *new = arena_bump(&ctx->arena, sizeof *new);
    hir_value_init(&new->value, HIR_VALUE_UNION, type);
    new->member = value;
    return &new->value;
}

struct HirValue *hir_emit_struct(struct HirModule *ctx, struct HirType *type, struct HirValue *fields[])
{
    if (!hir_type_is_struct(type))
        report_fatal_error("HIR 'struct' requires a struct type");

    auto record = container_of(type, struct HirRecordType, type);
    size_t count = 0;

    struct HirFieldInfo *it;
    list_for_each_entry (it, &record->fields, node) {
        struct HirValue *field = fields[count++];
        if (!hir_value_is_constant(field) || !hir_member_accepts(it->type, field->type))
            report_fatal_error("HIR 'struct' requires constants of the field types");
    }

    struct HirStructValue *new = arena_bump(&ctx->arena, struct_size(new, fields, count));
    hir_value_init(&new->value, HIR_VALUE_STRUCT, type);
    memcpy(new->fields, fields, count * sizeof(struct HirValue *));
    return &new->value;
}

struct HirValue *hir_emit_vector(struct HirModule *ctx, struct HirType *type, struct HirValue *elems[])
{
    if (!hir_type_is_vector(type))
        report_fatal_error("HIR 'vector' requires a vector type");

    auto vector = container_of(type, struct HirVectorType, type);
    for (u32 i = 0; i < vector->count; i++) {
        if (!hir_value_is_constant(elems[i]) || !hir_type_equal(elems[i]->type, vector->elem))
            report_fatal_error("HIR 'vector' requires constants of the vector element type");
    }

    struct HirVectorValue *new = arena_bump(&ctx->arena, struct_size(new, elems, vector->count));
    hir_value_init(&new->value, HIR_VALUE_VECTOR, type);
    memcpy(new->elems, elems, vector->count * sizeof(struct HirValue *));
    return &new->value;
}

struct HirValue *hir_emit_global(struct HirModule *ctx, struct HirGlobal *global, s64 offset)
{
    struct HirGlobalValue *new = arena_bump(&ctx->arena, sizeof *new);
    hir_value_init(&new->value, HIR_VALUE_GLOBAL, hir_type_pointer(ctx, global->type));
    new->offset = offset;
    new->global = global;
    return &new->value;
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

struct HirGlobal *hir_module_global(struct HirModule *ctx, const char *name, struct HirType *type,
                                    struct HirValue *init, enum HirLinkageKind linkage, bool constant, bool mangling)
{
    if (init && !hir_value_is_constant(init))
        report_fatal_error("HIR 'global' requires a constant initializer");

    struct HirGlobal *new = arena_bump(&ctx->arena, sizeof *new);
    new->init = init;
    new->type = type;
    new->linkage = linkage;
    new->constant = constant;
    new->mangling = mangling;

    if (linkage == HIR_LINKAGE_LOCAL) {
        new->name = hir_unique_symbol(ctx, name);
    } else {
        new->name = arena_strdup(&ctx->arena, name);
    }

    list_add_tail(&new->node, &ctx->globals);
    return new;
}

struct HirValue *hir_emit_function(struct HirModule *ctx, struct HirFunction *function)
{
    struct HirFunctionValue *new = arena_bump(&ctx->arena, sizeof *new);
    hir_value_init(&new->value, HIR_VALUE_FUNCTION, hir_type_pointer(ctx, &function->type->type));
    new->function = function;
    return &new->value;
}

struct HirFunction *hir_module_function(struct HirModule *ctx, struct HirFunctionType *type, const char *name,
                                        enum HirLinkageKind linkage, bool always_inline, bool mangling)
{
    struct HirFunction *new = arena_bump(&ctx->arena, sizeof *new);
    new->type = type;
    new->result = nullptr;
    new->linkage = linkage;
    new->mangling = mangling;
    new->always_inline = always_inline;
    new->name = arena_strdup(&ctx->arena, name);
    INIT_LIST_HEAD(&new->blocks);
    list_add_tail(&new->node, &ctx->functions);
    return new;
}

void hir_builder_init(struct HirBuilder *ctx, struct HirModule *module, struct HirFunction *function)
{
    ctx->module = module;
    ctx->function = function;
    ctx->current = hir_block_new(ctx);
    list_add_tail(&ctx->current->node, &function->blocks);

    struct HirType *type = function->type->result;
    if (!hir_type_is_void(type)) {
        function->result = hir_value_new(module, HIR_VALUE_RESULT, hir_type_pointer(module, type));
    }
}

struct HirBlock *hir_block_new(struct HirBuilder *ctx)
{
    struct HirBlock *new = arena_bump(&ctx->module->arena, sizeof *new);
    INIT_LIST_HEAD(&new->insts);
    INIT_LIST_HEAD(&new->preds);
    return new;
}

void hir_builder_append(struct HirBuilder *ctx, struct HirBlock *block)
{
    if (list_empty(&block->preds))
        return;

    if (ctx->current)
        report_fatal_error("HIR block must end with a terminator");

    ctx->current = block;
    list_add_tail(&block->node, &ctx->function->blocks);
}

struct HirInst *hir_value_inst(struct HirValue *value)
{
    if (value->kind != HIR_VALUE_INST)
        return nullptr;

    return container_of(value, struct HirInstValue, value)->inst;
}

void hir_value_erase(struct HirValue *value)
{
    struct HirInst *inst = hir_value_inst(value);
    if (!inst || value->num_uses != 0)
        report_fatal_error("HIR 'value_erase' requires an unused instruction result");

    struct HirValue *operands[2];
    size_t count = 0;

    switch (inst->kind) {
    case HIR_INST_MINUS: {
        auto derived = container_of(inst, struct HirUnaryInst, inst);
        operands[count++] = derived->value;
        break;
    }

    case HIR_INST_MUL: {
        auto derived = container_of(inst, struct HirBinaryInst, inst);
        operands[count++] = derived->lhs;
        operands[count++] = derived->rhs;
        break;
    }

    default:
        report_fatal_error("HIR 'value_erase' requires the result of 'mul' or 'minus'");
    }

    for (size_t i = 0; i < count; i++) {
        if (operands[i]->kind == HIR_VALUE_COMPLEX) {
            auto complex = container_of(operands[i], struct HirComplexValue, value);
            complex->real->num_uses--;
            complex->imag->num_uses--;
        }

        operands[i]->num_uses--;
    }

    list_del(&inst->node);
}

void hir_set_ordering(struct HirInst *inst, enum HirAtomicOrdering ordering)
{
    if (!inst)
        return;

    switch (inst->kind) {
    case HIR_INST_LOAD:
        if (ordering == HIR_ATOMIC_RELEASE || ordering == HIR_ATOMIC_ACQ_REL)
            report_fatal_error("HIR 'load' requires a relaxed, acquire or seq_cst ordering");

        break;

    case HIR_INST_STORE:
        if (ordering == HIR_ATOMIC_ACQUIRE || ordering == HIR_ATOMIC_ACQ_REL)
            report_fatal_error("HIR 'store' requires a relaxed, release or seq_cst ordering");

        break;

    default:
        report_fatal_error("HIR 'set_ordering' requires a load or store");
    }

    inst->ordering = ordering;
}

static bool block_terminated(struct HirBuilder *ctx)
{
    return !ctx->current;
}

static void hir_inst_init(struct HirInst *new, enum HirInstKind kind, struct list_head *next)
{
    new->kind = kind;
    new->result = nullptr;
    new->ordering = HIR_ATOMIC_NONE;
    list_add_tail(&new->node, next);
}

static void hir_emit_use(struct HirValue **dest, struct HirValue *value)
{
    *dest = value;
    if (!value)
        return;

    if (value->kind == HIR_VALUE_COMPLEX) {
        auto complex = container_of(value, struct HirComplexValue, value);
        complex->real->num_uses++;
        complex->imag->num_uses++;
    }

    value->num_uses++;
}

static struct HirValue *hir_inst_value(struct HirModule *ctx, struct HirInst *inst, struct HirType *type)
{
    struct HirInstValue *new = arena_bump(&ctx->arena, sizeof *new);
    hir_value_init(&new->value, HIR_VALUE_INST, type);
    new->inst = inst;
    return &new->value;
}

static struct HirValue *hir_emit_new(struct HirModule *ctx, struct HirInst *inst, struct HirType *type)
{
    inst->result = hir_inst_value(ctx, inst, type);
    return inst->result;
}

struct HirValue **hir_function_params(struct HirBuilder *ctx)
{
    struct HirModule *module = ctx->module;
    struct HirFunctionType *type = ctx->function->type;

    struct HirParamsInst *new = arena_bump(&module->arena, struct_size(new, params, type->count));
    hir_inst_init(&new->inst, HIR_INST_PARAMS, &ctx->current->insts);

    for (size_t i = 0; i < type->count; i++) {
        struct HirType *pointer = hir_type_pointer(module, type->params[i]);
        new->params[i] = hir_inst_value(module, &new->inst, pointer);
    }

    return new->params;
}

struct HirValue *hir_function_result(struct HirBuilder *ctx)
{
    return ctx->function->result;
}

static struct HirValue *hir_unary(struct HirBuilder *ctx, enum HirInstKind kind, struct HirType *type,
                                  struct HirValue *value)
{
    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, type);

    struct HirUnaryInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, kind, &ctx->current->insts);
    hir_emit_use(&new->value, value);
    return hir_emit_new(ctx->module, &new->inst, type);
}

struct HirValue *hir_emit_acos(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'acos' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_ACOS, value->type, value);
}

struct HirValue *hir_emit_asin(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'asin' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_ASIN, value->type, value);
}

static struct HirValue *hir_binary(struct HirBuilder *ctx, enum HirInstKind kind, struct HirType *type,
                                   struct HirValue *lhs, struct HirValue *rhs)
{
    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, type);

    struct HirBinaryInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, kind, &ctx->current->insts);
    hir_emit_use(&new->lhs, lhs);
    hir_emit_use(&new->rhs, rhs);
    return hir_emit_new(ctx->module, &new->inst, type);
}

struct HirValue *hir_emit_atan2(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    struct HirType *lane = hir_type_scalar(lhs->type);
    if (!hir_type_is_floating(lane) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'atan2' requires floating-point or floating-point vector operands of the same type");

    return hir_binary(ctx, HIR_INST_ATAN2, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_atan(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'atan' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_ATAN, value->type, value);
}

struct HirValue *hir_emit_abs(struct HirBuilder *ctx, struct HirValue *value, bool poison)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_integer(lane))
        report_fatal_error("HIR 'abs' requires an integer or integer vector operand");

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, value->type);

    struct HirAbsInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_ABS, &ctx->current->insts);
    new->poison = poison;
    hir_emit_use(&new->value, value);
    return hir_emit_new(ctx->module, &new->inst, value->type);
}

struct HirValue *hir_emit_alloca(struct HirBuilder *ctx, struct HirType *type)
{
    if (!hir_type_is_object(type))
        report_fatal_error("HIR 'alloca' requires an object type");

    auto block = list_last_entry(&ctx->function->blocks, struct HirBlock, node);
    struct list_head *next = block_terminated(ctx) ? block->insts.prev : &block->insts;

    struct HirInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(new, HIR_INST_ALLOCA, next);
    return hir_emit_new(ctx->module, new, hir_type_pointer(ctx->module, type));
}

struct HirValue *hir_emit_alloca_dynamic(struct HirBuilder *ctx, struct HirType *type, struct HirValue *count,
                                         u64 alignment)
{
    if (!hir_type_is_object(type))
        report_fatal_error("HIR 'alloca_dynamic' requires an object type");

    if (!hir_type_equal(count->type, hir_type_u64()))
        report_fatal_error("HIR 'alloca_dynamic' requires a u64 count");

    struct HirType *pointer = hir_type_pointer(ctx->module, type);
    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, pointer);

    struct HirAllocaDynamicInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_ALLOCA_DYNAMIC, &ctx->current->insts);
    new->alignment = alignment;
    hir_emit_use(&new->count, count);
    return hir_emit_new(ctx->module, &new->inst, pointer);
}

struct HirInst *hir_emit_assume_aligned(struct HirBuilder *ctx, struct HirValue *addr, struct mpi alignment,
                                        struct HirValue *offset)
{
    if (!hir_type_is_pointer(addr->type))
        report_fatal_error("HIR 'assume_aligned' requires a pointer");

    if (offset && (!hir_type_is_integer(offset->type) || offset->type->size != 64))
        report_fatal_error("HIR 'assume_aligned' requires a 64-bit integer offset");

    if (block_terminated(ctx))
        return nullptr;

    struct HirAssumeAlignedInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_ASSUME_ALIGNED, &ctx->current->insts);
    new->alignment = alignment;
    hir_emit_use(&new->addr, addr);
    hir_emit_use(&new->offset, offset);
    return &new->inst;
}

struct HirInst *hir_emit_assume(struct HirBuilder *ctx, struct HirValue *cond)
{
    if (!hir_type_is_bool(cond->type))
        report_fatal_error("HIR 'assume' requires a bool condition");

    if (block_terminated(ctx))
        return nullptr;

    struct HirAssumeInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_ASSUME, &ctx->current->insts);
    hir_emit_use(&new->cond, cond);
    return &new->inst;
}

struct HirInst *hir_emit_assume_separate_storage(struct HirBuilder *ctx, struct HirValue *addr1, struct HirValue *addr2)
{
    if (!hir_type_is_pointer(addr1->type) || !hir_type_is_pointer(addr2->type))
        report_fatal_error("HIR 'assume_separate_storage' requires pointer operands");

    if (block_terminated(ctx))
        return nullptr;

    struct HirAssumeSeparateStorageInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_ASSUME_SEPARATE_STORAGE, &ctx->current->insts);
    hir_emit_use(&new->addr1, addr1);
    hir_emit_use(&new->addr2, addr2);
    return &new->inst;
}

struct HirInst *hir_emit_atomic_clear(struct HirBuilder *ctx, struct HirValue *addr, enum HirAtomicOrdering ordering)
{
    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_is_integer(pointee) || pointee->size != 8)
        report_fatal_error("HIR 'atomic_clear' requires a pointer to an 8-bit integer");

    if (block_terminated(ctx))
        return nullptr;

    struct HirAtomicFlagInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_ATOMIC_CLEAR, &ctx->current->insts);
    new->ordering = ordering;
    hir_emit_use(&new->addr, addr);
    return &new->inst;
}

struct HirValue *hir_emit_atomic_cmpxchg(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *expected,
                                         struct HirValue *desired, enum HirAtomicOrdering success_ordering,
                                         enum HirAtomicOrdering failure_ordering, struct HirValue **success)
{
    if (!hir_type_is_integer(expected->type) && !hir_type_is_pointer(expected->type))
        report_fatal_error("HIR 'atomic_cmpxchg' requires a scalar integer or pointer value");

    if (!hir_type_equal(expected->type, desired->type))
        report_fatal_error("HIR 'atomic_cmpxchg' requires values of the same type");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, expected->type))
        report_fatal_error("HIR 'atomic_cmpxchg' requires a pointer to the value type");

    if (block_terminated(ctx)) {
        *success = hir_value_new(ctx->module, HIR_VALUE_POISON, hir_type_bool());
        return hir_value_new(ctx->module, HIR_VALUE_POISON, expected->type);
    }

    struct HirCmpXchgInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_ATOMIC_CMPXCHG, &ctx->current->insts);
    new->ordering = success_ordering;
    new->failure_ordering = failure_ordering;
    hir_emit_use(&new->addr, addr);
    hir_emit_use(&new->expected, expected);
    hir_emit_use(&new->desired, desired);

    new->success = hir_inst_value(ctx->module, &new->inst, hir_type_bool());
    *success = new->success;
    return hir_emit_new(ctx->module, &new->inst, expected->type);
}

struct HirValue *hir_emit_atomic_cmpxchg_weak(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *expected,
                                              struct HirValue *desired, enum HirAtomicOrdering success_ordering,
                                              enum HirAtomicOrdering failure_ordering, struct HirValue **success)
{
    if (!hir_type_is_integer(expected->type) && !hir_type_is_pointer(expected->type))
        report_fatal_error("HIR 'atomic_cmpxchg_weak' requires a scalar integer or pointer value");

    if (!hir_type_equal(expected->type, desired->type))
        report_fatal_error("HIR 'atomic_cmpxchg_weak' requires values of the same type");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, expected->type))
        report_fatal_error("HIR 'atomic_cmpxchg_weak' requires a pointer to the value type");

    if (block_terminated(ctx)) {
        *success = hir_value_new(ctx->module, HIR_VALUE_POISON, hir_type_bool());
        return hir_value_new(ctx->module, HIR_VALUE_POISON, expected->type);
    }

    struct HirCmpXchgInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_ATOMIC_CMPXCHG_WEAK, &ctx->current->insts);
    new->ordering = success_ordering;
    new->failure_ordering = failure_ordering;
    hir_emit_use(&new->addr, addr);
    hir_emit_use(&new->expected, expected);
    hir_emit_use(&new->desired, desired);

    new->success = hir_inst_value(ctx->module, &new->inst, hir_type_bool());
    *success = new->success;
    return hir_emit_new(ctx->module, &new->inst, expected->type);
}

struct HirInst *hir_emit_fence(struct HirBuilder *ctx, enum HirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    struct HirInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(new, HIR_INST_FENCE, &ctx->current->insts);
    new->ordering = ordering;
    return new;
}

struct HirInst *hir_emit_fence_singlethread(struct HirBuilder *ctx, enum HirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return nullptr;

    struct HirInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(new, HIR_INST_FENCE_SINGLETHREAD, &ctx->current->insts);
    new->ordering = ordering;
    return new;
}

static struct HirValue *hir_atomic_rmw(struct HirBuilder *ctx, enum HirInstKind kind, struct HirValue *addr,
                                       struct HirValue *value, enum HirAtomicOrdering ordering)
{
    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, value->type);

    struct HirAtomicRMWInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, kind, &ctx->current->insts);
    new->ordering = ordering;
    hir_emit_use(&new->addr, addr);
    hir_emit_use(&new->value, value);
    return hir_emit_new(ctx->module, &new->inst, value->type);
}

struct HirValue *hir_emit_atomic_fetch_add(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_integer(value->type) && !hir_type_is_floating(value->type))
        report_fatal_error("HIR 'atomic_fetch_add' requires a scalar integer or floating-point value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_fetch_add' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_FETCH_ADD, addr, value, ordering);
}

struct HirValue *hir_emit_atomic_fetch_sub(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_integer(value->type) && !hir_type_is_floating(value->type))
        report_fatal_error("HIR 'atomic_fetch_sub' requires a scalar integer or floating-point value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_fetch_sub' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_FETCH_SUB, addr, value, ordering);
}

struct HirValue *hir_emit_atomic_fetch_and(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_integer(value->type))
        report_fatal_error("HIR 'atomic_fetch_and' requires a scalar integer value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_fetch_and' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_FETCH_AND, addr, value, ordering);
}

struct HirValue *hir_emit_atomic_fetch_xor(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_integer(value->type))
        report_fatal_error("HIR 'atomic_fetch_xor' requires a scalar integer value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_fetch_xor' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_FETCH_XOR, addr, value, ordering);
}

struct HirValue *hir_emit_atomic_fetch_or(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                          enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_integer(value->type))
        report_fatal_error("HIR 'atomic_fetch_or' requires a scalar integer value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_fetch_or' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_FETCH_OR, addr, value, ordering);
}

struct HirValue *hir_emit_atomic_fetch_nand(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                            enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_integer(value->type))
        report_fatal_error("HIR 'atomic_fetch_nand' requires a scalar integer value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_fetch_nand' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_FETCH_NAND, addr, value, ordering);
}

struct HirValue *hir_emit_atomic_fetch_max(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_integer(value->type) && !hir_type_is_floating(value->type))
        report_fatal_error("HIR 'atomic_fetch_max' requires a scalar integer or floating-point value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_fetch_max' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_FETCH_MAX, addr, value, ordering);
}

struct HirValue *hir_emit_atomic_fetch_min(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_integer(value->type) && !hir_type_is_floating(value->type))
        report_fatal_error("HIR 'atomic_fetch_min' requires a scalar integer or floating-point value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_fetch_min' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_FETCH_MIN, addr, value, ordering);
}

struct HirValue *hir_emit_atomic_fetch_fmaximum(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                                enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_floating(value->type))
        report_fatal_error("HIR 'atomic_fetch_fmaximum' requires a scalar floating-point value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_fetch_fmaximum' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_FETCH_FMAXIMUM, addr, value, ordering);
}

struct HirValue *hir_emit_atomic_fetch_fminimum(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                                enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_floating(value->type))
        report_fatal_error("HIR 'atomic_fetch_fminimum' requires a scalar floating-point value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_fetch_fminimum' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_FETCH_FMINIMUM, addr, value, ordering);
}

struct HirValue *hir_emit_atomic_fetch_fmaximum_num(struct HirBuilder *ctx, struct HirValue *addr,
                                                    struct HirValue *value, enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_floating(value->type))
        report_fatal_error("HIR 'atomic_fetch_fmaximum_num' requires a scalar floating-point value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_fetch_fmaximum_num' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_FETCH_FMAXIMUM_NUM, addr, value, ordering);
}

struct HirValue *hir_emit_atomic_fetch_fminimum_num(struct HirBuilder *ctx, struct HirValue *addr,
                                                    struct HirValue *value, enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_floating(value->type))
        report_fatal_error("HIR 'atomic_fetch_fminimum_num' requires a scalar floating-point value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_fetch_fminimum_num' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_FETCH_FMINIMUM_NUM, addr, value, ordering);
}

struct HirValue *hir_emit_atomic_fetch_uinc(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                            enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_integer(value->type))
        report_fatal_error("HIR 'atomic_fetch_uinc' requires a scalar integer value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_fetch_uinc' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_FETCH_UINC, addr, value, ordering);
}

struct HirValue *hir_emit_atomic_fetch_udec(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                            enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_integer(value->type))
        report_fatal_error("HIR 'atomic_fetch_udec' requires a scalar integer value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_fetch_udec' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_FETCH_UDEC, addr, value, ordering);
}

struct HirValue *hir_emit_atomic_add_fetch(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_integer(value->type) && !hir_type_is_floating(value->type))
        report_fatal_error("HIR 'atomic_add_fetch' requires a scalar integer or floating-point value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_add_fetch' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_ADD_FETCH, addr, value, ordering);
}

struct HirValue *hir_emit_atomic_sub_fetch(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_integer(value->type) && !hir_type_is_floating(value->type))
        report_fatal_error("HIR 'atomic_sub_fetch' requires a scalar integer or floating-point value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_sub_fetch' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_SUB_FETCH, addr, value, ordering);
}

struct HirValue *hir_emit_atomic_and_fetch(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_integer(value->type))
        report_fatal_error("HIR 'atomic_and_fetch' requires a scalar integer value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_and_fetch' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_AND_FETCH, addr, value, ordering);
}

struct HirValue *hir_emit_atomic_xor_fetch(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_integer(value->type))
        report_fatal_error("HIR 'atomic_xor_fetch' requires a scalar integer value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_xor_fetch' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_XOR_FETCH, addr, value, ordering);
}

struct HirValue *hir_emit_atomic_or_fetch(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                          enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_integer(value->type))
        report_fatal_error("HIR 'atomic_or_fetch' requires a scalar integer value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_or_fetch' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_OR_FETCH, addr, value, ordering);
}

struct HirValue *hir_emit_atomic_nand_fetch(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                            enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_integer(value->type))
        report_fatal_error("HIR 'atomic_nand_fetch' requires a scalar integer value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_nand_fetch' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_NAND_FETCH, addr, value, ordering);
}

struct HirValue *hir_emit_atomic_max_fetch(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_integer(value->type) && !hir_type_is_floating(value->type))
        report_fatal_error("HIR 'atomic_max_fetch' requires a scalar integer or floating-point value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_max_fetch' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_MAX_FETCH, addr, value, ordering);
}

struct HirValue *hir_emit_atomic_min_fetch(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_integer(value->type) && !hir_type_is_floating(value->type))
        report_fatal_error("HIR 'atomic_min_fetch' requires a scalar integer or floating-point value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_min_fetch' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_MIN_FETCH, addr, value, ordering);
}

struct HirValue *hir_emit_atomic_test_and_set(struct HirBuilder *ctx, struct HirValue *addr,
                                              enum HirAtomicOrdering ordering)
{
    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_is_integer(pointee) || pointee->size != 8)
        report_fatal_error("HIR 'atomic_test_and_set' requires a pointer to an 8-bit integer");

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, hir_type_bool());

    struct HirAtomicFlagInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_ATOMIC_TEST_AND_SET, &ctx->current->insts);
    new->ordering = ordering;
    hir_emit_use(&new->addr, addr);
    return hir_emit_new(ctx->module, &new->inst, hir_type_bool());
}

struct HirValue *hir_emit_atomic_xchg(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                      enum HirAtomicOrdering ordering)
{
    if (!hir_type_is_integer(value->type) && !hir_type_is_floating(value->type) && !hir_type_is_pointer(value->type))
        report_fatal_error("HIR 'atomic_xchg' requires a scalar integer, floating-point or pointer value");

    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'atomic_xchg' requires a pointer to the value type");

    return hir_atomic_rmw(ctx, HIR_INST_ATOMIC_XCHG, addr, value, ordering);
}

static struct mpi hir_integer_resize(struct mpi number, u32 size, bool is_signed)
{
    if (number.size > size)
        return mpi_ireduce(number, size);

    if (number.size < size)
        return is_signed ? mpi_sextend(number, size) : mpi_uextend(number, size);

    return number;
}

static bool hir_parse_integral(struct HirValue *value, struct mpi *number)
{
    if (!hir_type_is_bool_or_integer(value->type) || value->kind != HIR_VALUE_INTEGER)
        return false;

    auto constant = container_of(value, struct HirIntegerValue, value);
    *number = hir_integer_resize(constant->number, value->type->size, false);
    return true;
}

static bool hir_parse_floating(struct HirValue *value, struct mpf *number)
{
    if (value->kind != HIR_VALUE_FLOAT)
        return false;

    *number = container_of(value, struct HirFloatValue, value)->number;
    return true;
}

struct HirValue *hir_emit_mul(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    struct HirType *elem = hir_type_scalar(lhs->type);
    if (!hir_type_is_integer(elem) && !hir_type_is_floating(elem) && !hir_type_is_complex(elem))
        report_fatal_error("HIR 'mul' requires integer, floating-point, vector of those or complex operands");

    if (!hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'mul' requires operands of the same type");

    struct mpi a, b;
    if (hir_parse_integral(lhs, &a) && hir_parse_integral(rhs, &b))
        return hir_emit_integer(ctx->module, lhs->type, mpi_imul(a, b));

    struct mpf x, y;
    if (hir_parse_floating(lhs, &x) && hir_parse_floating(rhs, &y)) {
        // note: an identity operand keeps a signaling NaN, which mpf_mul would quiet.
        struct mpf one = f64_to_mpf(1.0, hir_float_semantics(lhs->type));

        if (mpf_oeq(x, one))
            return rhs;

        if (mpf_oeq(y, one))
            return lhs;

        return hir_emit_float(ctx->module, lhs->type, mpf_mul(x, y));
    }

    return hir_binary(ctx, HIR_INST_MUL, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_div(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    struct HirType *elem = hir_type_scalar(lhs->type);
    if (!hir_type_is_integer(elem) && !hir_type_is_floating(elem) && !hir_type_is_complex(elem))
        report_fatal_error("HIR 'div' requires integer, floating-point, vector of those or complex operands");

    if (!hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'div' requires operands of the same type");

    struct mpi a, b;
    if (hir_parse_integral(lhs, &a) && hir_parse_integral(rhs, &b)) {
        bool sign = hir_type_signed(lhs->type);
        bool overflow = sign && mpi_eq(a, mpi_smin_new(a.size)) && mpi_eq_imm_s(b, -1);

        if (!mpi_usign(b) || overflow)
            return hir_emit_poison(ctx->module, lhs->type);

        struct mpi quotient = sign ? mpi_sdiv(a, b) : mpi_udiv(a, b);
        return hir_emit_integer(ctx->module, lhs->type, quotient);
    }

    struct mpf x, y;
    if (hir_parse_floating(lhs, &x) && hir_parse_floating(rhs, &y)) {
        // note: an identity operand keeps a signaling NaN, which mpf_div would quiet.
        struct mpf one = f64_to_mpf(1.0, hir_float_semantics(lhs->type));

        if (mpf_oeq(y, one))
            return lhs;

        return hir_emit_float(ctx->module, lhs->type, mpf_div(x, y));
    }

    return hir_binary(ctx, HIR_INST_DIV, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_rem(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    struct HirType *elem = hir_type_scalar(lhs->type);
    if (!hir_type_is_integer(elem) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'rem' requires integer or integer vector operands of the same type");

    struct mpi a, b;
    if (hir_parse_integral(lhs, &a) && hir_parse_integral(rhs, &b)) {
        bool sign = hir_type_signed(lhs->type);
        bool overflow = sign && mpi_eq(a, mpi_smin_new(a.size)) && mpi_eq_imm_s(b, -1);

        if (!mpi_usign(b) || overflow)
            return hir_emit_poison(ctx->module, lhs->type);

        struct mpi remainder = sign ? mpi_srem(a, b) : mpi_urem(a, b);
        return hir_emit_integer(ctx->module, lhs->type, remainder);
    }

    return hir_binary(ctx, HIR_INST_REM, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_add(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    struct HirType *lane = hir_type_scalar(lhs->type);
    if (!hir_type_is_bool(lhs->type) && !hir_type_is_integer(lane) && !hir_type_is_floating(lane) &&
        !hir_type_is_complex(lane))
        report_fatal_error(
            "HIR 'add' requires bool, integer, floating-point, integer or floating-point vector or complex operands");

    if (!hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'add' requires operands of the same type");

    struct mpi a, b;
    if (hir_parse_integral(lhs, &a) && hir_parse_integral(rhs, &b))
        return hir_emit_integer(ctx->module, lhs->type, mpi_iadd(a, b));

    struct mpf x, y;
    if (hir_parse_floating(lhs, &x) && hir_parse_floating(rhs, &y)) {
        // note: an identity operand keeps a signaling NaN, which mpf_add would quiet.
        if (mpf_iszero(x) && x.sign)
            return rhs;

        if (mpf_iszero(y) && y.sign)
            return lhs;

        return hir_emit_float(ctx->module, lhs->type, mpf_add(x, y));
    }

    return hir_binary(ctx, HIR_INST_ADD, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_sub(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    struct HirType *lane = hir_type_scalar(lhs->type);
    if (!hir_type_is_integer(lane) && !hir_type_is_floating(lane) && !hir_type_is_complex(lane))
        report_fatal_error("HIR 'sub' requires integer, floating-point, vector of those or complex operands");

    if (!hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'sub' requires operands of the same type");

    struct mpi a, b;
    if (hir_parse_integral(lhs, &a) && hir_parse_integral(rhs, &b))
        return hir_emit_integer(ctx->module, lhs->type, mpi_isub(a, b));

    struct mpf x, y;
    if (hir_parse_floating(lhs, &x) && hir_parse_floating(rhs, &y)) {
        // note: an identity operand keeps a signaling NaN, which mpf_sub would quiet.
        if (mpf_iszero(y) && !y.sign)
            return lhs;

        return hir_emit_float(ctx->module, lhs->type, mpf_sub(x, y));
    }

    return hir_binary(ctx, HIR_INST_SUB, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_and(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    struct HirType *lane = hir_type_scalar(lhs->type);
    if (!hir_type_is_bool_or_integer(lane) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'and' requires bool, integer or vector of those operands of the same type");

    struct mpi a, b;
    if (hir_parse_integral(lhs, &a) && hir_parse_integral(rhs, &b))
        return hir_emit_integer(ctx->module, lhs->type, mpi_band(a, b));

    return hir_binary(ctx, HIR_INST_AND, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_xor(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    struct HirType *lane = hir_type_scalar(lhs->type);
    if (!hir_type_is_bool_or_integer(lane) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'xor' requires bool, integer or vector of those operands of the same type");

    struct mpi a, b;
    if (hir_parse_integral(lhs, &a) && hir_parse_integral(rhs, &b))
        return hir_emit_integer(ctx->module, lhs->type, mpi_bxor(a, b));

    return hir_binary(ctx, HIR_INST_XOR, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_or(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    struct HirType *lane = hir_type_scalar(lhs->type);
    if (!hir_type_is_bool_or_integer(lane) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'or' requires bool, integer or vector of those operands of the same type");

    struct mpi a, b;
    if (hir_parse_integral(lhs, &a) && hir_parse_integral(rhs, &b))
        return hir_emit_integer(ctx->module, lhs->type, mpi_bor(a, b));

    return hir_binary(ctx, HIR_INST_OR, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_max(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    struct HirType *type = hir_type_scalar(lhs->type);
    if (!hir_type_is_integral(lhs->type) && !hir_type_is_floating(type))
        report_fatal_error("HIR 'max' requires integer, floating-point or vector operands");

    if (!hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'max' requires operands of the same type");

    return hir_binary(ctx, HIR_INST_MAX, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_min(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    struct HirType *type = hir_type_scalar(lhs->type);
    if (!hir_type_is_integral(lhs->type) && !hir_type_is_floating(type))
        report_fatal_error("HIR 'min' requires integer, floating-point or vector operands");

    if (!hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'min' requires operands of the same type");

    return hir_binary(ctx, HIR_INST_MIN, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_add_sat(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    if (!hir_type_is_integral(lhs->type) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'add_sat' requires integer, bool vector or integer vector operands of the same type");

    return hir_binary(ctx, HIR_INST_ADD_SAT, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_sub_sat(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    if (!hir_type_is_integral(lhs->type) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'sub_sat' requires integer, bool vector or integer vector operands of the same type");

    return hir_binary(ctx, HIR_INST_SUB_SAT, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_add_overflow(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    if (!hir_type_is_bool_or_integer(lhs->type))
        report_fatal_error("HIR 'add_overflow' requires bool or scalar integer operands");

    if (!hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'add_overflow' requires operands of the same type");

    u64 offset = hir_type_sizeof(lhs->type) * 8;
    u64 size = ALIGN(offset + 8, lhs->type->alignment * 8);

    struct HirType *type = hir_type_struct(ctx->module, size, lhs->type->alignment);
    auto record = container_of(type, struct HirRecordType, type);

    struct HirFieldInfo *result = hir_type_field(ctx->module, lhs->type, 0, 0, false, false);
    list_add_tail(&result->node, &record->fields);

    struct HirFieldInfo *overflow = hir_type_field(ctx->module, hir_type_bool(), 0, offset, false, false);
    list_add_tail(&overflow->node, &record->fields);

    return hir_binary(ctx, HIR_INST_ADD_OVERFLOW, type, lhs, rhs);
}

struct HirValue *hir_emit_sub_overflow(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    if (!hir_type_is_bool_or_integer(lhs->type))
        report_fatal_error("HIR 'sub_overflow' requires bool or scalar integer operands");

    if (!hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'sub_overflow' requires operands of the same type");

    u64 offset = hir_type_sizeof(lhs->type) * 8;
    u64 size = ALIGN(offset + 8, lhs->type->alignment * 8);

    struct HirType *type = hir_type_struct(ctx->module, size, lhs->type->alignment);
    auto record = container_of(type, struct HirRecordType, type);

    struct HirFieldInfo *result = hir_type_field(ctx->module, lhs->type, 0, 0, false, false);
    list_add_tail(&result->node, &record->fields);

    struct HirFieldInfo *overflow = hir_type_field(ctx->module, hir_type_bool(), 0, offset, false, false);
    list_add_tail(&overflow->node, &record->fields);

    return hir_binary(ctx, HIR_INST_SUB_OVERFLOW, type, lhs, rhs);
}

struct HirValue *hir_emit_mul_overflow(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    if (!hir_type_is_bool_or_integer(lhs->type))
        report_fatal_error("HIR 'mul_overflow' requires bool or scalar integer operands");

    if (!hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'mul_overflow' requires operands of the same type");

    u64 offset = hir_type_sizeof(lhs->type) * 8;
    u64 size = ALIGN(offset + 8, lhs->type->alignment * 8);

    struct HirType *type = hir_type_struct(ctx->module, size, lhs->type->alignment);
    auto record = container_of(type, struct HirRecordType, type);

    struct HirFieldInfo *result = hir_type_field(ctx->module, lhs->type, 0, 0, false, false);
    list_add_tail(&result->node, &record->fields);

    struct HirFieldInfo *overflow = hir_type_field(ctx->module, hir_type_bool(), 0, offset, false, false);
    list_add_tail(&overflow->node, &record->fields);

    return hir_binary(ctx, HIR_INST_MUL_OVERFLOW, type, lhs, rhs);
}

struct HirValue *hir_emit_clrsb(struct HirBuilder *ctx, struct HirValue *value)
{
    if (!hir_type_signed(value->type))
        report_fatal_error("HIR 'clrsb' requires a scalar signed integer operand");

    return hir_unary(ctx, HIR_INST_CLRSB, value->type, value);
}

struct HirValue *hir_emit_clz(struct HirBuilder *ctx, struct HirValue *value, bool is_zero_poison)
{
    if (!hir_type_is_integral(value->type))
        report_fatal_error("HIR 'clz' requires an integer, bool vector or integer vector operand");

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, value->type);

    struct HirCountZeroInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_CLZ, &ctx->current->insts);
    new->is_zero_poison = is_zero_poison;
    hir_emit_use(&new->value, value);
    return hir_emit_new(ctx->module, &new->inst, value->type);
}

struct HirValue *hir_emit_ctz(struct HirBuilder *ctx, struct HirValue *value, bool is_zero_poison)
{
    if (!hir_type_is_integral(value->type))
        report_fatal_error("HIR 'ctz' requires an integer, bool vector or integer vector operand");

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, value->type);

    struct HirCountZeroInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_CTZ, &ctx->current->insts);
    new->is_zero_poison = is_zero_poison;
    hir_emit_use(&new->value, value);
    return hir_emit_new(ctx->module, &new->inst, value->type);
}

struct HirValue *hir_emit_ffs(struct HirBuilder *ctx, struct HirValue *value)
{
    if (!hir_type_is_integer(value->type))
        report_fatal_error("HIR 'ffs' requires a scalar integer operand");

    return hir_unary(ctx, HIR_INST_FFS, hir_type_i32(), value);
}

struct HirValue *hir_emit_parity(struct HirBuilder *ctx, struct HirValue *value)
{
    if (!hir_type_is_integer(value->type))
        report_fatal_error("HIR 'parity' requires a scalar integer operand");

    return hir_unary(ctx, HIR_INST_PARITY, value->type, value);
}

struct HirValue *hir_emit_popcnt(struct HirBuilder *ctx, struct HirValue *value)
{
    if (!hir_type_is_integral(value->type))
        report_fatal_error("HIR 'popcnt' requires an integer, bool vector or integer vector operand");

    return hir_unary(ctx, HIR_INST_POPCNT, value->type, value);
}

struct HirValue *hir_emit_bitrev(struct HirBuilder *ctx, struct HirValue *value)
{
    if (!hir_type_is_integral(value->type))
        report_fatal_error("HIR 'bitrev' requires an integer, bool vector or integer vector operand");

    return hir_unary(ctx, HIR_INST_BITREV, value->type, value);
}

static struct HirBlockPred *hir_block_pred_new(struct HirModule *ctx, struct HirBlock *pred)
{
    struct HirBlockPred *new = arena_bump(&ctx->arena, sizeof *new);
    new->block = pred;
    return new;
}

struct HirInst *hir_emit_brif(struct HirBuilder *ctx, struct HirValue *cond, struct HirBlock *then_block,
                              struct HirBlock *else_block)
{
    if (!hir_type_is_bool(cond->type))
        report_fatal_error("HIR 'brif' requires a bool condition");

    if (block_terminated(ctx))
        return nullptr;

    struct HirBrIfInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_BRIF, &ctx->current->insts);
    new->then_block = then_block;
    new->else_block = else_block;
    hir_emit_use(&new->cond, cond);

    struct HirBlockPred *then_pred = hir_block_pred_new(ctx->module, ctx->current);
    list_add(&then_pred->node, &then_block->preds);

    struct HirBlockPred *else_pred = hir_block_pred_new(ctx->module, ctx->current);
    list_add(&else_pred->node, &else_block->preds);

    ctx->current = nullptr;
    return &new->inst;
}

struct HirInst *hir_emit_br(struct HirBuilder *ctx, struct HirBlock *block)
{
    if (block_terminated(ctx))
        return nullptr;

    struct HirBrInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_BR, &ctx->current->insts);
    new->block = block;

    struct HirBlockPred *pred = hir_block_pred_new(ctx->module, ctx->current);
    list_add_tail(&pred->node, &block->preds);

    ctx->current = nullptr;
    return &new->inst;
}

struct HirValue *hir_emit_bswap(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_integer(lane) || lane->size % 16 != 0)
        report_fatal_error("HIR 'bswap' requires an integer or integer vector operand whose width is a multiple of 16");

    return hir_unary(ctx, HIR_INST_BSWAP, value->type, value);
}

struct HirValue *hir_emit_call(struct HirBuilder *ctx, struct HirValue *callee, struct HirValue *args[], bool hasLV[],
                               size_t count)
{
    struct HirType *pointee = hir_type_pointee(callee->type);
    if (!pointee || !hir_type_is_function(pointee))
        report_fatal_error("HIR 'call' requires a pointer to a function");

    auto function = container_of(pointee, struct HirFunctionType, type);
    if (count < function->count)
        report_fatal_error("HIR 'call' requires as many arguments as the function parameters");

    if (count > function->count && !function->variadic)
        report_fatal_error("HIR 'call' requires as many arguments as the function parameters");

    for (size_t i = 0; i < function->count; i++) {
        if (!hir_type_equal(args[i]->type, function->params[i]))
            report_fatal_error("HIR 'call' requires arguments of the function parameter types");
    }

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, function->result);

    struct HirCallInst *new = arena_bump(&ctx->module->arena, struct_size(new, args, count));
    hir_inst_init(&new->inst, HIR_INST_CALL, &ctx->current->insts);
    new->count = count;
    hir_emit_use(&new->callee, callee);

    for (size_t i = 0; i < count; i++) {
        new->args[i].hasLV = hasLV[i];
        hir_emit_use(&new->args[i].value, args[i]);
    }

    return hir_emit_new(ctx->module, &new->inst, function->result);
}

struct HirValue *hir_emit_canonicalize(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'canonicalize' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_CANONICALIZE, value->type, value);
}

static bool hir_type_bitcastable(struct HirType *type)
{
    struct HirType *lane = hir_type_scalar(type);
    return hir_type_is_integral(type) || hir_type_is_floating(lane) || hir_type_is_pointer(type);
}

static u64 hir_type_bitsof(struct HirType *type)
{
    if (hir_type_is_vector(type)) {
        auto vector = container_of(type, struct HirVectorType, type);
        return vector->elem->size * vector->count;
    }

    return type->size;
}

struct HirValue *hir_emit_bitcast(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type)
{
    if (!hir_type_bitcastable(value->type) || !hir_type_bitcastable(type))
        report_fatal_error("HIR 'bitcast' requires integer, floating-point, pointer or vector types");

    if (hir_type_is_pointer(value->type) != hir_type_is_pointer(type))
        report_fatal_error(
            "HIR 'bitcast' requires a pointer type for a pointer operand and a non-pointer type for any other operand");

    if (hir_type_bitsof(value->type) != hir_type_bitsof(type))
        report_fatal_error("HIR 'bitcast' requires a type of the same width as the operand");

    if (value->type == type)
        return value;

    if (!hir_type_is_pointer(type) && hir_type_equal(value->type, type))
        return value;

    if (value->kind == HIR_VALUE_POISON)
        return hir_emit_poison(ctx->module, type);

    if (hir_type_is_pointer(type) && value->kind == HIR_VALUE_INTEGER) {
        auto constant = container_of(value, struct HirIntegerValue, value);
        return hir_emit_pointer(ctx->module, type, constant->number);
    }

    return hir_unary(ctx, HIR_INST_BITCAST, type, value);
}

struct HirValue *hir_emit_int_to_ptr(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type)
{
    if (!hir_type_is_integer(value->type) || !hir_type_is_pointer(type))
        report_fatal_error("HIR 'int_to_ptr' requires a scalar integer operand and a pointer type");

    struct mpi number;
    if (hir_parse_integral(value, &number)) {
        number = hir_integer_resize(number, 64, hir_type_signed(value->type));
        return hir_emit_pointer(ctx->module, type, number);
    }

    return hir_unary(ctx, HIR_INST_INT_TO_PTR, type, value);
}

struct HirValue *hir_emit_ptr_to_int(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type)
{
    if (!hir_type_is_pointer(value->type) || !hir_type_is_integer(type))
        report_fatal_error("HIR 'ptr_to_int' requires a pointer operand and a scalar integer type");

    if (value->kind == HIR_VALUE_INTEGER && type->size == 64) {
        auto constant = container_of(value, struct HirIntegerValue, value);
        return hir_emit_integer(ctx->module, type, constant->number);
    }

    return hir_unary(ctx, HIR_INST_PTR_TO_INT, type, value);
}

struct HirValue *hir_emit_ptr_to_bool(struct HirBuilder *ctx, struct HirValue *value)
{
    if (!hir_type_is_pointer(value->type))
        report_fatal_error("HIR 'ptr_to_bool' requires a pointer operand");

    return hir_unary(ctx, HIR_INST_PTR_TO_BOOL, hir_type_bool(), value);
}

static bool hir_type_same_shape(struct HirType *a, struct HirType *b)
{
    if (!hir_type_is_vector(a) || !hir_type_is_vector(b))
        return hir_type_is_vector(a) == hir_type_is_vector(b);

    auto t1 = container_of(a, struct HirVectorType, type);
    auto t2 = container_of(b, struct HirVectorType, type);
    return t1->count == t2->count;
}

struct HirValue *hir_emit_integral(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type)
{
    struct HirType *src = hir_type_scalar(value->type);
    struct HirType *dst = hir_type_scalar(type);

    if (!hir_type_is_integer(src) || !hir_type_is_integer(dst) || !hir_type_same_shape(value->type, type))
        report_fatal_error(
            "HIR 'integral' requires an integer operand and an integer type with the same number of lanes");

    if (value->type == type)
        return value;

    struct mpi number;
    if (hir_parse_integral(value, &number)) {
        number = hir_integer_resize(number, dst->size, hir_type_signed(src));
        return hir_emit_integer(ctx->module, type, number);
    }

    return hir_unary(ctx, HIR_INST_INTEGRAL, type, value);
}

struct HirValue *hir_emit_int_to_bool(struct HirBuilder *ctx, struct HirValue *value)
{
    if (!hir_type_is_integer(value->type))
        report_fatal_error("HIR 'int_to_bool' requires a scalar integer operand");

    struct mpi number;
    if (hir_parse_integral(value, &number))
        return hir_emit_bool(ctx->module, mpi_usign(number) != 0);

    return hir_unary(ctx, HIR_INST_INT_TO_BOOL, hir_type_bool(), value);
}

struct HirValue *hir_emit_int_to_float(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type)
{
    struct HirType *src = hir_type_scalar(value->type);
    struct HirType *dst = hir_type_scalar(type);

    if (!hir_type_is_integer(src) || !hir_type_is_floating(dst) || !hir_type_same_shape(value->type, type))
        report_fatal_error(
            "HIR 'int_to_float' requires an integer operand and a floating-point type with the same number of lanes");

    struct mpi number;
    if (hir_parse_integral(value, &number)) {
        struct mps integer = mps_new(number, hir_type_signed(src));
        return hir_emit_float(ctx->module, type, mps_to_mpf(integer, hir_float_semantics(type)));
    }

    return hir_unary(ctx, HIR_INST_INT_TO_FLOAT, type, value);
}

struct HirValue *hir_emit_float_to_int(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type)
{
    struct HirType *src = hir_type_scalar(value->type);
    struct HirType *dst = hir_type_scalar(type);

    if (!hir_type_is_floating(src) || !hir_type_is_integer(dst) || !hir_type_same_shape(value->type, type))
        report_fatal_error(
            "HIR 'float_to_int' requires a floating-point operand and an integer type with the same number of lanes");

    struct mpf number;
    if (hir_parse_floating(value, &number)) {
        bool sign = hir_type_signed(type);
        struct mpf_type semantics = hir_float_semantics(src);

        struct mps bound = mps_new(mpi_smin_new(type->size), false);
        struct mpf limit = mps_to_mpf(bound, semantics);
        struct mpf lower = sign ? mpf_neg(limit) : f64_to_mpf(0.0, semantics);
        struct mpf upper = !sign ? mpf_add(limit, limit) : limit;

        struct mpf trunc = mpf_trunc(number);
        if (!mpf_isfinite(number) || !mpf_oge(trunc, lower) || !mpf_olt(trunc, upper))
            return hir_emit_poison(ctx->module, type);

        struct mps integer = mpf_to_mps(number, type->size, sign);
        return hir_emit_integer(ctx->module, type, integer.mpi);
    }

    return hir_unary(ctx, HIR_INST_FLOAT_TO_INT, type, value);
}

static bool hir_parse_normal_floating(struct HirValue *value, struct mpf *number)
{
    return hir_parse_floating(value, number) && !mpf_issubnormal(*number);
}

struct HirValue *hir_emit_float_to_bool(struct HirBuilder *ctx, struct HirValue *value)
{
    if (!hir_type_is_floating(value->type))
        report_fatal_error("HIR 'float_to_bool' requires a scalar floating-point operand");

    struct mpf number;
    if (hir_parse_normal_floating(value, &number))
        return hir_emit_bool(ctx->module, !mpf_iszero(number));

    return hir_unary(ctx, HIR_INST_FLOAT_TO_BOOL, hir_type_bool(), value);
}

struct HirValue *hir_emit_bool_to_int(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type)
{
    struct HirType *src = hir_type_scalar(value->type);
    struct HirType *dst = hir_type_scalar(type);

    if (!hir_type_is_bool(src) || !hir_type_is_integer(dst) || !hir_type_same_shape(value->type, type))
        report_fatal_error(
            "HIR 'bool_to_int' requires a bool operand and an integer type with the same number of lanes");

    struct mpi number;
    if (hir_parse_integral(value, &number)) {
        number = hir_integer_resize(number, dst->size, false);
        return hir_emit_integer(ctx->module, type, number);
    }

    return hir_unary(ctx, HIR_INST_BOOL_TO_INT, type, value);
}

struct HirValue *hir_emit_floating(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type)
{
    struct HirType *src = hir_type_scalar(value->type);
    struct HirType *dst = hir_type_scalar(type);

    if (!hir_type_is_floating(src) || !hir_type_is_floating(dst) || !hir_type_same_shape(value->type, type))
        report_fatal_error(
            "HIR 'floating' requires a floating-point operand and a floating-point type with the same number of lanes");

    if (src->size == dst->size)
        return value;

    struct mpf number;
    if (hir_parse_floating(value, &number))
        return hir_emit_float(ctx->module, type, number);

    return hir_unary(ctx, HIR_INST_FLOATING, type, value);
}

struct HirValue *hir_emit_float_to_complex(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type)
{
    if (!hir_type_is_floating(value->type) || !hir_type_is_complex(type))
        report_fatal_error("HIR 'float_to_complex' requires a scalar floating-point operand and a complex type");

    auto complex = container_of(type, struct HirComplexType, type);
    if (!hir_type_equal(value->type, complex->elem))
        report_fatal_error("HIR 'float_to_complex' requires a complex type whose element type is the operand type");

    struct HirValue *imag = hir_emit_zero(ctx->module, complex->elem);
    return hir_emit_complex(ctx->module, value, imag);
}

struct HirValue *hir_emit_float_complex_to_real(struct HirBuilder *ctx, struct HirValue *value)
{
    if (!hir_type_is_float_complex(value->type))
        report_fatal_error("HIR 'float_complex_to_real' requires a floating-point complex operand");

    return hir_emit_complex_real(ctx, value);
}

struct HirValue *hir_emit_float_complex_to_bool(struct HirBuilder *ctx, struct HirValue *value)
{
    if (!hir_type_is_float_complex(value->type))
        report_fatal_error("HIR 'float_complex_to_bool' requires a floating-point complex operand");

    return hir_unary(ctx, HIR_INST_FLOAT_COMPLEX_TO_BOOL, hir_type_bool(), value);
}

struct HirValue *hir_emit_float_complex(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type)
{
    if (!hir_type_is_float_complex(value->type) || !hir_type_is_float_complex(type))
        report_fatal_error(
            "HIR 'float_complex' requires a floating-point complex operand and a floating-point complex type");

    if (hir_type_equal(value->type, type))
        return value;

    return hir_unary(ctx, HIR_INST_FLOAT_COMPLEX, type, value);
}

struct HirValue *hir_emit_float_complex_to_int_complex(struct HirBuilder *ctx, struct HirValue *value,
                                                       struct HirType *type)
{
    if (!hir_type_is_float_complex(value->type) || !hir_type_is_int_complex(type))
        report_fatal_error(
            "HIR 'float_complex_to_int_complex' requires a floating-point complex operand and an integer complex type");

    return hir_unary(ctx, HIR_INST_FLOAT_COMPLEX_TO_INT_COMPLEX, type, value);
}

struct HirValue *hir_emit_int_to_complex(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type)
{
    if (!hir_type_is_integer(value->type) || !hir_type_is_complex(type))
        report_fatal_error("HIR 'int_to_complex' requires a scalar integer operand and a complex type");

    auto complex = container_of(type, struct HirComplexType, type);
    if (!hir_type_equal(value->type, complex->elem))
        report_fatal_error("HIR 'int_to_complex' requires a complex type whose element type is the operand type");

    struct HirValue *imag = hir_emit_zero(ctx->module, complex->elem);
    return hir_emit_complex(ctx->module, value, imag);
}

struct HirValue *hir_emit_int_complex_to_real(struct HirBuilder *ctx, struct HirValue *value)
{
    if (!hir_type_is_int_complex(value->type))
        report_fatal_error("HIR 'int_complex_to_real' requires an integer complex operand");

    return hir_emit_complex_real(ctx, value);
}

struct HirValue *hir_emit_int_complex_to_bool(struct HirBuilder *ctx, struct HirValue *value)
{
    if (!hir_type_is_int_complex(value->type))
        report_fatal_error("HIR 'int_complex_to_bool' requires an integer complex operand");

    return hir_unary(ctx, HIR_INST_INT_COMPLEX_TO_BOOL, hir_type_bool(), value);
}

struct HirValue *hir_emit_int_complex(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type)
{
    if (!hir_type_is_int_complex(value->type) || !hir_type_is_int_complex(type))
        report_fatal_error("HIR 'int_complex' requires an integer complex operand and an integer complex type");

    if (hir_type_equal(value->type, type))
        return value;

    return hir_unary(ctx, HIR_INST_INT_COMPLEX, type, value);
}

struct HirValue *hir_emit_int_complex_to_float_complex(struct HirBuilder *ctx, struct HirValue *value,
                                                       struct HirType *type)
{
    if (!hir_type_is_int_complex(value->type) || !hir_type_is_float_complex(type))
        report_fatal_error(
            "HIR 'int_complex_to_float_complex' requires an integer complex operand and a floating-point complex type");

    return hir_unary(ctx, HIR_INST_INT_COMPLEX_TO_FLOAT_COMPLEX, type, value);
}

struct HirValue *hir_emit_bool_to_float(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type)
{
    struct HirType *src = hir_type_scalar(value->type);
    struct HirType *dst = hir_type_scalar(type);

    if (!hir_type_is_bool(src) || !hir_type_is_floating(dst) || !hir_type_same_shape(value->type, type))
        report_fatal_error(
            "HIR 'bool_to_float' requires a bool operand and a floating-point type with the same number of lanes");

    struct mpi number;
    if (hir_parse_integral(value, &number)) {
        struct mps integer = mps_new(number, false);
        return hir_emit_float(ctx->module, type, mps_to_mpf(integer, hir_float_semantics(type)));
    }

    return hir_unary(ctx, HIR_INST_BOOL_TO_FLOAT, type, value);
}

struct HirValue *hir_emit_ceil(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'ceil' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_CEIL, value->type, value);
}

struct HirValue *hir_emit_clmul(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    if (!hir_type_is_integral(lhs->type) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'clmul' requires integer, bool vector or integer vector operands of the same type");

    return hir_binary(ctx, HIR_INST_CLMUL, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_lt(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    if (!hir_type_is_integer(lhs->type) && !hir_type_is_floating(lhs->type) && !hir_type_is_pointer(lhs->type))
        report_fatal_error("HIR 'lt' requires integer, floating-point or pointer operands");

    if (!hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'lt' requires operands of the same type");

    struct mpi a, b;
    if (hir_parse_integral(lhs, &a) && hir_parse_integral(rhs, &b)) {
        bool result = hir_type_signed(lhs->type) ? mpi_slt(a, b) : mpi_ult(a, b);
        return hir_emit_bool(ctx->module, result);
    }

    struct mpf x, y;
    if (hir_parse_normal_floating(lhs, &x) && hir_parse_normal_floating(rhs, &y))
        return hir_emit_bool(ctx->module, mpf_olt(x, y));

    return hir_binary(ctx, HIR_INST_LT, hir_type_bool(), lhs, rhs);
}

struct HirValue *hir_emit_le(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    if (!hir_type_is_integer(lhs->type) && !hir_type_is_floating(lhs->type) && !hir_type_is_pointer(lhs->type))
        report_fatal_error("HIR 'le' requires integer, floating-point or pointer operands");

    if (!hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'le' requires operands of the same type");

    struct mpi a, b;
    if (hir_parse_integral(lhs, &a) && hir_parse_integral(rhs, &b)) {
        bool result = hir_type_signed(lhs->type) ? mpi_sle(a, b) : mpi_ule(a, b);
        return hir_emit_bool(ctx->module, result);
    }

    struct mpf x, y;
    if (hir_parse_normal_floating(lhs, &x) && hir_parse_normal_floating(rhs, &y))
        return hir_emit_bool(ctx->module, mpf_ole(x, y));

    return hir_binary(ctx, HIR_INST_LE, hir_type_bool(), lhs, rhs);
}

struct HirValue *hir_emit_gt(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    if (!hir_type_is_integer(lhs->type) && !hir_type_is_floating(lhs->type) && !hir_type_is_pointer(lhs->type))
        report_fatal_error("HIR 'gt' requires integer, floating-point or pointer operands");

    if (!hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'gt' requires operands of the same type");

    struct mpi a, b;
    if (hir_parse_integral(lhs, &a) && hir_parse_integral(rhs, &b)) {
        bool result = hir_type_signed(lhs->type) ? mpi_sgt(a, b) : mpi_ugt(a, b);
        return hir_emit_bool(ctx->module, result);
    }

    struct mpf x, y;
    if (hir_parse_normal_floating(lhs, &x) && hir_parse_normal_floating(rhs, &y))
        return hir_emit_bool(ctx->module, mpf_ogt(x, y));

    return hir_binary(ctx, HIR_INST_GT, hir_type_bool(), lhs, rhs);
}

struct HirValue *hir_emit_ge(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    if (!hir_type_is_integer(lhs->type) && !hir_type_is_floating(lhs->type) && !hir_type_is_pointer(lhs->type))
        report_fatal_error("HIR 'ge' requires integer, floating-point or pointer operands");

    if (!hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'ge' requires operands of the same type");

    struct mpi a, b;
    if (hir_parse_integral(lhs, &a) && hir_parse_integral(rhs, &b)) {
        bool result = hir_type_signed(lhs->type) ? mpi_sge(a, b) : mpi_uge(a, b);
        return hir_emit_bool(ctx->module, result);
    }

    struct mpf x, y;
    if (hir_parse_normal_floating(lhs, &x) && hir_parse_normal_floating(rhs, &y))
        return hir_emit_bool(ctx->module, mpf_oge(x, y));

    return hir_binary(ctx, HIR_INST_GE, hir_type_bool(), lhs, rhs);
}

struct HirValue *hir_emit_eq(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    if (hir_type_is_vector(lhs->type) || hir_type_is_aggregate(lhs->type) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error(
            "HIR 'eq' requires bool, integer, floating-point, pointer or complex operands of the same type");

    struct mpi a, b;
    if (hir_parse_integral(lhs, &a) && hir_parse_integral(rhs, &b))
        return hir_emit_bool(ctx->module, mpi_eq(a, b));

    struct mpf x, y;
    if (hir_parse_normal_floating(lhs, &x) && hir_parse_normal_floating(rhs, &y))
        return hir_emit_bool(ctx->module, mpf_oeq(x, y));

    return hir_binary(ctx, HIR_INST_EQ, hir_type_bool(), lhs, rhs);
}

struct HirValue *hir_emit_ne(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    if (hir_type_is_vector(lhs->type) || hir_type_is_aggregate(lhs->type) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error(
            "HIR 'ne' requires bool, integer, floating-point, pointer or complex operands of the same type");

    struct mpi a, b;
    if (hir_parse_integral(lhs, &a) && hir_parse_integral(rhs, &b))
        return hir_emit_bool(ctx->module, mpi_ne(a, b));

    struct mpf x, y;
    if (hir_parse_normal_floating(lhs, &x) && hir_parse_normal_floating(rhs, &y))
        return hir_emit_bool(ctx->module, mpf_une(x, y));

    return hir_binary(ctx, HIR_INST_NE, hir_type_bool(), lhs, rhs);
}

struct HirValue *hir_emit_ult(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    if (!hir_type_is_floating(lhs->type) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'ult' requires scalar floating-point operands of the same type");

    struct mpf x, y;
    if (hir_parse_normal_floating(lhs, &x) && hir_parse_normal_floating(rhs, &y))
        return hir_emit_bool(ctx->module, mpf_ult(x, y));

    return hir_binary(ctx, HIR_INST_ULT, hir_type_bool(), lhs, rhs);
}

struct HirValue *hir_emit_ule(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    if (!hir_type_is_floating(lhs->type) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'ule' requires scalar floating-point operands of the same type");

    struct mpf x, y;
    if (hir_parse_normal_floating(lhs, &x) && hir_parse_normal_floating(rhs, &y))
        return hir_emit_bool(ctx->module, mpf_ule(x, y));

    return hir_binary(ctx, HIR_INST_ULE, hir_type_bool(), lhs, rhs);
}

struct HirValue *hir_emit_ugt(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    if (!hir_type_is_floating(lhs->type) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'ugt' requires scalar floating-point operands of the same type");

    struct mpf x, y;
    if (hir_parse_normal_floating(lhs, &x) && hir_parse_normal_floating(rhs, &y))
        return hir_emit_bool(ctx->module, mpf_ugt(x, y));

    return hir_binary(ctx, HIR_INST_UGT, hir_type_bool(), lhs, rhs);
}

struct HirValue *hir_emit_uge(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    if (!hir_type_is_floating(lhs->type) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'uge' requires scalar floating-point operands of the same type");

    struct mpf x, y;
    if (hir_parse_normal_floating(lhs, &x) && hir_parse_normal_floating(rhs, &y))
        return hir_emit_bool(ctx->module, mpf_uge(x, y));

    return hir_binary(ctx, HIR_INST_UGE, hir_type_bool(), lhs, rhs);
}

struct HirValue *hir_emit_ueq(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    if (!hir_type_is_floating(lhs->type) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'ueq' requires scalar floating-point operands of the same type");

    struct mpf x, y;
    if (hir_parse_normal_floating(lhs, &x) && hir_parse_normal_floating(rhs, &y))
        return hir_emit_bool(ctx->module, mpf_ueq(x, y));

    return hir_binary(ctx, HIR_INST_UEQ, hir_type_bool(), lhs, rhs);
}

struct HirValue *hir_emit_one(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    if (!hir_type_is_floating(lhs->type) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'one' requires scalar floating-point operands of the same type");

    struct mpf x, y;
    if (hir_parse_normal_floating(lhs, &x) && hir_parse_normal_floating(rhs, &y))
        return hir_emit_bool(ctx->module, mpf_one(x, y));

    return hir_binary(ctx, HIR_INST_ONE, hir_type_bool(), lhs, rhs);
}

struct HirValue *hir_emit_ord(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    if (!hir_type_is_floating(lhs->type) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'ord' requires scalar floating-point operands of the same type");

    struct mpf x, y;
    if (hir_parse_normal_floating(lhs, &x) && hir_parse_normal_floating(rhs, &y))
        return hir_emit_bool(ctx->module, mpf_ord(x, y));

    return hir_binary(ctx, HIR_INST_ORD, hir_type_bool(), lhs, rhs);
}

struct HirValue *hir_emit_uno(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    if (!hir_type_is_floating(lhs->type) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'uno' requires scalar floating-point operands of the same type");

    struct mpf x, y;
    if (hir_parse_normal_floating(lhs, &x) && hir_parse_normal_floating(rhs, &y))
        return hir_emit_bool(ctx->module, mpf_uno(x, y));

    return hir_binary(ctx, HIR_INST_UNO, hir_type_bool(), lhs, rhs);
}

struct HirValue *hir_emit_complex_create(struct HirBuilder *ctx, struct HirValue *real, struct HirValue *imag)
{
    if (!hir_type_is_integer(real->type) && !hir_type_is_floating(real->type))
        report_fatal_error("HIR 'complex_create' requires integer or floating-point parts");

    if (!hir_type_equal(real->type, imag->type))
        report_fatal_error("HIR 'complex_create' requires parts of the same type");

    return hir_emit_complex(ctx->module, real, imag);
}

struct HirValue *hir_emit_complex_imag(struct HirBuilder *ctx, struct HirValue *value)
{
    if (!hir_type_is_complex(value->type))
        report_fatal_error("HIR 'complex_imag' requires a complex operand");

    if (value->kind == HIR_VALUE_COMPLEX) {
        auto complex = container_of(value, struct HirComplexValue, value);
        return complex->imag;
    }

    auto complex = container_of(value->type, struct HirComplexType, type);
    return hir_unary(ctx, HIR_INST_COMPLEX_IMAG, complex->elem, value);
}

struct HirValue *hir_emit_complex_imag_ptr(struct HirBuilder *ctx, struct HirValue *addr)
{
    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_is_complex(pointee))
        report_fatal_error("HIR 'complex_imag_ptr' requires a pointer to a complex type");

    auto pointer = container_of(addr->type, struct HirPointerType, type);
    auto complex = container_of(pointer->pointee, struct HirComplexType, type);

    struct HirType *type = hir_type_pointer(ctx->module, complex->elem);
    return hir_unary(ctx, HIR_INST_COMPLEX_IMAG_PTR, type, addr);
}

struct HirValue *hir_emit_complex_real(struct HirBuilder *ctx, struct HirValue *value)
{
    if (!hir_type_is_complex(value->type))
        report_fatal_error("HIR 'complex_real' requires a complex operand");

    if (value->kind == HIR_VALUE_COMPLEX) {
        auto complex = container_of(value, struct HirComplexValue, value);
        return complex->real;
    }

    auto complex = container_of(value->type, struct HirComplexType, type);
    return hir_unary(ctx, HIR_INST_COMPLEX_REAL, complex->elem, value);
}

struct HirValue *hir_emit_complex_real_ptr(struct HirBuilder *ctx, struct HirValue *addr)
{
    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_is_complex(pointee))
        report_fatal_error("HIR 'complex_real_ptr' requires a pointer to a complex type");

    auto pointer = container_of(addr->type, struct HirPointerType, type);
    auto complex = container_of(pointer->pointee, struct HirComplexType, type);

    struct HirType *type = hir_type_pointer(ctx->module, complex->elem);
    return hir_unary(ctx, HIR_INST_COMPLEX_REAL_PTR, type, addr);
}

struct HirValue *hir_emit_fcopysign(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    struct HirType *lane = hir_type_scalar(lhs->type);
    if (!hir_type_is_floating(lane) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error(
            "HIR 'fcopysign' requires floating-point or floating-point vector operands of the same type");

    return hir_binary(ctx, HIR_INST_FCOPYSIGN, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_cos(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'cos' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_COS, value->type, value);
}

struct HirValue *hir_emit_cosh(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'cosh' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_COSH, value->type, value);
}

struct HirValue *hir_emit_exp10(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'exp10' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_EXP10, value->type, value);
}

struct HirValue *hir_emit_exp2(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'exp2' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_EXP2, value->type, value);
}

struct HirValue *hir_emit_exp(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'exp' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_EXP, value->type, value);
}

struct HirValue *hir_emit_extract_member(struct HirBuilder *ctx, struct HirValue *record, u32 index)
{
    if (!hir_type_is_struct(record->type))
        report_fatal_error("HIR 'extract_member' requires a struct operand");

    auto type = container_of(record->type, struct HirRecordType, type);
    if (index >= list_count_nodes(&type->fields))
        report_fatal_error("HIR 'extract_member' requires an index within the fields");

    struct HirFieldInfo *field = hir_type_field_at(type, index);
    if (field->IsBitField)
        report_fatal_error("HIR 'extract_member' requires a field that is not a bit-field");

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, field->type);

    struct HirExtractMemberInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_EXTRACT_MEMBER, &ctx->current->insts);
    new->index = index;
    hir_emit_use(&new->record, record);
    return hir_emit_new(ctx->module, &new->inst, field->type);
}

struct HirValue *hir_emit_fabs(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'fabs' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_FABS, value->type, value);
}

struct HirValue *hir_emit_fma(struct HirBuilder *ctx, struct HirValue *a, struct HirValue *b, struct HirValue *c)
{
    struct HirType *lane = hir_type_scalar(a->type);
    if (!hir_type_is_floating(lane) || !hir_type_equal(a->type, b->type) || !hir_type_equal(a->type, c->type))
        report_fatal_error("HIR 'fma' requires floating-point or floating-point vector operands of the same type");

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, a->type);

    struct HirFMulAddInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_FMA, &ctx->current->insts);
    hir_emit_use(&new->a, a);
    hir_emit_use(&new->b, b);
    hir_emit_use(&new->c, c);
    return hir_emit_new(ctx->module, &new->inst, a->type);
}

struct HirValue *hir_emit_fmaxnum(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    struct HirType *lane = hir_type_scalar(lhs->type);
    if (!hir_type_is_floating(lane) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'fmaxnum' requires floating-point or floating-point vector operands of the same type");

    return hir_binary(ctx, HIR_INST_FMAXNUM, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_fmaximumnum(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    struct HirType *lane = hir_type_scalar(lhs->type);
    if (!hir_type_is_floating(lane) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error(
            "HIR 'fmaximumnum' requires floating-point or floating-point vector operands of the same type");

    return hir_binary(ctx, HIR_INST_FMAXIMUMNUM, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_fmaximum(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    struct HirType *lane = hir_type_scalar(lhs->type);
    if (!hir_type_is_floating(lane) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'fmaximum' requires floating-point or floating-point vector operands of the same type");

    return hir_binary(ctx, HIR_INST_FMAXIMUM, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_fminnum(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    struct HirType *lane = hir_type_scalar(lhs->type);
    if (!hir_type_is_floating(lane) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'fminnum' requires floating-point or floating-point vector operands of the same type");

    return hir_binary(ctx, HIR_INST_FMINNUM, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_fminimumnum(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    struct HirType *lane = hir_type_scalar(lhs->type);
    if (!hir_type_is_floating(lane) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error(
            "HIR 'fminimumnum' requires floating-point or floating-point vector operands of the same type");

    return hir_binary(ctx, HIR_INST_FMINIMUMNUM, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_fminimum(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    struct HirType *lane = hir_type_scalar(lhs->type);
    if (!hir_type_is_floating(lane) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'fminimum' requires floating-point or floating-point vector operands of the same type");

    return hir_binary(ctx, HIR_INST_FMINIMUM, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_fmod(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    struct HirType *lane = hir_type_scalar(lhs->type);
    if (!hir_type_is_floating(lane) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'fmod' requires floating-point or floating-point vector operands of the same type");

    return hir_binary(ctx, HIR_INST_FMOD, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_fmuladd(struct HirBuilder *ctx, struct HirValue *a, struct HirValue *b, struct HirValue *c)
{
    struct HirType *lane = hir_type_scalar(a->type);
    if (!hir_type_is_floating(lane) || !hir_type_equal(a->type, b->type) || !hir_type_equal(a->type, c->type))
        report_fatal_error("HIR 'fmuladd' requires floating-point or floating-point vector operands of the same type");

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, a->type);

    struct HirFMulAddInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_FMULADD, &ctx->current->insts);
    hir_emit_use(&new->a, a);
    hir_emit_use(&new->b, b);
    hir_emit_use(&new->c, c);
    return hir_emit_new(ctx->module, &new->inst, a->type);
}

struct HirValue *hir_emit_floor(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'floor' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_FLOOR, value->type, value);
}

struct HirValue *hir_emit_frexp(struct HirBuilder *ctx, struct HirValue *value, struct HirValue *exp)
{
    if (!hir_type_is_floating(value->type))
        report_fatal_error("HIR 'frexp' requires a scalar floating-point operand");

    struct HirType *pointee = hir_type_pointee(exp->type);
    if (!pointee || !hir_type_is_integer(pointee) || pointee->size != 32)
        report_fatal_error("HIR 'frexp' requires a pointer to a 32-bit integer for the exponent");

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, value->type);

    struct HirFrexpInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_FREXP, &ctx->current->insts);
    hir_emit_use(&new->value, value);
    hir_emit_use(&new->exp, exp);
    return hir_emit_new(ctx->module, &new->inst, value->type);
}

struct HirValue *hir_emit_fshl(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs,
                               struct HirValue *amount)
{
    if (!hir_type_is_integral(lhs->type) || !hir_type_equal(lhs->type, rhs->type) ||
        !hir_type_equal(lhs->type, amount->type))
        report_fatal_error("HIR 'fshl' requires integer, bool vector or integer vector operands of the same type");

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, lhs->type);

    struct HirFunnelShiftInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_FSHL, &ctx->current->insts);
    hir_emit_use(&new->lhs, lhs);
    hir_emit_use(&new->rhs, rhs);
    hir_emit_use(&new->amount, amount);
    return hir_emit_new(ctx->module, &new->inst, lhs->type);
}

struct HirValue *hir_emit_fshr(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs,
                               struct HirValue *amount)
{
    if (!hir_type_is_integral(lhs->type) || !hir_type_equal(lhs->type, rhs->type) ||
        !hir_type_equal(lhs->type, amount->type))
        report_fatal_error("HIR 'fshr' requires integer, bool vector or integer vector operands of the same type");

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, lhs->type);

    struct HirFunnelShiftInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_FSHR, &ctx->current->insts);
    hir_emit_use(&new->lhs, lhs);
    hir_emit_use(&new->rhs, rhs);
    hir_emit_use(&new->amount, amount);
    return hir_emit_new(ctx->module, &new->inst, lhs->type);
}

struct HirValue *hir_emit_get_bitfield(struct HirBuilder *ctx, struct HirValue *addr, struct BitFieldInfo *field)
{
    if (!hir_type_is_pointer(addr->type))
        report_fatal_error("HIR 'get_bitfield' requires a pointer");

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, field->type);

    struct HirGetBitfieldInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_GET_BITFIELD, &ctx->current->insts);
    new->field = field;
    hir_emit_use(&new->addr, addr);
    return hir_emit_new(ctx->module, &new->inst, field->type);
}

struct HirValue *hir_emit_get_element(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *index)
{
    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_is_array(pointee))
        report_fatal_error("HIR 'get_element' requires a pointer to an array");

    if (!hir_type_is_integer(index->type))
        report_fatal_error("HIR 'get_element' requires a scalar integer index");

    auto pointer = container_of(addr->type, struct HirPointerType, type);
    auto array = container_of(pointer->pointee, struct HirArrayType, type);
    struct HirType *type = hir_type_pointer(ctx->module, array->elem);
    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, type);

    struct HirGetElementInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_GET_ELEMENT, &ctx->current->insts);
    hir_emit_use(&new->addr, addr);
    hir_emit_use(&new->index, index);
    return hir_emit_new(ctx->module, &new->inst, type);
}

struct HirValue *hir_emit_get_member(struct HirBuilder *ctx, struct HirValue *addr, size_t index)
{
    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_is_record(pointee))
        report_fatal_error("HIR 'get_member' requires a pointer to a struct or union");

    auto pointer = container_of(addr->type, struct HirPointerType, type);
    auto record = container_of(pointer->pointee, struct HirRecordType, type);
    if (index >= list_count_nodes(&record->fields))
        report_fatal_error("HIR 'get_member' requires an index within the fields");

    struct HirFieldInfo *field = hir_type_field_at(record, index);
    struct BitFieldInfo *bitfield = hir_type_bitfield(ctx->module, &record->type, index);
    struct HirType *member = bitfield ? bitfield->storage : field->type;
    struct HirType *type = hir_type_pointer(ctx->module, member);

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, type);

    struct HirGetMemberInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_GET_MEMBER, &ctx->current->insts);
    new->index = index;
    hir_emit_use(&new->addr, addr);
    return hir_emit_new(ctx->module, &new->inst, type);
}

struct HirValue *hir_emit_insert_member(struct HirBuilder *ctx, struct HirValue *record, struct HirValue *value,
                                        u32 index)
{
    if (!hir_type_is_struct(record->type))
        report_fatal_error("HIR 'insert_member' requires a struct operand");

    auto type = container_of(record->type, struct HirRecordType, type);
    if (index >= list_count_nodes(&type->fields))
        report_fatal_error("HIR 'insert_member' requires an index within the fields");

    struct HirFieldInfo *field = hir_type_field_at(type, index);
    if (field->IsBitField)
        report_fatal_error("HIR 'insert_member' requires a field that is not a bit-field");

    if (!hir_type_equal(value->type, field->type))
        report_fatal_error("HIR 'insert_member' requires a value of the field type");

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, record->type);

    struct HirInsertMemberInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_INSERT_MEMBER, &ctx->current->insts);
    new->index = index;
    hir_emit_use(&new->record, record);
    hir_emit_use(&new->value, value);
    return hir_emit_new(ctx->module, &new->inst, record->type);
}

struct HirValue *hir_emit_is_constant(struct HirBuilder *ctx, struct HirValue *value)
{
    if (!hir_type_is_object(value->type))
        report_fatal_error("HIR 'is_constant' requires a value of an object type");

    return hir_unary(ctx, HIR_INST_IS_CONSTANT, hir_type_bool(), value);
}

struct HirValue *hir_emit_is_fp_class(struct HirBuilder *ctx, struct HirValue *value, u32 mask)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'is_fp_class' requires a floating-point or floating-point vector operand");

    struct HirType *type = hir_type_bool();
    if (hir_type_is_vector(value->type)) {
        auto vector = container_of(value->type, struct HirVectorType, type);
        type = hir_type_vector(ctx->module, type, vector->count);
    }

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, type);

    struct HirIsFPClassInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_IS_FP_CLASS, &ctx->current->insts);
    new->mask = mask;
    hir_emit_use(&new->value, value);
    return hir_emit_new(ctx->module, &new->inst, type);
}

struct HirValue *hir_emit_llrint(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type)
{
    if (!hir_type_is_floating(value->type) || !hir_type_is_integer(type))
        report_fatal_error("HIR 'llrint' requires a scalar floating-point operand and a scalar integer type");

    return hir_unary(ctx, HIR_INST_LLRINT, type, value);
}

struct HirValue *hir_emit_llround(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type)
{
    if (!hir_type_is_floating(value->type) || !hir_type_is_integer(type))
        report_fatal_error("HIR 'llround' requires a scalar floating-point operand and a scalar integer type");

    return hir_unary(ctx, HIR_INST_LLROUND, type, value);
}

struct HirValue *hir_emit_ldexp(struct HirBuilder *ctx, struct HirValue *value, struct HirValue *exp)
{
    struct HirType *lane = hir_type_scalar(value->type);
    struct HirType *exponent = hir_type_scalar(exp->type);

    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'ldexp' requires a floating-point or floating-point vector operand");

    if (!hir_type_is_integer(exponent) || !hir_type_same_shape(value->type, exp->type))
        report_fatal_error("HIR 'ldexp' requires integer exponents with the same number of lanes");

    return hir_binary(ctx, HIR_INST_LDEXP, value->type, value, exp);
}

struct HirValue *hir_emit_load(struct HirBuilder *ctx, struct HirValue *addr)
{
    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_is_object(pointee))
        report_fatal_error("HIR 'load' requires a pointer to an object type");

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, pointee);

    struct HirLoadInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_LOAD, &ctx->current->insts);
    hir_emit_use(&new->addr, addr);
    return hir_emit_new(ctx->module, &new->inst, pointee);
}

struct HirValue *hir_emit_log10(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'log10' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_LOG10, value->type, value);
}

struct HirValue *hir_emit_log2(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'log2' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_LOG2, value->type, value);
}

struct HirValue *hir_emit_log(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'log' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_LOG, value->type, value);
}

struct HirValue *hir_emit_lrint(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type)
{
    if (!hir_type_is_floating(value->type) || !hir_type_is_integer(type))
        report_fatal_error("HIR 'lrint' requires a scalar floating-point operand and a scalar integer type");

    return hir_unary(ctx, HIR_INST_LRINT, type, value);
}

struct HirValue *hir_emit_lround(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type)
{
    if (!hir_type_is_floating(value->type) || !hir_type_is_integer(type))
        report_fatal_error("HIR 'lround' requires a scalar floating-point operand and a scalar integer type");

    return hir_unary(ctx, HIR_INST_LROUND, type, value);
}

struct HirInst *hir_emit_memcpy_inline(struct HirBuilder *ctx, struct HirValue *dst, struct HirValue *src, u64 len)
{
    if (!hir_type_is_pointer(dst->type) || !hir_type_is_pointer(src->type))
        report_fatal_error("HIR 'memcpy_inline' requires pointer operands");

    struct HirValue *size = hir_emit_integer(ctx->module, hir_type_u64(), u64_to_mpi(len));
    if (block_terminated(ctx))
        return nullptr;

    struct HirMemCpyInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_MEMCPY_INLINE, &ctx->current->insts);
    hir_emit_use(&new->dst, dst);
    hir_emit_use(&new->src, src);
    hir_emit_use(&new->len, size);
    return &new->inst;
}

struct HirInst *hir_emit_memcpy(struct HirBuilder *ctx, struct HirValue *dst, struct HirValue *src,
                                struct HirValue *len)
{
    if (!hir_type_is_pointer(dst->type) || !hir_type_is_pointer(src->type))
        report_fatal_error("HIR 'memcpy' requires pointer operands");

    if (!hir_type_is_integer(len->type))
        report_fatal_error("HIR 'memcpy' requires a scalar integer length");

    if (block_terminated(ctx))
        return nullptr;

    struct HirMemCpyInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_MEMCPY, &ctx->current->insts);
    hir_emit_use(&new->dst, dst);
    hir_emit_use(&new->src, src);
    hir_emit_use(&new->len, len);
    return &new->inst;
}

struct HirInst *hir_emit_memmove(struct HirBuilder *ctx, struct HirValue *dst, struct HirValue *src,
                                 struct HirValue *len)
{
    if (!hir_type_is_pointer(dst->type) || !hir_type_is_pointer(src->type))
        report_fatal_error("HIR 'memmove' requires pointer operands");

    if (!hir_type_is_integer(len->type))
        report_fatal_error("HIR 'memmove' requires a scalar integer length");

    if (block_terminated(ctx))
        return nullptr;

    struct HirMemCpyInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_MEMMOVE, &ctx->current->insts);
    hir_emit_use(&new->dst, dst);
    hir_emit_use(&new->src, src);
    hir_emit_use(&new->len, len);
    return &new->inst;
}

struct HirInst *hir_emit_memset_inline(struct HirBuilder *ctx, struct HirValue *dst, struct HirValue *val, u64 len)
{
    if (!hir_type_is_pointer(dst->type))
        report_fatal_error("HIR 'memset_inline' requires a pointer");

    if (!hir_type_equal(val->type, hir_type_u8()))
        report_fatal_error("HIR 'memset_inline' requires a u8 value");

    struct HirValue *size = hir_emit_integer(ctx->module, hir_type_u64(), u64_to_mpi(len));
    if (block_terminated(ctx))
        return nullptr;

    struct HirMemSetInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_MEMSET_INLINE, &ctx->current->insts);
    hir_emit_use(&new->dst, dst);
    hir_emit_use(&new->val, val);
    hir_emit_use(&new->len, size);
    return &new->inst;
}

struct HirInst *hir_emit_memset(struct HirBuilder *ctx, struct HirValue *dst, struct HirValue *val,
                                struct HirValue *len)
{
    if (!hir_type_is_pointer(dst->type))
        report_fatal_error("HIR 'memset' requires a pointer");

    if (!hir_type_equal(val->type, hir_type_u8()))
        report_fatal_error("HIR 'memset' requires a u8 value");

    if (!hir_type_is_integer(len->type))
        report_fatal_error("HIR 'memset' requires a scalar integer length");

    if (block_terminated(ctx))
        return nullptr;

    struct HirMemSetInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_MEMSET, &ctx->current->insts);
    hir_emit_use(&new->dst, dst);
    hir_emit_use(&new->val, val);
    hir_emit_use(&new->len, len);
    return &new->inst;
}

struct HirValue *hir_emit_modf(struct HirBuilder *ctx, struct HirValue *value, struct HirValue *iptr)
{
    if (!hir_type_is_floating(value->type))
        report_fatal_error("HIR 'modf' requires a scalar floating-point operand");

    struct HirType *pointee = hir_type_pointee(iptr->type);
    if (!pointee || !hir_type_equal(pointee, value->type))
        report_fatal_error("HIR 'modf' requires a pointer to the operand type for the integral part");

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, value->type);

    struct HirModfInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_MODF, &ctx->current->insts);
    hir_emit_use(&new->value, value);
    hir_emit_use(&new->iptr, iptr);
    return hir_emit_new(ctx->module, &new->inst, value->type);
}

struct HirValue *hir_emit_nearbyint(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'nearbyint' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_NEARBYINT, value->type, value);
}

struct HirValue *hir_emit_object_size(struct HirBuilder *ctx, struct HirValue *addr, bool min, bool dynamic)
{
    if (!hir_type_is_pointer(addr->type))
        report_fatal_error("HIR 'object_size' requires a pointer");

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, hir_type_u64());

    struct HirObjectSizeInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_OBJECT_SIZE, &ctx->current->insts);
    new->min = min;
    new->dynamic = dynamic;
    hir_emit_use(&new->addr, addr);
    return hir_emit_new(ctx->module, &new->inst, hir_type_u64());
}

struct HirValue *hir_emit_pdep(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    if (!hir_type_is_integral(lhs->type) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'pdep' requires integer, bool vector or integer vector operands of the same type");

    return hir_binary(ctx, HIR_INST_PDEP, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_pext(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    if (!hir_type_is_integral(lhs->type) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'pext' requires integer, bool vector or integer vector operands of the same type");

    return hir_binary(ctx, HIR_INST_PEXT, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_phi(struct HirBuilder *ctx, struct HirType *type)
{
    if (!hir_type_is_object(type))
        report_fatal_error("HIR 'phi' requires an object type");

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, type);

    struct HirPhiInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_PHI, &ctx->current->insts);
    INIT_LIST_HEAD(&new->incomings);
    return hir_emit_new(ctx->module, &new->inst, type);
}

void hir_phi_add_incoming(struct HirBuilder *ctx, struct HirValue *phi, struct HirBlock *block, struct HirValue *value)
{
    struct HirInst *inst = hir_value_inst(phi);
    if (!inst || !block)
        return;

    if (inst->kind != HIR_INST_PHI)
        report_fatal_error("HIR 'phi_add_incoming' requires a phi");

    if (!hir_type_equal(phi->type, value->type))
        report_fatal_error("HIR 'phi_add_incoming' requires a value of the phi type");

    struct HirPhiIncoming *new = arena_bump(&ctx->module->arena, sizeof *new);
    new->block = block;
    hir_emit_use(&new->value, value);

    auto derived = container_of(inst, struct HirPhiInst, inst);
    list_add_tail(&new->node, &derived->incomings);
}

struct HirValue *hir_emit_pow(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    struct HirType *lane = hir_type_scalar(lhs->type);
    if (!hir_type_is_floating(lane) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'pow' requires floating-point or floating-point vector operands of the same type");

    return hir_binary(ctx, HIR_INST_POW, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_powi(struct HirBuilder *ctx, struct HirValue *value, struct HirValue *exp)
{
    if (!hir_type_is_floating(value->type) || value->type == hir_type_f16())
        report_fatal_error("HIR 'powi' requires a scalar floating-point operand wider than f16");

    if (!hir_type_equal(exp->type, hir_type_i32()))
        report_fatal_error("HIR 'powi' requires an i32 exponent");

    return hir_binary(ctx, HIR_INST_POWI, value->type, value, exp);
}

struct HirValue *hir_emit_ptrmask(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *mask)
{
    if (!hir_type_is_pointer(addr->type))
        report_fatal_error("HIR 'ptrmask' requires a pointer");

    if (!hir_type_is_integer(mask->type) || mask->type->size != 64)
        report_fatal_error("HIR 'ptrmask' requires a 64-bit integer mask");

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, addr->type);

    struct HirPtrMaskInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_PTRMASK, &ctx->current->insts);
    hir_emit_use(&new->addr, addr);
    hir_emit_use(&new->mask, mask);
    return hir_emit_new(ctx->module, &new->inst, addr->type);
}

struct HirValue *hir_emit_ptr_stride(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *index)
{
    struct HirType *pointee = hir_type_pointee(addr->type);
    if (!pointee || !hir_type_is_object(pointee))
        report_fatal_error("HIR 'ptr_stride' requires a pointer to an object type");

    if (!hir_type_is_integer(index->type))
        report_fatal_error("HIR 'ptr_stride' requires a scalar integer index");

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, addr->type);

    struct HirGetElementInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_PTR_STRIDE, &ctx->current->insts);
    hir_emit_use(&new->addr, addr);
    hir_emit_use(&new->index, index);
    return hir_emit_new(ctx->module, &new->inst, addr->type);
}

struct HirValue *hir_emit_reduce_add(struct HirBuilder *ctx, struct HirValue *vec)
{
    struct HirType *lane = hir_type_scalar(vec->type);
    if (!hir_type_is_vector(vec->type) || !hir_type_is_bool_or_integer(lane))
        report_fatal_error("HIR 'reduce_add' requires a bool or integer vector operand");

    return hir_unary(ctx, HIR_INST_REDUCE_ADD, lane, vec);
}

struct HirValue *hir_emit_reduce_fadd(struct HirBuilder *ctx, struct HirValue *start, struct HirValue *vec)
{
    struct HirType *lane = hir_type_scalar(vec->type);
    if (!hir_type_is_vector(vec->type) || !hir_type_is_floating(lane))
        report_fatal_error("HIR 'reduce_fadd' requires a floating-point vector operand");

    if (!hir_type_equal(start->type, lane))
        report_fatal_error("HIR 'reduce_fadd' requires a start value of the vector element type");

    return hir_binary(ctx, HIR_INST_REDUCE_FADD, start->type, start, vec);
}

struct HirValue *hir_emit_reduce_mul(struct HirBuilder *ctx, struct HirValue *vec)
{
    struct HirType *lane = hir_type_scalar(vec->type);
    if (!hir_type_is_vector(vec->type) || !hir_type_is_bool_or_integer(lane))
        report_fatal_error("HIR 'reduce_mul' requires a bool or integer vector operand");

    return hir_unary(ctx, HIR_INST_REDUCE_MUL, lane, vec);
}

struct HirValue *hir_emit_reduce_and(struct HirBuilder *ctx, struct HirValue *vec)
{
    struct HirType *lane = hir_type_scalar(vec->type);
    if (!hir_type_is_vector(vec->type) || !hir_type_is_bool_or_integer(lane))
        report_fatal_error("HIR 'reduce_and' requires a bool or integer vector operand");

    return hir_unary(ctx, HIR_INST_REDUCE_AND, lane, vec);
}

struct HirValue *hir_emit_reduce_or(struct HirBuilder *ctx, struct HirValue *vec)
{
    struct HirType *lane = hir_type_scalar(vec->type);
    if (!hir_type_is_vector(vec->type) || !hir_type_is_bool_or_integer(lane))
        report_fatal_error("HIR 'reduce_or' requires a bool or integer vector operand");

    return hir_unary(ctx, HIR_INST_REDUCE_OR, lane, vec);
}

struct HirValue *hir_emit_reduce_xor(struct HirBuilder *ctx, struct HirValue *vec)
{
    struct HirType *lane = hir_type_scalar(vec->type);
    if (!hir_type_is_vector(vec->type) || !hir_type_is_bool_or_integer(lane))
        report_fatal_error("HIR 'reduce_xor' requires a bool or integer vector operand");

    return hir_unary(ctx, HIR_INST_REDUCE_XOR, lane, vec);
}

struct HirValue *hir_emit_reduce_max(struct HirBuilder *ctx, struct HirValue *vec)
{
    if (!hir_type_is_vector(vec->type))
        report_fatal_error("HIR 'reduce_max' requires a vector operand");

    struct HirType *lane = hir_type_scalar(vec->type);
    return hir_unary(ctx, HIR_INST_REDUCE_MAX, lane, vec);
}

struct HirValue *hir_emit_reduce_min(struct HirBuilder *ctx, struct HirValue *vec)
{
    if (!hir_type_is_vector(vec->type))
        report_fatal_error("HIR 'reduce_min' requires a vector operand");

    struct HirType *lane = hir_type_scalar(vec->type);
    return hir_unary(ctx, HIR_INST_REDUCE_MIN, lane, vec);
}

struct HirValue *hir_emit_reduce_fmaximum(struct HirBuilder *ctx, struct HirValue *vec)
{
    struct HirType *lane = hir_type_scalar(vec->type);
    if (!hir_type_is_vector(vec->type) || !hir_type_is_floating(lane))
        report_fatal_error("HIR 'reduce_fmaximum' requires a floating-point vector operand");

    return hir_unary(ctx, HIR_INST_REDUCE_FMAXIMUM, lane, vec);
}

struct HirValue *hir_emit_reduce_fminimum(struct HirBuilder *ctx, struct HirValue *vec)
{
    struct HirType *lane = hir_type_scalar(vec->type);
    if (!hir_type_is_vector(vec->type) || !hir_type_is_floating(lane))
        report_fatal_error("HIR 'reduce_fminimum' requires a floating-point vector operand");

    return hir_unary(ctx, HIR_INST_REDUCE_FMINIMUM, lane, vec);
}

struct HirInst *hir_emit_return(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *type = ctx->function->type->result;
    if (value && !hir_type_equal(value->type, type))
        report_fatal_error("HIR 'return' requires a value of the function result type");

    if (block_terminated(ctx))
        return nullptr;

    struct HirReturnInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_RETURN, &ctx->current->insts);
    hir_emit_use(&new->value, value);
    ctx->current = nullptr;
    return &new->inst;
}

struct HirInst *hir_emit_return_implicit(struct HirBuilder *ctx)
{
    if (block_terminated(ctx))
        return nullptr;

    struct HirInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(new, HIR_INST_RETURN_IMPLICIT, &ctx->current->insts);
    ctx->current = nullptr;
    return new;
}

struct HirValue *hir_emit_rint(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'rint' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_RINT, value->type, value);
}

struct HirValue *hir_emit_rotate_left(struct HirBuilder *ctx, struct HirValue *value, struct HirValue *amount)
{
    if (!hir_type_is_integer(value->type) || !hir_type_is_integer(amount->type))
        report_fatal_error("HIR 'rotate_left' requires scalar integer operands");

    return hir_binary(ctx, HIR_INST_ROTATE_LEFT, value->type, value, amount);
}

struct HirValue *hir_emit_rotate_right(struct HirBuilder *ctx, struct HirValue *value, struct HirValue *amount)
{
    if (!hir_type_is_integer(value->type) || !hir_type_is_integer(amount->type))
        report_fatal_error("HIR 'rotate_right' requires scalar integer operands");

    return hir_binary(ctx, HIR_INST_ROTATE_RIGHT, value->type, value, amount);
}

struct HirValue *hir_emit_roundeven(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'roundeven' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_ROUNDEVEN, value->type, value);
}

struct HirValue *hir_emit_round(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'round' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_ROUND, value->type, value);
}

struct HirValue *hir_emit_select(struct HirBuilder *ctx, struct HirValue *cond, struct HirValue *then_value,
                                 struct HirValue *else_value)
{
    if (!hir_type_is_bool(cond->type))
        report_fatal_error("HIR 'select' requires a bool condition");

    if (!hir_type_equal(then_value->type, else_value->type))
        report_fatal_error("HIR 'select' requires values of the same type");

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, then_value->type);

    struct HirSelectInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_SELECT, &ctx->current->insts);
    hir_emit_use(&new->cond, cond);
    hir_emit_use(&new->then_value, then_value);
    hir_emit_use(&new->else_value, else_value);
    return hir_emit_new(ctx->module, &new->inst, then_value->type);
}

struct HirValue *hir_emit_set_bitfield(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                       struct BitFieldInfo *field)
{
    if (!hir_type_is_pointer(addr->type))
        report_fatal_error("HIR 'set_bitfield' requires a pointer");

    if (!hir_type_equal(value->type, field->type))
        report_fatal_error("HIR 'set_bitfield' requires a value of the bit-field type");

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, field->type);

    struct HirSetBitfieldInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_SET_BITFIELD, &ctx->current->insts);
    new->field = field;
    hir_emit_use(&new->addr, addr);
    hir_emit_use(&new->value, value);
    return hir_emit_new(ctx->module, &new->inst, field->type);
}

struct HirValue *hir_emit_shl(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    struct HirType *lane = hir_type_scalar(lhs->type);
    struct HirType *amount = hir_type_scalar(rhs->type);

    if (!hir_type_is_bool_or_integer(lane) || !hir_type_is_bool_or_integer(amount))
        report_fatal_error("HIR 'shl' requires bool, integer or vector of those operands");

    if (!hir_type_same_shape(lhs->type, rhs->type))
        report_fatal_error("HIR 'shl' requires operands with the same number of lanes");

    struct mpi a, b;
    if (hir_parse_integral(lhs, &a) && hir_parse_integral(rhs, &b)) {
        b = hir_integer_resize(b, a.size, false);
        return hir_emit_integer(ctx->module, lhs->type, mpi_ishl(a, b));
    }

    return hir_binary(ctx, HIR_INST_SHL, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_shr(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs)
{
    struct HirType *elem = hir_type_scalar(lhs->type);
    struct HirType *amount = hir_type_scalar(rhs->type);

    if (!hir_type_is_bool_or_integer(elem) || !hir_type_is_bool_or_integer(amount))
        report_fatal_error("HIR 'shr' requires bool, integer or vector of those operands");

    if (!hir_type_same_shape(lhs->type, rhs->type))
        report_fatal_error("HIR 'shr' requires operands with the same number of lanes");

    struct mpi a, b;
    if (hir_parse_integral(lhs, &a) && hir_parse_integral(rhs, &b)) {
        b = hir_integer_resize(b, a.size, false);
        struct mpi result = hir_type_signed(lhs->type) ? mpi_sshr(a, b) : mpi_ushr(a, b);
        return hir_emit_integer(ctx->module, lhs->type, result);
    }

    return hir_binary(ctx, HIR_INST_SHR, lhs->type, lhs, rhs);
}

struct HirValue *hir_emit_sincos(struct HirBuilder *ctx, struct HirValue *value, struct HirValue **cos)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'sincos' requires a floating-point or floating-point vector operand");

    if (block_terminated(ctx)) {
        *cos = hir_value_new(ctx->module, HIR_VALUE_POISON, value->type);
        return hir_value_new(ctx->module, HIR_VALUE_POISON, value->type);
    }

    struct HirSinCosInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_SINCOS, &ctx->current->insts);
    hir_emit_use(&new->value, value);

    new->cos = hir_inst_value(ctx->module, &new->inst, value->type);
    *cos = new->cos;
    return hir_emit_new(ctx->module, &new->inst, value->type);
}

struct HirValue *hir_emit_sincospi(struct HirBuilder *ctx, struct HirValue *value, struct HirValue **cos)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'sincospi' requires a floating-point or floating-point vector operand");

    if (block_terminated(ctx)) {
        *cos = hir_value_new(ctx->module, HIR_VALUE_POISON, value->type);
        return hir_value_new(ctx->module, HIR_VALUE_POISON, value->type);
    }

    struct HirSinCosInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_SINCOSPI, &ctx->current->insts);
    hir_emit_use(&new->value, value);

    new->cos = hir_inst_value(ctx->module, &new->inst, value->type);
    *cos = new->cos;
    return hir_emit_new(ctx->module, &new->inst, value->type);
}

struct HirValue *hir_emit_sin(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'sin' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_SIN, value->type, value);
}

struct HirValue *hir_emit_sinh(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'sinh' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_SINH, value->type, value);
}

struct HirValue *hir_emit_sqrt(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'sqrt' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_SQRT, value->type, value);
}

struct HirInst *hir_emit_store(struct HirBuilder *ctx, struct HirValue *dst, struct HirValue *src)
{
    struct HirType *pointee = hir_type_pointee(dst->type);
    if (!pointee || !hir_type_is_object(pointee) || !hir_type_equal(pointee, src->type))
        report_fatal_error("HIR 'store' requires a pointer to the object type of the value");

    if (block_terminated(ctx))
        return nullptr;

    struct HirStoreInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_STORE, &ctx->current->insts);
    hir_emit_use(&new->dst, dst);
    hir_emit_use(&new->src, src);
    return &new->inst;
}

struct HirInst *hir_emit_switch(struct HirBuilder *ctx, struct HirValue *cond, struct HirBlock *else_block)
{
    if (!hir_type_is_bool_or_integer(cond->type))
        report_fatal_error("HIR 'switch' requires a bool or scalar integer condition");

    if (block_terminated(ctx))
        return nullptr;

    struct HirSwitchInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_SWITCH, &ctx->current->insts);
    new->current = ctx->current;
    new->else_block = else_block;
    INIT_LIST_HEAD(&new->cases);
    hir_emit_use(&new->cond, cond);

    struct HirBlockPred *pred = hir_block_pred_new(ctx->module, ctx->current);
    list_add_tail(&pred->node, &else_block->preds);

    ctx->current = nullptr;
    return &new->inst;
}

void hir_switch_add_case(struct HirBuilder *ctx, struct HirSwitchInst *inst, struct mpi value, struct HirBlock *block)
{
    if (!inst)
        return;

    u32 bits = inst->cond->type->size;
    if (value.size < bits)
        report_fatal_error("HIR 'switch_add_case' requires a value at least as wide as the condition");

    struct HirSwitchCase *new = arena_bump(&ctx->module->arena, sizeof *new);
    new->value = mpi_ireduce(value, bits);
    new->block = block;
    list_add_tail(&new->node, &inst->cases);

    struct HirBlockPred *pred = hir_block_pred_new(ctx->module, inst->current);
    list_add_tail(&pred->node, &block->preds);
}

struct HirValue *hir_emit_tan(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'tan' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_TAN, value->type, value);
}

struct HirValue *hir_emit_tanh(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'tanh' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_TANH, value->type, value);
}

struct HirValue *hir_emit_trunc(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_floating(lane))
        report_fatal_error("HIR 'trunc' requires a floating-point or floating-point vector operand");

    return hir_unary(ctx, HIR_INST_TRUNC, value->type, value);
}

struct HirValue *hir_emit_minus(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_integral(value->type) && !hir_type_is_floating(lane) && !hir_type_is_complex(lane))
        report_fatal_error("HIR 'minus' requires an integer, floating-point, vector or complex operand");

    struct mpi integer;
    if (hir_parse_integral(value, &integer))
        return hir_emit_integer(ctx->module, value->type, mpi_ineg(integer));

    struct mpf number;
    if (hir_parse_floating(value, &number))
        return hir_emit_float(ctx->module, value->type, mpf_neg(number));

    return hir_unary(ctx, HIR_INST_MINUS, value->type, value);
}

struct HirValue *hir_emit_not(struct HirBuilder *ctx, struct HirValue *value)
{
    struct HirType *lane = hir_type_scalar(value->type);
    if (!hir_type_is_bool_or_integer(lane) && !hir_type_is_complex(lane))
        report_fatal_error("HIR 'not' requires a bool, integer, vector of those or complex operand");

    struct mpi number;
    if (hir_parse_integral(value, &number))
        return hir_emit_integer(ctx->module, value->type, mpi_bnot(number));

    return hir_unary(ctx, HIR_INST_NOT, value->type, value);
}

struct HirInst *hir_emit_unreachable(struct HirBuilder *ctx)
{
    if (block_terminated(ctx))
        return nullptr;

    struct HirInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(new, HIR_INST_UNREACHABLE, &ctx->current->insts);
    ctx->current = nullptr;
    return new;
}

struct HirValue *hir_emit_va_arg(struct HirBuilder *ctx, struct HirValue *addr, struct HirType *type)
{
    if (!hir_type_is_pointer(addr->type))
        report_fatal_error("HIR 'va_arg' requires a pointer");

    if (!hir_type_is_object(type))
        report_fatal_error("HIR 'va_arg' requires an object type");

    struct HirType *result = hir_type_is_aggregate(type) ? hir_type_pointer(ctx->module, type) : type;
    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, result);

    struct HirVAArgInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_VA_ARG, &ctx->current->insts);
    new->type = type;
    hir_emit_use(&new->addr, addr);
    return hir_emit_new(ctx->module, &new->inst, result);
}

struct HirInst *hir_emit_va_copy(struct HirBuilder *ctx, struct HirValue *dst, struct HirValue *src)
{
    if (!hir_type_is_pointer(dst->type) || !hir_type_is_pointer(src->type))
        report_fatal_error("HIR 'va_copy' requires pointer operands");

    if (block_terminated(ctx))
        return nullptr;

    struct HirVACopyInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_VA_COPY, &ctx->current->insts);
    hir_emit_use(&new->dst, dst);
    hir_emit_use(&new->src, src);
    return &new->inst;
}

struct HirInst *hir_emit_va_end(struct HirBuilder *ctx, struct HirValue *addr)
{
    if (!hir_type_is_pointer(addr->type))
        report_fatal_error("HIR 'va_end' requires a pointer");

    if (block_terminated(ctx))
        return nullptr;

    struct HirVAInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_VA_END, &ctx->current->insts);
    hir_emit_use(&new->addr, addr);
    return &new->inst;
}

struct HirInst *hir_emit_va_start(struct HirBuilder *ctx, struct HirValue *addr)
{
    if (!hir_type_is_pointer(addr->type))
        report_fatal_error("HIR 'va_start' requires a pointer");

    if (block_terminated(ctx))
        return nullptr;

    struct HirVAInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_VA_START, &ctx->current->insts);
    hir_emit_use(&new->addr, addr);
    return &new->inst;
}

struct HirValue *hir_emit_vec_lt(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs,
                                 struct HirType *type)
{
    if (!hir_type_is_vector(lhs->type) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'vec_lt' requires vector operands of the same type");

    struct HirType *lane = hir_type_scalar(type);
    if (!hir_type_is_bool_or_integer(lane) || !hir_type_same_shape(lhs->type, type))
        report_fatal_error("HIR 'vec_lt' requires a bool or integer vector type with the same number of lanes");

    return hir_binary(ctx, HIR_INST_VEC_LT, type, lhs, rhs);
}

struct HirValue *hir_emit_vec_le(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs,
                                 struct HirType *type)
{
    if (!hir_type_is_vector(lhs->type) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'vec_le' requires vector operands of the same type");

    struct HirType *lane = hir_type_scalar(type);
    if (!hir_type_is_bool_or_integer(lane) || !hir_type_same_shape(lhs->type, type))
        report_fatal_error("HIR 'vec_le' requires a bool or integer vector type with the same number of lanes");

    return hir_binary(ctx, HIR_INST_VEC_LE, type, lhs, rhs);
}

struct HirValue *hir_emit_vec_gt(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs,
                                 struct HirType *type)
{
    if (!hir_type_is_vector(lhs->type) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'vec_gt' requires vector operands of the same type");

    struct HirType *lane = hir_type_scalar(type);
    if (!hir_type_is_bool_or_integer(lane) || !hir_type_same_shape(lhs->type, type))
        report_fatal_error("HIR 'vec_gt' requires a bool or integer vector type with the same number of lanes");

    return hir_binary(ctx, HIR_INST_VEC_GT, type, lhs, rhs);
}

struct HirValue *hir_emit_vec_ge(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs,
                                 struct HirType *type)
{
    if (!hir_type_is_vector(lhs->type) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'vec_ge' requires vector operands of the same type");

    struct HirType *lane = hir_type_scalar(type);
    if (!hir_type_is_bool_or_integer(lane) || !hir_type_same_shape(lhs->type, type))
        report_fatal_error("HIR 'vec_ge' requires a bool or integer vector type with the same number of lanes");

    return hir_binary(ctx, HIR_INST_VEC_GE, type, lhs, rhs);
}

struct HirValue *hir_emit_vec_eq(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs,
                                 struct HirType *type)
{
    if (!hir_type_is_vector(lhs->type) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'vec_eq' requires vector operands of the same type");

    struct HirType *lane = hir_type_scalar(type);
    if (!hir_type_is_bool_or_integer(lane) || !hir_type_same_shape(lhs->type, type))
        report_fatal_error("HIR 'vec_eq' requires a bool or integer vector type with the same number of lanes");

    return hir_binary(ctx, HIR_INST_VEC_EQ, type, lhs, rhs);
}

struct HirValue *hir_emit_vec_ne(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs,
                                 struct HirType *type)
{
    if (!hir_type_is_vector(lhs->type) || !hir_type_equal(lhs->type, rhs->type))
        report_fatal_error("HIR 'vec_ne' requires vector operands of the same type");

    struct HirType *lane = hir_type_scalar(type);
    if (!hir_type_is_bool_or_integer(lane) || !hir_type_same_shape(lhs->type, type))
        report_fatal_error("HIR 'vec_ne' requires a bool or integer vector type with the same number of lanes");

    return hir_binary(ctx, HIR_INST_VEC_NE, type, lhs, rhs);
}

struct HirValue *hir_emit_vec_extract(struct HirBuilder *ctx, struct HirValue *vec, struct HirValue *index)
{
    if (!hir_type_is_vector(vec->type) || !hir_type_is_integer(index->type))
        report_fatal_error("HIR 'vec_extract' requires a vector operand and a scalar integer index");

    auto vector = container_of(vec->type, struct HirVectorType, type);
    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, vector->elem);

    struct HirVecExtractInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_VEC_EXTRACT, &ctx->current->insts);
    hir_emit_use(&new->vec, vec);
    hir_emit_use(&new->index, index);
    return hir_emit_new(ctx->module, &new->inst, vector->elem);
}

struct HirValue *hir_emit_vec_insert(struct HirBuilder *ctx, struct HirValue *vec, struct HirValue *value,
                                     struct HirValue *index)
{
    if (!hir_type_is_vector(vec->type) || !hir_type_is_integer(index->type))
        report_fatal_error("HIR 'vec_insert' requires a vector operand and a scalar integer index");

    struct HirType *lane = hir_type_scalar(vec->type);
    if (!hir_type_equal(value->type, lane))
        report_fatal_error("HIR 'vec_insert' requires a value of the vector element type");

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, vec->type);

    struct HirVecInsertInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_VEC_INSERT, &ctx->current->insts);
    hir_emit_use(&new->vec, vec);
    hir_emit_use(&new->value, value);
    hir_emit_use(&new->index, index);
    return hir_emit_new(ctx->module, &new->inst, vec->type);
}

struct HirValue *hir_emit_vec_shuffle_dynamic(struct HirBuilder *ctx, struct HirValue *vec, struct HirValue *indices)
{
    struct HirType *lane = hir_type_scalar(indices->type);
    if (!hir_type_is_vector(vec->type) || !hir_type_is_integer(lane) || !hir_type_same_shape(vec->type, indices->type))
        report_fatal_error(
            "HIR 'vec_shuffle_dynamic' requires a vector operand and an integer vector of indices with the same number of lanes");

    return hir_binary(ctx, HIR_INST_VEC_SHUFFLE_DYNAMIC, vec->type, vec, indices);
}

struct HirValue *hir_emit_vec_shuffle(struct HirBuilder *ctx, struct HirValue *vec1, struct HirValue *vec2,
                                      s32 indices[], u32 count)
{
    if (!hir_type_is_vector(vec1->type) || !hir_type_equal(vec1->type, vec2->type))
        report_fatal_error("HIR 'vec_shuffle' requires vector operands of the same type");

    auto vector = container_of(vec1->type, struct HirVectorType, type);
    struct HirType *type = hir_type_vector(ctx->module, vector->elem, count);

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, type);

    struct HirVecShuffleInst *new = arena_bump(&ctx->module->arena, struct_size(new, indices, count));
    hir_inst_init(&new->inst, HIR_INST_VEC_SHUFFLE, &ctx->current->insts);
    hir_emit_use(&new->vec1, vec1);
    hir_emit_use(&new->vec2, vec2);
    memcpy(new->indices, indices, count * sizeof(s32));
    return hir_emit_new(ctx->module, &new->inst, type);
}

struct HirValue *hir_emit_vec_splat(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type)
{
    struct HirType *lane = hir_type_scalar(type);
    if (!hir_type_is_vector(type) || !hir_type_equal(value->type, lane))
        report_fatal_error("HIR 'vec_splat' requires a vector type whose element type is the value type");

    return hir_unary(ctx, HIR_INST_VEC_SPLAT, type, value);
}

struct HirValue *hir_emit_vec_ternary(struct HirBuilder *ctx, struct HirValue *cond, struct HirValue *lhs,
                                      struct HirValue *rhs)
{
    struct HirType *lane = hir_type_scalar(cond->type);
    if (!hir_type_is_vector(cond->type) || !hir_type_is_bool_or_integer(lane))
        report_fatal_error("HIR 'vec_ternary' requires a bool or integer vector condition");

    if (!hir_type_equal(lhs->type, rhs->type) || !hir_type_same_shape(cond->type, lhs->type))
        report_fatal_error(
            "HIR 'vec_ternary' requires vector values of the same type with the same number of lanes as the condition");

    if (block_terminated(ctx))
        return hir_value_new(ctx->module, HIR_VALUE_POISON, lhs->type);

    struct HirSelectInst *new = arena_bump(&ctx->module->arena, sizeof *new);
    hir_inst_init(&new->inst, HIR_INST_VEC_TERNARY, &ctx->current->insts);
    hir_emit_use(&new->cond, cond);
    hir_emit_use(&new->then_value, lhs);
    hir_emit_use(&new->else_value, rhs);
    return hir_emit_new(ctx->module, &new->inst, lhs->type);
}
