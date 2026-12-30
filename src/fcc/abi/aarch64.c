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

static struct MirType *classify_small_return(struct MirGenModule *ctx, struct HirType *type)
{
    u64 size = type_sizeof(type);
    if (size <= 1)
        return mir_type_i8();

    if (size <= 2)
        return mir_type_i16();

    if (size <= 4)
        return mir_type_i32();

    if (size <= 8)
        return mir_type_i64();

    if (type->alignment == 16)
        return mir_type_i128();

    return &mir_type_array(ctx->module, mir_type_i64(), 2)->type;
}

static struct MirType *classify_small_argument(struct MirGenModule *ctx, struct HirType *type)
{
    u64 alignment = max(type->alignment, u64(8));
    if (alignment == 16)
        return mir_type_i128();

    struct MirType *base = type_contains_only_pointers(type) ? mir_type_ptr() : mir_type_i64();
    u64 size = type_aligned(type, alignment);
    if (size == alignment)
        return base;

    return &mir_type_array(ctx->module, base, size / alignment)->type;
}

static struct ArgInfo classify_scalar(struct MirGenModule *ctx, struct HirType *type)
{
    if (target_abi_aapcs64(ctx->module->target))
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

static struct ArgInfo classify_vector_argument(struct MirGenModule *ctx, struct HirVectorType *type)
{
    if (type_legal_vector(type))
        return abi_init_direct(nullptr, 0);

    if (type->size <= 32)
        return abi_init_direct(mir_type_i32(), 0);

    if (type->size == 64 || type->size == 128) {
        struct MirVectorType *coercion = mir_type_vector(ctx->module, mir_type_i32(), type->size / 32);
        return abi_init_direct(&coercion->type, 0);
    }

    return abi_init_indirect(false);
}

struct ArgInfo aarch64_classify_return(struct MirGenModule *ctx, struct HirType *type)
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

    return abi_init_direct(classify_small_return(ctx, type), 0);
}

static struct ArgInfo aarch64_classify_argument(struct MirGenModule *ctx, struct HirType *type)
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
        struct MirArrayType *coercion = mir_type_array(ctx->module, mirgen_memory_type(ctx, member), count);
        return abi_init_direct(&coercion->type, 0);
    }

    u64 size = type_sizeof(type);
    if (size > 16)
        return abi_init_indirect(false);

    return abi_init_direct(classify_small_argument(ctx, type), 0);
}

void aarch64_compute_info(struct MirGenModule *ctx, struct FunctionInfo *info)
{
    info->result.info = aarch64_classify_return(ctx, info->result.type);
    for (size_t i = 0; i < info->num_args; i++) {
        info->args[i].info = aarch64_classify_argument(ctx, info->args[i].type);
    }
}

static struct MirValue *va_arg_offset(struct MirGenBuilder *ctx, struct MirValue *addr, u64 offset)
{
    struct MirValue *index = mir_emit_integer(ctx->module->module, mir_type_i64(), u64_to_mpi(offset));
    return mir_emit_ptradd(&ctx->builder, addr, index);
}

static struct MirValue *va_arg_align(struct MirGenBuilder *ctx, struct MirValue *addr, u64 alignment)
{
    struct MirValue *bias = mir_emit_integer(ctx->module->module, mir_type_i32(), u64_to_mpi(alignment - 1));
    struct MirValue *mask = mir_emit_integer(ctx->module->module, mir_type_i64(), u64_to_mpi(-alignment));
    return mir_emit_ptrmask(&ctx->builder, mir_emit_ptradd(&ctx->builder, addr, bias), mask);
}

static struct MirValue *va_arg_registers(struct MirGenBuilder *ctx, struct MirValue *addr, struct HirType *member,
                                         size_t count)
{
    struct MirArrayType *array = mir_type_array(ctx->module->module, mirgen_memory_type(ctx->module, member), count);
    struct MirValue *result = mir_emit_alloca(&ctx->builder, &array->type, member->alignment);

    for (size_t i = 0; i < count; i++) {
        struct MirValue *indices[] = {
            mir_emit_integer(ctx->module->module, mir_type_i64(), u64_to_mpi(0)),
            mir_emit_integer(ctx->module->module, mir_type_i64(), u64_to_mpi(i)),
        };

        struct MirValue *src = va_arg_offset(ctx, addr, i * 16);
        struct MirValue *dst = mir_emit_getelementptr(&ctx->builder, &array->type, result, indices, 2);
        mirgen_store(ctx, member, dst, mirgen_load(ctx, member, src));
    }

    return result;
}

