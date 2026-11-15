#include "ast.h"

#include "ast_expr.h"
#include "ast_stmt.h"
#include "ast_type.h"

#include <assert.h>
#include <ctype.h>
#include <string.h>

static const char *vdecl_str[] = {
    [VarDecl] = "Var",
    [ParmVarDecl] = "ParmVar",
    [FunctionDecl] = "Function",
    [EnumConstantDecl] = "EnumConstant",
};

static const char *str_binop[] = {
    [BE_Add] = "+",         [BE_Sub] = "-",         [BE_Mul] = "*",        [BE_Div] = "/",        [BE_Rem] = "%",
    [BE_Shl] = "<<",        [BE_Shr] = ">>",        [BE_LT] = "<",         [BE_GT] = ">",         [BE_LE] = "<=",
    [BE_GE] = ">=",         [BE_EQ] = "==",         [BE_NE] = "!=",        [BE_And] = "&",        [BE_Xor] = "^",
    [BE_Or] = "|",          [BE_LAnd] = "&&",       [BE_LOr] = "||",       [BE_Assign] = "=",     [BE_Comma] = ",",
    [BE_MulAssign] = "*=",  [BE_DivAssign] = "/=",  [BE_RemAssign] = "%=", [BE_AddAssign] = "+=", [BE_SubAssign] = "-=",
    [BE_ShlAssign] = "<<=", [BE_ShrAssign] = ">>=", [BE_AndAssign] = "&=", [BE_XorAssign] = "^=", [BE_OrAssign] = "|=",
};

static const char *str_cast[] = {
    [CE_NoOp] = "NoOp",
    [CE_LValueToRValue] = "LValueToRValue",
    [CE_ArrayToPointerDecay] = "ArrayToPointerDecay",
    [CE_FunctionToPointerDecay] = "FunctionToPointerDecay",
    [CE_ToVoid] = "ToVoid",
    [CE_IntegralCast] = "IntegralCast",
    [CE_IntegralToFloating] = "IntegralToFloating",
    [CE_FloatingToIntegral] = "FloatingToIntegral",
    [CE_FloatingCast] = "FloatingCast",
    [CE_IntegralRealToComplex] = "IntegralRealToComplex",
    [CE_FloatingRealToComplex] = "FloatingRealToComplex",
    [CE_IntegralComplexToReal] = "IntegralComplexToReal",
    [CE_FloatingComplexToReal] = "FloatingComplexToReal",
    [CE_IntegralComplexCast] = "IntegralComplexCast",
    [CE_FloatingComplexCast] = "FloatingComplexCast",
    [CE_IntegralComplexToFloatingComplex] = "IntegralComplexToFloatingComplex",
    [CE_FloatingComplexToIntegralComplex] = "FloatingComplexToIntegralComplex",
    [CE_IntegralComplexToBoolean] = "IntegralComplexToBoolean",
    [CE_FloatingComplexToBoolean] = "FloatingComplexToBoolean",
    [CE_IntegralToBoolean] = "IntegralToBoolean",
    [CE_FloatingToBoolean] = "FloatingToBoolean",
    [CE_PointerToBoolean] = "PointerToBoolean",
    [CE_NullToPointer] = "NullToPointer",
    [CE_BitCast] = "BitCast",
    [CE_IntegralToPointer] = "IntegralToPointer",
    [CE_PointerToIntegral] = "PointerToIntegral",
    [CE_VectorSplat] = "VectorSplat",
    [CE_BooleanToSignedIntegral] = "BooleanToSignedIntegral",
};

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

static struct sv sv_escape(struct arena *arena, struct sv s, bool single_quote)
{
    struct sv escaped = sv("");

    for (size_t i = 0; i < s.size; i++) {
        unsigned char c = s.data[i];
        switch (c) {
        case '\n':
            escaped = sv_strcat(arena, escaped, sv("\\n"));
            break;

        case '\r':
            escaped = sv_strcat(arena, escaped, sv("\\r"));
            break;

        case '\t':
            escaped = sv_strcat(arena, escaped, sv("\\t"));
            break;

        case '\v':
            escaped = sv_strcat(arena, escaped, sv("\\v"));
            break;

        case '\f':
            escaped = sv_strcat(arena, escaped, sv("\\f"));
            break;

        case '\a':
            escaped = sv_strcat(arena, escaped, sv("\\a"));
            break;

        case '\b':
            escaped = sv_strcat(arena, escaped, sv("\\b"));
            break;

        case '\\':
            escaped = sv_strcat(arena, escaped, sv("\\\\"));
            break;

        case '\"':
            if (single_quote) {
                escaped = sv_strcat(arena, escaped, sv("\""));
            } else {
                escaped = sv_strcat(arena, escaped, sv("\\\""));
            }
            break;

        case '\'':
            if (single_quote) {
                escaped = sv_strcat(arena, escaped, sv("\\'"));
            } else {
                escaped = sv_strcat(arena, escaped, sv("'"));
            }
            break;

        case '\0':
            escaped = sv_strcat(arena, escaped, sv("\\0"));
            break;

        default:
            if (isprint(c)) {
                escaped = sv_strcat(arena, escaped, sv_new(&s.data[i], 1));
            } else {
                escaped = sv_strcat(arena, escaped, sv_from(fcc_aprintf(arena, "\\x%02x", c)));
            }
            break;
        }
    }

    return escaped;
}

static void ast_dump_flush_null(struct ASTDumper *ctx);
static void ast_dump_flush_attr(struct ASTDumper *ctx, struct Attr *attr);
static void ast_dump_flush_decl(struct ASTDumper *ctx, struct Decl *decl);
static void ast_dump_flush_expr(struct ASTDumper *ctx, struct Expr *expr);
static void ast_dump_flush_stmt(struct ASTDumper *ctx, struct Stmt *stmt);
static void ast_dump_flush_type(struct ASTDumper *ctx, struct QualType *type);
static void ast_dump_flush_assoc(struct ASTDumper *ctx, struct Assoc *assoc);
static void ast_dump_flush_value(struct ASTDumper *ctx, struct APValue *value);

struct ASTNode {
    enum ASTClass {
        AST_NULL,
        AST_NONE,
        AST_ATTR,
        AST_DECL,
        AST_EXPR,
        AST_STMT,
        AST_TYPE,
        AST_ASSOC,
        AST_APVALUE,
    } kind;

    bool end;
    struct ASTNode *prev;

    union {
        struct Attr *attr;
        struct Decl *decl;
        struct Expr *expr;
        struct Stmt *stmt;
        struct QualType *type;
        struct Assoc *assoc;
        struct APValue *value;
    };
};

static inline void InitASTNode(struct ASTNode *new, enum ASTClass kind, void *ptr)
{
    new->kind = kind;

    switch (kind) {
    case AST_NONE:
    case AST_NULL:
        break;
    case AST_ATTR:
        new->attr = ptr;
        break;
    case AST_DECL:
        new->decl = ptr;
        break;
    case AST_EXPR:
        new->expr = ptr;
        break;
    case AST_STMT:
        new->stmt = ptr;
        break;
    case AST_TYPE:
        new->type = ptr;
        break;
    case AST_ASSOC:
        new->assoc = ptr;
        break;
    case AST_APVALUE:
        new->value = ptr;
        break;
    }
}

