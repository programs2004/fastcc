#ifndef LIR_H
#define LIR_H

#include "mpf.h"
#include "mpi.h"

#include "linux/list.h"

struct LirModule {
    struct arena arena;
    struct target *target;
    struct list_head globals;
    struct list_head functions;
};

void lir_module_init(struct LirModule *ctx, struct target *target);

void lir_module_dispose(struct LirModule *ctx);

struct LirType {
    enum LirTypeKind {
        LIR_TYPE_I8,
        LIR_TYPE_I8X2,
        LIR_TYPE_I8X4,
        LIR_TYPE_I8X8,
        LIR_TYPE_I8X16,
        LIR_TYPE_I16,
        LIR_TYPE_I16X2,
        LIR_TYPE_I16X4,
        LIR_TYPE_I16X8,
        LIR_TYPE_I32,
        LIR_TYPE_I32X2,
        LIR_TYPE_I32X4,
        LIR_TYPE_I64,
        LIR_TYPE_I64X2,
        LIR_TYPE_I128,
        LIR_TYPE_F16,
        LIR_TYPE_F16X2,
        LIR_TYPE_F16X4,
        LIR_TYPE_F16X8,
        LIR_TYPE_F32,
        LIR_TYPE_F32X2,
        LIR_TYPE_F32X4,
        LIR_TYPE_F64,
        LIR_TYPE_F64X2,
        LIR_TYPE_F128,
    } kind : 16;

    u32 size : 8;
    u32 alignment : 8;
};

struct LirType lir_type_i8(void);

struct LirType lir_type_i8x2(void);

struct LirType lir_type_i8x4(void);

struct LirType lir_type_i8x8(void);

struct LirType lir_type_i8x16(void);

struct LirType lir_type_i16(void);

struct LirType lir_type_i16x2(void);

struct LirType lir_type_i16x4(void);

struct LirType lir_type_i16x8(void);

struct LirType lir_type_i32(void);

struct LirType lir_type_i32x2(void);

struct LirType lir_type_i32x4(void);

struct LirType lir_type_i64(void);

struct LirType lir_type_i64x2(void);

struct LirType lir_type_i128(void);

struct LirType lir_type_f16(void);

struct LirType lir_type_f16x2(void);

struct LirType lir_type_f16x4(void);

struct LirType lir_type_f16x8(void);

struct LirType lir_type_f32(void);

struct LirType lir_type_f32x2(void);

struct LirType lir_type_f32x4(void);

struct LirType lir_type_f64(void);

struct LirType lir_type_f64x2(void);

struct LirType lir_type_f128(void);

bool lir_type_equal(struct LirType a, struct LirType b);

u32 lir_type_lanes(struct LirType type);

struct LirType lir_type_lane(struct LirType type);

struct LirType lir_type_vector(struct LirType elem, u32 count);

enum LirAbiKind {
    LIR_ABI_NONE,
    LIR_ABI_SEXT,
    LIR_ABI_UEXT,
    LIR_ABI_SRET,
    LIR_ABI_BYVAL,
};

struct LirSignature {
    bool variadic;
    size_t num_fixed;
    struct list_head params;
    struct list_head returns;
};

struct LirSignature *lir_signature_new(struct LirModule *ctx, size_t num_fixed, bool variadic);

struct LirSignatureReturn {
    enum LirAbiKind kind;
    struct LirType type;
    struct list_head node;
};

void lir_signature_add_return(struct LirModule *ctx, struct LirSignature *signature, struct LirType type);

void lir_signature_add_return_sext(struct LirModule *ctx, struct LirSignature *signature, struct LirType type);

void lir_signature_add_return_uext(struct LirModule *ctx, struct LirSignature *signature, struct LirType type);

struct LirSignatureParam {
    union {
        u64 size;
        struct LirType type;
    };

    enum LirAbiKind kind;
    struct list_head node;
};

struct LirSignatureParam *lir_signature_add_param(struct LirModule *ctx, struct LirSignature *signature,
                                                  struct LirType type);

struct LirSignatureParam *lir_signature_add_param_sext(struct LirModule *ctx, struct LirSignature *signature,
                                                       struct LirType type);

