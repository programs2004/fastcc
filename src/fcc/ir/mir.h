#ifndef MIR_H
#define MIR_H

#include "list.h"
#include "mpi.h"

struct MirModule {
    struct arena arena;
    struct target *target;
    struct list_head globals;
    struct list_head functions;
};

void mir_module_init(struct MirModule *ctx, struct target *target);

void mir_module_dispose(struct MirModule *ctx);

struct MirType {
    enum MirTypeKind {
        IR_TYPE_I1,
        IR_TYPE_I8,
        IR_TYPE_I16,
        IR_TYPE_I32,
        IR_TYPE_I64,
        IR_TYPE_I128,
        IR_TYPE_F32,
        IR_TYPE_F64,
        IR_TYPE_F80,
        IR_TYPE_F128,
        IR_TYPE_PTR,
        IR_TYPE_ARRAY,
        IR_TYPE_STRUCT,
        IR_TYPE_VECTOR,
    } kind;
};

struct MirType *mir_type_i1(void);

struct MirType *mir_type_i8(void);

struct MirType *mir_type_i16(void);

struct MirType *mir_type_i32(void);

struct MirType *mir_type_i64(void);

struct MirType *mir_type_i128(void);

struct MirType *mir_type_f32(void);

struct MirType *mir_type_f64(void);

struct MirType *mir_type_f80(void);

struct MirType *mir_type_f128(void);

struct MirType *mir_type_ptr(void);

size_t mir_type_sizeof(struct MirType *type);

size_t mir_type_alignof(struct MirType *type);

struct MirArrayType {
    union {
        struct MirType;
        struct MirType type;
    };

    size_t num_elems;
    struct MirType *elem;
};

struct MirArrayType *mir_type_array(struct MirModule *ctx, struct MirType *elem, size_t num_elems);

struct MirStructType {
    union {
        struct MirType;
        struct MirType type;
    };

    size_t num_fields;
    struct MirType *fields[];
};

struct MirStructType *mir_type_struct(struct MirModule *ctx, struct MirType *fields[], size_t num_fields);

struct MirVectorType {
    union {
        struct MirType;
        struct MirType type;
    };

    size_t num_elems;
    struct MirType *elem;
};

struct MirVectorType *mir_type_vector(struct MirModule *ctx, struct MirType *elem, size_t num_elems);

enum MirExtendKind {
    IR_EXT_NONE,
    IR_EXT_SIGN,
    IR_EXT_ZERO,
};

enum MirParamKind {
    IR_PARAM_NONE,
    IR_PARAM_SRET,
    IR_PARAM_BYVAL,
};

struct MirSignature {
    bool variadic;
    size_t num_params;
    struct list_head params;
    struct MirType *return_ty;
    enum MirExtendKind return_ext;
};

struct MirSignature *mir_signature_new(struct MirModule *ctx, bool variadic);

struct MirSignatureParam {
    bool variadic;
    struct MirType *type;
    enum MirParamKind param;
    enum MirExtendKind extend;
    struct list_head node;
};

void mir_signature_set_return(struct MirSignature *signature, struct MirType *type, enum MirExtendKind extend);

void mir_signature_add_param(struct MirModule *ctx, struct MirSignature *signature, struct MirType *type,
                             enum MirParamKind param, enum MirExtendKind extend, bool variadic);

enum MirLinkageKind {
    IR_LINKAGE_LOCAL,
    IR_LINKAGE_EXPORT,
    IR_LINKAGE_IMPORT,
};

struct MirGlobal {
    bool constant;
    bool mangling;
    const char *name;
    struct MirType *type;
    struct MirValue *init;
    enum MirLinkageKind linkage;
    struct list_head node;
};

struct MirGlobal *mir_module_global(struct MirModule *ctx, const char *name, struct MirType *type,
                                    struct MirValue *init, enum MirLinkageKind linkage, bool constant, bool mangling);