static inline void ast_dump_push(struct ASTDumper *ctx, bool end)
{
    struct ASTNode *prev = ctx->top;
    if (prev != nullptr) {
        prev->end = end;
    }

    struct ASTNode *new = arena_bump(&ctx->arena, sizeof *new);
    InitASTNode(new, AST_NONE, nullptr);
    new->end = false;
    new->prev = prev;

    ctx->top = new;
}

static inline void ast_dump_pop(struct ASTDumper *ctx)
{
    struct ASTNode *prev = ctx->top->prev;
    InitASTNode(prev, AST_NONE, nullptr);
    ctx->top = prev;
}

void InitASTDumper(struct ASTDumper *ctx, struct ASTContext *ast)
{
    ctx->top = nullptr;
    ctx->context = ast;
    arena_init(&ctx->arena);
}

void ast_dump_flush(struct ASTDumper *ctx, bool end)
{
    struct ASTNode *ast = ctx->top;
    ast_dump_push(ctx, end);

    switch (ast->kind) {
    case AST_NULL:
        ast_dump_flush_null(ctx);
        break;
    case AST_ATTR:
        ast_dump_flush_attr(ctx, ast->attr);
        break;
    case AST_DECL:
        ast_dump_flush_decl(ctx, ast->decl);
        break;
    case AST_EXPR:
        ast_dump_flush_expr(ctx, ast->expr);
        break;
    case AST_STMT:
        ast_dump_flush_stmt(ctx, ast->stmt);
        break;
    case AST_TYPE:
        ast_dump_flush_type(ctx, ast->type);
        break;
    case AST_ASSOC:
        ast_dump_flush_assoc(ctx, ast->assoc);
        break;
    case AST_APVALUE:
        ast_dump_flush_value(ctx, ast->value);
        break;
    default:
        break;
    }

    ast_dump_pop(ctx);
}

static inline void ast_dump_null(struct ASTDumper *ctx)
{
    ast_dump_flush(ctx, false);
    InitASTNode(ctx->top, AST_NULL, nullptr);
}

static inline void ast_dump_attr(struct ASTDumper *ctx, struct Attr *attr)
{
    if (attr && attr->kind != VectorSizeAttr && attr->kind != ExtVectorTypeAttr) {
        ast_dump_flush(ctx, false);
        InitASTNode(ctx->top, AST_ATTR, attr);
    }
}

static inline void ast_dump_decl(struct ASTDumper *ctx, struct Decl *decl)
{
    if (decl) {
        ast_dump_flush(ctx, false);
        InitASTNode(ctx->top, AST_DECL, decl);
    }
}

static inline void ast_dump_expr(struct ASTDumper *ctx, struct Expr *expr)
{
    if (expr) {
        ast_dump_flush(ctx, false);
        InitASTNode(ctx->top, AST_EXPR, expr);
    }
}

static inline void ast_dump_stmt(struct ASTDumper *ctx, struct Stmt *stmt)
{
    if (stmt) {
        ast_dump_flush(ctx, false);
        InitASTNode(ctx->top, AST_STMT, stmt);
    }
}

static inline void ast_dump_type(struct ASTDumper *ctx, struct QualType *type)
{
    if (type) {
        ast_dump_flush(ctx, false);
        InitASTNode(ctx->top, AST_TYPE, type);
    }
}

static inline void ast_dump_assoc(struct ASTDumper *ctx, struct Assoc *assoc)
{
    if (assoc) {
        ast_dump_flush(ctx, false);
        InitASTNode(ctx->top, AST_ASSOC, assoc);
    }
}

static inline void ast_dump_value(struct ASTDumper *ctx, struct APValue *value)
{
    if (value) {
        ast_dump_flush(ctx, false);
        InitASTNode(ctx->top, AST_APVALUE, value);
    }
}

static inline void ast_dump_attrs(struct ASTDumper *ctx, struct list_head *attrs)
{
    struct Attr *it;
    list_for_each_entry (it, attrs, node) {
        ast_dump_attr(ctx, it);
    }
}

static inline void ast_dump_decls(struct ASTDumper *ctx, struct list_head *decls)
{
    struct Decl *it;
    list_for_each_entry (it, decls, node) {
        ast_dump_decl(ctx, it);
    }
}

static inline void ast_dump_exprs(struct ASTDumper *ctx, struct list_head *exprs)
{
    struct Expr *it;
    list_for_each_entry (it, exprs, node) {
        ast_dump_expr(ctx, it);
    }
}

static inline void ast_dump_stmts(struct ASTDumper *ctx, struct list_head *stmts)
{
    struct Stmt *it;
    list_for_each_entry (it, stmts, node) {
        ast_dump_stmt(ctx, it);
    }
}

static inline void ast_dump_types(struct ASTDumper *ctx, struct list_head *types)
{
    struct QualType *it;
    list_for_each_entry (it, types, node) {
        ast_dump_type(ctx, it);
    }
}

static inline void ast_dump_assocs(struct ASTDumper *ctx, struct list_head *assocs)
{
    struct Assoc *it;
    list_for_each_entry (it, assocs, node) {
        ast_dump_assoc(ctx, it);
    }
}

static void ast_dump_indent_prefix(struct ASTNode *node)
{
    if (!node)
        return;

    ast_dump_indent_prefix(node->prev);

    if (node->end) {
        fcc_printf("  ");
    } else {
        report_printf(AEC_BLUE, "| ");
    }
}

static void ast_dump_indent(struct ASTDumper *ctx)
{
    if (!ctx->top || !ctx->top->prev)
        return;

    struct ASTNode *node = ctx->top->prev;
    ast_dump_indent_prefix(node->prev);
    report_printf(AEC_BLUE, node->end ? "`-" : "|-");
}

static inline void ast_dump_symbol(struct sv symbol)
{
    report_printf(AEC_CYAN_BOLD, "'%S'", symbol);
}

static inline void ast_dump_pointer(const void *ptr)
{
    report_printf(AEC_YELLOW, "%p", ptr);
}

static inline void ast_dump_typename(struct ASTDumper *ctx, struct QualType *type)
{
    report_printf(AEC_GREEN, "'%T'", type);
}

static inline void ast_dump_typename_sugar(struct ASTDumper *ctx, struct QualType *type)
{
    ast_dump_typename(ctx, type);

    struct QualType *canon = type_desugar(ctx->context, type);
    if (type_kind(type->base) != type_kind(canon->base)) {
        fcc_printf(":");
        report_printf(AEC_GREEN, "'%T'", canon);
    }
}

