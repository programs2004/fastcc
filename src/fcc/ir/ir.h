#ifndef IR_H
#define IR_H

#include "mpi.h"

enum ir_param_kind {
    IR_PARAM_NONE,
    IR_PARAM_SRET,
    IR_PARAM_BYVAL,
    IR_PARAM_DEAD_ON_RETURN,
};

enum ir_extend_kind {
    IR_EXT_NONE,
    IR_EXT_SIGN,
    IR_EXT_ZERO,
};

enum ir_linkage {
    IR_LINKAGE_LOCAL,
    IR_LINKAGE_EXPORT,
    IR_LINKAGE_IMPORT,
    IR_LINKAGE_INLINE,
};

struct ir_module {
    struct ir_module_vtable *vtable;
};

struct ir_type *ir_type_i1(struct ir_module *ctx);

struct ir_type *ir_type_i8(struct ir_module *ctx);

struct ir_type *ir_type_i16(struct ir_module *ctx);

struct ir_type *ir_type_i32(struct ir_module *ctx);

struct ir_type *ir_type_i64(struct ir_module *ctx);

struct ir_type *ir_type_i128(struct ir_module *ctx);

struct ir_type *ir_type_f32(struct ir_module *ctx);

struct ir_type *ir_type_f64(struct ir_module *ctx);

struct ir_type *ir_type_f80(struct ir_module *ctx);

struct ir_type *ir_type_f128(struct ir_module *ctx);

struct ir_type *ir_type_ptr(struct ir_module *ctx);

struct ir_type *ir_type_array(struct ir_module *ctx, size_t num_elem, struct ir_type *elem_ty);

struct ir_type *ir_type_struct(struct ir_module *ctx, const char *name, size_t num_fields, struct ir_type *fields[]);

struct ir_signature *ir_signature_new(struct ir_module *ctx, bool is_vararg);

void ir_signature_set_return(struct ir_module *ctx, struct ir_signature *sig, struct ir_type *type,
                             enum ir_extend_kind extend);

void ir_signature_add_param(struct ir_module *ctx, struct ir_signature *sig, struct ir_type *type,
                            enum ir_param_kind kind, enum ir_extend_kind extend, bool noundef, bool is_variadic);

struct ir_function *ir_module_function(struct ir_module *ctx, struct ir_signature *sig, const char *name,
                                       enum ir_linkage linkage, bool noreturn);

struct ir_const *ir_module_function_addr(struct ir_module *ctx, struct ir_function *fn);

struct ir_global *ir_module_global(struct ir_module *ctx, const char *name, struct ir_type *type, struct ir_const *init,
                                   enum ir_linkage linkage, bool is_const);

struct ir_const *ir_module_global_addr(struct ir_module *ctx, struct ir_global *global);

struct ir_const *ir_module_string(struct ir_module *ctx, size_t len, const char *str);

struct ir_const *ir_module_pconst(struct ir_module *ctx, u64 value);

struct ir_const *ir_module_iconst(struct ir_module *ctx, struct ir_type *type, struct mpi value);

struct ir_const *ir_module_fconst(struct ir_module *ctx, struct ir_type *type, f64 value);

struct ir_const *ir_module_array(struct ir_module *ctx, struct ir_type *arr_ty, size_t num_elems,
                                 struct ir_const *elems[]);

struct ir_const *ir_module_struct(struct ir_module *ctx, struct ir_type *struct_ty, size_t num_fields,
                                  struct ir_const *fields[]);

bool ir_module_write_ir(struct ir_module *ctx, const char *path);

bool ir_module_write_obj(struct ir_module *ctx, const char *path);

void ir_module_finish(struct ir_module *ctx);

struct ir_builder *ir_builder_new(struct ir_module *ctx, struct ir_function *fn);

