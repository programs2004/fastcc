#ifndef HIR_H
#define HIR_H

#include "mir.h"

#include "linux/hashtable.h"

struct HirModule {
    struct arena arena;
    struct MirModule module;
    DECLARE_HASHTABLE(symbols, 10);
};

void hir_module_init(struct HirModule *ctx, struct target *target);

void hir_module_dispose(struct HirModule *ctx);

struct HirType {
    enum HirTypeKind {
        HIR_TYPE_ARRAY,
        HIR_TYPE_BOOL,
        HIR_TYPE_COMPLEX,
        HIR_TYPE_F128,
        HIR_TYPE_F16,
        HIR_TYPE_F32,
        HIR_TYPE_F64,
        HIR_TYPE_F80,
        HIR_TYPE_FUNCTION,
        HIR_TYPE_INTEGER,
        HIR_TYPE_POINTER,
        HIR_TYPE_RECORD,
        HIR_TYPE_VECTOR,
        HIR_TYPE_VOID,
    } kind;

    u64 size;
    u64 alignment;
};

struct HirType *hir_type_bool(void);

static inline bool hir_type_is_bool(struct HirType *type)
{
    return type->kind == HIR_TYPE_BOOL;
}

struct HirType *hir_type_void(void);

static inline bool hir_type_is_void(struct HirType *type)
{
    return type->kind == HIR_TYPE_VOID;
}

struct HirType *hir_type_f16(void);

struct HirType *hir_type_f32(void);

struct HirType *hir_type_f64(void);

struct HirType *hir_type_f80(void);

struct HirType *hir_type_f128(void);

static inline bool hir_type_is_floating(struct HirType *type)
{
    return type->kind == HIR_TYPE_F16 || type->kind == HIR_TYPE_F32 || type->kind == HIR_TYPE_F64 ||
           type->kind == HIR_TYPE_F80 || type->kind == HIR_TYPE_F128;
}

struct HirPointerType {
    union {
        struct HirType;
        struct HirType type;
    };

    struct HirType *pointee;
};

struct HirType *hir_type_pointer(struct HirModule *ctx, struct HirType *pointee);

static inline bool hir_type_is_pointer(struct HirType *type)
{
    return type->kind == HIR_TYPE_POINTER;
}

struct HirIntegerType {
    union {
        struct HirType;
        struct HirType type;
    };

    bool IsBitInt;
    bool IsSigned;
};

struct HirType *hir_type_i8(void);

struct HirType *hir_type_u8(void);

struct HirType *hir_type_i16(void);

struct HirType *hir_type_u16(void);

struct HirType *hir_type_i32(void);

struct HirType *hir_type_u32(void);

struct HirType *hir_type_i64(void);

struct HirType *hir_type_u64(void);

struct HirType *hir_type_i128(void);

struct HirType *hir_type_u128(void);

struct HirType *hir_type_integer(struct HirModule *ctx, u64 size, u64 alignment, bool IsBitInt, bool IsSigned);

static inline bool hir_type_is_integer(struct HirType *type)
{
    return type->kind == HIR_TYPE_INTEGER;
}

static inline bool hir_type_is_bool_or_integer(struct HirType *type)
{
    return hir_type_is_bool(type) || hir_type_is_integer(type);
}

struct HirComplexType {
    union {
        struct HirType;
        struct HirType type;
    };

    struct HirType *elem;
};

struct HirType *hir_type_complex(struct HirModule *ctx, struct HirType *elem);

static inline bool hir_type_is_complex(struct HirType *type)
{
    return type->kind == HIR_TYPE_COMPLEX;
}

struct HirArrayType {
    union {
        struct HirType;
        struct HirType type;
    };

    u64 count;
    struct HirType *elem;
};

struct HirType *hir_type_array(struct HirModule *ctx, struct HirType *elem, u64 count);

static inline bool hir_type_is_array(struct HirType *type)
{
    return type->kind == HIR_TYPE_ARRAY;
}

struct HirFieldInfo {
    u64 size;
    u64 offset;
    bool IsBitField;
    bool IsUnnamedBitField;
    struct HirType *type;
    struct list_head node;
};

struct HirFieldInfo *hir_type_field(struct HirModule *ctx, struct HirType *type, u64 size, u64 offset, bool IsBitField,
                                    bool IsUnnamedBitField);

struct BitFieldInfo {
    u64 size;
    u64 offset;
    struct HirType *type;
    struct HirType *storage;
};

