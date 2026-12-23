#ifndef MIR_H
#define MIR_H

#include "mpf.h"
#include "mpi.h"

#include "linux/list.h"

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
        MIR_TYPE_PTR,
        MIR_TYPE_F16,
        MIR_TYPE_F32,
        MIR_TYPE_F64,
        MIR_TYPE_F80,
        MIR_TYPE_F128,
        MIR_TYPE_INTEGER,
        MIR_TYPE_FUNCTION,
        MIR_TYPE_ARRAY,
        MIR_TYPE_STRUCT,
        MIR_TYPE_VECTOR,
    } kind;
};

struct MirType *mir_type_ptr(void);

static inline bool mir_type_is_pointer(struct MirType *type)
{
    return type->kind == MIR_TYPE_PTR || type->kind == MIR_TYPE_FUNCTION;
}

struct MirType *mir_type_f16(void);

struct MirType *mir_type_f32(void);

struct MirType *mir_type_f64(void);

struct MirType *mir_type_f80(void);

struct MirType *mir_type_f128(void);

static inline bool mir_type_is_floating(struct MirType *type)
{
    return type->kind == MIR_TYPE_F16 || type->kind == MIR_TYPE_F32 || type->kind == MIR_TYPE_F64 ||
           type->kind == MIR_TYPE_F80 || type->kind == MIR_TYPE_F128;
}

u64 mir_type_bitsof(struct MirType *type);

u64 mir_type_sizeof(struct MirType *type);

u64 mir_type_alignof(struct MirType *type);

bool mir_type_equal(struct MirType *a, struct MirType *b);

struct MirIntegerType {
    union {
        struct MirType;
        struct MirType type;
    };

    u32 size;
};

struct MirType *mir_type_i1(void);

struct MirType *mir_type_i8(void);

struct MirType *mir_type_i16(void);

struct MirType *mir_type_i32(void);

struct MirType *mir_type_i64(void);

struct MirType *mir_type_i128(void);

struct MirIntegerType *mir_type_integer(struct MirModule *ctx, u32 size);

static inline bool mir_type_is_integer(struct MirType *type)
{
    return type->kind == MIR_TYPE_INTEGER;
}

struct MirArrayType {
    union {
        struct MirType;
        struct MirType type;
    };

    u64 count;
    struct MirType *elem;
};

struct MirArrayType *mir_type_array(struct MirModule *ctx, struct MirType *elem, u64 count);

static inline bool mir_type_is_array(struct MirType *type)
{
    return type->kind == MIR_TYPE_ARRAY;
}

struct MirStructType {
    union {
        struct MirType;
        struct MirType type;
    };

    bool packed;
    size_t count;
    struct MirType *fields[];
};

struct MirStructType *mir_type_struct(struct MirModule *ctx, struct MirType *fields[], size_t count, bool packed);

static inline bool mir_type_is_struct(struct MirType *type)
{
    return type->kind == MIR_TYPE_STRUCT;
}

struct MirVectorType {
    union {
        struct MirType;
        struct MirType type;
    };

    u32 count;
    struct MirType *elem;
};

struct MirType *mir_type_lane(struct MirType *type);

struct MirVectorType *mir_type_vector(struct MirModule *ctx, struct MirType *elem, u32 count);

static inline bool mir_type_is_vector(struct MirType *type)
{
    return type->kind == MIR_TYPE_VECTOR;
}

static inline bool mir_type_is_aggregate(struct MirType *type)
{
    return mir_type_is_array(type) || mir_type_is_struct(type);
}

static inline bool mir_type_is_scalar(struct MirType *type)
{
    return !mir_type_is_aggregate(type);
}

enum MirAbiKind {
    MIR_ABI_NONE,
    MIR_ABI_SEXT,
    MIR_ABI_UEXT,
    MIR_ABI_SRET,
    MIR_ABI_BYVAL,
};

struct MirAbiType {
    struct MirType *type;
    enum MirAbiKind kind;
};

struct MirAbiType mir_abi_type(struct MirType *type);

struct MirAbiType mir_abi_type_sext(struct MirType *type);

struct MirAbiType mir_abi_type_uext(struct MirType *type);

struct MirAbiType mir_abi_type_sret(struct MirType *type);

struct MirAbiType mir_abi_type_byval(struct MirType *type);

struct MirFunctionType {
    union {
        struct MirType;
        struct MirType type;
    };

    bool variadic;
    struct MirAbiType result;
    size_t count;
    struct MirAbiType params[];
};

static inline bool mir_type_is_function(struct MirType *type)
{
    return type->kind == MIR_TYPE_FUNCTION;
}

struct MirFunctionType *mir_type_function(struct MirModule *ctx, struct MirAbiType result, struct MirAbiType params[],
                                          size_t count, bool variadic);

enum MirLinkageKind {
    MIR_LINKAGE_LOCAL,
    MIR_LINKAGE_EXPORT,
    MIR_LINKAGE_IMPORT,
};

struct MirSymbol {
    bool mangling;
    enum MirLinkageKind linkage;
    const char *name;
    struct MirType *type;
};

struct MirSymbol *mir_symbol_new(struct MirModule *ctx, struct MirType *type, enum MirLinkageKind linkage,
                                 const char *name, bool mangling);

