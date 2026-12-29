#ifndef AST_TYPE_H
#define AST_TYPE_H

#include "ast.h"
#include "mps.h"

#define type_container_of(ptr, struct_type) container_of((ptr)->base, struct_type, type)

struct Type {
    enum TypeClass {
        ErrorType,
        AtomicType,
        AutoType,
        BitIntType,
        BuiltinType,
        ComplexType,
        ConstantArray,
        EnumType,
        ExtVectorType,
        FunctionProto,
        GNUVectorType,
        IncompleteArray,
        NullptrType,
        ParenType,
        PointerType,
        RecordType,
        TypedefType,
        TypeOfExprType,
        TypeOfType,
        VariableArray,
    } kind;
};

static inline enum TypeClass type_kind(struct Type *type)
{
    return type->kind;
}

bool IsScalarType(struct Type *type);

bool IsIntegerType(struct Type *type);

bool IsIntegralType(struct Type *type);

bool IsSignedInteger(struct Type *type);

bool IsSignedIntegerOrEnumerationType(struct ASTContext *ctx, struct Type *type);

bool IsUnsignedInteger(struct Type *type);

bool IsUnsignedIntegerOrEnumerationType(struct ASTContext *ctx, struct Type *type);

bool IsFloatingType(struct Type *type);

bool IsComplexIntegerType(struct Type *type);

bool IsComplexFloatingType(struct Type *type);

bool IsArithmeticType(struct Type *type);

bool IsPODType(struct ASTContext *ctx, struct Type *type);

bool IsObjectType(struct ASTContext *ctx, struct Type *type);

bool IsCompleteType(struct ASTContext *ctx, struct Type *type);

bool IsTriviallyRelocatableType(struct ASTContext *ctx, struct Type *type);

bool IsVariablyModifiedType(struct ASTContext *ctx, struct Type *type);

int GetIntegerTypeOrder(struct ASTContext *ctx, struct Type *a, struct Type *b);

int GetFloatingTypeOrder(struct ASTContext *ctx, struct Type *a, struct Type *b);

struct Type *type_canonicalize(struct Type *type);

static inline struct Type *type_canonical(struct Type *type)
{
    if (!type)
        return nullptr;

    switch (type->kind) {
    case AutoType:
    case ParenType:
    case TypedefType:
    case TypeOfExprType:
    case TypeOfType:
        return type_canonicalize(type);

    default:
        return type;
    }
}

struct Type *type_promotion(struct ASTContext *ctx, struct Type *type);

size_t type_bitsof(struct ASTContext *ctx, struct Type *type);

size_t type_sizeof(struct ASTContext *ctx, struct Type *type);

size_t type_alignof(struct ASTContext *ctx, struct Type *type);

struct mpf_type type_float_semantics(struct ASTContext *ctx, struct Type *type);

bool type_unqual_equals(struct ASTContext *ctx, struct Type *a, struct Type *b);

bool type_representable(struct ASTContext *ctx, struct Type *type, struct mps value);

struct mps type_normalize_integer(struct ASTContext *ctx, struct Type *type, struct mps value);

struct QualType {
    enum typequal {
        TQ_NONE = 0,
        TQ_SIGNED = 1 << 0,
        TQ_UNSIGNED = 1 << 1,
        TQ_INLINE = 1 << 2,
        TQ_NORETURN = 1 << 3,
        TQ_CONST = 1 << 4,
        TQ_RESTRICT = 1 << 5,
        TQ_VOLATILE = 1 << 6,
        TQ_AUTO = 1 << 7,
        TQ_EXTERN = 1 << 8,
        TQ_STATIC = 1 << 9,
        TQ_TYPEDEF = 1 << 10,
        TQ_REGISTER = 1 << 11,
        TQ_CONSTEXPR = 1 << 12,
        TQ_ATOMIC = 1 << 13,
    } quals;

    struct Type *base;
    struct list_head node;
};

void type_format(FFILE *ctx, va_list *arg);

struct QualType *CreateQualType(struct ASTContext *ctx, struct Type *type, enum typequal quals);

bool type_equals(struct ASTContext *ctx, struct QualType *a, struct QualType *b);

bool type_compatible(struct ASTContext *ctx, struct QualType *a, struct QualType *b);

