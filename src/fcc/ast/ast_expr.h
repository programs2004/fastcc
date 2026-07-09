#ifndef AST_EXPR_H
#define AST_EXPR_H

#include "ast_decl.h"
#include "ast_stmt.h"
#include "mps.h"

struct Expr {
    enum ExprClass {
        ArraySubscriptExpr,
        BinaryConditionalExpr,
        BinaryExpr,
        BoolLiteralExpr,
        CallExpr,
        CharacterLiteral,
        CompoundAssignExpr,
        CompoundLiteralExpr,
        ConditionalExpr,
        ConstantExpr,
        CStyleCastExpr,
        DeclRefExpr,
        DesignatedInitExpr,
        FloatingLiteral,
        GenericSelectionExpr,
        ImplicitCastExpr,
        ImplicitValueInitExpr,
        InitListExpr,
        IntegerLiteral,
        MemberExpr,
        NullptrLiteralExpr,
        OffsetOfExpr,
        ParenExpr,
        PredefinedExpr,
        RecoveryExpr,
        StmtExpr,
        StringLiteral,
        UnaryExpr,
        UnaryExprOrTypeTraitExpr,
        VaArgExpr,
    } kind;

    bool is_lvalue;
    bool is_bitfield;
    bool is_register;
    struct QualType *type;

    struct SrcLoc Loc;
    struct list_head node;
};

inline static bool IsLValueExpr(struct Expr *expr)
{
    return expr->is_lvalue;
}

inline static bool IsBitfieldExpr(struct Expr *expr)
{
    return expr->is_bitfield;
}

inline static bool IsRegisterExpr(struct Expr *expr)
{
    return expr->is_register;
}

void expr_format(FFILE *ctx, va_list *arg);

struct Expr *expr_unsugar(struct Expr *expr);

struct Expr *expr_dup(struct ASTContext *ctx, struct Expr *expr);

size_t expr_object_size(struct ASTContext *ctx, struct Expr *expr);

bool IsArrayExpr(struct ASTContext *ctx, struct Expr *expr);

bool IsScalarExpr(struct ASTContext *ctx, struct Expr *expr);

bool IsIntegerExpr(struct ASTContext *ctx, struct Expr *expr);

bool IsPointerExpr(struct ASTContext *ctx, struct Expr *expr);

bool IsExprDiscardsQualifiers(struct ASTContext *ctx, struct QualType *dst, struct QualType *src);

struct Expr *FunctionArrayConversion(struct ASTContext *ctx, struct Expr *expr);

struct Expr *LValueConversion(struct ASTContext *ctx, struct Expr *expr);

struct Expr *FunctionArrayLValueConversion(struct ASTContext *ctx, struct Expr *expr);

struct Expr *TryImplicitConversion(struct ASTContext *ctx, struct Expr *expr, struct QualType *type);

struct RecoveryExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct list_head Subs;
};

struct Expr *CreateRecoveryExpr(struct ASTContext *ctx, struct SrcLoc Loc, size_t count, ...);

struct BoolLiteral {
    union {
        struct Expr;
        struct Expr expr;
    };

    bool val;
};

struct Expr *CreateBoolLiteral(struct ASTContext *ctx, struct SrcLoc Loc, bool val);

struct CharacterLiteral {
    union {
        struct Expr;
        struct Expr expr;
    };

    char val;
};

struct Expr *CreateCharacterLiteral(struct ASTContext *ctx, struct SrcLoc Loc, char val);

struct NullptrLiteral {
    union {
        struct Expr;
        struct Expr expr;
    };
};

struct Expr *CreateNullptrLiteral(struct ASTContext *ctx, struct SrcLoc Loc);

struct FloatingLiteral {
    union {
        struct Expr;
        struct Expr expr;
    };

    f64 val;
};

struct Expr *CreateFloatingLiteral(struct ASTContext *ctx, struct SrcLoc Loc, f64 val, struct QualType *type);

struct IntegerLiteral {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct mps val;
};

struct Expr *CreateIntegerLiteral(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type, struct mps val);

struct StringLiteral {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct sv val;
};

struct Expr *CreateStringLiteral(struct ASTContext *ctx, struct SrcLoc Loc, struct sv val);

struct PredefinedExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct sv val;
};

struct Expr *CreatePredefinedExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct sv val);

struct DeclRefExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct ValueDecl *decl;
};

struct Expr *CreateDeclRefExpr(struct ASTContext *ctx, struct FunctionDecl *fn_decl, struct SrcLoc Loc,
                               struct ValueDecl *decl);

struct ConstantExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct Expr *Sub;
    struct APValue *value;
};

struct Expr *CreateConstantExpr(struct ASTContext *ctx, struct Expr *Sub);

struct ParenExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct Expr *Sub;
};

struct Expr *CreateParenExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *Sub);

struct StmtExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct CompoundStmt *Sub;
};

struct Expr *CreateStmtExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct CompoundStmt *Sub);