struct MirFunction {
    bool mangling;
    const char *name;
    enum MirLinkageKind linkage;
    struct MirSignature *signature;
    struct list_head blocks;
    struct list_head params;
    struct list_head node;
};

struct MirFunction *mir_module_function(struct MirModule *ctx, struct MirSignature *type, const char *name,
                                        enum MirLinkageKind linkage, bool mangling);

struct MirValue {
    enum MirValueKind {
        IR_VALUE_ZERO,
        IR_VALUE_FCONST,
        IR_VALUE_ICONST,
        IR_VALUE_STRING,
        IR_VALUE_ARRAY,
        IR_VALUE_STRUCT,
        IR_VALUE_GLOBAL,
        IR_VALUE_FUNCTION,
        IR_VALUE_INST,
        IR_VALUE_PARAM,
    } kind;

    size_t num_uses;
    struct MirType *type;
};

struct MirValue *mir_emit_zero(struct MirModule *ctx, struct MirType *type);

struct MirFloatValue {
    union {
        struct MirValue;
        struct MirValue value;
    };

    f64 number;
};

struct MirValue *mir_emit_fconst(struct MirModule *ctx, struct MirType *type, f64 value);

struct MirIntegerValue {
    union {
        struct MirValue;
        struct MirValue value;
    };

    struct mpi number;
};

struct MirValue *mir_emit_iconst(struct MirModule *ctx, struct MirType *type, struct mpi value);

struct MirStringValue {
    union {
        struct MirValue;
        struct MirValue value;
    };

    struct sv string;
};

struct MirValue *mir_emit_string(struct MirModule *ctx, struct sv value);

struct MirArrayValue {
    union {
        struct MirValue;
        struct MirValue value;
    };

    struct MirValue *elems[];
};

struct MirValue *mir_emit_array(struct MirModule *ctx, struct MirArrayType *type, struct MirValue *elems[]);

struct MirStructValue {
    union {
        struct MirValue;
        struct MirValue value;
    };

    struct MirValue *fields[];
};

struct MirValue *mir_emit_struct(struct MirModule *ctx, struct MirStructType *type, struct MirValue *fields[]);

struct MirGlobalValue {
    union {
        struct MirValue;
        struct MirValue value;
    };

    size_t offset;
    struct MirGlobal *global;
};

struct MirValue *mir_emit_global(struct MirModule *ctx, struct MirGlobal *global, size_t offset);

struct MirFunctionValue {
    union {
        struct MirValue;
        struct MirValue value;
    };

    struct MirFunction *function;
};

struct MirValue *mir_emit_function(struct MirModule *ctx, struct MirFunction *function);

struct MirInstValue {
    union {
        struct MirValue;
        struct MirValue value;
    };

    struct MirInst *inst;
};

struct MirInst *mir_emit_inst(struct MirValue *value);

struct MirParamValue {
    union {
        struct MirValue;
        struct MirValue value;
    };

    struct list_head node;
};

struct MirBuilder {
    struct MirModule *module;
    struct list_head *insert;
    struct MirBlock *current;
    struct MirFunction *function;
};

void mir_builder_init(struct MirBuilder *ctx, struct MirModule *module, struct MirFunction *function);

void mir_builder_move(struct MirBuilder *ctx, struct list_head *insert);

void mir_builder_dispose(struct MirBuilder *ctx);

struct MirBlock {
    struct list_head insts;
    struct list_head preds;
    struct list_head node;
};

struct MirBlockPred {
    struct MirBlock *block;
    struct list_head node;
};

struct MirBlock *mir_block_new(struct MirBuilder *ctx);

void mir_block_unlink(struct MirBlock *block, struct MirInst *inst);

void mir_block_replace(struct MirBlock *from, struct MirBlock *to);

void mir_builder_append(struct MirBuilder *ctx, struct MirBlock *block);

void mir_builder_switch(struct MirBuilder *ctx, struct MirBlock *block);

