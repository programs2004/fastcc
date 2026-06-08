#include "ir.h"

struct ir_type *ir_type_i1(struct ir_module *ctx)
{
    return ctx->vtable->fn_type_i1(ctx);
}

struct ir_type *ir_type_i8(struct ir_module *ctx)
{
    return ctx->vtable->fn_type_i8(ctx);
}

struct ir_type *ir_type_i16(struct ir_module *ctx)
{
    return ctx->vtable->fn_type_i16(ctx);
}

struct ir_type *ir_type_i32(struct ir_module *ctx)
{
    return ctx->vtable->fn_type_i32(ctx);
}

struct ir_type *ir_type_i64(struct ir_module *ctx)
{
    return ctx->vtable->fn_type_i64(ctx);
}

struct ir_type *ir_type_i128(struct ir_module *ctx)
{
    return ctx->vtable->fn_type_i128(ctx);
}

struct ir_type *ir_type_f32(struct ir_module *ctx)
{
    return ctx->vtable->fn_type_f32(ctx);
}

struct ir_type *ir_type_f64(struct ir_module *ctx)
{
    return ctx->vtable->fn_type_f64(ctx);
}

struct ir_type *ir_type_f80(struct ir_module *ctx)
{
    return ctx->vtable->fn_type_f80(ctx);
}

struct ir_type *ir_type_f128(struct ir_module *ctx)
{
    return ctx->vtable->fn_type_f128(ctx);
}

struct ir_type *ir_type_ptr(struct ir_module *ctx)
{
    return ctx->vtable->fn_type_ptr(ctx);
}

struct ir_type *ir_type_array(struct ir_module *ctx, size_t num_elem, struct ir_type *elem_ty)
{
    return ctx->vtable->fn_type_array(ctx, num_elem, elem_ty);
}

struct ir_type *ir_type_struct(struct ir_module *ctx, const char *name, size_t num_fields, struct ir_type *fields[])
{
    return ctx->vtable->fn_type_struct(ctx, name, num_fields, fields);
}

struct ir_signature *ir_signature_new(struct ir_module *ctx, bool is_vararg)
{
    return ctx->vtable->fn_signature_new(ctx, is_vararg);
}

void ir_signature_set_return(struct ir_module *ctx, struct ir_signature *sig, struct ir_type *type,
                             enum ir_extend_kind extend)
{
    ctx->vtable->fn_signature_set_return(ctx, sig, type, extend);
}

void ir_signature_add_param(struct ir_module *ctx, struct ir_signature *sig, struct ir_type *type,
                            enum ir_param_kind kind, enum ir_extend_kind extend, bool noundef, bool is_variadic)
{
    ctx->vtable->fn_signature_add_param(ctx, sig, type, kind, extend, noundef, is_variadic);
}

struct ir_function *ir_module_function(struct ir_module *ctx, struct ir_signature *sig, const char *name,
                                       enum ir_linkage linkage, bool noreturn)
{
    return ctx->vtable->fn_function(ctx, sig, name, linkage, noreturn);
}

struct ir_const *ir_module_function_addr(struct ir_module *ctx, struct ir_function *fn)
{
    return ctx->vtable->fn_function_addr(ctx, fn);
}

struct ir_global *ir_module_global(struct ir_module *ctx, const char *name, struct ir_type *type, struct ir_const *init,
                                   enum ir_linkage linkage, bool is_const)
{
    return ctx->vtable->fn_global(ctx, name, type, init, linkage, is_const);
}

struct ir_const *ir_module_global_addr(struct ir_module *ctx, struct ir_global *global)
{
    return ctx->vtable->fn_global_addr(ctx, global);
}

struct ir_const *ir_module_string(struct ir_module *ctx, size_t len, const char *str)
{
    return ctx->vtable->fn_string(ctx, len, str);
}

struct ir_const *ir_module_pconst(struct ir_module *ctx, u64 value)
{
    return ctx->vtable->fn_pconst(ctx, value);
}

struct ir_const *ir_module_iconst(struct ir_module *ctx, struct ir_type *type, struct mpi value)
{
    return ctx->vtable->fn_iconst(ctx, type, value);
}