struct UnaryExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct Expr *Sub;

    enum UnaryClass {
        UE_PostInc,
        UE_PostDec,
        UE_PreInc,
        UE_PreDec,
        UE_AddrOf,
        UE_Deref,
        UE_Plus,
        UE_Minus,
        UE_Not,
        UE_LNot,
    } opcode;
};

struct Expr *CreateUnaryExpr(struct ASTContext *ctx, enum UnaryClass opcode, struct SrcLoc Loc, struct Expr *Sub);

struct BinaryExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct Expr *LHS;
    struct Expr *RHS;

    enum BinaryClass {
        BE_Mul,
        BE_Div,
        BE_Rem,
        BE_Add,
        BE_Sub,
        BE_Shl,
        BE_Shr,
        BE_LT,
        BE_GT,
        BE_LE,
        BE_GE,
        BE_EQ,
        BE_NE,
        BE_And,
        BE_Xor,
        BE_Or,
        BE_LAnd,
        BE_LOr,
        BE_Comma,
        BE_Assign,
        BE_MulAssign,
        BE_DivAssign,
        BE_RemAssign,
        BE_AddAssign,
        BE_SubAssign,
        BE_ShlAssign,
        BE_ShrAssign,
        BE_AndAssign,
        BE_XorAssign,
        BE_OrAssign,
    } opcode;
};

struct Expr *CreateBinaryExpr(struct ASTContext *ctx, enum BinaryClass opcode, struct SrcLoc Loc, struct Expr *LHS,
                              struct Expr *RHS);

struct CompoundAssignExpr {
    union {
        struct BinaryExpr;
        struct BinaryExpr binop;
    };

    struct QualType *ComputeLHSTy;
    struct QualType *ComputeResultTy;
};

struct Expr *CreateCompoundAssignExpr(struct ASTContext *ctx, enum BinaryClass opcode, struct SrcLoc Loc,
                                      struct Expr *LHS, struct Expr *RHS);

struct ConditionalExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct Expr *Cond;
    struct Expr *LHS;
    struct Expr *RHS;
};

struct Expr *CreateConditionalExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *Cond, struct Expr *LHS,
                                   struct Expr *RHS);

struct Expr *CreateBinaryConditionalExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *LHS, struct Expr *RHS);

struct Assoc {
    bool is_selected;
    struct QualType *type;
    struct Expr *expr;
    struct list_head node;
};

struct Assoc *CreateAssoc(struct ASTContext *ctx, struct QualType *type, struct Expr *expr);

static inline struct Assoc *CreateDefaultAssoc(struct ASTContext *ctx, struct Expr *expr)
{
    return CreateAssoc(ctx, nullptr, expr);
}

struct GenericExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct Expr *cond;
    struct Expr *selected;
    struct list_head assocs;
};

struct Expr *CreateGenericExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *cond, struct list_head *assocs);

struct ImplicitValueInitExpr {
    union {
        struct Expr;
        struct Expr expr;
    };
};

struct Expr *CreateImplicitValueInitExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type);

struct Designator {
    enum DesignatorKind {
        DesignatorField,
        DesignatorArray,
        DesignatorArrayRange,
    } kind;

    struct SrcLoc Loc;
    struct list_head node;
};

struct FieldDesignator {
    union {
        struct Designator;
        struct Designator designator;
    };

    struct sv field;
};

struct Designator *CreateFieldDesignator(struct ASTContext *ctx, struct SrcLoc Loc, struct sv field);

struct ArrayDesignator {
    union {
        struct Designator;
        struct Designator designator;
    };

    struct Expr *index;
};

struct Designator *CreateArrayDesignator(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *index);

struct ArrayRangeDesignator {
    union {
        struct Designator;
        struct Designator designator;
    };

    struct Expr *start;
    struct Expr *end;
};

struct Designator *CreateArrayRangeDesignator(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *start,
                                              struct Expr *end);

struct DesignatedInitExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct Expr *init;
    struct list_head designators;
};

struct Expr *CreateDesignatedInitExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *init,
                                      struct list_head *designators);

struct InitListExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct list_head inits;
    struct FieldDecl *field;
};

struct Expr *CreateInitListExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct list_head *inits);

struct Expr *CompleteInitListExpr(struct ASTContext *ctx, struct InitListExpr *init, struct QualType *type);

struct CompoundLiteralExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct InitListExpr *init;
};

struct Expr *CreateCompoundLiteralExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type,
                                       struct Expr *init);

struct MemberExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    bool is_arrow;
    struct Expr *base;
    struct FieldDecl *member;
};

struct Expr *CreateMemberExpr(struct ASTContext *ctx, struct SrcLoc Loc, bool is_arrow, struct Expr *base,
                              struct sv member_name);

struct VaArgExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct Expr *ap;
};

struct Expr *CreateVaArgExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *ap, struct QualType *result_ty);