struct LirSignatureParam *lir_signature_add_param_uext(struct LirModule *ctx, struct LirSignature *signature,
                                                       struct LirType type);

struct LirSignatureParam *lir_signature_add_param_sret(struct LirModule *ctx, struct LirSignature *signature);

struct LirSignatureParam *lir_signature_add_param_byval(struct LirModule *ctx, struct LirSignature *signature,
                                                        u64 size);

enum LirLinkageKind {
    LIR_LINKAGE_LOCAL,
    LIR_LINKAGE_EXPORT,
    LIR_LINKAGE_IMPORT,
};

struct LirSymbol {
    enum LirSymbolKind {
        LIR_SYMBOL_GLOBAL,
        LIR_SYMBOL_FUNCTION,
    } kind;

    enum LirLinkageKind linkage;
    const char *name;
};

struct LirData {
    size_t size;
    u64 alignment;
    struct list_head relocations;
    unsigned char bytes[];
};

struct LirData *lir_data_new(struct LirModule *ctx, size_t size, u64 alignment);

struct LirRelocation {
    size_t offset;
    s64 addend;
    struct LirSymbol *symbol;
    struct list_head node;
};

void lir_data_add_relocation(struct LirModule *ctx, struct LirData *data, size_t offset, s64 addend,
                             struct LirSymbol *symbol);

struct LirGlobal {
    union {
        struct LirSymbol;
        struct LirSymbol symbol;
    };

    bool readonly;
    struct LirData *init;
    struct list_head node;
};

struct LirGlobal *lir_module_global(struct LirModule *ctx, const char *name, enum LirLinkageKind linkage,
                                    bool readonly);

struct LirFunction {
    union {
        struct LirSymbol;
        struct LirSymbol symbol;
    };

    struct list_head blocks;
    struct LirSignature *signature;
    struct list_head node;
};

struct LirFunction *lir_module_function(struct LirModule *ctx, struct LirSignature *signature, const char *name,
                                        enum LirLinkageKind linkage);

struct LirValue {
    size_t index;
    struct LirType type;
    struct LirInst *inst;
};

struct LirValue *lir_value_new(struct LirModule *module, struct LirInst *inst, struct LirType type, size_t index);

struct LirBuilder {
    struct LirBlock *current;
    struct list_head *insert;
    struct LirModule *module;
    struct LirFunction *function;
};

void lir_builder_init(struct LirBuilder *ctx, struct LirModule *module, struct LirFunction *function);

struct LirBlock {
    struct list_head insts;
    struct list_head node;
};

struct LirBlock *lir_block_new(struct LirBuilder *ctx);

void lir_builder_append(struct LirBuilder *ctx, struct LirBlock *block);

void lir_builder_insert(struct LirBuilder *ctx, struct LirBlock *block);

void lir_builder_switch(struct LirBuilder *ctx, struct LirBlock *block);