struct MirGlobal {
    bool constant;
    bool unnamed_addr;
    u64 alignment;
    struct MirValue *value;
    struct MirSymbol *symbol;
    struct list_head node;
};

struct MirGlobal *mir_module_global(struct MirModule *ctx, struct MirSymbol *symbol, struct MirValue *value,
                                    u64 alignment, bool constant, bool unnamed_addr);

struct MirFunction {
    bool always_inline;
    struct MirSymbol *symbol;
    struct list_head blocks;
    struct list_head params;
    struct list_head node;
};

struct MirFunction *mir_module_function(struct MirModule *ctx, struct MirSymbol *symbol, bool always_inline);

struct MirValue {
    enum MirValueKind {
        MIR_VALUE_POISON,
        MIR_VALUE_UNDEF,
        MIR_VALUE_FLOAT,
        MIR_VALUE_INTEGER,
        MIR_VALUE_ARRAY,
        MIR_VALUE_STRUCT,
        MIR_VALUE_VECTOR,
        MIR_VALUE_GLOBAL,
        MIR_VALUE_FUNCTION,
        MIR_VALUE_INST,
        MIR_VALUE_PARAM,
    } kind;

    size_t num_uses;
    struct MirType *type;
};

bool mir_value_is_zero(struct MirValue *value);

struct MirValue *mir_emit_undef(struct MirModule *ctx, struct MirType *type);

struct MirValue *mir_emit_poison(struct MirModule *ctx, struct MirType *type);

struct MirIntegerValue {
    union {
        struct MirValue;
        struct MirValue value;
    };

    struct mpi number;
};

struct MirValue *mir_emit_integer(struct MirModule *ctx, struct MirType *type, struct mpi value);

struct MirFloatValue {
    union {
        struct MirValue;
        struct MirValue value;
    };

    struct mpf number;
};

struct MirValue *mir_emit_float(struct MirModule *ctx, struct MirType *type, struct mpf value);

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

struct MirVectorValue {
    union {
        struct MirValue;
        struct MirValue value;
    };

    struct MirValue *elems[];
};

struct MirValue *mir_emit_vector(struct MirModule *ctx, struct MirVectorType *type, struct MirValue *elems[]);

struct MirGlobalValue {
    union {
        struct MirValue;
        struct MirValue value;
    };

    s64 offset;
    struct MirGlobal *global;
};

struct MirValue *mir_emit_global(struct MirModule *ctx, struct MirGlobal *global, s64 offset);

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
    struct MirBlock *current;
    struct MirModule *module;
    struct list_head *alloca;
    struct MirFunction *function;
};

void mir_builder_init(struct MirBuilder *ctx, struct MirModule *module, struct MirFunction *function);

void mir_builder_dispose(struct MirBuilder *ctx);

void mir_builder_unlink(struct MirBuilder *ctx, struct MirBlock *block, struct MirInst *inst);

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

void mir_block_replace(struct MirBlock *old, struct MirBlock *new);

void mir_builder_append(struct MirBuilder *ctx, struct MirBlock *block);

void mir_builder_switch(struct MirBuilder *ctx, struct MirBlock *block);

