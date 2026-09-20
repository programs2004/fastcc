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
    [CE_IntegralToBoolean] = "IntegralToBoolean",
    [CE_FloatingToBoolean] = "FloatingToBoolean",
    [CE_PointerToBoolean] = "PointerToBoolean",
    [CE_NullToPointer] = "NullToPointer",
    [CE_BitCast] = "BitCast",
    [CE_IntegralToPointer] = "IntegralToPointer",
    [CE_PointerToIntegral] = "PointerToIntegral",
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
    if (attr) {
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

    struct QualType *canon = type_canonical(ctx->context, type);
    if (type_kind(type) != type_kind(canon)) {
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
        auto base = container_of(attr, struct BuiltinAttr, attr);
        ast_dump_name(ctx, AEC_BLUE, str_attr[attr->kind], attr, attr->Loc);
        fcc_printf(" Implicit %u\n", base->builtin);
    } else if (attr->kind == AlignedAttr) {
        auto base = container_of(attr, struct AlignedAttr, attr);
        ast_dump_name(ctx, AEC_BLUE, str_attr[attr->kind], attr, attr->Loc);
        fcc_printf(base->gnu ? " aligned" : " alignas");

        if (base->type) {
            fcc_printf(" ");
            ast_dump_typename(ctx, base->type);
            fcc_printf("\n");
        } else {
            assert(base->expr);
            fcc_printf("\n");
            ast_dump_expr(ctx, base->expr);
        }
    } else if (attr->kind == MaxFieldAlignmentAttr) {
        auto base = container_of(attr, struct MaxFieldAlignmentAttr, attr);
        ast_dump_name(ctx, AEC_BLUE, str_attr[attr->kind], attr, attr->Loc);
        fcc_printf(" Implicit %zu\n", base->alignment);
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

static void ast_dump_flush_decl(struct ASTDumper *ctx, struct Decl *base)
{
    switch (base->kind) {
    case EnumConstantDecl: {
        auto decl = container_of(base, struct EnumConstantDecl, decl);
        ast_dump_name(ctx, AEC_GREEN_BOLD, "EnumConstantDecl", base, base->Loc);

        if (decl->is_referenced) {
            fcc_printf(" referenced");
        }

        if (!sv_empty(base->symbol)) {
            fcc_printf(" ");
            report_printf(AEC_CYAN_BOLD, "%S", base->symbol);
        }

        fcc_printf(" ");
        ast_dump_typename_sugar(ctx, decl->type);
        fcc_printf("\n");

        ast_dump_expr(ctx, decl->expr);
        ast_dump_attrs(ctx, &decl->attrs);
        break;
    }

    case EnumDecl: {
        auto decl = container_of(base, struct EnumDecl, decl);
        ast_dump_redecl(ctx, "EnumDecl", &decl->redecl);

        if (!sv_empty(base->symbol)) {
            fcc_printf(" ");
            report_printf(AEC_CYAN_BOLD, "%S", base->symbol);
        }

        if (decl->underlying) {
            fcc_printf(" ");
            ast_dump_typename_sugar(ctx, decl->underlying);
        }

        fcc_printf("\n");
        ast_dump_decls(ctx, &decl->enums);
        ast_dump_attrs(ctx, &decl->attrs);
        break;
    }

    case FieldDecl: {
        auto decl = container_of(base, struct FieldDecl, decl);
        ast_dump_name(ctx, AEC_GREEN_BOLD, "FieldDecl", base, decl->Loc);

        struct QualType *canon = type_canonical(ctx->context, decl->type);
        bool is_implicit = sv_empty(base->symbol) && IsRecordType(canon->base);

        if (is_implicit) {
            fcc_printf(" ");
            report_printf(AEC_CYAN, "implicit");
        }

        if (!sv_empty(base->symbol)) {
            fcc_printf(" ");
            report_printf(AEC_CYAN_BOLD, "%S", base->symbol);
        }

        if (decl->is_invalid) {
            fcc_printf(" invalid");
        }

        fcc_printf(" ");
        ast_dump_typename(ctx, decl->type);
        fcc_printf("\n");

        ast_dump_expr(ctx, decl->bits);
        ast_dump_attrs(ctx, &decl->attrs);
        break;
    }

    case IndirectFieldDecl: {
        auto decl = container_of(base, struct IndirectFieldDecl, decl);
        ast_dump_name(ctx, AEC_GREEN_BOLD, "IndirectFieldDecl", base, decl->Loc);
        fcc_printf(" ");
        report_printf(AEC_CYAN, "implicit");

        if (!sv_empty(base->symbol)) {
            fcc_printf(" ");
            report_printf(AEC_CYAN_BOLD, "%S", base->symbol);
        }

        if (decl->type) {
            fcc_printf(" ");
            ast_dump_typename(ctx, decl->type);
        }
        fcc_printf("\n");

        for (size_t i = 0; i < decl->num_paths; i++) {
            bool end = (i + 1 == decl->num_paths);
            ast_dump_push(ctx, end && list_empty(&decl->attrs));
            ast_dump_indirect_field(ctx, decl->paths[i], end);
            ast_dump_pop(ctx);
        }

        ast_dump_attrs(ctx, &decl->attrs);
        break;
    }

    case FunctionDecl: {
        auto decl = container_of(base, struct FunctionDecl, decl);
        ast_dump_redecl(ctx, "FunctionDecl", &decl->redecl);

        if (!sv_empty(base->symbol)) {
            fcc_printf(" ");
            report_printf(AEC_CYAN_BOLD, "%S", base->symbol);
        }

        if (decl->type) {
            fcc_printf(" ");
            ast_dump_typename_sugar(ctx, decl->type);
        }

        if (decl->is_extern) {
            fcc_printf(" extern");
        }

        if (decl->is_static) {
            fcc_printf(" static");
        }

        if (decl->is_inline) {
            fcc_printf(" inline");
        }

        fcc_printf("\n");
        ast_dump_decls(ctx, &decl->params);
        ast_dump_stmt(ctx, decl->body);
        ast_dump_attrs(ctx, &decl->attrs);
        break;
    }

    case LabelDecl: {
        auto decl = container_of(base, struct LabelDecl, decl);
        ast_dump_decl_name(ctx, "LabelDecl", base, nullptr);
        fcc_printf("\n");
        ast_dump_attrs(ctx, &decl->attrs);
        break;
    }

    case ParmVarDecl: {
        auto decl = container_of(base, struct ParmVarDecl, decl);
        struct QualType *canon = type_canonical(ctx->context, decl->type);
        if (!IsVoidType(canon->base)) {
            ast_dump_decl_name(ctx, "ParmVarDecl", base, decl->type);
            fcc_printf("\n");
            ast_dump_attrs(ctx, &decl->attrs);
        }
        break;
    }

    case RecordDecl: {
        auto decl = container_of(base, struct RecordDecl, decl);
        ast_dump_redecl(ctx, "RecordDecl", &decl->redecl);

        if (decl->is_invalid) {
            fcc_printf(" invalid");
        }

        fcc_printf(" %s", decl->is_union ? "union" : "struct");

        if (!sv_empty(decl->symbol)) {
            fcc_printf(" ");
            report_printf(AEC_CYAN_BOLD, "%S", decl->symbol);
        }

        if (!list_empty(&decl->fields)) {
            fcc_printf(" definition");
        }

        fcc_printf("\n");
        ast_dump_attrs(ctx, &decl->attrs);
        ast_dump_decls(ctx, &decl->fields);
        break;
    }

    case StaticAssertDecl: {
        auto decl = container_of(base, struct StaticAssertDecl, decl);
        ast_dump_decl_name(ctx, "StaticAssertDecl", base, nullptr);
        fcc_printf("\n");
        ast_dump_expr(ctx, decl->cond);

        if (decl->message) {
            ast_dump_expr(ctx, decl->message);
        } else {
            ast_dump_null(ctx);
        }

        ast_dump_attrs(ctx, &decl->attrs);
        break;
    }

    case TypedefDecl: {
        auto decl = container_of(base, struct TypedefDecl, decl);
        ast_dump_decl_name(ctx, "TypedefDecl", base, decl->type);
        fcc_printf("\n");
        ast_dump_type(ctx, decl->type);
        ast_dump_attrs(ctx, &decl->attrs);
        break;
    }

    case VarDecl: {
        auto decl = container_of(base, struct VarDecl, decl);
        ast_dump_redecl(ctx, "VarDecl", &decl->redecl);

        if (decl->is_referenced) {
            fcc_printf(" referenced");
        }

        if (!sv_empty(base->symbol)) {
            fcc_printf(" ");
            report_printf(AEC_CYAN_BOLD, "%S", base->symbol);
        }

        if (decl->type) {
            fcc_printf(" ");
            ast_dump_typename(ctx, decl->type);
        }

        if (decl->is_extern) {
            fcc_printf(" extern");
        }

        if (decl->is_static) {
            fcc_printf(" static");
        }

        if (decl->is_constexpr) {
            fcc_printf(" constexpr");
        }

        if (decl->is_nrvo) {
            fcc_printf(" nrvo");
        }

        if (decl->expr) {
            fcc_printf(" cinit");
        }
        fcc_printf("\n");

        if (decl->value) {
            ast_dump_value(ctx, decl->value);
        }

        ast_dump_expr(ctx, decl->expr);
        ast_dump_attrs(ctx, &decl->attrs);
        break;
    }

    default:
        unreachable();
    }

    ast_dump_flush(ctx, true);
}

static void ast_dump_flush_assoc(struct ASTDumper *ctx, struct Assoc *base)
{
    ast_dump_indent(ctx);

    if (base->type) {
        fcc_printf("case ");
        ast_dump_typename(ctx, base->type);

        if (base->IsSelected) {
            fcc_printf(" selected");
        }

        fcc_printf("\n");
        ast_dump_type(ctx, base->type);
        ast_dump_expr(ctx, base->expr);
    } else {
        fcc_printf("default");

        if (base->IsSelected) {
            fcc_printf(" selected");
        }

        fcc_printf("\n");
        ast_dump_expr(ctx, base->expr);
    }

    ast_dump_flush(ctx, true);
}

static void ast_dump_flush_expr(struct ASTDumper *ctx, struct Expr *base)
{
    switch (base->kind) {
    case RecoveryExpr:
        ast_dump_expr_name(ctx, "RecoveryExpr", base);
        report_printf(AEC_RED_BOLD, " contains-errors");
        fcc_printf("\n");
        break;

    case OffsetOfExpr: {
        auto expr = container_of(base, struct OffsetOfExpr, expr);
        ast_dump_expr_name(ctx, "OffsetOfExpr", base);
        fcc_printf("\n");

        struct OffsetOfNode *it;
        list_for_each_entry (it, &expr->nodes, node) {
            if (it->index) {
                ast_dump_expr(ctx, it->index);
            }
        }
        break;
    }

    case NullptrLiteralExpr:
        ast_dump_expr_name(ctx, "CXXNullPtrLiteralExpr", base);
        fcc_printf("\n");
        break;

    case IntegerLiteral: {
        auto expr = container_of(base, struct IntegerLiteral, expr);
        ast_dump_expr_name(ctx, "IntegerLiteral", base);
        report_printf(AEC_CYAN_BOLD, " %I\n", expr->value);
        break;
    }

    case FloatingLiteral: {
        auto expr = container_of(base, struct FloatingLiteral, expr);
        ast_dump_expr_name(ctx, "FloatingLiteral", base);
        report_printf(AEC_CYAN_BOLD, " %e\n", mpf_to_f64(expr->value));
        break;
    }

    case CharacterLiteral: {
        auto expr = container_of(base, struct CharacterLiteral, expr);
        ast_dump_expr_name(ctx, "CharacterLiteral", base);
        report_printf(AEC_CYAN_BOLD, " %d\n", expr->value);
        break;
    }

    case StringLiteral: {
        auto expr = container_of(base, struct StringLiteral, expr);
        ast_dump_expr_name(ctx, "StringLiteral", base);
        report_printf(AEC_CYAN_BOLD, " \"%S\"\n", sv_escape(&ctx->arena, expr->value, false));
        break;
    }

    case BoolLiteralExpr: {
        auto expr = container_of(base, struct BoolLiteral, expr);
        ast_dump_expr_name(ctx, "CXXBoolLiteralExpr", base);
        report_printf(AEC_CYAN_BOLD, " %s", expr->value ? "true" : "false");
        fcc_printf("\n");
        break;
    }

    case PredefinedExpr: {
        auto expr = container_of(base, struct PredefinedExpr, expr);
        ast_dump_expr_name(ctx, "PredefinedExpr", base);
        report_printf(AEC_CYAN_BOLD, " \"%S\"\n", expr->value);
        break;
    }

    case ConstantExpr: {
        auto expr = container_of(base, struct ConstantExpr, expr);
        ast_dump_expr_name(ctx, "ConstantExpr", base);
        fcc_printf("\n");
        ast_dump_value(ctx, expr->value);
        ast_dump_expr(ctx, expr->sub);
        break;
    }

    case ParenExpr: {
        auto expr = container_of(base, struct ParenExpr, expr);
        ast_dump_expr_name(ctx, "ParenExpr", base);
        fcc_printf("\n");
        ast_dump_expr(ctx, expr->sub);
        break;
    }

    case StmtExpr: {
        auto expr = container_of(base, struct StmtExpr, expr);
        ast_dump_expr_name(ctx, "StmtExpr", base);
        fcc_printf("\n");
        ast_dump_stmt(ctx, &expr->sub->stmt);
        break;
    }

    case DeclRefExpr: {
        auto expr = container_of(base, struct DeclRefExpr, expr);
        struct ValueDecl *vdecl = expr->decl;
        ast_dump_expr_name(ctx, "DeclRefExpr", base);
        fcc_printf(" ");
        report_printf(AEC_GREEN_BOLD, "%s", vdecl_str[vdecl->kind]);
        fcc_printf(" ");
        ast_dump_pointer(vdecl);
        fcc_printf(" ");
        ast_dump_symbol(vdecl->symbol);
        fcc_printf(" ");
        ast_dump_typename(ctx, expr->type);
        fcc_printf("\n");
        break;
    }

    case ImplicitCastExpr: {
        auto expr = container_of(base, struct CastExpr, expr);
        ast_dump_expr_name(ctx, "ImplicitCastExpr", base);
        fcc_printf(" <");
        report_printf(AEC_RED, "%s", str_cast[expr->opcode]);
        fcc_printf(">\n");
        ast_dump_expr(ctx, expr->sub);
        break;
    }

    case CStyleCastExpr: {
        auto expr = container_of(base, struct CastExpr, expr);
        ast_dump_expr_name(ctx, "CStyleCastExpr", base);
        fcc_printf(" <");
        report_printf(AEC_RED, "%s", str_cast[expr->opcode]);
        fcc_printf(">\n");
        ast_dump_expr(ctx, expr->sub);
        break;
    }

    case UnaryExpr: {
        static const char *str_uniop[] = {
            [UE_PostInc] = "++", [UE_PostDec] = "--", [UE_PreInc] = "++", [UE_PreDec] = "--", [UE_AddrOf] = "&",
            [UE_Deref] = "*",    [UE_Plus] = "+",     [UE_Minus] = "-",   [UE_Not] = "~",     [UE_LNot] = "!",
        };

        auto expr = container_of(base, struct UnaryExpr, expr);
        enum UnaryClass opcode = expr->opcode;
        ast_dump_expr_name(ctx, "UnaryOperator", base);
        fcc_printf(opcode == UE_PostInc || opcode == UE_PostDec ? " postfix" : " prefix");
        fcc_printf(" '%s'\n", str_uniop[opcode]);
        ast_dump_expr(ctx, expr->sub);
        break;
    }

    case BinaryExpr: {
        auto expr = container_of(base, struct BinaryExpr, expr);
        ast_dump_expr_name(ctx, "BinaryOperator", base);
        fcc_printf(" '%s'\n", str_binop[expr->opcode]);
        ast_dump_expr(ctx, expr->LHS);
        ast_dump_expr(ctx, expr->RHS);
        break;
    }

    case CompoundAssignExpr: {
        auto expr = container_of(base, struct CompoundAssignExpr, expr);
        ast_dump_expr_name(ctx, "CompoundAssignOperator", base);
        fcc_printf(" '%s'", str_binop[expr->opcode]);
        fcc_printf(" ComputeLHSTy=");
        ast_dump_typename(ctx, expr->ComputeLHSTy);
        fcc_printf(" ComputeResultTy=");
        ast_dump_typename(ctx, expr->ComputeResultTy);
        fcc_printf("\n");
        ast_dump_expr(ctx, expr->LHS);
        ast_dump_expr(ctx, expr->RHS);
        break;
    }

    case ConditionalExpr: {
        auto expr = container_of(base, struct ConditionalExpr, expr);
        ast_dump_expr_name(ctx, "ConditionalOperator", base);
        fcc_printf("\n");
        ast_dump_expr(ctx, expr->Cond);
        ast_dump_expr(ctx, expr->LHS);
        ast_dump_expr(ctx, expr->RHS);
        break;
    }

    case BinaryConditionalExpr: {
        auto expr = container_of(base, struct ConditionalExpr, expr);
        ast_dump_expr_name(ctx, "BinaryConditionalOperator", base);
        fcc_printf("\n");
        ast_dump_expr(ctx, expr->Cond);
        ast_dump_expr(ctx, expr->LHS);
        ast_dump_expr(ctx, expr->RHS);
        break;
    }

    case CallExpr: {
        auto expr = container_of(base, struct CallExpr, expr);
        ast_dump_expr_name(ctx, "CallExpr", base);
        fcc_printf("\n");
        ast_dump_expr(ctx, expr->callee);
        ast_dump_exprs(ctx, &expr->args);
        break;
    }

    case MemberExpr: {
        auto expr = container_of(base, struct MemberExpr, expr);
        ast_dump_expr_name(ctx, "MemberExpr", base);

        if (!sv_empty(expr->member->symbol)) {
            fcc_printf(" %s", expr->IsArrow ? "->" : ".");
            report_printf(AEC_CYAN_BOLD, "%S", expr->member->symbol);
        }

        fcc_printf(" ");
        ast_dump_pointer(expr->member);
        fcc_printf("\n");
        ast_dump_expr(ctx, expr->base);
        break;
    }

    case ArraySubscriptExpr: {
        auto expr = container_of(base, struct ArraySubscriptExpr, expr);
        ast_dump_expr_name(ctx, "ArraySubscriptExpr", base);
        fcc_printf("\n");
        ast_dump_expr(ctx, expr->LHS);
        ast_dump_expr(ctx, expr->RHS);
        break;
    }

    case AtomicExpr: {
        auto expr = container_of(base, struct AtomicExpr, expr);
        ast_dump_expr_name(ctx, "AtomicExpr", base);
        fcc_printf(" %s\n", expr->opcode == AtomicLoad ? "__atomic_load_n" : "__atomic_store_n");
        ast_dump_expr(ctx, expr->ptr);
        ast_dump_expr(ctx, expr->order);
        if (expr->value) {
            ast_dump_expr(ctx, expr->value);
        }
        break;
    }

    case ImplicitValueInitExpr: {
        ast_dump_expr_name(ctx, "ImplicitValueInitExpr", base);
        fcc_printf("\n");
        break;
    }

    case InitListExpr: {
        auto expr = container_of(base, struct InitListExpr, expr);
        ast_dump_name(ctx, AEC_MAGENTA_BOLD, "InitListExpr", base, base->Loc);
        fcc_printf(" ");
        ast_dump_typename(ctx, base->type);

        if (expr->field) {
            fcc_printf(" field ");
            report_printf(AEC_GREEN_BOLD, "Field ");
            ast_dump_pointer(expr->field);

            if (!sv_empty(expr->field->symbol)) {
                fcc_printf(" ");
                ast_dump_symbol(expr->field->symbol);
            }

            fcc_printf(" ");
            ast_dump_typename(ctx, expr->field->type);
        }

        fcc_printf("\n");
        ast_dump_exprs(ctx, &expr->inits);
        break;
    }

    case CompoundLiteralExpr: {
        auto expr = container_of(base, struct CompoundLiteralExpr, expr);
        ast_dump_expr_name(ctx, "CompoundLiteralExpr", base);
        fcc_printf("\n");
        ast_dump_expr(ctx, &expr->init->expr);
        break;
    }

    case VaArgExpr: {
        auto expr = container_of(base, struct VaArgExpr, expr);
        ast_dump_expr_name(ctx, "VAArgExpr", base);
        fcc_printf("\n");
        ast_dump_expr(ctx, expr->sub);
        break;
    }

    case UnaryExprOrTypeTraitExpr: {
        auto expr = container_of(base, struct UnaryExprOrTypeTraitExpr, expr);
        ast_dump_expr_name(ctx, "UnaryExprOrTypeTraitExpr", base);
        fcc_printf(" %s", expr->IsSizeof ? "sizeof" : "alignof");
        if (expr->SubType) {
            fcc_printf(" ");
            ast_dump_typename(ctx, expr->SubType);
            fcc_printf("\n");
        } else {
            fcc_printf("\n");
            ast_dump_expr(ctx, expr->SubExpr);
        }
        break;
    }

    case GenericSelectionExpr: {
        auto expr = container_of(base, struct GenericExpr, expr);
        ast_dump_expr_name(ctx, "GenericSelectionExpr", base);
        fcc_printf("\n");
        ast_dump_expr(ctx, expr->cond);
        ast_dump_type(ctx, expr->type);
        ast_dump_assocs(ctx, &expr->assocs);
        break;
    }

    default:
        unreachable();
    }

    ast_dump_flush(ctx, true);
}

static void ast_dump_flush_stmt(struct ASTDumper *ctx, struct Stmt *base)
{
    switch (base->kind) {
    case NullStmt:
        ast_dump_stmt_name(ctx, "NullStmt", base);
        fcc_printf("\n");
        break;

    case BreakStmt:
        ast_dump_stmt_name(ctx, "BreakStmt", base);
        fcc_printf("\n");
        break;

    case ContinueStmt:
        ast_dump_stmt_name(ctx, "ContinueStmt", base);
        fcc_printf("\n");
        break;

    case AttributedStmt: {
        auto stmt = container_of(base, struct AttributedStmt, stmt);
        ast_dump_stmt_name(ctx, "AttributedStmt", base);
        fcc_printf("\n");
        ast_dump_stmt(ctx, stmt->Sub);
        ast_dump_attrs(ctx, &stmt->attrs);
        break;
    }

    case CompoundStmt: {
        auto stmt = container_of(base, struct CompoundStmt, stmt);
        ast_dump_stmt_name(ctx, "CompoundStmt", base);
        fcc_printf("\n");
        ast_dump_stmts(ctx, &stmt->stmts);
        break;
    }

    case DeclStmt: {
        auto stmt = container_of(base, struct DeclStmt, stmt);
        ast_dump_stmt_name(ctx, "DeclStmt", base);
        fcc_printf("\n");
        ast_dump_decls(ctx, &stmt->decls->decls);
        break;
    }

    case ReturnStmt: {
        auto stmt = container_of(base, struct ReturnStmt, stmt);
        ast_dump_stmt_name(ctx, "ReturnStmt", base);

        struct VarDecl *nrvo = stmt->nrvo;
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
        ast_dump_expr(ctx, stmt->result);
        break;
    }

    case IfStmt: {
        auto stmt = container_of(base, struct IfStmt, stmt);
        ast_dump_stmt_name(ctx, "IfStmt", base);
        fcc_printf("\n");
        ast_dump_expr(ctx, stmt->cond);
        ast_dump_stmt(ctx, stmt->then_stmt);
        ast_dump_stmt(ctx, stmt->else_stmt);
        break;
    }

    case WhileStmt: {
        auto stmt = container_of(base, struct WhileStmt, stmt);
        ast_dump_stmt_name(ctx, "WhileStmt", base);
        fcc_printf("\n");
        ast_dump_expr(ctx, stmt->cond);
        ast_dump_stmt(ctx, stmt->body);
        break;
    }

    case DoStmt: {
        auto stmt = container_of(base, struct DoStmt, stmt);
        ast_dump_stmt_name(ctx, "DoStmt", base);
        fcc_printf("\n");
        ast_dump_stmt(ctx, stmt->body);
        ast_dump_expr(ctx, stmt->cond);
        break;
    }

    case ForStmt: {
        auto stmt = container_of(base, struct ForStmt, stmt);
        ast_dump_stmt_name(ctx, "ForStmt", base);
        fcc_printf("\n");
        ast_dump_stmt(ctx, stmt->init);
        ast_dump_expr(ctx, stmt->cond);
        ast_dump_expr(ctx, stmt->iter);
        ast_dump_stmt(ctx, stmt->body);
        break;
    }

    case SwitchStmt: {
        auto stmt = container_of(base, struct SwitchStmt, stmt);
        ast_dump_stmt_name(ctx, "SwitchStmt", base);
        fcc_printf("\n");
        ast_dump_expr(ctx, stmt->cond);
        ast_dump_stmt(ctx, stmt->body);
        break;
    }

    case CaseStmt: {
        auto stmt = container_of(base, struct CaseStmt, stmt);
        ast_dump_stmt_name(ctx, "CaseStmt", base);
        fcc_printf("\n");
        ast_dump_expr(ctx, stmt->Cond);
        ast_dump_stmt(ctx, stmt->Sub);
        break;
    }

    case DefaultStmt: {
        auto stmt = container_of(base, struct DefaultStmt, stmt);
        ast_dump_stmt_name(ctx, "DefaultStmt", base);
        fcc_printf("\n");
        ast_dump_stmt(ctx, stmt->Sub);
        break;
    }

    case GotoStmt: {
        auto stmt = container_of(base, struct GotoStmt, stmt);
        ast_dump_stmt_name(ctx, "GotoStmt", base);

        struct LabelDecl *label = stmt->target_decl;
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
        auto stmt = container_of(base, struct LabelStmt, stmt);
        ast_dump_stmt_name(ctx, "LabelStmt", base);

        struct LabelDecl *label = stmt->decl;
        if (!sv_empty(label->symbol)) {
            fcc_printf(" ");
            ast_dump_symbol(label->symbol);
        }

        fcc_printf("\n");
        ast_dump_stmt(ctx, stmt->Sub);
        break;
    }

    case ExprStmt: {
        auto stmt = container_of(base, struct ExprStmt, stmt);
        ast_dump_stmt_name(ctx, "ExprStmt", base);
        fcc_printf("\n");
        ast_dump_expr(ctx, stmt->expr);
        break;
    }
    }

    ast_dump_flush(ctx, true);
}

static void ast_dump_flush_type(struct ASTDumper *ctx, struct QualType *base)
{
    if (base->quals) {
        ast_dump_type_name(ctx, "QualType ", base);
        if (base->quals & TQ_CONST) {
            fcc_printf(" const");
        }
        if (base->quals & TQ_RESTRICT) {
            fcc_printf(" restrict");
        }
        if (base->quals & TQ_VOLATILE) {
            fcc_printf(" volatile");
        }
        fcc_printf("\n");
        ast_dump_type(ctx, type_unqual(ctx->context, base));
        ast_dump_flush(ctx, true);
        return;
    }

    switch (type_kind(base)) {
    case ErrorType:
        break;

    case BuiltinType:
        ast_dump_type_name(ctx, "BuiltinType", base);
        fcc_printf("\n");
        break;

    case NullptrType:
        ast_dump_type_name(ctx, "NullptrType", base);
        fcc_printf("\n");
        break;

    case FunctionProto: {
        auto type = type_container_of(base, struct FunctionProtoType);
        ast_dump_type_name(ctx, "FunctionProtoType", base);
        fcc_printf("\n");
        ast_dump_type(ctx, type->return_ty);
        ast_dump_types(ctx, &type->params);
        break;
    }

    case TypedefType: {
        auto type = type_container_of(base, struct TypedefType);
        ast_dump_type_name(ctx, "TypedefType", base);
        report_printf(AEC_CYAN, " sugar");
        fcc_printf("\n");
        ast_dump_type_declref(ctx, "Typedef", type->decl, type->decl->symbol);
        ast_dump_type(ctx, type->decl ? type->decl->type : nullptr);
        break;
    }

    case TypeOfType: {
        ast_dump_type_name(ctx, "TypeOfType", base);
        fcc_printf(" sugar");
        fcc_printf("\n");
        ast_dump_type(ctx, type_canonical(ctx->context, base));
        break;
    }

    case TypeOfExprType: {
        auto type = type_container_of(base, struct TypeOfExprType);
        ast_dump_type_name(ctx, "TypeOfExprType", base);
        fcc_printf(" sugar");
        fcc_printf("\n");
        ast_dump_expr(ctx, type->expr);
        ast_dump_type(ctx, type_canonical(ctx->context, base));
        break;
    }

    case ParenType: {
        auto type = type_container_of(base, struct ParenType);
        ast_dump_type_name(ctx, "ParenType", base);
        fcc_printf(" sugar");
        fcc_printf("\n");
        ast_dump_type(ctx, type->sub);
        break;
    }

    case PointerType: {
        auto type = type_container_of(base, struct PointerType);
        ast_dump_type_name(ctx, "PointerType", base);
        fcc_printf("\n");
        ast_dump_type(ctx, type->pointee);
        break;
    }

    case ConstantArray: {
        auto type = type_container_of(base, struct ConstantArrayType);
        ast_dump_type_name(ctx, "ConstantArrayType", base);
        fcc_printf(" %zu", type->size);
        fcc_printf("\n");
        ast_dump_type(ctx, type->elem);
        break;
    }

    case VariableArray: {
        auto type = type_container_of(base, struct VariableArrayType);
        ast_dump_type_name(ctx, "VariableArrayType", base);
        fcc_printf("\n");
        ast_dump_expr(ctx, type->size);
        ast_dump_type(ctx, type->elem);
        break;
    }

    case IncompleteArray: {
        auto type = type_container_of(base, struct IncompleteArrayType);
        ast_dump_type_name(ctx, "IncompleteArrayType", base);
        fcc_printf("\n");
        ast_dump_type(ctx, type->elem);
        break;
    }

    case RecordType: {
        auto type = type_container_of(base, struct RecordType);
        ast_dump_type_name(ctx, "RecordType", base);
        fcc_printf("\n");
        ast_dump_type_declref(ctx, "Record", type->decl, type->decl->symbol);
        break;
    }

    case EnumType: {
        auto type = type_container_of(base, struct EnumType);
        ast_dump_type_name(ctx, "EnumType", base);
        fcc_printf("\n");
        ast_dump_type_declref(ctx, "Enum", type->decl, type->decl->symbol);
        break;
    }

    case AutoType: {
        auto type = type_container_of(base, struct AutoType);
        ast_dump_type_name(ctx, "AutoType", base);
        fcc_printf("\n");
        ast_dump_type(ctx, type->infer);
        break;
    }

    case BitIntType: {
        ast_dump_type_name(ctx, "BitIntType", base);
        fcc_printf("\n");
        break;
    }
    }

    ast_dump_flush(ctx, true);
}

static void ast_dump_apvalue(struct APValue *base)
{
    while (true) {
        switch (base->kind) {
        case APV_Int: {
            auto value = container_of(base, struct APInt, base);
            report_printf(AEC_CYAN, "Int ");
            report_printf(AEC_CYAN_BOLD, "%I", value->value);
            return;
        }

        case APV_Float: {
            auto value = container_of(base, struct APFloat, base);
            report_printf(AEC_CYAN, "Float ");
            report_printf(AEC_CYAN_BOLD, "%e", mpf_to_f64(value->value));
            return;
        }

        case APV_Array: {
            auto value = container_of(base, struct APArray, base);
            report_printf(AEC_CYAN, "Array size=%zu", list_count_nodes(&value->elems));
            return;
        }

        case APV_Struct:
            report_printf(AEC_CYAN, "Struct");
            return;

        case APV_Union: {
            auto value = container_of(base, struct APUnion, base);
            report_printf(AEC_CYAN, "Union");

            if (!sv_empty(value->field->symbol)) {
                fcc_printf(" .");
                report_printf(AEC_CYAN_BOLD, "%S", value->field->symbol);
            }

            if (!value->value)
                return;

            fcc_printf(" ");
            base = value->value;
            continue;
        }

        case APV_String:
        case APV_WideString:
            report_printf(AEC_CYAN, "LValue Base=StringLiteral");
            return;

        case APV_LValue: {
            auto value = container_of(base, struct APLValue, base);
            report_printf(AEC_CYAN, "LValue Base=%sDecl ", vdecl_str[value->symbol->kind]);
            ast_dump_pointer(value->symbol);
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