struct LirInst {
    enum LirInstKind {
        LIR_INST_ALLOCA_DYNAMIC,
        LIR_INST_ALLOCA,
        LIR_INST_ATOMIC_CAS,
        LIR_INST_ATOMIC_LOAD,
        LIR_INST_ATOMIC_RMW_ADD,
        LIR_INST_ATOMIC_RMW_AND,
        LIR_INST_ATOMIC_RMW_NAND,
        LIR_INST_ATOMIC_RMW_OR,
        LIR_INST_ATOMIC_RMW_SMAX,
        LIR_INST_ATOMIC_RMW_SMIN,
        LIR_INST_ATOMIC_RMW_SUB,
        LIR_INST_ATOMIC_RMW_UMAX,
        LIR_INST_ATOMIC_RMW_UMIN,
        LIR_INST_ATOMIC_RMW_XCHG,
        LIR_INST_ATOMIC_RMW_XOR,
        LIR_INST_ATOMIC_STORE,
        LIR_INST_BAND,
        LIR_INST_BITCAST,
        LIR_INST_BITREV,
        LIR_INST_BITSELECT,
        LIR_INST_BNOT,
        LIR_INST_BOR,
        LIR_INST_BR_TABLE,
        LIR_INST_BRIF,
        LIR_INST_BSWAP,
        LIR_INST_BXOR,
        LIR_INST_CALL_INDIRECT,
        LIR_INST_CALL,
        LIR_INST_CEIL,
        LIR_INST_CLZ,
        LIR_INST_CTZ,
        LIR_INST_EXTRACTLANE,
        LIR_INST_FABS,
        LIR_INST_FADD,
        LIR_INST_FCMP_EQ,
        LIR_INST_FCMP_GE,
        LIR_INST_FCMP_GT,
        LIR_INST_FCMP_LE,
        LIR_INST_FCMP_LT,
        LIR_INST_FCMP_NE,
        LIR_INST_FCMP_ONE,
        LIR_INST_FCMP_ORD,
        LIR_INST_FCMP_UEQ,
        LIR_INST_FCMP_UGE,
        LIR_INST_FCMP_UGT,
        LIR_INST_FCMP_ULE,
        LIR_INST_FCMP_ULT,
        LIR_INST_FCMP_UNO,
        LIR_INST_FCONST,
        LIR_INST_FCOPYSIGN,
        LIR_INST_FCVT_FROM_SINT,
        LIR_INST_FCVT_FROM_UINT,
        LIR_INST_FCVT_TO_SINT_SAT,
        LIR_INST_FCVT_TO_SINT,
        LIR_INST_FCVT_TO_UINT_SAT,
        LIR_INST_FCVT_TO_UINT,
        LIR_INST_FDEMOTE,
        LIR_INST_FDIV,
        LIR_INST_FENCE,
        LIR_INST_FLOOR,
        LIR_INST_FMA,
        LIR_INST_FMAX,
        LIR_INST_FMIN,
        LIR_INST_FMUL,
        LIR_INST_FNEG,
        LIR_INST_FPROMOTE,
        LIR_INST_FSUB,
        LIR_INST_FUNC_ADDR,
        LIR_INST_IABS,
        LIR_INST_IADD,
        LIR_INST_ICMP_EQ,
        LIR_INST_ICMP_NE,
        LIR_INST_ICMP_SGE,
        LIR_INST_ICMP_SGT,
        LIR_INST_ICMP_SLE,
        LIR_INST_ICMP_SLT,
        LIR_INST_ICMP_UGE,
        LIR_INST_ICMP_UGT,
        LIR_INST_ICMP_ULE,
        LIR_INST_ICMP_ULT,
        LIR_INST_ICONCAT,
        LIR_INST_ICONST,
        LIR_INST_IMUL,
        LIR_INST_INEG,
        LIR_INST_INSERTLANE,
        LIR_INST_IREDUCE,
        LIR_INST_ISHL,
        LIR_INST_ISUB,
        LIR_INST_JUMP,
        LIR_INST_LOAD,
        LIR_INST_NEAREST,
        LIR_INST_PARAM,
        LIR_INST_PHI,
        LIR_INST_POPCNT,
        LIR_INST_RETURN,
        LIR_INST_ROTL,
        LIR_INST_ROTR,
        LIR_INST_SADD_OVERFLOW,
        LIR_INST_SCALAR_TO_VECTOR,
        LIR_INST_SDIV,
        LIR_INST_SELECT,
        LIR_INST_SEQUENCE_POINT,
        LIR_INST_SEXTEND,
        LIR_INST_SHUFFLE,
        LIR_INST_SMAX,
        LIR_INST_SMIN,
        LIR_INST_SMUL_OVERFLOW,
        LIR_INST_SMULHI,
        LIR_INST_SPLAT,
        LIR_INST_SQRT,
        LIR_INST_SREM,
        LIR_INST_SSHR,
        LIR_INST_SSUB_OVERFLOW,
        LIR_INST_STORE,
        LIR_INST_SWIDEN_LOW,
        LIR_INST_SYMBOL_VALUE,
        LIR_INST_TRAP,
        LIR_INST_TRUNC,
        LIR_INST_UADD_OVERFLOW,
        LIR_INST_UDIV,
        LIR_INST_UEXTEND,
        LIR_INST_UMAX,
        LIR_INST_UMIN,
        LIR_INST_UMUL_OVERFLOW,
        LIR_INST_UMULHI,
        LIR_INST_UREM,
        LIR_INST_USHR,
        LIR_INST_USUB_OVERFLOW,
        LIR_INST_UWIDEN_LOW,
        LIR_INST_VA_START,
        LIR_INST_VCONST,
    } kind;

