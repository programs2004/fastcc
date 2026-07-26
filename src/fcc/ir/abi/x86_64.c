#include "x86_64.h"
#include "target.h"

#include "align.h"
#include "array_size.h"
#include "minmax.h"

#include <assert.h>

static inline size_t type_aligned(struct HirType *type, size_t alignment)
{
    return ALIGN((type->size + 7) / 8, alignment);
}

static inline size_t type_sizeof(struct HirType *type)
{
    return type_aligned(type, type->alignment);
}

static inline bool type_promotable_integer(struct HirType *type)
{
    return type_bool_or_integer(type) && type->size < 32;
}

static inline bool type_bitint(struct HirType *type)
{
    if (!type_integer(type))
        return false;

    auto integer_ty = container_of(type, struct HirIntegerType, type);
    return integer_ty->IsBitInt;
}

static inline bool type_illegal_vector(struct HirType *type)
{
    return type_vector(type) && (type->size <= 64 || type->size > 128);
}

static inline bool type_incomplete_array(struct HirType *type)
{
    if (!type_array(type))
        return false;

    auto array_ty = container_of(type, struct HirArrayType, type);
    return array_ty->num_elems == 0;
}

static bool record_flexible(struct HirRecordType *type)
{
    struct HirFieldInfo *it;
    list_for_each_entry (it, &type->fields, node) {
        if (type_incomplete_array(it->type))
            return true;
    }

    return false;
}

enum X86Class {
    X86_INTEGER,
    X86_SSE,
    X86_SSE_UP,
    X86_X87,
    X86_X87_UP,
    X86_COMPLEX_X87,
    X86_NO_CLASS,
    X86_MEMORY,
};

static enum X86Class x86_merge(enum X86Class old, enum X86Class new)
{
    assert(old != X86_MEMORY && old != X86_COMPLEX_X87);

    if (old == new || new == X86_NO_CLASS)
        return old;

    if (new == X86_MEMORY)
        return X86_MEMORY;

    if (old == X86_NO_CLASS)
        return new;

    if (old == X86_INTEGER || new == X86_INTEGER)
        return X86_INTEGER;

    if (old == X86_X87 || old == X86_X87_UP || new == X86_X87 || new == X86_X87_UP || new == X86_COMPLEX_X87)
        return X86_MEMORY;

    return X86_SSE;
}

static void x86_post_merge(struct HirModule *ctx, size_t size, enum X86Class *lo, enum X86Class *hi)
{
    if (*hi == X86_MEMORY)
        *lo = X86_MEMORY;

    if (*hi == X86_X87_UP && *lo != X86_X87 && !target_darwin(ctx->target))
        *lo = X86_MEMORY;

    if (size > 128 && (*lo != X86_SSE || *hi != X86_SSE_UP))
        *lo = X86_MEMORY;

    if (*hi == X86_SSE_UP && *lo != X86_SSE)
        *hi = X86_SSE;
}

static void x86_classify(struct HirModule *ctx, struct HirType *type, size_t base_offset, enum X86Class *lo,
                         enum X86Class *hi)
{
    *lo = X86_NO_CLASS;
    *hi = X86_NO_CLASS;

    enum X86Class *current = base_offset < 64 ? lo : hi;
    *current = X86_MEMORY;

