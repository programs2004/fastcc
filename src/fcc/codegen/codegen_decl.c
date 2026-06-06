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
    ctx->fn_return_block = nullptr;
}

static size_t count_return_stmts(struct Stmt *base)
{
    switch (base->kind) {
    case ReturnStmt:
        return 1;

    case AttributedStmt: {
        auto stmt = container_of(base, struct AttributedStmt, stmt);
        return count_return_stmts(stmt->Sub);
    }

    case CompoundStmt: {
        auto stmt = container_of(base, struct CompoundStmt, stmt);
        size_t count = 0;

        struct Stmt *it;
        list_for_each_entry (it, &stmt->stmts, node) {
            count += count_return_stmts(it);
        }

        return count;
    }

    case DoStmt: {
        auto stmt = container_of(base, struct DoStmt, stmt);
        return count_return_stmts(stmt->body);
    }

    case ForStmt: {
        auto stmt = container_of(base, struct ForStmt, stmt);
        return count_return_stmts(stmt->body);
    }

    case IfStmt: {
        auto stmt = container_of(base, struct IfStmt, stmt);
        size_t count = count_return_stmts(stmt->then_stmt);

        if (stmt->else_stmt) {
            count += count_return_stmts(stmt->else_stmt);
        }

        return count;
    }

    case LabelStmt: {
        auto stmt = container_of(base, struct LabelStmt, stmt);
        return count_return_stmts(stmt->Sub);
    }

    case CaseStmt: {
        auto stmt = container_of(base, struct CaseStmt, stmt);
        return count_return_stmts(stmt->Sub);
    }

    case DefaultStmt: {
        auto stmt = container_of(base, struct DefaultStmt, stmt);
        return count_return_stmts(stmt->Sub);
    }

    case SwitchStmt: {
        auto stmt = container_of(base, struct SwitchStmt, stmt);
        return count_return_stmts(stmt->body);
    }

    case WhileStmt: {
        auto stmt = container_of(base, struct WhileStmt, stmt);
        return count_return_stmts(stmt->body);
    }

    default:
        return 0;
    }
}

static bool stmt_may_fallthrough(struct Stmt *base)
{
    switch (base->kind) {
    case ReturnStmt:
        return false;

    case AttributedStmt: {
        auto stmt = container_of(base, struct AttributedStmt, stmt);
        return stmt_may_fallthrough(stmt->Sub);
    }

    case CompoundStmt: {
        auto stmt = container_of(base, struct CompoundStmt, stmt);

        struct Stmt *it;
        list_for_each_entry (it, &stmt->stmts, node) {
            if (!stmt_may_fallthrough(it))
                return false;
        }

        return true;
    }

    case IfStmt: {
        auto stmt = container_of(base, struct IfStmt, stmt);
        if (!stmt->else_stmt)
            return true;

        return stmt_may_fallthrough(stmt->then_stmt) || stmt_may_fallthrough(stmt->else_stmt);
    }

    case LabelStmt: {
        auto stmt = container_of(base, struct LabelStmt, stmt);
        return stmt_may_fallthrough(stmt->Sub);
    }

    case CaseStmt: {
        auto stmt = container_of(base, struct CaseStmt, stmt);
        return stmt_may_fallthrough(stmt->Sub);
    }

    case DefaultStmt: {
        auto stmt = container_of(base, struct DefaultStmt, stmt);
        return stmt_may_fallthrough(stmt->Sub);
    }

    default:
        return true;
    }
}

static inline bool codegen_return_block_required(struct Stmt *body)
{
    size_t num_returns = count_return_stmts(body);
    return num_returns > 1 || (num_returns == 1 && stmt_may_fallthrough(body));
}

static inline void codegen_return_block(struct codegen *ctx, struct QualType *return_ty)
{
    struct QualType *canon = type_canonical(ctx->ast, return_ty);

    struct abi_type abi;
    codegen_classify_return(ctx, canon, &abi);

    if (ctx->fn_return_block) {
        if (ir_block_current(ctx->builder) != ctx->fn_return_block) {
            ir_br(ctx->builder, ctx->fn_return_block, nullptr);
            ir_block_append(ctx->builder, ctx->fn_return_block);
        }

        codegen_return(ctx, canon, ctx->fn_return);
    } else {
        if (abi.kind == ABI_TYPE_INDIRECT || IsVoidType(canon)) {
            ir_return(ctx->builder, nullptr);
        } else {
            struct ir_value *zero = codegen_zero(ctx, canon);
            ir_return(ctx->builder, zero);
        }
    }
}

static void codegen_store_params(struct codegen *ctx, struct FunctionDecl *decl, struct ir_block *entry,
                                 size_t params_idx, bool coerce)
{
    struct ParmVarDecl *it = nullptr;
    while ((it = params_next(ctx->ast, it, decl))) {
        struct abi_type abi;
        codegen_classify_argument(ctx, it->type, &abi);

        bool is_coerce = (abi.kind == ABI_TYPE_COERCE);
        if (is_coerce == coerce) {
            struct ir_value *value = ir_block_param(ctx->builder, entry, params_idx);
            struct ir_value *alloca = codegen_argument_store(ctx, it->type, value);
            codegen_put_value(ctx, &it->decl, alloca);
        }

        params_idx++;
    }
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

        fn = ir_module_function(ctx->module, sig, name, linkage, def->is_noreturn);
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
            init = codegen_global_expr(ctx, def->expr);
        } else if (!def->is_extern) {
            init = codegen_global_zero(ctx, def->type);
        }

        const char *name = sv_strdup(&ctx->arena, def->symbol);
        struct ir_type *type = codegen_memory_type(ctx, def->type);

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

        assert(IsFunctionProtoType(decl->type));
        auto proto_ty = type_container_of(decl->type, struct FunctionProtoType);

        struct ir_function *fn = codegen_get_or_create_function(ctx, decl);
        codegen_enter_function(ctx, fn);

        struct ir_block *entry = ir_block_new(ctx->builder, 0, nullptr);
        ir_block_append(ctx->builder, entry);

        struct abi_type abi;
        codegen_classify_return(ctx, proto_ty->return_ty, &abi);

        if (codegen_return_block_required(decl->body)) {
            ctx->fn_return_block = ir_block_new(ctx->builder, 0, nullptr);
        }

        size_t params_idx = 0;
        struct QualType *return_ty = type_canonical(ctx->ast, proto_ty->return_ty);

        if (abi.kind == ABI_TYPE_INDIRECT) {
            ctx->fn_return = ir_block_param(ctx->builder, entry, params_idx++);
        } else if (ctx->fn_return_block && !IsVoidType(return_ty)) {
            ctx->fn_return = ir_alloca(ctx->builder, codegen_type(ctx, return_ty), type_alignof(ctx->ast, return_ty));
        } else if (IsAggregateType(return_ty)) {
            ctx->fn_return = codegen_alloca(ctx, return_ty);
        }

        codegen_store_params(ctx, decl, entry, params_idx, true);
        codegen_store_params(ctx, decl, entry, params_idx, false);

        codegen_stmt_to(ctx, decl->body, ctx->fn_return_block);
        codegen_return_block(ctx, return_ty);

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