    struct list_head node;
};

struct LirInst *lir_emit_trap(struct LirBuilder *ctx);

struct LirInst *lir_emit_fence(struct LirBuilder *ctx);

struct LirInst *lir_emit_sequence_point(struct LirBuilder *ctx);

struct LirJumpInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    struct LirBlock *block;
};

struct LirInst *lir_emit_jump(struct LirBuilder *ctx, struct LirBlock *block);

struct LirBrIfInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    struct LirValue *cond;
    struct LirBlock *then_block;
    struct LirBlock *else_block;
};

struct LirInst *lir_emit_brif(struct LirBuilder *ctx, struct LirValue *cond, struct LirBlock *then_block,
                              struct LirBlock *else_block);

struct LirBrTableInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    struct LirValue *index;
    struct LirBlock *else_block;

    size_t count;
    struct LirBlock *blocks[];
};

struct LirInst *lir_emit_br_table(struct LirBuilder *ctx, struct LirValue *index, struct LirBlock *else_block,
                                  struct LirBlock *blocks[], size_t count);

struct LirReturnInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    struct LirValue *values[];
};

struct LirInst *lir_emit_return(struct LirBuilder *ctx, struct LirValue *values[]);

struct LirCallInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    struct LirSignature *signature;
    struct LirFunction *function;
    struct LirValue *args[];
};

struct LirInst *lir_emit_call(struct LirBuilder *ctx, struct LirSignature *signature, struct LirFunction *function,
                              struct LirValue *args[], struct LirValue *results[]);

struct LirCallIndirectInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    struct LirSignature *signature;
    struct LirValue *callee;
    struct LirValue *args[];
};

struct LirInst *lir_emit_call_indirect(struct LirBuilder *ctx, struct LirSignature *signature, struct LirValue *callee,
                                       struct LirValue *args[], struct LirValue *results[]);

struct LirFuncAddrInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    struct LirFunction *function;
};

struct LirValue *lir_emit_func_addr(struct LirBuilder *ctx, struct LirFunction *function);

struct LirCastInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    struct LirType type;
    struct LirValue *value;
};

struct LirValue *lir_emit_splat(struct LirBuilder *ctx, struct LirValue *value, struct LirType type);

struct LirValue *lir_emit_bitcast(struct LirBuilder *ctx, struct LirValue *value, struct LirType type);

struct LirValue *lir_emit_scalar_to_vector(struct LirBuilder *ctx, struct LirValue *value, struct LirType type);

struct LirValue *lir_emit_ireduce(struct LirBuilder *ctx, struct LirValue *value, struct LirType type);

struct LirValue *lir_emit_uextend(struct LirBuilder *ctx, struct LirValue *value, struct LirType type);

struct LirValue *lir_emit_sextend(struct LirBuilder *ctx, struct LirValue *value, struct LirType type);

struct LirValue *lir_emit_fpromote(struct LirBuilder *ctx, struct LirValue *value, struct LirType type);

struct LirValue *lir_emit_fdemote(struct LirBuilder *ctx, struct LirValue *value, struct LirType type);

struct LirValue *lir_emit_fcvt_to_uint(struct LirBuilder *ctx, struct LirValue *value, struct LirType type);

struct LirValue *lir_emit_fcvt_to_sint(struct LirBuilder *ctx, struct LirValue *value, struct LirType type);

struct LirValue *lir_emit_fcvt_to_uint_sat(struct LirBuilder *ctx, struct LirValue *value, struct LirType type);

struct LirValue *lir_emit_fcvt_to_sint_sat(struct LirBuilder *ctx, struct LirValue *value, struct LirType type);

struct LirValue *lir_emit_fcvt_from_uint(struct LirBuilder *ctx, struct LirValue *value, struct LirType type);

struct LirValue *lir_emit_fcvt_from_sint(struct LirBuilder *ctx, struct LirValue *value, struct LirType type);

struct LirInsertLaneInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    u32 index;
    struct LirValue *vec;
    struct LirValue *value;
};