static inline void ast_dump_location(struct SrcLoc loc)
{
    if (loc.line == 0 || loc.column == 0) {
        fcc_printf(" <");
        report_printf(AEC_YELLOW, "<invalid sloc>");
        fcc_printf("> ");
        report_printf(AEC_YELLOW, "<invalid sloc>");
    } else {
        fcc_printf(" <");
        report_printf(AEC_YELLOW, "line:%zu:%zu", loc.line, loc.column);
        fcc_printf(", ");
        report_printf(AEC_YELLOW, "col:%zu", loc.column);
        fcc_printf("> ");
        report_printf(AEC_YELLOW, "col:%zu", loc.column);
    }
}

static inline void ast_dump_name(struct ASTDumper *ctx, const char *color, const char *name, const void *ptr,
                                 struct SrcLoc loc)
{
    ast_dump_indent(ctx);
    report_printf(color, "%s ", name);
    ast_dump_pointer(ptr);
    ast_dump_location(loc);
}

static inline void ast_dump_redecl(struct ASTDumper *ctx, const char *name, struct Redecl *redecl)
{
    ast_dump_indent(ctx);
    report_printf(AEC_GREEN_BOLD, "%s ", name);

    ast_dump_pointer(&redecl->decl);
    if (redecl->prev != redecl) {
        fcc_printf(" prev %p", redecl->prev);
    }

    ast_dump_location(redecl->Loc);
}

static inline void ast_dump_decl_name(struct ASTDumper *ctx, const char *name, struct Decl *decl, struct QualType *type)
{
    ast_dump_name(ctx, AEC_GREEN_BOLD, name, decl, decl->Loc);
    if (!sv_empty(decl->symbol)) {
        fcc_printf(" ");
        report_printf(AEC_CYAN_BOLD, "%S", decl->symbol);
    }

    if (type) {
        fcc_printf(" ");
        ast_dump_typename_sugar(ctx, type);
    }
}

static inline void ast_dump_expr_name(struct ASTDumper *ctx, const char *name, struct Expr *expr)
{
    ast_dump_name(ctx, AEC_MAGENTA_BOLD, name, expr, expr->Loc);
    fcc_printf(" ");
    ast_dump_typename_sugar(ctx, expr->type);

    if (IsLValueExpr(expr)) {
        fcc_printf(" ");
        report_printf(AEC_CYAN, "lvalue");
    } else if (IsXValueExpr(expr)) {
        fcc_printf(" ");
        report_printf(AEC_CYAN, "xvalue");
    }
}

static inline void ast_dump_stmt_name(struct ASTDumper *ctx, const char *name, struct Stmt *stmt)
{
    ast_dump_name(ctx, AEC_MAGENTA_BOLD, name, stmt, stmt->Loc);
}

static inline void ast_dump_type_name(struct ASTDumper *ctx, const char *name, struct QualType *type)
{
    ast_dump_indent(ctx);
    report_printf(AEC_GREEN, "%s", name);
    fcc_printf(" ");
    ast_dump_pointer(type);
    fcc_printf(" ");
    ast_dump_typename(ctx, type);
}

static inline void ast_dump_type_declref(struct ASTDumper *ctx, const char *kind, const void *ptr, struct sv symbol)
{
    ast_dump_push(ctx, true);
    ast_dump_indent(ctx);
    report_printf(AEC_GREEN, "%s", kind);
    fcc_printf(" ");
    ast_dump_pointer(ptr);
    fcc_printf(" ");
    ast_dump_symbol(symbol);
    fcc_printf("\n");
    ast_dump_pop(ctx);
}

static void ast_dump_flush_null(struct ASTDumper *ctx)
{
    ast_dump_indent(ctx);
    report_printf(AEC_BLUE, "<<<NULL>>>\n");
    ast_dump_flush(ctx, true);
}

static void ast_dump_flush_attr(struct ASTDumper *ctx, struct Attr *attr)
{
    static const char *str_attr[] = {
        [AlignedAttr] = "AlignedAttr",         [AlwaysInlineAttr] = "AlwaysInlineAttr",
        [BuiltinAttr] = "BuiltinAttr",         [DeprecatedAttr] = "DeprecatedAttr",
        [FallthroughAttr] = "FallthroughAttr", [MaxFieldAlignmentAttr] = "MaxFieldAlignmentAttr",
        [MaybeUnusedAttr] = "MaybeUnusedAttr", [NodiscardAttr] = "NodiscardAttr",
        [NoreturnAttr] = "NoreturnAttr",       [ReproducibleAttr] = "ReproducibleAttr",
        [UnsequencedAttr] = "UnsequencedAttr",
    };

    if (attr->kind == BuiltinAttr) {
        auto derived = container_of(attr, struct BuiltinAttr, attr);
        ast_dump_name(ctx, AEC_BLUE, str_attr[attr->kind], attr, attr->Loc);
        fcc_printf(" Implicit %u\n", derived->builtin);
    } else if (attr->kind == AlignedAttr) {
        auto derived = container_of(attr, struct AlignedAttr, attr);
        ast_dump_name(ctx, AEC_BLUE, str_attr[attr->kind], attr, attr->Loc);
        fcc_printf(derived->gnu ? " aligned" : " alignas");

        if (derived->type) {
            fcc_printf(" ");
            ast_dump_typename(ctx, derived->type);
            fcc_printf("\n");
        } else {
            assert(derived->expr);
            fcc_printf("\n");
            ast_dump_expr(ctx, derived->expr);
        }
    } else if (attr->kind == MaxFieldAlignmentAttr) {
        auto derived = container_of(attr, struct MaxFieldAlignmentAttr, attr);
        ast_dump_name(ctx, AEC_BLUE, str_attr[attr->kind], attr, attr->Loc);
        fcc_printf(" Implicit %zu\n", derived->alignment);
    } else {
        ast_dump_name(ctx, AEC_BLUE, str_attr[attr->kind], attr, attr->Loc);
        fcc_printf(" ");
        report_printf(AEC_CYAN_BOLD, "\"\" \"\"");
        fcc_printf("\n");
    }

    ast_dump_flush(ctx, true);
}

static inline void ast_dump_indirect_field(struct ASTDumper *ctx, struct FieldDecl *field, bool end)
{
    ast_dump_indent(ctx);
    report_printf(AEC_GREEN_BOLD, "Field ");
    ast_dump_pointer(field);

    if (!end) {
        report_printf(AEC_CYAN_BOLD, " field_index %zu", field->index);
    }

    if (!sv_empty(field->symbol)) {
        fcc_printf(" ");
        ast_dump_symbol(field->symbol);
    }

    if (field->type) {
        fcc_printf(" ");
        ast_dump_typename(ctx, field->type);
    }

    fcc_printf("\n");
}