struct MirInst {
    enum MirInstKind {
        IR_INST_FENCE,
        IR_INST_UNREACHABLE,
        IR_INST_ASSUME,
        IR_INST_BR,
        IR_INST_BRIF,
        IR_INST_SWITCH,
        IR_INST_PHI,
        IR_INST_STORE,
        IR_INST_MEMCPY,
        IR_INST_MEMMOVE,
        IR_INST_MEMSET,
        IR_INST_RET,
        IR_INST_VA_START,
        IR_INST_VA_END,
        IR_INST_VA_COPY,
        IR_INST_VA_ARG,
        IR_INST_ALLOCA,
        IR_INST_LOAD,
        IR_INST_GETELEMENTPTR,
        IR_INST_GETELEMENTPTR_NUW,
        IR_INST_EXTRACTVALUE,
        IR_INST_INSERTVALUE,
        IR_INST_BNOT,
        IR_INST_FABS,
        IR_INST_CEIL,
        IR_INST_FLOOR,
        IR_INST_FNEG,
        IR_INST_INEG,
        IR_INST_INEG_NSW,
        IR_INST_CTLZ,
        IR_INST_CTTZ,
        IR_INST_BSWAP,
        IR_INST_FADD,
        IR_INST_FSUB,
        IR_INST_FMUL,
        IR_INST_FDIV,
        IR_INST_ADD,
        IR_INST_ADD_NSW,
        IR_INST_SUB,
        IR_INST_SUB_NSW,
        IR_INST_MUL,
        IR_INST_MUL_NSW,
        IR_INST_SDIV,
        IR_INST_SDIV_EXACT,
        IR_INST_UDIV,
        IR_INST_SREM,
        IR_INST_UREM,
        IR_INST_AND,
        IR_INST_OR,
        IR_INST_XOR,
        IR_INST_SHL,
        IR_INST_LSHR,
        IR_INST_ASHR,
        IR_INST_FCMP_OEQ,
        IR_INST_FCMP_ONE,
        IR_INST_FCMP_OGT,
        IR_INST_FCMP_OGE,
        IR_INST_FCMP_OLT,
        IR_INST_FCMP_OLE,
        IR_INST_FCMP_UEQ,
        IR_INST_FCMP_UNE,
        IR_INST_FCMP_UGT,
        IR_INST_FCMP_UGE,
        IR_INST_FCMP_ULT,
        IR_INST_FCMP_ULE,
        IR_INST_ICMP_EQ,
        IR_INST_ICMP_NE,
        IR_INST_ICMP_SGT,
        IR_INST_ICMP_SGE,
        IR_INST_ICMP_SLT,
        IR_INST_ICMP_SLE,
        IR_INST_ICMP_UGT,
        IR_INST_ICMP_UGE,
        IR_INST_ICMP_ULT,
        IR_INST_ICMP_ULE,
        IR_INST_TRUNC,
        IR_INST_SEXT,
        IR_INST_ZEXT,
        IR_INST_SITOFP,
        IR_INST_UITOFP,
        IR_INST_FPTOSI,
        IR_INST_FPTOUI,
        IR_INST_FPEXT,
        IR_INST_FPTRUNC,
        IR_INST_BITCAST,
        IR_INST_PTRTOINT,
        IR_INST_INTTOPTR,
        IR_INST_CALL,
        IR_INST_OBJECT_SIZE,
        IR_INST_SELECT,
        IR_INST_PTRMASK,
        IR_INST_FMULADD,
    } kind;
    struct list_head node;
};

struct MirInst *mir_emit_fence(struct MirBuilder *ctx);

struct MirInst *mir_emit_unreachable(struct MirBuilder *ctx);

struct AssumeInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *cond;
};

struct MirInst *mir_emit_assume(struct MirBuilder *ctx, struct MirValue *cond);

struct BrInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirBlock *block;
};

struct MirInst *mir_emit_br(struct MirBuilder *ctx, struct MirBlock *block);