struct MirInst {
    enum MirInstKind {
        MIR_INST_ACOS,
        MIR_INST_ALLOCA_DYNAMIC,
        MIR_INST_ALLOCA,
        MIR_INST_ASIN,
        MIR_INST_ASSUME_ALIGNED,
        MIR_INST_ASSUME_SEPARATE_STORAGE,
        MIR_INST_ASSUME,
        MIR_INST_ATAN,
        MIR_INST_ATAN2,
        MIR_INST_ATOMIC_ADD,
        MIR_INST_ATOMIC_AND,
        MIR_INST_ATOMIC_FADD,
        MIR_INST_ATOMIC_FMAX,
        MIR_INST_ATOMIC_FMAXIMUM,
        MIR_INST_ATOMIC_FMAXIMUMNUM,
        MIR_INST_ATOMIC_FMIN,
        MIR_INST_ATOMIC_FMINIMUM,
        MIR_INST_ATOMIC_FMINIMUMNUM,
        MIR_INST_ATOMIC_FSUB,
        MIR_INST_ATOMIC_NAND,
        MIR_INST_ATOMIC_OR,
        MIR_INST_ATOMIC_SMAX,
        MIR_INST_ATOMIC_SMIN,
        MIR_INST_ATOMIC_SUB,
        MIR_INST_ATOMIC_UDEC_WRAP,
        MIR_INST_ATOMIC_UINC_WRAP,
        MIR_INST_ATOMIC_UMAX,
        MIR_INST_ATOMIC_UMIN,
        MIR_INST_ATOMIC_XCHG,
        MIR_INST_ATOMIC_XOR,
        MIR_INST_BAND,
        MIR_INST_BITCAST,
        MIR_INST_BITREV,
        MIR_INST_BNOT,
        MIR_INST_BOR,
        MIR_INST_BR,
        MIR_INST_BRIF,
        MIR_INST_BSWAP,
        MIR_INST_BXOR,
        MIR_INST_CALL,
        MIR_INST_CANONICALIZE,
        MIR_INST_CEIL,
        MIR_INST_CLMUL,
        MIR_INST_CLZ,
        MIR_INST_CMPXCHG_WEAK,
        MIR_INST_CMPXCHG,
        MIR_INST_COS,
        MIR_INST_COSH,
        MIR_INST_CTZ,
        MIR_INST_EXP,
        MIR_INST_EXP10,
        MIR_INST_EXP2,
        MIR_INST_EXTRACT_ELEMENT,
        MIR_INST_EXTRACT_MEMBER,
        MIR_INST_FABS,
        MIR_INST_FADD,
        MIR_INST_FCMP_OEQ,
        MIR_INST_FCMP_OGE,
        MIR_INST_FCMP_OGT,
        MIR_INST_FCMP_OLE,
        MIR_INST_FCMP_OLT,
        MIR_INST_FCMP_ONE,
        MIR_INST_FCMP_ORD,
        MIR_INST_FCMP_UEQ,
        MIR_INST_FCMP_UGE,
        MIR_INST_FCMP_UGT,
        MIR_INST_FCMP_ULE,
        MIR_INST_FCMP_ULT,
        MIR_INST_FCMP_UNE,
        MIR_INST_FCMP_UNO,
        MIR_INST_FCOPYSIGN,
        MIR_INST_FCVT_FROM_SINT,
        MIR_INST_FCVT_FROM_UINT,
        MIR_INST_FCVT_TO_SINT,
        MIR_INST_FCVT_TO_UINT,
        MIR_INST_FDEMOTE,
        MIR_INST_FDIV,
        MIR_INST_FENCE_SINGLETHREAD,
        MIR_INST_FENCE,
        MIR_INST_FLOOR,
        MIR_INST_FMA,
        MIR_INST_FMAXIMUM,
        MIR_INST_FMAXIMUMNUM,
        MIR_INST_FMAXNUM,
        MIR_INST_FMINIMUM,
        MIR_INST_FMINIMUMNUM,
        MIR_INST_FMINNUM,
        MIR_INST_FMUL,
        MIR_INST_FMULADD,
        MIR_INST_FNEG,
        MIR_INST_FPROMOTE,
        MIR_INST_FREM,
        MIR_INST_FREXP,
        MIR_INST_FSHL,
        MIR_INST_FSHR,
        MIR_INST_FSUB,
        MIR_INST_GETELEMENTPTR_NUW,
        MIR_INST_GETELEMENTPTR,
        MIR_INST_IABS,
        MIR_INST_IADD_NSW,
        MIR_INST_IADD,
        MIR_INST_ICMP_EQ,
        MIR_INST_ICMP_NE,
        MIR_INST_ICMP_SGE,
        MIR_INST_ICMP_SGT,
        MIR_INST_ICMP_SLE,
        MIR_INST_ICMP_SLT,
        MIR_INST_ICMP_UGE,
        MIR_INST_ICMP_UGT,
        MIR_INST_ICMP_ULE,
        MIR_INST_ICMP_ULT,
        MIR_INST_IMUL_NSW,
        MIR_INST_IMUL,
        MIR_INST_INEG_NSW,
        MIR_INST_INEG,
        MIR_INST_INSERT_ELEMENT,
        MIR_INST_INSERT_MEMBER,
        MIR_INST_INTTOPTR,
        MIR_INST_IREDUCE,
        MIR_INST_IS_CONSTANT,
        MIR_INST_IS_FP_CLASS,
        MIR_INST_ISHL,
        MIR_INST_ISUB_NSW,
        MIR_INST_ISUB_NUW,
        MIR_INST_ISUB,
        MIR_INST_LDEXP,
        MIR_INST_LLRINT,
        MIR_INST_LLROUND,
        MIR_INST_LOAD,
        MIR_INST_LOG,
        MIR_INST_LOG10,
        MIR_INST_LOG2,
        MIR_INST_LRINT,
        MIR_INST_LROUND,
        MIR_INST_MEMCPY_INLINE,
        MIR_INST_MEMCPY,
        MIR_INST_MEMMOVE,
        MIR_INST_MEMSET_INLINE,
        MIR_INST_MEMSET,
        MIR_INST_MODF,
        MIR_INST_NEARBYINT,
        MIR_INST_OBJECT_SIZE,
        MIR_INST_PDEP,
        MIR_INST_PEXT,
        MIR_INST_PHI,
        MIR_INST_POPCNT,
        MIR_INST_POW,
        MIR_INST_POWI,
        MIR_INST_PTRMASK,
        MIR_INST_PTRTOINT,
        MIR_INST_REDUCE_ADD,
        MIR_INST_REDUCE_AND,
        MIR_INST_REDUCE_FADD_REASSOC,
        MIR_INST_REDUCE_FADD,
        MIR_INST_REDUCE_FMAX,
        MIR_INST_REDUCE_FMAXIMUM,
        MIR_INST_REDUCE_FMIN,
        MIR_INST_REDUCE_FMINIMUM,
        MIR_INST_REDUCE_MUL,
        MIR_INST_REDUCE_OR,
        MIR_INST_REDUCE_SMAX,
        MIR_INST_REDUCE_SMIN,
        MIR_INST_REDUCE_UMAX,
        MIR_INST_REDUCE_UMIN,
        MIR_INST_REDUCE_XOR,
        MIR_INST_RETURN,
        MIR_INST_RINT,
        MIR_INST_ROTL,
        MIR_INST_ROTR,
        MIR_INST_ROUND,
        MIR_INST_ROUNDEVEN,
        MIR_INST_SADD_OVERFLOW,
        MIR_INST_SADD_SAT,
        MIR_INST_SDIV_EXACT,
        MIR_INST_SDIV,
        MIR_INST_SELECT,
        MIR_INST_SEXTEND,
        MIR_INST_SHUFFLE_VECTOR,
        MIR_INST_SIN,
        MIR_INST_SINCOS,
        MIR_INST_SINCOSPI,
        MIR_INST_SINH,
        MIR_INST_SMAX,
        MIR_INST_SMIN,
        MIR_INST_SMUL_OVERFLOW,
        MIR_INST_SQRT,
        MIR_INST_SREM,
        MIR_INST_SSHR,
        MIR_INST_SSUB_OVERFLOW,
        MIR_INST_SSUB_SAT,
        MIR_INST_STORE,
        MIR_INST_SWITCH,
        MIR_INST_TAN,
        MIR_INST_TANH,
        MIR_INST_TRUNC,
        MIR_INST_UADD_OVERFLOW,
        MIR_INST_UADD_SAT,
        MIR_INST_UDIV,
        MIR_INST_UEXTEND,
        MIR_INST_UMAX,
        MIR_INST_UMIN,
        MIR_INST_UMUL_OVERFLOW,
        MIR_INST_UNREACHABLE,
        MIR_INST_UREM,
        MIR_INST_USHR,
        MIR_INST_USUB_OVERFLOW,
        MIR_INST_USUB_SAT,
        MIR_INST_VA_ARG,
        MIR_INST_VA_COPY,
        MIR_INST_VA_END,
        MIR_INST_VA_START,
    } kind : 8;