static void ast_dump_flush_decl(struct ASTDumper *ctx, struct Decl *decl)
{
    switch (decl->kind) {
    case EnumConstantDecl: {
        auto derived = container_of(decl, struct EnumConstantDecl, decl);
        ast_dump_name(ctx, AEC_GREEN_BOLD, "EnumConstantDecl", derived, derived->Loc);

        if (derived->is_referenced) {
            fcc_printf(" referenced");
        }

        if (!sv_empty(derived->symbol)) {
            fcc_printf(" ");
            report_printf(AEC_CYAN_BOLD, "%S", derived->symbol);
        }

        fcc_printf(" ");
        ast_dump_typename_sugar(ctx, derived->type);
        fcc_printf("\n");

        ast_dump_expr(ctx, derived->expr);
        ast_dump_attrs(ctx, &derived->attrs);
        break;
    }

    case EnumDecl: {
        auto derived = container_of(decl, struct EnumDecl, decl);
        ast_dump_redecl(ctx, "EnumDecl", &derived->redecl);

        if (!sv_empty(derived->symbol)) {
            fcc_printf(" ");
            report_printf(AEC_CYAN_BOLD, "%S", derived->symbol);
        }

        if (derived->underlying) {
            fcc_printf(" ");
            ast_dump_typename_sugar(ctx, derived->underlying);
        }

        fcc_printf("\n");
        ast_dump_decls(ctx, &derived->enums);
        ast_dump_attrs(ctx, &derived->attrs);
        break;
    }

    case FieldDecl: {
        auto derived = container_of(decl, struct FieldDecl, decl);
        ast_dump_name(ctx, AEC_GREEN_BOLD, "FieldDecl", derived, derived->Loc);

        struct Type *canon = type_canonical(derived->type->base);
        bool is_implicit = sv_empty(derived->symbol) && IsRecordType(canon);

        if (is_implicit) {
            fcc_printf(" ");
            report_printf(AEC_CYAN, "implicit");
        }

        if (!sv_empty(derived->symbol)) {
            fcc_printf(" ");
            report_printf(AEC_CYAN_BOLD, "%S", derived->symbol);
        }

        if (derived->is_invalid) {
            fcc_printf(" invalid");
        }

        fcc_printf(" ");
        ast_dump_typename(ctx, derived->type);
        fcc_printf("\n");

        ast_dump_expr(ctx, derived->bits);
        ast_dump_attrs(ctx, &derived->attrs);
        break;
    }

    case IndirectFieldDecl: {
        auto derived = container_of(decl, struct IndirectFieldDecl, decl);
        ast_dump_name(ctx, AEC_GREEN_BOLD, "IndirectFieldDecl", derived, derived->Loc);
        fcc_printf(" ");
        report_printf(AEC_CYAN, "implicit");

        if (!sv_empty(derived->symbol)) {
            fcc_printf(" ");
            report_printf(AEC_CYAN_BOLD, "%S", derived->symbol);
        }

        if (derived->type) {
            fcc_printf(" ");
            ast_dump_typename(ctx, derived->type);
        }
        fcc_printf("\n");

        for (size_t i = 0; i < derived->num_paths; i++) {
            bool end = (i + 1 == derived->num_paths);
            ast_dump_push(ctx, end && list_empty(&derived->attrs));
            ast_dump_indirect_field(ctx, derived->paths[i], end);
            ast_dump_pop(ctx);
        }

        ast_dump_attrs(ctx, &derived->attrs);
        break;
    }

    case FunctionDecl: {
        auto derived = container_of(decl, struct FunctionDecl, decl);
        ast_dump_redecl(ctx, "FunctionDecl", &derived->redecl);

        if (!sv_empty(derived->symbol)) {
            fcc_printf(" ");
            report_printf(AEC_CYAN_BOLD, "%S", derived->symbol);
        }

        if (derived->type) {
            fcc_printf(" ");
            ast_dump_typename_sugar(ctx, derived->type);
        }

        if (derived->is_extern) {
            fcc_printf(" extern");
        }

        if (derived->is_static) {
            fcc_printf(" static");
        }

        if (derived->is_inline) {
            fcc_printf(" inline");
        }

        fcc_printf("\n");
        ast_dump_decls(ctx, &derived->params);
        ast_dump_stmt(ctx, derived->body);
        ast_dump_attrs(ctx, &derived->attrs);
        break;
    }

    case LabelDecl: {
        auto derived = container_of(decl, struct LabelDecl, decl);
        ast_dump_decl_name(ctx, "LabelDecl", &derived->decl, nullptr);
        fcc_printf("\n");
        ast_dump_attrs(ctx, &derived->attrs);
        break;
    }

    case ParmVarDecl: {
        auto derived = container_of(decl, struct ParmVarDecl, decl);
        if (!IsVoidType(derived->type->base)) {
            ast_dump_decl_name(ctx, "ParmVarDecl", &derived->decl, derived->type);
            fcc_printf("\n");
            ast_dump_attrs(ctx, &derived->attrs);
        }
        break;
    }

    case RecordDecl: {
        auto derived = container_of(decl, struct RecordDecl, decl);
        ast_dump_redecl(ctx, "RecordDecl", &derived->redecl);

        if (derived->is_invalid) {
            fcc_printf(" invalid");
        }

        fcc_printf(" %s", derived->is_union ? "union" : "struct");

        if (!sv_empty(derived->symbol)) {
            fcc_printf(" ");
            report_printf(AEC_CYAN_BOLD, "%S", derived->symbol);
        }

        if (!list_empty(&derived->fields)) {
            fcc_printf(" definition");
        }

        fcc_printf("\n");
        ast_dump_attrs(ctx, &derived->attrs);
        ast_dump_decls(ctx, &derived->fields);
        break;
    }

    case StaticAssertDecl: {
        auto derived = container_of(decl, struct StaticAssertDecl, decl);
        ast_dump_decl_name(ctx, "StaticAssertDecl", &derived->decl, nullptr);
        fcc_printf("\n");
        ast_dump_expr(ctx, derived->cond);

        if (derived->message) {
            ast_dump_expr(ctx, derived->message);
        } else {
            ast_dump_null(ctx);
        }

        ast_dump_attrs(ctx, &derived->attrs);
        break;
    }

    case TypedefDecl: {
        auto derived = container_of(decl, struct TypedefDecl, decl);
        ast_dump_decl_name(ctx, "TypedefDecl", &derived->decl, derived->type);
        fcc_printf("\n");
        ast_dump_type(ctx, derived->type);
        ast_dump_attrs(ctx, &derived->attrs);
        break;
    }

    case VarDecl: {
        auto derived = container_of(decl, struct VarDecl, decl);
        ast_dump_redecl(ctx, "VarDecl", &derived->redecl);

        if (derived->is_referenced) {
            fcc_printf(" referenced");
        }

        if (!sv_empty(derived->symbol)) {
            fcc_printf(" ");
            report_printf(AEC_CYAN_BOLD, "%S", derived->symbol);
        }

        if (derived->type) {
            fcc_printf(" ");
            ast_dump_typename(ctx, derived->type);
        }

        if (derived->is_extern) {
            fcc_printf(" extern");
        }

        if (derived->is_static) {
            fcc_printf(" static");
        }

        if (derived->is_constexpr) {
            fcc_printf(" constexpr");
        }

        if (derived->is_nrvo) {
            fcc_printf(" nrvo");
        }

        if (derived->expr) {
            fcc_printf(" cinit");
        }
        fcc_printf("\n");

        if (derived->value) {
            ast_dump_value(ctx, derived->value);
        }

        ast_dump_expr(ctx, derived->expr);
        ast_dump_attrs(ctx, &derived->attrs);
        break;
    }

    default:
        unreachable();
    }

    ast_dump_flush(ctx, true);
}