struct ir_const *ir_module_fconst(struct ir_module *ctx, struct ir_type *type, f64 value)
{
    return ctx->vtable->fn_fconst(ctx, type, value);
}

struct ir_const *ir_module_array(struct ir_module *ctx, struct ir_type *arr_ty, size_t num_elems,
                                 struct ir_const *elems[])
{
    return ctx->vtable->fn_array(ctx, arr_ty, num_elems, elems);
}

struct ir_const *ir_module_struct(struct ir_module *ctx, struct ir_type *struct_ty, size_t num_fields,
                                  struct ir_const *fields[])
{
    return ctx->vtable->fn_struct(ctx, struct_ty, num_fields, fields);
}

bool ir_module_write_ir(struct ir_module *ctx, const char *path)
{
    return ctx->vtable->fn_write_ir(ctx, path);
}

bool ir_module_write_obj(struct ir_module *ctx, const char *path)
{
    return ctx->vtable->fn_write_obj(ctx, path);
}

void ir_module_finish(struct ir_module *ctx)
{
    ctx->vtable->fn_finish(ctx);
}

struct ir_builder *ir_builder_new(struct ir_module *ctx, struct ir_function *fn)
{
    return ctx->vtable->fn_builder_new(ctx, fn);
}

void ir_builder_finish(struct ir_builder *ctx)
{
    ctx->vtable->fn_del(ctx);
}

struct ir_block *ir_block_current(struct ir_builder *ctx)
{
    return ctx->vtable->fn_block_current(ctx);
}

struct ir_block *ir_block_new(struct ir_builder *ctx, size_t num_params, struct ir_type *params[])
{
    return ctx->vtable->fn_block_new(ctx, num_params, params);
}

struct ir_block *ir_block_pred(struct ir_builder *ctx, struct ir_block *block, struct ir_block *iter)
{
    return ctx->vtable->fn_block_pred(ctx, block, iter);
}

struct ir_value *ir_block_param(struct ir_builder *ctx, struct ir_block *block, size_t index)
{
    return ctx->vtable->fn_block_param(ctx, block, index);
}

bool ir_block_empty(struct ir_builder *ctx, struct ir_block *block)
{
    return ctx->vtable->fn_block_empty(ctx, block);
}

void ir_block_append(struct ir_builder *ctx, struct ir_block *block)
{
    ctx->vtable->fn_block(ctx, block);
}

void ir_block_switch(struct ir_builder *ctx, struct ir_block *block)
{
    ctx->vtable->fn_block_switch(ctx, block);
}

void ir_block_replace(struct ir_builder *ctx, struct ir_block *from, struct ir_block *to)
{
    ctx->vtable->fn_block_replace(ctx, from, to);
}

static inline bool block_terminated(struct ir_builder *ctx)
{
    return ir_block_current(ctx) == nullptr;
}

struct ir_value *ir_global_addr(struct ir_builder *ctx, struct ir_global *global)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_global_addr(ctx, global);
}

struct ir_value *ir_function_addr(struct ir_builder *ctx, struct ir_function *fn)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_function_addr(ctx, fn);
}

struct ir_value *ir_iconst(struct ir_builder *ctx, struct ir_type *type, struct mpi value)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_iconst(ctx, type, value);
}

struct ir_value *ir_fconst(struct ir_builder *ctx, struct ir_type *type, f64 value)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fconst(ctx, type, value);
}

struct ir_value *ir_last_inst(struct ir_builder *ctx)
{
    return ctx->vtable->fn_last_inst(ctx);
}

bool ir_value_unused(struct ir_builder *ctx, struct ir_value *value)
{
    return ctx->vtable->fn_value_unused(ctx, value);
}

void ir_value_remove(struct ir_builder *ctx, struct ir_value *value)
{
    ctx->vtable->fn_value_remove(ctx, value);
}

void ir_unreachable(struct ir_builder *ctx)
{
    if (block_terminated(ctx))
        return;

    ctx->vtable->fn_unreachable(ctx);
}

void ir_return(struct ir_builder *ctx, struct ir_value *value)
{
    if (block_terminated(ctx))
        return;

    ctx->vtable->fn_return(ctx, value);
}