    enum MirAtomicOrdering {
        MIR_ATOMIC_NONE,
        MIR_ATOMIC_RELAXED,
        MIR_ATOMIC_ACQUIRE,
        MIR_ATOMIC_RELEASE,
        MIR_ATOMIC_ACQ_REL,
        MIR_ATOMIC_SEQ_CST,
    } ordering : 3;

    struct list_head node;
};

struct MirValue *mir_get_operand(struct MirInst *inst, size_t index);

void mir_set_operand(struct MirInst *inst, size_t index, struct MirValue *value);

void mir_set_ordering(struct MirInst *inst, enum MirAtomicOrdering ordering);

struct MirInst *mir_emit_fence(struct MirBuilder *ctx, enum MirAtomicOrdering ordering);

struct MirInst *mir_emit_fence_singlethread(struct MirBuilder *ctx, enum MirAtomicOrdering ordering);

struct MirInst *mir_emit_unreachable(struct MirBuilder *ctx);

struct AllocaInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    u64 alignment;
    struct MirType *type;
};

struct MirValue *mir_emit_alloca(struct MirBuilder *ctx, struct MirType *type, u64 alignment);

struct AllocaDynamicInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    u64 alignment;
    struct MirType *type;
    struct MirValue *count;
};

struct MirValue *mir_emit_alloca_dynamic(struct MirBuilder *ctx, struct MirType *type, struct MirValue *count,
                                         u64 alignment);

struct LoadInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    u64 alignment;
    struct MirType *type;
    struct MirValue *addr;
};

struct MirValue *mir_emit_load(struct MirBuilder *ctx, struct MirType *type, struct MirValue *addr, u64 alignment);

struct StoreInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    u64 alignment;
    struct MirValue *dst;
    struct MirValue *src;
};

struct MirInst *mir_emit_store(struct MirBuilder *ctx, struct MirValue *dst, struct MirValue *src, u64 alignment);

struct AtomicRMWInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    u64 alignment;
    struct MirValue *addr;
    struct MirValue *value;
};

struct MirValue *mir_emit_atomic_xchg(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                      u64 alignment, enum MirAtomicOrdering ordering);

struct MirValue *mir_emit_atomic_add(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                     u64 alignment, enum MirAtomicOrdering ordering);

struct MirValue *mir_emit_atomic_sub(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                     u64 alignment, enum MirAtomicOrdering ordering);

struct MirValue *mir_emit_atomic_and(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                     u64 alignment, enum MirAtomicOrdering ordering);

struct MirValue *mir_emit_atomic_nand(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                      u64 alignment, enum MirAtomicOrdering ordering);

struct MirValue *mir_emit_atomic_or(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                    u64 alignment, enum MirAtomicOrdering ordering);

struct MirValue *mir_emit_atomic_xor(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                     u64 alignment, enum MirAtomicOrdering ordering);

struct MirValue *mir_emit_atomic_smax(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                      u64 alignment, enum MirAtomicOrdering ordering);

struct MirValue *mir_emit_atomic_smin(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                      u64 alignment, enum MirAtomicOrdering ordering);

struct MirValue *mir_emit_atomic_umax(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                      u64 alignment, enum MirAtomicOrdering ordering);