    switch (type->kind) {
    case HIR_TYPE_VOID:
        *current = X86_NO_CLASS;
        return;

    case HIR_TYPE_BOOL:
        *current = X86_INTEGER;
        return;

    case HIR_TYPE_INTEGER:
        if (type->size <= 64) {
            *current = X86_INTEGER;
        } else if (type->size <= 128) {
            *lo = X86_INTEGER;
            *hi = X86_INTEGER;
        }
        return;

    case HIR_TYPE_COMPLEX: {
        auto complex_ty = container_of(type, struct HirComplexType, type);
        struct HirType *elem = complex_ty->elem;

        if (type_integer(elem)) {
            if (type->size <= 64) {
                *current = X86_INTEGER;
            } else if (type->size <= 128) {
                *lo = X86_INTEGER;
                *hi = X86_INTEGER;
            }
        } else if (type_floating(elem)) {
            auto float_ty = container_of(elem, struct HirFloatType, type);
            switch (float_ty->Semantics) {
            case HIR_FLOAT_IEEE_HALF:
            case HIR_FLOAT_IEEE_SINGLE:
                *current = X86_SSE;
                break;

            case HIR_FLOAT_IEEE_DOUBLE:
                *lo = X86_SSE;
                *hi = X86_SSE;
                break;

            case HIR_FLOAT_IEEE_QUAD:
                *current = X86_MEMORY;
                break;

            case HIR_FLOAT_X87_DOUBLE_EXTENDED:
                *current = X86_COMPLEX_X87;
                break;
            }
        }

        size_t real = base_offset / 64;
        size_t imag = (base_offset + elem->size) / 64;
        if (*hi == X86_NO_CLASS && real != imag)
            *hi = *lo;
        return;
    }

    case HIR_TYPE_FLOAT: {
        auto float_ty = container_of(type, struct HirFloatType, type);
        switch (float_ty->Semantics) {
        case HIR_FLOAT_IEEE_HALF:
        case HIR_FLOAT_IEEE_SINGLE:
        case HIR_FLOAT_IEEE_DOUBLE:
            *current = X86_SSE;
            return;

        case HIR_FLOAT_IEEE_QUAD:
            *lo = X86_SSE;
            *hi = X86_SSE_UP;
            return;

        case HIR_FLOAT_X87_DOUBLE_EXTENDED:
            *lo = X86_X87;
            *hi = X86_X87_UP;
            return;
        }
    }

    case HIR_TYPE_FUNCTION:
        unreachable();

    case HIR_TYPE_POINTER:
        *current = X86_INTEGER;
        return;

    case HIR_TYPE_VECTOR: {
        auto vector_ty = container_of(type, struct HirVectorType, type);
        size_t size = type->size;

        if (size == 1 || size == 8 || size == 16 || size == 32) {
            *current = X86_INTEGER;
            if (base_offset / 64 != (base_offset + size - 1) / 64)
                *hi = *lo;
            return;
        }

        if (size == 64) {
            if (vector_ty->num_elems == 1 && type_floating(vector_ty->elem)) {
                auto elem_ty = container_of(vector_ty->elem, struct HirFloatType, type);
                if (elem_ty->Semantics == HIR_FLOAT_IEEE_DOUBLE)
                    return;
            }

            if (target_darwin(ctx->target) && vector_ty->num_elems == 1 && type_integer(vector_ty->elem)) {
                *current = X86_INTEGER;
            } else {
                *current = X86_SSE;
            }

            if (base_offset != 0 && base_offset != 64)
                *hi = *lo;
            return;
        }

        if (size == 128) {
            *lo = X86_SSE;
            *hi = X86_SSE_UP;
        }
        return;
    }

    case HIR_TYPE_ARRAY: {
        auto array_ty = container_of(type, struct HirArrayType, type);
        if (type->size > 128)
            return;

        size_t alignment = array_ty->elem->alignment * 8;
        if (base_offset % alignment)
            return;

        *current = X86_NO_CLASS;
        size_t size = type_sizeof(array_ty->elem) * 8;

        for (size_t i = 0; i < array_ty->num_elems; i++) {
            enum X86Class field_lo, field_hi;
            x86_classify(ctx, array_ty->elem, base_offset, &field_lo, &field_hi);

            *lo = x86_merge(*lo, field_lo);
            *hi = x86_merge(*hi, field_hi);

            if (*lo == X86_MEMORY || *hi == X86_MEMORY)
                break;

            base_offset += size;
        }

        x86_post_merge(ctx, type->size, lo, hi);
        assert(*hi != X86_SSE_UP || *lo == X86_SSE);
        return;
    }

    case HIR_TYPE_RECORD: {
        auto record_ty = container_of(type, struct HirRecordType, type);

        size_t size = type->size;
        if (size > 512 || record_flexible(record_ty))
            return;

        *current = X86_NO_CLASS;

        struct HirFieldInfo *it;
        list_for_each_entry (it, &record_ty->fields, node) {
            size_t offset = base_offset + it->offset;
            if (it->IsBitField && (it->IsUnnamedBitField || it->size == 0))
                continue;

            if (size > 128) {
                *lo = X86_MEMORY;
                x86_post_merge(ctx, size, lo, hi);
                return;
            }

            bool inmem = offset % (it->type->alignment * 8);
            if (!it->IsBitField && inmem) {
                *lo = X86_MEMORY;
                x86_post_merge(ctx, size, lo, hi);
                return;
            }

            enum X86Class field_lo, field_hi;
            if (it->IsBitField) {
                size_t eb_lo = offset / 64;
                size_t eb_hi = (offset + it->size - 1) / 64;
                if (eb_lo) {
                    assert(eb_hi == eb_lo);
                    field_lo = X86_NO_CLASS;
                    field_hi = X86_INTEGER;
                } else {
                    field_lo = X86_INTEGER;
                    field_hi = eb_hi ? X86_INTEGER : X86_NO_CLASS;
                }
            } else {
                x86_classify(ctx, it->type, offset, &field_lo, &field_hi);
            }

            *lo = x86_merge(*lo, field_lo);
            *hi = x86_merge(*hi, field_hi);

            if (*lo == X86_MEMORY || *hi == X86_MEMORY)
                break;
        }

        x86_post_merge(ctx, size, lo, hi);
        return;
    }
    }
}

