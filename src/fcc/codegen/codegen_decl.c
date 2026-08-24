#include "codegen_decl.h"
#include "codegen_expr.h"
#include "codegen_stmt.h"
#include "codegen_type.h"

#include <assert.h>

static const char *codegen_global_name(struct codegen *ctx, struct Redecl *redecl, bool *mangling)
{
    struct Redecl *it = redecl;
    do {
        struct Attr *found = attrs_lookup(&it->attrs, AsmLabelAttr);
        if (found) {
            *mangling = true;
            auto attr = container_of(found, struct AsmLabelAttr, attr);
            return sv_cstr(&ctx->arena, attr->label);
        }

        it = it->prev;
    } while (it != redecl);

    *mangling = false;
    return sv_cstr(&ctx->arena, redecl->symbol);
}

static const char *codegen_builtin_function_name(struct sv symbol)
{
    if (!sv_strcmp(symbol, sv("__builtin_memcpy")))
        return "memcpy";

    if (!sv_strcmp(symbol, sv("__builtin_memset")))
        return "memset";

    if (!sv_strcmp(symbol, sv("__builtin_nan")))
        return "nan";

    if (!sv_strcmp(symbol, sv("__builtin_nanf")))
        return "nanf";

    if (!sv_strcmp(symbol, sv("__builtin_nanl")))
        return "nanl";

    if (!sv_strcmp(symbol, sv("__builtin_nans")))
        return "nans";

    if (!sv_strcmp(symbol, sv("__builtin_nansf")))
        return "nansf";

    if (!sv_strcmp(symbol, sv("__builtin_nansl")))
        return "nansl";

    if (!sv_strcmp(symbol, sv("__builtin___memccpy_chk")))
        return "__memccpy_chk";

    if (!sv_strcmp(symbol, sv("__builtin___memcpy_chk")))
        return "__memcpy_chk";

    if (!sv_strcmp(symbol, sv("__builtin___memmove_chk")))
        return "__memmove_chk";

    if (!sv_strcmp(symbol, sv("__builtin___memset_chk")))
        return "__memset_chk";

    if (!sv_strcmp(symbol, sv("__builtin___snprintf_chk")))
        return "__snprintf_chk";

    if (!sv_strcmp(symbol, sv("__builtin___sprintf_chk")))
        return "__sprintf_chk";

    if (!sv_strcmp(symbol, sv("__builtin___stpcpy_chk")))
        return "__stpcpy_chk";

    if (!sv_strcmp(symbol, sv("__builtin___stpncpy_chk")))
        return "__stpncpy_chk";

    if (!sv_strcmp(symbol, sv("__builtin___strcat_chk")))
        return "__strcat_chk";

    if (!sv_strcmp(symbol, sv("__builtin___strcpy_chk")))
        return "__strcpy_chk";

    if (!sv_strcmp(symbol, sv("__builtin___strlcat_chk")))
        return "__strlcat_chk";

    if (!sv_strcmp(symbol, sv("__builtin___strlcpy_chk")))
        return "__strlcpy_chk";

    if (!sv_strcmp(symbol, sv("__builtin___strncat_chk")))
        return "__strncat_chk";

    if (!sv_strcmp(symbol, sv("__builtin___strncpy_chk")))
        return "__strncpy_chk";

    if (!sv_strcmp(symbol, sv("__builtin___vsnprintf_chk")))
        return "__vsnprintf_chk";

    if (!sv_strcmp(symbol, sv("__builtin___vsprintf_chk")))
        return "__vsprintf_chk";

    return nullptr;
}

static void codegen_store_params(struct codegen *ctx, struct FunctionDecl *decl)
{
    size_t index = 0;
    struct HirValue *params = hir_function_params(&ctx->builder);

    struct ParmVarDecl *it = nullptr;
    while ((it = params_next(ctx->ast, it, decl))) {
        codegen_put_value(ctx, &it->decl, params[index++]);
    }
}

static inline bool codegen_is_constant_storage(struct codegen *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx->ast, type);
    if (canon->quals & TQ_CONST)
        return true;

    if (IsArrayType(canon->base)) {
        struct QualType *elem = GetElementType(ctx->ast, canon);
        return codegen_is_constant_storage(ctx, elem);
    }

    return false;
}

struct HirGlobal *codegen_get_or_create_global(struct codegen *ctx, struct VarDecl *var_decl)
{
    struct Redecl *redecl = redecl_definition(&var_decl->redecl);
    auto def = container_of(redecl, struct VarDecl, redecl);