static void ast_dump_flush_assoc(struct ASTDumper *ctx, struct Assoc *assoc)
{
    ast_dump_indent(ctx);

    if (assoc->type) {
        fcc_printf("case ");
        ast_dump_typename(ctx, assoc->type);

        if (assoc->IsSelected) {
            fcc_printf(" selected");
        }

        fcc_printf("\n");
        ast_dump_type(ctx, assoc->type);
        ast_dump_expr(ctx, assoc->expr);
    } else {
        fcc_printf("default");

        if (assoc->IsSelected) {
            fcc_printf(" selected");
        }

        fcc_printf("\n");
        ast_dump_expr(ctx, assoc->expr);
    }

    ast_dump_flush(ctx, true);
}

static void ast_dump_flush_expr(struct ASTDumper *ctx, struct Expr *expr)
{
    switch (expr->kind) {
    case RecoveryExpr:
        ast_dump_expr_name(ctx, "RecoveryExpr", expr);
        report_printf(AEC_RED_BOLD, " contains-errors");
        fcc_printf("\n");
        break;

    case OffsetOfExpr: {
        auto derived = container_of(expr, struct OffsetOfExpr, expr);
        ast_dump_expr_name(ctx, "OffsetOfExpr", expr);
        fcc_printf("\n");

        struct OffsetOfNode *it;
        list_for_each_entry (it, &derived->nodes, node) {
            if (it->index) {
                ast_dump_expr(ctx, it->index);
            }
        }
        break;
    }

    case NullptrLiteralExpr:
        ast_dump_expr_name(ctx, "CXXNullPtrLiteralExpr", expr);
        fcc_printf("\n");
        break;

    case IntegerLiteral: {
        auto derived = container_of(expr, struct IntegerLiteral, expr);
        ast_dump_expr_name(ctx, "IntegerLiteral", expr);
        report_printf(AEC_CYAN_BOLD, " %I\n", derived->value);
        break;
    }

    case FloatingLiteral: {
        auto derived = container_of(expr, struct FloatingLiteral, expr);
        ast_dump_expr_name(ctx, "FloatingLiteral", expr);
        report_printf(AEC_CYAN_BOLD, " %e\n", mpf_to_f64(derived->value));
        break;
    }

    case CharacterLiteral: {
        auto derived = container_of(expr, struct CharacterLiteral, expr);
        ast_dump_expr_name(ctx, "CharacterLiteral", expr);
        report_printf(AEC_CYAN_BOLD, " %d\n", derived->value);
        break;
    }

    case StringLiteral: {
        auto derived = container_of(expr, struct StringLiteral, expr);
        ast_dump_expr_name(ctx, "StringLiteral", expr);
        report_printf(AEC_CYAN_BOLD, " \"%S\"\n", sv_escape(&ctx->arena, derived->value, false));
        break;
    }

    case BoolLiteralExpr: {
        auto derived = container_of(expr, struct BoolLiteral, expr);
        ast_dump_expr_name(ctx, "CXXBoolLiteralExpr", expr);
        report_printf(AEC_CYAN_BOLD, " %s", derived->value ? "true" : "false");
        fcc_printf("\n");
        break;
    }

    case PredefinedExpr: {
        auto derived = container_of(expr, struct PredefinedExpr, expr);
        ast_dump_expr_name(ctx, "PredefinedExpr", expr);
        report_printf(AEC_CYAN_BOLD, " \"%S\"\n", derived->value);
        break;
    }

    case ConstantExpr: {
        auto derived = container_of(expr, struct ConstantExpr, expr);
        ast_dump_expr_name(ctx, "ConstantExpr", expr);
        fcc_printf("\n");
        ast_dump_value(ctx, derived->value);
        ast_dump_expr(ctx, derived->sub);
        break;
    }

    case ParenExpr: {
        auto derived = container_of(expr, struct ParenExpr, expr);
        ast_dump_expr_name(ctx, "ParenExpr", expr);
        fcc_printf("\n");
        ast_dump_expr(ctx, derived->sub);
        break;
    }

    case StmtExpr: {
        auto derived = container_of(expr, struct StmtExpr, expr);
        ast_dump_expr_name(ctx, "StmtExpr", expr);
        fcc_printf("\n");
        ast_dump_stmt(ctx, &derived->sub->stmt);
        break;
    }

    case DeclRefExpr: {
        auto derived = container_of(expr, struct DeclRefExpr, expr);
        struct ValueDecl *vdecl = derived->decl;
        ast_dump_expr_name(ctx, "DeclRefExpr", expr);
        fcc_printf(" ");
        report_printf(AEC_GREEN_BOLD, "%s", vdecl_str[vdecl->kind]);
        fcc_printf(" ");
        ast_dump_pointer(vdecl);
        fcc_printf(" ");
        ast_dump_symbol(vdecl->symbol);
        fcc_printf(" ");
        ast_dump_typename(ctx, derived->type);
        fcc_printf("\n");
        break;
    }

    case ImplicitCastExpr: {
        auto derived = container_of(expr, struct CastExpr, expr);
        ast_dump_expr_name(ctx, "ImplicitCastExpr", expr);
        fcc_printf(" <");
        report_printf(AEC_RED, "%s", str_cast[derived->opcode]);
        fcc_printf(">\n");
        ast_dump_expr(ctx, derived->sub);
        break;
    }

    case CStyleCastExpr: {
        auto derived = container_of(expr, struct CastExpr, expr);
        ast_dump_expr_name(ctx, "CStyleCastExpr", expr);
        fcc_printf(" <");
        report_printf(AEC_RED, "%s", str_cast[derived->opcode]);
        fcc_printf(">\n");
        ast_dump_expr(ctx, derived->sub);
        break;
    }

    case UnaryExpr: {
        static const char *str_uniop[] = {
            [UE_PostInc] = "++", [UE_PostDec] = "--", [UE_PreInc] = "++", [UE_PreDec] = "--", [UE_AddrOf] = "&",
            [UE_Deref] = "*",    [UE_Plus] = "+",     [UE_Minus] = "-",   [UE_Not] = "~",     [UE_LNot] = "!",
        };

        auto derived = container_of(expr, struct UnaryExpr, expr);
        enum UnaryClass opcode = derived->opcode;
        ast_dump_expr_name(ctx, "UnaryOperator", expr);
        fcc_printf(opcode == UE_PostInc || opcode == UE_PostDec ? " postfix" : " prefix");
        fcc_printf(" '%s'\n", str_uniop[opcode]);
        ast_dump_expr(ctx, derived->sub);
        break;
    }

    case BinaryExpr: {
        auto derived = container_of(expr, struct BinaryExpr, expr);
        ast_dump_expr_name(ctx, "BinaryOperator", expr);
        fcc_printf(" '%s'\n", str_binop[derived->opcode]);
        ast_dump_expr(ctx, derived->LHS);
        ast_dump_expr(ctx, derived->RHS);
        break;
    }

    case CompoundAssignExpr: {
        auto derived = container_of(expr, struct CompoundAssignExpr, expr);
        ast_dump_expr_name(ctx, "CompoundAssignOperator", expr);
        fcc_printf(" '%s'", str_binop[derived->opcode]);
        fcc_printf(" ComputeLHSTy=");
        ast_dump_typename(ctx, derived->ComputeLHSTy);
        fcc_printf(" ComputeResultTy=");
        ast_dump_typename(ctx, derived->ComputeResultTy);
        fcc_printf("\n");
        ast_dump_expr(ctx, derived->LHS);
        ast_dump_expr(ctx, derived->RHS);
        break;
    }

    case ConditionalExpr: {
        auto derived = container_of(expr, struct ConditionalExpr, expr);
        ast_dump_expr_name(ctx, "ConditionalOperator", expr);
        fcc_printf("\n");
        ast_dump_expr(ctx, derived->Cond);
        ast_dump_expr(ctx, derived->LHS);
        ast_dump_expr(ctx, derived->RHS);
        break;
    }

    case BinaryConditionalExpr: {
        auto derived = container_of(expr, struct ConditionalExpr, expr);
        ast_dump_expr_name(ctx, "BinaryConditionalOperator", expr);
        fcc_printf("\n");
        ast_dump_expr(ctx, derived->Cond);
        ast_dump_expr(ctx, derived->LHS);
        ast_dump_expr(ctx, derived->RHS);
        break;
    }

    case CallExpr: {
        auto derived = container_of(expr, struct CallExpr, expr);
        ast_dump_expr_name(ctx, "CallExpr", expr);
        fcc_printf("\n");
        ast_dump_expr(ctx, derived->callee);
        ast_dump_exprs(ctx, &derived->args);
        break;
    }

    case MaterializeTemporaryExpr: {
        auto derived = container_of(expr, struct MaterializeTemporaryExpr, expr);
        ast_dump_expr_name(ctx, "MaterializeTemporaryExpr", expr);
        fcc_printf("\n");
        ast_dump_expr(ctx, derived->sub);
        break;
    }

    case MemberExpr: {
        auto derived = container_of(expr, struct MemberExpr, expr);
        ast_dump_expr_name(ctx, "MemberExpr", expr);

        if (!sv_empty(derived->member->symbol)) {
            fcc_printf(" %s", derived->IsArrow ? "->" : ".");
            report_printf(AEC_CYAN_BOLD, "%S", derived->member->symbol);
        }

        fcc_printf(" ");
        ast_dump_pointer(derived->member);
        fcc_printf("\n");
        ast_dump_expr(ctx, derived->base);
        break;
    }

    case ArraySubscriptExpr: {
        auto derived = container_of(expr, struct ArraySubscriptExpr, expr);
        ast_dump_expr_name(ctx, "ArraySubscriptExpr", expr);
        fcc_printf("\n");
        ast_dump_expr(ctx, derived->LHS);
        ast_dump_expr(ctx, derived->RHS);
        break;
    }

    case AtomicExpr: {
        auto derived = container_of(expr, struct AtomicExpr, expr);
        ast_dump_expr_name(ctx, "AtomicExpr", expr);
        fcc_printf(" %s\n", derived->opcode == AtomicLoad ? "__atomic_load_n" : "__atomic_store_n");
        ast_dump_expr(ctx, derived->ptr);
        ast_dump_expr(ctx, derived->order);
        if (derived->value) {
            ast_dump_expr(ctx, derived->value);
        }
        break;
    }

    case ImplicitValueInitExpr: {
        ast_dump_expr_name(ctx, "ImplicitValueInitExpr", expr);
        fcc_printf("\n");
        break;
    }

    case InitListExpr: {
        auto derived = container_of(expr, struct InitListExpr, expr);
        ast_dump_name(ctx, AEC_MAGENTA_BOLD, "InitListExpr", derived, derived->Loc);
        fcc_printf(" ");
        ast_dump_typename(ctx, derived->type);

        if (derived->field) {
            fcc_printf(" field ");
            report_printf(AEC_GREEN_BOLD, "Field ");
            ast_dump_pointer(derived->field);

            if (!sv_empty(derived->field->symbol)) {
                fcc_printf(" ");
                ast_dump_symbol(derived->field->symbol);
            }

            fcc_printf(" ");
            ast_dump_typename(ctx, derived->field->type);
        }

        fcc_printf("\n");
        ast_dump_exprs(ctx, &derived->inits);
        break;
    }

    case CompoundLiteralExpr: {
        auto derived = container_of(expr, struct CompoundLiteralExpr, expr);
        ast_dump_expr_name(ctx, "CompoundLiteralExpr", expr);
        fcc_printf("\n");
        ast_dump_expr(ctx, &derived->init->expr);
        break;
    }

    case VaArgExpr: {
        auto derived = container_of(expr, struct VaArgExpr, expr);
        ast_dump_expr_name(ctx, "VAArgExpr", expr);
        fcc_printf("\n");
        ast_dump_expr(ctx, derived->sub);
        break;
    }

    case UnaryExprOrTypeTraitExpr: {
        auto derived = container_of(expr, struct UnaryExprOrTypeTraitExpr, expr);
        ast_dump_expr_name(ctx, "UnaryExprOrTypeTraitExpr", expr);
        fcc_printf(" %s", derived->IsSizeof ? "sizeof" : "alignof");
        if (derived->SubType) {
            fcc_printf(" ");
            ast_dump_typename(ctx, derived->SubType);
            fcc_printf("\n");
        } else {
            fcc_printf("\n");
            ast_dump_expr(ctx, derived->SubExpr);
        }
        break;
    }

    case GenericSelectionExpr: {
        auto derived = container_of(expr, struct GenericExpr, expr);
        ast_dump_expr_name(ctx, "GenericSelectionExpr", expr);
        fcc_printf("\n");
        ast_dump_expr(ctx, derived->cond);
        ast_dump_type(ctx, derived->type);
        ast_dump_assocs(ctx, &derived->assocs);
        break;
    }

    default:
        unreachable();
    }

    ast_dump_flush(ctx, true);
}

