#ifndef IR_CRANELIFT_H
#define IR_CRANELIFT_H

#include "driver.h"
#include "ir.h"

struct ir_module *cranelift_module_new(struct driver *driver, enum opt_level level);

struct ir_type *cranelift_module_type_i1(struct ir_module *ctx);

struct ir_type *cranelift_module_type_i8(struct ir_module *ctx);

struct ir_type *cranelift_module_type_i16(struct ir_module *ctx);

struct ir_type *cranelift_module_type_i32(struct ir_module *ctx);

struct ir_type *cranelift_module_type_i64(struct ir_module *ctx);

struct ir_type *cranelift_module_type_i128(struct ir_module *ctx);

struct ir_type *cranelift_module_type_f32(struct ir_module *ctx);

struct ir_type *cranelift_module_type_f64(struct ir_module *ctx);

struct ir_type *cranelift_module_type_f80(struct ir_module *ctx);

struct ir_type *cranelift_module_type_f128(struct ir_module *ctx);

struct ir_type *cranelift_module_type_ptr(struct ir_module *ctx);

struct ir_type *cranelift_module_type_array(struct ir_module *ctx, size_t num_elem, struct ir_type *elem_ty);

struct ir_type *cranelift_module_type_struct(struct ir_module *ctx, const char *name, size_t num_fields,
                                             struct ir_type *fields[]);

struct ir_signature *cranelift_ir_signature_new(struct ir_module *ctx, bool is_vararg);

void cranelift_ir_signature_set_return(struct ir_module *ctx, struct ir_signature *sig, struct ir_type *type,
                                       enum ir_extend_kind extend);

void cranelift_ir_signature_add_param(struct ir_module *ctx, struct ir_signature *sig, struct ir_type *type,
                                      enum ir_param_kind kind, enum ir_extend_kind extend, bool noundef,
                                      bool is_variadic);

struct ir_function *cranelift_module_function(struct ir_module *ctx, struct ir_signature *sig, const char *name,
                                              enum ir_linkage linkage, bool noreturn);

struct ir_const *cranelift_module_function_addr(struct ir_module *ctx, struct ir_function *fn);

struct ir_global *cranelift_module_global(struct ir_module *ctx, const char *name, struct ir_type *type,
                                          struct ir_const *init, enum ir_linkage linkage, bool is_const);

struct ir_const *cranelift_module_global_addr(struct ir_module *ctx, struct ir_global *global);

struct ir_const *cranelift_module_string(struct ir_module *ctx, size_t len, const char *str);

struct ir_const *cranelift_module_pconst(struct ir_module *ctx, u64 value);

struct ir_const *cranelift_module_iconst(struct ir_module *ctx, struct ir_type *type, struct mpi value);

struct ir_const *cranelift_module_fconst(struct ir_module *ctx, struct ir_type *type, f64 value);

struct ir_const *cranelift_module_array(struct ir_module *ctx, struct ir_type *arr_ty, size_t num_elem,
                                        struct ir_const *elems[]);

struct ir_const *cranelift_module_struct(struct ir_module *ctx, struct ir_type *struct_ty, size_t num_fields,
                                         struct ir_const *fields[]);

bool cranelift_module_write_ir(struct ir_module *ctx, const char *path);

bool cranelift_module_write_obj(struct ir_module *ctx, const char *path);

void cranelift_module_del(struct ir_module *ctx);

struct ir_builder *cranelift_builder_new(struct ir_module *ctx, struct ir_function *fn);

void cranelift_builder_del(struct ir_builder *ctx);

struct ir_block *cranelift_builder_block_current(struct ir_builder *ctx);

struct ir_block *cranelift_builder_block_new(struct ir_builder *ctx, size_t num_params, struct ir_type *params[]);

struct ir_block *cranelift_builder_block_pred(struct ir_builder *ctx, struct ir_block *block, struct ir_block *iter);