struct MirValue *mir_emit_atomic_umin(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                      u64 alignment, enum MirAtomicOrdering ordering);

struct MirValue *mir_emit_atomic_fadd(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                      u64 alignment, enum MirAtomicOrdering ordering);

struct MirValue *mir_emit_atomic_fsub(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                      u64 alignment, enum MirAtomicOrdering ordering);

struct MirValue *mir_emit_atomic_fmax(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                      u64 alignment, enum MirAtomicOrdering ordering);

struct MirValue *mir_emit_atomic_fmin(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                      u64 alignment, enum MirAtomicOrdering ordering);

struct MirValue *mir_emit_atomic_fmaximum(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                          u64 alignment, enum MirAtomicOrdering ordering);

struct MirValue *mir_emit_atomic_fminimum(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                          u64 alignment, enum MirAtomicOrdering ordering);

struct MirValue *mir_emit_atomic_fmaximumnum(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                             u64 alignment, enum MirAtomicOrdering ordering);

struct MirValue *mir_emit_atomic_fminimumnum(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                             u64 alignment, enum MirAtomicOrdering ordering);

struct MirValue *mir_emit_atomic_uinc_wrap(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                           u64 alignment, enum MirAtomicOrdering ordering);

struct MirValue *mir_emit_atomic_udec_wrap(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *value,
                                           u64 alignment, enum MirAtomicOrdering ordering);

struct CmpXchgInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    u64 alignment;
    struct MirValue *addr;
    struct MirValue *expected;
    struct MirValue *desired;
    enum MirAtomicOrdering failure;
};

struct MirValue *mir_emit_cmpxchg(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *expected,
                                  struct MirValue *desired, u64 alignment, enum MirAtomicOrdering success,
                                  enum MirAtomicOrdering failure);

struct MirValue *mir_emit_cmpxchg_weak(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *expected,
                                       struct MirValue *desired, u64 alignment, enum MirAtomicOrdering success,
                                       enum MirAtomicOrdering failure);

struct MemCpyInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    u64 src_alignment;
    u64 dst_alignment;
    struct MirValue *src;
    struct MirValue *dst;
    struct MirValue *len;
};

struct MirInst *mir_emit_memcpy(struct MirBuilder *ctx, struct MirValue *dst, u64 dst_alignment, struct MirValue *src,
                                u64 src_alignment, struct MirValue *len);

struct MirInst *mir_emit_memcpy_inline(struct MirBuilder *ctx, struct MirValue *dst, u64 dst_alignment,
                                       struct MirValue *src, u64 src_alignment, struct MirValue *len);

struct MirInst *mir_emit_memmove(struct MirBuilder *ctx, struct MirValue *dst, u64 dst_alignment, struct MirValue *src,
                                 u64 src_alignment, struct MirValue *len);

struct MemSetInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    u64 alignment;
    struct MirValue *dst;
    struct MirValue *val;
    struct MirValue *len;
};

struct MirInst *mir_emit_memset(struct MirBuilder *ctx, struct MirValue *dst, struct MirValue *val,
                                struct MirValue *len, u64 alignment);

struct MirInst *mir_emit_memset_inline(struct MirBuilder *ctx, struct MirValue *dst, struct MirValue *val,
                                       struct MirValue *len, u64 alignment);

struct GetElementPtrInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirType *type;
    struct MirValue *addr;
    size_t count;
    struct MirValue *indices[];
};

struct MirValue *mir_emit_getelementptr(struct MirBuilder *ctx, struct MirType *type, struct MirValue *addr,
                                        struct MirValue *indices[], size_t count);

struct MirValue *mir_emit_getelementptr_nuw(struct MirBuilder *ctx, struct MirType *type, struct MirValue *addr,
                                            struct MirValue *indices[], size_t count);

struct MirValue *mir_emit_ptradd(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *offset);

struct PtrMaskInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *addr;
    struct MirValue *mask;
};

struct MirValue *mir_emit_ptrmask(struct MirBuilder *ctx, struct MirValue *addr, struct MirValue *mask);

struct ObjectSizeInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    bool min;
    bool null_unknown;
    bool dynamic;
    struct MirValue *addr;
};

struct MirValue *mir_emit_object_size(struct MirBuilder *ctx, struct MirValue *addr, bool min, bool null_unknown,
                                      bool dynamic);

struct VAInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *addr;
};

struct MirInst *mir_emit_va_start(struct MirBuilder *ctx, struct MirValue *addr);

struct MirInst *mir_emit_va_end(struct MirBuilder *ctx, struct MirValue *addr);

struct VACopyInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *dst;
    struct MirValue *src;
};

struct MirInst *mir_emit_va_copy(struct MirBuilder *ctx, struct MirValue *dst, struct MirValue *src);

struct VAArgInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    u64 alignment;
    struct MirType *type;
    struct MirValue *addr;
};

struct MirValue *mir_emit_va_arg(struct MirBuilder *ctx, struct MirValue *addr, struct MirType *type, u64 alignment);

struct ExtractMemberInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    u32 index;
    struct MirValue *record;
};

struct MirValue *mir_emit_extract_member(struct MirBuilder *ctx, struct MirValue *record, u32 index);