static struct MirValue *va_arg_aapcs64(struct MirGenBuilder *ctx, struct HirVAArgInst *inst)
{
    struct HirType *type = inst->type;
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);

    auto pointer = container_of(inst->addr->type, struct HirPointerType, type);
    auto record = container_of(pointer->pointee, struct HirRecordType, type);

    struct ArgInfo abi = aarch64_classify_argument(ctx->module, type);
    if (abi.kind == Ignore)
        return nullptr;

    size_t num_fp;
    struct HirType *member;
    const bool indirect = (abi.kind == Indirect);
    const bool is_fpr = !indirect && type_homogeneous(type, &member, &num_fp);

    struct MirBlock *bb_step = mir_block_new(&ctx->builder);
    struct MirBlock *bb_register = mir_block_new(&ctx->builder);
    struct MirBlock *bb_overflow = mir_block_new(&ctx->builder);
    struct MirBlock *bb_cont = mir_block_new(&ctx->builder);

    struct MirValue *reg_offs_p = mirgen_get_member(ctx, record, addr, is_fpr ? 4 : 3);
    struct MirValue *offset = mir_emit_load(&ctx->builder, mir_type_i32(), reg_offs_p, 4);

    struct MirValue *is_overflow = mir_emit_icmp_sge_imm(&ctx->builder, offset, u64_to_mpi(0));
    mir_emit_brif(&ctx->builder, is_overflow, bb_overflow, bb_step);

    mir_builder_append(&ctx->builder, bb_step);
    u64 alignment = max(type->alignment, u64(8));
    u64 stack_size = indirect ? 8 : type_aligned(type, alignment);

    if (!is_fpr && !indirect && alignment > 8) {
        offset = mir_emit_iadd_imm(&ctx->builder, offset, u64_to_mpi(alignment - 1));
        offset = mir_emit_band_imm(&ctx->builder, offset, u64_to_mpi(-alignment));
    }

    u64 reg_size = is_fpr ? num_fp * 16 : stack_size;
    struct MirValue *next = mir_emit_iadd_imm(&ctx->builder, offset, u64_to_mpi(reg_size));
    mir_emit_store(&ctx->builder, reg_offs_p, next, 4);

    struct MirValue *is_register = mir_emit_icmp_sle_imm(&ctx->builder, next, u64_to_mpi(0));
    mir_emit_brif(&ctx->builder, is_register, bb_register, bb_overflow);

    mir_builder_append(&ctx->builder, bb_register);
    struct MirValue *reg_top_p = mirgen_get_member(ctx, record, addr, is_fpr ? 2 : 1);
    struct MirValue *reg_top = mir_emit_load(&ctx->builder, mir_type_ptr(), reg_top_p, 8);
    struct MirValue *reg_addr = mir_emit_ptradd(&ctx->builder, reg_top, offset);

    if (is_fpr && num_fp > 1) {
        reg_addr = va_arg_registers(ctx, reg_addr, member, num_fp);
    }

    struct MirBlock *register_pred = ctx->builder.current;
    mir_emit_br(&ctx->builder, bb_cont);

    mir_builder_append(&ctx->builder, bb_overflow);
    struct MirValue *stack_p = mirgen_get_member(ctx, record, addr, 0);
    struct MirValue *stack = mir_emit_load(&ctx->builder, mir_type_ptr(), stack_p, 8);

    if (!indirect && alignment > 8) {
        stack = va_arg_align(ctx, stack, alignment);
    }

    mir_emit_store(&ctx->builder, stack_p, va_arg_offset(ctx, stack, stack_size), 8);

    struct MirBlock *overflow_pred = ctx->builder.current;
    mir_emit_br(&ctx->builder, bb_cont);

    mir_builder_append(&ctx->builder, bb_cont);
    struct MirValue *result = mir_emit_phi(&ctx->builder, mir_type_ptr());
    mir_phi_add_incoming(&ctx->builder, result, register_pred, reg_addr);
    mir_phi_add_incoming(&ctx->builder, result, overflow_pred, stack);

    return indirect ? mir_emit_load(&ctx->builder, mir_type_ptr(), result, 8) : result;
}

static struct MirValue *va_arg_apple_aapcs64(struct MirGenBuilder *ctx, struct HirVAArgInst *inst)
{
    struct HirType *type = inst->type;
    struct MirValue *addr = mirgen_scalar(ctx, inst->addr);

    // note: MIR's va_arg doesn't support aggregates or illegal vector types like LLVM.
    bool illegal = hir_type_is_vector(type) && !type_legal_vector(container_of(type, struct HirVectorType, type));
    if (hir_type_is_scalar(type) && !illegal) {
        struct MirValue *alloca = mirgen_alloca(ctx, type);
        struct MirValue *value = mir_emit_va_arg(&ctx->builder, addr, mirgen_type(ctx->module, type), type->alignment);
        mir_emit_store(&ctx->builder, alloca, value, type->alignment);
        return alloca;
    }

    struct ArgInfo abi = aarch64_classify_argument(ctx->module, type);
    if (abi.kind == Ignore)
        return nullptr;

    struct MirValue *result = mir_emit_load(&ctx->builder, mir_type_ptr(), addr, 8);
    if (abi.kind == Indirect) {
        mir_emit_store(&ctx->builder, addr, va_arg_offset(ctx, result, 8), 8);
        return mir_emit_load(&ctx->builder, mir_type_ptr(), result, 8);
    }

    u64 alignment = max(type->alignment, u64(8));
    if (alignment > 8) {
        result = va_arg_align(ctx, result, alignment);
    }

    mir_emit_store(&ctx->builder, addr, va_arg_offset(ctx, result, type_aligned(type, alignment)), 8);
    return result;
}

struct MirValue *aarch64_emit_va_arg(struct MirGenBuilder *ctx, struct HirVAArgInst *inst)
{
    if (target_abi_apple_aapcs64(ctx->module->module->target))
        return va_arg_apple_aapcs64(ctx, inst);

    return va_arg_aapcs64(ctx, inst);
}
