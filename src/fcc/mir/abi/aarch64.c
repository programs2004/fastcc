#include "aarch64.h"

#include "target.h"

#include "linux/align.h"
#include "linux/math.h"
#include "linux/minmax.h"

#include <assert.h>

static inline u64 type_aligned(struct HirType *type, u64 alignment)
{
    return ALIGN(DIV_ROUND_UP(type->size, 8), alignment);
}

static inline u64 type_sizeof(struct HirType *type)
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
    if (!target_darwin(ctx->module.target))
        return abi_init_direct(nullptr, 0);

    if (type->size >= 32)
        return abi_init_direct(nullptr, 0);

    if (!hir_type_is_bool_or_integer(type))
        return abi_init_direct(nullptr, 0);

    return abi_init_extend(type);
}

static inline bool ispow2(u64 value)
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

static inline struct HirValue imm32(struct HirBuilder *ctx, u32 imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    return hir_emit_integer(module, hir_type_i32(), u64_to_mpi(imm));
}

static inline struct HirValue imm64(struct HirBuilder *ctx, u64 imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    return hir_emit_integer(module, hir_type_i64(), u64_to_mpi(imm));
}

static struct HirValue emit_ptradd(struct HirBuilder *ctx, struct HirValue addr, struct HirValue offset)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirType *ty_ptr = hir_type_pointer(module, hir_type_u8());
    struct HirValue value = hir_emit_bitcast(ctx, addr, ty_ptr);
    struct HirValue result = hir_emit_ptr_stride(ctx, value, offset);
    return hir_emit_bitcast(ctx, result, addr.type);
}

static struct HirValue va_arg_aapcs64(struct HirBuilder *ctx, struct HirValue addr, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct ArgInfo abi = aarch64_classify_argument(module, type);

    if (abi.kind == Ignore)
        return (struct HirValue){};

    size_t num_gp, num_fp;
    struct HirType *member;
    classify_va_arg(type, &abi, &num_gp, &num_fp, &member);

    bool indirect = (abi.kind == Indirect);
    struct HirType *ty_result = hir_type_pointer(module, type);

    if (indirect)
        ty_result = hir_type_pointer(module, ty_result);

    struct MirBlock *bb_step = hir_block_new(ctx);
    struct MirBlock *bb_register = hir_block_new(ctx);
    struct MirBlock *bb_overflow = hir_block_new(ctx);
    struct MirBlock *bb_cont = hir_block_new(ctx);

    const bool is_fpr = num_fp > 0;
    struct HirValue reg_offs_p = hir_emit_get_member(ctx, addr, is_fpr ? 4 : 3);
    struct HirValue reg_offs = hir_emit_load(ctx, reg_offs_p);

    struct HirValue is_overflow = hir_emit_ge(ctx, reg_offs, imm32(ctx, 0));
    hir_emit_brif(ctx, is_overflow, bb_overflow, bb_step);

    hir_builder_append(ctx, bb_step);
    u64 alignment = max(type->alignment, u64(8));

    if (!is_fpr && !indirect && alignment > 8) {
        reg_offs = hir_emit_add(ctx, reg_offs, imm32(ctx, alignment - 1));
        reg_offs = hir_emit_and(ctx, reg_offs, imm32(ctx, -alignment));
    }

    struct HirValue next = hir_emit_add(ctx, reg_offs, imm32(ctx, is_fpr ? num_fp * 16 : num_gp * 8));
    hir_emit_store(ctx, reg_offs_p, next);

    struct HirValue is_register = hir_emit_le(ctx, next, imm32(ctx, 0));
    hir_emit_brif(ctx, is_register, bb_register, bb_overflow);

    hir_builder_append(ctx, bb_register);
    struct HirValue reg_top_p = hir_emit_get_member(ctx, addr, is_fpr ? 2 : 1);
    struct HirValue reg_top = hir_emit_load(ctx, reg_top_p);
    struct HirValue reg_addr = emit_ptradd(ctx, reg_top, reg_offs);

    if (num_fp > 1) {
        struct HirValue result = hir_emit_alloca(ctx, abi.coercion);

        for (size_t i = 0; i < num_fp; i++) {
            struct HirValue src = emit_ptradd(ctx, reg_addr, imm64(ctx, i * 16));
            src = hir_emit_bitcast(ctx, src, hir_type_pointer(module, member));

            struct HirValue dst = hir_emit_get_element(ctx, result, imm64(ctx, i));
            struct HirValue value = hir_emit_load(ctx, src);
            hir_emit_store(ctx, dst, value);
        }

        reg_addr = hir_emit_bitcast(ctx, result, ty_result);
    } else {
        reg_addr = hir_emit_bitcast(ctx, reg_addr, ty_result);
    }

    struct MirBlock *register_pred = ctx->builder.current;
    hir_emit_br(ctx, bb_cont);

    hir_builder_append(ctx, bb_overflow);
    struct HirValue stack_p = hir_emit_get_member(ctx, addr, 0);
    struct HirValue stack = hir_emit_load(ctx, stack_p);

    if (!indirect && alignment > 8) {
        stack = emit_ptradd(ctx, stack, imm32(ctx, alignment - 1));
        stack = hir_emit_ptrmask(ctx, stack, imm64(ctx, -alignment));
    }

    u64 size = indirect ? 8 : type_aligned(type, alignment);
    struct HirValue next_stack = emit_ptradd(ctx, stack, imm64(ctx, size));
    hir_emit_store(ctx, stack_p, next_stack);

    stack = hir_emit_bitcast(ctx, stack, ty_result);
    struct MirBlock *overflow_pred = ctx->builder.current;
    hir_emit_br(ctx, bb_cont);

    hir_builder_append(ctx, bb_cont);

    struct HirValue result = hir_emit_phi(ctx, ty_result);
    hir_phi_add_incoming(ctx, result, register_pred, reg_addr);
    hir_phi_add_incoming(ctx, result, overflow_pred, stack);

    if (indirect) {
        result = hir_emit_load(ctx, result);
    }

    return result;
}

