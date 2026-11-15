#include "ast.h"

void InitASTContext(struct ASTContext *ctx, struct driver *driver)
{
    arena_init(&ctx->arena);
    ctx->driver = driver;
    ctx->report = &driver->report;
    ctx->target = &driver->target;
    ctx->va_list = nullptr;
}

void DisposeASTContext(struct ASTContext *ctx)
{
    arena_dispose(&ctx->arena);
}