void ir_br(struct ir_builder *ctx, struct ir_block *block, struct ir_value *values[])
{
    if (block_terminated(ctx))
        return;

    ctx->vtable->fn_br(ctx, block, values);
}

void ir_brif(struct ir_builder *ctx, struct ir_value *cond, struct ir_block *true_block, struct ir_block *false_block,
             struct ir_value *true_values[], struct ir_value *false_values[])
{
    if (block_terminated(ctx))
        return;

    ctx->vtable->fn_brif(ctx, cond, true_block, false_block, true_values, false_values);
}

void ir_br_table(struct ir_builder *ctx, struct ir_value *cond, struct ir_block *default_block, size_t num_cases,
                 struct mpi values[], struct ir_block *blocks[])
{
    if (block_terminated(ctx))
        return;

    ctx->vtable->fn_br_table(ctx, cond, default_block, num_cases, values, blocks);
}

struct ir_value *ir_alloca(struct ir_builder *ctx, struct ir_type *type, u64 align)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_alloca(ctx, type, align);
}

struct ir_value *ir_load(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr, u64 offset, u64 align)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_load(ctx, type, ptr, offset, align);
}

void ir_store(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr, struct ir_value *value, u64 offset,
              u64 align)
{
    if (block_terminated(ctx))
        return;

    ctx->vtable->fn_store(ctx, type, ptr, value, offset, align);
}

struct ir_value *ir_store_value(struct ir_builder *ctx, struct ir_value *store, struct ir_value *ptr)
{
    return ctx->vtable->fn_store_value(ctx, store, ptr);
}

void ir_memcpy(struct ir_builder *ctx, struct ir_value *dest, struct ir_value *src, u64 len, u64 align)
{
    if (block_terminated(ctx))
        return;

    ctx->vtable->fn_memcpy(ctx, dest, src, len, align);
}

void ir_memset(struct ir_builder *ctx, struct ir_value *dest, u8 value, u64 len, u64 align)
{
    if (block_terminated(ctx))
        return;

    ctx->vtable->fn_memset(ctx, dest, value, len, align);
}

void ir_va_start(struct ir_builder *ctx, struct ir_value *ptr)
{
    if (block_terminated(ctx))
        return;

    ctx->vtable->fn_va_start(ctx, ptr);
}

void ir_va_end(struct ir_builder *ctx, struct ir_value *ptr)
{
    if (block_terminated(ctx))
        return;

    ctx->vtable->fn_va_end(ctx, ptr);
}

struct ir_value *ir_ptradd(struct ir_builder *ctx, struct ir_value *ptr, struct ir_value *value)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_ptradd(ctx, ptr, value);
}

struct ir_value *ir_gep(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr, struct ir_value *index,
                        bool nuw)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_gep(ctx, type, ptr, index, nuw);
}

struct ir_value *ir_array_gep(struct ir_builder *ctx, struct ir_type *array_ty, struct ir_type *elem_ty,
                              struct ir_value *ptr, struct ir_value *index, bool nuw)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_array_gep(ctx, array_ty, elem_ty, ptr, index, nuw);
}

struct ir_value *ir_struct_gep(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr, u64 index,
                               u64 offset, bool nuw)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_struct_gep(ctx, type, ptr, index, offset, nuw);
}

struct ir_value *ir_ptrmask(struct ir_builder *ctx, struct ir_value *ptr, struct ir_value *value)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_ptrmask(ctx, ptr, value);
}

struct ir_value *ir_call(struct ir_builder *ctx, struct ir_function *fn, struct ir_signature *sig,
                         struct ir_value *args[], bool noreturn)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_call(ctx, fn, sig, args, noreturn);
}

struct ir_value *ir_call_indirect(struct ir_builder *ctx, struct ir_signature *sig, struct ir_value *callee,
                                  struct ir_value *args[], bool noreturn)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_call_indirect(ctx, sig, callee, args, noreturn);
}

struct ir_value *ir_fadd(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fadd(ctx, lhs, rhs);
}

struct ir_value *ir_fsub(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fsub(ctx, lhs, rhs);
}

