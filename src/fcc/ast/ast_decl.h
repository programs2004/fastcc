#ifndef AST_DECL_H
#define AST_DECL_H

#include "ast.h"

struct Attr {
    enum AttrClass {
        AlignedAttr,
        AlwaysInlineAttr,
        AsmLabelAttr,
        BuiltinAttr,
        DeprecatedAttr,
        FallthroughAttr,
        MaxFieldAlignmentAttr,
        MaybeUnusedAttr,
        NodiscardAttr,
        NoreturnAttr,
        ReproducibleAttr,
        UnsequencedAttr,
    } kind;

    struct SrcLoc Loc;
    struct list_head node;
};

struct BuiltinAttr {
    union {
        struct Attr;
        struct Attr attr;
    };

    enum BuiltinFunctionClass {
        BuiltinNone,
        BuiltinAbs,
        BuiltinAcos,
        BuiltinAcosh,
        BuiltinAddc,
        BuiltinAddOverflow,
        BuiltinAddressof,
        BuiltinAlignDown,
        BuiltinAlignUp,
        BuiltinArithmeticFence,
        BuiltinAsin,
        BuiltinAsinh,
        BuiltinAssume,
        BuiltinAssumeAligned,
        BuiltinAssumeSeparateStorage,
        BuiltinAtan,
        BuiltinAtan2,
        BuiltinAtanh,
        BuiltinAtomicAlwaysLockFree,
        BuiltinAtomicIsLockFree,
        BuiltinAtomicLoad,
        BuiltinAtomicStore,
        BuiltinBcmp,
        BuiltinBitreverse,
        BuiltinBswap,
        BuiltinC11AtomicIsLockFree,
        BuiltinC23VaStart,
        BuiltinCeil,
        BuiltinCharMemchr,
        BuiltinClassifyType,
        BuiltinClrsb,
        BuiltinClz,
        BuiltinConstantP,
        BuiltinCopysign,
        BuiltinCos,
        BuiltinCosh,
        BuiltinCtz,
        BuiltinDynamicObjectSize,
        BuiltinEhReturnDataRegno,
        BuiltinElementwiseAbs,
        BuiltinElementwiseAddSat,
        BuiltinElementwiseBitreverse,
        BuiltinElementwiseClmul,
        BuiltinElementwiseClz,
        BuiltinElementwiseCtz,
        BuiltinElementwiseFshl,
        BuiltinElementwiseFshr,
        BuiltinElementwiseFma,
        BuiltinElementwiseMax,
        BuiltinElementwiseMin,
        BuiltinElementwisePdep,
        BuiltinElementwisePext,
        BuiltinElementwisePopcount,
        BuiltinElementwiseSubSat,
        BuiltinExpect,
        BuiltinExpectWithProbability,
        BuiltinFabs,
        BuiltinFfs,
        BuiltinFloor,
        BuiltinFmax,
        BuiltinFmaximumNum,
        BuiltinFmin,
        BuiltinFminimumNum,
        BuiltinFpclassify,
        BuiltinInf,
        BuiltinInvoke,
        BuiltinIsAligned,
        BuiltinIsfinite,
        BuiltinIsfpclass,
        BuiltinIsgreater,
        BuiltinIsgreaterequal,
        BuiltinIsinf,
        BuiltinIsinfSign,
        BuiltinIsless,
        BuiltinIslessequal,
        BuiltinIslessgreater,
        BuiltinIsnan,
        BuiltinIsnormal,
        BuiltinIssignaling,
        BuiltinIssubnormal,
        BuiltinIsunordered,
        BuiltinIszero,
        BuiltinLaunder,
        BuiltinMemchr,
        BuiltinMemcmp,
        BuiltinMemcpy,
        BuiltinMemcpyChk,
        BuiltinMemmove,
        BuiltinMemmoveChk,
        BuiltinMemset,
        BuiltinMemsetChk,
        BuiltinMulOverflow,
        BuiltinNan,
        BuiltinNans,
        BuiltinObjectSize,
        BuiltinOperatorDelete,
        BuiltinOperatorNew,
        BuiltinParity,
        BuiltinPopcount,
        BuiltinRotateLeft,
        BuiltinRotateRight,
        BuiltinSignbit,
        BuiltinSin,
        BuiltinSincos,
        BuiltinSincospi,
        BuiltinSinh,
        BuiltinStdcBitCeil,
        BuiltinStdcBitFloor,
        BuiltinStdcBitWidth,
        BuiltinStdcCountOnes,
        BuiltinStdcCountZeros,
        BuiltinStdcFirstLeadingOne,
        BuiltinStdcFirstLeadingZero,
        BuiltinStdcFirstTrailingOne,
        BuiltinStdcFirstTrailingZero,
        BuiltinStdcHasSingleBit,
        BuiltinStdcLeadingOnes,
        BuiltinStdcLeadingZeros,
        BuiltinStdcTrailingOnes,
        BuiltinStdcTrailingZeros,
        BuiltinStrchr,
        BuiltinStrcmp,
        BuiltinStrlen,
        BuiltinStrncmp,
        BuiltinSubc,
        BuiltinSubOverflow,
        BuiltinSyncSynchronize,
        BuiltinTan,
        BuiltinTanh,
        BuiltinUnreachable,
        BuiltinVaCopy,
        BuiltinVaEnd,
        BuiltinWcschr,
        BuiltinWcscmp,
        BuiltinWcslen,
        BuiltinWcsncmp,
        BuiltinWmemchr,
        BuiltinWmemcmp,
        BuiltinWmemcpy,
        BuiltinWmemmove,
    } builtin;
};