struct LirValue *lir_emit_insertlane(struct LirBuilder *ctx, struct LirValue *vec, struct LirValue *value, u32 index);

struct LirExtractLaneInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    u32 index;
    struct LirValue *vec;
};

struct LirValue *lir_emit_extractlane(struct LirBuilder *ctx, struct LirValue *vec, u32 index);

struct LirBinaryInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    struct LirValue *lhs;
    struct LirValue *rhs;
};

struct LirValue *lir_emit_smin(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_umin(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_smax(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_umax(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_icmp_eq(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_icmp_ne(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_icmp_slt(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_icmp_sge(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_icmp_sgt(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_icmp_sle(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_icmp_ult(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_icmp_uge(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_icmp_ugt(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_icmp_ule(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_iadd(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_isub(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_imul(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_umulhi(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_smulhi(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_udiv(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_sdiv(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_urem(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_srem(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_uadd_overflow(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs,
                                        struct LirValue **overflow);

struct LirValue *lir_emit_sadd_overflow(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs,
                                        struct LirValue **overflow);

struct LirValue *lir_emit_usub_overflow(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs,
                                        struct LirValue **overflow);

struct LirValue *lir_emit_ssub_overflow(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs,
                                        struct LirValue **overflow);

struct LirValue *lir_emit_umul_overflow(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs,
                                        struct LirValue **overflow);

struct LirValue *lir_emit_smul_overflow(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs,
                                        struct LirValue **overflow);

struct LirValue *lir_emit_band(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_bor(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_bxor(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_rotl(struct LirBuilder *ctx, struct LirValue *value, struct LirValue *amount);

struct LirValue *lir_emit_rotr(struct LirBuilder *ctx, struct LirValue *value, struct LirValue *amount);

struct LirValue *lir_emit_ishl(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_ushr(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_sshr(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_fcmp_ord(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_fcmp_uno(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_fcmp_eq(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_fcmp_ne(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_fcmp_one(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_fcmp_ueq(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_fcmp_lt(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_fcmp_le(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_fcmp_gt(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_fcmp_ge(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_fcmp_ult(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_fcmp_ule(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_fcmp_ugt(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_fcmp_uge(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_fadd(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_fsub(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_fmul(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_fdiv(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_fcopysign(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_fmin(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_fmax(struct LirBuilder *ctx, struct LirValue *lhs, struct LirValue *rhs);

struct LirValue *lir_emit_iconcat(struct LirBuilder *ctx, struct LirValue *lo, struct LirValue *hi);

struct LirLoadInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    u64 alignment;
    struct LirType type;
    struct LirValue *addr;
};

struct LirValue *lir_emit_load(struct LirBuilder *ctx, struct LirType type, struct LirValue *addr, u64 alignment);

struct LirValue *lir_emit_atomic_load(struct LirBuilder *ctx, struct LirType type, struct LirValue *addr,
                                      u64 alignment);

struct LirStoreInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    u64 alignment;
    struct LirValue *dst;
    struct LirValue *src;
};

struct LirInst *lir_emit_store(struct LirBuilder *ctx, struct LirValue *dst, struct LirValue *src, u64 alignment);

struct LirInst *lir_emit_atomic_store(struct LirBuilder *ctx, struct LirValue *dst, struct LirValue *src,
                                      u64 alignment);

struct LirSymbolValueInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    struct LirGlobal *global;
};

struct LirValue *lir_emit_symbol_value(struct LirBuilder *ctx, struct LirGlobal *global);

struct LirIConstInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    struct mpi value;
    struct LirType type;
};

struct LirValue *lir_emit_iconst(struct LirBuilder *ctx, struct LirType type, struct mpi value);

struct LirFConstInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    struct mpf value;
    struct LirType type;
};

struct LirValue *lir_emit_fconst(struct LirBuilder *ctx, struct LirType type, struct mpf value);

struct LirVConstInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    struct LirType type;
    unsigned char bytes[];
};

struct LirValue *lir_emit_vconst(struct LirBuilder *ctx, struct LirType type, const unsigned char bytes[]);

struct LirShuffleInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    u8 mask[16];
    struct LirValue *a;
    struct LirValue *b;
};

struct LirValue *lir_emit_shuffle(struct LirBuilder *ctx, struct LirValue *a, struct LirValue *b, const u8 mask[16]);

struct LirSelectInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    struct LirValue *cond;
    struct LirValue *then_value;
    struct LirValue *else_value;
};

struct LirValue *lir_emit_select(struct LirBuilder *ctx, struct LirValue *cond, struct LirValue *then_value,
                                 struct LirValue *else_value);

struct LirValue *lir_emit_bitselect(struct LirBuilder *ctx, struct LirValue *mask, struct LirValue *then_value,
                                    struct LirValue *else_value);

struct LirUnaryInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    struct LirValue *value;
};

struct LirValue *lir_emit_ineg(struct LirBuilder *ctx, struct LirValue *value);

struct LirValue *lir_emit_iabs(struct LirBuilder *ctx, struct LirValue *value);

struct LirValue *lir_emit_bnot(struct LirBuilder *ctx, struct LirValue *value);

struct LirValue *lir_emit_bitrev(struct LirBuilder *ctx, struct LirValue *value);

struct LirValue *lir_emit_clz(struct LirBuilder *ctx, struct LirValue *value);

struct LirValue *lir_emit_ctz(struct LirBuilder *ctx, struct LirValue *value);

struct LirValue *lir_emit_bswap(struct LirBuilder *ctx, struct LirValue *value);

struct LirValue *lir_emit_popcnt(struct LirBuilder *ctx, struct LirValue *value);

struct LirValue *lir_emit_sqrt(struct LirBuilder *ctx, struct LirValue *value);

struct LirValue *lir_emit_fneg(struct LirBuilder *ctx, struct LirValue *value);

struct LirValue *lir_emit_fabs(struct LirBuilder *ctx, struct LirValue *value);

struct LirValue *lir_emit_ceil(struct LirBuilder *ctx, struct LirValue *value);

struct LirValue *lir_emit_floor(struct LirBuilder *ctx, struct LirValue *value);

struct LirValue *lir_emit_trunc(struct LirBuilder *ctx, struct LirValue *value);

struct LirValue *lir_emit_nearest(struct LirBuilder *ctx, struct LirValue *value);

struct LirValue *lir_emit_swiden_low(struct LirBuilder *ctx, struct LirValue *value);

struct LirValue *lir_emit_uwiden_low(struct LirBuilder *ctx, struct LirValue *value);

struct LirFMulAddInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    struct LirValue *a;
    struct LirValue *b;
    struct LirValue *c;
};

struct LirValue *lir_emit_fma(struct LirBuilder *ctx, struct LirValue *a, struct LirValue *b, struct LirValue *c);

struct LirAtomicRMWInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    u64 alignment;
    struct LirValue *addr;
    struct LirValue *value;
};

struct LirValue *lir_emit_atomic_rmw_add(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                         u64 alignment);

struct LirValue *lir_emit_atomic_rmw_sub(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                         u64 alignment);

struct LirValue *lir_emit_atomic_rmw_and(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                         u64 alignment);

struct LirValue *lir_emit_atomic_rmw_nand(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                          u64 alignment);

struct LirValue *lir_emit_atomic_rmw_or(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                        u64 alignment);

struct LirValue *lir_emit_atomic_rmw_xor(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                         u64 alignment);

struct LirValue *lir_emit_atomic_rmw_xchg(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                          u64 alignment);

struct LirValue *lir_emit_atomic_rmw_umin(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                          u64 alignment);

struct LirValue *lir_emit_atomic_rmw_umax(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                          u64 alignment);

struct LirValue *lir_emit_atomic_rmw_smin(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                          u64 alignment);

struct LirValue *lir_emit_atomic_rmw_smax(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *value,
                                          u64 alignment);

struct LirAtomicCasInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    u64 alignment;
    struct LirValue *addr;
    struct LirValue *expected;
    struct LirValue *desired;
};

struct LirValue *lir_emit_atomic_cas(struct LirBuilder *ctx, struct LirValue *addr, struct LirValue *expected,
                                     struct LirValue *desired, u64 alignment);

struct LirAllocaInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    u64 size;
    u64 alignment;
};

struct LirValue *lir_emit_alloca(struct LirBuilder *ctx, u64 size, u64 alignment);

struct LirAllocaDynamicInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    u64 alignment;
    struct LirValue *size;
};

struct LirValue *lir_emit_alloca_dynamic(struct LirBuilder *ctx, struct LirValue *size, u64 alignment);

struct LirParamInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    size_t index;
};

struct LirValue *lir_emit_param(struct LirBuilder *ctx, struct LirType type, size_t index);

struct LirVAInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    struct LirValue *addr;
};

struct LirInst *lir_emit_va_start(struct LirBuilder *ctx, struct LirValue *addr);

struct LirPhiInst {
    union {
        struct LirInst;
        struct LirInst inst;
    };

    struct LirType type;
    struct list_head incomings;
};

struct LirValue *lir_emit_phi(struct LirBuilder *ctx, struct LirType type);

struct LirPhiIncoming {
    struct LirBlock *block;
    struct LirValue *value;
    struct list_head node;
};

void lir_phi_add_incoming(struct LirBuilder *ctx, struct LirValue *phi, struct LirBlock *block, struct LirValue *value);

static inline struct LirValue *lir_emit_smin_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_smin(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_umin_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_umin(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_smax_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_smax(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_umax_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_umax(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_icmp_eq_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_icmp_eq(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_icmp_ne_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_icmp_ne(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_icmp_slt_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_icmp_slt(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_icmp_sge_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_icmp_sge(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_icmp_sgt_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_icmp_sgt(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_icmp_sle_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_icmp_sle(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_icmp_ult_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_icmp_ult(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_icmp_uge_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_icmp_uge(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_icmp_ugt_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_icmp_ugt(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_icmp_ule_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_icmp_ule(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_iadd_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_iadd(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_isub_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_isub(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_imul_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    if (mpi_eq_imm_u(imm, 1))
        return lhs;

    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_imul(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_udiv_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    if (mpi_eq_imm_u(imm, 1))
        return lhs;

    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_udiv(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_sdiv_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    if (mpi_eq_imm_u(imm, 1))
        return lhs;

    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_sdiv(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_urem_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_urem(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_srem_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_srem(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_uadd_overflow_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm,
                                                          struct LirValue **overflow)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_uadd_overflow(ctx, lhs, rhs, overflow);
}

static inline struct LirValue *lir_emit_sadd_overflow_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm,
                                                          struct LirValue **overflow)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_sadd_overflow(ctx, lhs, rhs, overflow);
}

static inline struct LirValue *lir_emit_usub_overflow_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm,
                                                          struct LirValue **overflow)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_usub_overflow(ctx, lhs, rhs, overflow);
}

static inline struct LirValue *lir_emit_ssub_overflow_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm,
                                                          struct LirValue **overflow)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_ssub_overflow(ctx, lhs, rhs, overflow);
}

static inline struct LirValue *lir_emit_umul_overflow_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm,
                                                          struct LirValue **overflow)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_umul_overflow(ctx, lhs, rhs, overflow);
}

static inline struct LirValue *lir_emit_smul_overflow_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm,
                                                          struct LirValue **overflow)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_smul_overflow(ctx, lhs, rhs, overflow);
}

static inline struct LirValue *lir_emit_band_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_band(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_bor_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_bor(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_bxor_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    struct LirValue *rhs = lir_emit_iconst(ctx, lhs->type, imm);
    return lir_emit_bxor(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_rotl_imm(struct LirBuilder *ctx, struct LirValue *value, struct mpi imm)
{
    if (!mpi_usign(imm))
        return value;

    struct LirValue *amount = lir_emit_iconst(ctx, lir_type_lane(value->type), imm);
    return lir_emit_rotl(ctx, value, amount);
}

static inline struct LirValue *lir_emit_rotr_imm(struct LirBuilder *ctx, struct LirValue *value, struct mpi imm)
{
    if (!mpi_usign(imm))
        return value;

    struct LirValue *amount = lir_emit_iconst(ctx, lir_type_lane(value->type), imm);
    return lir_emit_rotr(ctx, value, amount);
}

static inline struct LirValue *lir_emit_ishl_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    struct LirValue *rhs = lir_emit_iconst(ctx, lir_type_lane(lhs->type), imm);
    return lir_emit_ishl(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_ushr_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    struct LirValue *rhs = lir_emit_iconst(ctx, lir_type_lane(lhs->type), imm);
    return lir_emit_ushr(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_sshr_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    struct LirValue *rhs = lir_emit_iconst(ctx, lir_type_lane(lhs->type), imm);
    return lir_emit_sshr(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_fcmp_ord_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpf imm)
{
    struct LirValue *rhs = lir_emit_fconst(ctx, lhs->type, imm);
    return lir_emit_fcmp_ord(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_fcmp_uno_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpf imm)
{
    struct LirValue *rhs = lir_emit_fconst(ctx, lhs->type, imm);
    return lir_emit_fcmp_uno(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_fcmp_eq_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpf imm)
{
    struct LirValue *rhs = lir_emit_fconst(ctx, lhs->type, imm);
    return lir_emit_fcmp_eq(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_fcmp_ne_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpf imm)
{
    struct LirValue *rhs = lir_emit_fconst(ctx, lhs->type, imm);
    return lir_emit_fcmp_ne(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_fcmp_one_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpf imm)
{
    struct LirValue *rhs = lir_emit_fconst(ctx, lhs->type, imm);
    return lir_emit_fcmp_one(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_fcmp_ueq_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpf imm)
{
    struct LirValue *rhs = lir_emit_fconst(ctx, lhs->type, imm);
    return lir_emit_fcmp_ueq(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_fcmp_lt_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpf imm)
{
    struct LirValue *rhs = lir_emit_fconst(ctx, lhs->type, imm);
    return lir_emit_fcmp_lt(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_fcmp_le_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpf imm)
{
    struct LirValue *rhs = lir_emit_fconst(ctx, lhs->type, imm);
    return lir_emit_fcmp_le(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_fcmp_gt_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpf imm)
{
    struct LirValue *rhs = lir_emit_fconst(ctx, lhs->type, imm);
    return lir_emit_fcmp_gt(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_fcmp_ge_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpf imm)
{
    struct LirValue *rhs = lir_emit_fconst(ctx, lhs->type, imm);
    return lir_emit_fcmp_ge(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_fcmp_ult_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpf imm)
{
    struct LirValue *rhs = lir_emit_fconst(ctx, lhs->type, imm);
    return lir_emit_fcmp_ult(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_fcmp_ule_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpf imm)
{
    struct LirValue *rhs = lir_emit_fconst(ctx, lhs->type, imm);
    return lir_emit_fcmp_ule(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_fcmp_ugt_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpf imm)
{
    struct LirValue *rhs = lir_emit_fconst(ctx, lhs->type, imm);
    return lir_emit_fcmp_ugt(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_fcmp_uge_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpf imm)
{
    struct LirValue *rhs = lir_emit_fconst(ctx, lhs->type, imm);
    return lir_emit_fcmp_uge(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_fadd_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpf imm)
{
    struct LirValue *rhs = lir_emit_fconst(ctx, lhs->type, imm);
    return lir_emit_fadd(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_fsub_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpf imm)
{
    struct LirValue *rhs = lir_emit_fconst(ctx, lhs->type, imm);
    return lir_emit_fsub(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_fmul_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpf imm)
{
    struct LirValue *rhs = lir_emit_fconst(ctx, lhs->type, imm);
    return lir_emit_fmul(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_fdiv_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpf imm)
{
    struct LirValue *rhs = lir_emit_fconst(ctx, lhs->type, imm);
    return lir_emit_fdiv(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_fcopysign_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpf imm)
{
    struct LirValue *rhs = lir_emit_fconst(ctx, lhs->type, imm);
    return lir_emit_fcopysign(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_fmin_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpf imm)
{
    struct LirValue *rhs = lir_emit_fconst(ctx, lhs->type, imm);
    return lir_emit_fmin(ctx, lhs, rhs);
}

static inline struct LirValue *lir_emit_fmax_imm(struct LirBuilder *ctx, struct LirValue *lhs, struct mpf imm)
{
    struct LirValue *rhs = lir_emit_fconst(ctx, lhs->type, imm);
    return lir_emit_fmax(ctx, lhs, rhs);
}

#endif