struct ir_module_vtable {
    typeof(ir_builder_new) *fn_builder_new;
    typeof(ir_module_array) *fn_array;
    typeof(ir_module_fconst) *fn_fconst;
    typeof(ir_module_finish) *fn_finish;
    typeof(ir_module_function_addr) *fn_function_addr;
    typeof(ir_module_function) *fn_function;
    typeof(ir_module_global_addr) *fn_global_addr;
    typeof(ir_module_global) *fn_global;
    typeof(ir_module_iconst) *fn_iconst;
    typeof(ir_module_pconst) *fn_pconst;
    typeof(ir_module_string) *fn_string;
    typeof(ir_module_struct) *fn_struct;
    typeof(ir_module_write_ir) *fn_write_ir;
    typeof(ir_module_write_obj) *fn_write_obj;
    typeof(ir_signature_add_param) *fn_signature_add_param;
    typeof(ir_signature_new) *fn_signature_new;
    typeof(ir_signature_set_return) *fn_signature_set_return;
    typeof(ir_type_array) *fn_type_array;
    typeof(ir_type_f128) *fn_type_f128;
    typeof(ir_type_f32) *fn_type_f32;
    typeof(ir_type_f64) *fn_type_f64;
    typeof(ir_type_f80) *fn_type_f80;
    typeof(ir_type_i1) *fn_type_i1;
    typeof(ir_type_i128) *fn_type_i128;
    typeof(ir_type_i16) *fn_type_i16;
    typeof(ir_type_i32) *fn_type_i32;
    typeof(ir_type_i64) *fn_type_i64;
    typeof(ir_type_i8) *fn_type_i8;
    typeof(ir_type_ptr) *fn_type_ptr;
    typeof(ir_type_struct) *fn_type_struct;
};

struct ir_builder {
    struct ir_builder_vtable *vtable;
};

void ir_builder_finish(struct ir_builder *ctx);

struct ir_block *ir_block_current(struct ir_builder *ctx);

struct ir_block *ir_block_new(struct ir_builder *ctx, size_t num_params, struct ir_type *params[]);

struct ir_block *ir_block_pred(struct ir_builder *ctx, struct ir_block *block, struct ir_block *iter);

struct ir_value *ir_block_param(struct ir_builder *ctx, struct ir_block *block, size_t index);

bool ir_block_empty(struct ir_builder *ctx, struct ir_block *block);

void ir_block_append(struct ir_builder *ctx, struct ir_block *block);

void ir_block_switch(struct ir_builder *ctx, struct ir_block *block);

void ir_block_replace(struct ir_builder *ctx, struct ir_block *from, struct ir_block *to);

struct ir_value *ir_global_addr(struct ir_builder *ctx, struct ir_global *global);

struct ir_value *ir_function_addr(struct ir_builder *ctx, struct ir_function *fn);

struct ir_value *ir_iconst(struct ir_builder *ctx, struct ir_type *type, struct mpi value);

struct ir_value *ir_fconst(struct ir_builder *ctx, struct ir_type *type, f64 value);

struct ir_value *ir_last_inst(struct ir_builder *ctx);

bool ir_value_unused(struct ir_builder *ctx, struct ir_value *value);

void ir_value_remove(struct ir_builder *ctx, struct ir_value *value);

void ir_unreachable(struct ir_builder *ctx);

void ir_return(struct ir_builder *ctx, struct ir_value *value);

void ir_br(struct ir_builder *ctx, struct ir_block *block, struct ir_value *values[]);

void ir_brif(struct ir_builder *ctx, struct ir_value *cond, struct ir_block *true_block, struct ir_block *false_block,
             struct ir_value *true_values[], struct ir_value *false_values[]);

void ir_br_table(struct ir_builder *ctx, struct ir_value *cond, struct ir_block *default_block, size_t num_cases,
                 struct mpi values[], struct ir_block *blocks[]);

struct ir_value *ir_alloca(struct ir_builder *ctx, struct ir_type *type, u64 align);

struct ir_value *ir_load(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr, u64 offset, u64 align);

void ir_store(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr, struct ir_value *value, u64 offset,
              u64 align);

struct ir_value *ir_store_value(struct ir_builder *ctx, struct ir_value *store, struct ir_value *ptr);

void ir_memcpy(struct ir_builder *ctx, struct ir_value *dest, struct ir_value *src, u64 len, u64 align);