static struct HirFieldInfo *type_reduce_union(struct HirRecordType *type)
{
    assert(type->IsUnion);
    struct HirFieldInfo *result = nullptr;

    struct HirFieldInfo *it;
    list_for_each_entry (it, &type->fields, node) {
        if (it->IsBitField && it->IsUnnamedBitField && it->size == 0)
            continue;

        if (result == nullptr || it->type->alignment > result->type->alignment ||
            (it->type->alignment == result->type->alignment && it->type->size > result->type->size))
            result = it;
    }

    return result;
}

static bool bits_contain_no_user_data(struct HirType *type, size_t start, size_t end)
{
    if (type->size <= start)
        return true;

    if (type_array(type)) {
        auto array_ty = container_of(type, struct HirArrayType, type);
        size_t size = type_sizeof(array_ty->elem) * 8;

        for (size_t i = 0; i < array_ty->num_elems; i++) {
            size_t offset = i * size;
            if (offset >= end)
                break;

            size_t element_start = offset < start ? start - offset : 0;
            if (!bits_contain_no_user_data(array_ty->elem, element_start, end - offset))
                return false;
        }

        return true;
    }

    if (type_record(type)) {
        auto record_ty = container_of(type, struct HirRecordType, type);

        struct HirFieldInfo *it;
        list_for_each_entry (it, &record_ty->fields, node) {
            size_t field_size = it->IsBitField ? it->size : type_sizeof(it->type) * 8;
            size_t field_end = it->offset + field_size;
            if (field_end <= start || it->offset >= end)
                continue;

            if (it->IsBitField) {
                if (!it->IsUnnamedBitField && it->size != 0)
                    return false;

                continue;
            }

            size_t field_start = it->offset < start ? start - it->offset : 0;
            if (!bits_contain_no_user_data(it->type, field_start, end - it->offset))
                return false;
        }

        return true;
    }

    return false;
}

static struct HirType *type_unsigned_carrier(size_t bytes)
{
    if (bytes <= 1)
        return hir_type_u8();

    if (bytes <= 2)
        return hir_type_u16();

    if (bytes <= 4)
        return hir_type_u32();

    return hir_type_u64();
}

static struct HirFieldInfo *type_field_at_offset(struct HirRecordType *type, size_t offset)
{
    struct HirFieldInfo *it;
    list_for_each_entry (it, &type->fields, node) {
        if (it->IsBitField)
            continue;

        size_t size = type_sizeof(it->type) * 8;
        if (it->offset <= offset && offset < it->offset + size)
            return it;
    }

    return nullptr;
}

static struct HirType *get_integer_type_at_offset(struct HirType *abi_type, size_t abi_offset, struct HirType *src_type,
                                                  size_t src_offset)
{
    if (abi_offset == 0) {
        if (type_pointer(abi_type))
            return abi_type;

        if (type_integer(abi_type) && abi_type->size == 64)
            return abi_type;

        if (type_integer(abi_type) &&
            (abi_type->size == 1 || abi_type->size == 8 || abi_type->size == 16 || abi_type->size == 32) &&
            bits_contain_no_user_data(src_type, src_offset * 8 + abi_type->size, src_offset * 8 + 64))
            return abi_type;
    }

    if (type_record(abi_type)) {
        auto record_ty = container_of(abi_type, struct HirRecordType, type);
        if (record_ty->IsUnion) {
            struct HirFieldInfo *field = type_reduce_union(record_ty);
            if (field != nullptr)
                return get_integer_type_at_offset(field->type, abi_offset, src_type, src_offset);
        } else {
            struct HirFieldInfo *field = type_field_at_offset(record_ty, abi_offset * 8);
            if (field != nullptr)
                return get_integer_type_at_offset(field->type, abi_offset - field->offset / 8, src_type, src_offset);
        }
    }

    if (type_array(abi_type)) {
        auto array_ty = container_of(abi_type, struct HirArrayType, type);
        size_t element_size = type_sizeof(array_ty->elem);
        if (element_size > 0) {
            size_t element_offset = (abi_offset / element_size) * element_size;
            return get_integer_type_at_offset(array_ty->elem, abi_offset - element_offset, src_type, src_offset);
        }
    }

    if (type_integer(abi_type) && abi_type->size == 128) {
        assert(abi_offset == 0);
        return abi_type;
    }

    size_t source_size = type_bitint(src_type) ? type_sizeof(src_type) : (src_type->size + 7) / 8;
    assert(source_size > src_offset);
    return type_unsigned_carrier(min(source_size - src_offset, zu(8)));
}