struct Attr *CloneAttr(struct ASTContext *ctx, struct Attr *attr);

struct Attr *CreateAttr(struct ASTContext *ctx, enum AttrClass kind, struct SrcLoc Loc);

struct Attr *CreateBuiltinAttr(struct ASTContext *ctx, enum BuiltinFunctionClass builtin);

struct Attr *attrs_lookup(struct list_head *attrs, enum AttrClass kind);

struct AlignedAttr {
    union {
        struct Attr;
        struct Attr attr;
    };

    bool gnu;
    bool is_invalid;

    size_t align;
    struct Expr *expr;
    struct QualType *type;
};

struct AlignedAttr *attrs_max_aligned(struct list_head *attrs);

struct Attr *CreateAlignedExprAttr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *expr, bool gnu);

struct Attr *CreateAlignedTypeAttr(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type);

struct MaxFieldAlignmentAttr {
    union {
        struct Attr;
        struct Attr attr;
    };

    size_t alignment;
};

struct Attr *CreateMaxFieldAlignmentAttr(struct ASTContext *ctx, struct SrcLoc Loc, size_t alignment);

struct AsmLabelAttr {
    union {
        struct Attr;
        struct Attr attr;
    };

    struct sv label;
};

struct Attr *CreateAsmLabelAttr(struct ASTContext *ctx, struct SrcLoc Loc, struct sv label);

struct Decl {
    enum DeclClass {
        EnumConstantDecl,
        EnumDecl,
        FieldDecl,
        IndirectFieldDecl,
        FunctionDecl,
        LabelDecl,
        ParmVarDecl,
        RecordDecl,
        StaticAssertDecl,
        TranslationUnitDecl,
        TypedefDecl,
        VarDecl,
    } kind;

    struct sv symbol;
    struct SrcLoc Loc;
    struct list_head attrs;

    struct list_head node;
    struct rb_node rb_node;
};

struct ValueDecl {
    union {
        struct Decl;
        struct Decl decl;
    };

    bool is_static;
    bool is_extern;
    bool is_register;
    bool is_referenced;
    bool is_file_scope;

    struct QualType *type;
};

size_t decl_alignof(struct ASTContext *ctx, struct ValueDecl *decl);

static inline bool IsLocalStorage(struct ValueDecl *decl)
{
    return !decl->is_static && !decl->is_extern && !decl->is_file_scope;
}

bool decl_equal(struct ASTContext *ctx, struct Decl *a, struct Decl *b);

struct DeclGroup {
    struct list_head decls;
    struct list_head node;
};

struct DeclGroup *CreateDeclGroup(struct ASTContext *ctx, struct list_head *decls);

struct Redecl {
    union {
        struct ValueDecl;
        struct ValueDecl vdecl;
    };

    bool is_definition;
    struct Redecl *prev;
};

void redecl_merge(struct Redecl *redecl, struct Redecl *prev);

struct Redecl *redecl_definition(struct Redecl *redecl);

struct StaticAssertDecl {
    union {
        struct Decl;
        struct Decl decl;
    };

    struct Expr *cond;
    struct Expr *message;
};

struct Decl *CreateStaticAssertDecl(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *cond, struct Expr *message);

struct FunctionDecl {
    union {
        struct Redecl;
        struct Redecl redecl;
    };

    bool is_inline;
    bool is_invalid;
    bool is_noreturn;

    struct Stmt *body;
    struct list_head params;
};

struct Decl *CreateFunctionDecl(struct ASTContext *ctx, struct SrcLoc Loc, struct sv symbol, struct QualType *type,
                                struct list_head *params, struct list_head *attrs, bool is_static, bool is_extern,
                                bool is_inline, bool is_noreturn);

void UpdateFunctionDecl(struct FunctionDecl *fn_decl, struct Stmt *body);

struct VarDecl {
    union {
        struct Redecl;
        struct Redecl redecl;
    };

    bool is_nrvo;
    bool is_constexpr;
    struct Expr *expr;
    struct APValue *value;
    struct list_head nrvo;
};