struct CastExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct Expr *Sub;

    enum CastKind {
        CE_NoOp,
        CE_LValueToRValue,
        CE_ArrayToPointerDecay,
        CE_FunctionToPointerDecay,
        CE_ToVoid,
        CE_IntegralCast,
        CE_IntegralToFloating,
        CE_FloatingToIntegral,
        CE_FloatingCast,
        CE_IntegralToBoolean,
        CE_FloatingToBoolean,
        CE_PointerToBoolean,
        CE_NullToPointer,
        CE_BitCast,
        CE_IntegralToPointer,
        CE_PointerToIntegral,
    } cast_kind;
};

struct Expr *CreateCastExpr(struct ASTContext *ctx, struct SrcLoc Loc, enum CastKind kind, struct QualType *type,
                            struct Expr *Sub);

struct Expr *CreateImplicitCastExpr(struct ASTContext *ctx, enum CastKind kind, struct QualType *type,
                                    struct Expr *Sub);

struct ArraySubscriptExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct Expr *LHS;
    struct Expr *RHS;
};

struct Expr *CreateArraySubscriptExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *LHS, struct Expr *RHS);

struct CallExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct Expr *callee;
    struct list_head args;
};

struct Expr *CreateCallExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee, struct list_head *args);

struct FunctionDecl *call_function_definition(struct CallExpr *expr);

struct UnaryExprOrTypeTraitExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    bool is_sizeof;
    struct Expr *SubExpr;
    struct QualType *SubType;
};

struct Expr *CreateUnaryExprOrTypeTraitExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *SubExpr,
                                            struct QualType *SubType, bool is_sizeof);

struct OffsetOfNode {
    struct Expr *index;
    struct FieldDecl *field;
    struct list_head node;
};

struct OffsetOfNode *CreateOffsetOfNode(struct ASTContext *ctx, struct Expr *index, struct FieldDecl *field);

struct OffsetOfExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct QualType *base;
    struct list_head nodes;
};

struct Expr *CreateOffsetOfExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *base,
                                struct list_head *nodes);

struct APValue {
    enum APValueKind {
        APV_Invalid,
        APV_Int,
        APV_Float,
        APV_String,
        APV_Array,
        APV_Struct,
        APV_Union,
        APV_LValue,
    } kind;
    struct list_head node;
};

static inline bool IsAPInvalid(struct APValue *value)
{
    return value->kind == APV_Invalid;
}

struct APValue *CreateAPInvalid(struct ASTContext *ctx);

bool IsAPZero(struct APValue *value);

bool IsAPConst(struct APValue *value);

struct APValue *EvalExpr(struct ASTContext *ctx, struct Expr *expr);

struct APInt {
    union {
        struct APValue;
        struct APValue base;
    };

    struct mps value;
};

static inline bool IsAPInt(struct APValue *value)
{
    return value->kind == APV_Int;
}

struct APValue *CreateAPInt(struct ASTContext *ctx, struct mps value);

struct APInt *EvalIntegerExpr(struct ASTContext *ctx, struct Expr *expr);

bool IntegerValueEquals(struct APInt *a, struct APInt *b);

struct APFloat {
    union {
        struct APValue;
        struct APValue base;
    };

    f64 val;
};

static inline bool IsAPFloat(struct APValue *value)
{
    return value->kind == APV_Float;
}

struct APValue *CreateAPFloat(struct ASTContext *ctx, f64 val);

struct APString {
    union {
        struct APValue;
        struct APValue base;
    };

    struct sv val;
};

static inline bool IsAPString(struct APValue *value)
{
    return value->kind == APV_String;
}

struct APValue *CreateAPString(struct ASTContext *ctx, struct sv val);

struct APArray {
    union {
        struct APValue;
        struct APValue base;
    };

    struct list_head elems;
};

static inline bool IsAPArray(struct APValue *value)
{
    return value->kind == APV_Array;
}

struct APValue *CreateAPArray(struct ASTContext *ctx);

struct APStruct {
    union {
        struct APValue;
        struct APValue base;
    };

    struct list_head fields;
};

static inline bool IsAPStruct(struct APValue *value)
{
    return value->kind == APV_Struct;
}

struct APValue *CreateAPStruct(struct ASTContext *ctx);

struct APUnion {
    union {
        struct APValue;
        struct APValue base;
    };

    struct APValue *value;
    struct FieldDecl *field;
};

static inline bool IsAPUnion(struct APValue *value)
{
    return value->kind == APV_Union;
}

struct APValue *CreateAPUnion(struct ASTContext *ctx, struct FieldDecl *field, struct APValue *value);

struct APLValue {
    union {
        struct APValue;
        struct APValue base;
    };

    struct ValueDecl *symbol;
};

static inline bool IsAPLValue(struct APValue *value)
{
    return value->kind == APV_LValue;
}

struct APValue *CreateAPLValue(struct ASTContext *ctx, struct ValueDecl *symbol);

#endif