struct ir_value *ir_fneg(struct ir_builder *ctx, struct ir_value *value)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fneg(ctx, value);
}

struct ir_value *ir_fmul(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fmul(ctx, lhs, rhs);
}

struct ir_value *ir_fmuladd(struct ir_builder *ctx, struct ir_value *value, struct ir_value *mul, struct ir_value *add)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fmuladd(ctx, value, mul, add);
}

struct ir_value *ir_fdiv(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fdiv(ctx, lhs, rhs);
}

struct ir_value *ir_iadd(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool nsw)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_iadd(ctx, lhs, rhs, nsw);
}

struct ir_value *ir_iadd_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool nsw)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_iadd_imm(ctx, value, imm, nsw);
}

struct ir_value *ir_isub(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool nsw)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_isub(ctx, lhs, rhs, nsw);
}

struct ir_value *ir_isub_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool nsw)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_isub_imm(ctx, value, imm, nsw);
}

struct ir_value *ir_ineg(struct ir_builder *ctx, struct ir_value *value, bool nsw)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_ineg(ctx, value, nsw);
}

struct ir_value *ir_imul(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool nsw)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_imul(ctx, lhs, rhs, nsw);
}

struct ir_value *ir_imul_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool nsw)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_imul_imm(ctx, value, imm, nsw);
}

struct ir_value *ir_sdiv(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool exact)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_sdiv(ctx, lhs, rhs, exact);
}

struct ir_value *ir_sdiv_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool exact)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_sdiv_imm(ctx, value, imm, exact);
}

struct ir_value *ir_udiv(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool exact)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_udiv(ctx, lhs, rhs, exact);
}

struct ir_value *ir_udiv_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool exact)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_udiv_imm(ctx, value, imm, exact);
}

struct ir_value *ir_srem(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_srem(ctx, lhs, rhs);
}

struct ir_value *ir_srem_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_srem_imm(ctx, value, imm);
}

struct ir_value *ir_urem(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_urem(ctx, lhs, rhs);
}

struct ir_value *ir_urem_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_urem_imm(ctx, value, imm);
}

struct ir_value *ir_band(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_band(ctx, lhs, rhs);
}

struct ir_value *ir_band_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_band_imm(ctx, value, imm);
}

struct ir_value *ir_bnot(struct ir_builder *ctx, struct ir_value *value)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_bnot(ctx, value);
}

struct ir_value *ir_bor(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool disjoint)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_bor(ctx, lhs, rhs, disjoint);
}

struct ir_value *ir_bor_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool disjoint)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_bor_imm(ctx, value, imm, disjoint);
}

struct ir_value *ir_bxor(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_bxor(ctx, lhs, rhs);
}

struct ir_value *ir_bxor_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_bxor_imm(ctx, value, imm);
}

struct ir_value *ir_ishl(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool nsw)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_ishl(ctx, lhs, rhs, nsw);
}

struct ir_value *ir_ishl_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool nsw)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_ishl_imm(ctx, value, imm, nsw);
}

struct ir_value *ir_ushr(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool exact)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_ushr(ctx, lhs, rhs, exact);
}

struct ir_value *ir_ushr_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool exact)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_ushr_imm(ctx, value, imm, exact);
}

struct ir_value *ir_sshr(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool exact)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_sshr(ctx, lhs, rhs, exact);
}

struct ir_value *ir_sshr_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool exact)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_sshr_imm(ctx, value, imm, exact);
}

struct ir_value *ir_fcmp_eq(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fcmp_eq(ctx, lhs, rhs);
}

struct ir_value *ir_fcmp_ne(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fcmp_ne(ctx, lhs, rhs);
}

struct ir_value *ir_fcmp_gt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fcmp_gt(ctx, lhs, rhs);
}

struct ir_value *ir_fcmp_ge(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fcmp_ge(ctx, lhs, rhs);
}

struct ir_value *ir_fcmp_lt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fcmp_lt(ctx, lhs, rhs);
}

struct ir_value *ir_fcmp_le(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fcmp_le(ctx, lhs, rhs);
}

struct ir_value *ir_fcmp_ueq(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fcmp_ueq(ctx, lhs, rhs);
}

