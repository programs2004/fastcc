#include "parser.h"

#include "parser_decl.h"

void InitFunctionScope(struct FunctionScope *ctx, struct FunctionDecl *fn_decl)
{
    ctx->fn_decl = fn_decl;
    ctx->resolved = RB_ROOT;
    ctx->unresolved = RB_ROOT;

    if (fn_decl == nullptr) {
        ctx->scope = nullptr;
    }
}

static void diagnose_redefinition(struct parser *ctx, struct Decl *new, struct Decl *old)
{
    if (new->kind != old->kind) {
        report_error(ctx->report, new->Loc, "redefinition of '%S' as different kind of symbol", new->symbol);
        return;
    }

    switch (new->kind) {
    case EnumConstantDecl:
        report_error(ctx->report, new->Loc, "redefinition of enumerator '%S'", new->symbol);
        return;

    case FunctionDecl:
        report_error(ctx->report, new->Loc, "conflicting types for '%S'", new->symbol);
        return;

    case ParmVarDecl:
        report_error(ctx->report, new->Loc, "redefinition of parameter '%S'", new->symbol);
        return;

    case TypedefDecl: {
        auto new_decl = container_of(new, struct TypedefDecl, decl);
        auto old_decl = container_of(old, struct TypedefDecl, decl);

        report_error(ctx->report, new->Loc, "typedef redefinition with different types ('%T' vs '%T')", new_decl->type,
                     old_decl->type);
        return;
    }

    case VarDecl: {
        auto new_decl = container_of(new, struct VarDecl, decl);
        auto old_decl = container_of(old, struct VarDecl, decl);

        if (type_equals(ctx->ast, new_decl->type, old_decl->type)) {
            report_error(ctx->report, new->Loc, "redefinition of '%S'", new->symbol);
        } else {
            report_error(ctx->report, new->Loc, "redefinition of '%S' with a different type: '%T' vs '%T'", new->symbol,
                         new_decl->type, old_decl->type);
        }
        return;
    }

    default:
        report_error(ctx->report, new->Loc, "redefinition of '%S'", new->symbol);
        return;
    }
}

static bool scope_put_root(struct parser *ctx, struct rb_root *root, struct Decl *node)
{
    struct rb_node *parent = nullptr;
    struct rb_node **new = &root->rb_node;

    while (*new) {
        parent = *new;
        struct Decl *data = rb_entry(*new, struct Decl, rb_node);

        int c = sv_strcmp(node->symbol, data->symbol);
        if (c < 0) {
            new = &(*new)->rb_left;
        } else if (c > 0) {
            new = &(*new)->rb_right;
        } else {
            // todo: move redeclaration diagnostics from the parser to AST creation.
            if (node->kind == EnumConstantDecl) {
                diagnose_redefinition(ctx, node, data);
                return false;
            }

            if (!decl_equal(ctx->ast, node, data)) {
                diagnose_redefinition(ctx, node, data);
                return false;
            }

            if (node->kind == VarDecl) {
                auto new = container_of(node, struct VarDecl, decl);
                auto old = container_of(data, struct VarDecl, decl);

                bool is_extern = new->is_extern && old->is_extern;
                if (!is_extern && ctx->fn_scope.fn_decl) {
                    diagnose_redefinition(ctx, node, data);
                    return false;
                }

                if (new->is_definition && old->is_definition) {
                    if (old->expr) {
                        new->is_definition = false;
                    } else {
                        old->is_definition = false;
                    }
                }

                redecl_merge(&new->redecl, &old->redecl);
            } else if (node->kind == FunctionDecl) {
                auto new = container_of(node, struct FunctionDecl, decl);
                auto old = container_of(data, struct FunctionDecl, decl);
                redecl_merge(&new->redecl, &old->redecl);
            } else if (node->kind == EnumDecl) {
                auto new = container_of(node, struct EnumDecl, decl);
                auto old = container_of(data, struct EnumDecl, decl);
                redecl_merge(&new->redecl, &old->redecl);
            } else if (node->kind == RecordDecl) {
                auto new = container_of(node, struct RecordDecl, decl);
                auto old = container_of(data, struct RecordDecl, decl);
                redecl_merge(&new->redecl, &old->redecl);
            }

            rb_replace_node(&data->rb_node, &node->rb_node, root);
            return true;
        }
    }

    rb_link_node(&node->rb_node, parent, new);
    rb_insert_color(&node->rb_node, root);
    return true;
}

static struct Decl *scope_get_root(struct rb_root *root, struct sv symbol)
{
    struct rb_node *node = root->rb_node;
    while (node) {
        struct Decl *data = rb_entry(node, struct Decl, rb_node);

        int c = sv_strcmp(symbol, data->symbol);
        if (c < 0)
            node = node->rb_left;
        else if (c > 0)
            node = node->rb_right;
        else
            return data;
    }

    return nullptr;
}

void parser_push(struct parser *ctx)
{
    struct Scope *new = arena_bump(&ctx->arena, sizeof *new);
    new->tag = RB_ROOT;
    new->ident = RB_ROOT;
    new->swctx = nullptr;
    new->jump.scope_break = false;
    new->jump.scope_continue = false;

    new->nrvo = nullptr;
    INIT_LIST_HEAD(&new->nrvos);

    struct Scope *prev = ctx->fn_scope.scope;
    new->prev = prev;

    if (prev != nullptr) {
        new->swctx = prev->swctx;
        new->jump.scope_break = prev->jump.scope_break;
        new->jump.scope_continue = prev->jump.scope_continue;
    }

    ctx->fn_scope.scope = new;
}

static bool scope_lookup(struct Scope *scope, struct VarDecl *decl)
{
    struct VarDecl *it;
    list_for_each_entry (it, &scope->nrvos, nrvo) {
        if (it == decl)
            return true;
    }

    return false;
}

static void scope_complete(struct Scope *scope)
{
    struct VarDecl *nrvo = scope->nrvo;
    if (!nrvo)
        return;

    if (scope_lookup(scope, nrvo)) {
        nrvo->is_nrvo = true;
    }

    if (scope->prev) {
        scope->prev->nrvo = nrvo;
    }
}

