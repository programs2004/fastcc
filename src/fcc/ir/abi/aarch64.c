#include "aarch64.h"

#include "align.h"
#include "array_size.h"
#include "minmax.h"
#include "target.h"

#include <assert.h>

static inline size_t type_aligned(struct HirType *type, size_t alignment)
{
    return ALIGN((type->size + 7) / 8, alignment);
}

static inline size_t type_sizeof(struct HirType *type)
{
    return type_aligned(type, type->alignment);
}

static bool type_empty(struct HirType *type)
{
    if (type_array(type)) {
        auto array_ty = container_of(type, struct HirArrayType, type);
        return array_ty->num_elems == 0 || type_empty(array_ty->elem);
    }

    if (type_record(type)) {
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

    if (type_floating(lhs)) {
        auto lhs_ty = container_of(lhs, struct HirFloatType, type);
        auto rhs_ty = container_of(rhs, struct HirFloatType, type);
        return lhs_ty->Semantics == rhs_ty->Semantics;
    }

    if (type_integer(lhs)) {
        auto lhs_ty = container_of(lhs, struct HirIntegerType, type);
        auto rhs_ty = container_of(rhs, struct HirIntegerType, type);
        return lhs_ty->IsBitInt == rhs_ty->IsBitInt && lhs_ty->IsSigned == rhs_ty->IsSigned;
    }

    if (type_vector(lhs)) {
        auto lhs_ty = container_of(lhs, struct HirVectorType, type);
        auto rhs_ty = container_of(rhs, struct HirVectorType, type);
        return lhs_ty->num_elems == rhs_ty->num_elems && type_same(lhs_ty->elem, rhs_ty->elem);
    }

    return true;
}

static bool type_collect_homogeneous(struct HirType *type, struct HirType **member, size_t *count)
{
    if (type_array(type)) {
        auto array_ty = container_of(type, struct HirArrayType, type);
        if (array_ty->num_elems == 0)
            return false;

        if (!type_collect_homogeneous(array_ty->elem, member, count))
            return false;

        *count *= array_ty->num_elems;
        return true;
    }

    if (type_complex(type)) {
        auto complex_ty = container_of(type, struct HirComplexType, type);
        if (!type_collect_homogeneous(complex_ty->elem, member, count))
            return false;

        *count *= 2;
        return true;
    }

    if (type_record(type)) {
        auto record_ty = container_of(type, struct HirRecordType, type);
        *count = 0;

        struct HirFieldInfo *it;
        list_for_each_entry (it, &record_ty->fields, node) {
            struct HirType *field = it->type;
            while (type_array(field)) {
                auto array_ty = container_of(field, struct HirArrayType, type);
                if (array_ty->num_elems == 0)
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

    if (type_floating(type)) {
        if (*member == nullptr)
            *member = type;

        auto new = container_of(type, struct HirFloatType, type);
        auto old = container_of(*member, struct HirFloatType, type);
        if (new->Semantics != old->Semantics)
            return false;

        *count = 1;
        return true;
    }

    if (type_vector(type)) {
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

    if (!type_record(type))
        return false;

    auto record_ty = container_of(type, struct HirRecordType, type);

    struct HirFieldInfo *it;
    list_for_each_entry (it, &record_ty->fields, node) {
        if (it->IsBitField)
            return false;

        struct HirType *field = it->type;
        while (type_array(field)) {
            auto array_ty = container_of(field, struct HirArrayType, type);
            if (array_ty->num_elems == 0)
                return false;

            field = array_ty->elem;
        }

        if (type_pointer(field))
            continue;

        if (!type_contains_only_pointers(field))
            return false;
    }

    return true;
}

static struct HirType *classify_small_return(struct HirModule *ctx, struct HirType *type)
{
    size_t size = type_sizeof(type);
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

    return hir_type_array(ctx, hir_type_i64(), 2, 128);
}

static struct HirType *classify_small_argument(struct HirModule *ctx, struct HirType *type)
{
    size_t alignment = max(type->alignment, zu(8));
    if (alignment == 16)
        return hir_type_i128();

    struct HirType *base;
    if (type_contains_only_pointers(type))
        base = hir_type_pointer(ctx, hir_type_void());
    else
        base = hir_type_i64();

    size_t size = type_aligned(type, alignment);
    if (size == alignment)
        return base;

    size_t num_elems = size / alignment;
    return hir_type_array(ctx, base, num_elems, size * 8);
}

static void classify_scalar(struct HirModule *ctx, struct HirType *type, struct HirAbiInfo *abi)
{
    if (!target_darwin(ctx->target)) {
        abi_init_direct(abi, nullptr, 0);
        return;
    }

    if (type->size >= 32) {
        abi_init_direct(abi, nullptr, 0);
        return;
    }

    if (!type_integer(type)) {
        abi_init_direct(abi, nullptr, 0);
        return;
    }

    abi_init_extend(abi, type);
}

static inline bool ispow2(size_t value)
{
    return value != 0 && (value & (value - 1)) == 0;
}

static bool type_legal_vector(struct HirVectorType *type)
{
    if (!ispow2(type->num_elems))
        return false;

    return type->size == 64 || (type->size == 128 && type->num_elems != 1);
}

static void classify_vector_argument(struct HirModule *ctx, struct HirVectorType *type, struct HirAbiInfo *abi)
{
    if (type_legal_vector(type)) {
        abi_init_direct(abi, nullptr, 0);
        return;
    }

    if (type->size <= 32) {
        abi_init_direct(abi, hir_type_i32(), 0);
        return;
    }

    if (type->size == 64 || type->size == 128) {
        struct HirType *coercion = hir_type_vector(ctx, hir_type_i32(), type->size / 32);
        abi_init_direct(abi, coercion, 0);
        return;
    }

    abi_init_indirect(abi, false);
}

void aarch64_classify_return(struct HirModule *ctx, struct HirType *type, struct HirAbiInfo *abi)
{
    if (type_empty(type)) {
        abi_init_ignore(abi);
        return;
    }

    if (type_vector(type)) {
        if (type->size > 128)
            abi_init_indirect(abi, false);
        else
            abi_init_direct(abi, nullptr, 0);
        return;
    }

    if (type_scalar(type)) {
        assert(type->size <= 128);
        classify_scalar(ctx, type, abi);
        return;
    }

    size_t count;
    struct HirType *member;

    if (type_homogeneous(type, &member, &count)) {
        abi_init_direct(abi, nullptr, 0);
        return;
    }

    size_t size = type_sizeof(type);
    if (size > 16) {
        abi_init_indirect(abi, false);
        return;
    }

    struct HirType *coercion = classify_small_return(ctx, type);
    abi_init_direct(abi, coercion, 0);
}

void aarch64_classify_argument(struct HirModule *ctx, struct HirType *type, struct HirAbiInfo *abi)
{
    if (type_empty(type)) {
        abi_init_ignore(abi);
        return;
    }

    if (type_vector(type)) {
        auto vector_ty = container_of(type, struct HirVectorType, type);
        classify_vector_argument(ctx, vector_ty, abi);
        return;
    }

    if (type_scalar(type)) {
        assert(type->size <= 128);
        classify_scalar(ctx, type, abi);
        return;
    }

    size_t count;
    struct HirType *member;

    if (type_homogeneous(type, &member, &count)) {
        size_t size = member->size * count;
        struct HirType *coercion = hir_type_array(ctx, member, count, size);
        abi_init_direct(abi, coercion, 0);
        return;
    }

    size_t size = type_sizeof(type);
    if (size > 16) {
        abi_init_indirect(abi, false);
        return;
    }

    struct HirType *coercion = classify_small_argument(ctx, type);
    abi_init_direct(abi, coercion, 0);
}

static void classify_va_arg(struct HirType *type, struct HirAbiInfo *abi, size_t *num_gp, size_t *num_fp,
                            struct HirType **member)
{
    *num_gp = 0;
    *num_fp = 0;
    *member = nullptr;

    if (abi->kind == HIR_ABI_INDIRECT) {
        *num_gp = 1;
        return;
    }

    struct HirType *coercion = abi->coercion ? abi->coercion : type;
    if (type_floating(coercion)) {
        *num_fp = 1;
        *member = coercion;
        return;
    }

    if (type_vector(coercion)) {
        *num_fp = 1;
        *member = coercion;
        return;
    }

    if (type_array(coercion)) {
        auto array = container_of(coercion, struct HirArrayType, type);
        if (type_floating(array->elem) || type_vector(array->elem)) {
            *member = array->elem;
            *num_fp = array->num_elems;
        } else {
            *num_gp = array->num_elems;
        }
        return;
    }

    size_t alignment = max(coercion->alignment, zu(8));
    *num_gp = type_aligned(coercion, alignment) / 8;
}

static struct MirStructType *mir_type_va_list(struct MirModule *ctx)
{
    struct MirType *ty_ptr = mir_type_ptr();
    struct MirType *ty_i32 = mir_type_i32();
    struct MirType *fields[] = {ty_ptr, ty_ptr, ty_ptr, ty_i32, ty_i32};
    return mir_type_struct(ctx, fields, ARRAY_SIZE(fields));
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

static inline struct MirValue *emit_icmp_sge_imm(struct MirBuilder *ctx, struct MirValue *lhs, u64 rhs)
{
    struct MirValue *imm = mir_value_iconst(ctx->module, lhs->type, mpi(rhs));
    return mir_emit_icmp_sge(ctx, lhs, imm);
}

static inline struct MirValue *emit_icmp_sle_imm(struct MirBuilder *ctx, struct MirValue *lhs, u64 rhs)
{
    struct MirValue *imm = mir_value_iconst(ctx->module, lhs->type, mpi(rhs));
    return mir_emit_icmp_sle(ctx, lhs, imm);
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

static struct MirValue *va_arg_aapcs64(struct HirModule *module, struct MirBuilder *ctx, struct MirValue *ptr,
                                       struct HirType *type)
{
    struct HirAbiInfo abi;
    aarch64_classify_argument(module, type, &abi);

    if (abi.kind == HIR_ABI_IGNORE)
        return nullptr;

    size_t num_gp, num_fp;
    struct HirType *member;
    classify_va_arg(type, &abi, &num_gp, &num_fp, &member);

    struct MirBlock *bb_step = mir_block_new(ctx, nullptr, 0);
    struct MirBlock *bb_register = mir_block_new(ctx, nullptr, 0);
    struct MirBlock *bb_overflow = mir_block_new(ctx, nullptr, 0);

    struct MirType *ty_ptr = mir_type_ptr();
    struct MirBlock *bb_next = mir_block_new(ctx, &ty_ptr, 1);

    const bool is_fpr = num_fp > 0;
    struct MirStructType *ty_va_list = mir_type_va_list(&module->module);

    struct MirValue *reg_offs_p = mir_emit_struct_gep(ctx, ty_va_list, ptr, is_fpr ? 4 : 3);
    struct MirValue *reg_offs = mir_emit_load(ctx, mir_type_i32(), reg_offs_p, 0, is_fpr ? 4 : 8);
    struct MirValue *is_overflow = emit_icmp_sge_imm(ctx, reg_offs, 0);
    mir_emit_brif(ctx, is_overflow, bb_overflow, bb_step, nullptr, nullptr);

    mir_builder_append(ctx, bb_step);
    bool indirect = (abi.kind == HIR_ABI_INDIRECT);
    size_t alignment = max(type->alignment, zu(8));

    if (!is_fpr && !indirect && alignment > 8) {
        reg_offs = emit_iadd_imm(ctx, reg_offs, alignment - 1);
        struct MirValue *mask = mir_value_iconst(ctx->module, reg_offs->type, mpi(-alignment));
        reg_offs = mir_emit_band(ctx, reg_offs, mask);
    }

    struct MirValue *next = emit_iadd_imm(ctx, reg_offs, is_fpr ? num_fp * 16 : num_gp * 8);
    mir_emit_store(ctx, reg_offs_p, next, 0, is_fpr ? 4 : 8);
    struct MirValue *is_register = emit_icmp_sle_imm(ctx, next, 0);
    mir_emit_brif(ctx, is_register, bb_register, bb_overflow, nullptr, nullptr);

    mir_builder_append(ctx, bb_register);
    struct MirValue *reg_top_p = mir_emit_struct_gep(ctx, ty_va_list, ptr, is_fpr ? 2 : 1);
    struct MirValue *reg_top = mir_emit_load(ctx, ty_ptr, reg_top_p, 0, 8);
    struct MirValue *reg_addr = emit_ptradd(ctx, reg_top, reg_offs);

    if (num_fp > 1) {
        struct MirType *member_type = hir_type_convert(module, member);
        struct MirType *coercion_to_type = hir_type_convert(module, abi.coercion);

        auto array_ty = container_of(coercion_to_type, struct MirArrayType, type);
        struct MirValue *addr = mir_emit_alloca(ctx, coercion_to_type, type->alignment);

        for (size_t i = 0; i < num_fp; i++) {
            struct MirValue *src = emit_ptradd_imm64(ctx, reg_addr, i * 16);
            struct MirValue *index = emit_iconst64(ctx, i);
            struct MirValue *dst = mir_emit_array_gep(ctx, array_ty, addr, index);
            struct MirValue *value = mir_emit_load(ctx, member_type, src, 0, 16);
            mir_emit_store(ctx, dst, value, 0, member->alignment);
        }

        mir_emit_br(ctx, bb_next, &addr);
    } else {
        mir_emit_br(ctx, bb_next, &reg_addr);
    }

    mir_builder_append(ctx, bb_overflow);
    struct MirValue *stack_p = mir_emit_struct_gep(ctx, ty_va_list, ptr, 0);
    struct MirValue *stack = mir_emit_load(ctx, ty_ptr, stack_p, 0, 8);

    if (!indirect && alignment > 8) {
        stack = emit_ptradd_imm32(ctx, stack, alignment - 1);
        struct MirValue *mask = emit_iconst64(ctx, -alignment);
        stack = mir_emit_ptrmask(ctx, stack, mask);
    }

    size_t size = indirect ? 8 : type_aligned(type, alignment);
    struct MirValue *next_stack = emit_ptradd_imm64(ctx, stack, size);
    mir_emit_store(ctx, stack_p, next_stack, 0, 8);
    mir_emit_br(ctx, bb_next, &stack);

    mir_builder_append(ctx, bb_next);
    auto param = list_first_entry(&bb_next->params, struct MirParamValue, node);
    struct MirValue *addr = &param->value;

    if (indirect) {
        addr = mir_emit_load(ctx, ty_ptr, addr, 0, 8);
        if (!type_scalar(type))
            return addr;
    }

    if (!type_scalar(type))
        return addr;

    struct MirType *mir_type = hir_type_convert(module, type);
    return mir_emit_load(ctx, mir_type, addr, 0, alignment);
}

static struct MirValue *va_arg_apple_aapcs64(struct HirModule *module, struct MirBuilder *ctx, struct MirValue *ptr,
                                             struct HirType *type)
{
    struct HirAbiInfo abi;
    aarch64_classify_argument(module, type, &abi);

    if (abi.kind == HIR_ABI_IGNORE)
        return nullptr;

    struct MirValue *addr = mir_emit_load(ctx, mir_type_ptr(), ptr, 0, 8);
    if (abi.kind == HIR_ABI_INDIRECT) {
        struct MirValue *next = emit_ptradd_imm64(ctx, addr, 8);
        mir_emit_store(ctx, ptr, next, 0, 8);
        addr = mir_emit_load(ctx, mir_type_ptr(), addr, 0, 8);

        if (!type_scalar(type))
            return addr;

        struct MirType *mir_type = hir_type_convert(module, type);
        return mir_emit_load(ctx, mir_type, addr, 0, type->alignment);
    }

    size_t alignment = max(type->alignment, zu(8));
    if (alignment > 8) {
        addr = emit_ptradd_imm32(ctx, addr, alignment - 1);
        struct MirValue *mask = emit_iconst64(ctx, -alignment);
        addr = mir_emit_ptrmask(ctx, addr, mask);
    }

    size_t size = type_aligned(type, alignment);
    struct MirValue *next = emit_ptradd_imm64(ctx, addr, size);
    mir_emit_store(ctx, ptr, next, 0, 8);

    if (!type_scalar(type))
        return addr;

    struct MirType *mir_type = hir_type_convert(module, type);
    return mir_emit_load(ctx, mir_type, addr, 0, alignment);
}

struct MirValue *aarch64_emit_va_arg(struct HirModule *module, struct MirBuilder *ctx, struct MirValue *ptr,
                                     struct HirType *type)
{
    if (target_apple_aarch64(module->target))
        return va_arg_apple_aapcs64(module, ctx, ptr, type);

    return va_arg_aapcs64(module, ctx, ptr, type);
}