static struct HirValue va_arg_apple_aapcs64(struct HirBuilder *ctx, struct HirValue addr, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);

    // note: MIR's va_arg doesn't support aggregates or illegal vector types like LLVM.
    bool illegal = hir_type_is_vector(type) && !type_legal_vector(container_of(type, struct HirVectorType, type));
    if (hir_type_is_scalar(type) && !illegal) {
        struct HirValue alloca = hir_emit_alloca(ctx, type);
        struct MirType *conv = hir_type_convert(module, type);
        struct MirValue *value = mir_emit_va_arg(&ctx->builder, addr.real, conv, type->alignment);
        mir_emit_store(&ctx->builder, alloca.real, value, type->alignment);
        return alloca;
    }

    struct ArgInfo abi = aarch64_classify_argument(module, type);
    if (abi.kind == Ignore)
        return (struct HirValue){};

    struct HirValue result = hir_emit_load(ctx, addr);
    if (abi.kind == Indirect) {
        struct HirValue next = emit_ptradd(ctx, result, imm64(ctx, 8));
        hir_emit_store(ctx, addr, next);

        struct HirType *ty_ptr = hir_type_pointer(module, type);
        result = hir_emit_bitcast(ctx, result, hir_type_pointer(module, ty_ptr));

        return hir_emit_load(ctx, result);
    }

    u64 alignment = max(type->alignment, u64(8));
    if (alignment > 8) {
        result = emit_ptradd(ctx, result, imm32(ctx, alignment - 1));
        result = hir_emit_ptrmask(ctx, result, imm64(ctx, -alignment));
    }

    u64 size = type_aligned(type, alignment);
    struct HirValue next = emit_ptradd(ctx, result, imm64(ctx, size));
    hir_emit_store(ctx, addr, next);

    result = hir_emit_bitcast(ctx, result, hir_type_pointer(module, type));
    return result;
}

struct HirValue aarch64_emit_va_arg(struct HirBuilder *ctx, struct HirValue addr, struct HirType *type)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    if (target_apple_aarch64(module->module.target))
        return va_arg_apple_aapcs64(ctx, addr, type);

    return va_arg_aapcs64(ctx, addr, type);
}