void parser_update_nrvo(struct parser *ctx, struct VarDecl *decl)
{
    struct Scope *scope = ctx->fn_scope.scope;
    for (struct Scope *it = scope; it; it = it->prev) {
        bool found = scope_lookup(it, decl);
        INIT_LIST_HEAD(&it->nrvos);

        if (found) {
            scope->nrvo = decl;
            list_add_tail(&decl->nrvo, &it->nrvos);
        }
    }
}

void parser_pop(struct parser *ctx)
{
    struct Scope *scope = ctx->fn_scope.scope;
    scope_complete(scope);
    ctx->fn_scope.scope = scope->prev;
}

bool parser_put(struct parser *ctx, struct sv symbol, struct Decl *decl, enum Namespace namespace)
{
    struct Scope *scope = ctx->fn_scope.scope;
    switch (namespace) {
    case NS_TAG:
        return scope_put_root(ctx, &scope->tag, decl);

    case NS_IDENT: {
        bool inserted = scope_put_root(ctx, &scope->ident, decl);
        if (inserted && decl->kind == VarDecl) {
            auto var = container_of(decl, struct VarDecl, decl);
            list_add_tail(&var->nrvo, &scope->nrvos);
        }

        return inserted;
    }

    case NS_LABEL_RESOLVED:
        struct Decl *unresolved = scope_get_root(&ctx->fn_scope.unresolved, symbol);
        if (unresolved) {
            rb_erase(&decl->rb_node, &ctx->fn_scope.unresolved);
        }

        return scope_put_root(ctx, &ctx->fn_scope.resolved, decl);

    case NS_LABEL_UNRESOLVED:
        return scope_put_root(ctx, &ctx->fn_scope.unresolved, decl);

    default:
        unreachable();
    }
}

struct Decl *parser_get(struct parser *ctx, struct sv symbol, enum Namespace namespace)
{
    switch (namespace) {
    case NS_TAG: {
        struct Scope *scope = ctx->fn_scope.scope;
        while (scope) {
            struct Decl *found = scope_get_root(&scope->tag, symbol);
            if (found)
                return found;

            scope = scope->prev;
        }

        return nullptr;
    }

    case NS_IDENT: {
        struct Scope *scope = ctx->fn_scope.scope;
        while (scope) {
            struct Decl *found = scope_get_root(&scope->ident, symbol);
            if (found)
                return found;

            scope = scope->prev;
        }

        return nullptr;
    }

    case NS_LABEL_RESOLVED:
        return scope_get_root(&ctx->fn_scope.resolved, symbol);

    case NS_LABEL_UNRESOLVED:
        return scope_get_root(&ctx->fn_scope.unresolved, symbol);

    default:
        unreachable();
    }
}

static inline void builtin_fn_proto(struct parser *ctx, struct sv fn_sym, struct QualType *ret_ty, bool is_vararg,
                                    size_t num_params, ...)
{
    va_list ap;
    va_start(ap);

    LIST_HEAD(attrs);
    LIST_HEAD(params);
    LIST_HEAD(param_tys);

    for (size_t i = 0; i < num_params; i++) {
        auto param_ty = va_arg(ap, struct QualType *);

        struct Decl *param = CreateParmVarDecl(ctx->ast, BuiltinLoc, sv(""), param_ty, &attrs, false);
        list_add_tail(&param->node, &params);

        struct QualType *dup = type_dup(ctx->ast, param_ty);
        list_add_tail(&dup->node, &param_tys);
    }

    va_end(ap);

    struct QualType *func_ty = CreateFunctionProtoType(ctx->ast, ret_ty, &param_tys, is_vararg);
    struct Decl *fn_decl =
        CreateFunctionDecl(ctx->ast, BuiltinLoc, fn_sym, func_ty, &params, &attrs, false, true, false, false);
    parser_put(ctx, fn_sym, fn_decl, NS_IDENT);
}