struct Decl *CreateVarDecl(struct ASTContext *ctx, struct FunctionDecl *fn_decl, struct SrcLoc Loc, struct sv symbol,
                           struct QualType *type, struct list_head *attrs, bool is_static, bool is_extern,
                           bool is_register, bool is_constexpr);

void UpdateVarDecl(struct ASTContext *ctx, struct VarDecl *decl, struct Expr *expr);

struct ParmVarDecl {
    union {
        struct ValueDecl;
        struct ValueDecl vdecl;
    };
};

struct Decl *CreateParmVarDecl(struct ASTContext *ctx, struct SrcLoc Loc, struct sv symbol, struct QualType *type,
                               struct list_head *attrs, bool is_register);

struct ParmVarDecl *params_next(struct ASTContext *ctx, struct ParmVarDecl *param, struct FunctionDecl *decl);

struct LabelDecl {
    union {
        struct Decl;
        struct Decl decl;
    };
};

struct Decl *CreateLabelDecl(struct ASTContext *ctx, struct SrcLoc Loc, struct sv symbol);

struct EnumDecl {
    union {
        struct Redecl;
        struct Redecl redecl;
    };

    struct list_head enums;
    struct RecordDecl *parent;

    struct QualType *compatible;
    struct QualType *underlying;
};

bool enum_compatible(struct ASTContext *ctx, struct EnumDecl *decl, struct list_head *enums);

struct Decl *CreateEnumDecl(struct ASTContext *ctx, struct SrcLoc Loc, struct sv symbol, struct QualType *underlying,
                            struct list_head *enums, struct list_head *attrs, bool is_definition);

struct EnumConstantDecl {
    union {
        struct ValueDecl;
        struct ValueDecl vdecl;
    };

    struct Expr *expr;
    struct APInt *value;
};

struct Decl *CreateEnumConstantDecl(struct ASTContext *ctx, struct SrcLoc Loc, struct sv symbol, struct QualType *type,
                                    struct Expr *expr, struct EnumConstantDecl *prev, struct list_head *attrs);

struct ASTRecordLayout {
    size_t size;
    size_t alignment;
    size_t field_offsets[];
};

struct RecordDecl {
    union {
        struct Redecl;
        struct Redecl redecl;
    };

    bool is_union;
    bool is_invalid;

    size_t num_fields;
    struct list_head fields;
    struct RecordDecl *parent;
    struct ASTRecordLayout *layout;
};

bool record_compatible(struct ASTContext *ctx, struct list_head *a, struct list_head *b);

struct FieldDecl *record_indexof(struct RecordDecl *record, size_t index);

size_t record_offset(struct ASTContext *ctx, struct RecordDecl *record, struct ValueDecl *member);

struct ValueDecl *record_next(struct ValueDecl *field, struct RecordDecl *record);

struct ValueDecl *record_prev(struct ValueDecl *field, struct RecordDecl *record);

struct ValueDecl *record_lookup(struct RecordDecl *ctx, struct sv sym_field);

struct ValueDecl *record_lookup_const_member(struct ASTContext *ctx, struct RecordDecl *record);

struct Decl *CreateRecordDecl(struct ASTContext *ctx, struct SrcLoc Loc, struct sv symbol, struct list_head *fields,
                              struct list_head *attrs, bool is_union, bool is_definition);

struct FieldDecl {
    union {
        struct ValueDecl;
        struct ValueDecl vdecl;
    };

    bool is_invalid;
    size_t index;
    struct Expr *bits;
};

struct FieldDecl *field_canonical(struct ValueDecl *decl);

struct Decl *CreateFieldDecl(struct ASTContext *ctx, struct SrcLoc Loc, struct sv symbol, struct QualType *type,
                             struct list_head *attrs, struct Expr *bits);

struct IndirectFieldDecl {
    union {
        struct ValueDecl;
        struct ValueDecl vdecl;
    };

    size_t num_paths;
    struct FieldDecl **paths;
};

struct Decl *CreateIndirectFieldDecl(struct ASTContext *ctx, struct SrcLoc Loc, struct ValueDecl *indirect,
                                     struct FieldDecl *anoy);

struct TypedefDecl {
    union {
        struct Decl;
        struct Decl decl;
    };

    struct QualType *type;
};

struct Decl *CreateTypedefDecl(struct ASTContext *ctx, struct SrcLoc Loc, struct sv symbol, struct QualType *type,
                               struct list_head *attrs);

struct TranslationUnitDecl {
    union {
        struct Decl;
        struct Decl decl;
    };

    struct list_head groups;
};

struct TranslationUnitDecl *CreateTranslationUnitDecl(struct ASTContext *ctx, struct SrcLoc Loc,
                                                      struct list_head *groups);

#endif