struct BitFieldInfo *hir_type_bitfield(struct HirModule *ctx, struct HirType *type, size_t index);

struct HirRecordType {
    union {
        struct HirType;
        struct HirType type;
    };

    bool IsUnion;
    struct list_head fields;
};

struct HirType *hir_type_struct(struct HirModule *ctx, u64 size, u64 alignment);

struct HirType *hir_type_union(struct HirModule *ctx, u64 size, u64 alignment);

static inline bool hir_type_is_record(struct HirType *type)
{
    return type->kind == HIR_TYPE_RECORD;
}

struct HirVectorType {
    union {
        struct HirType;
        struct HirType type;
    };

    u32 count;
    struct HirType *elem;
};

struct HirType *hir_type_vector(struct HirModule *ctx, struct HirType *elem, u32 count);

static inline bool hir_type_is_vector(struct HirType *type)
{
    return type->kind == HIR_TYPE_VECTOR;
}

struct HirFunctionType {
    union {
        struct HirType;
        struct HirType type;
    };

    bool variadic;
    struct HirType *result;
    size_t count;
    struct HirType *params[];
};

struct HirType *hir_type_function(struct HirModule *ctx, struct HirType *result, struct HirType *params[], size_t count,
                                  bool variadic);

static inline bool hir_type_is_function(struct HirType *type)
{
    return type->kind == HIR_TYPE_FUNCTION;
}

static inline bool hir_type_is_aggregate(struct HirType *type)
{
    return hir_type_is_array(type) || hir_type_is_record(type);
}

static inline bool hir_type_is_scalar(struct HirType *type)
{
    return !hir_type_is_complex(type) && !hir_type_is_aggregate(type);
}

struct MirType *hir_type_convert(struct HirModule *ctx, struct HirType *type);

struct HirValue {
    struct HirType *type;
    struct MirValue *real;
    struct MirValue *imag;
};

struct HirValue *hir_value(struct MirModule *ctx, struct MirValue *value, struct HirType *type);

struct HirValue *hir_emit_zero(struct HirModule *ctx, struct HirType *type);

struct HirValue *hir_emit_undef(struct HirModule *ctx, struct HirType *type);

struct HirValue *hir_emit_poison(struct HirModule *ctx, struct HirType *type);

struct HirValue *hir_emit_bool(struct HirModule *ctx, bool value);

struct HirValue *hir_emit_pointer(struct HirModule *ctx, struct HirType *type, struct mpi value);

struct HirValue *hir_emit_integer(struct HirModule *ctx, struct HirType *type, struct mpi value);

struct HirValue *hir_emit_float(struct HirModule *ctx, struct HirType *type, struct mpf value);

struct HirValue *hir_emit_complex(struct HirModule *ctx, struct HirValue *real, struct HirValue *imag);

struct HirValue *hir_emit_array(struct HirModule *ctx, struct HirType *type, struct HirValue *elems[], size_t count);

struct HirValue *hir_emit_union(struct HirModule *ctx, struct HirType *type, struct HirValue *value);

struct HirValue *hir_emit_struct(struct HirModule *ctx, struct HirType *type, struct HirValue *fields[]);

struct HirValue *hir_emit_vector(struct HirModule *ctx, struct HirType *type, struct HirValue *elems[]);

struct HirGlobal {
    struct HirType *type;
    struct MirGlobal *global;
};

struct HirValue *hir_emit_global(struct HirModule *ctx, struct HirGlobal *global, s64 offset);

struct HirGlobal *hir_module_global(struct HirModule *ctx, const char *name, struct HirType *type,
                                    struct HirValue *init, enum MirLinkageKind linkage, bool constant, bool mangling);

struct HirFunction {
    struct HirValue *result;
    struct MirBlock *bb_return;
    struct MirFunction *function;
    struct FunctionInfo *abi;
    struct HirFunctionType *type;
};

struct HirValue *hir_emit_function(struct HirModule *ctx, struct HirFunction *function);

struct HirFunction *hir_module_function(struct HirModule *ctx, struct HirFunctionType *type, const char *name,
                                        enum MirLinkageKind linkage, bool always_inline, bool mangling);

struct HirBuilder {
    struct MirBuilder builder;
    struct HirFunction *function;
};

void hir_builder_init(struct HirBuilder *ctx, struct HirModule *module, struct HirFunction *function);

void hir_builder_dispose(struct HirBuilder *ctx);

