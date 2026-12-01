#ifndef AST_H
#define AST_H

#include "driver.h"
#include "mpf.h"
#include "mps.h"

#include "linux/hashtable.h"

struct Expr;

struct ASTContext {
    struct arena arena;
    struct driver *driver;
    struct report *report;
    struct target *target;
    struct QualType *va_list;
    DECLARE_HASHTABLE(builtins, 11);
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
        StructConstant,
        UnionConstant,
        VectorConstant,
    } kind;
};

bool IsZeroConstant(struct ExprConstant *constant);

bool IsCompileTimeConstant(struct ExprConstant *constant);

struct ExprConstant *expr_evaluate(struct ASTContext *ctx, struct Expr *expr);

bool expr_evaluate_bool(struct ASTContext *ctx, struct Expr *expr, bool *result);

bool expr_evaluate_strlen(struct ASTContext *ctx, struct Expr *expr, u64 *result);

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
    struct Expr *expr;
    struct ValueDecl *decl;
};

static inline bool IsLValueConstant(struct ExprConstant *constant)
{
    return constant->kind == LValueConstant;
}

struct ExprConstant *CreateLValueConstant(struct ASTContext *ctx, struct Expr *expr, struct ValueDecl *decl,
                                          size_t offset);

#endif