static void ast_dump_flush_stmt(struct ASTDumper *ctx, struct Stmt *stmt)
{
    switch (stmt->kind) {
    case NullStmt:
        ast_dump_stmt_name(ctx, "NullStmt", stmt);
        fcc_printf("\n");
        break;

    case BreakStmt:
        ast_dump_stmt_name(ctx, "BreakStmt", stmt);
        fcc_printf("\n");
        break;

    case ContinueStmt:
        ast_dump_stmt_name(ctx, "ContinueStmt", stmt);
        fcc_printf("\n");
        break;

    case AttributedStmt: {
        auto derived = container_of(stmt, struct AttributedStmt, stmt);
        ast_dump_stmt_name(ctx, "AttributedStmt", stmt);
        fcc_printf("\n");
        ast_dump_stmt(ctx, derived->Sub);
        ast_dump_attrs(ctx, &derived->attrs);
        break;
    }

    case CompoundStmt: {
        auto derived = container_of(stmt, struct CompoundStmt, stmt);
        ast_dump_stmt_name(ctx, "CompoundStmt", stmt);
        fcc_printf("\n");
        ast_dump_stmts(ctx, &derived->stmts);
        break;
    }

    case DeclStmt: {
        auto derived = container_of(stmt, struct DeclStmt, stmt);
        ast_dump_stmt_name(ctx, "DeclStmt", stmt);
        fcc_printf("\n");
        ast_dump_decls(ctx, &derived->decls->decls);
        break;
    }

    case ReturnStmt: {
        auto derived = container_of(stmt, struct ReturnStmt, stmt);
        ast_dump_stmt_name(ctx, "ReturnStmt", stmt);

        struct VarDecl *nrvo = derived->nrvo;
        if (nrvo && nrvo->is_nrvo) {
            fcc_printf(" nrvo_candidate(");
            report_printf(AEC_GREEN_BOLD, "Var");
            fcc_printf(" ");
            ast_dump_pointer(nrvo);
            fcc_printf(" ");
            ast_dump_symbol(nrvo->symbol);
            fcc_printf(" ");
            ast_dump_typename(ctx, nrvo->type);
            fcc_printf(")");
        }

        fcc_printf("\n");
        ast_dump_expr(ctx, derived->result);
        break;
    }

    case IfStmt: {
        auto derived = container_of(stmt, struct IfStmt, stmt);
        ast_dump_stmt_name(ctx, "IfStmt", stmt);
        fcc_printf("\n");
        ast_dump_expr(ctx, derived->cond);
        ast_dump_stmt(ctx, derived->then_stmt);
        ast_dump_stmt(ctx, derived->else_stmt);
        break;
    }

    case WhileStmt: {
        auto derived = container_of(stmt, struct WhileStmt, stmt);
        ast_dump_stmt_name(ctx, "WhileStmt", stmt);
        fcc_printf("\n");
        ast_dump_expr(ctx, derived->cond);
        ast_dump_stmt(ctx, derived->body);
        break;
    }

    case DoStmt: {
        auto derived = container_of(stmt, struct DoStmt, stmt);
        ast_dump_stmt_name(ctx, "DoStmt", stmt);
        fcc_printf("\n");
        ast_dump_stmt(ctx, derived->body);
        ast_dump_expr(ctx, derived->cond);
        break;
    }

    case ForStmt: {
        auto derived = container_of(stmt, struct ForStmt, stmt);
        ast_dump_stmt_name(ctx, "ForStmt", stmt);
        fcc_printf("\n");
        ast_dump_stmt(ctx, derived->init);
        ast_dump_expr(ctx, derived->cond);
        ast_dump_expr(ctx, derived->iter);
        ast_dump_stmt(ctx, derived->body);
        break;
    }

    case SwitchStmt: {
        auto derived = container_of(stmt, struct SwitchStmt, stmt);
        ast_dump_stmt_name(ctx, "SwitchStmt", stmt);
        fcc_printf("\n");
        ast_dump_expr(ctx, derived->cond);
        ast_dump_stmt(ctx, derived->body);
        break;
    }

    case CaseStmt: {
        auto derived = container_of(stmt, struct CaseStmt, stmt);
        ast_dump_stmt_name(ctx, "CaseStmt", stmt);
        fcc_printf("\n");
        ast_dump_expr(ctx, derived->Cond);
        ast_dump_stmt(ctx, derived->Sub);
        break;
    }

    case DefaultStmt: {
        auto derived = container_of(stmt, struct DefaultStmt, stmt);
        ast_dump_stmt_name(ctx, "DefaultStmt", stmt);
        fcc_printf("\n");
        ast_dump_stmt(ctx, derived->Sub);
        break;
    }

    case GotoStmt: {
        auto derived = container_of(stmt, struct GotoStmt, stmt);
        ast_dump_stmt_name(ctx, "GotoStmt", stmt);

        struct LabelDecl *label = derived->target_decl;
        if (!sv_empty(label->symbol)) {
            fcc_printf(" ");
            ast_dump_symbol(label->symbol);
            fcc_printf(" ");
            ast_dump_pointer(label);
        }

        fcc_printf("\n");
        break;
    }

    case LabelStmt: {
        auto derived = container_of(stmt, struct LabelStmt, stmt);
        ast_dump_stmt_name(ctx, "LabelStmt", stmt);

        struct LabelDecl *label = derived->decl;
        if (!sv_empty(label->symbol)) {
            fcc_printf(" ");
            ast_dump_symbol(label->symbol);
        }

        fcc_printf("\n");
        ast_dump_stmt(ctx, derived->Sub);
        break;
    }

    case ExprStmt: {
        auto derived = container_of(stmt, struct ExprStmt, stmt);
        ast_dump_stmt_name(ctx, "ExprStmt", stmt);
        fcc_printf("\n");
        ast_dump_expr(ctx, derived->expr);
        break;
    }
    }

    ast_dump_flush(ctx, true);
}