void parser_init(struct parser *ctx, struct report *report, struct lexer *lexer, struct ASTContext *ast)
{
    ctx->ast = ast;
    ctx->lexer = lexer;
    ctx->report = report;

    arena_init(&ctx->arena);
    InitFunctionScope(&ctx->fn_scope, nullptr);

    parser_push(ctx);

    struct QualType *Bool = GetBoolType(ctx->ast);
    struct QualType *Char = GetCharType(ctx->ast);
    struct QualType *UChar = GetUCharType(ctx->ast);
    struct QualType *WChar = GetWCharType(ctx->ast);
    struct QualType *UShort = GetUShortType(ctx->ast);
    struct QualType *Int = GetIntType(ctx->ast);
    struct QualType *UInt = GetUIntType(ctx->ast);
    struct QualType *Long = GetLongType(ctx->ast);
    struct QualType *LongLong = GetLongLongType(ctx->ast);
    struct QualType *ULong = GetULongType(ctx->ast);
    struct QualType *ULongLong = GetULongLongType(ctx->ast);
    struct QualType *Float = GetFloatType(ctx->ast);
    struct QualType *Double = GetDoubleType(ctx->ast);
    struct QualType *LongDouble = GetLongDoubleType(ctx->ast);
    struct QualType *Float16 = GetFloat16Type(ctx->ast);
    struct QualType *Float128 = GetFloat128Type(ctx->ast);
    struct QualType *Size = GetSizeType(ctx->ast);
    struct QualType *Void = GetVoidType(ctx->ast);
    struct QualType *VaList = GetVaListType(ctx->ast);

    struct QualType *CharPtr = CreatePointerType(ctx->ast, Char);
    struct QualType *UCharPtr = CreatePointerType(ctx->ast, UChar);
    struct QualType *WCharPtr = CreatePointerType(ctx->ast, WChar);
    struct QualType *VoidPtr = CreatePointerType(ctx->ast, Void);
    struct QualType *FloatPtr = CreatePointerType(ctx->ast, Float);
    struct QualType *DoublePtr = CreatePointerType(ctx->ast, Double);
    struct QualType *LongDoublePtr = CreatePointerType(ctx->ast, LongDouble);
    struct QualType *Float16Ptr = CreatePointerType(ctx->ast, Float16);
    struct QualType *Float128Ptr = CreatePointerType(ctx->ast, Float128);

    struct QualType *ConstChar = CreateQualType(ctx->ast, Char->base, TQ_CONST);
    struct QualType *ConstWChar = CreateQualType(ctx->ast, WChar->base, TQ_CONST);
    struct QualType *ConstVoid = CreateQualType(ctx->ast, Void->base, TQ_CONST);
    struct QualType *ConstVolatileVoid = CreateQualType(ctx->ast, Void->base, TQ_CONST | TQ_VOLATILE);
    struct QualType *ConstCharPtr = CreatePointerType(ctx->ast, ConstChar);
    struct QualType *ConstWCharPtr = CreatePointerType(ctx->ast, ConstWChar);
    struct QualType *ConstVoidPtr = CreatePointerType(ctx->ast, ConstVoid);
    struct QualType *ConstVolatileVoidPtr = CreatePointerType(ctx->ast, ConstVolatileVoid);

    builtin_fn_proto(ctx, sv("__arithmetic_fence"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_always_lock_free"), Bool, false, 2, Size, ConstVolatileVoidPtr);
    builtin_fn_proto(ctx, sv("__atomic_is_lock_free"), Bool, false, 2, Size, ConstVolatileVoidPtr);
    builtin_fn_proto(ctx, sv("__atomic_load_n"), VoidPtr, true, 1, ConstVoidPtr);
    builtin_fn_proto(ctx, sv("__atomic_store_n"), Void, true, 1, VoidPtr);
    builtin_fn_proto(ctx, sv("__builtin___memccpy_chk"), VoidPtr, false, 5, VoidPtr, ConstVoidPtr, Int, Size, Size);
    builtin_fn_proto(ctx, sv("__builtin___memcpy_chk"), VoidPtr, false, 4, VoidPtr, ConstVoidPtr, Size, Size);
    builtin_fn_proto(ctx, sv("__builtin___memmove_chk"), VoidPtr, false, 4, VoidPtr, ConstVoidPtr, Size, Size);
    builtin_fn_proto(ctx, sv("__builtin___memset_chk"), VoidPtr, false, 4, VoidPtr, Int, Size, Size);
    builtin_fn_proto(ctx, sv("__builtin___snprintf_chk"), Int, true, 5, CharPtr, Size, Int, Size, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin___sprintf_chk"), Int, true, 4, CharPtr, Int, Size, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin___stpcpy_chk"), CharPtr, false, 3, CharPtr, ConstCharPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin___stpncpy_chk"), CharPtr, false, 4, CharPtr, ConstCharPtr, Size, Size);
    builtin_fn_proto(ctx, sv("__builtin___strcat_chk"), CharPtr, false, 3, CharPtr, ConstCharPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin___strcpy_chk"), CharPtr, false, 3, CharPtr, ConstCharPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin___strlcat_chk"), Size, false, 4, CharPtr, ConstCharPtr, Size, Size);
    builtin_fn_proto(ctx, sv("__builtin___strlcpy_chk"), Size, false, 4, CharPtr, ConstCharPtr, Size, Size);
    builtin_fn_proto(ctx, sv("__builtin___strncat_chk"), CharPtr, false, 4, CharPtr, ConstCharPtr, Size, Size);
    builtin_fn_proto(ctx, sv("__builtin___strncpy_chk"), CharPtr, false, 4, CharPtr, ConstCharPtr, Size, Size);
    builtin_fn_proto(ctx, sv("__builtin___vsnprintf_chk"), Int, false, 6, CharPtr, Size, Int, Size, ConstCharPtr,
                     VaList);
    builtin_fn_proto(ctx, sv("__builtin___vsprintf_chk"), Int, false, 5, CharPtr, Int, Size, ConstCharPtr, VaList);
    builtin_fn_proto(ctx, sv("__builtin_abs"), Int, false, 1, Int);
    builtin_fn_proto(ctx, sv("__builtin_acos"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_acosf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_acosf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_acosf16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_acosh"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_acoshf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_acoshf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_acoshl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_acosl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_add_overflow"), Bool, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_addc"), UInt, false, 4, UInt, UInt, UInt, CreatePointerType(ctx->ast, UInt));
    builtin_fn_proto(ctx, sv("__builtin_addcb"), UChar, false, 4, UChar, UChar, UChar, UCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_addcl"), ULong, false, 4, ULong, ULong, ULong,
                     CreatePointerType(ctx->ast, ULong));
    builtin_fn_proto(ctx, sv("__builtin_addcll"), ULongLong, false, 4, ULongLong, ULongLong, ULongLong,
                     CreatePointerType(ctx->ast, ULongLong));
    builtin_fn_proto(ctx, sv("__builtin_addcs"), UShort, false, 4, UShort, UShort, UShort,
                     CreatePointerType(ctx->ast, UShort));
    builtin_fn_proto(ctx, sv("__builtin_addressof"), VoidPtr, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_align_down"), VoidPtr, false, 2, ConstVoidPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_align_up"), VoidPtr, false, 2, ConstVoidPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_asin"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_asinf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_asinf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_asinf16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_asinh"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_asinhf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_asinhf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_asinhl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_asinl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_assume"), Void, false, 1, Bool);
    builtin_fn_proto(ctx, sv("__builtin_assume_aligned"), VoidPtr, true, 2, ConstVoidPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_assume_separate_storage"), Void, false, 2, ConstVolatileVoidPtr,
                     ConstVolatileVoidPtr);
    builtin_fn_proto(ctx, sv("__builtin_atan"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_atan2"), Double, false, 2, Double, Double);
    builtin_fn_proto(ctx, sv("__builtin_atan2f"), Float, false, 2, Float, Float);
    builtin_fn_proto(ctx, sv("__builtin_atan2f128"), Float128, false, 2, Float128, Float128);
    builtin_fn_proto(ctx, sv("__builtin_atan2f16"), Float16, false, 2, Float16, Float16);
    builtin_fn_proto(ctx, sv("__builtin_atan2l"), LongDouble, false, 2, LongDouble, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_atanf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_atanf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_atanf16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_atanh"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_atanhf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_atanhf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_atanhl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_atanl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_bcmp"), Int, false, 3, ConstVoidPtr, ConstVoidPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_bitreverse16"), UShort, false, 1, UShort);
    builtin_fn_proto(ctx, sv("__builtin_bitreverse32"), UInt, false, 1, UInt);
    builtin_fn_proto(ctx, sv("__builtin_bitreverse64"), ULongLong, false, 1, ULongLong);
    builtin_fn_proto(ctx, sv("__builtin_bitreverse8"), UChar, false, 1, UChar);
    builtin_fn_proto(ctx, sv("__builtin_bitreverseg"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_bswap16"), UShort, false, 1, UShort);
    builtin_fn_proto(ctx, sv("__builtin_bswap32"), UInt, false, 1, UInt);
    builtin_fn_proto(ctx, sv("__builtin_bswap64"), ULongLong, false, 1, ULongLong);
    builtin_fn_proto(ctx, sv("__builtin_bswapg"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_c23_va_start"), Void, true, 1, VaList);
    builtin_fn_proto(ctx, sv("__builtin_char_memchr"), CharPtr, false, 3, ConstCharPtr, Int, Size);
    builtin_fn_proto(ctx, sv("__builtin_ceil"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_ceilf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_ceilf16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_classify_type"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_clrsb"), Int, false, 1, Int);
    builtin_fn_proto(ctx, sv("__builtin_clrsbl"), Int, false, 1, Long);
    builtin_fn_proto(ctx, sv("__builtin_clrsbll"), Int, false, 1, LongLong);
    builtin_fn_proto(ctx, sv("__builtin_clz"), Int, false, 1, UInt);
    builtin_fn_proto(ctx, sv("__builtin_clzg"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_clzl"), Int, false, 1, ULong);
    builtin_fn_proto(ctx, sv("__builtin_clzll"), Int, false, 1, ULongLong);
    builtin_fn_proto(ctx, sv("__builtin_clzs"), Int, false, 1, UShort);
    builtin_fn_proto(ctx, sv("__builtin_complex"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_constant_p"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_copysign"), Double, false, 2, Double, Double);
    builtin_fn_proto(ctx, sv("__builtin_copysignf"), Float, false, 2, Float, Float);
    builtin_fn_proto(ctx, sv("__builtin_copysignf128"), Float128, false, 2, Float128, Float128);
    builtin_fn_proto(ctx, sv("__builtin_copysignf16"), Float16, false, 2, Float16, Float16);
    builtin_fn_proto(ctx, sv("__builtin_copysignl"), LongDouble, false, 2, LongDouble, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_cos"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_cosf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_cosf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_cosf16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_cosh"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_coshf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_coshf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_coshf16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_coshl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_cosl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_ctz"), Int, false, 1, UInt);
    builtin_fn_proto(ctx, sv("__builtin_ctzg"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_ctzl"), Int, false, 1, ULong);
    builtin_fn_proto(ctx, sv("__builtin_ctzll"), Int, false, 1, ULongLong);
    builtin_fn_proto(ctx, sv("__builtin_ctzs"), Int, false, 1, UShort);
    builtin_fn_proto(ctx, sv("__builtin_dynamic_object_size"), Size, false, 2, ConstVoidPtr, Int);
    builtin_fn_proto(ctx, sv("__builtin_eh_return_data_regno"), Int, false, 1, Int);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_abs"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_add_sat"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_bitreverse"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_clmul"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_clzg"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_ctzg"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_fma"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_fshl"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_fshr"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_max"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_min"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_pdep"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_pext"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_popcount"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_sub_sat"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_expect_with_probability"), Long, false, 3, Long, Long, Double);
    builtin_fn_proto(ctx, sv("__builtin_expect"), Long, false, 2, Long, Long);
    builtin_fn_proto(ctx, sv("__builtin_fabs"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_fabsf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_fabsf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_fabsf16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_fabsl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_ffs"), Int, false, 1, Int);
    builtin_fn_proto(ctx, sv("__builtin_ffsl"), Int, false, 1, Long);
    builtin_fn_proto(ctx, sv("__builtin_ffsll"), Int, false, 1, LongLong);
    builtin_fn_proto(ctx, sv("__builtin_floor"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_floorf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_floorf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_floorf16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_floorl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_fmax"), Double, false, 2, Double, Double);
    builtin_fn_proto(ctx, sv("__builtin_fmaxf"), Float, false, 2, Float, Float);
    builtin_fn_proto(ctx, sv("__builtin_fmaxf128"), Float128, false, 2, Float128, Float128);
    builtin_fn_proto(ctx, sv("__builtin_fmaxf16"), Float16, false, 2, Float16, Float16);
    builtin_fn_proto(ctx, sv("__builtin_fmaximum_num"), Double, false, 2, Double, Double);
    builtin_fn_proto(ctx, sv("__builtin_fmaximum_numf"), Float, false, 2, Float, Float);
    builtin_fn_proto(ctx, sv("__builtin_fmaximum_numf128"), Float128, false, 2, Float128, Float128);
    builtin_fn_proto(ctx, sv("__builtin_fmaximum_numf16"), Float16, false, 2, Float16, Float16);
    builtin_fn_proto(ctx, sv("__builtin_fmaximum_numl"), LongDouble, false, 2, LongDouble, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_fmaxl"), LongDouble, false, 2, LongDouble, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_fmin"), Double, false, 2, Double, Double);
    builtin_fn_proto(ctx, sv("__builtin_fminf"), Float, false, 2, Float, Float);
    builtin_fn_proto(ctx, sv("__builtin_fminf128"), Float128, false, 2, Float128, Float128);
    builtin_fn_proto(ctx, sv("__builtin_fminf16"), Float16, false, 2, Float16, Float16);
    builtin_fn_proto(ctx, sv("__builtin_fminimum_num"), Double, false, 2, Double, Double);
    builtin_fn_proto(ctx, sv("__builtin_fminimum_numf"), Float, false, 2, Float, Float);
    builtin_fn_proto(ctx, sv("__builtin_fminimum_numf128"), Float128, false, 2, Float128, Float128);
    builtin_fn_proto(ctx, sv("__builtin_fminimum_numf16"), Float16, false, 2, Float16, Float16);
    builtin_fn_proto(ctx, sv("__builtin_fminimum_numl"), LongDouble, false, 2, LongDouble, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_fminl"), LongDouble, false, 2, LongDouble, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_fpclassify"), Int, true, 5, Int, Int, Int, Int, Int);
    builtin_fn_proto(ctx, sv("__builtin_huge_val"), Double, false, 0);
    builtin_fn_proto(ctx, sv("__builtin_huge_valf"), Float, false, 0);
    builtin_fn_proto(ctx, sv("__builtin_huge_valf128"), Float128, false, 0);
    builtin_fn_proto(ctx, sv("__builtin_huge_valf16"), Float16, false, 0);
    builtin_fn_proto(ctx, sv("__builtin_huge_vall"), LongDouble, false, 0);
    builtin_fn_proto(ctx, sv("__builtin_inf"), Double, false, 0);
    builtin_fn_proto(ctx, sv("__builtin_inff"), Float, false, 0);
    builtin_fn_proto(ctx, sv("__builtin_inff128"), Float128, false, 0);
    builtin_fn_proto(ctx, sv("__builtin_inff16"), Float16, false, 0);
    builtin_fn_proto(ctx, sv("__builtin_infl"), LongDouble, false, 0);
    builtin_fn_proto(ctx, sv("__builtin_invoke"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_is_aligned"), Bool, false, 2, ConstVoidPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_isfinite"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_isfpclass"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_isgreater"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_isgreaterequal"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_isinf_sign"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_isinf"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_isless"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_islessequal"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_islessgreater"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_isnan"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_isnormal"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_issignaling"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_issubnormal"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_isunordered"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_iszero"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_launder"), VoidPtr, false, 1, VoidPtr);
    builtin_fn_proto(ctx, sv("__builtin_labs"), Long, false, 1, Long);
    builtin_fn_proto(ctx, sv("__builtin_llabs"), LongLong, false, 1, LongLong);
    builtin_fn_proto(ctx, sv("__builtin_memchr"), VoidPtr, false, 3, ConstVoidPtr, Int, Size);
    builtin_fn_proto(ctx, sv("__builtin_memcmp"), Int, false, 3, ConstVoidPtr, ConstVoidPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_memcpy"), VoidPtr, false, 3, VoidPtr, ConstVoidPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_memmove"), VoidPtr, false, 3, VoidPtr, ConstVoidPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_memset"), VoidPtr, false, 3, VoidPtr, Int, Size);
    builtin_fn_proto(ctx, sv("__builtin_mul_overflow"), Bool, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_nan"), Double, false, 1, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_nanf"), Float, false, 1, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_nanf128"), Float128, false, 1, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_nanf16"), Float16, false, 1, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_nanl"), LongDouble, false, 1, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_nans"), Double, false, 1, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_nansf"), Float, false, 1, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_nansf128"), Float128, false, 1, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_nansf16"), Float16, false, 1, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_nansl"), LongDouble, false, 1, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_object_size"), Size, false, 2, ConstVoidPtr, Int);
    builtin_fn_proto(ctx, sv("__builtin_operator_delete"), Void, false, 1, VoidPtr);
    builtin_fn_proto(ctx, sv("__builtin_operator_new"), VoidPtr, false, 1, Size);
    builtin_fn_proto(ctx, sv("__builtin_parity"), Int, false, 1, UInt);
    builtin_fn_proto(ctx, sv("__builtin_parityl"), Int, false, 1, ULong);
    builtin_fn_proto(ctx, sv("__builtin_parityll"), Int, false, 1, ULongLong);
    builtin_fn_proto(ctx, sv("__builtin_popcount"), Int, false, 1, UInt);
    builtin_fn_proto(ctx, sv("__builtin_popcountg"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_popcountl"), Int, false, 1, ULong);
    builtin_fn_proto(ctx, sv("__builtin_popcountll"), Int, false, 1, ULongLong);
    builtin_fn_proto(ctx, sv("__builtin_rotateleft16"), UShort, false, 2, UShort, UShort);
    builtin_fn_proto(ctx, sv("__builtin_rotateleft32"), UInt, false, 2, UInt, UInt);
    builtin_fn_proto(ctx, sv("__builtin_rotateleft64"), ULongLong, false, 2, ULongLong, ULongLong);
    builtin_fn_proto(ctx, sv("__builtin_rotateleft8"), UChar, false, 2, UChar, UChar);
    builtin_fn_proto(ctx, sv("__builtin_rotateright16"), UShort, false, 2, UShort, UShort);
    builtin_fn_proto(ctx, sv("__builtin_rotateright32"), UInt, false, 2, UInt, UInt);
    builtin_fn_proto(ctx, sv("__builtin_rotateright64"), ULongLong, false, 2, ULongLong, ULongLong);
    builtin_fn_proto(ctx, sv("__builtin_rotateright8"), UChar, false, 2, UChar, UChar);
    builtin_fn_proto(ctx, sv("__builtin_sadd_overflow"), Bool, false, 3, Int, Int, CreatePointerType(ctx->ast, Int));
    builtin_fn_proto(ctx, sv("__builtin_saddl_overflow"), Bool, false, 3, Long, Long,
                     CreatePointerType(ctx->ast, Long));
    builtin_fn_proto(ctx, sv("__builtin_saddll_overflow"), Bool, false, 3, LongLong, LongLong,
                     CreatePointerType(ctx->ast, LongLong));
    builtin_fn_proto(ctx, sv("__builtin_signbit"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_signbitf"), Int, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_signbitl"), Int, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_sin"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_sincos"), Void, false, 3, Double, DoublePtr, DoublePtr);
    builtin_fn_proto(ctx, sv("__builtin_sincosf"), Void, false, 3, Float, FloatPtr, FloatPtr);
    builtin_fn_proto(ctx, sv("__builtin_sincosf128"), Void, false, 3, Float128, Float128Ptr, Float128Ptr);
    builtin_fn_proto(ctx, sv("__builtin_sincosf16"), Void, false, 3, Float16, Float16Ptr, Float16Ptr);
    builtin_fn_proto(ctx, sv("__builtin_sincosl"), Void, false, 3, LongDouble, LongDoublePtr, LongDoublePtr);
    builtin_fn_proto(ctx, sv("__builtin_sincospi"), Void, false, 3, Double, DoublePtr, DoublePtr);
    builtin_fn_proto(ctx, sv("__builtin_sincospif"), Void, false, 3, Float, FloatPtr, FloatPtr);
    builtin_fn_proto(ctx, sv("__builtin_sincospil"), Void, false, 3, LongDouble, LongDoublePtr, LongDoublePtr);
    builtin_fn_proto(ctx, sv("__builtin_sinf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_sinf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_sinf16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_sinh"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_sinhf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_sinhf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_sinhf16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_sinhl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_sinl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_smul_overflow"), Bool, false, 3, Int, Int, CreatePointerType(ctx->ast, Int));
    builtin_fn_proto(ctx, sv("__builtin_smull_overflow"), Bool, false, 3, Long, Long,
                     CreatePointerType(ctx->ast, Long));
    builtin_fn_proto(ctx, sv("__builtin_smulll_overflow"), Bool, false, 3, LongLong, LongLong,
                     CreatePointerType(ctx->ast, LongLong));
    builtin_fn_proto(ctx, sv("__builtin_ssub_overflow"), Bool, false, 3, Int, Int, CreatePointerType(ctx->ast, Int));
    builtin_fn_proto(ctx, sv("__builtin_ssubl_overflow"), Bool, false, 3, Long, Long,
                     CreatePointerType(ctx->ast, Long));
    builtin_fn_proto(ctx, sv("__builtin_ssubll_overflow"), Bool, false, 3, LongLong, LongLong,
                     CreatePointerType(ctx->ast, LongLong));
    builtin_fn_proto(ctx, sv("__builtin_strchr"), CharPtr, false, 2, ConstCharPtr, Int);
    builtin_fn_proto(ctx, sv("__builtin_strcmp"), Int, false, 2, ConstCharPtr, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_strlen"), Size, false, 1, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_strncmp"), Int, false, 3, ConstCharPtr, ConstCharPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_sub_overflow"), Bool, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_subc"), UInt, false, 4, UInt, UInt, UInt, CreatePointerType(ctx->ast, UInt));
    builtin_fn_proto(ctx, sv("__builtin_subcb"), UChar, false, 4, UChar, UChar, UChar, UCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_subcl"), ULong, false, 4, ULong, ULong, ULong,
                     CreatePointerType(ctx->ast, ULong));
    builtin_fn_proto(ctx, sv("__builtin_subcll"), ULongLong, false, 4, ULongLong, ULongLong, ULongLong,
                     CreatePointerType(ctx->ast, ULongLong));
    builtin_fn_proto(ctx, sv("__builtin_subcs"), UShort, false, 4, UShort, UShort, UShort,
                     CreatePointerType(ctx->ast, UShort));
    builtin_fn_proto(ctx, sv("__builtin_tan"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_tanf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_tanf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_tanf16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_tanh"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_tanhf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_tanhf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_tanhf16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_tanhl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_tanl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_uadd_overflow"), Bool, false, 3, UInt, UInt, CreatePointerType(ctx->ast, UInt));
    builtin_fn_proto(ctx, sv("__builtin_uaddl_overflow"), Bool, false, 3, ULong, ULong,
                     CreatePointerType(ctx->ast, ULong));
    builtin_fn_proto(ctx, sv("__builtin_uaddll_overflow"), Bool, false, 3, ULongLong, ULongLong,
                     CreatePointerType(ctx->ast, ULongLong));
    builtin_fn_proto(ctx, sv("__builtin_umul_overflow"), Bool, false, 3, UInt, UInt, CreatePointerType(ctx->ast, UInt));
    builtin_fn_proto(ctx, sv("__builtin_umull_overflow"), Bool, false, 3, ULong, ULong,
                     CreatePointerType(ctx->ast, ULong));
    builtin_fn_proto(ctx, sv("__builtin_umulll_overflow"), Bool, false, 3, ULongLong, ULongLong,
                     CreatePointerType(ctx->ast, ULongLong));
    builtin_fn_proto(ctx, sv("__builtin_unreachable"), Void, false, 0);
    builtin_fn_proto(ctx, sv("__builtin_usub_overflow"), Bool, false, 3, UInt, UInt, CreatePointerType(ctx->ast, UInt));
    builtin_fn_proto(ctx, sv("__builtin_usubl_overflow"), Bool, false, 3, ULong, ULong,
                     CreatePointerType(ctx->ast, ULong));
    builtin_fn_proto(ctx, sv("__builtin_usubll_overflow"), Bool, false, 3, ULongLong, ULongLong,
                     CreatePointerType(ctx->ast, ULongLong));
    builtin_fn_proto(ctx, sv("__builtin_va_arg"), Void, true, 1, VaList);
    builtin_fn_proto(ctx, sv("__builtin_va_copy"), Void, false, 2, VaList, VaList);
    builtin_fn_proto(ctx, sv("__builtin_va_end"), Void, false, 1, VaList);
    builtin_fn_proto(ctx, sv("__builtin_wcschr"), WCharPtr, false, 2, ConstWCharPtr, WChar);
    builtin_fn_proto(ctx, sv("__builtin_wcscmp"), Int, false, 2, ConstWCharPtr, ConstWCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_wcslen"), Size, false, 1, ConstWCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_wcsncmp"), Int, false, 3, ConstWCharPtr, ConstWCharPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_wmemchr"), WCharPtr, false, 3, ConstWCharPtr, WChar, Size);
    builtin_fn_proto(ctx, sv("__builtin_wmemcmp"), Int, false, 3, ConstWCharPtr, ConstWCharPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_wmemcpy"), WCharPtr, false, 3, WCharPtr, ConstWCharPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_wmemmove"), WCharPtr, false, 3, WCharPtr, ConstWCharPtr, Size);
    builtin_fn_proto(ctx, sv("__c11_atomic_is_lock_free"), Bool, false, 1, Size);
    builtin_fn_proto(ctx, sv("__sync_synchronize"), Void, false, 0);

    builtin_fn_proto(ctx, sv("__builtin_stdc_bit_ceil"), UInt, true, 0);
    builtin_fn_proto(ctx, sv("stdc_bit_ceil_uc"), UChar, false, 1, UChar);
    builtin_fn_proto(ctx, sv("stdc_bit_ceil_us"), UShort, false, 1, UShort);
    builtin_fn_proto(ctx, sv("stdc_bit_ceil_ui"), UInt, false, 1, UInt);
    builtin_fn_proto(ctx, sv("stdc_bit_ceil_ul"), ULong, false, 1, ULong);
    builtin_fn_proto(ctx, sv("stdc_bit_ceil_ull"), ULongLong, false, 1, ULongLong);

    builtin_fn_proto(ctx, sv("__builtin_stdc_bit_floor"), UInt, true, 0);
    builtin_fn_proto(ctx, sv("stdc_bit_floor_uc"), UChar, false, 1, UChar);
    builtin_fn_proto(ctx, sv("stdc_bit_floor_us"), UShort, false, 1, UShort);
    builtin_fn_proto(ctx, sv("stdc_bit_floor_ui"), UInt, false, 1, UInt);
    builtin_fn_proto(ctx, sv("stdc_bit_floor_ul"), ULong, false, 1, ULong);
    builtin_fn_proto(ctx, sv("stdc_bit_floor_ull"), ULongLong, false, 1, ULongLong);

    builtin_fn_proto(ctx, sv("__builtin_stdc_bit_width"), UInt, true, 0);
    builtin_fn_proto(ctx, sv("stdc_bit_width_uc"), UInt, false, 1, UChar);
    builtin_fn_proto(ctx, sv("stdc_bit_width_us"), UInt, false, 1, UShort);
    builtin_fn_proto(ctx, sv("stdc_bit_width_ui"), UInt, false, 1, UInt);
    builtin_fn_proto(ctx, sv("stdc_bit_width_ul"), UInt, false, 1, ULong);
    builtin_fn_proto(ctx, sv("stdc_bit_width_ull"), UInt, false, 1, ULongLong);

    builtin_fn_proto(ctx, sv("__builtin_stdc_count_ones"), UInt, true, 0);
    builtin_fn_proto(ctx, sv("stdc_count_ones_uc"), UInt, false, 1, UChar);
    builtin_fn_proto(ctx, sv("stdc_count_ones_us"), UInt, false, 1, UShort);
    builtin_fn_proto(ctx, sv("stdc_count_ones_ui"), UInt, false, 1, UInt);
    builtin_fn_proto(ctx, sv("stdc_count_ones_ul"), UInt, false, 1, ULong);
    builtin_fn_proto(ctx, sv("stdc_count_ones_ull"), UInt, false, 1, ULongLong);

    builtin_fn_proto(ctx, sv("__builtin_stdc_count_zeros"), UInt, true, 0);
    builtin_fn_proto(ctx, sv("stdc_count_zeros_uc"), UInt, false, 1, UChar);
    builtin_fn_proto(ctx, sv("stdc_count_zeros_us"), UInt, false, 1, UShort);
    builtin_fn_proto(ctx, sv("stdc_count_zeros_ui"), UInt, false, 1, UInt);
    builtin_fn_proto(ctx, sv("stdc_count_zeros_ul"), UInt, false, 1, ULong);
    builtin_fn_proto(ctx, sv("stdc_count_zeros_ull"), UInt, false, 1, ULongLong);

    builtin_fn_proto(ctx, sv("__builtin_stdc_first_leading_one"), UInt, true, 0);
    builtin_fn_proto(ctx, sv("stdc_first_leading_one_uc"), UInt, false, 1, UChar);
    builtin_fn_proto(ctx, sv("stdc_first_leading_one_us"), UInt, false, 1, UShort);
    builtin_fn_proto(ctx, sv("stdc_first_leading_one_ui"), UInt, false, 1, UInt);
    builtin_fn_proto(ctx, sv("stdc_first_leading_one_ul"), UInt, false, 1, ULong);
    builtin_fn_proto(ctx, sv("stdc_first_leading_one_ull"), UInt, false, 1, ULongLong);

    builtin_fn_proto(ctx, sv("__builtin_stdc_first_leading_zero"), UInt, true, 0);
    builtin_fn_proto(ctx, sv("stdc_first_leading_zero_uc"), UInt, false, 1, UChar);
    builtin_fn_proto(ctx, sv("stdc_first_leading_zero_us"), UInt, false, 1, UShort);
    builtin_fn_proto(ctx, sv("stdc_first_leading_zero_ui"), UInt, false, 1, UInt);
    builtin_fn_proto(ctx, sv("stdc_first_leading_zero_ul"), UInt, false, 1, ULong);
    builtin_fn_proto(ctx, sv("stdc_first_leading_zero_ull"), UInt, false, 1, ULongLong);

    builtin_fn_proto(ctx, sv("__builtin_stdc_first_trailing_one"), UInt, true, 0);
    builtin_fn_proto(ctx, sv("stdc_first_trailing_one_uc"), UInt, false, 1, UChar);
    builtin_fn_proto(ctx, sv("stdc_first_trailing_one_us"), UInt, false, 1, UShort);
    builtin_fn_proto(ctx, sv("stdc_first_trailing_one_ui"), UInt, false, 1, UInt);
    builtin_fn_proto(ctx, sv("stdc_first_trailing_one_ul"), UInt, false, 1, ULong);
    builtin_fn_proto(ctx, sv("stdc_first_trailing_one_ull"), UInt, false, 1, ULongLong);

    builtin_fn_proto(ctx, sv("__builtin_stdc_first_trailing_zero"), UInt, true, 0);
    builtin_fn_proto(ctx, sv("stdc_first_trailing_zero_uc"), UInt, false, 1, UChar);
    builtin_fn_proto(ctx, sv("stdc_first_trailing_zero_us"), UInt, false, 1, UShort);
    builtin_fn_proto(ctx, sv("stdc_first_trailing_zero_ui"), UInt, false, 1, UInt);
    builtin_fn_proto(ctx, sv("stdc_first_trailing_zero_ul"), UInt, false, 1, ULong);
    builtin_fn_proto(ctx, sv("stdc_first_trailing_zero_ull"), UInt, false, 1, ULongLong);

    builtin_fn_proto(ctx, sv("__builtin_stdc_has_single_bit"), Bool, true, 0);
    builtin_fn_proto(ctx, sv("stdc_has_single_bit_uc"), Bool, false, 1, UChar);
    builtin_fn_proto(ctx, sv("stdc_has_single_bit_us"), Bool, false, 1, UShort);
    builtin_fn_proto(ctx, sv("stdc_has_single_bit_ui"), Bool, false, 1, UInt);
    builtin_fn_proto(ctx, sv("stdc_has_single_bit_ul"), Bool, false, 1, ULong);
    builtin_fn_proto(ctx, sv("stdc_has_single_bit_ull"), Bool, false, 1, ULongLong);

    builtin_fn_proto(ctx, sv("__builtin_stdc_leading_ones"), UInt, true, 0);
    builtin_fn_proto(ctx, sv("stdc_leading_ones_uc"), UInt, false, 1, UChar);
    builtin_fn_proto(ctx, sv("stdc_leading_ones_us"), UInt, false, 1, UShort);
    builtin_fn_proto(ctx, sv("stdc_leading_ones_ui"), UInt, false, 1, UInt);
    builtin_fn_proto(ctx, sv("stdc_leading_ones_ul"), UInt, false, 1, ULong);
    builtin_fn_proto(ctx, sv("stdc_leading_ones_ull"), UInt, false, 1, ULongLong);

    builtin_fn_proto(ctx, sv("__builtin_stdc_leading_zeros"), UInt, true, 0);
    builtin_fn_proto(ctx, sv("stdc_leading_zeros_uc"), UInt, false, 1, UChar);
    builtin_fn_proto(ctx, sv("stdc_leading_zeros_us"), UInt, false, 1, UShort);
    builtin_fn_proto(ctx, sv("stdc_leading_zeros_ui"), UInt, false, 1, UInt);
    builtin_fn_proto(ctx, sv("stdc_leading_zeros_ul"), UInt, false, 1, ULong);
    builtin_fn_proto(ctx, sv("stdc_leading_zeros_ull"), UInt, false, 1, ULongLong);

    builtin_fn_proto(ctx, sv("__builtin_stdc_rotate_left"), UInt, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_stdc_rotate_right"), UInt, true, 0);

    builtin_fn_proto(ctx, sv("__builtin_stdc_trailing_ones"), UInt, true, 0);
    builtin_fn_proto(ctx, sv("stdc_trailing_ones_uc"), UInt, false, 1, UChar);
    builtin_fn_proto(ctx, sv("stdc_trailing_ones_us"), UInt, false, 1, UShort);
    builtin_fn_proto(ctx, sv("stdc_trailing_ones_ui"), UInt, false, 1, UInt);
    builtin_fn_proto(ctx, sv("stdc_trailing_ones_ul"), UInt, false, 1, ULong);
    builtin_fn_proto(ctx, sv("stdc_trailing_ones_ull"), UInt, false, 1, ULongLong);

    builtin_fn_proto(ctx, sv("__builtin_stdc_trailing_zeros"), UInt, true, 0);
    builtin_fn_proto(ctx, sv("stdc_trailing_zeros_uc"), UInt, false, 1, UChar);
    builtin_fn_proto(ctx, sv("stdc_trailing_zeros_us"), UInt, false, 1, UShort);
    builtin_fn_proto(ctx, sv("stdc_trailing_zeros_ui"), UInt, false, 1, UInt);
    builtin_fn_proto(ctx, sv("stdc_trailing_zeros_ul"), UInt, false, 1, ULong);
    builtin_fn_proto(ctx, sv("stdc_trailing_zeros_ull"), UInt, false, 1, ULongLong);
}

void parser_skip(struct parser *ctx, enum StopFlags flags)
{
    while (true) {
        struct token tt = ctx->lexer->current;
        switch (tt.kind) {
        case EOFToken:
            return;

        case LeftParenToken:
            lexer_advance(ctx->lexer);
            parser_skip(ctx, ConsumeAtParen);
            break;

        case LeftSquareToken:
            lexer_advance(ctx->lexer);
            parser_skip(ctx, ConsumeAtBracket);
            break;

        case LeftBraceToken:
            lexer_advance(ctx->lexer);
            parser_skip(ctx, ConsumeAtBrace);
            break;

        case SemicolonToken:
            if (flags & StopAtSemi)
                return;

            lexer_advance(ctx->lexer);

            if (flags & ConsumeAtSemi)
                return;

            break;

        case CommaToken:
            if (flags & StopAtComma)
                return;

            lexer_advance(ctx->lexer);

            if (flags & ConsumeAtComma)
                return;

            break;

        case RightParenToken:
            if (flags & StopAtParen)
                return;

            lexer_advance(ctx->lexer);

            if (flags & ConsumeAtParen)
                return;

            break;

        case RightSquareToken:
            if (flags & StopAtBracket)
                return;

            lexer_advance(ctx->lexer);

            if (flags & ConsumeAtBracket)
                return;

            break;

        case RightBraceToken:
            if (flags & StopAtBrace)
                return;

            lexer_advance(ctx->lexer);

            if (flags & ConsumeAtBrace)
                return;

            break;

        default:
            lexer_advance(ctx->lexer);
            break;
        }
    }
}

static inline void builtin_typedef(struct parser *ctx, struct list_head *decls, struct sv ty_sym, struct QualType *type)
{
    LIST_HEAD(empty);

    struct Decl *typedef_decl = CreateTypedefDecl(ctx->ast, BuiltinLoc, ty_sym, type, &empty);
    parser_put(ctx, ty_sym, typedef_decl, NS_IDENT);

    list_add_tail(&typedef_decl->node, decls);
}

struct TranslationUnitDecl *parse_translation_unit(struct parser *ctx)
{
    /**
     * translation-unit:
     *     external-declaration
     *     translation-unit external-declaration
     *
     * external-declaration:
     *     function-definition
     *     declaration
     */

    LIST_HEAD(groups);
    LIST_HEAD(builtins);

    builtin_typedef(ctx, &builtins, sv("__int128_t"), CreateBuiltinType(ctx->ast, Int128));
    builtin_typedef(ctx, &builtins, sv("__uint128_t"), CreateBuiltinType(ctx->ast, UInt128));
    builtin_typedef(ctx, &builtins, sv("__builtin_va_list"), GetVaListType(ctx->ast));

    struct DeclGroup *builtin = CreateDeclGroup(ctx->ast, &builtins);
    list_add(&builtin->node, &groups);

    while (!lexer_eof(ctx->lexer)) {
        struct DeclGroup *group = parse_decl(ctx);
        if (!group)
            continue;

        list_add_tail(&group->node, &groups);
    }

    arena_dispose(&ctx->arena);
    return CreateTranslationUnitDecl(ctx->ast, BuiltinLoc, &groups);
}