struct BrIfInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *cond;
    struct MirBlock *true_block;
    struct MirBlock *false_block;
};

struct MirInst *mir_emit_brif(struct MirBuilder *ctx, struct MirValue *cond, struct MirBlock *true_block,
                              struct MirBlock *false_block);

struct SwitchInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *cond;
    struct MirBlock *current;
    struct MirBlock *default_block;
    struct list_head cases;
};

struct MirInst *mir_emit_switch(struct MirBuilder *ctx, struct MirValue *cond, struct MirBlock *default_block);

struct SwitchCase {
    struct mpi value;
    struct MirBlock *block;
    struct list_head node;
};

void mir_switch_add_case(struct MirBuilder *ctx, struct SwitchInst *inst, struct mpi value, struct MirBlock *block);

struct PhiInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirType *type;
    struct list_head incomings;
};

struct MirValue *mir_emit_phi(struct MirBuilder *ctx, struct MirType *type);

struct MirPhiIncoming {
    struct MirBlock *block;
    struct MirValue *value;
    struct list_head node;
};

void mir_phi_add_incoming(struct MirBuilder *ctx, struct MirValue *phi, struct MirBlock *block, struct MirValue *value);

struct StoreInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    u64 align;
    struct MirValue *ptr;
    struct MirValue *src;
};

struct MirInst *mir_emit_store(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value, u64 align);

struct MemCpyInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    u64 src_align;
    u64 dest_align;
    struct MirValue *src;
    struct MirValue *dest;
    struct MirValue *len;
};

struct MirInst *mir_emit_memcpy(struct MirBuilder *ctx, struct MirValue *dst, u64 dst_align, struct MirValue *src,
                                u64 src_align, struct MirValue *len);

struct MirInst *mir_emit_memmove(struct MirBuilder *ctx, struct MirValue *dst, u64 dst_align, struct MirValue *src,
                                 u64 src_align, struct MirValue *len);

struct MemSetInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    u64 align;
    struct MirValue *dest;
    struct MirValue *value;
    struct MirValue *len;
};

struct MirInst *mir_emit_memset(struct MirBuilder *ctx, struct MirValue *dst, struct MirValue *value,
                                struct MirValue *len, u64 align);

struct RetInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *result;
};

struct MirInst *mir_emit_ret(struct MirBuilder *ctx, struct MirValue *value);

struct VAInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *ptr;
};

struct MirInst *mir_emit_va_start(struct MirBuilder *ctx, struct MirValue *addr);

struct MirInst *mir_emit_va_end(struct MirBuilder *ctx, struct MirValue *addr);

struct VACopyInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *dest;
    struct MirValue *src;
};

struct MirInst *mir_emit_va_copy(struct MirBuilder *ctx, struct MirValue *dst, struct MirValue *src);

struct MirInst *mir_transform_va_copy(struct MirBuilder *ctx, struct VACopyInst *inst);

struct VAArgInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    u64 align;
    struct MirType *type;
    struct MirValue *ptr;
};

struct MirValue *mir_emit_va_arg(struct MirBuilder *ctx, struct MirValue *addr, struct MirType *type, u64 align);

struct MirInst *mir_transform_va_arg(struct MirBuilder *ctx, struct VAArgInst *inst);

struct AllocaInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    u64 align;
    struct MirType *mem_type;
};

struct MirValue *mir_emit_alloca(struct MirBuilder *ctx, struct MirType *type, u64 align);

struct LoadInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    u64 align;
    struct MirValue *ptr;
    struct MirType *type;
};

struct MirValue *mir_emit_load(struct MirBuilder *ctx, struct MirType *type, struct MirValue *addr, u64 align);

struct GetElementPtrInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirType *type;
    struct MirValue *ptr;
    size_t num_indices;
    struct MirValue *indices[];
};

struct MirValue *mir_emit_getelementptr(struct MirBuilder *ctx, struct MirType *type, struct MirValue *addr,
                                        struct MirValue *indices[], size_t num_indices);