    struct HirGlobal *global = codegen_get_global(ctx, &def->decl);
    if (!global) {
        enum MirLinkageKind linkage;
        if (def->is_static || (def->is_constexpr && def->is_file_scope)) {
            linkage = MIR_LINKAGE_LOCAL;
        } else if (def->is_extern) {
            linkage = MIR_LINKAGE_IMPORT;
        } else {
            linkage = MIR_LINKAGE_EXPORT;
        }

        bool is_asm_label;
        const char *name = codegen_global_name(ctx, &def->redecl, &is_asm_label);
        struct HirType *type = codegen_type(ctx, def->type->base);

        struct HirValue init = {};
        if (def->expr) {
            init = codegen_constexpr(ctx, def->expr);
        } else if (!def->is_extern) {
            init = hir_emit_zero(ctx->module, type);
        }

        bool constant = codegen_is_constant_storage(ctx, def->type);
        global = hir_module_global(ctx->module, name, type, init, linkage, constant, is_asm_label);
        codegen_put_global(ctx, &def->decl, global);
    }

    return global;
}

static inline bool should_defer_function(struct FunctionDecl *decl)
{
    return decl->body && decl->is_static;
}

struct HirFunction *codegen_get_or_create_function(struct codegen *ctx, struct FunctionDecl *fn_decl)
{
    struct Redecl *redecl = redecl_definition(&fn_decl->redecl);
    auto def = container_of(redecl, struct FunctionDecl, redecl);

    assert(IsFunctionProtoType(def->type->base));
    auto proto_ty = type_container_of(def->type, struct FunctionProtoType);

    struct HirFunction *fn = codegen_get_function(ctx, &def->decl);
    if (!fn) {
        bool always_inline = def->body && attrs_lookup(&def->attrs, AlwaysInlineAttr);

        enum MirLinkageKind linkage;
        if (def->body == nullptr) {
            linkage = MIR_LINKAGE_IMPORT;
        } else if (def->is_static) {
            linkage = MIR_LINKAGE_LOCAL;
        } else if (def->is_extern) {
            linkage = MIR_LINKAGE_EXPORT;
        } else if (def->is_inline) {
            linkage = MIR_LINKAGE_IMPORT;
        } else {
            linkage = MIR_LINKAGE_EXPORT;
        }

        bool mangling = false;
        const char *name = codegen_builtin_function_name(def->symbol);

        if (!name) {
            name = codegen_global_name(ctx, &def->redecl, &mangling);
        }

        struct HirFunctionType *type = codegen_function_type(ctx, proto_ty);
        fn = hir_module_function(ctx->module, type, name, linkage, always_inline, mangling);

        if (should_defer_function(def))
            codegen_put_deferred(ctx, def);

        codegen_put_function(ctx, &def->decl, fn);
    }

    return fn;
}

static inline void codegen_enter_function(struct codegen *ctx, struct FunctionDecl *fn_decl)
{
    struct HirFunction *fn = codegen_get_or_create_function(ctx, fn_decl);
    hir_builder_init(&ctx->builder, ctx->module, fn);
    ctx->fn_decl = fn_decl;
}

static inline void codegen_leave_function(struct codegen *ctx)
{
    ctx->fn_decl = nullptr;
    hir_builder_dispose(&ctx->builder);
}

static void codegen_function_body(struct codegen *ctx, struct FunctionDecl *decl)
{
    codegen_enter_function(ctx, decl);

    struct MirBlock *entry = hir_block_new(&ctx->builder);
    hir_builder_append(&ctx->builder, entry);

    struct HirFunction *function = ctx->builder.function;

    if (!sv_strcmp(decl->symbol, sv("main"))) {
        struct HirValue zero = hir_emit_zero(ctx->module, function->type->result);
        hir_emit_store(&ctx->builder, function->result, zero);
    }

    codegen_store_params(ctx, decl);
    codegen_stmt(ctx, decl->body);

    codegen_del_deferred(ctx, decl);
    codegen_leave_function(ctx);
}

static inline bool should_emit_global(struct VarDecl *decl)
{
    if (decl->is_constexpr)
        return false;

    if (decl->is_static && decl->is_file_scope)
        return false;

    if (decl->is_extern && !decl->expr)
        return false;

    return true;
}

static inline bool should_emit_function(struct FunctionDecl *decl)
{
    if (should_defer_function(decl))
        return false;

    if (!decl->body)
        return false;

    if (decl->is_inline && !decl->is_extern)
        return false;

    return true;
}

void codegen_decl(struct codegen *ctx, struct Decl *decl)
{
    if (decl->kind == VarDecl) {
        auto var = container_of(decl, struct VarDecl, decl);
        if (should_emit_global(var))
            codegen_get_or_create_global(ctx, var);

        return;
    }

    if (decl->kind == FunctionDecl) {
        auto func = container_of(decl, struct FunctionDecl, decl);
        if (should_emit_function(func))
            codegen_function_body(ctx, func);

        return;
    }
}

void codegen_deferred_functions(struct codegen *ctx)
{
    struct rb_node *it;
    while ((it = rb_first(&ctx->deferred))) {
        auto fn = rb_entry(it, struct FunctionEmit, node);
        codegen_function_body(ctx, fn->decl);
    }
}