static void ast_dump_flush_type(struct ASTDumper *ctx, struct QualType *type)
{
    if (type->quals) {
        ast_dump_type_name(ctx, "QualType ", type);
        if (type->quals & TQ_CONST) {
            fcc_printf(" const");
        }
        if (type->quals & TQ_RESTRICT) {
            fcc_printf(" restrict");
        }
        if (type->quals & TQ_VOLATILE) {
            fcc_printf(" volatile");
        }
        fcc_printf("\n");
        ast_dump_type(ctx, type_unqual(ctx->context, type));
        ast_dump_flush(ctx, true);
        return;
    }

    switch (type_kind(type->base)) {
    case ErrorType:
        break;

    case BuiltinType:
        ast_dump_type_name(ctx, "BuiltinType", type);
        fcc_printf("\n");
        break;

    case ComplexType: {
        auto derived = type_container_of(type, struct ComplexType);
        ast_dump_type_name(ctx, "ComplexType", type);
        fcc_printf("\n");
        ast_dump_type(ctx, derived->elem);
        break;
    }

    case GNUVectorType: {
        auto derived = type_container_of(type, struct VectorType);
        ast_dump_type_name(ctx, "VectorType", type);
        fcc_printf(" %zu\n", derived->count);
        ast_dump_type(ctx, derived->elem);
        break;
    }

    case ExtVectorType: {
        auto derived = type_container_of(type, struct VectorType);
        ast_dump_type_name(ctx, "ExtVectorType", type);
        fcc_printf(" %zu\n", derived->count);
        ast_dump_type(ctx, derived->elem);
        break;
    }

    case NullptrType:
        ast_dump_type_name(ctx, "NullptrType", type);
        fcc_printf("\n");
        break;

    case FunctionProto: {
        auto derived = type_container_of(type, struct FunctionProtoType);
        ast_dump_type_name(ctx, "FunctionProtoType", type);
        fcc_printf("\n");
        ast_dump_type(ctx, derived->return_ty);
        ast_dump_types(ctx, &derived->params);
        break;
    }

    case TypedefType: {
        auto derived = type_container_of(type, struct TypedefType);
        ast_dump_type_name(ctx, "TypedefType", type);
        report_printf(AEC_CYAN, " sugar");
        fcc_printf("\n");
        ast_dump_type_declref(ctx, "Typedef", derived->decl, derived->decl->symbol);
        ast_dump_type(ctx, derived->decl ? derived->decl->type : nullptr);
        break;
    }

    case TypeOfType: {
        ast_dump_type_name(ctx, "TypeOfType", type);
        fcc_printf(" sugar");
        fcc_printf("\n");
        ast_dump_type(ctx, type_desugar(ctx->context, type));
        break;
    }

    case TypeOfExprType: {
        auto derived = type_container_of(type, struct TypeOfExprType);
        ast_dump_type_name(ctx, "TypeOfExprType", type);
        fcc_printf(" sugar");
        fcc_printf("\n");
        ast_dump_expr(ctx, derived->expr);
        ast_dump_type(ctx, type_desugar(ctx->context, type));
        break;
    }

    case ParenType: {
        auto derived = type_container_of(type, struct ParenType);
        ast_dump_type_name(ctx, "ParenType", type);
        fcc_printf(" sugar");
        fcc_printf("\n");
        ast_dump_type(ctx, derived->sub);
        break;
    }

    case PointerType: {
        auto derived = type_container_of(type, struct PointerType);
        ast_dump_type_name(ctx, "PointerType", type);
        fcc_printf("\n");
        ast_dump_type(ctx, derived->pointee);
        break;
    }

    case ConstantArray: {
        auto derived = type_container_of(type, struct ConstantArrayType);
        ast_dump_type_name(ctx, "ConstantArrayType", type);
        fcc_printf(" %zu", derived->size);
        fcc_printf("\n");
        ast_dump_type(ctx, derived->elem);
        break;
    }

    case VariableArray: {
        auto derived = type_container_of(type, struct VariableArrayType);
        ast_dump_type_name(ctx, "VariableArrayType", type);
        fcc_printf("\n");
        ast_dump_expr(ctx, derived->size);
        ast_dump_type(ctx, derived->elem);
        break;
    }

    case IncompleteArray: {
        auto derived = type_container_of(type, struct IncompleteArrayType);
        ast_dump_type_name(ctx, "IncompleteArrayType", type);
        fcc_printf("\n");
        ast_dump_type(ctx, derived->elem);
        break;
    }

    case RecordType: {
        auto derived = type_container_of(type, struct RecordType);
        ast_dump_type_name(ctx, "RecordType", type);
        fcc_printf("\n");
        ast_dump_type_declref(ctx, "Record", derived->decl, derived->decl->symbol);
        break;
    }

    case EnumType: {
        auto derived = type_container_of(type, struct EnumType);
        ast_dump_type_name(ctx, "EnumType", type);
        fcc_printf("\n");
        ast_dump_type_declref(ctx, "Enum", derived->decl, derived->decl->symbol);
        break;
    }

    case AutoType: {
        auto derived = type_container_of(type, struct AutoType);
        ast_dump_type_name(ctx, "AutoType", type);
        fcc_printf("\n");
        ast_dump_type(ctx, derived->infer);
        break;
    }

    case BitIntType: {
        ast_dump_type_name(ctx, "BitIntType", type);
        fcc_printf("\n");
        break;
    }
    }

    ast_dump_flush(ctx, true);
}

