#include "codegen_decl.h"
#include "codegen_expr.h"
#include "codegen_stmt.h"
#include "codegen_type.h"

#include <assert.h>

static void codegen_enter_function(struct codegen *ctx, struct ir_function *fn_emit)
{
    ctx->builder = ir_builder_new(ctx->module, fn_emit);
}

static void codegen_leave_function(struct codegen *ctx)
{
    ir_builder_finish(ctx->builder);
    ctx->builder = nullptr;
    ctx->fn_return = nullptr;
}

struct ir_function *codegen_get_or_create_function(struct codegen *ctx, struct FunctionDecl *fn_decl)
{
    struct Redecl *redecl = redecl_definition(&fn_decl->redecl);
    auto def = container_of(redecl, struct FunctionDecl, redecl);

    assert(IsFunctionProtoType(def->type));
    auto proto_ty = type_container_of(def->type, struct FunctionProtoType);

    struct ir_function *fn = codegen_get_function(ctx, &def->decl);
    if (!fn) {
        enum ir_linkage linkage;
        if (def->body == nullptr) {
            linkage = IR_LINKAGE_IMPORT;
        } else if (def->is_static) {
            linkage = IR_LINKAGE_LOCAL;
        } else if (def->is_extern) {
            linkage = IR_LINKAGE_EXPORT;
        } else if (def->is_inline) {
            linkage = IR_LINKAGE_INLINE;
        } else {
            linkage = IR_LINKAGE_EXPORT;
        }

        const char *name = sv_strdup(&ctx->arena, def->symbol);
        struct ir_signature *sig = codegen_function_signature(ctx, proto_ty);

        fn = ir_module_function(ctx->module, sig, name, linkage);
        codegen_put_function(ctx, &def->decl, fn);
    }

    return fn;
}

struct ir_global *codegen_get_or_create_global(struct codegen *ctx, struct VarDecl *var_decl)
{
    struct Redecl *redecl = redecl_definition(&var_decl->redecl);
    auto def = container_of(redecl, struct VarDecl, redecl);

    struct ir_global *global = codegen_get_global(ctx, &def->decl);
    if (!global) {
        struct ir_type *init_ty = codegen_type(ctx, def->type);
        const char *name = sv_strdup(&ctx->arena, def->symbol);

        enum ir_linkage linkage;
        if (def->is_static) {
            linkage = IR_LINKAGE_LOCAL;
        } else if (def->is_extern) {
            linkage = IR_LINKAGE_IMPORT;
        } else {
            linkage = IR_LINKAGE_EXPORT;
        }

        struct ir_const *init = nullptr;
        if (def->expr) {
            init = codegen_constexpr(ctx, def->expr);
        } else if (!def->is_extern) {
            init = codegen_constzero(ctx, def->type);
        }

        global = ir_module_global(ctx->module, name, init_ty, init, linkage, false);
        codegen_put_global(ctx, &def->decl, global);
    }

    return global;
}

void codegen_decl(struct codegen *ctx, struct Decl *base)
{
    switch (base->kind) {
    case FunctionDecl: {
        auto decl = container_of(base, struct FunctionDecl, decl);
        if (!decl->body)
            break;

        assert(IsFunctionProtoType(decl->type));
        auto proto_ty = type_container_of(decl->type, struct FunctionProtoType);

        struct ir_function *fn = codegen_get_or_create_function(ctx, decl);
        codegen_enter_function(ctx, fn);

        struct ir_block *entry = ir_block_new(ctx->builder, 0, nullptr);
        ir_block_append(ctx->builder, entry);

        struct abi_type abi;
        codegen_classify_return(ctx, proto_ty->return_ty, &abi);

        size_t arg_index = 0;
        struct QualType *return_ty = type_canonical(ctx->ast, proto_ty->return_ty);

        if (abi.kind == ABI_ARGUMENT_INDIRECT) {
            ctx->fn_return = ir_block_param(ctx->builder, entry, arg_index++);
        } else if (IsAggregateType(return_ty)) {
            ctx->fn_return = ir_alloca(ctx->builder, codegen_type(ctx, return_ty));
        }

        struct ParmVarDecl *it;
        list_for_each_entry (it, &decl->params, node) {
            struct QualType *canon = type_canonical(ctx->ast, it->type);
            if (IsVoidType(canon))
                continue;

            struct ir_value *alloca = codegen_argument_store(ctx, entry, it->type, &arg_index);
            codegen_put_value(ctx, &it->decl, alloca);
        }

        codegen_stmt(ctx, decl->body);

        if (abi.kind == ABI_ARGUMENT_INDIRECT || IsVoidType(return_ty)) {
            ir_return(ctx->builder, nullptr);
        } else {
            struct ir_value *zero = codegen_zero(ctx, return_ty);
            ir_return(ctx->builder, zero);
        }

        codegen_leave_function(ctx);
        break;
    }

    case VarDecl: {
        auto decl = container_of(base, struct VarDecl, decl);
        if (decl->is_constexpr)
            break;

        if (decl->is_extern && !decl->expr)
            break;

        codegen_get_or_create_global(ctx, decl);
        break;
    }

    case EnumDecl:
    case RecordDecl:
    case StaticAssertDecl:
    case TypedefDecl:
        break;

    default:
        unreachable();
    }
}