struct QualType *type_composite(struct ASTContext *ctx, struct QualType *a, struct QualType *b);

struct QualType *type_dup(struct ASTContext *ctx, struct QualType *type);

struct QualType *type_decay(struct ASTContext *ctx, struct QualType *type);

struct QualType *type_unqual(struct ASTContext *ctx, struct QualType *type);

struct QualType *type_atomic_unqual(struct ASTContext *ctx, struct QualType *type);

struct QualType *type_desugar(struct ASTContext *ctx, struct QualType *type);

struct QualType *type_copyqual(struct ASTContext *ctx, struct Type *dst, struct QualType *src);

struct QualType *type_mergequal(struct ASTContext *ctx, struct QualType *dst, struct QualType *src);

struct QualType *UsualUnaryConversions(struct ASTContext *ctx, struct QualType *type);

struct QualType *ArithmeticConversions(struct ASTContext *ctx, struct QualType *a, struct QualType *b);

struct QualType *UsualArithmeticConversions(struct ASTContext *ctx, struct QualType *a, struct QualType *b);

struct ErrorType {
    union {
        struct Type;
        struct Type type;
    };
};

struct QualType *CreateErrorType(struct ASTContext *ctx);

static inline bool IsErrorType(struct Type *type)
{
    return type->kind == ErrorType;
}

struct ParenType {
    union {
        struct Type;
        struct Type type;
    };

    struct QualType *sub;
};

struct QualType *CreateParenType(struct ASTContext *ctx, struct QualType *sub);

static inline bool IsParenType(struct Type *type)
{
    return type->kind == ParenType;
}

struct AtomicType {
    union {
        struct Type;
        struct Type type;
    };

    struct QualType *value;
};

struct QualType *CreateAtomicType(struct ASTContext *ctx, struct QualType *value);

static inline bool IsAtomicType(struct Type *type)
{
    return type->kind == AtomicType;
}

struct AutoType {
    union {
        struct Type;
        struct Type type;
    };

    struct QualType *infer;
};

struct QualType *CreateAutoType(struct ASTContext *ctx, struct QualType *infer);

static inline bool IsAutoType(struct Type *type)
{
    return type->kind == AutoType;
}

struct BitIntType {
    union {
        struct Type;
        struct Type type;
    };

    bool is_unsigned;
    size_t bit_width;
};

struct QualType *CreateBitintType(struct ASTContext *ctx, size_t bit_width, bool is_unsigned);

static inline bool IsBitIntType(struct Type *type)
{
    return type->kind == BitIntType;
}

struct BuiltinType {
    union {
        struct Type;
        struct Type type;
    };

    enum BuiltinClass {
        Void,
        Bool,
        Char,
        SChar,
        Short,
        Int,
        Long,
        LongLong,
        UChar,
        UShort,
        UInt,
        ULong,
        ULongLong,
        Float,
        Double,
        LongDouble,
        Int128,
        UInt128,
        Float16,
        Float128,
        Nullptr,
    } class;
};

struct QualType *GetSizeType(struct ASTContext *ctx);

struct QualType *GetWCharType(struct ASTContext *ctx);

struct QualType *GetVaListType(struct ASTContext *ctx);

struct QualType *GetIntPtrType(struct ASTContext *ctx);

struct QualType *GetUIntPtrType(struct ASTContext *ctx);

struct QualType *GetPtrdiffType(struct ASTContext *ctx);

struct QualType *CreateBuiltinType(struct ASTContext *ctx, enum BuiltinClass class);

static inline bool IsBuiltinType(struct Type *type)
{
    return type->kind == BuiltinType;
}

static inline bool IsBuiltinClass(struct Type *type, enum BuiltinClass class)
{
    if (IsBuiltinType(type)) {
        auto builtin = container_of(type, struct BuiltinType, type);
        return builtin->class == class;
    }
    return false;
}

static inline bool IsVoidType(struct Type *type)
{
    type = type_canonical(type);
    return IsBuiltinClass(type, Void);
}

static inline bool IsBoolType(struct Type *type)
{
    type = type_canonical(type);
    return IsBuiltinClass(type, Bool);
}