static struct HirType *get_fp_type_at_offset(struct HirType *type, size_t offset)
{
    if (offset == 0 && type_floating(type))
        return type;

    if (type_record(type)) {
        auto record_ty = container_of(type, struct HirRecordType, type);
        if (record_ty->IsUnion) {
            struct HirFieldInfo *field = type_reduce_union(record_ty);
            return field == nullptr ? nullptr : get_fp_type_at_offset(field->type, offset);
        }

        struct HirFieldInfo *field = type_field_at_offset(record_ty, offset * 8);
        if (field != nullptr)
            return get_fp_type_at_offset(field->type, offset - field->offset / 8);
    }

    if (type_array(type)) {
        auto array_ty = container_of(type, struct HirArrayType, type);
        size_t element_size = type_sizeof(array_ty->elem);
        if (element_size > 0)
            return get_fp_type_at_offset(array_ty->elem, offset % element_size);
    }

    return nullptr;
}

static struct HirType *get_sse_type_at_offset(struct HirModule *ctx, struct HirType *abi_type, size_t abi_offset,
                                              struct HirType *src_type, size_t src_offset)
{
    struct HirType *fp = get_fp_type_at_offset(abi_type, abi_offset);
    if (fp == nullptr || fp == hir_type_f64())
        return hir_type_f64();

    auto float_ty = container_of(fp, struct HirFloatType, type);
    if (float_ty->Semantics != HIR_FLOAT_IEEE_HALF && float_ty->Semantics != HIR_FLOAT_IEEE_SINGLE)
        return hir_type_f64();

    size_t source_size = (src_type->size + 7) / 8 - src_offset;
    size_t fp_size = type_sizeof(fp);
    if (source_size <= fp_size)
        return fp;

    struct HirType *next = get_fp_type_at_offset(abi_type, abi_offset + fp_size);
    if (next == nullptr)
        return fp;

    auto next_ty = container_of(next, struct HirFloatType, type);
    if (float_ty->Semantics == HIR_FLOAT_IEEE_SINGLE && next_ty->Semantics == HIR_FLOAT_IEEE_SINGLE)
        return hir_type_vector(ctx, hir_type_f32(), 2);

    if (float_ty->Semantics != HIR_FLOAT_IEEE_HALF || next_ty->Semantics != HIR_FLOAT_IEEE_HALF)
        return hir_type_vector(ctx, hir_type_f16(), 4);

    struct HirType *third = get_fp_type_at_offset(abi_type, abi_offset + 2 * fp_size);
    return hir_type_vector(ctx, hir_type_f16(), third == nullptr ? 2 : 4);
}

static struct HirType *create_pair_type(struct HirModule *ctx, struct HirType *lo, struct HirType *hi)
{
    size_t hi_start = ALIGN(type_sizeof(lo), hi->alignment);
    assert(hi_start > 0 && hi_start <= 8);

    if (hi_start != 8) {
        if (type_floating(lo))
            lo = hir_type_f64();
        else
            lo = hir_type_u64();
    }

    struct HirType *result = hir_type_struct(ctx, 64 + hi->size, 8);
    auto record_ty = container_of(result, struct HirRecordType, type);
    struct HirFieldInfo *low = hir_type_field(ctx, lo, 0, 0, false, false);
    struct HirFieldInfo *high = hir_type_field(ctx, hi, 0, 64, false, false);
    list_add_tail(&low->node, &record_ty->fields);
    list_add_tail(&high->node, &record_ty->fields);
    return result;
}

static struct HirType *create_complex_x87_type(struct HirModule *ctx)
{
    struct HirType *result = hir_type_struct(ctx, 160, 16);
    auto record_ty = container_of(result, struct HirRecordType, type);
    struct HirFieldInfo *real = hir_type_field(ctx, hir_type_f80(), 0, 0, false, false);
    struct HirFieldInfo *imag = hir_type_field(ctx, hir_type_f80(), 0, 80, false, false);
    list_add_tail(&real->node, &record_ty->fields);
    list_add_tail(&imag->node, &record_ty->fields);
    return result;
}