struct ir_value *cranelift_builder_block_param(struct ir_builder *ctx, struct ir_block *block, size_t index);

bool cranelift_builder_block_empty(struct ir_builder *ctx, struct ir_block *block);

void cranelift_builder_block_append(struct ir_builder *ctx, struct ir_block *block);

void cranelift_builder_block_switch(struct ir_builder *ctx, struct ir_block *block);

void cranelift_builder_block_replace(struct ir_builder *ctx, struct ir_block *from, struct ir_block *to);

struct ir_value *cranelift_builder_global_addr(struct ir_builder *ctx, struct ir_global *global);

struct ir_value *cranelift_builder_function_addr(struct ir_builder *ctx, struct ir_function *fn);

struct ir_value *cranelift_builder_iconst(struct ir_builder *ctx, struct ir_type *type, struct mpi value);

struct ir_value *cranelift_builder_fconst(struct ir_builder *ctx, struct ir_type *type, f64 value);

struct ir_value *cranelift_builder_last_inst(struct ir_builder *ctx);

bool cranelift_builder_value_unused(struct ir_builder *ctx, struct ir_value *value);

void cranelift_builder_value_remove(struct ir_builder *ctx, struct ir_value *value);

void cranelift_builder_unreachable(struct ir_builder *ctx);

void cranelift_builder_return(struct ir_builder *ctx, struct ir_value *value);

void cranelift_builder_br(struct ir_builder *ctx, struct ir_block *block, struct ir_value *values[]);

void cranelift_builder_brif(struct ir_builder *ctx, struct ir_value *cond, struct ir_block *true_block,
                            struct ir_block *false_block, struct ir_value *true_values[],
                            struct ir_value *false_values[]);

void cranelift_builder_br_table(struct ir_builder *ctx, struct ir_value *cond, struct ir_block *default_block,
                                size_t num_cases, struct mpi values[], struct ir_block *blocks[]);

struct ir_value *cranelift_builder_alloca(struct ir_builder *ctx, struct ir_type *type, u64 align);

struct ir_value *cranelift_builder_load(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr, u64 offset,
                                        u64 align);

void cranelift_builder_store(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr, struct ir_value *value,
                             u64 offset, u64 align);

struct ir_value *cranelift_builder_store_value(struct ir_builder *ctx, struct ir_value *store, struct ir_value *ptr);

void cranelift_builder_memcpy(struct ir_builder *ctx, struct ir_value *dest, struct ir_value *src, u64 len, u64 align);

void cranelift_builder_memset(struct ir_builder *ctx, struct ir_value *dest, u8 value, u64 len, u64 align);

void cranelift_builder_va_start(struct ir_builder *ctx, struct ir_value *ptr);

void cranelift_builder_va_end(struct ir_builder *ctx, struct ir_value *ptr);

struct ir_value *cranelift_builder_ptradd(struct ir_builder *ctx, struct ir_value *ptr, struct ir_value *value);

struct ir_value *cranelift_builder_gep(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr,
                                       struct ir_value *index, bool nuw);

struct ir_value *cranelift_builder_array_gep(struct ir_builder *ctx, struct ir_type *array_ty, struct ir_type *elem_ty,
                                             struct ir_value *ptr, struct ir_value *index, bool nuw);

struct ir_value *cranelift_builder_struct_gep(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr,
                                              u64 index, u64 offset, bool nuw);

struct ir_value *cranelift_builder_ptrmask(struct ir_builder *ctx, struct ir_value *ptr, struct ir_value *value);

struct ir_value *cranelift_builder_call(struct ir_builder *ctx, struct ir_function *fn, struct ir_signature *sig,
                                        struct ir_value *args[], bool noreturn);

struct ir_value *cranelift_builder_call_indirect(struct ir_builder *ctx, struct ir_signature *sig,
                                                 struct ir_value *callee, struct ir_value *args[], bool noreturn);

