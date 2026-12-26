#include "aarch64.h"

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

static bool type_empty(struct HirType *type)
{
    if (hir_type_is_array(type)) {
        auto array_ty = container_of(type, struct HirArrayType, type);
        return array_ty->count == 0 || type_empty(array_ty->elem);
    }

    if (hir_type_is_record(type)) {
        auto record_ty = container_of(type, struct HirRecordType, type);

        struct HirFieldInfo *it;
        list_for_each_entry (it, &record_ty->fields, node) {
            if (!type_empty(it->type))
                return false;

            if (it->IsBitField && it->size != 0)
                return false;
        }

        return true;
    }

    return type->size == 0;
}

static bool type_same(struct HirType *lhs, struct HirType *rhs)
{
    if (lhs->kind != rhs->kind || lhs->size != rhs->size)
        return false;

    if (hir_type_is_integer(lhs)) {
        auto lhs_ty = container_of(lhs, struct HirIntegerType, type);
        auto rhs_ty = container_of(rhs, struct HirIntegerType, type);
        return lhs_ty->IsBitInt == rhs_ty->IsBitInt && lhs_ty->IsSigned == rhs_ty->IsSigned;
    }

    if (hir_type_is_vector(lhs)) {
        auto lhs_ty = container_of(lhs, struct HirVectorType, type);
        auto rhs_ty = container_of(rhs, struct HirVectorType, type);
        return lhs_ty->count == rhs_ty->count && type_same(lhs_ty->elem, rhs_ty->elem);
    }

    return true;
}

static bool type_collect_homogeneous(struct HirType *type, struct HirType **member, size_t *count)
{
    if (hir_type_is_array(type)) {
        auto array_ty = container_of(type, struct HirArrayType, type);
        if (array_ty->count == 0)
            return false;

        if (!type_collect_homogeneous(array_ty->elem, member, count))
            return false;

        *count *= array_ty->count;
        return true;
    }

    if (hir_type_is_complex(type)) {
        auto complex_ty = container_of(type, struct HirComplexType, type);
        if (!type_collect_homogeneous(complex_ty->elem, member, count))
            return false;

        *count *= 2;
        return true;
    }

    if (hir_type_is_record(type)) {
        auto record_ty = container_of(type, struct HirRecordType, type);
        *count = 0;

        struct HirFieldInfo *it;
        list_for_each_entry (it, &record_ty->fields, node) {
            struct HirType *field = it->type;
            while (hir_type_is_array(field)) {
                auto array_ty = container_of(field, struct HirArrayType, type);
                if (array_ty->count == 0)
                    return false;

                field = array_ty->elem;
            }

            if (type_empty(field))
                continue;

            if (it->IsBitField && it->size == 0)
                continue;

            size_t members = 0;
            if (!type_collect_homogeneous(it->type, member, &members))
                return false;

            if (record_ty->IsUnion) {
                *count = max(*count, members);
            } else {
                *count += members;
            }
        }

        return true;
    }

    if (hir_type_is_floating(type)) {
        if (*member == nullptr)
            *member = type;

        if (!type_same(type, *member))
            return false;

        *count = 1;
        return true;
    }

    if (hir_type_is_vector(type)) {
        if (type->size != 64 && type->size != 128)
            return false;

        if (*member == nullptr)
            *member = type;

        if (!type_same(type, *member))
            return false;

        *count = 1;
        return true;
    }

    return false;
}

static bool type_homogeneous(struct HirType *type, struct HirType **member, size_t *count)
{
    *count = 0;
    *member = nullptr;

    if (!type_collect_homogeneous(type, member, count))
        return false;

    if (*count == 0 || *count > 4)
        return false;

    return (*member)->size * *count == type->size;
}

static bool type_contains_only_pointers(struct HirType *type)
{
    if (type_empty(type))
        return false;

    if (!hir_type_is_record(type))
        return false;

    auto record_ty = container_of(type, struct HirRecordType, type);

    struct HirFieldInfo *it;
    list_for_each_entry (it, &record_ty->fields, node) {
        if (it->IsBitField)
            return false;

        struct HirType *field = it->type;
        while (hir_type_is_array(field)) {
            auto array_ty = container_of(field, struct HirArrayType, type);
            if (array_ty->count == 0)
                return false;

            field = array_ty->elem;
        }

        if (hir_type_is_pointer(field))
            continue;

        if (!type_contains_only_pointers(field))
            return false;
    }

    return true;
}