static inline bool IsCharType(struct Type *type)
{
    type = type_canonical(type);
    return IsBuiltinClass(type, Char) || IsBuiltinClass(type, SChar) || IsBuiltinClass(type, UChar);
}

static inline bool IsNullptrType(struct Type *type)
{
    type = type_canonical(type);
    return IsBuiltinClass(type, Nullptr);
}

static inline struct QualType *GetVoidType(struct ASTContext *ctx)
{
    return CreateBuiltinType(ctx, Void);
}

static inline struct QualType *GetBoolType(struct ASTContext *ctx)
{
    return CreateBuiltinType(ctx, Bool);
}

static inline struct QualType *GetCharType(struct ASTContext *ctx)
{
    return CreateBuiltinType(ctx, Char);
}

static inline struct QualType *GetSCharType(struct ASTContext *ctx)
{
    return CreateBuiltinType(ctx, SChar);
}

static inline struct QualType *GetUCharType(struct ASTContext *ctx)
{
    return CreateBuiltinType(ctx, UChar);
}

static inline struct QualType *GetShortType(struct ASTContext *ctx)
{
    return CreateBuiltinType(ctx, Short);
}

static inline struct QualType *GetUShortType(struct ASTContext *ctx)
{
    return CreateBuiltinType(ctx, UShort);
}

static inline struct QualType *GetIntType(struct ASTContext *ctx)
{
    return CreateBuiltinType(ctx, Int);
}

static inline struct QualType *GetUIntType(struct ASTContext *ctx)
{
    return CreateBuiltinType(ctx, UInt);
}

static inline struct QualType *GetLongType(struct ASTContext *ctx)
{
    return CreateBuiltinType(ctx, Long);
}

static inline struct QualType *GetULongType(struct ASTContext *ctx)
{
    return CreateBuiltinType(ctx, ULong);
}

static inline struct QualType *GetLongLongType(struct ASTContext *ctx)
{
    return CreateBuiltinType(ctx, LongLong);
}

static inline struct QualType *GetULongLongType(struct ASTContext *ctx)
{
    return CreateBuiltinType(ctx, ULongLong);
}

static inline struct QualType *GetFloat16Type(struct ASTContext *ctx)
{
    return CreateBuiltinType(ctx, Float16);
}

static inline struct QualType *GetFloatType(struct ASTContext *ctx)
{
    return CreateBuiltinType(ctx, Float);
}

static inline struct QualType *GetDoubleType(struct ASTContext *ctx)
{
    return CreateBuiltinType(ctx, Double);
}

static inline struct QualType *GetLongDoubleType(struct ASTContext *ctx)
{
    return CreateBuiltinType(ctx, LongDouble);
}

static inline struct QualType *GetFloat128Type(struct ASTContext *ctx)
{
    return CreateBuiltinType(ctx, Float128);
}

static inline struct QualType *GetNullptrType(struct ASTContext *ctx)
{
    return CreateBuiltinType(ctx, Nullptr);
}

struct ComplexType {
    union {
        struct Type;
        struct Type type;
    };

    struct QualType *elem;
};

struct QualType *CreateComplexType(struct ASTContext *ctx, struct Type *elem);

static inline bool IsComplexType(struct Type *type)
{
    return type->kind == ComplexType;
}

struct VectorType {
    union {
        struct Type;
        struct Type type;
    };

    size_t count;
    struct QualType *elem;
};

struct Type *GetScalarType(struct Type *type);

struct QualType *CreateExtVectorType(struct ASTContext *ctx, struct Type *elem, size_t count);

struct QualType *CreateGNUVectorType(struct ASTContext *ctx, struct Type *elem, size_t count);

static inline bool IsExtVectorType(struct Type *type)
{
    return type->kind == ExtVectorType;
}

static inline bool IsGNUVectorType(struct Type *type)
{
    return type->kind == GNUVectorType;
}

static inline bool IsVectorType(struct Type *type)
{
    return IsExtVectorType(type) || IsGNUVectorType(type);
}

struct PointerType {
    union {
        struct Type;
        struct Type type;
    };

    struct QualType *pointee;
};

struct QualType *GetPointeeType(struct Type *type);

struct QualType *CreatePointerType(struct ASTContext *ctx, struct QualType *pointee);

static inline bool IsPointerType(struct Type *type)
{
    return type->kind == PointerType;
}