static void classify_scalar(struct HirType *type, struct HirAbiInfo *abi)
{
    if (type_promotable_integer(type))
        abi_init_extend(abi, type);
    else
        abi_init_direct(abi, nullptr, 0);
}

static void get_indirect_result(struct HirType *type, struct HirAbiInfo *abi)
{
    if (type_scalar(type) && !type_bitint(type) && !type_illegal_vector(type)) {
        classify_scalar(type, abi);
        return;
    }

    abi_init_indirect(abi, true);
}

static void get_indirect_return_result(struct HirType *type, struct HirAbiInfo *abi)
{
    if (type_scalar(type)) {
        if (type_bitint(type)) {
            abi_init_indirect(abi, true);
        } else {
            classify_scalar(type, abi);
        }
        return;
    }

    abi_init_indirect(abi, true);
}

void x86_classify_return(struct HirModule *ctx, struct HirType *type, struct HirAbiInfo *abi)
{
    enum X86Class lo, hi;
    x86_classify(ctx, type, 0, &lo, &hi);

    assert(hi != X86_MEMORY || lo == X86_MEMORY);
    assert(hi != X86_SSE_UP || lo == X86_SSE);

    struct HirType *result = nullptr;
    switch (lo) {
    case X86_NO_CLASS:
        if (hi == X86_NO_CLASS) {
            abi_init_ignore(abi);
            return;
        }

        assert(hi == X86_SSE || hi == X86_INTEGER || hi == X86_X87_UP);
        break;

    case X86_SSE_UP:
    case X86_X87_UP:
        unreachable();

    case X86_MEMORY:
        get_indirect_return_result(type, abi);
        return;

    case X86_INTEGER:
        result = get_integer_type_at_offset(type, 0, type, 0);

        if (hi == X86_NO_CLASS && type_promotable_integer(type)) {
            abi_init_extend(abi, type);
            return;
        }

        if (type_integer(result) && result->size == 128) {
            assert(hi == X86_INTEGER);
            abi_init_direct(abi, result, 0);
            return;
        }
        break;

    case X86_SSE:
        result = get_sse_type_at_offset(ctx, type, 0, type, 0);
        break;

    case X86_X87:
        result = hir_type_f80();
        break;

    case X86_COMPLEX_X87:
        assert(hi == X86_COMPLEX_X87);
        result = create_complex_x87_type(ctx);
        break;
    }

    struct HirType *high = nullptr;
    switch (hi) {
    case X86_MEMORY:
    case X86_X87:
        unreachable();

    case X86_COMPLEX_X87:
    case X86_NO_CLASS:
        break;

    case X86_INTEGER:
        high = get_integer_type_at_offset(type, 8, type, 8);
        if (lo == X86_NO_CLASS) {
            abi_init_direct(abi, high, 8);
            return;
        }
        break;

    case X86_SSE:
        high = get_sse_type_at_offset(ctx, type, 8, type, 8);
        if (lo == X86_NO_CLASS) {
            abi_init_direct(abi, high, 8);
            return;
        }
        break;

    case X86_SSE_UP:
        assert(lo == X86_SSE);
        result = type_vector(type) ? type : hir_type_f128();
        break;

    case X86_X87_UP:
        if (lo != X86_X87) {
            high = get_sse_type_at_offset(ctx, type, 8, type, 8);
            if (lo == X86_NO_CLASS) {
                abi_init_direct(abi, high, 8);
                return;
            }
        }
        break;
    }

    if (high != nullptr)
        result = create_pair_type(ctx, result, high);

    abi_init_direct(abi, result, 0);
}

