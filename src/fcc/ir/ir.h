#ifndef IR_H
#define IR_H

#include "list.h"
#include "mpi.h"

struct IrModule {
    struct arena arena;
    struct target *target;
    struct list_head globals;
    struct list_head functions;
};

void ir_module_init(struct IrModule *ctx, struct target *target);

void ir_module_dispose(struct IrModule *ctx);

struct IrType {
    enum IrTypeKind {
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
    } kind;
};

struct IrType *ir_type_i1(void);

struct IrType *ir_type_i8(void);

struct IrType *ir_type_i16(void);

struct IrType *ir_type_i32(void);

struct IrType *ir_type_i64(void);

struct IrType *ir_type_i128(void);

struct IrType *ir_type_f32(void);

struct IrType *ir_type_f64(void);

struct IrType *ir_type_f80(void);

struct IrType *ir_type_f128(void);

struct IrType *ir_type_ptr(void);

size_t ir_type_sizeof(struct IrModule *ctx, struct IrType *type);

size_t ir_type_alignof(struct IrModule *ctx, struct IrType *type);

struct IrArrayType {
    union {
        struct IrType;
        struct IrType type;
    };

    size_t num_elems;
    struct IrType *elem;
};

struct IrArrayType *ir_type_array(struct IrModule *ctx, size_t num_elem, struct IrType *elem);

struct IrStructType {
    union {
        struct IrType;
        struct IrType type;
    };

    const char *name;
    size_t num_fields;
    struct IrType *fields[];
};

struct IrStructType *ir_type_struct(struct IrModule *ctx, const char *name, size_t num_fields, struct IrType *fields[]);

enum IrExtendKind {
    IR_EXT_NONE,
    IR_EXT_SIGN,
    IR_EXT_ZERO,
};

enum IrParamKind {
    IR_PARAM_NONE,
    IR_PARAM_SRET,
    IR_PARAM_BYVAL,
    IR_PARAM_DEAD_ON_RETURN,
};

struct IrSignature {
    bool noreturn;
    bool variadic;
    size_t num_params;
    struct list_head params;
    struct IrType *return_ty;
    enum IrExtendKind return_ext;
};

struct IrSignature *ir_signature_new(struct IrModule *ctx, bool noreturn, bool variadic);

struct IrSignatureParam {
    bool noundef;
    bool variadic;
    struct IrType *type;
    enum IrParamKind param;
    enum IrExtendKind extend;
    struct list_head node;
};

void ir_signature_set_return(struct IrSignature *signature, struct IrType *type, enum IrExtendKind extend);

void ir_signature_add_param(struct IrModule *ctx, struct IrSignature *signature, struct IrType *type,
                            enum IrParamKind param, enum IrExtendKind extend, bool noundef, bool variadic);

enum IrLinkageKind {
    IR_LINKAGE_LOCAL,
    IR_LINKAGE_EXPORT,
    IR_LINKAGE_IMPORT,
};

struct IrGlobal {
    bool is_const;
    bool mangling;
    const char *name;
    struct IrType *type;
    struct IrValue *init;
    enum IrLinkageKind linkage;
    struct list_head node;
};

struct IrGlobal *ir_module_global(struct IrModule *ctx, const char *name, struct IrType *type, struct IrValue *init,
                                  enum IrLinkageKind linkage, bool is_const, bool mangling);

struct IrFunction {
    bool mangling;
    const char *name;
    enum IrLinkageKind linkage;
    struct IrSignature *signature;
    struct list_head blocks;
    struct list_head node;
};

struct IrFunction *ir_module_function(struct IrModule *ctx, struct IrSignature *signature, const char *name,
                                      enum IrLinkageKind linkage, bool mangling);

struct IrValue {
    enum IrValueKind {
        IR_VALUE_ZERO,
        IR_VALUE_FCONST,
        IR_VALUE_ICONST,
        IR_VALUE_STRING,
        IR_VALUE_ARRAY,
        IR_VALUE_STRUCT,
        IR_VALUE_GLOBAL,
        IR_VALUE_FUNCTION,
        IR_VALUE_INST,
        IR_VALUE_BLOCK_PARAM,
    } kind;

    size_t num_uses;
    struct IrType *type;
};

struct IrValue *ir_value_zero(struct IrModule *ctx, struct IrType *type);

struct IrFloatValue {
    union {
        struct IrValue;
        struct IrValue value;
    };

    f64 number;
};

struct IrValue *ir_value_fconst(struct IrModule *ctx, struct IrType *type, f64 value);

struct IrIntegerValue {
    union {
        struct IrValue;
        struct IrValue value;
    };

    struct mpi number;
};

struct IrValue *ir_value_iconst(struct IrModule *ctx, struct IrType *type, struct mpi value);

struct IrStringValue {
    union {
        struct IrValue;
        struct IrValue value;
    };