void ir_memset(struct ir_builder *ctx, struct ir_value *dest, u8 value, u64 len, u64 align);

void ir_va_start(struct ir_builder *ctx, struct ir_value *ptr);

void ir_va_end(struct ir_builder *ctx, struct ir_value *ptr);

struct ir_value *ir_ptradd(struct ir_builder *ctx, struct ir_value *ptr, struct ir_value *value);

struct ir_value *ir_gep(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr, struct ir_value *index,
                        bool nuw);

struct ir_value *ir_array_gep(struct ir_builder *ctx, struct ir_type *array_ty, struct ir_type *elem_ty,
                              struct ir_value *ptr, struct ir_value *index, bool nuw);

struct ir_value *ir_struct_gep(struct ir_builder *ctx, struct ir_type *type, struct ir_value *ptr, u64 index,
                               u64 offset, bool nuw);

struct ir_value *ir_ptrmask(struct ir_builder *ctx, struct ir_value *ptr, struct ir_value *value);

struct ir_value *ir_call(struct ir_builder *ctx, struct ir_function *fn, struct ir_signature *sig,
                         struct ir_value *args[], bool noreturn);

struct ir_value *ir_call_indirect(struct ir_builder *ctx, struct ir_signature *sig, struct ir_value *callee,
                                  struct ir_value *args[], bool noreturn);

struct ir_value *ir_fadd(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_fsub(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_fneg(struct ir_builder *ctx, struct ir_value *value);

struct ir_value *ir_fmul(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_fmuladd(struct ir_builder *ctx, struct ir_value *value, struct ir_value *mul, struct ir_value *add);

struct ir_value *ir_fdiv(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_iadd(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool nsw);

struct ir_value *ir_iadd_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool nsw);

struct ir_value *ir_isub(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool nsw);

struct ir_value *ir_isub_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool nsw);

struct ir_value *ir_ineg(struct ir_builder *ctx, struct ir_value *value, bool nsw);

struct ir_value *ir_imul(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool nsw);

struct ir_value *ir_imul_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool nsw);

struct ir_value *ir_sdiv(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool exact);

struct ir_value *ir_sdiv_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool exact);

struct ir_value *ir_udiv(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool exact);

struct ir_value *ir_udiv_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool exact);

struct ir_value *ir_srem(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_srem_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *ir_urem(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_urem_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *ir_band(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_band_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *ir_bnot(struct ir_builder *ctx, struct ir_value *value);

struct ir_value *ir_bor(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool disjoint);

struct ir_value *ir_bor_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool disjoint);

struct ir_value *ir_bxor(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_bxor_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *ir_ishl(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool nsw);

struct ir_value *ir_ishl_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool nsw);

struct ir_value *ir_ushr(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool exact);

struct ir_value *ir_ushr_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool exact);

struct ir_value *ir_sshr(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs, bool exact);

struct ir_value *ir_sshr_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm, bool exact);

