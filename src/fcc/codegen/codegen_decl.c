#include "codegen_decl.h"
#include "codegen_expr.h"
#include "codegen_stmt.h"
#include "codegen_type.h"

#include <assert.h>

static void codegen_enter_function(struct codegen *ctx, struct FunctionDecl *fn_decl)
{
    struct IrFunction *fn = codegen_get_or_create_function(ctx, fn_decl);
    ir_builder_init(&ctx->builder, ctx->module, fn);

    ctx->fn_decl = fn_decl;
    ctx->fn_return_block = codegen_block_new(ctx);
}

static void codegen_leave_function(struct codegen *ctx)
{
    ctx->fn_decl = nullptr;
    ctx->fn_return = nullptr;
    ctx->fn_return_block = nullptr;
    ir_builder_dispose(&ctx->builder);
}

static inline struct IrValue *codegen_return_value(struct codegen *ctx, struct QualType *return_ty, struct IrType *type)
{
    struct IrValue *alloca = ctx->fn_return;
    size_t align = type_alignof(ctx->ast, return_ty);

    if (IsAggregateType(return_ty))
        return ir_emit_load(&ctx->builder, type, alloca, 0, align);

    struct IrBlock *current = ctx->builder.current;
    if (!current)
        return ir_emit_load(&ctx->builder, type, alloca, 0, align);

    struct IrInst *last = list_last_entry_or_null(&current->insts, struct IrInst, node);
    if (!last)
        return ir_emit_load(&ctx->builder, type, alloca, 0, align);

    if (last->kind != IR_INST_STORE)
        return ir_emit_load(&ctx->builder, type, alloca, 0, align);

    auto store = container_of(last, struct StoreInst, inst);
    if (store->ptr != alloca)
        return ir_emit_load(&ctx->builder, type, alloca, 0, align);

    ir_block_unlink(current, last);
    if (alloca->num_uses == 0) {
        auto value = container_of(alloca, struct IrInstValue, value);
        ir_block_unlink(current, value->inst);
    }

    return store->src;
}

static inline void codegen_return(struct codegen *ctx, struct QualType *return_ty)
{
    struct QualType *canon = type_canonical(ctx->ast, return_ty);
    if (IsVoidType(canon)) {
        ir_emit_return(&ctx->builder, nullptr);
        return;
    }

    struct abi_type abi;
    codegen_classify_return(ctx, canon, &abi);

    if (abi.kind == ABI_TYPE_INDIRECT) {
        ir_emit_return(&ctx->builder, nullptr);
        return;
    }

    struct IrValue *value = codegen_return_value(ctx, canon, abi.type);
    ir_emit_return(&ctx->builder, value);
}

static inline void codegen_return_block(struct codegen *ctx)
{
    struct IrBlock *bb_return = ctx->fn_return_block;
    struct IrBlock *bb_current = ctx->builder.current;
    struct IrBlockPred *bb_pred = list_first_entry_or_null(&bb_return->preds, struct IrBlockPred, node);

    if (bb_current) {
        if (!bb_pred || list_empty(&bb_current->insts)) {
            ir_block_replace(bb_return, bb_current);
        } else {
            codegen_block(ctx, bb_return);
        }
        return;
    }

    if (bb_pred && list_is_last(&bb_pred->node, &bb_return->preds)) {
        ir_builder_switch(&ctx->builder, bb_pred->block);
        ir_block_unlink(bb_pred->block, list_last_entry_or_null(&bb_pred->block->insts, struct IrInst, node));
        return;
    }

    codegen_block(ctx, bb_return);
}