static struct HirType *classify_small_return(struct HirModule *ctx, struct HirType *type)
{
    u64 size = type_sizeof(type);
    if (size <= 1)
        return hir_type_i8();

    if (size <= 2)
        return hir_type_i16();

    if (size <= 4)
        return hir_type_i32();

    if (size <= 8)
        return hir_type_i64();

    if (type->alignment == 16)
        return hir_type_i128();

    return hir_type_array(ctx, hir_type_i64(), 2);
}

static struct HirType *classify_small_argument(struct HirModule *ctx, struct HirType *type)
{
    u64 alignment = max(type->alignment, u64(8));
    if (alignment == 16)
        return hir_type_i128();

    struct HirType *base;
    if (type_contains_only_pointers(type))
        base = hir_type_pointer(ctx, hir_type_void());
    else
        base = hir_type_i64();

    u64 size = type_aligned(type, alignment);
    if (size == alignment)
        return base;

    u64 num_elems = size / alignment;
    return hir_type_array(ctx, base, num_elems);
}

static struct ArgInfo classify_scalar(struct HirModule *ctx, struct HirType *type)
{
    if (!target_darwin(ctx->target))
        return abi_init_direct(nullptr, 0);

    if (type->size >= 32)
        return abi_init_direct(nullptr, 0);

    if (!hir_type_is_bool_or_integer(type))
        return abi_init_direct(nullptr, 0);

    return abi_init_extend(type);
}

static bool ispow2(u64 value)
{
    return value != 0 && (value & (value - 1)) == 0;
}

static bool type_legal_vector(struct HirVectorType *type)
{
    if (!ispow2(type->count))
        return false;

    return type->size == 64 || (type->size == 128 && type->count != 1);
}

static struct ArgInfo classify_vector_argument(struct HirModule *ctx, struct HirVectorType *type)
{
    if (type_legal_vector(type))
        return abi_init_direct(nullptr, 0);

    if (type->size <= 32)
        return abi_init_direct(hir_type_i32(), 0);

    if (type->size == 64 || type->size == 128) {
        struct HirType *coercion = hir_type_vector(ctx, hir_type_i32(), type->size / 32);
        return abi_init_direct(coercion, 0);
    }

    return abi_init_indirect(false);
}

struct ArgInfo aarch64_classify_return(struct HirModule *ctx, struct HirType *type)
{
    if (type_empty(type))
        return abi_init_ignore();

    if (hir_type_is_vector(type)) {
        if (type->size > 128)
            return abi_init_indirect(false);

        return abi_init_direct(nullptr, 0);
    }

    if (hir_type_is_scalar(type)) {
        assert(type->size <= 128);
        return classify_scalar(ctx, type);
    }

    size_t count;
    struct HirType *member;

    if (type_homogeneous(type, &member, &count))
        return abi_init_direct(nullptr, 0);

    u64 size = type_sizeof(type);
    if (size > 16)
        return abi_init_indirect(false);

    struct HirType *coercion = classify_small_return(ctx, type);
    return abi_init_direct(coercion, 0);
}

static struct ArgInfo aarch64_classify_argument(struct HirModule *ctx, struct HirType *type)
{
    if (type_empty(type))
        return abi_init_ignore();

    if (hir_type_is_vector(type)) {
        auto vector_ty = container_of(type, struct HirVectorType, type);
        return classify_vector_argument(ctx, vector_ty);
    }

    if (hir_type_is_scalar(type)) {
        assert(type->size <= 128);
        return classify_scalar(ctx, type);
    }

    size_t count;
    struct HirType *member;

    if (type_homogeneous(type, &member, &count)) {
        struct HirType *coercion = hir_type_array(ctx, member, count);
        return abi_init_direct(coercion, 0);
    }

    u64 size = type_sizeof(type);
    if (size > 16)
        return abi_init_indirect(false);

    struct HirType *coercion = classify_small_argument(ctx, type);
    return abi_init_direct(coercion, 0);
}

void aarch64_compute_info(struct HirModule *ctx, struct FunctionInfo *info)
{
    info->result.info = aarch64_classify_return(ctx, info->result.type);
    for (size_t i = 0; i < info->num_args; i++) {
        info->args[i].info = aarch64_classify_argument(ctx, info->args[i].type);
    }
}