struct ir_value *cranelift_builder_fadd(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_fsub(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_fneg(struct ir_builder *ctx, struct ir_value *value);

struct ir_value *cranelift_builder_fmul(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_fmuladd(struct ir_builder *ctx, struct ir_value *value, struct ir_value *mul,
                                           struct ir_value *add);

struct ir_value *cranelift_builder_fdiv(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_iadd(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool nsw);

struct ir_value *cranelift_builder_iadd_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool nsw);

struct ir_value *cranelift_builder_isub(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool nsw);

struct ir_value *cranelift_builder_isub_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool nsw);

struct ir_value *cranelift_builder_ineg(struct ir_builder *ctx, struct ir_value *value, bool nsw);

struct ir_value *cranelift_builder_imul(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool nsw);

struct ir_value *cranelift_builder_imul_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool nsw);

struct ir_value *cranelift_builder_sdiv(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool exact);

struct ir_value *cranelift_builder_sdiv_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool exact);

struct ir_value *cranelift_builder_udiv(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool exact);

struct ir_value *cranelift_builder_udiv_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool exact);

struct ir_value *cranelift_builder_srem(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_srem_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *cranelift_builder_urem(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_urem_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *cranelift_builder_band(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_band_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *cranelift_builder_bnot(struct ir_builder *ctx, struct ir_value *value);

struct ir_value *cranelift_builder_bor(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs,
                                       bool disjoint);

struct ir_value *cranelift_builder_bor_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool disjoint);

struct ir_value *cranelift_builder_bxor(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_bxor_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *cranelift_builder_ishl(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool nsw);

struct ir_value *cranelift_builder_ishl_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool nsw);

struct ir_value *cranelift_builder_ushr(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool exact);

struct ir_value *cranelift_builder_ushr_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool exact);

struct ir_value *cranelift_builder_sshr(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool exact);

struct ir_value *cranelift_builder_sshr_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool exact);

struct ir_value *cranelift_builder_fcmp_eq(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_fcmp_ne(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_fcmp_gt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_fcmp_ge(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_fcmp_lt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_fcmp_le(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_fcmp_ueq(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_fcmp_une(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_fcmp_ugt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_fcmp_uge(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_fcmp_ult(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_fcmp_ule(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_icmp_eq(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_icmp_eq_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *cranelift_builder_icmp_ne(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_icmp_ne_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *cranelift_builder_icmp_sgt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_icmp_sgt_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *cranelift_builder_icmp_sge(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_icmp_sge_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *cranelift_builder_icmp_slt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_icmp_slt_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *cranelift_builder_icmp_sle(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_icmp_sle_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *cranelift_builder_icmp_ugt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_icmp_ugt_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *cranelift_builder_icmp_uge(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_icmp_uge_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *cranelift_builder_icmp_ult(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_icmp_ult_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *cranelift_builder_icmp_ule(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *cranelift_builder_icmp_ule_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *cranelift_builder_ireduce(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to, bool nsw);

struct ir_value *cranelift_builder_sextend(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to);

struct ir_value *cranelift_builder_uextend(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to);

struct ir_value *cranelift_builder_fcvt_from_sint(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to);

struct ir_value *cranelift_builder_fcvt_from_uint(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to);

struct ir_value *cranelift_builder_fcvt_to_sint(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to);

struct ir_value *cranelift_builder_fcvt_to_uint(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to);

struct ir_value *cranelift_builder_fpromote(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to);

struct ir_value *cranelift_builder_fdemote(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to);

struct ir_value *cranelift_builder_reinterpret(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to);

struct ir_value *cranelift_builder_ptr_to_int(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to);

struct ir_value *cranelift_builder_int_to_ptr(struct ir_builder *ctx, struct ir_value *from);

struct ir_value *cranelift_builder_select(struct ir_builder *ctx, struct ir_value *cond, struct ir_value *lhs,
                                          struct ir_value *rhs);

#endif