    struct sv string;
};

struct IrValue *ir_value_string(struct IrModule *ctx, struct sv value);

struct IrArrayValue {
    union {
        struct IrValue;
        struct IrValue value;
    };

    struct IrValue *elems[];
};

struct IrValue *ir_value_array(struct IrModule *ctx, struct IrArrayType *type, struct IrValue *elems[]);

struct IrStructValue {
    union {
        struct IrValue;
        struct IrValue value;
    };

    struct IrValue *fields[];
};

struct IrValue *ir_value_struct(struct IrModule *ctx, struct IrStructType *type, struct IrValue *fields[]);

struct IrGlobalValue {
    union {
        struct IrValue;
        struct IrValue value;
    };

    struct IrGlobal *global;
};

struct IrValue *ir_value_global(struct IrModule *ctx, struct IrGlobal *global);

struct IrFunctionValue {
    union {
        struct IrValue;
        struct IrValue value;
    };

    struct IrFunction *function;
};

struct IrValue *ir_value_function(struct IrModule *ctx, struct IrFunction *function);

struct IrInstValue {
    union {
        struct IrValue;
        struct IrValue value;
    };

    struct IrInst *inst;
};

struct IrInst *ir_value_inst(struct IrValue *value);

struct IrParamValue {
    union {
        struct IrValue;
        struct IrValue value;
    };

    struct list_head node;
};

struct IrBuilder {
    struct IrModule *module;
    struct list_head *insert;
    struct IrBlock *current;
    struct IrFunction *function;
};

void ir_builder_init(struct IrBuilder *ctx, struct IrModule *module, struct IrFunction *function);

void ir_builder_move(struct IrBuilder *ctx, struct list_head *insert);

void ir_builder_dispose(struct IrBuilder *ctx);

struct IrBlock {
    size_t num_params;
    struct list_head insts;
    struct list_head preds;
    struct list_head params;
    struct list_head node;
};

struct IrBlockPred {
    struct IrBlock *block;
    struct IrValue **args;
    struct list_head node;
};

struct IrBlock *ir_block_new(struct IrBuilder *ctx, size_t num_params, struct IrType *params[]);

struct IrBlock *ir_block_split(struct IrBuilder *ctx, struct IrInst *inst, size_t num_params, struct IrType *params[]);

void ir_block_unlink(struct IrBlock *block, struct IrInst *inst);

void ir_block_replace(struct IrBlock *from, struct IrBlock *to);

void ir_builder_append(struct IrBuilder *ctx, struct IrBlock *block);

void ir_builder_switch(struct IrBuilder *ctx, struct IrBlock *block);

void ir_builder_insert(struct IrBuilder *ctx, struct IrBlock *block, struct IrBlock *after);

struct IrInst {
    enum IrInstKind {
        IR_INST_UNREACHABLE,
        IR_INST_BR,
        IR_INST_BRIF,
        IR_INST_SWITCH,
        IR_INST_STORE,
        IR_INST_MEMCPY,
        IR_INST_MEMSET,
        IR_INST_RETURN,
        IR_INST_VA_START,
        IR_INST_VA_END,
        IR_INST_VA_COPY,
        IR_INST_VA_ARG,
        IR_INST_ALLOCA,
        IR_INST_LOAD,
        IR_INST_GEP,
        IR_INST_ARRAY_GEP,
        IR_INST_STRUCT_GEP,
        IR_INST_BNOT,
        IR_INST_FNEG,
        IR_INST_INEG,
        IR_INST_CTLZ,
        IR_INST_CTTZ,
        IR_INST_FADD,
        IR_INST_FSUB,
        IR_INST_FMUL,
        IR_INST_FDIV,
        IR_INST_IADD,
        IR_INST_ISUB,
        IR_INST_IMUL,
        IR_INST_SDIV,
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
        IR_INST_IREDUCE,
        IR_INST_SEXTEND,
        IR_INST_UEXTEND,
        IR_INST_FCVT_FROM_SINT,
        IR_INST_FCVT_FROM_UINT,
        IR_INST_FCVT_TO_SINT,
        IR_INST_FCVT_TO_UINT,
        IR_INST_FPROMOTE,
        IR_INST_FDEMOTE,
        IR_INST_REINTERPRET,
        IR_INST_PTR_TO_INT,
        IR_INST_INT_TO_PTR,
        IR_INST_CALL,
        IR_INST_OBJECT_SIZE,
        IR_INST_SELECT,
        IR_INST_PTRMASK,
        IR_INST_FMULADD,
    } kind;
    struct list_head node;
};

struct IrInst *ir_emit_unreachable(struct IrBuilder *ctx);

struct BrInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    struct IrBlock *block;
    struct IrValue *args[];
};