static void classify_va_arg(struct HirType *type, struct ArgInfo *abi, size_t *num_gp, size_t *num_fp,
                            struct HirType **member)
{
    *num_gp = 0;
    *num_fp = 0;
    *member = nullptr;

    if (abi->kind == Indirect) {
        *num_gp = 1;
        return;
    }

    struct HirType *coercion = abi->coercion ? abi->coercion : type;
    if (hir_type_is_floating(coercion)) {
        *num_fp = 1;
        *member = coercion;
        return;
    }

    if (hir_type_is_vector(coercion)) {
        *num_fp = 1;
        *member = coercion;
        return;
    }

    if (hir_type_is_array(coercion)) {
        auto array = container_of(coercion, struct HirArrayType, type);
        if (hir_type_is_floating(array->elem) || hir_type_is_vector(array->elem)) {
            *member = array->elem;
            *num_fp = array->count;
        } else {
            *num_gp = array->count;
        }
        return;
    }

    u64 alignment = max(coercion->alignment, u64(8));
    *num_gp = type_aligned(coercion, alignment) / 8;
}

static struct MirgenValue *va_arg_offset(struct Mirgen *ctx, struct MirgenValue *addr, struct MirValue *offset)
{
    struct MirValue *result = mir_emit_ptradd(&ctx->builder, addr->real, offset);
    return mirgen_value_new(ctx, result, addr->type);
}

static struct MirgenValue *va_arg_offset_imm(struct Mirgen *ctx, struct MirgenValue *addr, u64 offset)
{
    return va_arg_offset(ctx, addr, mir_emit_integer(ctx->module, mir_type_i64(), u64_to_mpi(offset)));
}

static struct MirgenValue *va_arg_align(struct Mirgen *ctx, struct MirgenValue *addr, u64 alignment)
{
    struct MirValue *bias = mir_emit_integer(ctx->module, mir_type_i32(), u64_to_mpi(alignment - 1));
    struct MirValue *mask = mir_emit_integer(ctx->module, mir_type_i64(), u64_to_mpi(-alignment));

    addr = va_arg_offset(ctx, addr, bias);
    return mirgen_value_new(ctx, mir_emit_ptrmask(&ctx->builder, addr->real, mask), addr->type);
}

static struct MirgenValue *va_arg_aapcs64(struct Mirgen *ctx, struct MirgenValue *addr, struct HirType *type)
{
    struct ArgInfo abi = aarch64_classify_argument(ctx->source, type);
    if (abi.kind == Ignore)
        return nullptr;

    size_t num_gp, num_fp;
    struct HirType *member;
    classify_va_arg(type, &abi, &num_gp, &num_fp, &member);

    bool indirect = (abi.kind == Indirect);
    struct HirType *ty_result = hir_type_pointer(ctx->source, type);

    if (indirect) {
        ty_result = hir_type_pointer(ctx->source, ty_result);
    }

    struct MirBlock *bb_step = mir_block_new(&ctx->builder);
    struct MirBlock *bb_register = mir_block_new(&ctx->builder);
    struct MirBlock *bb_overflow = mir_block_new(&ctx->builder);
    struct MirBlock *bb_cont = mir_block_new(&ctx->builder);

    const bool is_fpr = num_fp > 0;
    struct MirgenValue *reg_offs_p = mirgen_get_member(ctx, addr, is_fpr ? 4 : 3);
    struct MirgenValue *reg_offs = mirgen_load(ctx, reg_offs_p);
    struct MirValue *offset = reg_offs->real;

    struct MirValue *is_overflow = mir_emit_icmp_sge_imm(&ctx->builder, offset, u64_to_mpi(0));
    mir_emit_brif(&ctx->builder, is_overflow, bb_overflow, bb_step);

    mir_builder_append(&ctx->builder, bb_step);
    u64 alignment = max(type->alignment, u64(8));

    if (!is_fpr && !indirect && alignment > 8) {
        offset = mir_emit_iadd_imm(&ctx->builder, offset, u64_to_mpi(alignment - 1));
        offset = mir_emit_band_imm(&ctx->builder, offset, u64_to_mpi(-alignment));
    }

    u64 reg_size = is_fpr ? num_fp * 16 : num_gp * 8;
    struct MirValue *next = mir_emit_iadd_imm(&ctx->builder, offset, u64_to_mpi(reg_size));
    mirgen_store(ctx, reg_offs_p, mirgen_value_new(ctx, next, reg_offs->type));