struct ir_value *ir_fcmp_eq(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_fcmp_ne(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_fcmp_gt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_fcmp_ge(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_fcmp_lt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_fcmp_le(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_fcmp_ueq(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_fcmp_une(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_fcmp_ugt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_fcmp_uge(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_fcmp_ult(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_fcmp_ule(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_icmp_eq(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_icmp_eq_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *ir_icmp_ne(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_icmp_ne_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *ir_icmp_sgt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_icmp_sgt_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *ir_icmp_sge(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_icmp_sge_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *ir_icmp_slt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_icmp_slt_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *ir_icmp_sle(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_icmp_sle_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *ir_icmp_ugt(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_icmp_ugt_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *ir_icmp_uge(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_icmp_uge_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *ir_icmp_ult(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_icmp_ult_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *ir_icmp_ule(struct ir_builder *ctx, struct ir_value *lhs, struct ir_value *rhs);

struct ir_value *ir_icmp_ule_imm(struct ir_builder *ctx, struct ir_value *value, u64 imm);

struct ir_value *ir_ireduce(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to, bool nsw);

struct ir_value *ir_sextend(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to);

struct ir_value *ir_uextend(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to);

struct ir_value *ir_fcvt_from_sint(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to);

struct ir_value *ir_fcvt_from_uint(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to);

struct ir_value *ir_fcvt_to_sint(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to);

struct ir_value *ir_fcvt_to_uint(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to);

struct ir_value *ir_fpromote(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to);

struct ir_value *ir_fdemote(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to);

struct ir_value *ir_reinterpret(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to);

struct ir_value *ir_ptr_to_int(struct ir_builder *ctx, struct ir_value *from, struct ir_type *to);

struct ir_value *ir_int_to_ptr(struct ir_builder *ctx, struct ir_value *from);

struct ir_value *ir_select(struct ir_builder *ctx, struct ir_value *cond, struct ir_value *lhs, struct ir_value *rhs);

struct ir_builder_vtable {
    typeof(ir_alloca) *fn_alloca;
    typeof(ir_band_imm) *fn_band_imm;
    typeof(ir_band) *fn_band;
    typeof(ir_block_append) *fn_block;
    typeof(ir_block_current) *fn_block_current;
    typeof(ir_block_empty) *fn_block_empty;
    typeof(ir_array_gep) *fn_array_gep;
    typeof(ir_block_new) *fn_block_new;
    typeof(ir_block_param) *fn_block_param;
    typeof(ir_block_pred) *fn_block_pred;
    typeof(ir_block_replace) *fn_block_replace;
    typeof(ir_block_switch) *fn_block_switch;
    typeof(ir_bnot) *fn_bnot;
    typeof(ir_bor_imm) *fn_bor_imm;
    typeof(ir_bor) *fn_bor;
    typeof(ir_br_table) *fn_br_table;
    typeof(ir_br) *fn_br;
    typeof(ir_brif) *fn_brif;
    typeof(ir_builder_finish) *fn_del;
    typeof(ir_bxor_imm) *fn_bxor_imm;
    typeof(ir_bxor) *fn_bxor;
    typeof(ir_call_indirect) *fn_call_indirect;
    typeof(ir_call) *fn_call;
    typeof(ir_fadd) *fn_fadd;
    typeof(ir_fcmp_eq) *fn_fcmp_eq;
    typeof(ir_fcmp_ge) *fn_fcmp_ge;
    typeof(ir_fcmp_gt) *fn_fcmp_gt;
    typeof(ir_fcmp_le) *fn_fcmp_le;
    typeof(ir_fcmp_lt) *fn_fcmp_lt;
    typeof(ir_fcmp_ne) *fn_fcmp_ne;
    typeof(ir_fcmp_ueq) *fn_fcmp_ueq;
    typeof(ir_fcmp_uge) *fn_fcmp_uge;
    typeof(ir_fcmp_ugt) *fn_fcmp_ugt;
    typeof(ir_fcmp_ule) *fn_fcmp_ule;
    typeof(ir_fcmp_ult) *fn_fcmp_ult;
    typeof(ir_fcmp_une) *fn_fcmp_une;
    typeof(ir_fconst) *fn_fconst;
    typeof(ir_fcvt_from_sint) *fn_fcvt_from_sint;
    typeof(ir_fcvt_from_uint) *fn_fcvt_from_uint;
    typeof(ir_fcvt_to_sint) *fn_fcvt_to_sint;
    typeof(ir_fcvt_to_uint) *fn_fcvt_to_uint;
    typeof(ir_fdemote) *fn_fdemote;
    typeof(ir_fdiv) *fn_fdiv;
    typeof(ir_fmul) *fn_fmul;
    typeof(ir_fmuladd) *fn_fmuladd;
    typeof(ir_fneg) *fn_fneg;
    typeof(ir_fpromote) *fn_fpromote;
    typeof(ir_fsub) *fn_fsub;
    typeof(ir_function_addr) *fn_function_addr;
    typeof(ir_gep) *fn_gep;
    typeof(ir_global_addr) *fn_global_addr;
    typeof(ir_iadd_imm) *fn_iadd_imm;
    typeof(ir_iadd) *fn_iadd;
    typeof(ir_icmp_eq_imm) *fn_icmp_eq_imm;
    typeof(ir_icmp_eq) *fn_icmp_eq;
    typeof(ir_icmp_ne_imm) *fn_icmp_ne_imm;
    typeof(ir_icmp_ne) *fn_icmp_ne;
    typeof(ir_icmp_sge_imm) *fn_icmp_sge_imm;
    typeof(ir_icmp_sge) *fn_icmp_sge;
    typeof(ir_icmp_sgt_imm) *fn_icmp_sgt_imm;
    typeof(ir_icmp_sgt) *fn_icmp_sgt;
    typeof(ir_icmp_sle_imm) *fn_icmp_sle_imm;
    typeof(ir_icmp_sle) *fn_icmp_sle;
    typeof(ir_icmp_slt_imm) *fn_icmp_slt_imm;
    typeof(ir_icmp_slt) *fn_icmp_slt;
    typeof(ir_icmp_uge_imm) *fn_icmp_uge_imm;
    typeof(ir_icmp_uge) *fn_icmp_uge;
    typeof(ir_icmp_ugt_imm) *fn_icmp_ugt_imm;
    typeof(ir_icmp_ugt) *fn_icmp_ugt;
    typeof(ir_icmp_ule_imm) *fn_icmp_ule_imm;
    typeof(ir_icmp_ule) *fn_icmp_ule;
    typeof(ir_icmp_ult_imm) *fn_icmp_ult_imm;
    typeof(ir_icmp_ult) *fn_icmp_ult;
    typeof(ir_iconst) *fn_iconst;
    typeof(ir_imul_imm) *fn_imul_imm;
    typeof(ir_imul) *fn_imul;
    typeof(ir_ineg) *fn_ineg;
    typeof(ir_int_to_ptr) *fn_int_to_ptr;
    typeof(ir_ireduce) *fn_ireduce;
    typeof(ir_ishl_imm) *fn_ishl_imm;
    typeof(ir_ishl) *fn_ishl;
    typeof(ir_isub_imm) *fn_isub_imm;
    typeof(ir_isub) *fn_isub;
    typeof(ir_last_inst) *fn_last_inst;
    typeof(ir_load) *fn_load;
    typeof(ir_memcpy) *fn_memcpy;
    typeof(ir_memset) *fn_memset;
    typeof(ir_ptr_to_int) *fn_ptr_to_int;
    typeof(ir_ptradd) *fn_ptradd;
    typeof(ir_ptrmask) *fn_ptrmask;
    typeof(ir_reinterpret) *fn_reinterpret;
    typeof(ir_return) *fn_return;
    typeof(ir_sdiv_imm) *fn_sdiv_imm;
    typeof(ir_sdiv) *fn_sdiv;
    typeof(ir_select) *fn_select;
    typeof(ir_sextend) *fn_sextend;
    typeof(ir_srem_imm) *fn_srem_imm;
    typeof(ir_srem) *fn_srem;
    typeof(ir_sshr_imm) *fn_sshr_imm;
    typeof(ir_sshr) *fn_sshr;
    typeof(ir_store) *fn_store;
    typeof(ir_store_value) *fn_store_value;
    typeof(ir_struct_gep) *fn_struct_gep;
    typeof(ir_udiv_imm) *fn_udiv_imm;
    typeof(ir_udiv) *fn_udiv;
    typeof(ir_uextend) *fn_uextend;
    typeof(ir_unreachable) *fn_unreachable;
    typeof(ir_urem_imm) *fn_urem_imm;
    typeof(ir_urem) *fn_urem;
    typeof(ir_ushr_imm) *fn_ushr_imm;
    typeof(ir_ushr) *fn_ushr;
    typeof(ir_va_end) *fn_va_end;
    typeof(ir_va_start) *fn_va_start;
    typeof(ir_value_remove) *fn_value_remove;
    typeof(ir_value_unused) *fn_value_unused;
};

#endif