struct MirValue *mir_emit_getelementptr_nuw(struct MirBuilder *ctx, struct MirType *type, struct MirValue *addr,
                                            struct MirValue *indices[], size_t num_indices);

struct ExtractValueInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    u64 index;
    struct MirValue *src;
};

struct MirValue *mir_emit_extractvalue(struct MirBuilder *ctx, struct MirValue *src, u64 index);

struct InsertValueInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    u64 index;
    struct MirValue *dst;
    struct MirValue *src;
};

struct MirValue *mir_emit_insertvalue(struct MirBuilder *ctx, struct MirValue *dst, struct MirValue *src, u64 index);

struct UnaryInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *value;
};

struct MirValue *mir_emit_bnot(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_fabs(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_ceil(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_floor(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_fneg(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_ineg(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_ineg_nsw(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_bswap(struct MirBuilder *ctx, struct MirValue *value);

struct CountZeroInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    bool zero_undef;
    struct MirValue *value;
};

struct MirValue *mir_emit_ctlz(struct MirBuilder *ctx, struct MirValue *value, bool zero_undef);

struct MirValue *mir_emit_cttz(struct MirBuilder *ctx, struct MirValue *value, bool zero_undef);

struct BinaryInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *lhs;
    struct MirValue *rhs;
};

struct MirValue *mir_emit_fadd(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_fsub(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_fmul(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_fdiv(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_add(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_add_nsw(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_sub(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_sub_nsw(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_mul(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_mul_nsw(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_sdiv(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_sdiv_exact(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_udiv(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_srem(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_urem(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_and(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_or(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_xor(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_shl(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_lshr(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_ashr(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_fcmp_eq(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_fcmp_ne(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_fcmp_gt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_fcmp_ge(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_fcmp_lt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_fcmp_le(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_fcmp_ueq(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_fcmp_une(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_fcmp_ugt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_fcmp_uge(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_fcmp_ult(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_fcmp_ule(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_icmp_eq(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_icmp_ne(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_icmp_sgt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_icmp_sge(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_icmp_slt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_icmp_sle(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_icmp_ugt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_icmp_uge(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_icmp_ult(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_icmp_ule(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct CastInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirType *type;
    struct MirValue *value;
};

struct MirValue *mir_emit_trunc(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_sext(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_zext(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_sitofp(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_uitofp(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_fptosi(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_fptoui(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_fpext(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_fptrunc(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_bitcast(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_ptrtoint(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_inttoptr(struct MirBuilder *ctx, struct MirValue *value);

struct CallInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirSignature *signature;
    struct MirValue *callee;
    struct MirValue *args[];
};

struct MirValue *mir_emit_call(struct MirBuilder *ctx, struct MirSignature *signature, struct MirValue *callee,
                               struct MirValue *args[]);

struct ObjectSizeInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    bool min;
    bool null_unknown;
    bool dynamic;
    struct MirValue *ptr;
};

struct MirValue *mir_emit_object_size(struct MirBuilder *ctx, struct MirValue *addr, bool min, bool null_unknown,
                                      bool dynamic);

struct SelectInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *cond;
    struct MirValue *true_value;
    struct MirValue *false_value;
};

struct MirValue *mir_emit_select(struct MirBuilder *ctx, struct MirValue *cond, struct MirValue *lhs,
                                 struct MirValue *rhs);

struct PtrMaskInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *ptr;
    struct MirValue *mask;
};

struct MirValue *mir_emit_ptrmask(struct MirBuilder *ctx, struct MirValue *ptr, struct MirValue *value);

struct FMulAddInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *lhs;
    struct MirValue *mul;
    struct MirValue *add;
};

struct MirValue *mir_emit_fmuladd(struct MirBuilder *ctx, struct MirValue *value, struct MirValue *mul,
                                  struct MirValue *add);

#endif