static void ast_dump_apvalue(struct APValue *value)
{
    while (true) {
        switch (value->kind) {
        case APV_Int: {
            auto derived = container_of(value, struct APInt, base);
            report_printf(AEC_CYAN, "Int ");
            report_printf(AEC_CYAN_BOLD, "%I", derived->value);
            return;
        }

        case APV_Float: {
            auto derived = container_of(value, struct APFloat, base);
            report_printf(AEC_CYAN, "Float ");
            report_printf(AEC_CYAN_BOLD, "%e", mpf_to_f64(derived->value));
            return;
        }

        case APV_ComplexInt: {
            auto derived = container_of(value, struct APComplexInt, base);
            report_printf(AEC_CYAN, "ComplexInt ");
            report_printf(AEC_CYAN_BOLD, "%I + %Ii", derived->real, derived->imag);
            return;
        }

        case APV_ComplexFloat: {
            auto derived = container_of(value, struct APComplexFloat, base);
            report_printf(AEC_CYAN, "ComplexFloat ");
            report_printf(AEC_CYAN_BOLD, "%e + %ei", mpf_to_f64(derived->real), mpf_to_f64(derived->imag));
            return;
        }

        case APV_Vector: {
            auto derived = container_of(value, struct APVector, base);
            report_printf(AEC_CYAN, "Vector length=%zu", derived->count);
            for (size_t i = 0; i < derived->count; i++) {
                fcc_printf(" ");
                ast_dump_apvalue(derived->elems[i]);
            }
            return;
        }

        case APV_Array: {
            auto derived = container_of(value, struct APArray, base);
            report_printf(AEC_CYAN, "Array size=%zu", derived->count);
            return;
        }

        case APV_Struct:
            report_printf(AEC_CYAN, "Struct");
            return;

        case APV_Union: {
            auto derived = container_of(value, struct APUnion, base);
            report_printf(AEC_CYAN, "Union");

            if (!sv_empty(derived->field->symbol)) {
                fcc_printf(" .");
                report_printf(AEC_CYAN_BOLD, "%S", derived->field->symbol);
            }

            if (!derived->value)
                return;

            fcc_printf(" ");
            value = derived->value;
            continue;
        }

        case APV_String:
        case APV_WideString:
            report_printf(AEC_CYAN, "LValue Base=StringLiteral");
            return;

        case APV_LValue: {
            auto derived = container_of(value, struct APLValue, base);
            report_printf(AEC_CYAN, "LValue Base=%sDecl ", vdecl_str[derived->symbol->kind]);
            ast_dump_pointer(derived->symbol);
            return;
        }

        default:
            unreachable();
        }
    }
}

static void ast_dump_flush_value(struct ASTDumper *ctx, struct APValue *value)
{
    if (!IsAPInvalid(value)) {
        ast_dump_indent(ctx);
        report_printf(AEC_BLUE, "value: ");
        ast_dump_apvalue(value);
        fcc_printf("\n");
        ast_dump_flush(ctx, true);
    }
}

void ast_dump(struct ASTDumper *ctx, struct TranslationUnitDecl *unit)
{
    ast_dump_push(ctx, true);
    ast_dump_name(ctx, AEC_GREEN_BOLD, "TranslationUnitDecl", unit, unit->Loc);
    fcc_printf("\n");

    struct DeclGroup *group;
    list_for_each_entry (group, &unit->groups, node) {
        ast_dump_decls(ctx, &group->decls);
    }

    ast_dump_flush(ctx, true);
    arena_dispose(&ctx->arena);
}
