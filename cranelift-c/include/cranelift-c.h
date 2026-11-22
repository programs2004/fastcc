#ifndef CRANELIFT_C_H
#define CRANELIFT_C_H

#include "linux/types.h"

#include <stddef.h>

struct CraneliftData;
struct CraneliftModule;
struct CraneliftBuilder;
struct CraneliftSignature;

typedef u32 CraneliftBlock;
typedef u32 CraneliftValue;
typedef u32 CraneliftGlobal;
typedef u32 CraneliftContext;
typedef u32 CraneliftFunction;
typedef u32 CraneliftStackSlot;

enum CraneliftType {
    CRANELIFT_TYPE_I8 = 0,
    CRANELIFT_TYPE_I16 = 1,
    CRANELIFT_TYPE_I32 = 2,
    CRANELIFT_TYPE_I64 = 3,
    CRANELIFT_TYPE_I128 = 4,
    CRANELIFT_TYPE_F32 = 5,
    CRANELIFT_TYPE_F64 = 6,
    CRANELIFT_TYPE_I8X2 = 7,
    CRANELIFT_TYPE_I8X4 = 8,
    CRANELIFT_TYPE_I16X2 = 9,
    CRANELIFT_TYPE_F16X2 = 10,
    CRANELIFT_TYPE_I8X8 = 11,
    CRANELIFT_TYPE_I16X4 = 12,
    CRANELIFT_TYPE_I32X2 = 13,
    CRANELIFT_TYPE_F16X4 = 14,
    CRANELIFT_TYPE_F32X2 = 15,
    CRANELIFT_TYPE_I8X16 = 16,
    CRANELIFT_TYPE_I16X8 = 17,
    CRANELIFT_TYPE_I32X4 = 18,
    CRANELIFT_TYPE_I64X2 = 19,
    CRANELIFT_TYPE_F16X8 = 20,
    CRANELIFT_TYPE_F32X4 = 21,
    CRANELIFT_TYPE_F64X2 = 22,
    CRANELIFT_TYPE_I8X32 = 23,
    CRANELIFT_TYPE_I16X16 = 24,
    CRANELIFT_TYPE_I32X8 = 25,
    CRANELIFT_TYPE_I64X4 = 26,
    CRANELIFT_TYPE_I128X2 = 27,
    CRANELIFT_TYPE_F16X16 = 28,
    CRANELIFT_TYPE_F32X8 = 29,
    CRANELIFT_TYPE_F64X4 = 30,
    CRANELIFT_TYPE_F128X2 = 31,
    CRANELIFT_TYPE_I8X64 = 32,
    CRANELIFT_TYPE_I16X32 = 33,
    CRANELIFT_TYPE_I32X16 = 34,
    CRANELIFT_TYPE_I64X8 = 35,
    CRANELIFT_TYPE_I128X4 = 36,
    CRANELIFT_TYPE_F16X32 = 37,
    CRANELIFT_TYPE_F32X16 = 38,
    CRANELIFT_TYPE_F64X8 = 39,
    CRANELIFT_TYPE_F128X4 = 40,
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

enum CraneliftRelocKind {
    CRANELIFT_RELOC_X86_CALL_PLT_REL4 = 0,
};

enum CraneliftArgumentExtension {
    CRANELIFT_ARGUMENT_EXTENSION_NONE = 0,
    CRANELIFT_ARGUMENT_EXTENSION_UEXT = 1,
    CRANELIFT_ARGUMENT_EXTENSION_SEXT = 2,
};

typedef enum CraneliftType CraneliftType;
typedef enum CraneliftLinkage CraneliftLinkage;
typedef enum CraneliftOptLevel CraneliftOptLevel;
typedef enum CraneliftRelocKind CraneliftRelocKind;
typedef enum CraneliftArgumentExtension CraneliftArgumentExtension;

struct CraneliftFunctionReloc {
    u32 offset;
    s64 addend;
    CraneliftRelocKind kind;
    CraneliftFunction function;
};

u8 cranelift_type_size(CraneliftType type);

struct CraneliftModule *cranelift_module_create(const char *target, CraneliftOptLevel level, bool verify);

void cranelift_dispose(struct CraneliftModule *ctx);

bool cranelift_write_ir(struct CraneliftModule *ctx, const char *path);

bool cranelift_write_obj(struct CraneliftModule *ctx, const char *path);

CraneliftFunction cranelift_declare_function(struct CraneliftModule *ctx, struct CraneliftSignature *sig,
                                             const char *name, CraneliftLinkage linkage);

void cranelift_define_function(struct CraneliftModule *ctx, CraneliftFunction func, CraneliftContext context);

CraneliftFunction cranelift_define_function_bytes(struct CraneliftModule *ctx, struct CraneliftSignature *sig,
                                                  const u8 bytes[], size_t num_bytes,
                                                  const struct CraneliftFunctionReloc relocs[], size_t num_relocs);

CraneliftGlobal cranelift_declare_global(struct CraneliftModule *ctx, const char *name, CraneliftLinkage linkage,
                                         bool readonly);

CraneliftContext cranelift_context_create(struct CraneliftModule *ctx, struct CraneliftSignature **sig,
                                          const char *name);

struct CraneliftSignature *cranelift_signature_create(struct CraneliftModule *module);

void cranelift_signature_add_param(struct CraneliftSignature *ctx, CraneliftType type,
                                   CraneliftArgumentExtension extension);

void cranelift_signature_add_param_by_val(struct CraneliftSignature *ctx, CraneliftType type, u32 size);

void cranelift_signature_add_param_struct_return(struct CraneliftSignature *ctx, CraneliftType type);

void cranelift_signature_add_return(struct CraneliftSignature *ctx, CraneliftType type,
                                    CraneliftArgumentExtension extension);

struct CraneliftData *cranelift_data_create(size_t num_bytes, size_t alignment);

void cranelift_data_write(struct CraneliftData *ctx, size_t offset, const u8 bytes[], size_t num_bytes);

void cranelift_data_write_global_addr(struct CraneliftModule *ctx, struct CraneliftData *data, size_t offset,
                                      CraneliftGlobal global, s64 addend);

void cranelift_data_write_function_addr(struct CraneliftModule *ctx, struct CraneliftData *data, size_t offset,
                                        CraneliftFunction func);

void cranelift_global_init(struct CraneliftModule *ctx, CraneliftGlobal global, struct CraneliftData *data);

struct CraneliftBuilder *cranelift_builder_create(struct CraneliftModule *ctx, CraneliftContext context);

CraneliftBlock cranelift_create_block(struct CraneliftBuilder *ctx);

void cranelift_append_block_function_params(struct CraneliftBuilder *ctx, CraneliftBlock block);

CraneliftValue cranelift_append_block_param(struct CraneliftBuilder *ctx, CraneliftBlock block, CraneliftType type);

void cranelift_switch_to_block(struct CraneliftBuilder *ctx, CraneliftBlock block);

CraneliftValue cranelift_block_param(struct CraneliftBuilder *ctx, CraneliftBlock block, size_t index);

CraneliftValue cranelift_iconst(struct CraneliftBuilder *ctx, CraneliftType type, s64 value);

CraneliftValue cranelift_vconst(struct CraneliftBuilder *ctx, CraneliftType type, const u8 bytes[]);

CraneliftValue cranelift_iconcat(struct CraneliftBuilder *ctx, CraneliftValue lo, CraneliftValue hi);

CraneliftValue cranelift_fconst(struct CraneliftBuilder *ctx, CraneliftType type, f64 value);

CraneliftValue cranelift_stack_addr(struct CraneliftBuilder *ctx, CraneliftStackSlot slot, size_t offset);

CraneliftValue cranelift_frame_pointer(struct CraneliftBuilder *ctx);

CraneliftValue cranelift_global_addr(struct CraneliftBuilder *ctx, struct CraneliftModule *module,
                                     CraneliftGlobal global);

CraneliftStackSlot cranelift_create_stack_slot(struct CraneliftBuilder *ctx, size_t size, u8 align);

void cranelift_store(struct CraneliftBuilder *ctx, CraneliftValue addr, CraneliftValue value, size_t offset, u8 align);

void cranelift_atomic_store(struct CraneliftBuilder *ctx, CraneliftValue addr, CraneliftValue value, u8 align);

CraneliftValue cranelift_load(struct CraneliftBuilder *ctx, CraneliftType type, CraneliftValue addr, size_t offset,
                              u8 align);

CraneliftValue cranelift_atomic_load(struct CraneliftBuilder *ctx, CraneliftType type, CraneliftValue addr, u8 align);

CraneliftValue cranelift_atomic_xchg(struct CraneliftBuilder *ctx, CraneliftValue addr, CraneliftValue value, u8 align);

CraneliftValue cranelift_atomic_add(struct CraneliftBuilder *ctx, CraneliftValue addr, CraneliftValue value, u8 align);

CraneliftValue cranelift_atomic_sub(struct CraneliftBuilder *ctx, CraneliftValue addr, CraneliftValue value, u8 align);

CraneliftValue cranelift_atomic_and(struct CraneliftBuilder *ctx, CraneliftValue addr, CraneliftValue value, u8 align);

CraneliftValue cranelift_atomic_nand(struct CraneliftBuilder *ctx, CraneliftValue addr, CraneliftValue value, u8 align);

CraneliftValue cranelift_atomic_or(struct CraneliftBuilder *ctx, CraneliftValue addr, CraneliftValue value, u8 align);

CraneliftValue cranelift_atomic_xor(struct CraneliftBuilder *ctx, CraneliftValue addr, CraneliftValue value, u8 align);

CraneliftValue cranelift_atomic_smax(struct CraneliftBuilder *ctx, CraneliftValue addr, CraneliftValue value, u8 align);

CraneliftValue cranelift_atomic_smin(struct CraneliftBuilder *ctx, CraneliftValue addr, CraneliftValue value, u8 align);

CraneliftValue cranelift_atomic_umax(struct CraneliftBuilder *ctx, CraneliftValue addr, CraneliftValue value, u8 align);

CraneliftValue cranelift_atomic_umin(struct CraneliftBuilder *ctx, CraneliftValue addr, CraneliftValue value, u8 align);

CraneliftValue cranelift_atomic_cas(struct CraneliftBuilder *ctx, CraneliftValue addr, CraneliftValue expected,
                                    CraneliftValue desired, u8 align);

void cranelift_br(struct CraneliftBuilder *ctx, CraneliftBlock block, CraneliftValue values[], size_t num_values);

void cranelift_brif(struct CraneliftBuilder *ctx, CraneliftValue cond, CraneliftBlock block_true,
                    CraneliftBlock block_false, CraneliftValue true_values[], size_t num_trues,
                    CraneliftValue false_values[], size_t num_falses);

void cranelift_return(struct CraneliftBuilder *ctx, CraneliftValue values[], size_t num_values);

void cranelift_trap(struct CraneliftBuilder *ctx);

void cranelift_fence(struct CraneliftBuilder *ctx);

void cranelift_br_table(struct CraneliftBuilder *ctx, CraneliftValue cond, CraneliftBlock bb_default, u64 values[],
                        CraneliftBlock blocks[], size_t num_cases);

void cranelift_finalize(struct CraneliftBuilder *ctx, struct CraneliftModule *module);

size_t cranelift_call(struct CraneliftBuilder *ctx, struct CraneliftModule *module, CraneliftFunction func,
                      CraneliftValue args[], size_t num_args, CraneliftValue results[]);

size_t cranelift_call_with_signature(struct CraneliftBuilder *ctx, struct CraneliftModule *module,
                                     struct CraneliftSignature *sig, CraneliftFunction func, CraneliftValue args[],
                                     size_t num_args, CraneliftValue results[]);

CraneliftValue cranelift_function_addr(struct CraneliftBuilder *ctx, struct CraneliftModule *module,
                                       CraneliftFunction func);

size_t cranelift_call_indirect(struct CraneliftBuilder *ctx, struct CraneliftSignature *sig, CraneliftValue addr,
                               CraneliftValue args[], size_t num_args, CraneliftValue results[]);

CraneliftValue cranelift_fabs(struct CraneliftBuilder *ctx, CraneliftValue val);

CraneliftValue cranelift_fceil(struct CraneliftBuilder *ctx, CraneliftValue val);

CraneliftValue cranelift_ffloor(struct CraneliftBuilder *ctx, CraneliftValue val);

CraneliftValue cranelift_ftrunc(struct CraneliftBuilder *ctx, CraneliftValue val);

CraneliftValue cranelift_fnearest(struct CraneliftBuilder *ctx, CraneliftValue val);

CraneliftValue cranelift_sqrt(struct CraneliftBuilder *ctx, CraneliftValue val);

CraneliftValue cranelift_fneg(struct CraneliftBuilder *ctx, CraneliftValue val);

CraneliftValue cranelift_fadd(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fsub(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fmul(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fdiv(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fmax(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fmin(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fma(struct CraneliftBuilder *ctx, CraneliftValue value, CraneliftValue mul,
                             CraneliftValue add);

CraneliftValue cranelift_fcopysign(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_iadd(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_iadd_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_band_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_bor_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_bxor_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_ishl_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_ushr_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_sshr_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_rotl_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_rotr_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_sdiv_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_srem_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_udiv_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_urem_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_sadd_overflow(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs,
                                       CraneliftValue *overflow);

CraneliftValue cranelift_uadd_overflow(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs,
                                       CraneliftValue *overflow);

CraneliftValue cranelift_ssub_overflow(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs,
                                       CraneliftValue *overflow);

CraneliftValue cranelift_usub_overflow(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs,
                                       CraneliftValue *overflow);

CraneliftValue cranelift_smul_overflow(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs,
                                       CraneliftValue *overflow);

CraneliftValue cranelift_umul_overflow(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs,
                                       CraneliftValue *overflow);

CraneliftValue cranelift_isub(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_iabs(struct CraneliftBuilder *ctx, CraneliftValue val);

CraneliftValue cranelift_ineg(struct CraneliftBuilder *ctx, CraneliftValue val);

CraneliftValue cranelift_imul(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_imul_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_sdiv(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_udiv(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_srem(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_urem(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_smax(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_smin(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_umax(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_umin(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_band(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_bnot(struct CraneliftBuilder *ctx, CraneliftValue val);

CraneliftValue cranelift_clz(struct CraneliftBuilder *ctx, CraneliftValue val);

CraneliftValue cranelift_ctz(struct CraneliftBuilder *ctx, CraneliftValue val);

CraneliftValue cranelift_popcnt(struct CraneliftBuilder *ctx, CraneliftValue val);

CraneliftValue cranelift_bswap(struct CraneliftBuilder *ctx, CraneliftValue val);

CraneliftValue cranelift_bitrev(struct CraneliftBuilder *ctx, CraneliftValue val);

CraneliftValue cranelift_rotl(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftValue amount);

CraneliftValue cranelift_rotr(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftValue amount);

CraneliftValue cranelift_bor(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_bxor(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_ishl(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_ushr(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_sshr(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_eq(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_ne(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_gt(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_ge(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_lt(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_le(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_ueq(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_une(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_ord(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_uno(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_ugt(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_uge(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_ult(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_fcmp_ule(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_icmp_eq(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_icmp_eq_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_icmp_ne_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_icmp_sgt_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_icmp_sge_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_icmp_slt_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_icmp_sle_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_icmp_ugt_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_icmp_uge_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_icmp_ult_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_icmp_ule_imm(struct CraneliftBuilder *ctx, CraneliftValue lhs, s64 imm);

CraneliftValue cranelift_icmp_ne(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_icmp_sgt(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_icmp_sge(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_icmp_slt(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_icmp_sle(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_icmp_ugt(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_icmp_uge(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_icmp_ult(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftValue cranelift_icmp_ule(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs);

CraneliftType cranelift_typeof(struct CraneliftBuilder *ctx, CraneliftValue val);

CraneliftValue cranelift_ireduce(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftType type);

CraneliftValue cranelift_uextend(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftType type);

CraneliftValue cranelift_splat(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftType type);

CraneliftValue cranelift_extractlane(struct CraneliftBuilder *ctx, CraneliftValue vector, u8 lane);

CraneliftValue cranelift_insertlane(struct CraneliftBuilder *ctx, CraneliftValue vector, CraneliftValue value, u8 lane);

CraneliftValue cranelift_shuffle(struct CraneliftBuilder *ctx, CraneliftValue lhs, CraneliftValue rhs, const u8 mask[]);

CraneliftValue cranelift_sextend(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftType type);

CraneliftValue cranelift_swiden_low(struct CraneliftBuilder *ctx, CraneliftValue val);

CraneliftValue cranelift_uwiden_low(struct CraneliftBuilder *ctx, CraneliftValue val);

CraneliftValue cranelift_scalar_to_vector(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftType type);

CraneliftValue cranelift_select(struct CraneliftBuilder *ctx, CraneliftValue cond, CraneliftValue lhs,
                                CraneliftValue rhs);

CraneliftValue cranelift_bitselect(struct CraneliftBuilder *ctx, CraneliftValue cond, CraneliftValue lhs,
                                   CraneliftValue rhs);

CraneliftValue cranelift_fcvt_to_sint(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftType type);

CraneliftValue cranelift_fcvt_to_uint(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftType type);

CraneliftValue cranelift_fcvt_from_sint(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftType type);

CraneliftValue cranelift_fcvt_from_uint(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftType type);

CraneliftValue cranelift_fpromote(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftType type);

CraneliftValue cranelift_fdemote(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftType type);

CraneliftValue cranelift_bitcast(struct CraneliftBuilder *ctx, CraneliftValue val, CraneliftType type);

#endif