struct EnumType {
    union {
        struct Type;
        struct Type type;
    };

    struct EnumDecl *decl;
};

struct QualType *CreateEnumType(struct ASTContext *ctx, struct EnumDecl *decl);

static inline bool IsEnumType(struct Type *type)
{
    return type->kind == EnumType;
}

struct RecordType {
    union {
        struct Type;
        struct Type type;
    };

    struct RecordDecl *decl;
};

struct RecordDecl *type_record_decl(struct RecordType *type);

struct QualType *CreateRecordType(struct ASTContext *ctx, struct RecordDecl *decl);

static inline bool IsRecordType(struct Type *type)
{
    return type->kind == RecordType;
}

struct TypedefType {
    union {
        struct Type;
        struct Type type;
    };

    struct TypedefDecl *decl;
};

struct QualType *CreateTypedefType(struct ASTContext *ctx, struct TypedefDecl *decl);

static inline bool IsTypedefType(struct Type *type)
{
    return type->kind == TypedefType;
}

struct TypeOfType {
    union {
        struct Type;
        struct Type type;
    };

    bool is_unqual;
    struct QualType *operand;
};

struct QualType *CreateTypeOfType(struct ASTContext *ctx, struct QualType *operand, bool is_unqual);

static inline bool IsTypeOfType(struct Type *type)
{
    return type->kind == TypeOfType;
}

struct TypeOfExprType {
    union {
        struct Type;
        struct Type type;
    };

    bool is_unqual;
    struct Expr *expr;
};

struct QualType *CreateTypeOfExprType(struct ASTContext *ctx, struct Expr *expr, bool is_unqual);

static inline bool IsTypeOfExprType(struct Type *type)
{
    return type->kind == TypeOfExprType;
}

struct FunctionProtoType {
    union {
        struct Type;
        struct Type type;
    };

    bool is_vararg;
    size_t num_params;
    struct list_head params;
    struct QualType *return_ty;
};

struct QualType *proto_next(struct ASTContext *ctx, struct QualType *param, struct FunctionProtoType *proto_ty);

struct QualType *CreateFunctionProtoType(struct ASTContext *ctx, struct QualType *return_ty, struct list_head *params,
                                         bool is_vararg);

static inline bool IsFunctionProtoType(struct Type *type)
{
    return type->kind == FunctionProto;
}

struct IncompleteArrayType {
    union {
        struct Type;
        struct Type type;
    };

    enum typequal quals;
    struct QualType *elem;
};

struct QualType *GetElementType(struct ASTContext *ctx, struct QualType *type);

struct QualType *CreateIncompleteArrayType(struct ASTContext *ctx, struct QualType *elem, enum typequal quals);

static inline bool IsIncompleteArrayType(struct Type *type)
{
    return type->kind == IncompleteArray;
}

struct ConstantArrayType {
    union {
        struct IncompleteArrayType;
        struct IncompleteArrayType arr_ty;
    };

    size_t size;
};

struct QualType *CreateConstantArrayType(struct ASTContext *ctx, struct QualType *elem, size_t size,
                                         enum typequal quals);

static inline bool IsConstantArrayType(struct Type *type)
{
    return type->kind == ConstantArray;
}

struct VariableArrayType {
    union {
        struct IncompleteArrayType;
        struct IncompleteArrayType arr_ty;
    };

    struct Expr *size;
};

struct QualType *CreateVariableArrayType(struct ASTContext *ctx, struct QualType *elem, struct Expr *size,
                                         enum typequal quals);

static inline bool IsVariableArrayType(struct Type *type)
{
    return type->kind == VariableArray;
}

static inline bool IsArrayType(struct Type *type)
{
    return IsConstantArrayType(type) || IsVariableArrayType(type) || IsIncompleteArrayType(type);
}

static inline bool IsCharArrayType(struct Type *type)
{
    struct Type *canon = type_canonical(type);
    if (!IsConstantArrayType(canon) && !IsIncompleteArrayType(canon))
        return false;

    auto array = container_of(canon, struct IncompleteArrayType, type);
    return IsCharType(array->elem->base);
}

static inline bool IsAggregateType(struct Type *type)
{
    return IsArrayType(type) || IsRecordType(type);
}

#endif