static void x86_classify_argument_type(struct HirModule *ctx, struct HirType *type, struct HirAbiInfo *abi,
                                       size_t *needed_int, size_t *needed_sse, enum X86Class *lo, enum X86Class *hi)
{
    x86_classify(ctx, type, 0, lo, hi);

    assert(*hi != X86_MEMORY || *lo == X86_MEMORY);
    assert(*hi != X86_SSE_UP || *lo == X86_SSE);

    *needed_int = 0;
    *needed_sse = 0;
    struct HirType *result = nullptr;

    switch (*lo) {
    case X86_NO_CLASS:
        if (*hi == X86_NO_CLASS) {
            abi_init_ignore(abi);
            return;
        }

        assert(*hi == X86_SSE || *hi == X86_INTEGER || *hi == X86_X87_UP);
        break;

    case X86_MEMORY:
    case X86_X87:
    case X86_COMPLEX_X87:
        get_indirect_result(type, abi);
        return;

    case X86_SSE_UP:
    case X86_X87_UP:
        unreachable();

    case X86_INTEGER:
        (*needed_int)++;
        result = get_integer_type_at_offset(type, 0, type, 0);

        if (*hi == X86_NO_CLASS && type_promotable_integer(type)) {
            abi_init_extend(abi, type);
            return;
        }

        if (type_integer(result) && result->size == 128) {
            assert(*hi == X86_INTEGER);
            (*needed_int)++;
            abi_init_direct(abi, result, 0);
            return;
        }
        break;

    case X86_SSE:
        (*needed_sse)++;
        result = get_sse_type_at_offset(ctx, type, 0, type, 0);
        break;
    }

    struct HirType *high = nullptr;
    switch (*hi) {
    case X86_MEMORY:
    case X86_X87:
    case X86_COMPLEX_X87:
        unreachable();

    case X86_NO_CLASS:
        break;

    case X86_INTEGER:
        (*needed_int)++;
        high = get_integer_type_at_offset(type, 8, type, 8);

        if (*lo == X86_NO_CLASS) {
            abi_init_direct(abi, high, 8);
            return;
        }
        break;

    case X86_X87_UP:
    case X86_SSE:
        (*needed_sse)++;
        high = get_sse_type_at_offset(ctx, type, 8, type, 8);

        if (*lo == X86_NO_CLASS) {
            abi_init_direct(abi, high, 8);
            return;
        }
        break;

    case X86_SSE_UP:
        assert(*lo == X86_SSE);
        result = type_vector(type) ? type : hir_type_f128();
        break;
    }

    if (high != nullptr)
        result = create_pair_type(ctx, result, high);

    abi_init_direct(abi, result, 0);
}

void x86_classify_argument(struct HirModule *ctx, struct HirType *type, struct HirAbiInfo *abi)
{
    enum X86Class lo, hi;
    size_t needed_int, needed_sse;
    x86_classify_argument_type(ctx, type, abi, &needed_int, &needed_sse, &lo, &hi);
}

static inline struct MirValue *emit_iconst32(struct MirBuilder *ctx, u32 imm)
{
    return mir_value_iconst(ctx->module, mir_type_i32(), mpi(imm));
}

static inline struct MirValue *emit_iconst64(struct MirBuilder *ctx, u64 imm)
{
    return mir_value_iconst(ctx->module, mir_type_i64(), mpi(imm));
}

static inline struct MirValue *emit_iadd_imm(struct MirBuilder *ctx, struct MirValue *lhs, u64 rhs)
{
    struct MirValue *imm = mir_value_iconst(ctx->module, lhs->type, mpi(rhs));
    return mir_emit_iadd(ctx, lhs, imm);
}

static inline struct MirValue *emit_icmp_ule_imm(struct MirBuilder *ctx, struct MirValue *lhs, u64 rhs)
{
    struct MirValue *imm = mir_value_iconst(ctx->module, lhs->type, mpi(rhs));
    return mir_emit_icmp_ule(ctx, lhs, imm);
}

static inline struct MirValue *emit_ptradd(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *offset)
{
    return mir_emit_gep(ctx, mir_type_i8(), addr, offset);
}

static inline struct MirValue *emit_ptradd_imm32(struct MirBuilder *ctx, struct MirValue *addr, u32 offset)
{
    return emit_ptradd(ctx, addr, emit_iconst32(ctx, offset));
}

static inline struct MirValue *emit_ptradd_imm64(struct MirBuilder *ctx, struct MirValue *addr, u64 offset)
{
    return emit_ptradd(ctx, addr, emit_iconst64(ctx, offset));
}

static struct MirStructType *mir_type_va_list(struct MirModule *ctx)
{
    struct MirType *ty_i32 = mir_type_i32();
    struct MirType *ty_ptr = mir_type_ptr();
    struct MirType *fields[] = {ty_i32, ty_i32, ty_ptr, ty_ptr};
    return mir_type_struct(ctx, fields, ARRAY_SIZE(fields));
}

static struct MirValue *va_arg_memory(struct MirBuilder *ctx, struct MirValue *ptr, struct HirType *type)
{
    struct MirStructType *ty_va_list = mir_type_va_list(ctx->module);
    struct MirValue *overflow_arg_area_ptr = mir_emit_struct_gep(ctx, ty_va_list, ptr, 2);
    struct MirValue *overflow_arg_area = mir_emit_load(ctx, mir_type_ptr(), overflow_arg_area_ptr, 0, 8);