struct HirValue **hir_function_params(struct HirBuilder *ctx);

struct HirValue *hir_function_result(struct HirBuilder *ctx);

struct MirBlock *hir_block_new(struct HirBuilder *ctx);

void hir_builder_append(struct HirBuilder *ctx, struct MirBlock *block);

struct MirInst *hir_value_inst(struct HirValue *value);

void hir_set_ordering(struct MirInst *inst, enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_acos(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_asin(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_atan2(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_atan(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_abs(struct HirBuilder *ctx, struct HirValue *value, bool poison);

struct HirValue *hir_emit_alloca(struct HirBuilder *ctx, struct HirType *type);

struct HirValue *hir_emit_alloca_dynamic(struct HirBuilder *ctx, struct HirType *type, struct HirValue *count,
                                         u64 alignment);

struct MirInst *hir_emit_assume_aligned(struct HirBuilder *ctx, struct HirValue *addr, struct mpi alignment,
                                        struct HirValue *offset);

struct MirInst *hir_emit_assume(struct HirBuilder *ctx, struct HirValue *cond);

struct MirInst *hir_emit_assume_separate_storage(struct HirBuilder *ctx, struct HirValue *addr1,
                                                 struct HirValue *addr2);

struct MirInst *hir_emit_atomic_clear(struct HirBuilder *ctx, struct HirValue *addr, enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_cmpxchg(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *expected,
                                         struct HirValue *desired, enum MirAtomicOrdering success_ordering,
                                         enum MirAtomicOrdering failure_ordering, struct HirValue **success);

struct HirValue *hir_emit_atomic_cmpxchg_weak(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *expected,
                                              struct HirValue *desired, enum MirAtomicOrdering success_ordering,
                                              enum MirAtomicOrdering failure_ordering, struct HirValue **success);

struct MirInst *hir_emit_fence(struct HirBuilder *ctx, enum MirAtomicOrdering ordering);

struct MirInst *hir_emit_fence_singlethread(struct HirBuilder *ctx, enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_fetch_add(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_fetch_sub(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_fetch_and(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_fetch_xor(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_fetch_or(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                          enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_fetch_nand(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                            enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_fetch_max(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_fetch_min(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_fetch_fmaximum(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                                enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_fetch_fminimum(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                                enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_fetch_fmaximum_num(struct HirBuilder *ctx, struct HirValue *addr,
                                                    struct HirValue *value, enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_fetch_fminimum_num(struct HirBuilder *ctx, struct HirValue *addr,
                                                    struct HirValue *value, enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_fetch_uinc(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                            enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_fetch_udec(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                            enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_add_fetch(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_sub_fetch(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_and_fetch(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_xor_fetch(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_or_fetch(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                          enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_nand_fetch(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                            enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_max_fetch(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_min_fetch(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                           enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_test_and_set(struct HirBuilder *ctx, struct HirValue *addr,
                                              enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_atomic_xchg(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                      enum MirAtomicOrdering ordering);

struct HirValue *hir_emit_mul(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_div(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_rem(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_add(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_sub(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_and(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_xor(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_or(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_max(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_min(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_add_sat(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_sub_sat(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_add_overflow(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_sub_overflow(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_mul_overflow(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_clrsb(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_clz(struct HirBuilder *ctx, struct HirValue *value, bool is_zero_poison);

struct HirValue *hir_emit_ctz(struct HirBuilder *ctx, struct HirValue *value, bool is_zero_poison);

struct HirValue *hir_emit_ffs(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_parity(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_popcnt(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_bitrev(struct HirBuilder *ctx, struct HirValue *value);

struct MirInst *hir_emit_brif(struct HirBuilder *ctx, struct HirValue *cond, struct MirBlock *then_block,
                              struct MirBlock *else_block);

struct MirInst *hir_emit_br(struct HirBuilder *ctx, struct MirBlock *block);

struct HirValue *hir_emit_bswap(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_call(struct HirBuilder *ctx, struct HirValue *callee, struct HirValue *args[], bool hasLV[],
                               size_t count);

struct HirValue *hir_emit_canonicalize(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_bitcast(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type);

struct HirValue *hir_emit_int_to_ptr(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type);

struct HirValue *hir_emit_ptr_to_int(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type);

struct HirValue *hir_emit_ptr_to_bool(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_integral(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type);

struct HirValue *hir_emit_int_to_bool(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_int_to_float(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type);

struct HirValue *hir_emit_float_to_int(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type);

struct HirValue *hir_emit_float_to_bool(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_bool_to_int(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type);

struct HirValue *hir_emit_floating(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type);

struct HirValue *hir_emit_float_to_complex(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type);

struct HirValue *hir_emit_float_complex_to_real(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_float_complex_to_bool(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_float_complex(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type);

struct HirValue *hir_emit_float_complex_to_int_complex(struct HirBuilder *ctx, struct HirValue *value,
                                                       struct HirType *type);

struct HirValue *hir_emit_int_to_complex(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type);

struct HirValue *hir_emit_int_complex_to_real(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_int_complex_to_bool(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_int_complex(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type);

struct HirValue *hir_emit_int_complex_to_float_complex(struct HirBuilder *ctx, struct HirValue *value,
                                                       struct HirType *type);

struct HirValue *hir_emit_bool_to_float(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type);

struct HirValue *hir_emit_ceil(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_clmul(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_lt(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_le(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_gt(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_ge(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_eq(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_ne(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_ult(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_ule(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_ugt(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_uge(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_ueq(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_one(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_ord(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_uno(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_complex_create(struct HirBuilder *ctx, struct HirValue *real, struct HirValue *imag);

struct HirValue *hir_emit_complex_imag(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_complex_imag_ptr(struct HirBuilder *ctx, struct HirValue *addr);

struct HirValue *hir_emit_complex_real(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_complex_real_ptr(struct HirBuilder *ctx, struct HirValue *addr);

struct HirValue *hir_emit_fcopysign(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_cos(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_cosh(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_exp10(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_exp2(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_exp(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_extract_member(struct HirBuilder *ctx, struct HirValue *record, u32 index);

struct HirValue *hir_emit_fabs(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_fma(struct HirBuilder *ctx, struct HirValue *a, struct HirValue *b, struct HirValue *c);

struct HirValue *hir_emit_fmaxnum(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_fmaximumnum(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_fmaximum(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_fminnum(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_fminimumnum(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_fminimum(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_fmod(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_fmuladd(struct HirBuilder *ctx, struct HirValue *a, struct HirValue *b, struct HirValue *c);

struct HirValue *hir_emit_floor(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_frexp(struct HirBuilder *ctx, struct HirValue *value, struct HirValue *exp);

struct HirValue *hir_emit_fshl(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs,
                               struct HirValue *amount);

struct HirValue *hir_emit_fshr(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs,
                               struct HirValue *amount);

struct HirValue *hir_emit_get_bitfield(struct HirBuilder *ctx, struct HirValue *addr, struct BitFieldInfo *field);

struct HirValue *hir_emit_get_element(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *index);

struct HirValue *hir_emit_get_member(struct HirBuilder *ctx, struct HirValue *addr, size_t index);

struct HirValue *hir_emit_insert_member(struct HirBuilder *ctx, struct HirValue *record, struct HirValue *value,
                                        u32 index);

struct HirValue *hir_emit_is_constant(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_is_fp_class(struct HirBuilder *ctx, struct HirValue *value, u32 mask);

struct HirValue *hir_emit_llrint(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type);

struct HirValue *hir_emit_llround(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type);

struct HirValue *hir_emit_ldexp(struct HirBuilder *ctx, struct HirValue *value, struct HirValue *exp);

struct HirValue *hir_emit_load(struct HirBuilder *ctx, struct HirValue *addr);

struct HirValue *hir_emit_log10(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_log2(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_log(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_lrint(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type);

struct HirValue *hir_emit_lround(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type);

struct MirInst *hir_emit_memcpy_inline(struct HirBuilder *ctx, struct HirValue *dst, struct HirValue *src, u64 len);

struct MirInst *hir_emit_memcpy(struct HirBuilder *ctx, struct HirValue *dst, struct HirValue *src,
                                struct HirValue *len);

struct MirInst *hir_emit_memmove(struct HirBuilder *ctx, struct HirValue *dst, struct HirValue *src,
                                 struct HirValue *len);

struct MirInst *hir_emit_memset_inline(struct HirBuilder *ctx, struct HirValue *dst, struct HirValue *val, u64 len);

struct MirInst *hir_emit_memset(struct HirBuilder *ctx, struct HirValue *dst, struct HirValue *val,
                                struct HirValue *len);

struct HirValue *hir_emit_modf(struct HirBuilder *ctx, struct HirValue *value, struct HirValue *iptr);

struct HirValue *hir_emit_nearbyint(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_object_size(struct HirBuilder *ctx, struct HirValue *addr, bool min, bool dynamic);

struct HirValue *hir_emit_pdep(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_pext(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_phi(struct HirBuilder *ctx, struct HirType *type);

void hir_phi_add_incoming(struct HirBuilder *ctx, struct HirValue *phi, struct MirBlock *block, struct HirValue *value);

struct HirValue *hir_emit_pow(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_powi(struct HirBuilder *ctx, struct HirValue *value, struct HirValue *exp);

struct HirValue *hir_emit_ptrmask(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *mask);

struct HirValue *hir_emit_ptr_stride(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *index);

struct HirValue *hir_emit_reduce_add(struct HirBuilder *ctx, struct HirValue *vec);

struct HirValue *hir_emit_reduce_fadd(struct HirBuilder *ctx, struct HirValue *start, struct HirValue *vec);

struct HirValue *hir_emit_reduce_mul(struct HirBuilder *ctx, struct HirValue *vec);

struct HirValue *hir_emit_reduce_and(struct HirBuilder *ctx, struct HirValue *vec);

struct HirValue *hir_emit_reduce_or(struct HirBuilder *ctx, struct HirValue *vec);

struct HirValue *hir_emit_reduce_xor(struct HirBuilder *ctx, struct HirValue *vec);

struct HirValue *hir_emit_reduce_max(struct HirBuilder *ctx, struct HirValue *vec);

struct HirValue *hir_emit_reduce_min(struct HirBuilder *ctx, struct HirValue *vec);

struct HirValue *hir_emit_reduce_fmaximum(struct HirBuilder *ctx, struct HirValue *vec);

struct HirValue *hir_emit_reduce_fminimum(struct HirBuilder *ctx, struct HirValue *vec);

struct MirInst *hir_emit_return(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_rint(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_rotate_left(struct HirBuilder *ctx, struct HirValue *value, struct HirValue *amount);

struct HirValue *hir_emit_rotate_right(struct HirBuilder *ctx, struct HirValue *value, struct HirValue *amount);

struct HirValue *hir_emit_roundeven(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_round(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_select(struct HirBuilder *ctx, struct HirValue *cond, struct HirValue *then_value,
                                 struct HirValue *else_value);

struct HirValue *hir_emit_set_bitfield(struct HirBuilder *ctx, struct HirValue *addr, struct HirValue *value,
                                       struct BitFieldInfo *field);

struct HirValue *hir_emit_shl(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_shr(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs);

struct HirValue *hir_emit_sincos(struct HirBuilder *ctx, struct HirValue *value, struct HirValue **cos);

struct HirValue *hir_emit_sincospi(struct HirBuilder *ctx, struct HirValue *value, struct HirValue **cos);

struct HirValue *hir_emit_sin(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_sinh(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_sqrt(struct HirBuilder *ctx, struct HirValue *value);

struct MirInst *hir_emit_store(struct HirBuilder *ctx, struct HirValue *dst, struct HirValue *src);

struct MirInst *hir_emit_switch(struct HirBuilder *ctx, struct HirValue *cond, struct MirBlock *else_block);

void hir_switch_add_case(struct HirBuilder *ctx, struct SwitchInst *inst, struct mpi value, struct MirBlock *block);

struct HirValue *hir_emit_tan(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_tanh(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_trunc(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_minus(struct HirBuilder *ctx, struct HirValue *value);

struct HirValue *hir_emit_not(struct HirBuilder *ctx, struct HirValue *value);

struct MirInst *hir_emit_unreachable(struct HirBuilder *ctx);

struct HirValue *hir_emit_va_arg(struct HirBuilder *ctx, struct HirValue *addr, struct HirType *type);

struct MirInst *hir_emit_va_copy(struct HirBuilder *ctx, struct HirValue *dst, struct HirValue *src);

struct MirInst *hir_emit_va_end(struct HirBuilder *ctx, struct HirValue *addr);

struct MirInst *hir_emit_va_start(struct HirBuilder *ctx, struct HirValue *addr);

struct HirValue *hir_emit_vec_lt(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs,
                                 struct HirType *type);

struct HirValue *hir_emit_vec_le(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs,
                                 struct HirType *type);

struct HirValue *hir_emit_vec_gt(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs,
                                 struct HirType *type);

struct HirValue *hir_emit_vec_ge(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs,
                                 struct HirType *type);

struct HirValue *hir_emit_vec_eq(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs,
                                 struct HirType *type);

struct HirValue *hir_emit_vec_ne(struct HirBuilder *ctx, struct HirValue *lhs, struct HirValue *rhs,
                                 struct HirType *type);

struct HirValue *hir_emit_vec_extract(struct HirBuilder *ctx, struct HirValue *vec, struct HirValue *index);

struct HirValue *hir_emit_vec_insert(struct HirBuilder *ctx, struct HirValue *vec, struct HirValue *value,
                                     struct HirValue *index);

struct HirValue *hir_emit_vec_shuffle_dynamic(struct HirBuilder *ctx, struct HirValue *vec, struct HirValue *indices);

struct HirValue *hir_emit_vec_shuffle(struct HirBuilder *ctx, struct HirValue *vec1, struct HirValue *vec2,
                                      s32 indices[], u32 count);

struct HirValue *hir_emit_vec_splat(struct HirBuilder *ctx, struct HirValue *value, struct HirType *type);

struct HirValue *hir_emit_vec_ternary(struct HirBuilder *ctx, struct HirValue *cond, struct HirValue *lhs,
                                      struct HirValue *rhs);

static inline struct HirValue *hir_emit_mul_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    if (mpi_eq_imm_u(imm, 1))
        return lhs;

    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_mul(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_div_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    if (mpi_eq_imm_u(imm, 1))
        return lhs;

    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_div(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_rem_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_rem(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_add_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_add(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_sub_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_sub(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_and_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_and(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_xor_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_xor(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_or_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_or(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_max_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_max(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_min_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_min(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_add_sat_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_add_sat(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_sub_sat_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_sub_sat(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_add_overflow_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_add_overflow(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_sub_overflow_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_sub_overflow(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_mul_overflow_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_mul_overflow(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_clmul_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_clmul(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_lt_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_lt(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_le_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_le(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_gt_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_gt(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_ge_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_ge(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_eq_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_eq(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_ne_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_ne(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_ult_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_ult(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_ule_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_ule(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_ugt_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_ugt(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_uge_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_uge(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_ueq_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpf imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_float(module, lhs->type, imm);
    return hir_emit_ueq(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_one_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpf imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_float(module, lhs->type, imm);
    return hir_emit_one(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_ord_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpf imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_float(module, lhs->type, imm);
    return hir_emit_ord(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_uno_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpf imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_float(module, lhs->type, imm);
    return hir_emit_uno(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_fcopysign_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpf imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_float(module, lhs->type, imm);
    return hir_emit_fcopysign(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_fmaxnum_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpf imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_float(module, lhs->type, imm);
    return hir_emit_fmaxnum(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_fmaximumnum_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpf imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_float(module, lhs->type, imm);
    return hir_emit_fmaximumnum(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_fmaximum_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpf imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_float(module, lhs->type, imm);
    return hir_emit_fmaximum(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_fminnum_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpf imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_float(module, lhs->type, imm);
    return hir_emit_fminnum(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_fminimumnum_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpf imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_float(module, lhs->type, imm);
    return hir_emit_fminimumnum(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_fminimum_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpf imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_float(module, lhs->type, imm);
    return hir_emit_fminimum(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_fmod_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpf imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_float(module, lhs->type, imm);
    return hir_emit_fmod(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_pdep_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_pdep(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_pext_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_pext(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_rotate_left_imm(struct HirBuilder *ctx, struct HirValue *value, struct mpi imm)
{
    if (!mpi_usign(imm))
        return value;

    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *amount = hir_emit_integer(module, value->type, imm);
    return hir_emit_rotate_left(ctx, value, amount);
}

static inline struct HirValue *hir_emit_rotate_right_imm(struct HirBuilder *ctx, struct HirValue *value, struct mpi imm)
{
    if (!mpi_usign(imm))
        return value;

    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *amount = hir_emit_integer(module, value->type, imm);
    return hir_emit_rotate_right(ctx, value, amount);
}

static inline struct HirValue *hir_emit_shl_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_shl(ctx, lhs, rhs);
}

static inline struct HirValue *hir_emit_shr_imm(struct HirBuilder *ctx, struct HirValue *lhs, struct mpi imm)
{
    if (!mpi_usign(imm))
        return lhs;

    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue *rhs = hir_emit_integer(module, lhs->type, imm);
    return hir_emit_shr(ctx, lhs, rhs);
}

#endif