static void codegen_store_params(struct codegen *ctx, struct FunctionDecl *decl, struct IrParamValue *param,
                                 bool coerce)
{
    struct ParmVarDecl *it = nullptr;
    while ((it = params_next(ctx->ast, it, decl))) {
        struct abi_type abi;
        codegen_classify_argument(ctx, it->type, &abi);

        bool is_coerce = (abi.kind == ABI_TYPE_COERCE);
        if (is_coerce == coerce) {
            struct IrValue *alloca = codegen_argument_store(ctx, it->type, &param->value);
            codegen_put_value(ctx, &it->decl, alloca);
        }

        param = list_next_entry(param, node);
    }
}

struct IrFunction *codegen_get_or_create_function(struct codegen *ctx, struct FunctionDecl *fn_decl)
{
    struct Redecl *redecl = redecl_definition(&fn_decl->redecl);
    auto def = container_of(redecl, struct FunctionDecl, redecl);

    assert(IsFunctionProtoType(def->type));
    auto proto_ty = type_container_of(def->type, struct FunctionProtoType);

    struct IrFunction *fn = codegen_get_function(ctx, &def->decl);
    if (!fn) {
        enum IrLinkageKind linkage;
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

        const char *name = sv_cstr(&ctx->arena, def->symbol);
        struct IrSignature *sig = codegen_function_signature(ctx, proto_ty, def->is_noreturn);

        fn = ir_module_function(ctx->module, sig, name, linkage);
        codegen_put_function(ctx, &def->decl, fn);
    }

    return fn;
}

struct IrGlobal *codegen_get_or_create_global(struct codegen *ctx, struct VarDecl *var_decl)
{
    struct Redecl *redecl = redecl_definition(&var_decl->redecl);
    auto def = container_of(redecl, struct VarDecl, redecl);

    struct IrGlobal *global = codegen_get_global(ctx, &def->decl);
    if (!global) {
        enum IrLinkageKind linkage;
        if (def->is_static) {
            linkage = IR_LINKAGE_LOCAL;
        } else if (def->is_extern) {
            linkage = IR_LINKAGE_IMPORT;
        } else {
            linkage = IR_LINKAGE_EXPORT;
        }

        const char *name = sv_cstr(&ctx->arena, def->symbol);
        struct IrType *type = codegen_memory_type(ctx, def->type);

        struct IrValue *init = nullptr;
        if (def->expr) {
            init = codegen_constexpr(ctx, def->expr);
        } else if (!def->is_extern) {
            init = ir_value_zero(ctx->module, type);
        }

        global = ir_module_global(ctx->module, name, type, init, linkage, false);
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

        codegen_enter_function(ctx, decl);

        assert(IsFunctionProtoType(decl->type));
        auto proto_ty = type_container_of(decl->type, struct FunctionProtoType);

        struct IrBlock *entry = codegen_block_new(ctx);
        codegen_block(ctx, entry);

        struct abi_type abi;
        codegen_classify_return(ctx, proto_ty->return_ty, &abi);

        struct QualType *return_ty = type_canonical(ctx->ast, proto_ty->return_ty);
        struct IrParamValue *param = list_first_entry_or_null(&entry->params, struct IrParamValue, node);

        if (abi.kind == ABI_TYPE_INDIRECT) {
            ctx->fn_return = &param->value;
            param = list_next_entry(param, node);
        } else if (IsAggregateType(return_ty)) {
            ctx->fn_return = codegen_alloca(ctx, return_ty);
        } else if (!IsVoidType(return_ty)) {
            ctx->fn_return =
                ir_emit_alloca(&ctx->builder, codegen_type(ctx, return_ty), type_alignof(ctx->ast, return_ty));
        }

        if (!sv_strcmp(decl->symbol, sv("main"))) {
            struct IrValue *zero = ir_value_zero(ctx->module, codegen_type(ctx, return_ty));
            codegen_store(ctx, return_ty, ctx->fn_return, zero);
        }

        codegen_store_params(ctx, decl, param, true);
        codegen_store_params(ctx, decl, param, false);
        codegen_stmt(ctx, decl->body);

        codegen_return_block(ctx);
        codegen_return(ctx, return_ty);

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