    size_t alignment = max(type->alignment, zu(8));
    if (alignment > 8) {
        overflow_arg_area = emit_ptradd_imm32(ctx, overflow_arg_area, alignment - 1);
        struct MirValue *mask = emit_iconst64(ctx, -alignment);
        overflow_arg_area = mir_emit_ptrmask(ctx, overflow_arg_area, mask);
    }

    size_t size = type_aligned(type, 8);
    struct MirValue *next_overflow_arg_area = emit_ptradd_imm32(ctx, overflow_arg_area, size);
    mir_emit_store(ctx, overflow_arg_area_ptr, next_overflow_arg_area, 0, 8);
    return overflow_arg_area;
}

static inline bool x86_class_fp(enum X86Class class)
{
    return class == X86_SSE || class == X86_SSE_UP || class == X86_X87_UP;
}

static struct MirStructType *va_arg_coercion_type(struct HirModule *module, struct HirAbiInfo *abi)
{
    assert(abi->coercion && abi->kind == HIR_ABI_DIRECT);
    struct MirType *type = hir_type_convert(module, abi->coercion);
    assert(type->kind == IR_TYPE_STRUCT);
    return container_of(type, struct MirStructType, type);
}

static void va_arg_copy_field(struct MirBuilder *ctx, struct MirValue *dst, struct MirStructType *type, size_t index,
                              struct MirValue *src, size_t src_alignment, size_t dst_alignment)
{
    struct MirValue *value = mir_emit_load(ctx, type->fields[index], src, 0, src_alignment);
    struct MirValue *addr = mir_emit_struct_gep(ctx, type, dst, index);
    mir_emit_store(ctx, addr, value, 0, dst_alignment);
}

struct MirValue *x86_emit_va_arg(struct HirModule *module, struct MirBuilder *ctx, struct MirValue *ptr,
                                 struct HirType *type)
{
    struct MirType *mir_type = hir_type_convert(module, type);

    enum X86Class lo, hi;
    size_t needed_int, needed_sse;

    struct HirAbiInfo abi;
    x86_classify_argument_type(module, type, &abi, &needed_int, &needed_sse, &lo, &hi);

    struct MirStructType *ty_va_list = mir_type_va_list(&module->module);
    struct MirArrayType *array_ty = mir_type_array(&module->module, &ty_va_list->type, 1);
    struct MirValue *ap = mir_emit_array_gep(ctx, array_ty, ptr, emit_iconst64(ctx, 0));

    if (abi.kind == HIR_ABI_IGNORE)
        return nullptr;

    if (!needed_int && !needed_sse) {
        struct MirValue *addr = va_arg_memory(ctx, ap, type);
        return type_scalar(type) ? mir_emit_load(ctx, mir_type, addr, 0, type->alignment) : addr;
    }

    struct MirValue *is_inregs = nullptr;
    struct MirValue *gp_offset = nullptr, *gp_offset_p = nullptr;
    struct MirValue *fp_offset = nullptr, *fp_offset_p = nullptr;

    if (needed_int > 0) {
        gp_offset_p = mir_emit_struct_gep(ctx, ty_va_list, ap, 0);
        gp_offset = mir_emit_load(ctx, mir_type_i32(), gp_offset_p, 0, 8);
        is_inregs = emit_icmp_ule_imm(ctx, gp_offset, 48 - needed_int * 8);
    }

    if (needed_sse > 0) {
        fp_offset_p = mir_emit_struct_gep(ctx, ty_va_list, ap, 1);
        fp_offset = mir_emit_load(ctx, mir_type_i32(), fp_offset_p, 0, 4);
        struct MirValue *is_infp = emit_icmp_ule_imm(ctx, fp_offset, 176 - needed_sse * 16);
        is_inregs = is_inregs ? mir_emit_band(ctx, is_inregs, is_infp) : is_infp;
    }

    struct MirType *ty_ptr = mir_type_ptr();
    struct MirBlock *bb_inreg = mir_block_new(ctx, nullptr, 0);
    struct MirBlock *bb_inmem = mir_block_new(ctx, nullptr, 0);
    struct MirBlock *bb_cont = mir_block_new(ctx, &ty_ptr, 1);

    mir_emit_brif(ctx, is_inregs, bb_inreg, bb_inmem, nullptr, nullptr);

