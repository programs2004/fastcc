#ifndef AST_EXPR_H
#define AST_EXPR_H

#include "ast_decl.h"
#include "ast_stmt.h"
#include "ast_type.h"
#include "mpf.h"
#include "mps.h"

struct Expr {
    enum ExprClass {
        ArraySubscriptExpr,
        AtomicExpr,
        BinaryConditionalExpr,
        BinaryExpr,
        BoolLiteralExpr,
        CallExpr,
        CharacterLiteral,
        CompoundAssignExpr,
        CompoundLiteralExpr,
        ConditionalExpr,
        ConstantExpr,
        ConvertVectorExpr,
        CStyleCastExpr,
        DeclRefExpr,
        DesignatedInitExpr,
        FloatingLiteral,
        GenericSelectionExpr,
        ImplicitCastExpr,
        ImplicitValueInitExpr,
        InitListExpr,
        IntegerLiteral,
        MaterializeTemporaryExpr,
        MemberExpr,
        NullptrLiteralExpr,
        OffsetOfExpr,
        ParenExpr,
        PredefinedExpr,
        RecoveryExpr,
        ShuffleVectorExpr,
        StmtExpr,
        StringLiteral,
        UnaryExpr,
        UnaryExprOrTypeTraitExpr,
        VaArgExpr,
    } kind;

    bool IsLValue;
    bool IsXValue;
    bool IsBitField;
    bool IsRegister;
    bool IsVectorElement;

    struct SrcLoc Loc;
    struct QualType *type;
    struct list_head node;
};

inline static bool IsLValueExpr(struct Expr *expr)
{
    return expr->IsLValue;
}

inline static bool IsXValueExpr(struct Expr *expr)
{
    return expr->IsXValue;
}

inline static bool IsGLValueExpr(struct Expr *expr)
{
    return IsLValueExpr(expr) || IsXValueExpr(expr);
}

inline static bool IsBitfieldExpr(struct Expr *expr)
{
    return expr->IsBitField;
}

inline static bool IsRegisterExpr(struct Expr *expr)
{
    return expr->IsRegister;
}

inline static bool IsVectorElementExpr(struct Expr *expr)
{
    return expr->IsVectorElement;
}

void expr_format(FFILE *ctx, va_list *arg);

struct Expr *expr_unsugar(struct Expr *expr);

struct Expr *expr_unsugar_cast(struct Expr *expr);

struct Expr *expr_dup(struct ASTContext *ctx, struct Expr *expr);

bool expr_zero(struct ASTContext *ctx, struct Expr *expr);

size_t expr_nonzero(struct ASTContext *ctx, struct Expr *expr);

size_t expr_object_size(struct ASTContext *ctx, struct Expr *expr);

bool expr_has_side_effects(struct ASTContext *ctx, struct Expr *expr);

bool IsNullPointerConstant(struct ASTContext *ctx, struct Expr *expr);

bool IsStringLiteralInit(struct ASTContext *ctx, struct Expr *expr, struct Type *type);

bool IsAssignmentCompatible(struct ASTContext *ctx, struct Expr *expr, struct Type *type);

bool IsExprDiscardsQualifiers(struct ASTContext *ctx, struct Type *dst, struct Type *src);

struct QualType *FunctionArrayConversion(struct ASTContext *ctx, struct Expr **expr);

struct QualType *LValueConversion(struct ASTContext *ctx, struct Expr **expr);

struct QualType *FunctionArrayLValueConversion(struct ASTContext *ctx, struct Expr **expr);

void IgnoredValueConversions(struct ASTContext *ctx, struct Expr **expr);

void TryImplicitConversion(struct ASTContext *ctx, struct Expr **expr, struct QualType *type);

struct RecoveryExpr {
    union {
        struct Expr;
        struct Expr expr;
    };
};

struct Expr *CreateRecoveryExpr(struct ASTContext *ctx, struct SrcLoc Loc);

struct BoolLiteral {
    union {
        struct Expr;
        struct Expr expr;
    };

    bool value;
};

struct Expr *CreateBoolLiteral(struct ASTContext *ctx, struct SrcLoc Loc, bool value);

struct CharacterLiteral {
    union {
        struct Expr;
        struct Expr expr;
    };

    char value;
};

struct Expr *CreateCharacterLiteral(struct ASTContext *ctx, struct SrcLoc Loc, char value);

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

    struct mpf value;
};

struct Expr *CreateFloatingLiteral(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type, struct mpf value);

struct IntegerLiteral {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct mps value;
};

struct Expr *CreateIntegerLiteral(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type, struct mps value);

struct StringLiteral {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct sv value;
};

static inline bool IsStringLiteralExpr(struct Expr *expr)
{
    return expr->kind == StringLiteral || expr->kind == PredefinedExpr;
}

struct Expr *CreateStringLiteral(struct ASTContext *ctx, struct SrcLoc Loc, struct sv value);

