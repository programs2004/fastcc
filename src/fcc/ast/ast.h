#ifndef AST_H
#define AST_H

#include "driver.h"

struct ASTContext {
    struct arena arena;
    struct driver *driver;
    struct report *report;
    struct target *target;
    struct QualType *va_list;
};

void InitASTContext(struct ASTContext *ctx, struct driver *driver);

void DisposeASTContext(struct ASTContext *ctx);

#endif
