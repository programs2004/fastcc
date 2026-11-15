#ifndef AST_H
#define AST_H

#include "driver.h"
#include "mpf.h"
#include "mps.h"

struct Expr;

struct ASTContext {
    struct arena arena;
    struct driver *driver;
    struct report *report;
    struct target *target;
    struct QualType *va_list;
};

void InitASTContext(struct ASTContext *ctx, struct driver *driver);

void DisposeASTContext(struct ASTContext *ctx);

struct ExprConstant {
    enum ExprConstantClass {
        InvalidConstant,
        ArrayConstant,
        ComplexFloatingConstant,
        ComplexIntegerConstant,
        FloatingConstant,
        IntegerConstant,
        LValueConstant,
        StringConstant,
        StructConstant,
        UnionConstant,
        VectorConstant,
        WideStringConstant,
    } kind;
};

bool IsZeroConstant(struct ExprConstant *constant);

bool IsCompileTimeConstant(struct ExprConstant *constant);

struct ExprConstant *expr_evaluate(struct ASTContext *ctx, struct Expr *expr);

bool expr_evaluate_bool(struct ASTContext *ctx, struct Expr *expr, bool *result);

static inline bool IsInvalidConstant(struct ExprConstant *constant)
{
    return constant->kind == InvalidConstant;
}

struct ExprConstant *CreateInvalidConstant(struct ASTContext *ctx);

struct IntegerConstant {
    union {
        struct ExprConstant;
        struct ExprConstant constant;
    };

    struct mps value;
};

static inline bool IsIntegerConstant(struct ExprConstant *constant)
{
    return constant->kind == IntegerConstant;
}

struct ExprConstant *CreateIntegerConstant(struct ASTContext *ctx, struct mps value);

struct IntegerConstant *expr_evaluate_integer(struct ASTContext *ctx, struct Expr *expr);

bool integer_constant_equals(struct IntegerConstant *a, struct IntegerConstant *b);

struct FloatingConstant {
    union {
        struct ExprConstant;
        struct ExprConstant constant;
    };

    struct mpf value;
};

static inline bool IsFloatingConstant(struct ExprConstant *constant)
{
    return constant->kind == FloatingConstant;
}

struct ExprConstant *CreateFloatingConstant(struct ASTContext *ctx, struct mpf value);

struct ComplexIntegerConstant {
    union {
        struct ExprConstant;
        struct ExprConstant constant;
    };

    struct mps real, imag;
};

static inline bool IsComplexIntegerConstant(struct ExprConstant *constant)
{
    return constant->kind == ComplexIntegerConstant;
}

struct ExprConstant *CreateComplexIntegerConstant(struct ASTContext *ctx, struct mps real, struct mps imag);

struct ComplexFloatingConstant {
    union {
        struct ExprConstant;
        struct ExprConstant constant;
    };

    struct mpf real, imag;
};

static inline bool IsComplexFloatingConstant(struct ExprConstant *constant)
{
    return constant->kind == ComplexFloatingConstant;
}

struct ExprConstant *CreateComplexFloatingConstant(struct ASTContext *ctx, struct mpf real, struct mpf imag);

struct StringConstant {
    union {
        struct ExprConstant;
        struct ExprConstant constant;
    };

    size_t offset;
    struct sv value;
};

static inline bool IsStringConstant(struct ExprConstant *constant)
{
    return constant->kind == StringConstant;
}

struct ExprConstant *CreateStringConstant(struct ASTContext *ctx, struct sv value, size_t offset);

struct WideStringConstant {
    union {
        struct ExprConstant;
        struct ExprConstant constant;
    };

    size_t offset;
    struct sv value;
};

static inline bool IsWideStringConstant(struct ExprConstant *constant)
{
    return constant->kind == WideStringConstant;
}

struct ExprConstant *CreateWideStringConstant(struct ASTContext *ctx, struct sv value, size_t offset);

struct ArrayConstant {
    union {
        struct ExprConstant;
        struct ExprConstant constant;
    };

    size_t count;
    struct ExprConstant *elems[];
};

static inline bool IsArrayConstant(struct ExprConstant *constant)
{
    return constant->kind == ArrayConstant;
}

struct ExprConstant *CreateArrayConstant(struct ASTContext *ctx, size_t count);

struct VectorConstant {
    union {
        struct ExprConstant;
        struct ExprConstant constant;
    };

    size_t count;
    struct ExprConstant *elems[];
};

static inline bool IsVectorConstant(struct ExprConstant *constant)
{
    return constant->kind == VectorConstant;
}

struct ExprConstant *CreateVectorConstant(struct ASTContext *ctx, size_t count);

struct StructConstant {
    union {
        struct ExprConstant;
        struct ExprConstant constant;
    };

    size_t count;
    struct ExprConstant *fields[];
};

static inline bool IsStructConstant(struct ExprConstant *constant)
{
    return constant->kind == StructConstant;
}

struct ExprConstant *CreateStructConstant(struct ASTContext *ctx, size_t count);

struct UnionConstant {
    union {
        struct ExprConstant;
        struct ExprConstant constant;
    };

    struct ExprConstant *member;
    struct FieldDecl *field;
};

static inline bool IsUnionConstant(struct ExprConstant *constant)
{
    return constant->kind == UnionConstant;
}

struct ExprConstant *CreateUnionConstant(struct ASTContext *ctx, struct FieldDecl *field,
                                         struct ExprConstant *constant);

struct LValueConstant {
    union {
        struct ExprConstant;
        struct ExprConstant constant;
    };

    size_t offset;
    struct ValueDecl *symbol;
};

static inline bool IsLValueConstant(struct ExprConstant *constant)
{
    return constant->kind == LValueConstant;
}

struct ExprConstant *CreateLValueConstant(struct ASTContext *ctx, struct ValueDecl *symbol, size_t offset);

#endif