struct InsertMemberInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    u32 index;
    struct MirValue *record;
    struct MirValue *value;
};

struct MirValue *mir_emit_insert_member(struct MirBuilder *ctx, struct MirValue *record, struct MirValue *value,
                                        u32 index);

struct ExtractElementInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *vector;
    struct MirValue *index;
};

struct MirValue *mir_emit_extract_element(struct MirBuilder *ctx, struct MirValue *vector, struct MirValue *index);

struct InsertElementInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *vector;
    struct MirValue *value;
    struct MirValue *index;
};

struct MirValue *mir_emit_insert_element(struct MirBuilder *ctx, struct MirValue *vector, struct MirValue *value,
                                         struct MirValue *index);

struct ShuffleVectorInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *lhs;
    struct MirValue *rhs;

    u32 count;
    s32 mask[];
};

struct MirValue *mir_emit_shuffle_vector(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs, s32 mask[],
                                         u32 count);

struct UnaryInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *value;
};

struct MirValue *mir_emit_ineg(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_ineg_nsw(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_bnot(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_popcnt(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_bswap(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_bitrev(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_is_constant(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_fneg(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_fabs(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_floor(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_ceil(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_canonicalize(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_sin(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_cos(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_tan(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_asin(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_acos(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_atan(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_sinh(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_cosh(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_tanh(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_sincos(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_sincospi(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_exp(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_exp2(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_exp10(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_log(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_log2(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_log10(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_sqrt(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_trunc(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_round(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_roundeven(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_rint(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_nearbyint(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_frexp(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_modf(struct MirBuilder *ctx, struct MirValue *value);

struct IAbsInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    bool poison;
    struct MirValue *value;
};

struct MirValue *mir_emit_iabs(struct MirBuilder *ctx, struct MirValue *value, bool poison);

struct CountZeroInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    bool is_zero_poison;
    struct MirValue *value;
};

struct MirValue *mir_emit_clz(struct MirBuilder *ctx, struct MirValue *value, bool is_zero_poison);

struct MirValue *mir_emit_ctz(struct MirBuilder *ctx, struct MirValue *value, bool is_zero_poison);

struct IsFPClassInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    u32 mask;
    struct MirValue *value;
};

struct MirValue *mir_emit_is_fp_class(struct MirBuilder *ctx, struct MirValue *value, u32 mask);

struct MirValue *mir_emit_reduce_add(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_reduce_mul(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_reduce_and(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_reduce_or(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_reduce_xor(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_reduce_smax(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_reduce_smin(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_reduce_umax(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_reduce_umin(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_reduce_fmax(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_reduce_fmin(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_reduce_fmaximum(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_reduce_fminimum(struct MirBuilder *ctx, struct MirValue *value);

struct BinaryInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *lhs;
    struct MirValue *rhs;
};

struct MirValue *mir_emit_iadd(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_iadd_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_iadd(ctx, lhs, rhs);
}

struct MirValue *mir_emit_iadd_nsw(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_iadd_nsw_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_iadd_nsw(ctx, lhs, rhs);
}

struct MirValue *mir_emit_isub(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_isub_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_isub(ctx, lhs, rhs);
}

struct MirValue *mir_emit_isub_nsw(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_isub_nsw_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_isub_nsw(ctx, lhs, rhs);
}

struct MirValue *mir_emit_isub_nuw(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_isub_nuw_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_isub_nuw(ctx, lhs, rhs);
}

struct MirValue *mir_emit_imul(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_imul_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    if (mpi_eq_imm_u(imm, 1))
        return lhs;

    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_imul(ctx, lhs, rhs);
}

struct MirValue *mir_emit_imul_nsw(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_imul_nsw_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    if (mpi_eq_imm_u(imm, 1))
        return lhs;

    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_imul_nsw(ctx, lhs, rhs);
}

struct MirValue *mir_emit_sdiv(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_sdiv_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    if (mpi_eq_imm_u(imm, 1))
        return lhs;

    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_sdiv(ctx, lhs, rhs);
}

struct MirValue *mir_emit_sdiv_exact(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_sdiv_exact_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    if (mpi_eq_imm_u(imm, 1))
        return lhs;

    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_sdiv_exact(ctx, lhs, rhs);
}

struct MirValue *mir_emit_udiv(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_udiv_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    if (mpi_eq_imm_u(imm, 1))
        return lhs;

    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_udiv(ctx, lhs, rhs);
}

struct MirValue *mir_emit_srem(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_srem_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_srem(ctx, lhs, rhs);
}

struct MirValue *mir_emit_urem(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_urem_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_urem(ctx, lhs, rhs);
}

struct MirValue *mir_emit_sadd_sat(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_sadd_sat_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_sadd_sat(ctx, lhs, rhs);
}

struct MirValue *mir_emit_uadd_sat(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_uadd_sat_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_uadd_sat(ctx, lhs, rhs);
}

struct MirValue *mir_emit_ssub_sat(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_ssub_sat_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_ssub_sat(ctx, lhs, rhs);
}

struct MirValue *mir_emit_usub_sat(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_usub_sat_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_usub_sat(ctx, lhs, rhs);
}

struct MirValue *mir_emit_sadd_overflow(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_sadd_overflow_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_sadd_overflow(ctx, lhs, rhs);
}

struct MirValue *mir_emit_uadd_overflow(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_uadd_overflow_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_uadd_overflow(ctx, lhs, rhs);
}

struct MirValue *mir_emit_ssub_overflow(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_ssub_overflow_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_ssub_overflow(ctx, lhs, rhs);
}

struct MirValue *mir_emit_usub_overflow(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_usub_overflow_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_usub_overflow(ctx, lhs, rhs);
}

struct MirValue *mir_emit_smul_overflow(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_smul_overflow_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_smul_overflow(ctx, lhs, rhs);
}

struct MirValue *mir_emit_umul_overflow(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_umul_overflow_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_umul_overflow(ctx, lhs, rhs);
}

struct MirValue *mir_emit_smin(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_smin_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_smin(ctx, lhs, rhs);
}

struct MirValue *mir_emit_umin(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_umin_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_umin(ctx, lhs, rhs);
}

struct MirValue *mir_emit_smax(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_smax_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_smax(ctx, lhs, rhs);
}

struct MirValue *mir_emit_umax(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_umax_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_umax(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fadd(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fadd_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fadd(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fsub(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fsub_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fsub(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fmul(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fmul_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fmul(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fdiv(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fdiv_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fdiv(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fminnum(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fminnum_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fminnum(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fmaxnum(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fmaxnum_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fmaxnum(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fminimumnum(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fminimumnum_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fminimumnum(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fmaximumnum(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fmaximumnum_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fmaximumnum(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fminimum(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fminimum_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fminimum(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fmaximum(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fmaximum_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fmaximum(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fcopysign(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fcopysign_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fcopysign(ctx, lhs, rhs);
}

struct MirValue *mir_emit_atan2(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_frem(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_frem_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_frem(ctx, lhs, rhs);
}

struct MirValue *mir_emit_pow(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_powi(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_ldexp(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

struct MirValue *mir_emit_band(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_band_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_band(ctx, lhs, rhs);
}

struct MirValue *mir_emit_bor(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_bor_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_bor(ctx, lhs, rhs);
}

struct MirValue *mir_emit_bxor(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_bxor_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_bxor(ctx, lhs, rhs);
}

struct MirValue *mir_emit_ishl(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_ishl_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_ishl(ctx, lhs, rhs);
}

struct MirValue *mir_emit_sshr(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_sshr_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_sshr(ctx, lhs, rhs);
}

struct MirValue *mir_emit_ushr(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_ushr_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_ushr(ctx, lhs, rhs);
}

struct MirValue *mir_emit_rotl(struct MirBuilder *ctx, struct MirValue *value, struct MirValue *amount);

static inline struct MirValue *mir_emit_rotl_imm(struct MirBuilder *ctx, struct MirValue *value, struct mpi imm)
{
    if (!mpi_usign(imm))
        return value;

    struct MirValue *amount = mir_emit_integer(ctx->module, value->type, imm);
    return mir_emit_rotl(ctx, value, amount);
}

struct MirValue *mir_emit_rotr(struct MirBuilder *ctx, struct MirValue *value, struct MirValue *amount);

static inline struct MirValue *mir_emit_rotr_imm(struct MirBuilder *ctx, struct MirValue *value, struct mpi imm)
{
    if (!mpi_usign(imm))
        return value;

    struct MirValue *amount = mir_emit_integer(ctx->module, value->type, imm);
    return mir_emit_rotr(ctx, value, amount);
}

struct MirValue *mir_emit_clmul(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_clmul_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_clmul(ctx, lhs, rhs);
}

struct MirValue *mir_emit_pext(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_pext_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_pext(ctx, lhs, rhs);
}

struct MirValue *mir_emit_pdep(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_pdep_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_pdep(ctx, lhs, rhs);
}

struct MirValue *mir_emit_reduce_fadd(struct MirBuilder *ctx, struct MirValue *start, struct MirValue *value);

struct MirValue *mir_emit_reduce_fadd_reassoc(struct MirBuilder *ctx, struct MirValue *start, struct MirValue *value);

struct MirValue *mir_emit_icmp_eq(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_icmp_eq_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_icmp_eq(ctx, lhs, rhs);
}

struct MirValue *mir_emit_icmp_ne(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_icmp_ne_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_icmp_ne(ctx, lhs, rhs);
}

struct MirValue *mir_emit_icmp_slt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_icmp_slt_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_icmp_slt(ctx, lhs, rhs);
}

struct MirValue *mir_emit_icmp_ult(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_icmp_ult_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_icmp_ult(ctx, lhs, rhs);
}

struct MirValue *mir_emit_icmp_sle(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_icmp_sle_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_icmp_sle(ctx, lhs, rhs);
}

struct MirValue *mir_emit_icmp_ule(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_icmp_ule_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_icmp_ule(ctx, lhs, rhs);
}

struct MirValue *mir_emit_icmp_sgt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_icmp_sgt_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_icmp_sgt(ctx, lhs, rhs);
}

struct MirValue *mir_emit_icmp_ugt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_icmp_ugt_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_icmp_ugt(ctx, lhs, rhs);
}

struct MirValue *mir_emit_icmp_sge(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_icmp_sge_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_icmp_sge(ctx, lhs, rhs);
}

struct MirValue *mir_emit_icmp_uge(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_icmp_uge_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpi imm)
{
    struct MirValue *rhs = mir_emit_integer(ctx->module, lhs->type, imm);
    return mir_emit_icmp_uge(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fcmp_oeq(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fcmp_oeq_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fcmp_oeq(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fcmp_ueq(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fcmp_ueq_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fcmp_ueq(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fcmp_one(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fcmp_one_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fcmp_one(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fcmp_une(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fcmp_une_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fcmp_une(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fcmp_olt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fcmp_olt_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fcmp_olt(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fcmp_ult(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fcmp_ult_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fcmp_ult(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fcmp_ole(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fcmp_ole_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fcmp_ole(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fcmp_ule(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fcmp_ule_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fcmp_ule(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fcmp_ogt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fcmp_ogt_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fcmp_ogt(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fcmp_ugt(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fcmp_ugt_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fcmp_ugt(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fcmp_oge(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fcmp_oge_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fcmp_oge(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fcmp_uge(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fcmp_uge_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fcmp_uge(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fcmp_ord(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fcmp_ord_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fcmp_ord(ctx, lhs, rhs);
}

struct MirValue *mir_emit_fcmp_uno(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs);

static inline struct MirValue *mir_emit_fcmp_uno_imm(struct MirBuilder *ctx, struct MirValue *lhs, struct mpf imm)
{
    struct MirValue *rhs = mir_emit_float(ctx->module, lhs->type, imm);
    return mir_emit_fcmp_uno(ctx, lhs, rhs);
}

struct FMulAddInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *a;
    struct MirValue *b;
    struct MirValue *c;
};

struct MirValue *mir_emit_fma(struct MirBuilder *ctx, struct MirValue *a, struct MirValue *b, struct MirValue *c);

struct MirValue *mir_emit_fmuladd(struct MirBuilder *ctx, struct MirValue *a, struct MirValue *b, struct MirValue *c);

struct FunnelShiftInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *lhs;
    struct MirValue *rhs;
    struct MirValue *amount;
};

struct MirValue *mir_emit_fshl(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs,
                               struct MirValue *amount);

struct MirValue *mir_emit_fshr(struct MirBuilder *ctx, struct MirValue *lhs, struct MirValue *rhs,
                               struct MirValue *amount);

struct CastInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirType *type;
    struct MirValue *value;
};

struct MirValue *mir_emit_ireduce(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_sextend(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_uextend(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_fdemote(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_fpromote(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_fcvt_from_sint(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_fcvt_from_uint(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_fcvt_to_sint(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_fcvt_to_uint(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_lround(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_llround(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_lrint(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_llrint(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_ptrtoint(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct MirValue *mir_emit_inttoptr(struct MirBuilder *ctx, struct MirValue *value);

struct MirValue *mir_emit_bitcast(struct MirBuilder *ctx, struct MirValue *value, struct MirType *type);

struct SelectInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *cond;
    struct MirValue *then_value;
    struct MirValue *else_value;
};

struct MirValue *mir_emit_select(struct MirBuilder *ctx, struct MirValue *cond, struct MirValue *then_value,
                                 struct MirValue *else_value);

struct CallInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *callee;
    struct MirAbiType *varargs;
    size_t count;
    struct MirValue *args[];
};

struct MirValue *mir_emit_call(struct MirBuilder *ctx, struct MirValue *callee, struct MirValue *args[], size_t count,
                               struct MirAbiType varargs[]);

struct AssumeInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *cond;
};

struct MirInst *mir_emit_assume(struct MirBuilder *ctx, struct MirValue *cond);

struct AssumeAlignedInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct mpi alignment;
    struct MirValue *addr;
    struct MirValue *offset;
};

struct MirInst *mir_emit_assume_aligned(struct MirBuilder *ctx, struct MirValue *addr, struct mpi alignment,
                                        struct MirValue *offset);

struct AssumeSeparateStorageInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *addr1;
    struct MirValue *addr2;
};

struct MirInst *mir_emit_assume_separate_storage(struct MirBuilder *ctx, struct MirValue *addr1,
                                                 struct MirValue *addr2);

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
    struct MirBlock *then_block;
    struct MirBlock *else_block;
};

struct MirInst *mir_emit_brif(struct MirBuilder *ctx, struct MirValue *cond, struct MirBlock *then_block,
                              struct MirBlock *else_block);

struct SwitchInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *cond;
    struct MirBlock *current;
    struct MirBlock *else_block;
    struct list_head cases;
};

struct MirInst *mir_emit_switch(struct MirBuilder *ctx, struct MirValue *cond, struct MirBlock *else_block);

struct SwitchCase {
    struct mpi value;
    struct MirBlock *block;
    struct list_head node;
};

void mir_switch_add_case(struct MirBuilder *ctx, struct SwitchInst *inst, struct mpi value, struct MirBlock *block);

struct ReturnInst {
    union {
        struct MirInst;
        struct MirInst inst;
    };

    struct MirValue *value;
};

struct MirInst *mir_emit_return(struct MirBuilder *ctx, struct MirValue *value);

#endif