struct Expr *CreateWideStringLiteral(struct ASTContext *ctx, struct SrcLoc Loc, struct sv value);

struct PredefinedExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct sv value;
};

struct Expr *CreatePredefinedExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct sv value);

struct DeclRefExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct ValueDecl *decl;
};

struct Expr *CreateDeclRefExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct FunctionDecl *func,
                               struct ValueDecl *decl);

struct ConstantExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct Expr *sub;
    struct ExprConstant *constant;
};

struct Expr *CreateConstantExpr(struct ASTContext *ctx, struct Expr *sub);

struct ParenExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct Expr *sub;
};

struct Expr *CreateParenExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *sub);

struct StmtExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct CompoundStmt *sub;
};

struct Expr *CreateStmtExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct CompoundStmt *sub);

struct UnaryExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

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

    struct Expr *sub;
};

struct Expr *CreateUnaryExpr(struct ASTContext *ctx, struct SrcLoc Loc, enum UnaryClass opcode, struct Expr *sub);

struct BinaryExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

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

    struct Expr *LHS;
    struct Expr *RHS;
};

struct Expr *CreateBinaryExpr(struct ASTContext *ctx, struct SrcLoc Loc, enum BinaryClass opcode, struct Expr *LHS,
                              struct Expr *RHS);

struct CompoundAssignExpr {
    union {
        struct BinaryExpr;
        struct BinaryExpr binop;
    };

    struct QualType *ComputeLHSTy;
    struct QualType *ComputeResultTy;
};

struct Expr *CreateCompoundAssignExpr(struct ASTContext *ctx, struct SrcLoc Loc, enum BinaryClass opcode,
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
    bool IsSelected;
    struct Expr *expr;
    struct QualType *type;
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

struct MaterializeTemporaryExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct Expr *sub;
};

struct MemberExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    bool IsArrow;
    struct Expr *base;
    struct FieldDecl *member;
};

struct Expr *CreateMemberExpr(struct ASTContext *ctx, struct SrcLoc Loc, bool IsArrow, struct Expr *base,
                              struct sv member);

struct VaArgExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct Expr *sub;
};

struct Expr *CreateVaArgExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *sub, struct QualType *ResultTy);

struct ConvertVectorExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct Expr *sub;
};

struct Expr *CreateConvertVectorExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *expr,
                                     struct QualType *type);

struct ShuffleVectorExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct Expr *LHS;
    struct Expr *RHS;

    u32 count;
    s32 indices[];
};

struct Expr *CreateShuffleVectorExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *LHS, struct Expr *RHS,
                                     struct list_head *indices);

struct CastExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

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
        CE_IntegralRealToComplex,
        CE_FloatingRealToComplex,
        CE_IntegralComplexToReal,
        CE_FloatingComplexToReal,
        CE_IntegralComplexCast,
        CE_FloatingComplexCast,
        CE_IntegralComplexToFloatingComplex,
        CE_FloatingComplexToIntegralComplex,
        CE_IntegralComplexToBoolean,
        CE_FloatingComplexToBoolean,
        CE_IntegralToBoolean,
        CE_FloatingToBoolean,
        CE_PointerToBoolean,
        CE_NullToPointer,
        CE_BitCast,
        CE_IntegralToPointer,
        CE_PointerToIntegral,
        CE_VectorSplat,
        CE_BooleanToSignedIntegral,
    } opcode;

    struct Expr *sub;
};

struct Expr *CreateCastExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type, struct Expr *sub);

struct Expr *CreateImplicitCastExpr(struct ASTContext *ctx, enum CastKind kind, struct QualType *type,
                                    struct Expr *sub);

struct ArraySubscriptExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct Expr *LHS;
    struct Expr *RHS;
};

struct Expr *CreateArraySubscriptExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *LHS, struct Expr *RHS);

struct AtomicExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    enum AtomicOpcode {
        AtomicLoad,
        AtomicStore,
    } opcode;

    struct Expr *ptr;
    struct Expr *order;
    struct Expr *value;
};

struct Expr *CreateAtomicExpr(struct ASTContext *ctx, struct SrcLoc Loc, enum AtomicOpcode opcode,
                              struct list_head *args);

struct CallExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    struct Expr *callee;
    struct list_head args;
};

struct Expr *CreateCallExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee, struct list_head *args);

enum BuiltinFunctionClass expr_builtin_function(struct Expr *expr);

struct FunctionDecl *call_function_definition(struct CallExpr *expr);

struct UnaryExprOrTypeTraitExpr {
    union {
        struct Expr;
        struct Expr expr;
    };

    bool IsSizeof;
    struct Expr *SubExpr;
    struct QualType *SubType;
};

struct Expr *CreateUnaryExprOrTypeTraitExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *SubExpr,
                                            struct QualType *SubType, bool IsSizeof);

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

#endif