struct ir_value *ir_fcmp_une(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fcmp_une(ctx, lhs, rhs);
}

struct ir_value *ir_fcmp_ugt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fcmp_ugt(ctx, lhs, rhs);
}

struct ir_value *ir_fcmp_uge(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fcmp_uge(ctx, lhs, rhs);
}

struct ir_value *ir_fcmp_ult(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fcmp_ult(ctx, lhs, rhs);
}

struct ir_value *ir_fcmp_ule(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fcmp_ule(ctx, lhs, rhs);
}

struct ir_value *ir_icmp_eq(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_icmp_eq(ctx, lhs, rhs);
}

struct ir_value *ir_icmp_eq_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_icmp_eq_imm(ctx, value, imm);
}

struct ir_value *ir_icmp_ne(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_icmp_ne(ctx, lhs, rhs);
}

struct ir_value *ir_icmp_ne_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_icmp_ne_imm(ctx, value, imm);
}

struct ir_value *ir_icmp_sgt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_icmp_sgt(ctx, lhs, rhs);
}

struct ir_value *ir_icmp_sgt_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_icmp_sgt_imm(ctx, value, imm);
}

struct ir_value *ir_icmp_sge(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_icmp_sge(ctx, lhs, rhs);
}

struct ir_value *ir_icmp_sge_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_icmp_sge_imm(ctx, value, imm);
}

struct ir_value *ir_icmp_slt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_icmp_slt(ctx, lhs, rhs);
}

struct ir_value *ir_icmp_slt_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_icmp_slt_imm(ctx, value, imm);
}

struct ir_value *ir_icmp_sle(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_icmp_sle(ctx, lhs, rhs);
}

struct ir_value *ir_icmp_sle_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_icmp_sle_imm(ctx, value, imm);
}

struct ir_value *ir_icmp_ugt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_icmp_ugt(ctx, lhs, rhs);
}

struct ir_value *ir_icmp_ugt_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_icmp_ugt_imm(ctx, value, imm);
}

struct ir_value *ir_icmp_uge(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_icmp_uge(ctx, lhs, rhs);
}

struct ir_value *ir_icmp_uge_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_icmp_uge_imm(ctx, value, imm);
}

struct ir_value *ir_icmp_ult(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_icmp_ult(ctx, lhs, rhs);
}

struct ir_value *ir_icmp_ult_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_icmp_ult_imm(ctx, value, imm);
}

struct ir_value *ir_icmp_ule(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_icmp_ule(ctx, lhs, rhs);
}

struct ir_value *ir_icmp_ule_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_icmp_ule_imm(ctx, value, imm);
}

struct ir_value *ir_ireduce(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to, bool nsw)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_ireduce(ctx, from, to, nsw);
}

struct ir_value *ir_sextend(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_sextend(ctx, from, to);
}

struct ir_value *ir_uextend(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_uextend(ctx, from, to);
}

struct ir_value *ir_fcvt_from_sint(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fcvt_from_sint(ctx, from, to);
}

struct ir_value *ir_fcvt_from_uint(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fcvt_from_uint(ctx, from, to);
}

struct ir_value *ir_fcvt_to_sint(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fcvt_to_sint(ctx, from, to);
}

struct ir_value *ir_fcvt_to_uint(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fcvt_to_uint(ctx, from, to);
}

struct ir_value *ir_fpromote(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fpromote(ctx, from, to);
}

struct ir_value *ir_fdemote(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_fdemote(ctx, from, to);
}

struct ir_value *ir_reinterpret(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_reinterpret(ctx, from, to);
}

struct ir_value *ir_ptr_to_int(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_ptr_to_int(ctx, from, to);
}

struct ir_value *ir_int_to_ptr(struct ir_builder *ctx, struct ir_value *from)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_int_to_ptr(ctx, from);
}

struct ir_value *ir_select(struct ir_builder *ctx, struct ir_value *cond, struct ir_value *lhs, struct ir_value *rhs)
{
    if (block_terminated(ctx))
        return nullptr;

    return ctx->vtable->fn_select(ctx, cond, lhs, rhs);
}
