#ifndef AST_H
#define AST_H

#include "driver.h"
#include "mpf.h"
#include "mps.h"

struct Expr;
struct Type;

struct ASTContext {
    struct arena arena;
    struct driver *driver;
    struct report *report;
    struct target *target;
    struct QualType *va_list;
};

void InitASTContext(struct ASTContext *ctx, struct driver *driver);

void DisposeASTContext(struct ASTContext *ctx);

bool expr_zero(struct ASTContext *ctx, struct Expr *expr);

size_t expr_nonzero(struct ASTContext *ctx, struct Expr *expr);

size_t expr_object_size(struct ASTContext *ctx, struct Expr *expr);

struct mps apint_cast(struct ASTContext *ctx, struct mps value, struct Type *type);

struct APValue {
    enum APValueKind {
        APV_Invalid,
        APV_Array,
        APV_ComplexFloat,
        APV_ComplexInt,
        APV_Float,
        APV_Int,
        APV_LValue,
        APV_String,
        APV_Struct,
        APV_Union,
        APV_WideString,
        APV_Vector,
    } kind;
};

bool IsAPZero(struct APValue *value);

bool IsAPConst(struct APValue *value);

struct APValue *eval_expr(struct ASTContext *ctx, struct Expr *expr);

bool eval_bool_expr(struct ASTContext *ctx, struct Expr *expr, bool *eval);

static inline bool IsAPInvalid(struct APValue *value)
{
    return value->kind == APV_Invalid;
}

struct APValue *CreateAPInvalid(struct ASTContext *ctx);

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

    struct mpf value;
};

static inline bool IsAPFloat(struct APValue *value)
{
    return value->kind == APV_Float;
}

struct APValue *CreateAPFloat(struct ASTContext *ctx, struct mpf value);

struct APComplexInt {
    union {
        struct APValue;
        struct APValue base;
    };

    struct mps real, imag;
};

static inline bool IsAPComplexInt(struct APValue *value)
{
    return value->kind == APV_ComplexInt;
}

struct APValue *CreateAPComplexInt(struct ASTContext *ctx, struct mps real, struct mps imag);

struct APComplexFloat {
    union {
        struct APValue;
        struct APValue base;
    };

    struct mpf real, imag;
};

static inline bool IsAPComplexFloat(struct APValue *value)
{
    return value->kind == APV_ComplexFloat;
}

struct APValue *CreateAPComplexFloat(struct ASTContext *ctx, struct mpf real, struct mpf imag);

struct APString {
    union {
        struct APValue;
        struct APValue base;
    };

    size_t offset;
    struct sv value;
};

static inline bool IsAPString(struct APValue *value)
{
    return value->kind == APV_String;
}

struct APValue *CreateAPString(struct ASTContext *ctx, struct sv value, size_t offset);

struct APWideString {
    union {
        struct APValue;
        struct APValue base;
    };

    size_t offset;
    struct sv value;
};

static inline bool IsAPWideString(struct APValue *value)
{
    return value->kind == APV_WideString;
}

struct APValue *CreateAPWideString(struct ASTContext *ctx, struct sv value, size_t offset);

struct APArray {
    union {
        struct APValue;
        struct APValue base;
    };

    size_t count;
    struct APValue *elems[];
};

static inline bool IsAPArray(struct APValue *value)
{
    return value->kind == APV_Array;
}

struct APValue *CreateAPArray(struct ASTContext *ctx, size_t count);

struct APVector {
    union {
        struct APValue;
        struct APValue base;
    };

    size_t count;
    struct APValue *elems[];
};

static inline bool IsAPVector(struct APValue *value)
{
    return value->kind == APV_Vector;
}

struct APValue *CreateAPVector(struct ASTContext *ctx, size_t count);

struct APStruct {
    union {
        struct APValue;
        struct APValue base;
    };

    size_t count;
    struct APValue *fields[];
};

static inline bool IsAPStruct(struct APValue *value)
{
    return value->kind == APV_Struct;
}

struct APValue *CreateAPStruct(struct ASTContext *ctx, size_t count);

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

    size_t offset;
    struct ValueDecl *symbol;
};

static inline bool IsAPLValue(struct APValue *value)
{
    return value->kind == APV_LValue;
}

struct APValue *CreateAPLValue(struct ASTContext *ctx, struct ValueDecl *symbol, size_t offset);

#endif