struct IrInst *ir_emit_br(struct IrBuilder *ctx, struct IrBlock *block, struct IrValue *args[]);

struct BrIfInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    struct IrValue *cond;
    struct IrBlock *true_block;
    struct IrBlock *false_block;
    struct IrValue *args[];
};

struct IrInst *ir_emit_brif(struct IrBuilder *ctx, struct IrValue *cond, struct IrBlock *true_block,
                            struct IrBlock *false_block, struct IrValue *true_args[], struct IrValue *false_args[]);

struct SwitchInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    struct IrValue *cond;
    struct IrBlock *current;
    struct IrBlock *default_block;
    struct IrValue **default_args;
    struct list_head cases;
};

struct IrInst *ir_emit_switch(struct IrBuilder *ctx, struct IrValue *cond, struct IrBlock *default_block,
                              struct IrValue *default_args[]);

struct SwitchCase {
    struct mpi value;
    struct IrBlock *block;
    struct list_head node;
    struct IrValue *args[];
};

void ir_switch_add_case(struct IrBuilder *ctx, struct SwitchInst *inst, struct mpi value, struct IrBlock *block,
                        struct IrValue *args[]);

struct StoreInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    u64 align;
    u64 offset;
    struct IrValue *ptr;
    struct IrValue *src;
};

struct IrInst *ir_emit_store(struct IrBuilder *ctx, struct IrValue *ptr, struct IrValue *value, u64 offset, u64 align);

struct MemCpyInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    u64 align;
    struct IrValue *dest;
    struct IrValue *src;
    struct IrValue *len;
};

struct IrInst *ir_emit_memcpy(struct IrBuilder *ctx, struct IrValue *dest, struct IrValue *src, struct IrValue *len,
                              u64 align);

struct MemSetInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    u64 align;
    struct IrValue *dest;
    struct IrValue *value;
    struct IrValue *len;
};

struct IrInst *ir_emit_memset(struct IrBuilder *ctx, struct IrValue *dest, struct IrValue *value, struct IrValue *len,
                              u64 align);

struct ReturnInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    struct IrValue *result;
};

struct IrInst *ir_emit_return(struct IrBuilder *ctx, struct IrValue *value);

struct VAInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    struct IrValue *ptr;
};

struct IrInst *ir_emit_va_start(struct IrBuilder *ctx, struct IrValue *ptr);

struct IrInst *ir_emit_va_end(struct IrBuilder *ctx, struct IrValue *ptr);

struct VACopyInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    struct IrValue *dest;
    struct IrValue *src;
};

struct IrInst *ir_emit_va_copy(struct IrBuilder *ctx, struct IrValue *dest, struct IrValue *src);

struct IrInst *ir_decay_va_copy(struct IrBuilder *ctx, struct VACopyInst *inst);

struct VAArgInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    struct IrType *type;
    struct IrValue *ptr;
};

struct IrValue *ir_emit_va_arg(struct IrBuilder *ctx, struct IrValue *ptr, struct IrType *type);

struct IrInst *ir_decay_va_arg(struct IrBuilder *ctx, struct VAArgInst *inst);

struct AllocaInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    u64 align;
    struct IrType *mem_type;
};

struct IrValue *ir_emit_alloca(struct IrBuilder *ctx, struct IrType *type, u64 align);

struct LoadInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    u64 align;
    u64 offset;
    struct IrValue *ptr;
    struct IrType *type;
};

struct IrValue *ir_emit_load(struct IrBuilder *ctx, struct IrType *type, struct IrValue *ptr, u64 offset, u64 align);

struct GepInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    bool nuw;
    struct IrType *type;
    struct IrValue *ptr;
    struct IrValue *index;
};

struct IrValue *ir_emit_gep(struct IrBuilder *ctx, struct IrType *type, struct IrValue *ptr, struct IrValue *index,
                            bool nuw);

struct ArrayGepInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    bool nuw;
    struct IrArrayType *type;
    struct IrValue *ptr;
    struct IrValue *index;
};

struct IrValue *ir_emit_array_gep(struct IrBuilder *ctx, struct IrArrayType *type, struct IrValue *ptr,
                                  struct IrValue *index, bool nuw);

struct StructGepInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    bool nuw;
    u64 index;
    struct IrStructType *type;
    struct IrValue *ptr;
};

struct IrValue *ir_emit_struct_gep(struct IrBuilder *ctx, struct IrStructType *type, struct IrValue *ptr, u64 index,
                                   bool nuw);

struct UnaryInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    bool nsw;
    struct IrValue *value;
};

struct IrValue *ir_emit_bnot(struct IrBuilder *ctx, struct IrValue *value);

struct IrValue *ir_emit_fneg(struct IrBuilder *ctx, struct IrValue *value);

struct IrValue *ir_emit_ineg(struct IrBuilder *ctx, struct IrValue *value, bool nsw);

