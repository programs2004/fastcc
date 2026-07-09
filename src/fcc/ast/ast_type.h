#ifndef AST_TYPE_H
#define AST_TYPE_H

#include "ast.h"
#include "mps.h"

#define type_container_of(ptr, struct_type) container_of((ptr)->base, struct_type, type)

struct Type {
    enum TypeClass {
        AutoType,
        BitIntType,
        BuiltinType,
        ErrorType,
        ConstantArray,
        VariableArray,
        IncompleteArray,
        EnumType,
        FunctionProto,
        NullptrType,
        ParenType,
        PointerType,
        RecordType,
        TypedefType,
        TypeOfType,
        TypeOfExprType,
    } kind;
};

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
    } quals;

    struct Type *base;
    struct list_head node;
};

static inline enum TypeClass type_kind(struct QualType *type)
{
    return type->base->kind;
}

struct QualType *CreateQualType(struct ASTContext *ctx, struct Type *base, enum typequal quals);

bool IsScalarType(struct QualType *type);

bool IsIntegerType(struct QualType *type);

bool IsSignedInteger(struct QualType *type);

bool IsSignedIntegerOrEnumerationType(struct ASTContext *ctx, struct QualType *type);

bool IsUnsignedInteger(struct QualType *type);

bool IsUnsignedIntegerOrEnumerationType(struct ASTContext *ctx, struct QualType *type);

bool IsFloatingType(struct QualType *type);

bool IsArithmeticType(struct QualType *type);

bool IsObjectType(struct ASTContext *ctx, struct QualType *type);

bool IsCompleteType(struct ASTContext *ctx, struct QualType *type);

bool IsVariablyModifiedType(struct ASTContext *ctx, struct QualType *type);

bool IsHomogeneousType(struct ASTContext *ctx, struct QualType *type, struct QualType **member, size_t *num_members);

void type_format(FFILE *ctx, va_list *arg);

size_t type_bitsof(struct ASTContext *ctx, struct QualType *type);

size_t type_sizeof(struct ASTContext *ctx, struct QualType *type);

size_t type_alignof(struct ASTContext *ctx, struct QualType *type);

bool type_equals(struct ASTContext *ctx, struct QualType *a, struct QualType *b);

bool type_unqual_equals(struct ASTContext *ctx, struct QualType *a, struct QualType *b);

bool type_compatible(struct ASTContext *ctx, struct QualType *a, struct QualType *b);

bool type_representable(struct ASTContext *ctx, struct QualType *type, struct mps value);

struct QualType *type_dup(struct ASTContext *ctx, struct QualType *type);

struct QualType *type_decay(struct ASTContext *ctx, struct QualType *type);

struct QualType *type_unqual(struct ASTContext *ctx, struct QualType *type);

struct QualType *type_canonical(struct ASTContext *ctx, struct QualType *type);

struct QualType *type_copyqual(struct ASTContext *ctx, struct QualType *dst, struct QualType *src);

struct QualType *type_mergequal(struct ASTContext *ctx, struct QualType *dst, struct QualType *src);

struct QualType *UsualUnaryConversions(struct ASTContext *ctx, struct QualType *type);

struct QualType *UsualArithmeticConversions(struct ASTContext *ctx, struct QualType *a, struct QualType *b);

struct ErrorType {
    union {
        struct Type;
        struct Type type;
    };
};

struct QualType *CreateErrorType(struct ASTContext *ctx);

static inline bool IsErrorType(struct QualType *type)
{
    return type_kind(type) == ErrorType;
}

struct ParenType {
    union {
        struct Type;
        struct Type type;
    };

    struct QualType *sub;
};

struct QualType *CreateParenType(struct ASTContext *ctx, struct QualType *sub);

static inline bool IsParenType(struct QualType *type)
{
    return type_kind(type) == ParenType;
}

struct AutoType {
    union {
        struct Type;
        struct Type type;
    };

    struct QualType *infer;
};

struct QualType *CreateAutoType(struct ASTContext *ctx, struct QualType *infer);

static inline bool IsAutoType(struct QualType *type)
{
    return type_kind(type) == AutoType;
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

static inline bool IsBitIntType(struct QualType *type)
{
    return type_kind(type) == BitIntType;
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
        Nullptr,
    } bkind;
};

struct QualType *GetSizeType(struct ASTContext *ctx);

struct QualType *GetVaListType(struct ASTContext *ctx);

struct QualType *GetIntPtrType(struct ASTContext *ctx);

struct QualType *GetUIntPtrType(struct ASTContext *ctx);

struct QualType *GetPtrdiffType(struct ASTContext *ctx);

struct QualType *CreateBuiltinType(struct ASTContext *ctx, enum BuiltinClass bkind);

static inline bool IsBuiltinType(struct QualType *type)
{
    return type_kind(type) == BuiltinType;
}

static inline bool IsBuiltinClass(struct QualType *type, enum BuiltinClass bkind)
{
    if (IsBuiltinType(type)) {
        auto builtin = type_container_of(type, struct BuiltinType);
        return builtin->bkind == bkind;
    }
    return false;
}

static inline bool IsVoidType(struct QualType *type)
{
    return IsBuiltinClass(type, Void);
}

static inline bool IsBoolType(struct QualType *type)
{
    return IsBuiltinClass(type, Bool);
}

static inline bool IsNullptrType(struct QualType *type)
{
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

static inline struct QualType *GetNullptrType(struct ASTContext *ctx)
{
    return CreateBuiltinType(ctx, Nullptr);
}

struct PointerType {
    union {
        struct Type;
        struct Type type;
    };

    struct QualType *pointee;
};

struct QualType *GetPointeeType(struct ASTContext *ctx, struct QualType *ptr_ty);

struct QualType *CreatePointerType(struct ASTContext *ctx, struct QualType *pointee);

static inline bool IsPointerType(struct QualType *type)
{
    return type_kind(type) == PointerType;
}

struct EnumType {
    union {
        struct Type;
        struct Type type;
    };

    struct EnumDecl *decl;
};

struct QualType *CreateEnumType(struct ASTContext *ctx, struct EnumDecl *decl);

static inline bool IsEnumType(struct QualType *type)
{
    return type_kind(type) == EnumType;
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

static inline bool IsRecordType(struct QualType *type)
{
    return type_kind(type) == RecordType;
}

struct TypedefType {
    union {
        struct Type;
        struct Type type;
    };

    struct TypedefDecl *decl;
};

struct QualType *CreateTypedefType(struct ASTContext *ctx, struct TypedefDecl *decl);

static inline bool IsTypedefType(struct QualType *type)
{
    return type_kind(type) == TypedefType;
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

static inline bool IsTypeOfType(struct QualType *type)
{
    return type_kind(type) == TypeOfType;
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

static inline bool IsTypeOfExprType(struct QualType *type)
{
    return type_kind(type) == TypeOfExprType;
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

static inline bool IsFunctionProtoType(struct QualType *type)
{
    return type_kind(type) == FunctionProto;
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

static inline bool IsIncompleteArrayType(struct QualType *type)
{
    return type_kind(type) == IncompleteArray;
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

static inline bool IsConstantArrayType(struct QualType *type)
{
    return type_kind(type) == ConstantArray;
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

static inline bool IsVariableArrayType(struct QualType *type)
{
    return type_kind(type) == VariableArray;
}

static inline bool IsArrayType(struct QualType *type)
{
    return IsConstantArrayType(type) || IsVariableArrayType(type) || IsIncompleteArrayType(type);
}

static inline bool IsAggregateType(struct QualType *type)
{
    return IsArrayType(type) || IsRecordType(type);
}

#endif