    mir_builder_append(ctx, bb_inreg);
    struct MirValue *reg_save_area_p = mir_emit_struct_gep(ctx, ty_va_list, ap, 3);
    struct MirValue *reg_save_area = mir_emit_load(ctx, ty_ptr, reg_save_area_p, 0, 8);
    struct MirValue *reg_addr = nullptr;

    if (needed_int > 0 && needed_sse > 0) {
        assert(abi.kind == HIR_ABI_DIRECT);

        struct MirStructType *coercion = va_arg_coercion_type(module, &abi);
        assert(coercion->num_fields == 2);

        reg_addr = mir_emit_alloca(ctx, mir_type, type->alignment);
        struct MirValue *gp_addr = emit_ptradd(ctx, reg_save_area, gp_offset);
        struct MirValue *fp_addr = emit_ptradd(ctx, reg_save_area, fp_offset);

        bool fp_first = x86_class_fp(lo);
        size_t alignment = min(type->alignment, zu(8));

        va_arg_copy_field(ctx, reg_addr, coercion, 0, fp_first ? fp_addr : gp_addr,
                          mir_type_alignof(ctx->module, coercion->fields[0]), alignment);
        va_arg_copy_field(ctx, reg_addr, coercion, 1, fp_first ? gp_addr : fp_addr,
                          mir_type_alignof(ctx->module, coercion->fields[1]), alignment);
    } else if (needed_int > 0 || needed_sse == 1) {
        struct MirValue *offset = needed_int ? gp_offset : fp_offset;

        size_t size = type_sizeof(type);
        size_t reg_size = needed_int ? needed_int * 8 : 16;
        size_t alignment = needed_int ? 8 : 16;

        if ((abi.kind == HIR_ABI_DIRECT) && (abi.offset == 8 || reg_size < size)) {
            reg_addr = mir_emit_alloca(ctx, mir_type, type->alignment);
            struct MirValue *src = emit_ptradd(ctx, reg_save_area, offset);
            struct MirType *coercion = hir_type_convert(module, abi.coercion);

            size_t coercion_alignment = min(alignment, mir_type_alignof(ctx->module, coercion));
            struct MirValue *value = mir_emit_load(ctx, coercion, src, 0, coercion_alignment);
            struct MirValue *dst = abi.offset > 0 ? emit_ptradd_imm32(ctx, reg_addr, abi.offset) : reg_addr;
            mir_emit_store(ctx, dst, value, 0, min(type->alignment, alignment));
        } else {
            reg_addr = emit_ptradd(ctx, reg_save_area, offset);

            if (needed_int && type->alignment > 8) {
                struct MirValue *tmp = mir_emit_alloca(ctx, mir_type, type->alignment);
                struct MirValue *len = emit_iconst64(ctx, size);
                mir_emit_memcpy(ctx, tmp, 8, reg_addr, 8, len);
                reg_addr = tmp;
            }
        }
    } else {
        assert(needed_sse == 2);
        assert(abi.kind == HIR_ABI_DIRECT);

        struct MirStructType *coercion = va_arg_coercion_type(module, &abi);
        assert(coercion->num_fields == 2);

        reg_addr = mir_emit_alloca(ctx, mir_type, type->alignment);
        struct MirValue *lo_addr = emit_ptradd(ctx, reg_save_area, fp_offset);
        struct MirValue *hi_addr = emit_ptradd_imm64(ctx, lo_addr, 16);

        size_t alignment = min(type->alignment, zu(8));
        va_arg_copy_field(ctx, reg_addr, coercion, 0, lo_addr, 16, alignment);
        va_arg_copy_field(ctx, reg_addr, coercion, 1, hi_addr, 16, alignment);
    }

    if (needed_int > 0) {
        struct MirValue *next = emit_iadd_imm(ctx, gp_offset, needed_int * 8);
        mir_emit_store(ctx, gp_offset_p, next, 0, 8);
    }

    if (needed_sse > 0) {
        struct MirValue *next = emit_iadd_imm(ctx, fp_offset, needed_sse * 16);
        mir_emit_store(ctx, fp_offset_p, next, 0, 4);
    }

    mir_emit_br(ctx, bb_cont, &reg_addr);

    mir_builder_append(ctx, bb_inmem);
    struct MirValue *overflow_arg_area = va_arg_memory(ctx, ap, type);
    mir_emit_br(ctx, bb_cont, &overflow_arg_area);

    mir_builder_append(ctx, bb_cont);
    auto param = list_first_entry(&bb_cont->params, struct MirParamValue, node);
    struct MirValue *addr = &param->value;

    return type_scalar(type) ? mir_emit_load(ctx, mir_type, addr, 0, type->alignment) : addr;
}
