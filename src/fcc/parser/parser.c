#include "parser.h"

#include "parser_decl.h"

void InitFunctionScope(struct FunctionScope *ctx, struct FunctionDecl *fn_decl)
{
    ctx->fn_decl = fn_decl;
    hash_init(ctx->resolved);
    INIT_LIST_HEAD(&ctx->unresolved);

    if (fn_decl == nullptr) {
        ctx->scope = nullptr;
    }
}

static void diagnose_redefinition(struct parser *ctx, struct Decl *new, struct Decl *old)
{
    if (new->kind != old->kind) {
        report_error(ctx->report, new->Loc, "redefinition of '%s' as different kind of symbol", new->symbol);
        return;
    }

    switch (new->kind) {
    case EnumConstantDecl:
        report_error(ctx->report, new->Loc, "redefinition of enumerator '%s'", new->symbol);
        return;

    case FunctionDecl:
        report_error(ctx->report, new->Loc, "conflicting types for '%s'", new->symbol);
        return;

    case ParmVarDecl:
        report_error(ctx->report, new->Loc, "redefinition of parameter '%s'", new->symbol);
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

        if (type_compatible(ctx->ast, new_decl->type, old_decl->type)) {
            report_error(ctx->report, new->Loc, "redefinition of '%s'", new->symbol);
        } else if (new_decl->is_definition) {
            report_error(ctx->report, new->Loc, "redefinition of '%s' with a different type: '%T' vs '%T'", new->symbol,
                         new_decl->type, old_decl->type);
        } else {
            report_error(ctx->report, new->Loc, "redeclaration of '%s' with a different type: '%T' vs '%T'",
                         new->symbol, new_decl->type, old_decl->type);
        }
        return;
    }

    default:
        report_error(ctx->report, new->Loc, "redefinition of '%s'", new->symbol);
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

        uintptr_t c = (uintptr_t)node->symbol;
        if (c < (uintptr_t)data->symbol) {
            new = &(*new)->rb_left;
        } else if (c > (uintptr_t)data->symbol) {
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

                new->type = type_composite(ctx->ast, new->type, old->type);
                redecl_merge(&new->redecl, &old->redecl);
            } else if (node->kind == FunctionDecl) {
                auto new = container_of(node, struct FunctionDecl, decl);
                auto old = container_of(data, struct FunctionDecl, decl);

                new->type = type_composite(ctx->ast, new->type, old->type);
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

static struct Decl *scope_get_root(struct rb_root *root, const char *symbol)
{
    struct rb_node *node = root->rb_node;
    while (node) {
        struct Decl *data = rb_entry(node, struct Decl, rb_node);

        uintptr_t c = (uintptr_t)symbol;
        if (c < (uintptr_t)data->symbol)
            node = node->rb_left;
        else if (c > (uintptr_t)data->symbol)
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

bool parser_put(struct parser *ctx, const char *symbol, struct Decl *decl, enum Namespace namespace)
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
        struct Decl *unresolved = parser_get(ctx, symbol, NS_LABEL_UNRESOLVED);
        if (unresolved) {
            list_del(&unresolved->node);
        }

        auto label = container_of(decl, struct LabelDecl, decl);
        hash_add(ctx->fn_scope.resolved, &label->hnode, (uintptr_t)label->symbol);
        return true;

    case NS_LABEL_UNRESOLVED:
        list_add_tail(&decl->node, &ctx->fn_scope.unresolved);
        return true;

    default:
        unreachable();
    }
}

struct Decl *parser_get(struct parser *ctx, const char *symbol, enum Namespace namespace)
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

    case NS_LABEL_RESOLVED: {
        struct LabelDecl *it;
        hash_for_each_possible (ctx->fn_scope.resolved, it, hnode, (uintptr_t)symbol) {
            if (it->symbol == symbol)
                return &it->decl;
        }

        return nullptr;
    }

    case NS_LABEL_UNRESOLVED: {
        struct Decl *it;
        list_for_each_entry (it, &ctx->fn_scope.unresolved, node) {
            if (it->symbol == symbol)
                return it;
        }

        return nullptr;
    }

    default:
        unreachable();
    }
}

static void builtin_fn_proto(struct parser *ctx, struct sv symbol, struct QualType *result, bool variadic,
                             size_t num_params, ...)
{
    va_list ap;
    va_start(ap);

    LIST_HEAD(attrs);
    LIST_HEAD(params);
    LIST_HEAD(param_tys);

    for (size_t i = 0; i < num_params; i++) {
        auto param = va_arg(ap, struct QualType *);

        struct Decl *decl = CreateParmVarDecl(ctx->ast, BuiltinLoc, nullptr, param, &attrs, false);
        list_add_tail(&decl->node, &params);

        struct QualType *dup = type_dup(ctx->ast, param);
        list_add_tail(&dup->node, &param_tys);
    }

    va_end(ap);

    const char *intern = intern_sv(&ctx->ast->driver->intern, symbol);
    struct QualType *prototype = CreateFunctionProtoType(ctx->ast, result, &param_tys, variadic);

    struct Decl *new =
        CreateFunctionDecl(ctx->ast, BuiltinLoc, intern, prototype, &params, &attrs, false, true, false, false);
    parser_put(ctx, intern, new, NS_IDENT);
}

