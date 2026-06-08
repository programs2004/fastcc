#ifndef CRANELIFT_H
#define CRANELIFT_H

#include "libs/types.h"

#include <stddef.h>

struct CraneliftModule;
struct CraneliftBuilder;
struct CraneliftSignature;

typedef u32 CraneliftInst;
typedef u32 CraneliftBlock;
typedef u32 CraneliftValue;
typedef u32 CraneliftGlobal;
typedef u32 CraneliftContext;
typedef u32 CraneliftFunction;
typedef u32 CraneliftStackSlot;

struct CraneliftFuncRef {
    size_t offset;
    CraneliftFunction func;
};

struct CraneliftGlobalRef {
    size_t offset;
    CraneliftGlobal global;
};

enum CraneliftType {
    CRANELIFT_TYPE_I8 = 0,
    CRANELIFT_TYPE_I16 = 1,
    CRANELIFT_TYPE_I32 = 2,
    CRANELIFT_TYPE_I64 = 3,
    CRANELIFT_TYPE_I128 = 4,
    CRANELIFT_TYPE_F32 = 5,
    CRANELIFT_TYPE_F64 = 6,
};

enum CraneliftLinkage {
    CRANELIFT_LINKAGE_IMPORT = 0,
    CRANELIFT_LINKAGE_LOCAL = 1,
    CRANELIFT_LINKAGE_PREEMPTIBLE = 2,
    CRANELIFT_LINKAGE_EXPORT = 3,
};

enum CraneliftOptLevel {
    CRANELIFT_OPT_NONE = 0,
    CRANELIFT_OPT_SPEED = 1,
    CRANELIFT_OPT_SPEED_AND_SIZE = 2,
};

typedef enum CraneliftType CraneliftType;
typedef enum CraneliftLinkage CraneliftLinkage;
typedef enum CraneliftOptLevel CraneliftOptLevel;

struct CraneliftModule *cranelift_module_create(const char *target, CraneliftOptLevel level, bool verify);

void cranelift_free(struct CraneliftModule *ctx);

bool cranelift_write_ir(struct CraneliftModule *ctx, const char *path);

bool cranelift_write_obj(struct CraneliftModule *ctx, const char *path);

CraneliftFunction cranelift_declare_function(struct CraneliftModule *ctx, struct CraneliftSignature *sig,
                                             const char *name, CraneliftLinkage linkage);

void cranelift_define_function(struct CraneliftModule *ctx, CraneliftFunction func, CraneliftContext context);

CraneliftGlobal cranelift_declare_global(struct CraneliftModule *ctx, const char *name, CraneliftLinkage linkage,
                                         bool is_const);

CraneliftContext cranelift_context_create(struct CraneliftModule *ctx, struct CraneliftSignature **sig,
                                          const char *name);

struct CraneliftSignature *cranelift_signature_create(struct CraneliftModule *module);

void cranelift_signature_destroy(struct CraneliftSignature *sig);

void cranelift_signature_add_param(struct CraneliftSignature *ctx, CraneliftType type);

void cranelift_signature_add_param_by_val(struct CraneliftSignature *ctx, CraneliftType type, u32 size);

void cranelift_signature_add_param_struct_return(struct CraneliftSignature *ctx, CraneliftType type);

void cranelift_signature_add_return(struct CraneliftSignature *ctx, CraneliftType type);

void cranelift_global_init(struct CraneliftModule *ctx, CraneliftGlobal global, size_t num_bytes, u8 bytes[],
                           size_t num_globals, struct CraneliftGlobalRef globals[], size_t num_funcs,
                           struct CraneliftFuncRef funcs[]);

struct CraneliftBuilder *cranelift_builder_create(struct CraneliftModule *ctx, CraneliftContext context);

CraneliftBlock cranelift_create_block(struct CraneliftBuilder *ctx);

void cranelift_append_block_function_params(struct CraneliftBuilder *ctx, CraneliftBlock block);

CraneliftValue cranelift_append_block_param(struct CraneliftBuilder *ctx, CraneliftBlock block, CraneliftType type);

void cranelift_switch_to_block(struct CraneliftBuilder *ctx, CraneliftBlock block);

CraneliftValue cranelift_block_param(struct CraneliftBuilder *ctx, CraneliftBlock block, size_t index);

bool cranelift_block_pred(struct CraneliftBuilder *ctx, CraneliftBlock block, bool has_prev, CraneliftBlock prev,
                          CraneliftBlock *iter);

bool cranelift_block_empty(struct CraneliftBuilder *ctx, CraneliftBlock block);

void cranelift_block_replace(struct CraneliftBuilder *ctx, CraneliftBlock from, CraneliftBlock to);

CraneliftInst cranelift_last_inst(struct CraneliftBuilder *ctx);

void cranelift_inst_remove(struct CraneliftBuilder *ctx, CraneliftInst inst);

bool cranelift_store_value(struct CraneliftBuilder *ctx, CraneliftInst inst, CraneliftValue addr,
                           CraneliftValue *value);

CraneliftValue cranelift_iconst(struct CraneliftBuilder *ctx, CraneliftType type, i64 value);

CraneliftValue cranelift_iconcat(struct CraneliftBuilder *ctx, CraneliftValue lo, CraneliftValue hi);

CraneliftValue cranelift_fconst(struct CraneliftBuilder *ctx, CraneliftType type, f64 value);

CraneliftValue cranelift_stack_addr(struct CraneliftBuilder *ctx, CraneliftStackSlot slot, size_t offset);

CraneliftValue cranelift_frame_pointer(struct CraneliftBuilder *ctx);

CraneliftValue cranelift_global_addr(struct CraneliftBuilder *ctx, struct CraneliftModule *module,
                                     CraneliftGlobal global);

