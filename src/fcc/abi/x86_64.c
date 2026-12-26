#include "x86_64.h"

#include "target.h"

#include "linux/align.h"
#include "linux/math.h"
#include "linux/minmax.h"

#include <assert.h>

static u64 type_aligned(struct HirType *type, u64 alignment)
{
    return ALIGN(DIV_ROUND_UP(type->size, 8), alignment);
}

static u64 type_sizeof(struct HirType *type)
{
    return type_aligned(type, type->alignment);
}

static bool type_promotable_integer(struct HirType *type)
{
    return hir_type_is_bool_or_integer(type) && type->size < 32;
}

static bool type_bitint(struct HirType *type)
{
    if (!hir_type_is_integer(type))
        return false;

    auto integer_ty = container_of(type, struct HirIntegerType, type);
    return integer_ty->IsBitInt;
}

static bool type_illegal_vector(struct HirType *type)
{
    return hir_type_is_vector(type) && (type->size <= 64 || type->size > 128);
}

static bool type_incomplete_array(struct HirType *type)
{
    if (!hir_type_is_array(type))
        return false;

    auto array_ty = container_of(type, struct HirArrayType, type);
    return array_ty->count == 0;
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

static void x86_post_merge(struct HirModule *ctx, u64 size, enum X86Class *lo, enum X86Class *hi)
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

static void x86_classify(struct HirModule *ctx, struct HirType *type, u64 base_offset, enum X86Class *lo,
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
        auto derived = container_of(type, struct HirComplexType, type);
        struct HirType *elem = derived->elem;

        if (hir_type_is_integer(elem)) {
            if (type->size <= 64) {
                *current = X86_INTEGER;
            } else if (type->size <= 128) {
                *lo = X86_INTEGER;
                *hi = X86_INTEGER;
            }
        } else if (hir_type_is_floating(elem)) {
            switch (elem->kind) {
            case HIR_TYPE_F16:
            case HIR_TYPE_F32:
                *current = X86_SSE;
                break;

            case HIR_TYPE_F64:
                *lo = X86_SSE;
                *hi = X86_SSE;
                break;

            case HIR_TYPE_F128:
                *current = X86_MEMORY;
                break;

            case HIR_TYPE_F80:
                *current = X86_COMPLEX_X87;
                break;

            default:
                unreachable();
            }
        }

        u64 real = base_offset / 64;
        u64 imag = (base_offset + elem->size) / 64;
        if (*hi == X86_NO_CLASS && real != imag)
            *hi = *lo;
        return;
    }

    case HIR_TYPE_F16:
    case HIR_TYPE_F32:
    case HIR_TYPE_F64:
        *current = X86_SSE;
        return;

    case HIR_TYPE_F80:
        *lo = X86_X87;
        *hi = X86_X87_UP;
        return;

    case HIR_TYPE_F128:
        *lo = X86_SSE;
        *hi = X86_SSE_UP;
        return;

    case HIR_TYPE_FUNCTION:
        unreachable();

    case HIR_TYPE_POINTER:
        *current = X86_INTEGER;
        return;

    case HIR_TYPE_VECTOR: {
        auto derived = container_of(type, struct HirVectorType, type);
        u64 size = type->size;

        if (size == 1 || size == 8 || size == 16 || size == 32) {
            *current = X86_INTEGER;
            if (base_offset / 64 != (base_offset + size - 1) / 64)
                *hi = *lo;
            return;
        }

        if (size == 64) {
            if (derived->count == 1 && hir_type_is_floating(derived->elem)) {
                if (derived->elem->kind == HIR_TYPE_F64)
                    return;
            }

            if (target_darwin(ctx->target) && derived->count == 1 && hir_type_is_integer(derived->elem)) {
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
        auto derived = container_of(type, struct HirArrayType, type);
        if (type->size > 128)
            return;

        u64 alignment = derived->elem->alignment * 8;
        if (base_offset % alignment)
            return;

        *current = X86_NO_CLASS;
        u64 size = type_sizeof(derived->elem) * 8;

        for (size_t i = 0; i < derived->count; i++) {
            enum X86Class field_lo, field_hi;
            x86_classify(ctx, derived->elem, base_offset, &field_lo, &field_hi);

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
        auto derived = container_of(type, struct HirRecordType, type);

        u64 size = type->size;
        if (size > 512 || record_flexible(derived))
            return;

        *current = X86_NO_CLASS;

        struct HirFieldInfo *it;
        list_for_each_entry (it, &derived->fields, node) {
            u64 offset = base_offset + it->offset;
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
                u64 eb_lo = offset / 64;
                u64 eb_hi = (offset + it->size - 1) / 64;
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

static bool bits_contain_no_user_data(struct HirType *type, u64 start, u64 end)
{
    if (type->size <= start)
        return true;

    if (hir_type_is_array(type)) {
        auto array_ty = container_of(type, struct HirArrayType, type);
        u64 size = type_sizeof(array_ty->elem) * 8;

        for (size_t i = 0; i < array_ty->count; i++) {
            u64 offset = i * size;
            if (offset >= end)
                break;

            u64 element_start = offset < start ? start - offset : 0;
            if (!bits_contain_no_user_data(array_ty->elem, element_start, end - offset))
                return false;
        }

        return true;
    }

    if (hir_type_is_record(type)) {
        auto record_ty = container_of(type, struct HirRecordType, type);

        struct HirFieldInfo *it;
        list_for_each_entry (it, &record_ty->fields, node) {
            u64 field_size = it->IsBitField ? it->size : type_sizeof(it->type) * 8;
            u64 field_end = it->offset + field_size;
            if (field_end <= start || it->offset >= end)
                continue;

            if (it->IsBitField) {
                if (!it->IsUnnamedBitField && it->size != 0)
                    return false;

                continue;
            }

            u64 field_start = it->offset < start ? start - it->offset : 0;
            if (!bits_contain_no_user_data(it->type, field_start, end - it->offset))
                return false;
        }

        return true;
    }

    return false;
}

static struct HirType *type_unsigned_carrier(u64 bytes)
{
    if (bytes <= 1)
        return hir_type_u8();

    if (bytes <= 2)
        return hir_type_u16();

    if (bytes <= 4)
        return hir_type_u32();

    return hir_type_u64();
}

static struct HirFieldInfo *type_field_at_offset(struct HirRecordType *type, u64 offset)
{
    struct HirFieldInfo *it;
    list_for_each_entry (it, &type->fields, node) {
        if (it->IsBitField)
            continue;

        u64 size = type_sizeof(it->type) * 8;
        if (it->offset <= offset && offset < it->offset + size)
            return it;
    }

    return nullptr;
}

static struct HirType *get_integer_type_at_offset(struct HirType *abi_type, u64 abi_offset, struct HirType *src_type,
                                                  u64 src_offset)
{
    if (abi_offset == 0) {
        if (hir_type_is_pointer(abi_type))
            return abi_type;

        if (hir_type_is_integer(abi_type) && abi_type->size == 64)
            return abi_type;

        if (hir_type_is_integer(abi_type) &&
            (abi_type->size == 1 || abi_type->size == 8 || abi_type->size == 16 || abi_type->size == 32) &&
            bits_contain_no_user_data(src_type, src_offset * 8 + abi_type->size, src_offset * 8 + 64))
            return abi_type;
    }

    if (hir_type_is_record(abi_type)) {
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

    if (hir_type_is_array(abi_type)) {
        auto array_ty = container_of(abi_type, struct HirArrayType, type);
        u64 element_size = type_sizeof(array_ty->elem);
        if (element_size > 0) {
            u64 element_offset = rounddown(abi_offset, element_size);
            return get_integer_type_at_offset(array_ty->elem, abi_offset - element_offset, src_type, src_offset);
        }
    }

    if (hir_type_is_integer(abi_type) && abi_type->size == 128) {
        assert(abi_offset == 0);
        return abi_type;
    }

    u64 source_size = type_bitint(src_type) ? type_sizeof(src_type) : DIV_ROUND_UP(src_type->size, 8);
    assert(source_size > src_offset);
    return type_unsigned_carrier(min(source_size - src_offset, u64(8)));
}

static struct HirType *get_fp_type_at_offset(struct HirType *type, u64 offset)
{
    if (offset == 0 && hir_type_is_floating(type))
        return type;

    if (hir_type_is_complex(type)) {
        auto complex = container_of(type, struct HirComplexType, type);

        u64 size = type_sizeof(complex->elem);
        if (offset >= size * 2)
            return nullptr;

        return get_fp_type_at_offset(complex->elem, offset % size);
    }

    if (hir_type_is_record(type)) {
        auto record_ty = container_of(type, struct HirRecordType, type);
        if (record_ty->IsUnion) {
            struct HirFieldInfo *field = type_reduce_union(record_ty);
            return field == nullptr ? nullptr : get_fp_type_at_offset(field->type, offset);
        }

        struct HirFieldInfo *field = type_field_at_offset(record_ty, offset * 8);
        if (field != nullptr)
            return get_fp_type_at_offset(field->type, offset - field->offset / 8);
    }

    if (hir_type_is_array(type)) {
        auto array_ty = container_of(type, struct HirArrayType, type);
        u64 element_size = type_sizeof(array_ty->elem);
        if (element_size > 0)
            return get_fp_type_at_offset(array_ty->elem, offset % element_size);
    }

    return nullptr;
}

static struct HirType *get_sse_type_at_offset(struct HirModule *ctx, struct HirType *abi_type, u64 abi_offset,
                                              struct HirType *src_type, u64 src_offset)
{
    struct HirType *fp = get_fp_type_at_offset(abi_type, abi_offset);
    if (fp == nullptr || fp->kind == HIR_TYPE_F64)
        return hir_type_f64();

    if (fp->kind != HIR_TYPE_F16 && fp->kind != HIR_TYPE_F32)
        return hir_type_f64();

    u64 source_size = DIV_ROUND_UP(src_type->size, 8) - src_offset;
    u64 fp_size = type_sizeof(fp);
    if (source_size <= fp_size)
        return fp;

    struct HirType *next = get_fp_type_at_offset(abi_type, abi_offset + fp_size);
    if (next == nullptr)
        return fp;

    if (fp->kind == HIR_TYPE_F32 && next->kind == HIR_TYPE_F32)
        return hir_type_vector(ctx, hir_type_f32(), 2);

    if (fp->kind != HIR_TYPE_F16 || next->kind != HIR_TYPE_F16)
        return hir_type_vector(ctx, hir_type_f16(), 4);

    struct HirType *third = get_fp_type_at_offset(abi_type, abi_offset + 2 * fp_size);
    return hir_type_vector(ctx, hir_type_f16(), third == nullptr ? 2 : 4);
}

static struct HirType *create_pair_type(struct HirModule *ctx, struct HirType *lo, struct HirType *hi)
{
    u64 hi_start = ALIGN(type_sizeof(lo), hi->alignment);
    assert(hi_start > 0 && hi_start <= 8);

    if (hi_start != 8) {
        if (hir_type_is_floating(lo))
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
    struct HirType *result = hir_type_struct(ctx, 256, 16);
    auto record_ty = container_of(result, struct HirRecordType, type);
    struct HirFieldInfo *real = hir_type_field(ctx, hir_type_f80(), 0, 0, false, false);
    struct HirFieldInfo *imag = hir_type_field(ctx, hir_type_f80(), 0, 128, false, false);
    list_add_tail(&real->node, &record_ty->fields);
    list_add_tail(&imag->node, &record_ty->fields);
    return result;
}

static struct ArgInfo classify_scalar(struct HirType *type)
{
    if (type_promotable_integer(type))
        return abi_init_extend(type);

    return abi_init_direct(nullptr, 0);
}

static struct ArgInfo get_indirect_result(struct HirType *type)
{
    if (hir_type_is_scalar(type) && !type_bitint(type) && !type_illegal_vector(type))
        return classify_scalar(type);

    return abi_init_indirect(true);
}

static struct ArgInfo get_indirect_return_result(struct HirType *type)
{
    if (hir_type_is_scalar(type)) {
        if (type_bitint(type))
            return abi_init_indirect(true);

        return classify_scalar(type);
    }

    return abi_init_indirect(true);
}

struct ArgInfo x86_classify_return(struct HirModule *ctx, struct HirType *type)
{
    enum X86Class lo, hi;
    x86_classify(ctx, type, 0, &lo, &hi);

    assert(hi != X86_MEMORY || lo == X86_MEMORY);
    assert(hi != X86_SSE_UP || lo == X86_SSE);

    struct HirType *result = nullptr;
    switch (lo) {
    case X86_NO_CLASS:
        if (hi == X86_NO_CLASS)
            return abi_init_ignore();

        assert(hi == X86_SSE || hi == X86_INTEGER || hi == X86_X87_UP);
        break;

    case X86_SSE_UP:
    case X86_X87_UP:
        unreachable();

    case X86_MEMORY:
        return get_indirect_return_result(type);

    case X86_INTEGER:
        result = get_integer_type_at_offset(type, 0, type, 0);

        if (hi == X86_NO_CLASS && type_promotable_integer(type))
            return abi_init_extend(type);

        if (hir_type_is_integer(result) && result->size == 128) {
            assert(hi == X86_INTEGER);
            return abi_init_direct(result, 0);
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
        if (lo == X86_NO_CLASS)
            return abi_init_direct(high, 8);

        break;

    case X86_SSE:
        high = get_sse_type_at_offset(ctx, type, 8, type, 8);
        if (lo == X86_NO_CLASS)
            return abi_init_direct(high, 8);

        break;

    case X86_SSE_UP:
        assert(lo == X86_SSE);
        result = hir_type_is_vector(type) ? type : hir_type_f128();
        break;

    case X86_X87_UP:
        if (lo != X86_X87) {
            high = get_sse_type_at_offset(ctx, type, 8, type, 8);
            if (lo == X86_NO_CLASS)
                return abi_init_direct(high, 8);
        }
        break;
    }

    if (high != nullptr)
        result = create_pair_type(ctx, result, high);

    return abi_init_direct(result, 0);
}

static struct ArgInfo x86_classify_argument_type(struct HirModule *ctx, struct HirType *type, size_t *needed_int,
                                                 size_t *needed_sse, enum X86Class *lo, enum X86Class *hi)
{
    x86_classify(ctx, type, 0, lo, hi);

    assert(*hi != X86_MEMORY || *lo == X86_MEMORY);
    assert(*hi != X86_SSE_UP || *lo == X86_SSE);

    *needed_int = 0;
    *needed_sse = 0;
    struct HirType *result = nullptr;

    switch (*lo) {
    case X86_NO_CLASS:
        if (*hi == X86_NO_CLASS)
            return abi_init_ignore();

        assert(*hi == X86_SSE || *hi == X86_INTEGER || *hi == X86_X87_UP);
        break;

    case X86_MEMORY:
    case X86_X87:
    case X86_COMPLEX_X87:
        return get_indirect_result(type);

    case X86_SSE_UP:
    case X86_X87_UP:
        unreachable();

    case X86_INTEGER:
        (*needed_int)++;
        result = get_integer_type_at_offset(type, 0, type, 0);

        if (*hi == X86_NO_CLASS && type_promotable_integer(type))
            return abi_init_extend(type);

        if (hir_type_is_integer(result) && result->size == 128) {
            assert(*hi == X86_INTEGER);
            (*needed_int)++;
            return abi_init_direct(result, 0);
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
        if (*lo == X86_NO_CLASS)
            return abi_init_direct(high, 8);

        break;

    case X86_X87_UP:
    case X86_SSE:
        (*needed_sse)++;
        high = get_sse_type_at_offset(ctx, type, 8, type, 8);
        if (*lo == X86_NO_CLASS)
            return abi_init_direct(high, 8);

        break;

    case X86_SSE_UP:
        assert(*lo == X86_SSE);
        result = hir_type_is_vector(type) ? type : hir_type_f128();
        break;
    }

    if (high != nullptr)
        result = create_pair_type(ctx, result, high);

    return abi_init_direct(result, 0);
}

void x86_compute_info(struct HirModule *ctx, struct FunctionInfo *info)
{
    size_t free_int = ctx->target->num_gpregs;
    size_t free_sse = ctx->target->num_fpregs;

    info->result.info = x86_classify_return(ctx, info->result.type);
    if (info->result.info.kind == Indirect)
        free_int--;

    for (size_t i = 0; i < info->num_args; i++) {
        struct ArgEntry *arg = &info->args[i];

        enum X86Class lo, hi;
        size_t needed_int, needed_sse;
        arg->info = x86_classify_argument_type(ctx, arg->type, &needed_int, &needed_sse, &lo, &hi);

        if (needed_int <= free_int && needed_sse <= free_sse) {
            free_int -= needed_int;
            free_sse -= needed_sse;
            continue;
        }

        arg->info = get_indirect_result(arg->type);
    }
}

static struct MirgenValue *va_arg_offset(struct Mirgen *ctx, struct MirgenValue *addr, struct MirValue *offset)
{
    struct MirValue *result = mir_emit_ptradd(&ctx->builder, addr->real, offset);
    return mirgen_value_new(ctx, result, addr->type);
}

static struct MirgenValue *va_arg_offset_imm(struct Mirgen *ctx, struct MirgenValue *addr, u32 offset)
{
    return va_arg_offset(ctx, addr, mir_emit_integer(ctx->module, mir_type_i32(), u64_to_mpi(offset)));
}

static struct MirgenValue *va_arg_memory(struct Mirgen *ctx, struct MirgenValue *ptr, struct HirType *type)
{
    struct MirgenValue *overflow_arg_area_p = mirgen_get_member(ctx, ptr, 2);
    struct MirgenValue *overflow_arg_area = mirgen_load(ctx, overflow_arg_area_p);

    u64 alignment = max(type->alignment, u64(8));
    if (alignment > 8) {
        struct MirgenValue *biased = va_arg_offset_imm(ctx, overflow_arg_area, alignment - 1);
        struct MirValue *mask = mir_emit_integer(ctx->module, mir_type_i64(), u64_to_mpi(-alignment));
        struct MirValue *aligned = mir_emit_ptrmask(&ctx->builder, biased->real, mask);
        overflow_arg_area = mirgen_value_new(ctx, aligned, biased->type);
    }

    mirgen_store(ctx, overflow_arg_area_p, va_arg_offset_imm(ctx, overflow_arg_area, type_aligned(type, 8)));
    return mirgen_bitcast(ctx, overflow_arg_area, hir_type_pointer(ctx->source, type));
}

static bool x86_class_fp(enum X86Class class)
{
    return class == X86_SSE || class == X86_SSE_UP || class == X86_X87_UP;
}

static struct MirgenValue *va_arg_register_pair(struct Mirgen *ctx, struct MirgenValue *lo, struct MirgenValue *hi,
                                                struct HirType *type, struct HirType *coercion)
{
    auto record = container_of(coercion, struct HirRecordType, type);
    auto lo_type = list_first_entry(&record->fields, struct HirFieldInfo, node);
    auto hi_type = list_next_entry(lo_type, node);

    struct MirgenValue *result = mirgen_alloca(ctx, type);
    struct MirgenValue *fields = mirgen_bitcast(ctx, result, hir_type_pointer(ctx->source, coercion));

    struct MirgenValue *value = mirgen_load(ctx, mirgen_bitcast(ctx, lo, hir_type_pointer(ctx->source, lo_type->type)));
    mirgen_store(ctx, mirgen_get_member(ctx, fields, 0), value);

    value = mirgen_load(ctx, mirgen_bitcast(ctx, hi, hir_type_pointer(ctx->source, hi_type->type)));
    mirgen_store(ctx, mirgen_get_member(ctx, fields, 1), value);

    return result;
}

struct MirgenValue *x86_emit_va_arg(struct Mirgen *ctx, struct MirgenValue *addr, struct HirType *type)
{
    enum X86Class lo, hi;
    size_t needed_int, needed_sse;

    struct ArgInfo abi = x86_classify_argument_type(ctx->source, type, &needed_int, &needed_sse, &lo, &hi);
    if (abi.kind == Ignore)
        return nullptr;

    if (!needed_int && !needed_sse)
        return va_arg_memory(ctx, addr, type);

    struct MirValue *is_inregs = nullptr;
    struct MirgenValue *gp_offset, *gp_offset_p;
    struct MirgenValue *fp_offset, *fp_offset_p;

    if (needed_int > 0) {
        gp_offset_p = mirgen_get_member(ctx, addr, 0);
        gp_offset = mirgen_load(ctx, gp_offset_p);
        is_inregs = mir_emit_icmp_ule_imm(&ctx->builder, gp_offset->real, u64_to_mpi(48 - needed_int * 8));
    }

    if (needed_sse > 0) {
        fp_offset_p = mirgen_get_member(ctx, addr, 1);
        fp_offset = mirgen_load(ctx, fp_offset_p);

        u64 limit = 176 - needed_sse * 16;
        struct MirValue *is_infp = mir_emit_icmp_ule_imm(&ctx->builder, fp_offset->real, u64_to_mpi(limit));
        is_inregs = is_inregs ? mir_emit_band(&ctx->builder, is_inregs, is_infp) : is_infp;
    }

    struct MirBlock *bb_inreg = mir_block_new(&ctx->builder);
    struct MirBlock *bb_inmem = mir_block_new(&ctx->builder);
    struct MirBlock *bb_cont = mir_block_new(&ctx->builder);
    mir_emit_brif(&ctx->builder, is_inregs, bb_inreg, bb_inmem);

    mir_builder_append(&ctx->builder, bb_inreg);
    struct MirgenValue *reg_save_area = mirgen_load(ctx, mirgen_get_member(ctx, addr, 3));

    struct MirgenValue *reg_addr;
    if (needed_int > 0 && needed_sse > 0) {
        assert(abi.kind == Direct);

        struct MirgenValue *gp_addr = va_arg_offset(ctx, reg_save_area, gp_offset->real);
        struct MirgenValue *fp_addr = va_arg_offset(ctx, reg_save_area, fp_offset->real);

        if (x86_class_fp(lo))
            swap(gp_addr, fp_addr);

        reg_addr = va_arg_register_pair(ctx, gp_addr, fp_addr, type, abi.coercion);
    } else if (needed_int > 0 || needed_sse == 1) {
        struct MirValue *offset = needed_int ? gp_offset->real : fp_offset->real;

        u64 size = type_sizeof(type);
        u64 reg_size = needed_int ? needed_int * 8 : 16;

        if ((abi.kind == Direct) && (abi.offset == 8 || reg_size < size)) {
            reg_addr = mirgen_alloca(ctx, type);

            struct MirgenValue *src = va_arg_offset(ctx, reg_save_area, offset);
            struct MirgenValue *value =
                mirgen_load(ctx, mirgen_bitcast(ctx, src, hir_type_pointer(ctx->source, abi.coercion)));

            struct MirgenValue *dst = abi.offset > 0 ? va_arg_offset_imm(ctx, reg_addr, abi.offset) : reg_addr;
            mir_emit_store(&ctx->builder, dst->real, value->real, type->alignment);
        } else {
            reg_addr = va_arg_offset(ctx, reg_save_area, offset);

            if (needed_int && type->alignment > 8) {
                struct MirgenValue *tmp = mirgen_alloca(ctx, type);
                mirgen_memcpy(ctx, tmp, reg_addr, size);
                reg_addr = tmp;
            }
        }
    } else {
        assert(needed_sse == 2);
        assert(abi.kind == Direct);

        struct MirgenValue *lo_addr = va_arg_offset(ctx, reg_save_area, fp_offset->real);
        struct MirValue *offset = mir_emit_integer(ctx->module, mir_type_i64(), u64_to_mpi(16));
        struct MirgenValue *hi_addr = va_arg_offset(ctx, lo_addr, offset);
        reg_addr = va_arg_register_pair(ctx, lo_addr, hi_addr, type, abi.coercion);
    }

    if (needed_int > 0) {
        struct MirValue *next = mir_emit_iadd_imm(&ctx->builder, gp_offset->real, u64_to_mpi(needed_int * 8));
        mirgen_store(ctx, gp_offset_p, mirgen_value_new(ctx, next, gp_offset->type));
    }

    if (needed_sse > 0) {
        struct MirValue *next = mir_emit_iadd_imm(&ctx->builder, fp_offset->real, u64_to_mpi(needed_sse * 16));
        mirgen_store(ctx, fp_offset_p, mirgen_value_new(ctx, next, fp_offset->type));
    }

    struct MirBlock *inreg_pred = ctx->builder.current;
    mir_emit_br(&ctx->builder, bb_cont);

    mir_builder_append(&ctx->builder, bb_inmem);
    struct MirgenValue *overflow_arg_area = va_arg_memory(ctx, addr, type);
    struct MirBlock *inmem_pred = ctx->builder.current;
    mir_emit_br(&ctx->builder, bb_cont);

    mir_builder_append(&ctx->builder, bb_cont);
    struct MirValue *result = mir_emit_phi(&ctx->builder, mir_type_ptr());
    mir_phi_add_incoming(&ctx->builder, result, inreg_pred, reg_addr->real);
    mir_phi_add_incoming(&ctx->builder, result, inmem_pred, overflow_arg_area->real);

    return mirgen_value_new(ctx, result, hir_type_pointer(ctx->source, type));
}