void parser_declare_file_builtins(struct parser *ctx, struct QualType *file)
{
    struct QualType *Int = GetIntType(ctx->ast);
    struct QualType *Char = GetCharType(ctx->ast);
    struct QualType *VaList = GetVaListType(ctx->ast);
    struct QualType *FilePtr = CreatePointerType(ctx->ast, file);
    struct QualType *ConstChar = CreateQualType(ctx->ast, Char->base, TQ_CONST);
    struct QualType *ConstCharPtr = CreatePointerType(ctx->ast, ConstChar);

    builtin_fn_proto(ctx, sv("__builtin___fprintf_chk"), Int, true, 3, FilePtr, Int, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin___vfprintf_chk"), Int, false, 4, FilePtr, Int, ConstCharPtr, VaList);
    builtin_fn_proto(ctx, sv("__builtin_fprintf"), Int, true, 2, FilePtr, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_fscanf"), Int, true, 2, FilePtr, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_vfprintf"), Int, false, 3, FilePtr, ConstCharPtr, VaList);
    builtin_fn_proto(ctx, sv("__builtin_vfscanf"), Int, false, 3, FilePtr, ConstCharPtr, VaList);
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
    struct QualType *Double = GetDoubleType(ctx->ast);
    struct QualType *DoubleComplex = CreateComplexType(ctx->ast, Double->base);
    struct QualType *Float = GetFloatType(ctx->ast);
    struct QualType *Float128 = GetFloat128Type(ctx->ast);
    struct QualType *Float16 = GetFloat16Type(ctx->ast);
    struct QualType *FloatComplex = CreateComplexType(ctx->ast, Float->base);
    struct QualType *Int = GetIntType(ctx->ast);
    struct QualType *Long = GetLongType(ctx->ast);
    struct QualType *LongDouble = GetLongDoubleType(ctx->ast);
    struct QualType *LongDoubleComplex = CreateComplexType(ctx->ast, LongDouble->base);
    struct QualType *LongLong = GetLongLongType(ctx->ast);
    struct QualType *Size = GetSizeType(ctx->ast);
    struct QualType *UChar = GetUCharType(ctx->ast);
    struct QualType *UInt = GetUIntType(ctx->ast);
    struct QualType *ULong = GetULongType(ctx->ast);
    struct QualType *ULongLong = GetULongLongType(ctx->ast);
    struct QualType *UShort = GetUShortType(ctx->ast);
    struct QualType *VaList = GetVaListType(ctx->ast);
    struct QualType *Void = GetVoidType(ctx->ast);
    struct QualType *WChar = GetWCharType(ctx->ast);

    struct QualType *CharPtr = CreatePointerType(ctx->ast, Char);
    struct QualType *DoublePtr = CreatePointerType(ctx->ast, Double);
    struct QualType *Float128Ptr = CreatePointerType(ctx->ast, Float128);
    struct QualType *Float16Ptr = CreatePointerType(ctx->ast, Float16);
    struct QualType *FloatPtr = CreatePointerType(ctx->ast, Float);
    struct QualType *IntPtr = CreatePointerType(ctx->ast, Int);
    struct QualType *LongDoublePtr = CreatePointerType(ctx->ast, LongDouble);
    struct QualType *UCharPtr = CreatePointerType(ctx->ast, UChar);
    struct QualType *VoidPtr = CreatePointerType(ctx->ast, Void);
    struct QualType *WCharPtr = CreatePointerType(ctx->ast, WChar);

    struct QualType *ConstChar = CreateQualType(ctx->ast, Char->base, TQ_CONST);
    struct QualType *ConstCharPtr = CreatePointerType(ctx->ast, ConstChar);
    struct QualType *ConstVoid = CreateQualType(ctx->ast, Void->base, TQ_CONST);
    struct QualType *ConstVoidPtr = CreatePointerType(ctx->ast, ConstVoid);
    struct QualType *ConstVolatileVoid = CreateQualType(ctx->ast, Void->base, TQ_CONST | TQ_VOLATILE);
    struct QualType *ConstVolatileVoidPtr = CreatePointerType(ctx->ast, ConstVolatileVoid);
    struct QualType *ConstWChar = CreateQualType(ctx->ast, WChar->base, TQ_CONST);
    struct QualType *ConstWCharPtr = CreatePointerType(ctx->ast, ConstWChar);

    struct QualType *VolatileInt = CreateQualType(ctx->ast, Int->base, TQ_VOLATILE);
    struct QualType *VolatileIntPtr = CreatePointerType(ctx->ast, VolatileInt);
    struct QualType *VolatileUInt = CreateQualType(ctx->ast, UInt->base, TQ_VOLATILE);
    struct QualType *VolatileUIntPtr = CreatePointerType(ctx->ast, VolatileUInt);

    builtin_fn_proto(ctx, sv("__arithmetic_fence"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_add_fetch"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_always_lock_free"), Bool, false, 2, Size, ConstVolatileVoidPtr);
    builtin_fn_proto(ctx, sv("__atomic_and_fetch"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_clear"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_compare_exchange_n"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_compare_exchange"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_exchange_n"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_exchange"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_fetch_add"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_fetch_and"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_fetch_fmaximum_num"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_fetch_fmaximum"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_fetch_fminimum_num"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_fetch_fminimum"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_fetch_max"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_fetch_min"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_fetch_nand"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_fetch_or"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_fetch_sub"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_fetch_udec"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_fetch_uinc"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_fetch_xor"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_is_lock_free"), Bool, false, 2, Size, ConstVolatileVoidPtr);
    builtin_fn_proto(ctx, sv("__atomic_load_n"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_load"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_max_fetch"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_min_fetch"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_nand_fetch"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_or_fetch"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_signal_fence"), Void, false, 1, Int);
    builtin_fn_proto(ctx, sv("__atomic_store_n"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_store"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_sub_fetch"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_test_and_set"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__atomic_thread_fence"), Void, false, 1, Int);
    builtin_fn_proto(ctx, sv("__atomic_xor_fetch"), Void, true, 0);

    builtin_fn_proto(ctx, sv("__builtin___memccpy_chk"), VoidPtr, false, 5, VoidPtr, ConstVoidPtr, Int, Size, Size);
    builtin_fn_proto(ctx, sv("__builtin___memcpy_chk"), VoidPtr, false, 4, VoidPtr, ConstVoidPtr, Size, Size);
    builtin_fn_proto(ctx, sv("__builtin___memmove_chk"), VoidPtr, false, 4, VoidPtr, ConstVoidPtr, Size, Size);
    builtin_fn_proto(ctx, sv("__builtin___mempcpy_chk"), VoidPtr, false, 4, VoidPtr, ConstVoidPtr, Size, Size);
    builtin_fn_proto(ctx, sv("__builtin___memset_chk"), VoidPtr, false, 4, VoidPtr, Int, Size, Size);
    builtin_fn_proto(ctx, sv("__builtin___printf_chk"), Int, true, 2, Int, ConstCharPtr);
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
    builtin_fn_proto(ctx, sv("__builtin___vprintf_chk"), Int, false, 3, Int, ConstCharPtr, VaList);
    builtin_fn_proto(ctx, sv("__builtin___vsnprintf_chk"), Int, false, 6, CharPtr, Size, Int, Size, ConstCharPtr,
                     VaList);
    builtin_fn_proto(ctx, sv("__builtin___vsprintf_chk"), Int, false, 5, CharPtr, Int, Size, ConstCharPtr, VaList);
    builtin_fn_proto(ctx, sv("__builtin_abort"), Void, false, 0);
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
    builtin_fn_proto(ctx, sv("__builtin_alloca_uninitialized"), VoidPtr, false, 1, Size);
    builtin_fn_proto(ctx, sv("__builtin_alloca_with_align_uninitialized"), VoidPtr, false, 2, Size, Size);
    builtin_fn_proto(ctx, sv("__builtin_alloca_with_align"), VoidPtr, false, 2, Size, Size);
    builtin_fn_proto(ctx, sv("__builtin_alloca"), VoidPtr, false, 1, Size);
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
    builtin_fn_proto(ctx, sv("__builtin_bcopy"), Void, false, 3, ConstVoidPtr, VoidPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_bitreverse16"), UShort, false, 1, UShort);
    builtin_fn_proto(ctx, sv("__builtin_bitreverse32"), UInt, false, 1, UInt);
    builtin_fn_proto(ctx, sv("__builtin_bitreverse64"), ULongLong, false, 1, ULongLong);
    builtin_fn_proto(ctx, sv("__builtin_bitreverse8"), UChar, false, 1, UChar);
    builtin_fn_proto(ctx, sv("__builtin_bitreverseg"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_bswap16"), UShort, false, 1, UShort);
    builtin_fn_proto(ctx, sv("__builtin_bswap32"), UInt, false, 1, UInt);
    builtin_fn_proto(ctx, sv("__builtin_bswap64"), ULongLong, false, 1, ULongLong);
    builtin_fn_proto(ctx, sv("__builtin_bswapg"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_bzero"), Void, false, 2, VoidPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_c23_va_start"), Void, true, 1, VaList);
    builtin_fn_proto(ctx, sv("__builtin_cabs"), Double, false, 1, DoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_cabsf"), Float, false, 1, FloatComplex);
    builtin_fn_proto(ctx, sv("__builtin_cabsl"), LongDouble, false, 1, LongDoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_cacos"), DoubleComplex, false, 1, DoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_cacosf"), FloatComplex, false, 1, FloatComplex);
    builtin_fn_proto(ctx, sv("__builtin_cacosh"), DoubleComplex, false, 1, DoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_cacoshf"), FloatComplex, false, 1, FloatComplex);
    builtin_fn_proto(ctx, sv("__builtin_cacoshl"), LongDoubleComplex, false, 1, LongDoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_cacosl"), LongDoubleComplex, false, 1, LongDoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_calloc"), VoidPtr, false, 2, Size, Size);
    builtin_fn_proto(ctx, sv("__builtin_canonicalize"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_canonicalizef"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_canonicalizef16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_canonicalizel"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_carg"), Double, false, 1, DoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_cargf"), Float, false, 1, FloatComplex);
    builtin_fn_proto(ctx, sv("__builtin_cargl"), LongDouble, false, 1, LongDoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_casin"), DoubleComplex, false, 1, DoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_casinf"), FloatComplex, false, 1, FloatComplex);
    builtin_fn_proto(ctx, sv("__builtin_casinh"), DoubleComplex, false, 1, DoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_casinhf"), FloatComplex, false, 1, FloatComplex);
    builtin_fn_proto(ctx, sv("__builtin_casinhl"), LongDoubleComplex, false, 1, LongDoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_casinl"), LongDoubleComplex, false, 1, LongDoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_catan"), DoubleComplex, false, 1, DoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_catanf"), FloatComplex, false, 1, FloatComplex);
    builtin_fn_proto(ctx, sv("__builtin_catanh"), DoubleComplex, false, 1, DoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_catanhf"), FloatComplex, false, 1, FloatComplex);
    builtin_fn_proto(ctx, sv("__builtin_catanhl"), LongDoubleComplex, false, 1, LongDoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_catanl"), LongDoubleComplex, false, 1, LongDoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_cbrt"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_cbrtf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_cbrtf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_cbrtl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_ccos"), DoubleComplex, false, 1, DoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_ccosf"), FloatComplex, false, 1, FloatComplex);
    builtin_fn_proto(ctx, sv("__builtin_ccosh"), DoubleComplex, false, 1, DoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_ccoshf"), FloatComplex, false, 1, FloatComplex);
    builtin_fn_proto(ctx, sv("__builtin_ccoshl"), LongDoubleComplex, false, 1, LongDoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_ccosl"), LongDoubleComplex, false, 1, LongDoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_ceil"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_ceilf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_ceilf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_ceilf16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_ceill"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_cexp"), DoubleComplex, false, 1, DoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_cexpf"), FloatComplex, false, 1, FloatComplex);
    builtin_fn_proto(ctx, sv("__builtin_cexpl"), LongDoubleComplex, false, 1, LongDoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_char_memchr"), CharPtr, false, 3, ConstCharPtr, Int, Size);
    builtin_fn_proto(ctx, sv("__builtin_cimag"), Double, false, 1, DoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_cimagf"), Float, false, 1, FloatComplex);
    builtin_fn_proto(ctx, sv("__builtin_cimagl"), LongDouble, false, 1, LongDoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_classify_type"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_clog"), DoubleComplex, false, 1, DoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_clogf"), FloatComplex, false, 1, FloatComplex);
    builtin_fn_proto(ctx, sv("__builtin_clogl"), LongDoubleComplex, false, 1, LongDoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_clrsb"), Int, false, 1, Int);
    builtin_fn_proto(ctx, sv("__builtin_clrsbl"), Int, false, 1, Long);
    builtin_fn_proto(ctx, sv("__builtin_clrsbll"), Int, false, 1, LongLong);
    builtin_fn_proto(ctx, sv("__builtin_clz"), Int, false, 1, UInt);
    builtin_fn_proto(ctx, sv("__builtin_clzg"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_clzl"), Int, false, 1, ULong);
    builtin_fn_proto(ctx, sv("__builtin_clzll"), Int, false, 1, ULongLong);
    builtin_fn_proto(ctx, sv("__builtin_clzs"), Int, false, 1, UShort);
    builtin_fn_proto(ctx, sv("__builtin_complex"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_conj"), DoubleComplex, false, 1, DoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_conjf"), FloatComplex, false, 1, FloatComplex);
    builtin_fn_proto(ctx, sv("__builtin_conjl"), LongDoubleComplex, false, 1, LongDoubleComplex);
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
    builtin_fn_proto(ctx, sv("__builtin_cpow"), DoubleComplex, false, 2, DoubleComplex, DoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_cpowf"), FloatComplex, false, 2, FloatComplex, FloatComplex);
    builtin_fn_proto(ctx, sv("__builtin_cpowl"), LongDoubleComplex, false, 2, LongDoubleComplex, LongDoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_cproj"), DoubleComplex, false, 1, DoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_cprojf"), FloatComplex, false, 1, FloatComplex);
    builtin_fn_proto(ctx, sv("__builtin_cprojl"), LongDoubleComplex, false, 1, LongDoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_creal"), Double, false, 1, DoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_crealf"), Float, false, 1, FloatComplex);
    builtin_fn_proto(ctx, sv("__builtin_creall"), LongDouble, false, 1, LongDoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_csin"), DoubleComplex, false, 1, DoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_csinf"), FloatComplex, false, 1, FloatComplex);
    builtin_fn_proto(ctx, sv("__builtin_csinh"), DoubleComplex, false, 1, DoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_csinhf"), FloatComplex, false, 1, FloatComplex);
    builtin_fn_proto(ctx, sv("__builtin_csinhl"), LongDoubleComplex, false, 1, LongDoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_csinl"), LongDoubleComplex, false, 1, LongDoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_csqrt"), DoubleComplex, false, 1, DoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_csqrtf"), FloatComplex, false, 1, FloatComplex);
    builtin_fn_proto(ctx, sv("__builtin_csqrtl"), LongDoubleComplex, false, 1, LongDoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_ctan"), DoubleComplex, false, 1, DoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_ctanf"), FloatComplex, false, 1, FloatComplex);
    builtin_fn_proto(ctx, sv("__builtin_ctanh"), DoubleComplex, false, 1, DoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_ctanhf"), FloatComplex, false, 1, FloatComplex);
    builtin_fn_proto(ctx, sv("__builtin_ctanhl"), LongDoubleComplex, false, 1, LongDoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_ctanl"), LongDoubleComplex, false, 1, LongDoubleComplex);
    builtin_fn_proto(ctx, sv("__builtin_ctz"), Int, false, 1, UInt);
    builtin_fn_proto(ctx, sv("__builtin_ctzg"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_ctzl"), Int, false, 1, ULong);
    builtin_fn_proto(ctx, sv("__builtin_ctzll"), Int, false, 1, ULongLong);
    builtin_fn_proto(ctx, sv("__builtin_ctzs"), Int, false, 1, UShort);
    builtin_fn_proto(ctx, sv("__builtin_dynamic_object_size"), Size, false, 2, ConstVoidPtr, Int);
    builtin_fn_proto(ctx, sv("__builtin_eh_return_data_regno"), Int, false, 1, Int);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_abs"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_acos"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_add_sat"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_asin"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_atan"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_atan2"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_bitreverse"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_canonicalize"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_ceil"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_clmul"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_clzg"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_copysign"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_cos"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_cosh"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_ctzg"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_exp"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_exp10"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_exp2"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_floor"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_fma"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_fmod"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_fshl"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_fshr"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_ldexp"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_log"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_log10"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_log2"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_max"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_maximum"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_maximumnum"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_maxnum"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_min"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_minimum"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_minimumnum"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_minnum"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_nearbyint"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_pdep"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_pext"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_popcount"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_pow"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_rint"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_round"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_roundeven"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_sin"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_sinh"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_sqrt"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_sub_sat"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_tan"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_tanh"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_elementwise_trunc"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_erf"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_erfc"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_erfcf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_erfcf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_erfcl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_erff"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_erff128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_erfl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_exp"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_exp10"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_exp10f"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_exp10f128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_exp10f16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_exp10l"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_exp2"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_exp2f"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_exp2f128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_exp2f16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_exp2l"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_expect_with_probability"), Long, false, 3, Long, Long, Double);
    builtin_fn_proto(ctx, sv("__builtin_expect"), Long, false, 2, Long, Long);
    builtin_fn_proto(ctx, sv("__builtin_expf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_expf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_expf16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_expl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_expm1"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_expm1f"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_expm1f128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_expm1l"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_fabs"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_fabsf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_fabsf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_fabsf16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_fabsl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_fdim"), Double, false, 2, Double, Double);
    builtin_fn_proto(ctx, sv("__builtin_fdimf"), Float, false, 2, Float, Float);
    builtin_fn_proto(ctx, sv("__builtin_fdimf128"), Float128, false, 2, Float128, Float128);
    builtin_fn_proto(ctx, sv("__builtin_fdiml"), LongDouble, false, 2, LongDouble, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_ffs"), Int, false, 1, Int);
    builtin_fn_proto(ctx, sv("__builtin_ffsl"), Int, false, 1, Long);
    builtin_fn_proto(ctx, sv("__builtin_ffsll"), Int, false, 1, LongLong);
    builtin_fn_proto(ctx, sv("__builtin_floor"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_floorf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_floorf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_floorf16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_floorl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_fma"), Double, false, 3, Double, Double, Double);
    builtin_fn_proto(ctx, sv("__builtin_fmaf"), Float, false, 3, Float, Float, Float);
    builtin_fn_proto(ctx, sv("__builtin_fmaf128"), Float128, false, 3, Float128, Float128, Float128);
    builtin_fn_proto(ctx, sv("__builtin_fmaf16"), Float16, false, 3, Float16, Float16, Float16);
    builtin_fn_proto(ctx, sv("__builtin_fmal"), LongDouble, false, 3, LongDouble, LongDouble, LongDouble);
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
    builtin_fn_proto(ctx, sv("__builtin_fmod"), Double, false, 2, Double, Double);
    builtin_fn_proto(ctx, sv("__builtin_fmodf"), Float, false, 2, Float, Float);
    builtin_fn_proto(ctx, sv("__builtin_fmodf128"), Float128, false, 2, Float128, Float128);
    builtin_fn_proto(ctx, sv("__builtin_fmodf16"), Float16, false, 2, Float16, Float16);
    builtin_fn_proto(ctx, sv("__builtin_fmodl"), LongDouble, false, 2, LongDouble, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_fpclassify"), Int, true, 5, Int, Int, Int, Int, Int);
    builtin_fn_proto(ctx, sv("__builtin_free"), Void, false, 1, VoidPtr);
    builtin_fn_proto(ctx, sv("__builtin_frexp"), Double, false, 2, Double, IntPtr);
    builtin_fn_proto(ctx, sv("__builtin_frexpf"), Float, false, 2, Float, IntPtr);
    builtin_fn_proto(ctx, sv("__builtin_frexpf128"), Float128, false, 2, Float128, IntPtr);
    builtin_fn_proto(ctx, sv("__builtin_frexpf16"), Float16, false, 2, Float16, IntPtr);
    builtin_fn_proto(ctx, sv("__builtin_frexpl"), LongDouble, false, 2, LongDouble, IntPtr);
    builtin_fn_proto(ctx, sv("__builtin_huge_val"), Double, false, 0);
    builtin_fn_proto(ctx, sv("__builtin_huge_valf"), Float, false, 0);
    builtin_fn_proto(ctx, sv("__builtin_huge_valf128"), Float128, false, 0);
    builtin_fn_proto(ctx, sv("__builtin_huge_valf16"), Float16, false, 0);
    builtin_fn_proto(ctx, sv("__builtin_huge_vall"), LongDouble, false, 0);
    builtin_fn_proto(ctx, sv("__builtin_hypot"), Double, false, 2, Double, Double);
    builtin_fn_proto(ctx, sv("__builtin_hypotf"), Float, false, 2, Float, Float);
    builtin_fn_proto(ctx, sv("__builtin_hypotf128"), Float128, false, 2, Float128, Float128);
    builtin_fn_proto(ctx, sv("__builtin_hypotl"), LongDouble, false, 2, LongDouble, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_ilogb"), Int, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_ilogbf"), Int, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_ilogbf128"), Int, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_ilogbl"), Int, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_index"), CharPtr, false, 2, ConstCharPtr, Int);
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
    builtin_fn_proto(ctx, sv("__builtin_labs"), Long, false, 1, Long);
    builtin_fn_proto(ctx, sv("__builtin_launder"), VoidPtr, false, 1, VoidPtr);
    builtin_fn_proto(ctx, sv("__builtin_ldexp"), Double, false, 2, Double, Int);
    builtin_fn_proto(ctx, sv("__builtin_ldexpf"), Float, false, 2, Float, Int);
    builtin_fn_proto(ctx, sv("__builtin_ldexpf128"), Float128, false, 2, Float128, Int);
    builtin_fn_proto(ctx, sv("__builtin_ldexpf16"), Float16, false, 2, Float16, Int);
    builtin_fn_proto(ctx, sv("__builtin_ldexpl"), LongDouble, false, 2, LongDouble, Int);
    builtin_fn_proto(ctx, sv("__builtin_lgamma"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_lgammaf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_lgammaf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_lgammal"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_llabs"), LongLong, false, 1, LongLong);
    builtin_fn_proto(ctx, sv("__builtin_llrint"), LongLong, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_llrintf"), LongLong, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_llrintf128"), LongLong, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_llrintl"), LongLong, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_llround"), LongLong, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_llroundf"), LongLong, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_llroundf128"), LongLong, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_llroundl"), LongLong, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_log"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_log10"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_log10f"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_log10f128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_log10f16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_log10l"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_log1p"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_log1pf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_log1pf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_log1pl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_log2"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_log2f"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_log2f128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_log2f16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_log2l"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_logb"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_logbf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_logbf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_logbl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_logf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_logf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_logf16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_logl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_lrint"), Long, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_lrintf"), Long, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_lrintf128"), Long, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_lrintl"), Long, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_lround"), Long, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_lroundf"), Long, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_lroundf128"), Long, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_lroundl"), Long, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_malloc"), VoidPtr, false, 1, Size);
    builtin_fn_proto(ctx, sv("__builtin_memchr"), VoidPtr, false, 3, ConstVoidPtr, Int, Size);
    builtin_fn_proto(ctx, sv("__builtin_memcmp"), Int, false, 3, ConstVoidPtr, ConstVoidPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_memcpy_inline"), Void, false, 3, VoidPtr, ConstVoidPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_memcpy"), VoidPtr, false, 3, VoidPtr, ConstVoidPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_memmove"), VoidPtr, false, 3, VoidPtr, ConstVoidPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_mempcpy"), VoidPtr, false, 3, VoidPtr, ConstVoidPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_memset_inline"), Void, false, 3, VoidPtr, Int, Size);
    builtin_fn_proto(ctx, sv("__builtin_memset"), VoidPtr, false, 3, VoidPtr, Int, Size);
    builtin_fn_proto(ctx, sv("__builtin_modf"), Double, false, 2, Double, DoublePtr);
    builtin_fn_proto(ctx, sv("__builtin_modff"), Float, false, 2, Float, FloatPtr);
    builtin_fn_proto(ctx, sv("__builtin_modff128"), Float128, false, 2, Float128, Float128Ptr);
    builtin_fn_proto(ctx, sv("__builtin_modfl"), LongDouble, false, 2, LongDouble, LongDoublePtr);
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
    builtin_fn_proto(ctx, sv("__builtin_nearbyint"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_nearbyintf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_nearbyintf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_nearbyintl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_nextafter"), Double, false, 2, Double, Double);
    builtin_fn_proto(ctx, sv("__builtin_nextafterf"), Float, false, 2, Float, Float);
    builtin_fn_proto(ctx, sv("__builtin_nextafterf128"), Float128, false, 2, Float128, Float128);
    builtin_fn_proto(ctx, sv("__builtin_nextafterl"), LongDouble, false, 2, LongDouble, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_nexttoward"), Double, false, 2, Double, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_nexttowardf"), Float, false, 2, Float, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_nexttowardf128"), Float128, false, 2, Float128, Float128);
    builtin_fn_proto(ctx, sv("__builtin_nexttowardl"), LongDouble, false, 2, LongDouble, LongDouble);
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
    builtin_fn_proto(ctx, sv("__builtin_pow"), Double, false, 2, Double, Double);
    builtin_fn_proto(ctx, sv("__builtin_powf"), Float, false, 2, Float, Float);
    builtin_fn_proto(ctx, sv("__builtin_powf128"), Float128, false, 2, Float128, Float128);
    builtin_fn_proto(ctx, sv("__builtin_powf16"), Float16, false, 2, Float16, Float16);
    builtin_fn_proto(ctx, sv("__builtin_powi"), Double, false, 2, Double, Int);
    builtin_fn_proto(ctx, sv("__builtin_powif"), Float, false, 2, Float, Int);
    builtin_fn_proto(ctx, sv("__builtin_powil"), LongDouble, false, 2, LongDouble, Int);
    builtin_fn_proto(ctx, sv("__builtin_powl"), LongDouble, false, 2, LongDouble, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_printf"), Int, true, 1, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_realloc"), VoidPtr, false, 2, VoidPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_reduce_add"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_reduce_and"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_reduce_assoc_fadd"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_reduce_in_order_fadd"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_reduce_max"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_reduce_maximum"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_reduce_min"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_reduce_minimum"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_reduce_mul"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_reduce_or"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_reduce_xor"), Int, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_remainder"), Double, false, 2, Double, Double);
    builtin_fn_proto(ctx, sv("__builtin_remainderf"), Float, false, 2, Float, Float);
    builtin_fn_proto(ctx, sv("__builtin_remainderf128"), Float128, false, 2, Float128, Float128);
    builtin_fn_proto(ctx, sv("__builtin_remainderl"), LongDouble, false, 2, LongDouble, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_remquo"), Double, false, 3, Double, Double, IntPtr);
    builtin_fn_proto(ctx, sv("__builtin_remquof"), Float, false, 3, Float, Float, IntPtr);
    builtin_fn_proto(ctx, sv("__builtin_remquof128"), Float128, false, 3, Float128, Float128, IntPtr);
    builtin_fn_proto(ctx, sv("__builtin_remquol"), LongDouble, false, 3, LongDouble, LongDouble, IntPtr);
    builtin_fn_proto(ctx, sv("__builtin_rindex"), CharPtr, false, 2, ConstCharPtr, Int);
    builtin_fn_proto(ctx, sv("__builtin_rint"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_rintf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_rintf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_rintf16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_rintl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_rotateleft16"), UShort, false, 2, UShort, UShort);
    builtin_fn_proto(ctx, sv("__builtin_rotateleft32"), UInt, false, 2, UInt, UInt);
    builtin_fn_proto(ctx, sv("__builtin_rotateleft64"), ULongLong, false, 2, ULongLong, ULongLong);
    builtin_fn_proto(ctx, sv("__builtin_rotateleft8"), UChar, false, 2, UChar, UChar);
    builtin_fn_proto(ctx, sv("__builtin_rotateright16"), UShort, false, 2, UShort, UShort);
    builtin_fn_proto(ctx, sv("__builtin_rotateright32"), UInt, false, 2, UInt, UInt);
    builtin_fn_proto(ctx, sv("__builtin_rotateright64"), ULongLong, false, 2, ULongLong, ULongLong);
    builtin_fn_proto(ctx, sv("__builtin_rotateright8"), UChar, false, 2, UChar, UChar);
    builtin_fn_proto(ctx, sv("__builtin_round"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_roundeven"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_roundevenf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_roundevenf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_roundevenf16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_roundevenl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_roundf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_roundf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_roundf16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_roundl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_sadd_overflow"), Bool, false, 3, Int, Int, CreatePointerType(ctx->ast, Int));
    builtin_fn_proto(ctx, sv("__builtin_saddl_overflow"), Bool, false, 3, Long, Long,
                     CreatePointerType(ctx->ast, Long));
    builtin_fn_proto(ctx, sv("__builtin_saddll_overflow"), Bool, false, 3, LongLong, LongLong,
                     CreatePointerType(ctx->ast, LongLong));
    builtin_fn_proto(ctx, sv("__builtin_scalbln"), Double, false, 2, Double, Long);
    builtin_fn_proto(ctx, sv("__builtin_scalblnf"), Float, false, 2, Float, Long);
    builtin_fn_proto(ctx, sv("__builtin_scalblnf128"), Float128, false, 2, Float128, Long);
    builtin_fn_proto(ctx, sv("__builtin_scalblnl"), LongDouble, false, 2, LongDouble, Long);
    builtin_fn_proto(ctx, sv("__builtin_scalbn"), Double, false, 2, Double, Int);
    builtin_fn_proto(ctx, sv("__builtin_scalbnf"), Float, false, 2, Float, Int);
    builtin_fn_proto(ctx, sv("__builtin_scalbnf128"), Float128, false, 2, Float128, Int);
    builtin_fn_proto(ctx, sv("__builtin_scalbnl"), LongDouble, false, 2, LongDouble, Int);
    builtin_fn_proto(ctx, sv("__builtin_scanf"), Int, true, 1, ConstCharPtr);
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
    builtin_fn_proto(ctx, sv("__builtin_snprintf"), Int, true, 3, CharPtr, Size, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_sprintf"), Int, true, 2, CharPtr, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_sqrt"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_sqrtf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_sqrtf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_sqrtf16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_sqrtl"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_sscanf"), Int, true, 2, ConstCharPtr, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_ssub_overflow"), Bool, false, 3, Int, Int, CreatePointerType(ctx->ast, Int));
    builtin_fn_proto(ctx, sv("__builtin_ssubl_overflow"), Bool, false, 3, Long, Long,
                     CreatePointerType(ctx->ast, Long));
    builtin_fn_proto(ctx, sv("__builtin_ssubll_overflow"), Bool, false, 3, LongLong, LongLong,
                     CreatePointerType(ctx->ast, LongLong));
    builtin_fn_proto(ctx, sv("__builtin_stdarg_start"), Void, true, 1, VaList);
    builtin_fn_proto(ctx, sv("__builtin_stpcpy"), CharPtr, false, 2, CharPtr, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_stpncpy"), CharPtr, false, 3, CharPtr, ConstCharPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_strcasecmp"), Int, false, 2, ConstCharPtr, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_strcat"), CharPtr, false, 2, CharPtr, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_strchr"), CharPtr, false, 2, ConstCharPtr, Int);
    builtin_fn_proto(ctx, sv("__builtin_strcmp"), Int, false, 2, ConstCharPtr, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_strcpy"), CharPtr, false, 2, CharPtr, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_strcspn"), Size, false, 2, ConstCharPtr, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_strdup"), CharPtr, false, 1, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_strlen"), Size, false, 1, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_strncasecmp"), Int, false, 3, ConstCharPtr, ConstCharPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_strncat"), CharPtr, false, 3, CharPtr, ConstCharPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_strncmp"), Int, false, 3, ConstCharPtr, ConstCharPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_strncpy"), CharPtr, false, 3, CharPtr, ConstCharPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_strndup"), CharPtr, false, 2, ConstCharPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_strpbrk"), CharPtr, false, 2, ConstCharPtr, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_strrchr"), CharPtr, false, 2, ConstCharPtr, Int);
    builtin_fn_proto(ctx, sv("__builtin_strspn"), Size, false, 2, ConstCharPtr, ConstCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_strstr"), CharPtr, false, 2, ConstCharPtr, ConstCharPtr);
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
    builtin_fn_proto(ctx, sv("__builtin_tgamma"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_tgammaf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_tgammaf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_tgammal"), LongDouble, false, 1, LongDouble);
    builtin_fn_proto(ctx, sv("__builtin_trivially_relocate"), VoidPtr, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_trunc"), Double, false, 1, Double);
    builtin_fn_proto(ctx, sv("__builtin_truncf"), Float, false, 1, Float);
    builtin_fn_proto(ctx, sv("__builtin_truncf128"), Float128, false, 1, Float128);
    builtin_fn_proto(ctx, sv("__builtin_truncf16"), Float16, false, 1, Float16);
    builtin_fn_proto(ctx, sv("__builtin_truncl"), LongDouble, false, 1, LongDouble);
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
    builtin_fn_proto(ctx, sv("__builtin_va_start"), Void, true, 1, VaList);
    builtin_fn_proto(ctx, sv("__builtin_vprintf"), Int, false, 2, ConstCharPtr, VaList);
    builtin_fn_proto(ctx, sv("__builtin_vscanf"), Int, false, 2, ConstCharPtr, VaList);
    builtin_fn_proto(ctx, sv("__builtin_vsnprintf"), Int, false, 4, CharPtr, Size, ConstCharPtr, VaList);
    builtin_fn_proto(ctx, sv("__builtin_vsprintf"), Int, false, 3, CharPtr, ConstCharPtr, VaList);
    builtin_fn_proto(ctx, sv("__builtin_vsscanf"), Int, false, 3, ConstCharPtr, ConstCharPtr, VaList);
    builtin_fn_proto(ctx, sv("__builtin_wcschr"), WCharPtr, false, 2, ConstWCharPtr, WChar);
    builtin_fn_proto(ctx, sv("__builtin_wcscmp"), Int, false, 2, ConstWCharPtr, ConstWCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_wcslen"), Size, false, 1, ConstWCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_wcsncmp"), Int, false, 3, ConstWCharPtr, ConstWCharPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_wmemchr"), WCharPtr, false, 3, ConstWCharPtr, WChar, Size);
    builtin_fn_proto(ctx, sv("__builtin_wmemcmp"), Int, false, 3, ConstWCharPtr, ConstWCharPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_wmemcpy"), WCharPtr, false, 3, WCharPtr, ConstWCharPtr, Size);
    builtin_fn_proto(ctx, sv("__builtin_wmemmove"), WCharPtr, false, 3, WCharPtr, ConstWCharPtr, Size);

    builtin_fn_proto(ctx, sv("__c11_atomic_compare_exchange_strong"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__c11_atomic_compare_exchange_weak"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__c11_atomic_exchange"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__c11_atomic_fetch_add"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__c11_atomic_fetch_and"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__c11_atomic_fetch_max"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__c11_atomic_fetch_min"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__c11_atomic_fetch_nand"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__c11_atomic_fetch_or"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__c11_atomic_fetch_sub"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__c11_atomic_fetch_xor"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__c11_atomic_init"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__c11_atomic_is_lock_free"), Bool, false, 1, Size);
    builtin_fn_proto(ctx, sv("__c11_atomic_load"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__c11_atomic_signal_fence"), Void, false, 1, Int);
    builtin_fn_proto(ctx, sv("__c11_atomic_store"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__c11_atomic_thread_fence"), Void, false, 1, Int);

    builtin_fn_proto(ctx, sv("__hip_atomic_compare_exchange_strong"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__hip_atomic_compare_exchange_weak"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__hip_atomic_exchange"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__hip_atomic_fetch_add"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__hip_atomic_fetch_and"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__hip_atomic_fetch_max"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__hip_atomic_fetch_min"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__hip_atomic_fetch_or"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__hip_atomic_fetch_sub"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__hip_atomic_fetch_xor"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__hip_atomic_load"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__hip_atomic_store"), Void, true, 0);

    builtin_fn_proto(ctx, sv("__opencl_atomic_compare_exchange_strong"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__opencl_atomic_compare_exchange_weak"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__opencl_atomic_exchange"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__opencl_atomic_fetch_add"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__opencl_atomic_fetch_and"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__opencl_atomic_fetch_max"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__opencl_atomic_fetch_min"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__opencl_atomic_fetch_or"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__opencl_atomic_fetch_sub"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__opencl_atomic_fetch_xor"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__opencl_atomic_init"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__opencl_atomic_load"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__opencl_atomic_store"), Void, true, 0);

    builtin_fn_proto(ctx, sv("__scoped_atomic_add_fetch"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_and_fetch"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_compare_exchange_n"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_compare_exchange"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_exchange_n"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_exchange"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_fetch_add"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_fetch_and"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_fetch_fmaximum_num"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_fetch_fmaximum"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_fetch_fminimum_num"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_fetch_fminimum"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_fetch_max"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_fetch_min"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_fetch_nand"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_fetch_or"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_fetch_sub"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_fetch_udec"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_fetch_uinc"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_fetch_xor"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_load_n"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_load"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_max_fetch"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_min_fetch"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_nand_fetch"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_or_fetch"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_store_n"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_store"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_sub_fetch"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__scoped_atomic_thread_fence"), Void, false, 2, Int, Int);
    builtin_fn_proto(ctx, sv("__scoped_atomic_xor_fetch"), Void, true, 0);

    builtin_fn_proto(ctx, sv("__sync_add_and_fetch_1"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_add_and_fetch_16"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_add_and_fetch_2"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_add_and_fetch_4"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_add_and_fetch_8"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_add_and_fetch"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_and_and_fetch_1"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_and_and_fetch_16"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_and_and_fetch_2"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_and_and_fetch_4"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_and_and_fetch_8"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_and_and_fetch"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_bool_compare_and_swap_1"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_bool_compare_and_swap_16"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_bool_compare_and_swap_2"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_bool_compare_and_swap_4"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_bool_compare_and_swap_8"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_bool_compare_and_swap"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_add_1"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_add_16"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_add_2"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_add_4"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_add_8"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_add"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_and_1"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_and_16"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_and_2"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_and_4"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_and_8"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_and"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_max"), Int, false, 2, VolatileIntPtr, Int);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_min"), Int, false, 2, VolatileIntPtr, Int);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_nand_1"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_nand_16"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_nand_2"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_nand_4"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_nand_8"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_nand"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_or_1"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_or_16"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_or_2"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_or_4"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_or_8"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_or"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_sub_1"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_sub_16"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_sub_2"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_sub_4"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_sub_8"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_sub"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_umax"), UInt, false, 2, VolatileUIntPtr, UInt);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_umin"), UInt, false, 2, VolatileUIntPtr, UInt);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_xor_1"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_xor_16"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_xor_2"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_xor_4"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_xor_8"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_fetch_and_xor"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_lock_release_1"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_lock_release_16"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_lock_release_2"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_lock_release_4"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_lock_release_8"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_lock_release"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_lock_test_and_set_1"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_lock_test_and_set_16"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_lock_test_and_set_2"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_lock_test_and_set_4"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_lock_test_and_set_8"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_lock_test_and_set"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_nand_and_fetch_1"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_nand_and_fetch_16"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_nand_and_fetch_2"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_nand_and_fetch_4"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_nand_and_fetch_8"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_nand_and_fetch"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_or_and_fetch_1"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_or_and_fetch_16"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_or_and_fetch_2"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_or_and_fetch_4"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_or_and_fetch_8"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_or_and_fetch"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_sub_and_fetch_1"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_sub_and_fetch_16"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_sub_and_fetch_2"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_sub_and_fetch_4"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_sub_and_fetch_8"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_sub_and_fetch"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_swap_1"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_swap_16"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_swap_2"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_swap_4"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_swap_8"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_swap"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_synchronize"), Void, false, 0);
    builtin_fn_proto(ctx, sv("__sync_val_compare_and_swap_1"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_val_compare_and_swap_16"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_val_compare_and_swap_2"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_val_compare_and_swap_4"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_val_compare_and_swap_8"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_val_compare_and_swap"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_xor_and_fetch_1"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_xor_and_fetch_16"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_xor_and_fetch_2"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_xor_and_fetch_4"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_xor_and_fetch_8"), Void, true, 0);
    builtin_fn_proto(ctx, sv("__sync_xor_and_fetch"), Void, true, 0);

    builtin_fn_proto(ctx, sv("__builtin_stdc_memreverse8"), Void, false, 2, Size, UCharPtr);
    builtin_fn_proto(ctx, sv("__builtin_stdc_rotate_left"), UInt, true, 0);
    builtin_fn_proto(ctx, sv("__builtin_stdc_rotate_right"), UInt, true, 0);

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

static void builtin_typedef(struct parser *ctx, struct list_head *decls, struct sv symbol, struct QualType *type)
{
    LIST_HEAD(empty);

    const char *intern = intern_sv(&ctx->ast->driver->intern, symbol);
    struct Decl *new = CreateTypedefDecl(ctx->ast, BuiltinLoc, intern, type, &empty);
    parser_put(ctx, intern, new, NS_IDENT);

    list_add_tail(&new->node, decls);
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