    struct MirValue *is_register = mir_emit_icmp_sle_imm(&ctx->builder, next, u64_to_mpi(0));
    mir_emit_brif(&ctx->builder, is_register, bb_register, bb_overflow);

    mir_builder_append(&ctx->builder, bb_register);
    struct MirgenValue *reg_top_p = mirgen_get_member(ctx, addr, is_fpr ? 2 : 1);
    struct MirgenValue *reg_addr = va_arg_offset(ctx, mirgen_load(ctx, reg_top_p), offset);

    if (num_fp > 1) {
        struct MirgenValue *result = mirgen_alloca(ctx, abi.coercion);
        reg_addr = mirgen_bitcast(ctx, reg_addr, hir_type_pointer(ctx->source, member));

        for (size_t i = 0; i < num_fp; i++) {
            struct MirgenValue *src = va_arg_offset_imm(ctx, reg_addr, i * 16);

            struct MirValue *index = mir_emit_integer(ctx->module, mir_type_i64(), u64_to_mpi(i));
            struct MirgenValue *dst = mirgen_get_element(ctx, result, index);
            mirgen_store(ctx, dst, mirgen_load(ctx, src));
        }

        reg_addr = result;
    }

    struct MirBlock *register_pred = ctx->builder.current;
    mir_emit_br(&ctx->builder, bb_cont);

    mir_builder_append(&ctx->builder, bb_overflow);
    struct MirgenValue *stack_p = mirgen_get_member(ctx, addr, 0);
    struct MirgenValue *stack = mirgen_load(ctx, stack_p);

    if (!indirect && alignment > 8) {
        stack = va_arg_align(ctx, stack, alignment);
    }

    u64 size = indirect ? 8 : type_aligned(type, alignment);
    mirgen_store(ctx, stack_p, va_arg_offset_imm(ctx, stack, size));

    struct MirBlock *overflow_pred = ctx->builder.current;
    mir_emit_br(&ctx->builder, bb_cont);

    mir_builder_append(&ctx->builder, bb_cont);

    struct MirValue *phi = mir_emit_phi(&ctx->builder, mirgen_type(ctx, ty_result));
    mir_phi_add_incoming(&ctx->builder, phi, register_pred, reg_addr->real);
    mir_phi_add_incoming(&ctx->builder, phi, overflow_pred, stack->real);

    struct MirgenValue *result = mirgen_value_new(ctx, phi, ty_result);
    return indirect ? mirgen_load(ctx, result) : result;
}

static struct MirgenValue *va_arg_apple_aapcs64(struct Mirgen *ctx, struct MirgenValue *addr, struct HirType *type)
{
    struct HirType *ty_result = hir_type_pointer(ctx->source, type);

    // note: MIR's va_arg doesn't support aggregates or illegal vector types like LLVM.
    bool illegal = hir_type_is_vector(type) && !type_legal_vector(container_of(type, struct HirVectorType, type));
    if (hir_type_is_scalar(type) && !illegal) {
        struct MirgenValue *alloca = mirgen_alloca(ctx, type);
        struct MirValue *value = mir_emit_va_arg(&ctx->builder, addr->real, mirgen_type(ctx, type), type->alignment);
        mir_emit_store(&ctx->builder, alloca->real, value, type->alignment);
        return alloca;
    }

    struct ArgInfo abi = aarch64_classify_argument(ctx->source, type);
    if (abi.kind == Ignore)
        return nullptr;

    struct MirgenValue *result = mirgen_load(ctx, addr);
    if (abi.kind == Indirect) {
        mirgen_store(ctx, addr, va_arg_offset_imm(ctx, result, 8));
        return mirgen_load(ctx, mirgen_bitcast(ctx, result, hir_type_pointer(ctx->source, ty_result)));
    }

    u64 alignment = max(type->alignment, u64(8));
    if (alignment > 8) {
        result = va_arg_align(ctx, result, alignment);
    }

    mirgen_store(ctx, addr, va_arg_offset_imm(ctx, result, type_aligned(type, alignment)));
    return mirgen_bitcast(ctx, result, ty_result);
}

struct MirgenValue *aarch64_emit_va_arg(struct Mirgen *ctx, struct MirgenValue *addr, struct HirType *type)
{
    if (target_apple_aarch64(ctx->module->target))
        return va_arg_apple_aapcs64(ctx, addr, type);

    return va_arg_aapcs64(ctx, addr, type);
}
