#ifndef AST_H
#define AST_H

#include "driver.h"

struct TranslationUnitDecl;

struct ASTContext {
    struct arena arena;
    struct driver *driver;
    struct report *report;
    struct target *target;
    struct QualType *va_list;
};

void InitASTContext(struct ASTContext *ctx, struct driver *driver);

void DisposeASTContext(struct ASTContext *ctx);

struct ASTDumper {
    struct arena arena;
    struct ASTContext *context;
    struct ASTNode *top;
};

void InitASTDumper(struct ASTDumper *ctx, struct ASTContext *ast);

void ast_dump(struct ASTDumper *ctx, struct TranslationUnitDecl *unit);

#endif
