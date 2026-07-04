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

static inline struct IrValue *codegen_return_value(struct codegen *ctx, struct QualType *return_ty)
{
    struct IrValue *alloca = ctx->fn_return;

    if (IsAggregateType(return_ty))
        return codegen_load_return(ctx, return_ty, alloca);

    struct IrBlock *current = ctx->builder.current;
    if (!current)
        return codegen_load_return(ctx, return_ty, alloca);

    struct IrInst *last = list_last_entry_or_null(&current->insts, struct IrInst, node);
    if (!last)
        return codegen_load_return(ctx, return_ty, alloca);

    if (last->kind != IR_INST_STORE)
        return codegen_load_return(ctx, return_ty, alloca);

    auto store = container_of(last, struct StoreInst, inst);
    if (store->ptr != alloca)
        return codegen_load_return(ctx, return_ty, alloca);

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

    struct IrValue *value = codegen_return_value(ctx, canon);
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

        bool is_asm_label;
        const char *name = codegen_global_name(ctx, &def->redecl, &is_asm_label);
        struct IrType *type = codegen_memory_type(ctx, def->type);

        struct IrValue *init = nullptr;
        if (def->expr) {
            init = codegen_constexpr(ctx, def->expr);
        } else if (!def->is_extern) {
            init = ir_value_zero(ctx->module, type);
        }

        global = ir_module_global(ctx->module, name, type, init, linkage, false, is_asm_label);
        codegen_put_global(ctx, &def->decl, global);
    }

    return global;
}

static inline bool should_defer_function(struct FunctionDecl *decl)
{
    return decl->body && decl->is_static;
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
            linkage = IR_LINKAGE_IMPORT;
        } else {
            linkage = IR_LINKAGE_EXPORT;
        }

        bool mangling = false;
        const char *name = codegen_builtin_function_name(def->symbol);

        if (!name) {
            name = codegen_global_name(ctx, &def->redecl, &mangling);
        }

        struct IrSignature *sig = codegen_function_signature(ctx, proto_ty, def->is_noreturn);
        fn = ir_module_function(ctx->module, sig, name, linkage, mangling);

        if (should_defer_function(def))
            codegen_put_deferred(ctx, def);

        codegen_put_function(ctx, &def->decl, fn);
    }

    return fn;
}

static inline void codegen_enter_function(struct codegen *ctx, struct FunctionDecl *fn_decl)
{
    struct IrFunction *fn = codegen_get_or_create_function(ctx, fn_decl);
    ir_builder_init(&ctx->builder, ctx->module, fn);

    ctx->fn_decl = fn_decl;
    ctx->fn_return_block = codegen_block_new(ctx);
}

static inline void codegen_leave_function(struct codegen *ctx)
{
    ctx->fn_decl = nullptr;
    ctx->fn_return = nullptr;
    ctx->fn_return_block = nullptr;
    ir_builder_dispose(&ctx->builder);
}

static void codegen_function_body(struct codegen *ctx, struct FunctionDecl *decl)
{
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
        ctx->fn_return = ir_emit_alloca(&ctx->builder, codegen_type(ctx, return_ty), type_alignof(ctx->ast, return_ty));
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