struct IrValue *ir_emit_ctlz(struct IrBuilder *ctx, struct IrValue *value);

struct IrValue *ir_emit_cttz(struct IrBuilder *ctx, struct IrValue *value);

struct BinaryInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    bool nsw;
    struct IrValue *lhs;
    struct IrValue *rhs;
};

struct IrValue *ir_emit_fadd(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_fsub(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_fmul(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_fdiv(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_iadd(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs, bool nsw);

struct IrValue *ir_emit_isub(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs, bool nsw);

struct IrValue *ir_emit_imul(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs, bool nsw);

struct IrValue *ir_emit_sdiv(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs, bool exact);

struct IrValue *ir_emit_udiv(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs, bool exact);

struct IrValue *ir_emit_srem(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_urem(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_band(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_bor(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs, bool disjoint);

struct IrValue *ir_emit_bxor(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_ishl(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs, bool nsw);

struct IrValue *ir_emit_ushr(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs, bool exact);

struct IrValue *ir_emit_sshr(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs, bool exact);

struct IrValue *ir_emit_fcmp_eq(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_fcmp_ne(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_fcmp_gt(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_fcmp_ge(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_fcmp_lt(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_fcmp_le(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_fcmp_ueq(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_fcmp_une(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_fcmp_ugt(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_fcmp_uge(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_fcmp_ult(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_fcmp_ule(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_icmp_eq(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_icmp_ne(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_icmp_sgt(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_icmp_sge(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_icmp_slt(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_icmp_sle(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_icmp_ugt(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_icmp_uge(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_icmp_ult(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct IrValue *ir_emit_icmp_ule(struct IrBuilder *ctx, struct IrValue *lhs, struct IrValue *rhs);

struct CastInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    bool nsw;
    struct IrType *type;
    struct IrValue *value;
};

struct IrValue *ir_emit_ireduce(struct IrBuilder *ctx, struct IrValue *from, struct IrType *to, bool nsw);

struct IrValue *ir_emit_sextend(struct IrBuilder *ctx, struct IrValue *from, struct IrType *to);

struct IrValue *ir_emit_uextend(struct IrBuilder *ctx, struct IrValue *from, struct IrType *to);

struct IrValue *ir_emit_fcvt_from_sint(struct IrBuilder *ctx, struct IrValue *from, struct IrType *to);

struct IrValue *ir_emit_fcvt_from_uint(struct IrBuilder *ctx, struct IrValue *from, struct IrType *to);

struct IrValue *ir_emit_fcvt_to_sint(struct IrBuilder *ctx, struct IrValue *from, struct IrType *to);

struct IrValue *ir_emit_fcvt_to_uint(struct IrBuilder *ctx, struct IrValue *from, struct IrType *to);

struct IrValue *ir_emit_fpromote(struct IrBuilder *ctx, struct IrValue *from, struct IrType *to);

struct IrValue *ir_emit_fdemote(struct IrBuilder *ctx, struct IrValue *from, struct IrType *to);

struct IrValue *ir_emit_reinterpret(struct IrBuilder *ctx, struct IrValue *from, struct IrType *to);

struct IrValue *ir_emit_ptr_to_int(struct IrBuilder *ctx, struct IrValue *from, struct IrType *to);

struct IrValue *ir_emit_int_to_ptr(struct IrBuilder *ctx, struct IrValue *from);

struct CallInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    struct IrSignature *signature;
    struct IrValue *callee;
    struct IrValue *args[];
};

struct IrValue *ir_emit_call(struct IrBuilder *ctx, struct IrSignature *signature, struct IrValue *callee,
                             struct IrValue *args[]);

struct ObjectSizeInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    bool min;
    bool null_unknown;
    bool dynamic;
    struct IrValue *ptr;
};

struct IrValue *ir_emit_object_size(struct IrBuilder *ctx, struct IrValue *ptr, bool min, bool null_unknown,
                                    bool dynamic);

struct SelectInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    struct IrValue *cond;
    struct IrValue *true_value;
    struct IrValue *false_value;
};

struct IrValue *ir_emit_select(struct IrBuilder *ctx, struct IrValue *cond, struct IrValue *lhs, struct IrValue *rhs);

struct PtrMaskInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    struct IrValue *ptr;
    struct IrValue *mask;
};

struct IrValue *ir_emit_ptrmask(struct IrBuilder *ctx, struct IrValue *ptr, struct IrValue *value);

struct FMulAddInst {
    union {
        struct IrInst;
        struct IrInst inst;
    };

    struct IrValue *lhs;
    struct IrValue *mul;
    struct IrValue *add;
};

struct IrValue *ir_emit_fmuladd(struct IrBuilder *ctx, struct IrValue *value, struct IrValue *mul, struct IrValue *add);

#endif