CraneliftStackSlot cranelift_create_stack_slot(struct CraneliftBuilder *ctx, size_t size, u8 align);

void cranelift_store(struct CraneliftBuilder *ctx, CraneliftValue addr, CraneliftValue value, size_t offset, u8 align);

CraneliftValue cranelift_load(struct CraneliftBuilder *ctx, CraneliftType type, CraneliftValue addr, size_t offset,
                              u8 align);

void cranelift_br(struct CraneliftBuilder *ctx, CraneliftBlock block, size_t num_values, CraneliftValue values[]);

void cranelift_brif(struct CraneliftBuilder *ctx, CraneliftValue cond, CraneliftBlock block_true,
                    CraneliftBlock block_false, size_t num_trues, CraneliftValue true_values[], size_t num_falses,
                    CraneliftValue false_values[]);

void cranelift_return(struct CraneliftBuilder *ctx, size_t num_values, CraneliftValue values[]);

void cranelift_trap(struct CraneliftBuilder *ctx);

void cranelift_br_table(struct CraneliftBuilder *ctx, CraneliftValue cond, CraneliftBlock bb_default, size_t num_cases,
                        u64 values[], CraneliftBlock blocks[]);

void cranelift_finalize(struct CraneliftBuilder *ctx);

size_t cranelift_call(struct CraneliftBuilder *ctx, struct CraneliftModule *module, CraneliftFunction func,
                      size_t num_args, CraneliftValue args[], CraneliftValue results[]);

CraneliftValue cranelift_function_addr(struct CraneliftBuilder *ctx, struct CraneliftModule *module,
                                       CraneliftFunction func);

size_t cranelift_call_indirect(struct CraneliftBuilder *ctx, struct CraneliftSignature **sig, CraneliftValue addr,
                               size_t num_args, CraneliftValue args[], CraneliftValue results[]);

void cranelift_emit_small_memory_copy(struct CraneliftBuilder *ctx, struct CraneliftModule *module, CraneliftValue dest,
                                      CraneliftValue src, u64 size, u8 dest_align, u8 src_align, bool non_overlapping);

void cranelift_emit_small_memset(struct CraneliftBuilder *ctx, struct CraneliftModule *module, CraneliftValue buffer,
                                 u8 ch, u64 size, u8 buffer_align);

CraneliftValue cranelift_fadd(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fsub(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fneg(struct CraneliftBuilder *ctx, CraneliftValue val);

CraneliftValue cranelift_fmul(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fdiv(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_iadd(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_iadd_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, i64 imm);

CraneliftValue cranelift_isub(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_ineg(struct CraneliftBuilder *ctx, CraneliftValue val);

CraneliftValue cranelift_imul(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_imul_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, i64 imm);

CraneliftValue cranelift_sdiv(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_sdiv_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, i64 imm);

CraneliftValue cranelift_udiv(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_udiv_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, i64 imm);

CraneliftValue cranelift_srem(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_srem_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, i64 imm);

CraneliftValue cranelift_urem(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_urem_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, i64 imm);

CraneliftValue cranelift_band(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_band_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, i64 imm);

CraneliftValue cranelift_bnot(struct CraneliftBuilder *ctx, CraneliftValue val);

CraneliftValue cranelift_bor(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_bor_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, i64 imm);

CraneliftValue cranelift_bxor(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_bxor_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, i64 imm);

CraneliftValue cranelift_ishl(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_ishl_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, i64 imm);

CraneliftValue cranelift_ushr(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_ushr_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, i64 imm);

CraneliftValue cranelift_sshr(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_sshr_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, i64 imm);

CraneliftValue cranelift_fcmp_eq(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_ne(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_gt(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_ge(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_lt(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_le(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_ueq(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_une(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_ugt(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_uge(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_ult(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_ule(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_icmp_eq(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_icmp_eq_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, i64 imm);

CraneliftValue cranelift_icmp_ne(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_icmp_ne_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, i64 imm);

CraneliftValue cranelift_icmp_sgt(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_icmp_sgt_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, i64 imm);

CraneliftValue cranelift_icmp_sge(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_icmp_sge_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, i64 imm);

CraneliftValue cranelift_icmp_slt(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_icmp_slt_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, i64 imm);

CraneliftValue cranelift_icmp_sle(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_icmp_sle_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, i64 imm);

CraneliftValue cranelift_icmp_ugt(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_icmp_ugt_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, i64 imm);

CraneliftValue cranelift_icmp_uge(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_icmp_uge_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, i64 imm);

CraneliftValue cranelift_icmp_ult(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_icmp_ult_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, i64 imm);

CraneliftValue cranelift_icmp_ule(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_icmp_ule_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, i64 imm);

CraneliftType cranelift_typeof(struct CraneliftBuilder *ctx, CraneliftValue val);

CraneliftValue cranelift_ireduce(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftType type);

CraneliftValue cranelift_uextend(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftType type);

CraneliftValue cranelift_sextend(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftType type);

CraneliftValue cranelift_select(struct CraneliftBuilder *ctx, CraneliftValue cond, CraneliftValue lhs,
                                CraneliftValue rhs);

CraneliftValue cranelift_fcvt_to_sint(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftType type);

CraneliftValue cranelift_fcvt_to_uint(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftType type);

CraneliftValue cranelift_fcvt_from_sint(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftType type);

CraneliftValue cranelift_fcvt_from_uint(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftType type);

CraneliftValue cranelift_fpromote(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftType type);

CraneliftValue cranelift_fdemote(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftType type);

CraneliftValue cranelift_bitcast(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftType type);

#endif
