#include "ast_expr.h"
#include "ast_type.h"

#include <assert.h>
#include <ctype.h>

static inline int octval(int c)
{
    if ('0' <= c && c <= '7')
        return c - '0';

    return -1;
}

static inline int hexval(int c)
{
    if ('0' <= c && c <= '9')
        return c - '0';

    if ('a' <= c && c <= 'f')
        return (c - 'a') + 10;

    if ('A' <= c && c <= 'F')
        return (c - 'A') + 10;

    return -1;
}

static struct sv sv_unescape(struct arena *arena, struct sv s)
{
    const char *p = s.data;
    const char *end = p + s.size;

    struct sv unescaped = sv("");
    while (p < end) {
        char c = *p++;
        if (c != '\\') {
            unescaped = sv_strcat(arena, unescaped, sv_new(p - 1, 1));
            continue;
        }

        char e = *p++;
        switch (e) {
        case '\\':
            unescaped = sv_strcat(arena, unescaped, sv("\\"));
            break;
        case '\"':
            unescaped = sv_strcat(arena, unescaped, sv("\""));
            break;
        case '\'':
            unescaped = sv_strcat(arena, unescaped, sv("\'"));
            break;
        case 'a':
            unescaped = sv_strcat(arena, unescaped, sv("\a"));
            break;
        case 'b':
            unescaped = sv_strcat(arena, unescaped, sv("\b"));
            break;
        case 'f':
            unescaped = sv_strcat(arena, unescaped, sv("\f"));
            break;
        case 'n':
            unescaped = sv_strcat(arena, unescaped, sv("\n"));
            break;
        case 'r':
            unescaped = sv_strcat(arena, unescaped, sv("\r"));
            break;
        case 't':
            unescaped = sv_strcat(arena, unescaped, sv("\t"));
            break;
        case 'v':
            unescaped = sv_strcat(arena, unescaped, sv("\v"));
            break;
        case '?':
            unescaped = sv_strcat(arena, unescaped, sv("?"));
            break;

        case 'x': {
            int num = 0;
            for (int i = 0; i < 2; i++) {
                if (p >= end || hexval(*p) < 0)
                    break;

                num = (num << 4) | hexval(*p++);
            }

            char byte = num & 0xFF;
            unescaped = sv_strcat(arena, unescaped, sv_new(&byte, 1));
            break;
        }

        case '0':
        case '1':
        case '2':
        case '3':
        case '4':
        case '5':
        case '6':
        case '7': {
            int num = octval(e);
            for (int i = 0; i < 3; i++) {
                if (p >= end || octval(*p) < 0)
                    break;

                num = (num << 3) | octval(*p++);
            }

            char byte = num & 0xFF;
            unescaped = sv_strcat(arena, unescaped, sv_new(&byte, 1));
            break;
        }

        default:
            unreachable();
        }
    }

    return unescaped;
}

static inline void exprs_format(FFILE *ctx, struct list_head *exprs)
{
    struct Expr *it;
    list_for_each_entry (it, exprs, node) {
        if (!list_is_first(&it->node, exprs))
            fcc_puts(ctx, ", ");

        fcc_putf(ctx, "%E", it);
    }
}

void sv_escape_put(FFILE *ctx, struct sv s, bool single_quote)
{
    for (size_t i = 0; i < s.size; i++) {
        unsigned char c = s.data[i];
        switch (c) {
        case '\n':
            fcc_puts(ctx, "\\n");
            break;

        case '\r':
            fcc_puts(ctx, "\\r");
            break;

        case '\t':
            fcc_puts(ctx, "\\t");
            break;

        case '\v':
            fcc_puts(ctx, "\\v");
            break;

        case '\f':
            fcc_puts(ctx, "\\f");
            break;

        case '\a':
            fcc_puts(ctx, "\\a");
            break;

        case '\b':
            fcc_puts(ctx, "\\b");
            break;

        case '\\':
            fcc_puts(ctx, "\\\\");
            break;

        case '\"':
            if (single_quote) {
                fcc_putc(ctx, '\"');
            } else {
                fcc_puts(ctx, "\\\"");
            }
            break;

        case '\'':
            if (single_quote) {
                fcc_puts(ctx, "\\'");
            } else {
                fcc_putc(ctx, '\'');
            }
            break;

        case '\0':
            fcc_puts(ctx, "\\0");
            break;

        default:
            if (isprint(c)) {
                fcc_putc(ctx, c);
            } else {
                fcc_putf(ctx, "\\x%02x", c);
            }
            break;
        }
    }
}

static void expr_put(FFILE *ctx, struct Expr *base)
{
    switch (base->kind) {
    case BinaryConditionalExpr: {
        auto expr = container_of(base, struct ConditionalExpr, expr);
        fcc_putf(ctx, "%E ?: %E", expr->Cond, expr->RHS);
        break;
    }

    case ConstantExpr: {
        auto expr = container_of(base, struct ConstantExpr, expr);
        expr_put(ctx, expr->Sub);
        break;
    }

    case ImplicitCastExpr: {
        auto expr = container_of(base, struct CastExpr, expr);
        expr_put(ctx, expr->Sub);
        break;
    }

    case BoolLiteralExpr: {
        auto expr = container_of(base, struct BoolLiteral, expr);
        fcc_puts(ctx, expr->val ? "true" : "false");
        break;
    }

    case IntegerLiteral: {
        auto expr = container_of(base, struct IntegerLiteral, expr);
        fcc_putf(ctx, "%I", expr->val);
        break;
    }

    case FloatingLiteral: {
        auto expr = container_of(base, struct FloatingLiteral, expr);
        fcc_putf(ctx, "%f", expr->val);
        break;
    }

    case CharacterLiteral: {
        auto expr = container_of(base, struct CharacterLiteral, expr);
        fcc_putc(ctx, '\'');
        sv_escape_put(ctx, sv_new(&expr->val, 1), true);
        fcc_putc(ctx, '\'');
        break;
    }

    case StringLiteral: {
        auto expr = container_of(base, struct StringLiteral, expr);
        fcc_putc(ctx, '\"');
        sv_escape_put(ctx, expr->val, false);
        fcc_putc(ctx, '\"');
        break;
    }

    case PredefinedExpr: {
        auto expr = container_of(base, struct PredefinedExpr, expr);
        fcc_putf(ctx, "%S", expr->val);
        break;
    }

    case NullptrLiteralExpr:
        fcc_puts(ctx, "nullptr");
        break;

    case ParenExpr: {
        auto expr = container_of(base, struct ParenExpr, expr);
        fcc_putf(ctx, "(%E)", expr->Sub);
        break;
    }

    case StmtExpr:
        // todo: print the compound body instead of this placeholder
        fcc_puts(ctx, "({ ... })");
        break;

    case DeclRefExpr: {
        auto expr = container_of(base, struct DeclRefExpr, expr);
        fcc_putf(ctx, "%S", expr->decl->symbol);
        break;
    }

    case UnaryExpr: {
        static const char *str_uniop[] = {
            [UE_PostInc] = "++", [UE_PostDec] = "--", [UE_PreInc] = "++", [UE_PreDec] = "--", [UE_AddrOf] = "&",
            [UE_Deref] = "*",    [UE_Plus] = "+",     [UE_Minus] = "-",   [UE_Not] = "~",     [UE_LNot] = "!",
        };

        auto expr = container_of(base, struct UnaryExpr, expr);
        if (expr->opcode == UE_PostInc || expr->opcode == UE_PostDec) {
            fcc_putf(ctx, "%E%s", expr->Sub, str_uniop[expr->opcode]);
        } else {
            fcc_putf(ctx, "%s%E", str_uniop[expr->opcode], expr->Sub);
        }

        break;
    }

    case BinaryExpr:
    case CompoundAssignExpr: {
        static const char *str_binop[] = {
            [BE_Add] = "+",        [BE_Sub] = "-",         [BE_Mul] = "*",         [BE_Div] = "/",
            [BE_Rem] = "%",        [BE_Shl] = "<<",        [BE_Shr] = ">>",        [BE_LT] = "<",
            [BE_GT] = ">",         [BE_LE] = "<=",         [BE_GE] = ">=",         [BE_EQ] = "==",
            [BE_NE] = "!=",        [BE_And] = "&",         [BE_Xor] = "^",         [BE_Or] = "|",
            [BE_LAnd] = "&&",      [BE_LOr] = "||",        [BE_Assign] = "=",      [BE_Comma] = ",",
            [BE_MulAssign] = "*=", [BE_DivAssign] = "/=",  [BE_RemAssign] = "%=",  [BE_AddAssign] = "+=",
            [BE_SubAssign] = "-=", [BE_ShlAssign] = "<<=", [BE_ShrAssign] = ">>=", [BE_AndAssign] = "&=",
            [BE_XorAssign] = "^=", [BE_OrAssign] = "|=",
        };

        auto expr = container_of(base, struct BinaryExpr, expr);
        if (expr->opcode == BE_Comma) {
            fcc_putf(ctx, "%E , %E", expr->LHS, expr->RHS);
        } else {
            fcc_putf(ctx, "%E %s %E", expr->LHS, str_binop[expr->opcode], expr->RHS);
        }

        break;
    }

    case ConditionalExpr: {
        auto expr = container_of(base, struct ConditionalExpr, expr);
        fcc_putf(ctx, "%E ? %E : %E", expr->Cond, expr->LHS, expr->RHS);
        break;
    }

    case CStyleCastExpr: {
        auto expr = container_of(base, struct CastExpr, expr);
        fcc_putf(ctx, "(%T)%E", expr->type, expr->Sub);
        break;
    }

    case ArraySubscriptExpr: {
        auto expr = container_of(base, struct ArraySubscriptExpr, expr);
        fcc_putf(ctx, "%E[%E]", expr->LHS, expr->RHS);
        break;
    }

    case CallExpr: {
        auto expr = container_of(base, struct CallExpr, expr);
        fcc_putf(ctx, "%E(", expr->callee);
        exprs_format(ctx, &expr->args);
        fcc_putc(ctx, ')');
        break;
    }

    case MemberExpr: {
        auto expr = container_of(base, struct MemberExpr, expr);
        const char *op = expr->is_arrow ? "->" : ".";
        fcc_putf(ctx, "%E%s%S", expr->base, op, expr->member->symbol);
        break;
    }

    case ImplicitValueInitExpr:
        fcc_puts(ctx, "{}");
        break;

    case InitListExpr: {
        auto expr = container_of(base, struct InitListExpr, expr);
        fcc_putc(ctx, '{');
        exprs_format(ctx, &expr->inits);
        fcc_putc(ctx, '}');
        break;
    }

    case CompoundLiteralExpr: {
        auto expr = container_of(base, struct CompoundLiteralExpr, expr);
        fcc_putf(ctx, "(%T)%E", expr->type, &expr->init->expr);
        break;
    }

    case VaArgExpr: {
        auto expr = container_of(base, struct VaArgExpr, expr);
        fcc_putf(ctx, "__builtin_va_arg(%E, %T)", expr->ap, base->type);
        break;
    }

    case UnaryExprOrTypeTraitExpr: {
        auto expr = container_of(base, struct UnaryExprOrTypeTraitExpr, expr);
        if (expr->SubExpr) {
            fcc_putf(ctx, expr->is_sizeof ? "sizeof %E" : "_Alignof %E", expr->SubExpr);
        } else {
            fcc_putf(ctx, expr->is_sizeof ? "sizeof(%T)" : "_Alignof(%T)", expr->SubType);
        }
        break;
    }

    case OffsetOfExpr: {
        auto expr = container_of(base, struct OffsetOfExpr, expr);
        fcc_putf(ctx, "__builtin_offsetof(%T, ", expr->base);

        struct OffsetOfNode *it;
        list_for_each_entry (it, &expr->nodes, node) {
            if (it->field) {
                if (!list_is_first(&it->node, &expr->nodes))
                    fcc_putc(ctx, '.');

                fcc_putf(ctx, "%S", it->field->symbol);
            } else {
                fcc_putf(ctx, "[%E]", it->index);
            }
        }

        fcc_putc(ctx, ')');
        break;
    }

    case GenericSelectionExpr: {
        auto expr = container_of(base, struct GenericExpr, expr);
        fcc_putf(ctx, "_Generic(%E", expr->cond);

        struct Assoc *it;
        list_for_each_entry (it, &expr->assocs, node) {
            fcc_puts(ctx, ", ");
            if (it->type) {
                fcc_putf(ctx, "%T: %E", it->type, it->expr);
            } else {
                fcc_putf(ctx, "default: %E", it->expr);
            }
        }

        fcc_putc(ctx, ')');
        break;
    }

    case RecoveryExpr: {
        auto expr = container_of(base, struct RecoveryExpr, expr);
        fcc_puts(ctx, "<recovery-expr>");
        if (!list_empty(&expr->Subs)) {
            fcc_putc(ctx, '(');
            exprs_format(ctx, &expr->Subs);
            fcc_putc(ctx, ')');
        }
        break;
    }

    default:
        unreachable();
    }
}

void expr_format(FFILE *ctx, va_list *arg)
{
    auto expr = va_arg(*arg, struct Expr *);
    expr_put(ctx, expr);
}

struct Expr *expr_unsugar(struct Expr *base)
{
    while (true) {
        switch (base->kind) {
        case ConstantExpr: {
            auto expr = container_of(base, struct ConstantExpr, expr);
            base = expr->Sub;
            break;
        }

        case GenericSelectionExpr: {
            auto expr = container_of(base, struct GenericExpr, expr);
            base = expr->selected;
            break;
        }

        case ParenExpr: {
            auto expr = container_of(base, struct ParenExpr, expr);
            base = expr->Sub;
            break;
        }

        default:
            return base;
        }
    }
}

static size_t expr_sizeof(struct Expr *expr)
{
    switch (expr->kind) {
    case ArraySubscriptExpr:
        return sizeof(struct ArraySubscriptExpr);
    case BinaryConditionalExpr:
        return sizeof(struct ConditionalExpr);
    case BinaryExpr:
        return sizeof(struct BinaryExpr);
    case BoolLiteralExpr:
        return sizeof(struct BoolLiteral);
    case CallExpr:
        return sizeof(struct CallExpr);
    case CharacterLiteral:
        return sizeof(struct CharacterLiteral);
    case CompoundAssignExpr:
        return sizeof(struct CompoundAssignExpr);
    case CompoundLiteralExpr:
        return sizeof(struct CompoundLiteralExpr);
    case ConditionalExpr:
        return sizeof(struct ConditionalExpr);
    case ConstantExpr:
        return sizeof(struct ConstantExpr);
    case CStyleCastExpr:
    case ImplicitCastExpr:
        return sizeof(struct CastExpr);
    case DeclRefExpr:
        return sizeof(struct DeclRefExpr);
    case DesignatedInitExpr:
        return sizeof(struct DesignatedInitExpr);
    case FloatingLiteral:
        return sizeof(struct FloatingLiteral);
    case GenericSelectionExpr:
        return sizeof(struct GenericExpr);
    case ImplicitValueInitExpr:
        return sizeof(struct ImplicitValueInitExpr);
    case InitListExpr:
        return sizeof(struct InitListExpr);
    case IntegerLiteral:
        return sizeof(struct IntegerLiteral);
    case MemberExpr:
        return sizeof(struct MemberExpr);
    case NullptrLiteralExpr:
        return sizeof(struct NullptrLiteral);
    case OffsetOfExpr:
        return sizeof(struct OffsetOfExpr);
    case ParenExpr:
        return sizeof(struct ParenExpr);
    case PredefinedExpr:
        return sizeof(struct PredefinedExpr);
    case RecoveryExpr:
        return sizeof(struct RecoveryExpr);
    case StmtExpr:
        return sizeof(struct StmtExpr);
    case StringLiteral:
        return sizeof(struct StringLiteral);
    case UnaryExpr:
        return sizeof(struct UnaryExpr);
    case UnaryExprOrTypeTraitExpr:
        return sizeof(struct UnaryExprOrTypeTraitExpr);
    case VaArgExpr:
        return sizeof(struct VaArgExpr);
    }
}

struct Expr *expr_dup(struct ASTContext *ctx, struct Expr *expr)
{
    size_t size = expr_sizeof(expr);
    struct Expr *new = arena_bump(&ctx->arena, size);
    memcpy(new, expr, size);
    INIT_LIST_HEAD(&new->node);
    return new;
}

size_t expr_object_size(struct ASTContext *ctx, struct Expr *expr)
{
    struct Expr *base = expr_unsugar(expr);
    switch (base->kind) {
    case CStyleCastExpr:
    case ImplicitCastExpr: {
        auto expr = container_of(base, struct CastExpr, expr);
        switch (expr->cast_kind) {
        case CE_NoOp:
        case CE_ArrayToPointerDecay:
        case CE_BitCast:
            return expr_object_size(ctx, expr->Sub);
        default:
            return 0;
        }
    }

    case DeclRefExpr: {
        auto expr = container_of(base, struct DeclRefExpr, expr);
        return type_sizeof(ctx, expr->decl->type->base);
    }

    case StringLiteral:
    case PredefinedExpr: {
        auto expr = container_of(base, struct StringLiteral, expr);
        return type_sizeof(ctx, expr->type->base);
    }

    default:
        return 0;
    }
}

bool IsArrayExpr(struct ASTContext *ctx, struct Expr *expr)
{
    struct QualType *canon = type_canonical(ctx, expr->type);
    return IsArrayType(canon->base);
}

bool IsScalarExpr(struct ASTContext *ctx, struct Expr *expr)
{
    struct QualType *canon = type_canonical(ctx, expr->type);
    return IsScalarType(canon->base);
}

bool IsIntegerExpr(struct ASTContext *ctx, struct Expr *expr)
{
    struct QualType *canon = type_canonical(ctx, expr->type);
    return IsIntegerType(canon->base);
}

bool IsPointerExpr(struct ASTContext *ctx, struct Expr *expr)
{
    struct QualType *canon = type_canonical(ctx, expr->type);
    return IsPointerType(canon->base);
}

static inline bool IsErrorExpr(struct Expr *expr)
{
    return IsErrorType(expr->type->base);
}

static inline bool IsArithmeticExpr(struct ASTContext *ctx, struct Expr *expr)
{
    struct QualType *canon = type_canonical(ctx, expr->type);
    return IsArithmeticType(canon->base);
}

static inline bool IsVoidExpr(struct ASTContext *ctx, struct Expr *expr)
{
    struct QualType *canon = type_canonical(ctx, expr->type);
    return IsVoidType(canon->base);
}

static inline bool IsRecordExpr(struct ASTContext *ctx, struct Expr *expr)
{
    struct QualType *canon = type_canonical(ctx, expr->type);
    return IsRecordType(canon->base);
}

static inline bool IsNullptrExpr(struct ASTContext *ctx, struct Expr *expr)
{
    struct QualType *canon = type_canonical(ctx, expr->type);
    return IsNullptrType(canon->base);
}

bool IsExprDiscardsQualifiers(struct ASTContext *ctx, struct QualType *dst, struct QualType *src)
{
    dst = type_canonical(ctx, dst);
    src = type_canonical(ctx, src);

    if (!IsPointerType(dst->base) || !IsPointerType(src->base))
        return false;

    dst = GetPointeeType(ctx, dst);
    src = GetPointeeType(ctx, src);

    if (!(dst->quals & TQ_CONST) && (src->quals & TQ_CONST))
        return true;

    if (!(dst->quals & TQ_RESTRICT) && (src->quals & TQ_RESTRICT))
        return true;

    if (!(dst->quals & TQ_VOLATILE) && (src->quals & TQ_VOLATILE))
        return true;

    return false;
}

static struct Expr *ImpCastExprToType(struct ASTContext *ctx, struct Expr *expr, struct QualType *type,
                                      enum CastKind kind)
{
    if (expr->kind == ImplicitCastExpr) {
        auto imp = container_of(expr, struct CastExpr, expr);
        if (imp->cast_kind == kind) {
            imp->type = type;
            return &imp->expr;
        }
    }

    return CreateImplicitCastExpr(ctx, kind, type, expr);
}

struct Expr *FunctionArrayConversion(struct ASTContext *ctx, struct Expr *expr)
{
    struct QualType *canon = type_canonical(ctx, expr->type);
    if (IsArrayType(canon->base)) {
        struct QualType *elem_ty = GetElementType(ctx, canon);
        struct QualType *ptr_ty = CreatePointerType(ctx, elem_ty);
        return ImpCastExprToType(ctx, expr, ptr_ty, CE_ArrayToPointerDecay);
    }

    if (IsFunctionProtoType(canon->base)) {
        struct QualType *ptr_ty = CreatePointerType(ctx, expr->type);
        return ImpCastExprToType(ctx, expr, ptr_ty, CE_FunctionToPointerDecay);
    }

    return expr;
}

struct Expr *LValueConversion(struct ASTContext *ctx, struct Expr *expr)
{
    if (!IsLValueExpr(expr))
        return expr;

    struct QualType *canon = type_canonical(ctx, expr->type);
    if (IsArrayExpr(ctx, expr) || IsFunctionProtoType(canon->base))
        return expr;

    struct QualType *unqual = type_unqual(ctx, expr->type);
    return ImpCastExprToType(ctx, expr, unqual, CE_LValueToRValue);
}

struct Expr *FunctionArrayLValueConversion(struct ASTContext *ctx, struct Expr *expr)
{
    struct Expr *decay = FunctionArrayConversion(ctx, expr);
    return LValueConversion(ctx, decay);
}

struct Expr *TryImplicitConversion(struct ASTContext *ctx, struct Expr *expr, struct QualType *type)
{
    expr = FunctionArrayLValueConversion(ctx, expr);

    struct QualType *src = type_canonical(ctx, expr->type);
    struct QualType *dst = type_canonical(ctx, type);

    if (IsErrorType(src->base))
        return expr;

    if (IsErrorType(dst->base))
        return ImpCastExprToType(ctx, expr, type, CE_NoOp);

    if (type_unqual_equals(ctx, src->base, dst->base))
        return expr;

    if (IsVoidType(dst->base))
        return ImpCastExprToType(ctx, expr, type, CE_ToVoid);

    if (IsIntegerType(src->base)) {
        if (IsBoolType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_IntegralToBoolean);

        if (IsIntegerType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_IntegralCast);

        if (IsFloatingType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_IntegralToFloating);

        if (IsPointerType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_IntegralToPointer);
    }

    if (IsFloatingType(src->base)) {
        if (IsBoolType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_FloatingToBoolean);

        if (IsFloatingType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_FloatingCast);

        if (IsIntegerType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_FloatingToIntegral);
    }

    if (IsPointerType(src->base)) {
        if (IsPointerType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_BitCast);

        if (IsBoolType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_PointerToBoolean);

        if (IsIntegerType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_PointerToIntegral);
    }

    if (IsNullptrType(src->base)) {
        if (IsPointerType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_NullToPointer);

        if (IsBoolType(dst->base)) {
            struct QualType *ty_vptr = CreatePointerType(ctx, GetVoidType(ctx));
            expr = ImpCastExprToType(ctx, expr, ty_vptr, CE_NullToPointer);
            return ImpCastExprToType(ctx, expr, type, CE_PointerToBoolean);
        }
    }

    unreachable();
}

static inline void E_UsualUnaryConversions(struct ASTContext *ctx, struct Expr **expr)
{
    struct Expr *decay = FunctionArrayLValueConversion(ctx, *expr);
    struct QualType *ResultTy = UsualUnaryConversions(ctx, decay->type);
    *expr = TryImplicitConversion(ctx, decay, ResultTy);
}

static inline struct QualType *E_UsualArithmeticConversions(struct ASTContext *ctx, struct Expr **LHS,
                                                            struct Expr **RHS)
{
    struct QualType *ResultTy = UsualArithmeticConversions(ctx, (*LHS)->type, (*RHS)->type);
    *LHS = TryImplicitConversion(ctx, *LHS, ResultTy);
    *RHS = TryImplicitConversion(ctx, *RHS, ResultTy);
    return ResultTy;
}

static inline void expr_init(struct Expr *expr, struct SrcLoc Loc, enum ExprClass kind, bool is_lvalue,
                             bool is_bitfield, bool is_register)
{
    expr->Loc = Loc;
    expr->kind = kind;
    expr->is_lvalue = is_lvalue;
    expr->is_bitfield = is_bitfield;
    expr->is_register = is_register;
}

struct Expr *CreateRecoveryExpr(struct ASTContext *ctx, struct SrcLoc Loc, size_t count, ...)
{
    struct RecoveryExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, RecoveryExpr, false, false, false);
    new->type = CreateErrorType(ctx);

    va_list ap;
    va_start(ap, count);

    INIT_LIST_HEAD(&new->Subs);
    for (size_t i = 0; i < count; i++) {
        struct Expr *expr = va_arg(ap, struct Expr *);
        list_add_tail(&expr->node, &new->Subs);
    }

    va_end(ap);
    return &new->expr;
}

struct Expr *CreateBoolLiteral(struct ASTContext *ctx, struct SrcLoc Loc, bool val)
{
    struct BoolLiteral *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, BoolLiteralExpr, false, false, false);
    new->val = val;
    new->type = GetBoolType(ctx);
    return &new->expr;
}

struct Expr *CreateCharacterLiteral(struct ASTContext *ctx, struct SrcLoc Loc, char val)
{
    struct CharacterLiteral *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, CharacterLiteral, false, false, false);
    new->val = val;
    new->type = GetCharType(ctx);
    return &new->expr;
}

struct Expr *CreateNullptrLiteral(struct ASTContext *ctx, struct SrcLoc Loc)
{
    struct NullptrLiteral *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, NullptrLiteralExpr, false, false, false);
    new->type = GetNullptrType(ctx);
    return &new->expr;
}

struct Expr *CreateFloatingLiteral(struct ASTContext *ctx, struct SrcLoc Loc, f64 val, struct QualType *type)
{
    struct FloatingLiteral *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, FloatingLiteral, false, false, false);
    new->val = val;
    new->type = type;
    return &new->expr;
}

static inline struct mps apint_cast(struct ASTContext *ctx, struct mps value, struct Type *type)
{
    struct Type *canon = type_desugar(type);
    value = mps_resize(value, type_bitsof(ctx, canon));
    return mps_signed(value, IsSignedIntegerOrEnumerationType(ctx, canon));
}

struct Expr *CreateIntegerLiteral(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type, struct mps val)
{
    struct IntegerLiteral *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, IntegerLiteral, false, false, false);
    new->type = type;
    new->val = apint_cast(ctx, val, type->base);
    return &new->expr;
}

struct Expr *CreateStringLiteral(struct ASTContext *ctx, struct SrcLoc Loc, struct sv val)
{
    struct StringLiteral *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, StringLiteral, true, false, false);
    new->val = sv_unescape(&ctx->arena, val);
    new->type = CreateConstantArrayType(ctx, GetCharType(ctx), new->val.size + 1, TQ_NONE);
    return &new->expr;
}

struct Expr *CreatePredefinedExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct sv val)
{
    struct PredefinedExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, PredefinedExpr, true, false, false);
    new->val = val;

    struct QualType *ty_char = GetCharType(ctx);
    struct QualType *elem = CreateQualType(ctx, ty_char->base, TQ_CONST);
    new->type = CreateConstantArrayType(ctx, elem, new->val.size + 1, TQ_NONE);

    return &new->expr;
}

struct Expr *CreateDeclRefExpr(struct ASTContext *ctx, struct FunctionDecl *fn_decl, struct SrcLoc Loc,
                               struct ValueDecl *decl)
{
    if (fn_decl && fn_decl->is_inline && !fn_decl->is_static && decl->is_static) {
        if (decl->kind == VarDecl) {
            report_warning(ctx->report, Loc,
                           "using static variable '%S' in an inline function with external linkage is a C2y extension",
                           decl->symbol);
        } else if (decl->kind == FunctionDecl) {
            report_warning(ctx->report, Loc,
                           "using static function '%S' in an inline function with external linkage is a C2y extension",
                           decl->symbol);
        }
    }

    bool is_lvalue = decl->kind == VarDecl || decl->kind == ParmVarDecl;

    struct DeclRefExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, DeclRefExpr, is_lvalue, false, decl->is_register);

    new->decl = decl;
    new->type = decl->type;
    decl->is_referenced = true;

    return &new->expr;
}

static inline struct Expr *NewConstantExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *Sub,
                                           struct APValue *value, struct QualType *type)
{
    struct ConstantExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, ConstantExpr, Sub->is_lvalue, IsBitfieldExpr(Sub), IsRegisterExpr(Sub));
    new->Sub = Sub;
    new->value = value;
    new->type = type;
    return &new->expr;
}

struct Expr *CreateConstantExpr(struct ASTContext *ctx, struct Expr *Sub)
{
    if (IsErrorExpr(Sub))
        return NewConstantExpr(ctx, Sub->Loc, Sub, CreateAPInvalid(ctx), CreateErrorType(ctx));

    Sub = LValueConversion(ctx, Sub);
    struct APValue *val = EvalExpr(ctx, Sub);

    return NewConstantExpr(ctx, Sub->Loc, Sub, val, Sub->type);
}

struct Expr *CreateParenExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *Sub)
{
    struct ParenExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, ParenExpr, Sub->is_lvalue, IsBitfieldExpr(Sub), IsRegisterExpr(Sub));
    new->Sub = Sub;
    new->type = Sub->type;
    return &new->expr;
}

struct Expr *CreateStmtExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct CompoundStmt *Sub)
{
    struct QualType *type = GetVoidType(ctx);

    auto it = list_last_entry_or_null(&Sub->stmts, struct Stmt, node);
    if (it && it->kind == ExprStmt) {
        auto stmt = container_of(it, struct ExprStmt, stmt);
        stmt->expr = FunctionArrayLValueConversion(ctx, stmt->expr);
        type = stmt->expr->type;
    }

    struct StmtExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, StmtExpr, false, false, false);
    new->Sub = Sub;
    new->type = type;
    return &new->expr;
}

static inline struct Expr *NewUnaryExpr(struct ASTContext *ctx, struct SrcLoc Loc, enum UnaryClass opcode,
                                        struct Expr *Sub, struct QualType *type, bool is_lvalue)
{
    struct UnaryExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, UnaryExpr, is_lvalue, false, false);
    new->opcode = opcode;
    new->Sub = Sub;
    new->type = type;
    return &new->expr;
}

static inline bool IsModifiableLValueExpr(struct ASTContext *ctx, struct Expr *expr)
{
    if (!IsLValueExpr(expr))
        return false;

    struct QualType *canon = type_canonical(ctx, expr->type);
    if (canon->quals & TQ_CONST)
        return false;

    if (IsArrayType(canon->base))
        return false;

    if (IsRecordType(canon->base)) {
        auto record_ty = type_container_of(canon, struct RecordType);
        return !record_lookup_const_member(ctx, record_ty->decl);
    }

    return true;
}

static inline bool CheckPointerArithmetic(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *pointee)
{
    struct QualType *canon = type_canonical(ctx, pointee);
    if (IsVoidType(canon->base)) {
        report_warning(ctx->report, Loc, "arithmetic on a pointer to void is a GNU extension");
        return true;
    }

    if (IsFunctionProtoType(canon->base)) {
        report_warning(ctx->report, Loc, "arithmetic on a pointer to the function type '%T' is a GNU extension",
                       pointee);
        return true;
    }

    if (!IsCompleteType(ctx, canon->base)) {
        report_error(ctx->report, Loc, "arithmetic on a pointer to an incomplete type '%T'", pointee);
        return false;
    }

    return true;
}

static inline bool CheckAssignable(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *LHS)
{
    if (IsModifiableLValueExpr(ctx, LHS))
        return true;

    struct QualType *canon = type_canonical(ctx, LHS->type);
    if (IsArrayType(canon->base)) {
        report_error(ctx->report, Loc, "array type '%T' is not assignable", LHS->type);
        return false;
    }

    if (IsFunctionProtoType(canon->base)) {
        report_error(ctx->report, Loc, "non-object type '%T' is not assignable", LHS->type);
        return false;
    }

    if (LHS->kind == MemberExpr) {
        auto expr = container_of(LHS, struct MemberExpr, expr);
        report_error(ctx->report, Loc, "cannot assign to non-static data member '%S' with const-qualified type '%T'",
                     expr->member->symbol, LHS->type);
        return false;
    }

    if (LHS->kind == DeclRefExpr) {
        auto expr = container_of(LHS, struct DeclRefExpr, expr);

        struct ValueDecl *member = nullptr;
        if (IsRecordType(canon->base)) {
            auto record_ty = type_container_of(canon, struct RecordType);
            member = record_lookup_const_member(ctx, record_ty->decl);
        }

        struct ValueDecl *decl = expr->decl;
        if (member != nullptr) {
            report_error(ctx->report, Loc, "cannot assign to variable '%S' with const-qualified data member '%S'",
                         decl->symbol, member->symbol);
        } else {
            report_error(ctx->report, Loc, "cannot assign to variable '%S' with const-qualified type '%T'",
                         decl->symbol, LHS->type);
        }

        return false;
    }

    report_error(ctx->report, Loc, "expression is not assignable");
    return false;
}

static inline struct QualType *CheckIncDecExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **Sub)
{
    struct QualType *T = (*Sub)->type;
    if (!CheckAssignable(ctx, Loc, *Sub))
        return nullptr;

    if (IsPointerExpr(ctx, *Sub)) {
        struct QualType *pointee = GetPointeeType(ctx, (*Sub)->type);
        if (!CheckPointerArithmetic(ctx, Loc, pointee))
            return nullptr;
    }

    if (!IsScalarExpr(ctx, *Sub)) {
        report_error(ctx->report, Loc, "invalid argument type '%T' to unary expression", T);
        return nullptr;
    }

    return (*Sub)->type;
}

static inline struct QualType *CheckAddrOfExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **Sub)
{
    struct QualType *canon = type_canonical(ctx, (*Sub)->type);
    if (!IsFunctionProtoType(canon->base)) {
        if (!IsLValueExpr(*Sub)) {
            report_error(ctx->report, Loc, "cannot take the address of an rvalue of type '%T'", (*Sub)->type);
            return nullptr;
        }

        if (IsBitfieldExpr(*Sub)) {
            report_error(ctx->report, Loc, "address of bit-field requested");
            return nullptr;
        }

        if (IsRegisterExpr(*Sub)) {
            report_error(ctx->report, Loc, "address of register variable requested");
            return nullptr;
        }
    }

    return CreatePointerType(ctx, (*Sub)->type);
}

static inline struct QualType *CheckDerefExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **Sub)
{
    struct QualType *T = (*Sub)->type;
    E_UsualUnaryConversions(ctx, Sub);

    if (!IsPointerExpr(ctx, *Sub)) {
        report_error(ctx->report, Loc, "indirection requires pointer operand ('%T' invalid)", T);
        return nullptr;
    }

    return GetPointeeType(ctx, (*Sub)->type);
}

static inline struct QualType *CheckPlusExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **Sub)
{
    struct QualType *T = (*Sub)->type;
    E_UsualUnaryConversions(ctx, Sub);

    if (!IsArithmeticExpr(ctx, *Sub)) {
        report_error(ctx->report, Loc, "invalid argument type '%T' to unary expression", T);
        return nullptr;
    }

    return (*Sub)->type;
}

static inline struct QualType *CheckMinusExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **Sub)
{
    struct QualType *T = (*Sub)->type;
    E_UsualUnaryConversions(ctx, Sub);

    if (!IsArithmeticExpr(ctx, *Sub)) {
        report_error(ctx->report, Loc, "invalid argument type '%T' to unary expression", T);
        return nullptr;
    }

    return (*Sub)->type;
}

static inline struct QualType *CheckNotExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **Sub)
{
    struct QualType *T = (*Sub)->type;
    E_UsualUnaryConversions(ctx, Sub);

    if (!IsIntegerExpr(ctx, *Sub)) {
        report_error(ctx->report, Loc, "invalid argument type '%T' to unary expression", T);
        return nullptr;
    }

    return (*Sub)->type;
}

static inline struct QualType *CheckLNotExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **Sub)
{
    struct QualType *T = (*Sub)->type;
    E_UsualUnaryConversions(ctx, Sub);

    if (!IsScalarExpr(ctx, *Sub)) {
        report_error(ctx->report, Loc, "invalid argument type '%T' to unary expression", T);
        return nullptr;
    }

    return GetIntType(ctx);
}

static inline struct QualType *CheckUnaryExpr(struct ASTContext *ctx, enum UnaryClass opcode, struct SrcLoc Loc,
                                              struct Expr **Sub)
{
    switch (opcode) {
    case UE_PostInc:
    case UE_PostDec:
    case UE_PreInc:
    case UE_PreDec:
        return CheckIncDecExpr(ctx, Loc, Sub);
    case UE_AddrOf:
        return CheckAddrOfExpr(ctx, Loc, Sub);
    case UE_Deref:
        return CheckDerefExpr(ctx, Loc, Sub);
    case UE_Plus:
        return CheckPlusExpr(ctx, Loc, Sub);
    case UE_Minus:
        return CheckMinusExpr(ctx, Loc, Sub);
    case UE_Not:
        return CheckNotExpr(ctx, Loc, Sub);
    case UE_LNot:
        return CheckLNotExpr(ctx, Loc, Sub);
    default:
        unreachable();
    }
}

struct Expr *CreateUnaryExpr(struct ASTContext *ctx, enum UnaryClass opcode, struct SrcLoc Loc, struct Expr *Sub)
{
    if (IsErrorExpr(Sub))
        return NewUnaryExpr(ctx, Loc, opcode, Sub, CreateErrorType(ctx), false);

    struct QualType *ResultTy = CheckUnaryExpr(ctx, opcode, Loc, &Sub);
    if (!ResultTy)
        return CreateRecoveryExpr(ctx, Loc, 1, Sub);

    bool is_lvalue = false;
    if (opcode == UE_Deref) {
        struct QualType *canon = type_canonical(ctx, ResultTy);
        is_lvalue = !IsFunctionProtoType(canon->base);
    }

    return NewUnaryExpr(ctx, Loc, opcode, Sub, ResultTy, is_lvalue);
}

static inline struct QualType *CheckMulExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                            struct Expr **RHS)
{
    struct QualType *LT = (*LHS)->type;
    struct QualType *RT = (*RHS)->type;

    E_UsualUnaryConversions(ctx, LHS);
    E_UsualUnaryConversions(ctx, RHS);

    if (!IsArithmeticExpr(ctx, *LHS) || !IsArithmeticExpr(ctx, *RHS)) {
        report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
        return nullptr;
    }

    return E_UsualArithmeticConversions(ctx, LHS, RHS);
}

static inline struct QualType *CheckDivExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                            struct Expr **RHS)
{
    struct QualType *LT = (*LHS)->type;
    struct QualType *RT = (*RHS)->type;

    E_UsualUnaryConversions(ctx, LHS);
    E_UsualUnaryConversions(ctx, RHS);

    if (!IsArithmeticExpr(ctx, *LHS) || !IsArithmeticExpr(ctx, *RHS)) {
        report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
        return nullptr;
    }

    return E_UsualArithmeticConversions(ctx, LHS, RHS);
}

static inline struct QualType *CheckRemExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                            struct Expr **RHS)
{
    struct QualType *LT = (*LHS)->type;
    struct QualType *RT = (*RHS)->type;

    E_UsualUnaryConversions(ctx, LHS);
    E_UsualUnaryConversions(ctx, RHS);

    if (!IsIntegerExpr(ctx, *LHS) || !IsIntegerExpr(ctx, *RHS)) {
        report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
        return nullptr;
    }

    return E_UsualArithmeticConversions(ctx, LHS, RHS);
}

static inline struct QualType *CheckAddExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                            struct Expr **RHS)
{
    struct QualType *LT = (*LHS)->type;
    struct QualType *RT = (*RHS)->type;

    E_UsualUnaryConversions(ctx, LHS);
    E_UsualUnaryConversions(ctx, RHS);

    if (IsPointerExpr(ctx, *LHS) && IsIntegerExpr(ctx, *RHS)) {
        struct QualType *pointee = GetPointeeType(ctx, (*LHS)->type);
        if (!CheckPointerArithmetic(ctx, Loc, pointee))
            return nullptr;

        return (*LHS)->type;
    }

    if (IsIntegerExpr(ctx, *LHS) && IsPointerExpr(ctx, *RHS)) {
        struct QualType *pointee = GetPointeeType(ctx, (*RHS)->type);
        if (!CheckPointerArithmetic(ctx, Loc, pointee))
            return nullptr;

        return (*RHS)->type;
    }

    if (!IsArithmeticExpr(ctx, *LHS) || !IsArithmeticExpr(ctx, *RHS)) {
        report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
        return nullptr;
    }

    return E_UsualArithmeticConversions(ctx, LHS, RHS);
}

static inline bool CheckPointerSubtraction(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *pointee)
{
    struct QualType *canon = type_canonical(ctx, pointee);
    if (IsVoidType(canon->base)) {
        report_warning(ctx->report, Loc, "arithmetic on pointers to void is a GNU extension");
        return true;
    }

    if (IsFunctionProtoType(canon->base)) {
        report_warning(ctx->report, Loc, "arithmetic on pointers to the function type '%T' is a GNU extension",
                       pointee);
        return true;
    }

    if (!IsCompleteType(ctx, canon->base)) {
        report_error(ctx->report, Loc, "arithmetic on a pointer to an incomplete type '%T'", pointee);
        return false;
    }

    return true;
}

static inline struct QualType *CheckSubExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                            struct Expr **RHS)
{
    struct QualType *LT = (*LHS)->type;
    struct QualType *RT = (*RHS)->type;

    E_UsualUnaryConversions(ctx, LHS);
    E_UsualUnaryConversions(ctx, RHS);

    if (IsPointerExpr(ctx, *LHS) && IsIntegerExpr(ctx, *RHS)) {
        struct QualType *pointee = GetPointeeType(ctx, (*LHS)->type);
        if (!CheckPointerArithmetic(ctx, Loc, pointee))
            return nullptr;

        return (*LHS)->type;
    }

    if (IsPointerExpr(ctx, *LHS) && IsPointerExpr(ctx, *RHS)) {
        if (!type_unqual_equals(ctx, (*LHS)->type->base, (*RHS)->type->base)) {
            report_error(ctx->report, Loc, "'%T' and '%T' are not pointers to compatible types", LT, RT);
            return nullptr;
        }

        struct QualType *pointee = GetPointeeType(ctx, (*LHS)->type);
        if (!CheckPointerSubtraction(ctx, Loc, pointee))
            return nullptr;

        return GetPtrdiffType(ctx);
    }

    if (!IsArithmeticExpr(ctx, *LHS) || !IsArithmeticExpr(ctx, *RHS)) {
        report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
        return nullptr;
    }

    return E_UsualArithmeticConversions(ctx, LHS, RHS);
}

static inline struct QualType *CheckShlExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                            struct Expr **RHS)
{
    struct QualType *LT = (*LHS)->type;
    struct QualType *RT = (*RHS)->type;

    E_UsualUnaryConversions(ctx, LHS);
    E_UsualUnaryConversions(ctx, RHS);

    if (!IsIntegerExpr(ctx, *LHS) || !IsIntegerExpr(ctx, *RHS)) {
        report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
        return nullptr;
    }

    return (*LHS)->type;
}

static inline struct QualType *CheckShrExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                            struct Expr **RHS)
{
    struct QualType *LT = (*LHS)->type;
    struct QualType *RT = (*RHS)->type;

    E_UsualUnaryConversions(ctx, LHS);
    E_UsualUnaryConversions(ctx, RHS);

    if (!IsIntegerExpr(ctx, *LHS) || !IsIntegerExpr(ctx, *RHS)) {
        report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
        return nullptr;
    }

    return (*LHS)->type;
}

static inline struct QualType *CheckAndExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                            struct Expr **RHS)
{
    struct QualType *LT = (*LHS)->type;
    struct QualType *RT = (*RHS)->type;

    E_UsualUnaryConversions(ctx, LHS);
    E_UsualUnaryConversions(ctx, RHS);

    if (!IsIntegerExpr(ctx, *LHS) || !IsIntegerExpr(ctx, *RHS)) {
        report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
        return nullptr;
    }

    return E_UsualArithmeticConversions(ctx, LHS, RHS);
}

static inline struct QualType *CheckOrExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                           struct Expr **RHS)
{
    struct QualType *LT = (*LHS)->type;
    struct QualType *RT = (*RHS)->type;

    E_UsualUnaryConversions(ctx, LHS);
    E_UsualUnaryConversions(ctx, RHS);

    if (!IsIntegerExpr(ctx, *LHS) || !IsIntegerExpr(ctx, *RHS)) {
        report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
        return nullptr;
    }

    return E_UsualArithmeticConversions(ctx, LHS, RHS);
}

static inline struct QualType *CheckXorExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                            struct Expr **RHS)
{
    struct QualType *LT = (*LHS)->type;
    struct QualType *RT = (*RHS)->type;

    E_UsualUnaryConversions(ctx, LHS);
    E_UsualUnaryConversions(ctx, RHS);

    if (!IsIntegerExpr(ctx, *LHS) || !IsIntegerExpr(ctx, *RHS)) {
        report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
        return nullptr;
    }

    return E_UsualArithmeticConversions(ctx, LHS, RHS);
}

static inline struct QualType *CheckRelExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                            struct Expr **RHS)
{
    struct QualType *LT = (*LHS)->type;
    struct QualType *RT = (*RHS)->type;

    E_UsualUnaryConversions(ctx, LHS);
    E_UsualUnaryConversions(ctx, RHS);

    if (IsPointerExpr(ctx, *LHS) && IsPointerExpr(ctx, *RHS)) {
        if (!type_unqual_equals(ctx, (*LHS)->type->base, (*RHS)->type->base)) {
            report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
            return nullptr;
        }

        return GetIntType(ctx);
    }

    if (IsArithmeticExpr(ctx, *LHS) && IsArithmeticExpr(ctx, *RHS)) {
        E_UsualArithmeticConversions(ctx, LHS, RHS);
        return GetIntType(ctx);
    }

    report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
    return nullptr;
}

static inline struct QualType *CheckEqExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                           struct Expr **RHS)
{
    struct QualType *LT = (*LHS)->type;
    struct QualType *RT = (*RHS)->type;

    E_UsualUnaryConversions(ctx, LHS);
    E_UsualUnaryConversions(ctx, RHS);

    if (IsArithmeticExpr(ctx, *LHS) && IsArithmeticExpr(ctx, *RHS)) {
        E_UsualArithmeticConversions(ctx, LHS, RHS);
        return GetIntType(ctx);
    }

    if (IsPointerExpr(ctx, *LHS) && IsPointerExpr(ctx, *RHS)) {
        if (IsVoidExpr(ctx, *LHS) || IsVoidExpr(ctx, *RHS))
            return GetIntType(ctx);

        if (!type_unqual_equals(ctx, (*LHS)->type->base, (*RHS)->type->base)) {
            report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
            return nullptr;
        }

        *RHS = TryImplicitConversion(ctx, *RHS, (*LHS)->type);
        return GetIntType(ctx);
    }

    // todo: implement following constraints
    // one operand has type nullptr_t and the other is a null pointer constant; or,
    // one operand is a pointer and the other is a null pointer constant or has type nullptr_t.

    if (IsNullptrExpr(ctx, *LHS) && IsNullptrExpr(ctx, *RHS))
        return GetIntType(ctx);

    if (IsNullptrExpr(ctx, *LHS) && IsPointerExpr(ctx, *RHS)) {
        *LHS = TryImplicitConversion(ctx, *LHS, (*RHS)->type);
        return GetIntType(ctx);
    }

    if (IsNullptrExpr(ctx, *RHS) && IsPointerExpr(ctx, *LHS)) {
        *RHS = TryImplicitConversion(ctx, *RHS, (*LHS)->type);
        return GetIntType(ctx);
    }

    report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
    return nullptr;
}

static inline struct QualType *CheckLogicalExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                                struct Expr **RHS)
{
    struct QualType *LT = (*LHS)->type;
    struct QualType *RT = (*RHS)->type;

    E_UsualUnaryConversions(ctx, LHS);
    E_UsualUnaryConversions(ctx, RHS);

    if (!IsScalarExpr(ctx, *LHS) || !IsScalarExpr(ctx, *RHS)) {
        report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
        return nullptr;
    }

    return GetIntType(ctx);
}

static inline struct QualType *CheckCommaExpr(struct ASTContext *ctx, struct Expr **LHS, struct Expr **RHS)
{
    *LHS = FunctionArrayLValueConversion(ctx, *LHS);
    *RHS = FunctionArrayLValueConversion(ctx, *RHS);
    return (*RHS)->type;
}

static inline struct QualType *CheckAssignExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *LHS,
                                               struct Expr **RHS)
{
    if (!CheckAssignable(ctx, Loc, LHS))
        return nullptr;

    E_UsualUnaryConversions(ctx, RHS);
    if (IsExprDiscardsQualifiers(ctx, LHS->type, (*RHS)->type)) {
        report_warning(ctx->report, Loc, "assigning to '%T' from '%T' discards qualifiers", LHS->type, (*RHS)->type);
    }

    *RHS = TryImplicitConversion(ctx, *RHS, LHS->type);
    return LHS->type;
}

static inline struct QualType *CheckBinaryExpr(struct ASTContext *ctx, enum BinaryClass opcode, struct SrcLoc Loc,
                                               struct Expr **LHS, struct Expr **RHS)
{
    switch (opcode) {
    case BE_Mul:
        return CheckMulExpr(ctx, Loc, LHS, RHS);
    case BE_Div:
        return CheckDivExpr(ctx, Loc, LHS, RHS);
    case BE_Rem:
        return CheckRemExpr(ctx, Loc, LHS, RHS);
    case BE_Add:
        return CheckAddExpr(ctx, Loc, LHS, RHS);
    case BE_Sub:
        return CheckSubExpr(ctx, Loc, LHS, RHS);
    case BE_Shl:
        return CheckShlExpr(ctx, Loc, LHS, RHS);
    case BE_Shr:
        return CheckShrExpr(ctx, Loc, LHS, RHS);
    case BE_LT:
    case BE_GT:
    case BE_LE:
    case BE_GE:
        return CheckRelExpr(ctx, Loc, LHS, RHS);
    case BE_EQ:
    case BE_NE:
        return CheckEqExpr(ctx, Loc, LHS, RHS);
    case BE_And:
        return CheckAndExpr(ctx, Loc, LHS, RHS);
    case BE_Xor:
        return CheckXorExpr(ctx, Loc, LHS, RHS);
    case BE_Or:
        return CheckOrExpr(ctx, Loc, LHS, RHS);
    case BE_LAnd:
    case BE_LOr:
        return CheckLogicalExpr(ctx, Loc, LHS, RHS);
    case BE_Comma:
        return CheckCommaExpr(ctx, LHS, RHS);
    case BE_Assign:
        return CheckAssignExpr(ctx, Loc, *LHS, RHS);
    default:
        unreachable();
    }
}

static inline struct Expr *NewBinaryExpr(struct ASTContext *ctx, enum BinaryClass opcode, struct SrcLoc Loc,
                                         struct Expr *LHS, struct Expr *RHS, struct QualType *ResultTy)
{

    struct BinaryExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, BinaryExpr, false, false, false);
    new->opcode = opcode;
    new->LHS = LHS;
    new->RHS = RHS;
    new->type = ResultTy;
    return &new->expr;
}

struct Expr *CreateBinaryExpr(struct ASTContext *ctx, enum BinaryClass opcode, struct SrcLoc Loc, struct Expr *LHS,
                              struct Expr *RHS)
{
    if (IsErrorExpr(LHS) || IsErrorExpr(RHS))
        return NewBinaryExpr(ctx, opcode, Loc, LHS, RHS, CreateErrorType(ctx));

    struct QualType *ResultTy = CheckBinaryExpr(ctx, opcode, Loc, &LHS, &RHS);
    if (!ResultTy)
        return CreateRecoveryExpr(ctx, Loc, 2, LHS, RHS);

    return NewBinaryExpr(ctx, opcode, Loc, LHS, RHS, ResultTy);
}

static inline struct QualType *CheckAddAssignExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                                  struct Expr **RHS)
{
    struct QualType *LT = (*LHS)->type;
    struct QualType *RT = (*RHS)->type;

    if (IsIntegerExpr(ctx, *LHS)) {
        struct Expr *ConvRHS = *RHS;
        E_UsualUnaryConversions(ctx, &ConvRHS);

        if (IsPointerExpr(ctx, ConvRHS)) {
            struct QualType *pointee = GetPointeeType(ctx, ConvRHS->type);
            if (!CheckPointerArithmetic(ctx, Loc, pointee))
                return nullptr;

            report_error(ctx->report, Loc, "incompatible pointer to integer conversion assigning to '%T' from '%T'", LT,
                         RT);
            return nullptr;
        }
    }

    return CheckAddExpr(ctx, Loc, LHS, RHS);
}

static inline struct QualType *CheckSubAssignExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                                  struct Expr **RHS)
{
    struct QualType *LT = (*LHS)->type;
    struct QualType *RT = (*RHS)->type;

    struct Expr *ConvLHS = *LHS;
    struct Expr *ConvRHS = *RHS;

    E_UsualUnaryConversions(ctx, &ConvLHS);
    E_UsualUnaryConversions(ctx, &ConvRHS);

    if (IsPointerExpr(ctx, ConvLHS) && IsPointerExpr(ctx, ConvRHS)) {
        if (!type_unqual_equals(ctx, ConvLHS->type->base, ConvRHS->type->base)) {
            report_error(ctx->report, Loc, "'%T' and '%T' are not pointers to compatible types", LT, RT);
            return nullptr;
        }

        struct QualType *pointee = GetPointeeType(ctx, ConvLHS->type);
        if (!CheckPointerSubtraction(ctx, Loc, pointee))
            return nullptr;

        report_error(ctx->report, Loc, "incompatible integer to pointer conversion assigning to '%T' from '%T'", LT,
                     GetPtrdiffType(ctx));
        return nullptr;
    }

    return CheckSubExpr(ctx, Loc, LHS, RHS);
}

static inline struct QualType *CheckCompoundAssignExpr(struct ASTContext *ctx, enum BinaryClass opcode,
                                                       struct SrcLoc Loc, struct Expr **LHS, struct Expr **RHS)
{
    switch (opcode) {
    case BE_MulAssign:
        return CheckMulExpr(ctx, Loc, LHS, RHS);
    case BE_DivAssign:
        return CheckDivExpr(ctx, Loc, LHS, RHS);
    case BE_RemAssign:
        return CheckRemExpr(ctx, Loc, LHS, RHS);
    case BE_AddAssign:
        return CheckAddAssignExpr(ctx, Loc, LHS, RHS);
    case BE_SubAssign:
        return CheckSubAssignExpr(ctx, Loc, LHS, RHS);
    case BE_ShlAssign:
        return CheckShlExpr(ctx, Loc, LHS, RHS);
    case BE_ShrAssign:
        return CheckShrExpr(ctx, Loc, LHS, RHS);
    case BE_AndAssign:
        return CheckAndExpr(ctx, Loc, LHS, RHS);
    case BE_XorAssign:
        return CheckXorExpr(ctx, Loc, LHS, RHS);
    case BE_OrAssign:
        return CheckOrExpr(ctx, Loc, LHS, RHS);
    default:
        unreachable();
    }
}

static inline struct Expr *NewCompoundAssignExpr(struct ASTContext *ctx, enum BinaryClass opcode, struct SrcLoc Loc,
                                                 struct Expr *LHS, struct Expr *RHS, struct QualType *LHSTy,
                                                 struct QualType *ResultTy)
{
    struct CompoundAssignExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, CompoundAssignExpr, false, false, false);
    new->opcode = opcode;
    new->LHS = LHS;
    new->RHS = RHS;
    new->type = LHS->type;
    new->ComputeLHSTy = LHSTy;
    new->ComputeResultTy = ResultTy;
    return &new->expr;
}

struct Expr *CreateCompoundAssignExpr(struct ASTContext *ctx, enum BinaryClass opcode, struct SrcLoc Loc,
                                      struct Expr *LHS, struct Expr *RHS)
{
    if (IsErrorExpr(LHS) || IsErrorExpr(RHS))
        return NewCompoundAssignExpr(ctx, opcode, Loc, LHS, RHS, CreateErrorType(ctx), CreateErrorType(ctx));

    if (!CheckAssignable(ctx, Loc, LHS))
        return CreateRecoveryExpr(ctx, Loc, 2, LHS, RHS);

    struct Expr *LValue = LHS;
    struct QualType *ResultTy = CheckCompoundAssignExpr(ctx, opcode, Loc, &LHS, &RHS);
    if (!ResultTy)
        return CreateRecoveryExpr(ctx, Loc, 2, LHS, RHS);

    return NewCompoundAssignExpr(ctx, opcode, Loc, LValue, RHS, LHS->type, ResultTy);
}

static struct QualType *CheckConditionalOperands(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **Cond,
                                                 struct Expr **LHS, struct Expr **RHS)
{
    struct QualType *LT = (*LHS)->type;
    struct QualType *RT = (*RHS)->type;

    E_UsualUnaryConversions(ctx, LHS);
    E_UsualUnaryConversions(ctx, RHS);
    E_UsualUnaryConversions(ctx, Cond);

    if (!IsScalarExpr(ctx, *Cond)) {
        report_error(ctx->report, Loc, "conditional operator applied to non-scalar type");
        return nullptr;
    }

    if (IsArithmeticExpr(ctx, *LHS) && IsArithmeticExpr(ctx, *RHS))
        return E_UsualArithmeticConversions(ctx, LHS, RHS);

    if (IsRecordExpr(ctx, *LHS) && IsRecordExpr(ctx, *RHS)) {
        if (!type_unqual_equals(ctx, (*LHS)->type->base, (*RHS)->type->base)) {
            report_error(ctx->report, Loc, "incompatible operand types ('%T' and '%T')", LT, RT);
            return nullptr;
        }

        return (*LHS)->type;
    }

    if (IsVoidExpr(ctx, *LHS) && IsVoidExpr(ctx, *RHS))
        return GetVoidType(ctx);

    if (IsNullptrExpr(ctx, *LHS) && IsNullptrExpr(ctx, *RHS))
        return GetNullptrType(ctx);

    if (IsPointerExpr(ctx, *LHS) && IsPointerExpr(ctx, *RHS)) {
        struct QualType *pLT = GetPointeeType(ctx, (*LHS)->type);
        struct QualType *pRT = GetPointeeType(ctx, (*RHS)->type);

        pLT = type_canonical(ctx, pLT);
        pRT = type_canonical(ctx, pRT);

        if (IsVoidType(pLT->base)) {
            *RHS = TryImplicitConversion(ctx, *RHS, (*LHS)->type);
            return (*LHS)->type;
        }

        if (IsVoidType(pRT->base)) {
            *LHS = TryImplicitConversion(ctx, *LHS, (*RHS)->type);
            return (*RHS)->type;
        }

        if (type_unqual_equals(ctx, pLT->base, pRT->base))
            return (*LHS)->type;

        report_error(ctx->report, Loc, "pointer type mismatch ('%T' and '%T')", LT, RT);
        return nullptr;
    }

    // todo: implement following constraints
    // one operand is a pointer and the other is a null pointer constant or has type nullptr_t; or

    if (IsNullptrExpr(ctx, *LHS) && IsPointerExpr(ctx, *RHS)) {
        *LHS = TryImplicitConversion(ctx, *LHS, (*RHS)->type);
        return (*RHS)->type;
    }

    if (IsNullptrExpr(ctx, *RHS) && IsPointerExpr(ctx, *LHS)) {
        *RHS = TryImplicitConversion(ctx, *RHS, (*LHS)->type);
        return (*LHS)->type;
    }

    report_error(ctx->report, Loc, "incompatible operands to conditional operator ('%T' and '%T')", LT, RT);
    return nullptr;
}

struct Expr *CreateConditionalExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *Cond, struct Expr *LHS,
                                   struct Expr *RHS)
{
    if (IsErrorExpr(Cond) || IsErrorExpr(LHS) || IsErrorExpr(RHS))
        return CreateRecoveryExpr(ctx, Loc, 3, Cond, LHS, RHS);

    struct QualType *ResultTy = CheckConditionalOperands(ctx, Loc, &Cond, &LHS, &RHS);
    if (!ResultTy)
        return CreateRecoveryExpr(ctx, Loc, 3, Cond, LHS, RHS);

    struct ConditionalExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, ConditionalExpr, false, false, false);
    new->LHS = LHS;
    new->RHS = RHS;
    new->Cond = Cond;
    new->type = ResultTy;

    return &new->expr;
}

struct Expr *CreateBinaryConditionalExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *LHS, struct Expr *RHS)
{
    if (IsErrorExpr(LHS) || IsErrorExpr(RHS))
        return CreateRecoveryExpr(ctx, Loc, 2, LHS, RHS);

    struct Expr *Cond = LHS;
    struct QualType *ResultTy = CheckConditionalOperands(ctx, Loc, &Cond, &LHS, &RHS);
    if (!ResultTy)
        return CreateRecoveryExpr(ctx, Loc, 3, Cond, LHS, RHS);

    struct ConditionalExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, BinaryConditionalExpr, false, false, false);
    new->Cond = Cond;
    new->LHS = LHS;
    new->RHS = RHS;
    new->type = ResultTy;

    return &new->expr;
}

struct Assoc *CreateAssoc(struct ASTContext *ctx, struct QualType *type, struct Expr *expr)
{
    struct Assoc *new = arena_bump(&ctx->arena, sizeof *new);
    new->type = type;
    new->expr = expr;
    new->is_selected = false;
    return new;
}

static struct Assoc *previous_compatible(struct ASTContext *ctx, struct list_head *assocs, struct Assoc *assoc)
{
    struct Assoc *it;
    list_for_each_entry (it, assocs, node) {
        if (it == assoc)
            break;

        if (it->type && type_compatible(ctx, it->type, assoc->type))
            return it;
    }

    return nullptr;
}

struct Expr *CreateGenericExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *cond, struct list_head *assocs)
{
    struct GenericExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, GenericSelectionExpr, false, false, false);

    cond = FunctionArrayLValueConversion(ctx, cond);

    new->cond = cond;
    new->selected = nullptr;
    new->type = CreateErrorType(ctx);
    list_cut_before(&new->assocs, assocs, assocs);

    struct Assoc *default_assoc = nullptr;
    struct Assoc *selected_assoc = nullptr;

    struct Assoc *it;
    list_for_each_entry (it, &new->assocs, node) {
        if (!it->type) {
            if (default_assoc != nullptr) {
                report_error(ctx->report, it->expr->Loc, "duplicate default generic association");
                return CreateRecoveryExpr(ctx, Loc, 0);
            }

            default_assoc = it;
            continue;
        }

        struct QualType *assoc_ty = type_canonical(ctx, it->type);
        if (IsErrorType(assoc_ty->base))
            continue;

        if (!IsObjectType(ctx, assoc_ty->base)) {
            report_error(ctx->report, it->expr->Loc, "type '%T' in generic association not an object type", (it->type));
            return &new->expr;
        }

        if (IsVariablyModifiedType(ctx, assoc_ty->base)) {
            report_error(ctx->report, it->expr->Loc, "type '%T' in generic association is a variably modified type",
                         it->type);
            return &new->expr;
        }

        if (!IsCompleteType(ctx, assoc_ty->base)) {
            report_warning(ctx->report, it->expr->Loc,
                           "incomplete type '%T' in a '_Generic' association is a C2y extension", it->type);
        }

        struct Assoc *prev = previous_compatible(ctx, &new->assocs, it);
        if (prev != nullptr) {
            report_error(ctx->report, it->expr->Loc,
                         "type '%T' in generic association compatible with previously specified type '%T'", it->type,
                         prev->type);
            return &new->expr;
        }

        if (!type_compatible(ctx, cond->type, it->type))
            continue;

        if (selected_assoc != nullptr) {
            report_error(ctx->report, Loc, "ambiguous generic selection");
            return &new->expr;
        }

        selected_assoc = it;
    }

    if (!selected_assoc) {
        selected_assoc = default_assoc;
    }

    if (!selected_assoc) {
        report_error(ctx->report, Loc,
                     "controlling expression type '%T' not compatible with any generic association type", cond->type);
        return &new->expr;
    }

    selected_assoc->is_selected = true;
    struct Expr *selected = selected_assoc->expr;

    new->selected = selected;
    new->type = selected->type;
    new->is_lvalue = IsLValueExpr(selected);
    new->is_bitfield = IsBitfieldExpr(selected);
    new->is_register = IsRegisterExpr(selected);

    return &new->expr;
}

struct Expr *CreateImplicitValueInitExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type)
{
    struct ImplicitValueInitExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, ImplicitValueInitExpr, false, false, false);
    new->type = type;
    return &new->expr;
}

static void InitDesignator(struct Designator *new, struct SrcLoc Loc, enum DesignatorKind kind)
{
    new->Loc = Loc;
    new->kind = kind;
    INIT_LIST_HEAD(&new->node);
}

struct Designator *CreateFieldDesignator(struct ASTContext *ctx, struct SrcLoc Loc, struct sv field)
{
    struct FieldDesignator *new = arena_bump(&ctx->arena, sizeof *new);
    InitDesignator(&new->designator, Loc, DesignatorField);
    new->field = field;
    return &new->designator;
}

struct Designator *CreateArrayDesignator(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *index)
{
    struct ArrayDesignator *new = arena_bump(&ctx->arena, sizeof *new);
    InitDesignator(&new->designator, Loc, DesignatorArray);
    new->index = index;
    return &new->designator;
}

struct Designator *CreateArrayRangeDesignator(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *start,
                                              struct Expr *end)
{
    struct ArrayRangeDesignator *new = arena_bump(&ctx->arena, sizeof *new);
    InitDesignator(&new->designator, Loc, DesignatorArrayRange);
    new->start = start;
    new->end = end;
    return &new->designator;
}

struct Expr *CreateDesignatedInitExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *init,
                                      struct list_head *designators)
{
    struct DesignatedInitExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, DesignatedInitExpr, false, false, false);
    new->init = init;
    new->type = init->type;
    list_cut_before(&new->designators, designators, designators);
    return &new->expr;
}

static inline struct QualType *init_expr_typeof(struct ASTContext *ast, struct InitListExpr *expr, size_t index)
{
    struct QualType *canon = type_canonical(ast, expr->type);
    if (IsArrayType(canon->base))
        return GetElementType(ast, canon);

    if (IsRecordType(canon->base)) {
        auto record_ty = type_container_of(canon, struct RecordType);
        struct RecordDecl *record = type_record_decl(record_ty);
        struct FieldDecl *field = record_indexof(record, index);
        return field->type;
    }

    return expr->type;
}

struct Expr *CreateInitListExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct list_head *inits)
{
    struct InitListExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, InitListExpr, false, false, false);
    new->type = nullptr;
    new->field = nullptr;
    list_cut_before(&new->inits, inits, inits);
    return &new->expr;
}

struct InitReader {
    struct list_head *head;
    struct list_head *node;
};

static void reader_init(struct InitReader *ctx, struct InitListExpr *init)
{
    ctx->head = &init->inits;
    ctx->node = ctx->head->next;
}

static bool reader_empty(struct InitReader *ctx)
{
    return list_is_head(ctx->node, ctx->head);
}

static struct Expr *reader_peek(struct InitReader *ctx)
{
    if (reader_empty(ctx))
        return nullptr;

    return list_entry(ctx->node, struct Expr, node);
}

static struct Expr *reader_next(struct InitReader *ctx)
{
    struct Expr *expr = reader_peek(ctx);
    ctx->node = ctx->node->next;
    return expr;
}

struct InitWriter {
    struct InitListExpr *init;
    size_t index;
    struct list_head *node;
};

static void writer_init(struct InitWriter *ctx, struct InitListExpr *init)
{
    ctx->init = init;
    ctx->node = init->inits.next;
    ctx->index = 0;
}

static struct Expr *writer_get(struct InitWriter *ctx)
{
    if (list_is_head(ctx->node, &ctx->init->inits))
        return nullptr;

    return list_entry(ctx->node, struct Expr, node);
}

static inline struct Expr *__writer_reserve(struct InitWriter *ctx, struct ASTContext *ast, size_t index)
{
    struct QualType *type = init_expr_typeof(ast, ctx->init, index);
    struct Expr *new = CreateImplicitValueInitExpr(ast, ctx->init->Loc, type);
    list_add_tail(&new->node, &ctx->init->inits);
    return new;
}

static void writer_next(struct InitWriter *ctx, struct ASTContext *ast)
{
    if (list_is_head(ctx->node, &ctx->init->inits)) {
        struct Expr *new = __writer_reserve(ctx, ast, ctx->index);
        ctx->node = &new->node;
    }

    ctx->index++;
    ctx->node = ctx->node->next;
}

static void writer_put(struct InitWriter *ctx, struct ASTContext *ast, struct Expr *new)
{
    struct Expr *old = writer_get(ctx);
    if (old) {
        list_replace_init(&old->node, &new->node);
    } else {
        list_add_tail(&new->node, &ctx->init->inits);
    }

    ctx->node = &new->node;
    writer_next(ctx, ast);
}

static inline void __writer_prev(struct InitWriter *ctx)
{
    assert(ctx->index > 0);
    ctx->index--;
    ctx->node = ctx->node->prev;
}

static void writer_index(struct InitWriter *ctx, struct ASTContext *ast, size_t index)
{
    while (ctx->index < index)
        writer_next(ctx, ast);

    while (ctx->index > index)
        __writer_prev(ctx);
}

static inline struct QualType *InitListSemanticType(struct ASTContext *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx, type);
    if (IsRecordType(canon->base))
        return type_unqual(ctx, type);

    return type;
}

static struct InitListExpr *NewInitListExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type)
{
    LIST_HEAD(inits);
    struct Expr *expr = CreateInitListExpr(ctx, Loc, &inits);
    expr->type = InitListSemanticType(ctx, type);
    return container_of(expr, struct InitListExpr, expr);
}

static struct Expr *CompleteInitListSingle(struct ASTContext *ctx, struct Expr *expr, struct QualType *type)
{
    if (expr->kind == InitListExpr) {
        auto init = container_of(expr, struct InitListExpr, expr);
        return CompleteInitListExpr(ctx, init, type);
    }

    expr = FunctionArrayLValueConversion(ctx, expr);
    return TryImplicitConversion(ctx, expr, type);
}

static void CheckArrayType(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst, bool top);

static void CheckRecordType(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst, bool top);

static struct Expr *CheckImplicitInitList(struct ASTContext *ctx, struct InitReader *src, struct QualType *type);

static struct Expr *CheckSubElementType(struct ASTContext *ctx, struct InitReader *src, struct QualType *type)
{
    struct Expr *expr = reader_peek(src);
    if (expr->kind == InitListExpr) {
        reader_next(src);
        auto init = container_of(expr, struct InitListExpr, expr);
        return CompleteInitListExpr(ctx, init, type);
    }

    struct QualType *canon = type_canonical(ctx, type);
    if (IsScalarType(canon->base)) {
        reader_next(src);
        return CompleteInitListSingle(ctx, expr, type);
    }

    // todo: implement CheckSingleAssignmentConstraints
    if (type_unqual_equals(ctx, expr->type->base, canon->base)) {
        reader_next(src);
        return CompleteInitListSingle(ctx, expr, type);
    }

    return CheckImplicitInitList(ctx, src, type);
}

static void CheckDesignator(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst,
                            struct DesignatedInitExpr *expr, struct Designator *it, bool tail);

static struct InitWriter InitListGetSubobject(struct ASTContext *ctx, struct InitWriter *dst, struct QualType *type)
{
    struct Expr *expr = writer_get(dst);

    struct InitListExpr *init;
    if (expr && expr->kind == InitListExpr) {
        init = container_of(expr, struct InitListExpr, expr);
        writer_next(dst, ctx);
    } else {
        init = NewInitListExpr(ctx, dst->init->Loc, type);
        writer_put(dst, ctx, &init->expr);
    }

    struct InitWriter sub;
    writer_init(&sub, init);
    return sub;
}

static void CheckDirectFieldDesignator(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst,
                                       struct DesignatedInitExpr *expr, struct FieldDesignator *it,
                                       struct FieldDecl *field, bool tail)
{
    struct InitListExpr *init = dst->init;
    struct QualType *canon = type_canonical(ctx, init->type);

    auto record_ty = type_container_of(canon, struct RecordType);
    struct RecordDecl *record = type_record_decl(record_ty);

    size_t index = record->is_union ? 0 : field->index;
    writer_index(dst, ctx, index);

    if (record->is_union) {
        init->field = field;
    }

    if (!list_is_last(&it->node, &expr->designators)) {
        struct Designator *next = list_next_entry(&it->designator, node);
        struct InitWriter sub = InitListGetSubobject(ctx, dst, field->type);
        CheckDesignator(ctx, src, &sub, expr, next, tail | record->is_union);
        return;
    }

    struct Expr *new = CompleteInitListSingle(ctx, expr->init, field->type);
    writer_put(dst, ctx, new);

    if (tail) {
        CheckRecordType(ctx, src, dst, false);
    }
}

static void CheckIndirectFieldDesignator(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst,
                                         struct DesignatedInitExpr *expr, struct FieldDesignator *it,
                                         struct IndirectFieldDecl *indirect, bool tail)
{
    struct InitWriter sub;
    for (size_t i = 0; i < indirect->num_paths - 1; i++) {
        struct FieldDecl *field = indirect->paths[i];
        writer_index(dst, ctx, field->index);
        sub = InitListGetSubobject(ctx, dst, field->type);
        dst = &sub;
    }

    struct FieldDecl *field = indirect->paths[indirect->num_paths - 1];
    CheckDirectFieldDesignator(ctx, src, dst, expr, it, field, tail);
}

static void CheckFieldDesignator(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst,
                                 struct DesignatedInitExpr *expr, struct FieldDesignator *it, bool tail)
{
    struct InitListExpr *init = dst->init;

    struct QualType *canon = type_canonical(ctx, init->type);
    if (!IsRecordType(canon->base)) {
        report_error(ctx->report, it->Loc, "field designator cannot initialize non-record type '%T'", init->type);
        return;
    }

    auto record_ty = type_container_of(canon, struct RecordType);
    struct RecordDecl *record = type_record_decl(record_ty);

    struct ValueDecl *member = record_lookup(record, it->field);
    if (!member) {
        report_error(ctx->report, it->Loc, "field designator '%S' does not refer to any field in type '%T'", it->field,
                     init->type);
        return;
    }

    if (member->kind == FieldDecl) {
        auto field = container_of(member, struct FieldDecl, vdecl);
        CheckDirectFieldDesignator(ctx, src, dst, expr, it, field, tail);
    } else {
        assert(member->kind == IndirectFieldDecl);
        auto indirect = container_of(member, struct IndirectFieldDecl, vdecl);
        CheckIndirectFieldDesignator(ctx, src, dst, expr, it, indirect, tail);
    }
}

static struct QualType *InitListDesignatorArrayInfo(struct ASTContext *ctx, struct InitWriter *dst,
                                                    struct Designator *it, size_t *max)
{
    struct InitListExpr *init = dst->init;

    struct QualType *canon = type_canonical(ctx, init->type);
    if (!IsArrayType(canon->base)) {
        report_error(ctx->report, it->Loc, "array designator cannot initialize non-array type '%T'", init->type);
        return nullptr;
    }

    *max = zu(-1);
    if (IsConstantArrayType(canon->base)) {
        auto arr_ty = type_container_of(canon, struct ConstantArrayType);
        *max = arr_ty->size;
    }

    return GetElementType(ctx, canon);
}

static size_t InitListDesignatorIndex(struct ASTContext *ctx, struct Expr *expr)
{
    struct APInt *ival = EvalIntegerExpr(ctx, expr);
    if (!ival)
        return zu(-1);

    if (mps_sign(ival->value) < 0) {
        report_error(ctx->report, expr->Loc, "array designator value is negative");
        return zu(-1);
    }

    return mps_u64(ival->value);
}

static void CheckArrayDesignatorElement(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst,
                                        struct DesignatedInitExpr *expr, struct Designator *it, struct QualType *elem,
                                        size_t size, bool tail, size_t index)
{
    if (index >= size) {
        report_error(ctx->report, it->Loc, "array designator index exceeds array bounds");
        return;
    }

    writer_index(dst, ctx, index);
    if (!list_is_last(&it->node, &expr->designators)) {
        struct Designator *next = list_next_entry(it, node);
        struct InitWriter sub = InitListGetSubobject(ctx, dst, elem);
        CheckDesignator(ctx, src, &sub, expr, next, tail);
        return;
    }

    struct Expr *new = CompleteInitListSingle(ctx, expr->init, elem);
    writer_put(dst, ctx, new);

    if (tail) {
        CheckArrayType(ctx, src, dst, false);
    }
}

static void CheckArrayRangeDesignatorElements(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst,
                                              struct DesignatedInitExpr *expr, struct Designator *it,
                                              struct QualType *elem, size_t size, bool tail, size_t start, size_t end)
{
    if (end >= size) {
        report_error(ctx->report, it->Loc, "array designator index exceeds array bounds");
        return;
    }

    writer_index(dst, ctx, start);
    if (!list_is_last(&it->node, &expr->designators)) {
        for (size_t i = start; i <= end; i++) {
            expr->init = expr_dup(ctx, expr->init);

            struct Designator *next = list_next_entry(it, node);
            struct InitWriter sub = InitListGetSubobject(ctx, dst, elem);
            CheckDesignator(ctx, src, &sub, expr, next, tail && (i == end));
        }

        return;
    }

    struct Expr *new = CompleteInitListSingle(ctx, expr->init, elem);
    writer_put(dst, ctx, new);

    for (size_t i = start + 1; i <= end; i++) {
        writer_put(dst, ctx, expr_dup(ctx, new));
    }

    if (tail) {
        CheckArrayType(ctx, src, dst, false);
    }
}

static void CheckArrayDesignator(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst,
                                 struct DesignatedInitExpr *expr, struct ArrayDesignator *it, bool tail)
{
    size_t size;
    struct QualType *elem = InitListDesignatorArrayInfo(ctx, dst, &it->designator, &size);
    if (!elem)
        return;

    size_t index = InitListDesignatorIndex(ctx, it->index);
    if (index == zu(-1))
        return;

    CheckArrayDesignatorElement(ctx, src, dst, expr, &it->designator, elem, size, tail, index);
}

static void CheckArrayRangeDesignator(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst,
                                      struct DesignatedInitExpr *expr, struct ArrayRangeDesignator *it, bool tail)
{
    size_t size;
    struct QualType *elem = InitListDesignatorArrayInfo(ctx, dst, &it->designator, &size);
    if (!elem)
        return;

    size_t start = InitListDesignatorIndex(ctx, it->start);
    if (start == zu(-1))
        return;

    size_t end = InitListDesignatorIndex(ctx, it->end);
    if (end == zu(-1))
        return;

    if (start > end) {
        report_error(ctx->report, it->Loc, "array designator range is empty");
        return;
    }

    CheckArrayRangeDesignatorElements(ctx, src, dst, expr, &it->designator, elem, size, tail, start, end);
}

static void CheckDesignator(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst,
                            struct DesignatedInitExpr *expr, struct Designator *it, bool tail)
{
    switch (it->kind) {
    case DesignatorField:
        auto field = container_of(it, struct FieldDesignator, designator);
        CheckFieldDesignator(ctx, src, dst, expr, field, tail);
        break;
    case DesignatorArray:
        auto array = container_of(it, struct ArrayDesignator, designator);
        CheckArrayDesignator(ctx, src, dst, expr, array, tail);
        break;
    case DesignatorArrayRange:
        auto range = container_of(it, struct ArrayRangeDesignator, designator);
        CheckArrayRangeDesignator(ctx, src, dst, expr, range, tail);
        break;
    }
}

static void CheckDesignatedInitializer(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst,
                                       bool tail)
{
    struct Expr *next = reader_next(src);
    auto expr = container_of(next, struct DesignatedInitExpr, expr);
    auto it = list_first_entry(&expr->designators, struct Designator, node);
    CheckDesignator(ctx, src, dst, expr, it, tail);
}

static void CheckArrayType(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst, bool top)
{
    struct InitListExpr *init = dst->init;

    struct QualType *canon = type_canonical(ctx, init->type);
    struct QualType *elem = GetElementType(ctx, canon);

    size_t max = zu(-1);
    if (IsConstantArrayType(canon->base)) {
        auto arr_ty = type_container_of(canon, struct ConstantArrayType);
        max = arr_ty->size;
    }

    while (!reader_empty(src)) {
        struct Expr *next = reader_peek(src);
        if (next->kind == DesignatedInitExpr) {
            if (!top)
                break;

            CheckDesignatedInitializer(ctx, src, dst, true);
            continue;
        }

        if (dst->index >= max)
            break;

        struct Expr *sub = CheckSubElementType(ctx, src, elem);
        writer_put(dst, ctx, sub);
    }

    if (top && IsIncompleteArrayType(canon->base)) {
        size_t count = list_count_nodes(&init->inits);
        auto arr_ty = type_container_of(canon, struct IncompleteArrayType);
        init->type = CreateConstantArrayType(ctx, arr_ty->elem, count, arr_ty->quals);
    }
}

static void CheckUnionType(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst,
                           struct RecordDecl *record, bool top)
{

    struct InitListExpr *init = dst->init;
    init->field = record_indexof(record, 0);

    if (reader_empty(src))
        return;

    struct Expr *next = reader_peek(src);
    if (next->kind == DesignatedInitExpr) {
        if (top)
            CheckDesignatedInitializer(ctx, src, dst, false);

        return;
    }

    struct Expr *sub = CheckSubElementType(ctx, src, init->field->type);
    writer_put(dst, ctx, sub);
}

static void CheckStructType(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst,
                            struct RecordDecl *record, bool top)
{
    while (!reader_empty(src)) {
        struct Expr *next = reader_peek(src);
        if (next->kind == DesignatedInitExpr) {
            if (!top)
                break;

            CheckDesignatedInitializer(ctx, src, dst, true);
            continue;
        }

        if (dst->index >= record->num_fields)
            break;

        struct FieldDecl *field = record_indexof(record, dst->index);
        struct Expr *sub = CheckSubElementType(ctx, src, field->type);

        writer_put(dst, ctx, sub);
    }

    size_t index = dst->index;
    if (index < record->num_fields) {
        writer_index(dst, ctx, record->num_fields);
        writer_index(dst, ctx, index);
    }
}

static void CheckRecordType(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst, bool top)
{
    struct QualType *canon = type_canonical(ctx, dst->init->type);
    auto record_ty = type_container_of(canon, struct RecordType);

    struct RecordDecl *record = type_record_decl(record_ty);
    if (record->is_union) {
        CheckUnionType(ctx, src, dst, record, top);
    } else {
        CheckStructType(ctx, src, dst, record, top);
    }
}

static void CheckScalarType(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst)
{
    struct InitListExpr *init = dst->init;
    if (reader_empty(src))
        return;

    struct Expr *next = reader_peek(src);
    if (next->kind == DesignatedInitExpr) {
        reader_next(src);
        report_error(ctx->report, next->Loc,
                     "initialization of non-aggregate type '%T' with a designated initializer list", init->type);
        return;
    }

    struct Expr *expr = CheckSubElementType(ctx, src, init->type);
    writer_put(dst, ctx, expr);
}

static void CheckListElementTypes(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst, bool top)
{
    struct QualType *canon = type_canonical(ctx, dst->init->type);
    if (IsArrayType(canon->base)) {
        CheckArrayType(ctx, src, dst, top);
    } else if (IsRecordType(canon->base)) {
        CheckRecordType(ctx, src, dst, top);
    } else {
        CheckScalarType(ctx, src, dst);
    }
}

static struct Expr *CheckImplicitInitList(struct ASTContext *ctx, struct InitReader *src, struct QualType *type)
{
    struct Expr *expr = reader_peek(src);
    struct InitListExpr *init = NewInitListExpr(ctx, expr->Loc, type);

    struct InitWriter dst;
    writer_init(&dst, init);

    CheckListElementTypes(ctx, src, &dst, false);
    return &init->expr;
}

struct Expr *CompleteInitListExpr(struct ASTContext *ctx, struct InitListExpr *init, struct QualType *type)
{
    struct InitListExpr *new = NewInitListExpr(ctx, init->Loc, type);

    struct InitReader src;
    reader_init(&src, init);

    struct InitWriter dst;
    writer_init(&dst, new);

    CheckListElementTypes(ctx, &src, &dst, true);

    if (!reader_empty(&src)) {
        struct Expr *expr = reader_next(&src);
        report_warning(ctx->report, expr->Loc, "excess elements in initializer");
    }

    return &new->expr;
}

static inline struct Expr *NewCompoundLiteralExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type,
                                                  struct Expr *expr)
{
    struct CompoundLiteralExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, CompoundLiteralExpr, true, false, false);
    new->type = type;
    assert(expr->kind == InitListExpr);
    new->init = container_of(expr, struct InitListExpr, expr);
    return &new->expr;
}

struct Expr *CreateCompoundLiteralExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type,
                                       struct Expr *expr)
{
    if (IsErrorExpr(expr))
        return NewCompoundLiteralExpr(ctx, Loc, CreateErrorType(ctx), expr);

    auto init = container_of(expr, struct InitListExpr, expr);
    assert(init->kind == InitListExpr);

    struct QualType *canon = type_canonical(ctx, type);
    if (IsVariableArrayType(canon->base)) {
        report_error(ctx->report, Loc, "compound literal cannot be of variable-length array type");
        return CreateRecoveryExpr(ctx, Loc, 1, expr);
    }

    if (IsIncompleteArrayType(canon->base)) {
        struct QualType *elem_ty = GetElementType(ctx, canon);
        type = CreateConstantArrayType(ctx, elem_ty, list_count_nodes(&init->inits), TQ_NONE);
    }

    if (!IsCompleteType(ctx, type->base)) {
        report_error(ctx->report, Loc, "variable has incomplete type '%T'", type);
        return CreateRecoveryExpr(ctx, Loc, 1, expr);
    }

    return NewCompoundLiteralExpr(ctx, Loc, type, &init->expr);
}

static inline struct Expr *NewMemberExpr(struct ASTContext *ctx, struct SrcLoc Loc, bool is_arrow, struct Expr *base,
                                         struct FieldDecl *member, bool is_bitfield, bool is_lvalue, bool is_register,
                                         struct QualType *type)
{
    struct MemberExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, MemberExpr, is_lvalue, is_bitfield, is_register);
    new->base = base;
    new->type = type;
    new->member = member;
    new->is_arrow = is_arrow;
    return &new->expr;
}

struct Expr *CreateMemberExpr(struct ASTContext *ctx, struct SrcLoc Loc, bool is_arrow, struct Expr *base,
                              struct sv member_name)
{
    if (IsErrorExpr(base))
        return NewMemberExpr(ctx, Loc, is_arrow, base, nullptr, false, false, false, CreateErrorType(ctx));

    struct QualType *canon = type_canonical(ctx, base->type);
    if (is_arrow) {
        if (!IsPointerType(canon->base)) {
            report_error(ctx->report, Loc, "member reference type '%T' is not a pointer", base->type);
            return CreateRecoveryExpr(ctx, Loc, 1, base);
        }

        struct QualType *pointee = GetPointeeType(ctx, canon);
        canon = type_canonical(ctx, pointee);
    }

    if (!IsRecordType(canon->base)) {
        report_error(ctx->report, Loc, "member reference base type '%T' is not a structure or union", base->type);
        return CreateRecoveryExpr(ctx, Loc, 1, base);
    }

    auto record_ty = type_container_of(canon, struct RecordType);
    struct RecordDecl *decl = type_record_decl(record_ty);

    if (!decl) {
        report_error(ctx->report, Loc, "incomplete definition of type '%T'", base->type);
        return CreateRecoveryExpr(ctx, Loc, 1, base);
    }

    struct ValueDecl *member = record_lookup(decl, member_name);
    if (!member) {
        report_error(ctx->report, Loc, "no member named '%S' in '%T'", member_name, base->type);
        return CreateRecoveryExpr(ctx, Loc, 1, base);
    }

    struct FieldDecl *field = field_canonical(member);
    struct QualType *base_ty = is_arrow ? GetPointeeType(ctx, base->type) : base->type;
    struct QualType *member_ty = type_mergequal(ctx, field->type, base_ty);

    bool is_lvalue = is_arrow || IsLValueExpr(base);
    bool is_register = !is_arrow && IsRegisterExpr(base);
    return NewMemberExpr(ctx, Loc, is_arrow, base, field, field->bits, is_lvalue, is_register, member_ty);
}

static inline struct Expr *NewVaArgExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *ap,
                                        struct QualType *type)
{
    struct VaArgExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, VaArgExpr, false, false, false);
    new->ap = ap;
    new->type = type;
    return &new->expr;
}

struct Expr *CreateVaArgExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *ap, struct QualType *ResultTy)
{
    if (IsErrorExpr(ap))
        return NewVaArgExpr(ctx, Loc, ap, CreateErrorType(ctx));

    ap = FunctionArrayConversion(ctx, ap);
    return NewVaArgExpr(ctx, Loc, ap, ResultTy);
}

static inline struct Expr *NewCastExpr(struct ASTContext *ctx, struct SrcLoc Loc, enum ExprClass expr_kind,
                                       enum CastKind kind, struct Expr *Sub, bool is_lvalue, struct QualType *type)
{
    struct CastExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, expr_kind, is_lvalue, false, false);
    new->type = type;
    new->Sub = Sub;
    new->cast_kind = kind;
    return &new->expr;
}

struct Expr *CreateCastExpr(struct ASTContext *ctx, struct SrcLoc Loc, enum CastKind kind, struct QualType *type,
                            struct Expr *Sub)
{
    if (IsErrorExpr(Sub))
        return NewCastExpr(ctx, Loc, CStyleCastExpr, kind, Sub, false, CreateErrorType(ctx));

    Sub = FunctionArrayLValueConversion(ctx, Sub);
    return NewCastExpr(ctx, Loc, CStyleCastExpr, kind, Sub, false, type);
}

static inline struct Expr *NewImplicitCastExpr(struct ASTContext *ctx, struct SrcLoc Loc, enum CastKind kind,
                                               struct QualType *type, struct Expr *Sub, bool is_lvalue)
{
    struct CastExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, ImplicitCastExpr, is_lvalue, false, false);
    new->type = type;
    new->Sub = Sub;
    new->cast_kind = kind;
    return &new->expr;
}

struct Expr *CreateImplicitCastExpr(struct ASTContext *ctx, enum CastKind kind, struct QualType *type, struct Expr *Sub)
{
    if (IsErrorExpr(Sub))
        return NewImplicitCastExpr(ctx, Sub->Loc, kind, CreateErrorType(ctx), Sub, false);

    if (kind == CE_LValueToRValue) {
        assert(IsLValueExpr(Sub));
        return NewImplicitCastExpr(ctx, Sub->Loc, kind, type, Sub, false);
    } else if (kind == CE_ArrayToPointerDecay || kind == CE_FunctionToPointerDecay) {
        return NewImplicitCastExpr(ctx, Sub->Loc, kind, type, Sub, false);
    } else {
        return NewImplicitCastExpr(ctx, Sub->Loc, kind, type, Sub, IsLValueExpr(Sub));
    }
}

static inline struct Expr *NewArraySubscriptExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *LHS,
                                                 struct Expr *RHS, bool is_register, struct QualType *type)
{
    struct ArraySubscriptExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, ArraySubscriptExpr, true, false, is_register);
    new->LHS = LHS;
    new->RHS = RHS;
    new->type = type;
    return &new->expr;
}

static inline bool CheckSubscriptType(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *pointee)
{
    struct QualType *canon = type_canonical(ctx, pointee);
    if (IsVoidType(canon->base)) {
        report_warning(ctx->report, Loc, "subscript of a pointer to void is a GNU extension");
        return true;
    }

    if (IsFunctionProtoType(canon->base)) {
        report_error(ctx->report, Loc, "subscript of pointer to function type '%T'", pointee);
        return false;
    }

    if (!IsCompleteType(ctx, canon->base)) {
        report_error(ctx->report, Loc, "subscript of pointer to incomplete type '%T'", pointee);
        return false;
    }

    return true;
}

struct Expr *CreateArraySubscriptExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *LHS, struct Expr *RHS)
{
    if (IsErrorExpr(LHS) || IsErrorExpr(RHS))
        goto panic;

    bool is_lhs_register = IsRegisterExpr(LHS) && IsArrayExpr(ctx, LHS);
    bool is_rhs_register = IsRegisterExpr(RHS) && IsArrayExpr(ctx, RHS);

    LHS = FunctionArrayLValueConversion(ctx, LHS);
    RHS = FunctionArrayLValueConversion(ctx, RHS);

    if (IsPointerExpr(ctx, LHS) && IsIntegerExpr(ctx, RHS)) {
        struct QualType *pointee = GetPointeeType(ctx, LHS->type);
        if (!CheckSubscriptType(ctx, Loc, pointee))
            goto panic;

        return NewArraySubscriptExpr(ctx, Loc, LHS, RHS, is_lhs_register, pointee);
    }

    if (IsPointerExpr(ctx, RHS) && IsIntegerExpr(ctx, LHS)) {
        struct QualType *pointee = GetPointeeType(ctx, RHS->type);
        if (!CheckSubscriptType(ctx, Loc, pointee))
            goto panic;

        return NewArraySubscriptExpr(ctx, Loc, LHS, RHS, is_rhs_register, pointee);
    }

    report_error(ctx->report, Loc, "subscripted value is not an array, pointer, or vector");

panic:
    return NewArraySubscriptExpr(ctx, Loc, LHS, RHS, false, CreateErrorType(ctx));
}

static inline struct Expr *NewCallExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                       struct list_head *args, struct QualType *type)
{
    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, CallExpr, false, false, false);
    new->type = type;
    new->callee = callee;
    list_cut_before(&new->args, args, args);
    return &new->expr;
}

struct Expr *CreateCallExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee, struct list_head *args)
{
    if (IsErrorExpr(callee))
        return NewCallExpr(ctx, Loc, callee, args, CreateErrorType(ctx));

    struct QualType *canon = type_canonical(ctx, callee->type);
    if (IsPointerType(canon->base)) {
        canon = GetPointeeType(ctx, canon);
        canon = type_canonical(ctx, canon);
    }

    auto proto_ty = type_container_of(canon, struct FunctionProtoType);
    if (proto_ty->kind != FunctionProto) {
        report_error(ctx->report, callee->Loc, "called object type '%T' is not a function or function pointer",
                     callee->type);
        return CreateRecoveryExpr(ctx, Loc, 1, callee);
    }

    size_t num_args = list_count_nodes(args);
    size_t num_params = proto_ty->num_params;

    if (!proto_ty->is_vararg) {
        if (num_args < num_params) {
            report_error(ctx->report, Loc, "too few arguments to function call, expected %zu, have %zu", num_params,
                         num_args);
            return CreateRecoveryExpr(ctx, Loc, 0);
        } else if (num_args > num_params) {
            report_error(ctx->report, Loc, "too many arguments to function call, expected %zu, have %zu", num_params,
                         num_args);
            return CreateRecoveryExpr(ctx, Loc, 0);
        }
    } else if (num_args < num_params) {
        report_error(ctx->report, Loc, "Too few arguments to function call, expected at least %zu, have %zu",
                     num_params, num_args);
        return CreateRecoveryExpr(ctx, Loc, 0);
    }

    LIST_HEAD(casted);

    size_t i = 0;
    struct QualType *param = nullptr;

    struct Expr *it, *next;
    list_for_each_entry_safe (it, next, args, node) {
        struct Expr *decayed = FunctionArrayConversion(ctx, it);

        bool is_vaarg = (i++ >= num_params);
        if (!is_vaarg) {
            param = proto_next(ctx, param, proto_ty);
            if (IsExprDiscardsQualifiers(ctx, param, decayed->type)) {
                report_warning(ctx->report, decayed->Loc, "passing '%T' to parameter of type '%T' discards qualifiers",
                               decayed->type, param);
            }

            decayed = TryImplicitConversion(ctx, decayed, param);
        } else {
            struct QualType *promoted = UsualUnaryConversions(ctx, decayed->type);
            if (IsBuiltinClass(promoted->base, Float)) {
                promoted = GetDoubleType(ctx);
            }
            decayed = TryImplicitConversion(ctx, decayed, promoted);
        }

        list_add_tail(&decayed->node, &casted);
    }

    return NewCallExpr(ctx, Loc, callee, &casted, proto_ty->return_ty);
}

struct FunctionDecl *call_function_definition(struct CallExpr *expr)
{
    if (expr->callee->kind != DeclRefExpr)
        return nullptr;

    auto deref = container_of(expr->callee, struct DeclRefExpr, expr);
    if (deref->decl->kind != FunctionDecl)
        return nullptr;

    auto fn_decl = container_of(deref->decl, struct FunctionDecl, decl);
    struct Redecl *redecl = redecl_definition(&fn_decl->redecl);

    return container_of(redecl, struct FunctionDecl, redecl);
}

static inline struct Expr *NewUnaryExprOrTypeTraitExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *SubExpr,
                                                       struct QualType *SubType, bool is_sizeof, struct QualType *type)
{
    struct UnaryExprOrTypeTraitExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, UnaryExprOrTypeTraitExpr, false, false, false);
    new->is_sizeof = is_sizeof;
    new->SubExpr = SubExpr;
    new->SubType = SubType;
    new->type = type;
    return &new->expr;
}

struct Expr *CreateUnaryExprOrTypeTraitExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *SubExpr,
                                            struct QualType *SubType, bool is_sizeof)
{
    if (SubExpr && IsErrorExpr(SubExpr))
        return NewUnaryExprOrTypeTraitExpr(ctx, Loc, SubExpr, SubType, is_sizeof, CreateErrorType(ctx));

    const char *keyword = is_sizeof ? "sizeof" : "alignof";
    struct QualType *type = SubType ? SubType : SubExpr->type;

    struct QualType *canon = type_canonical(ctx, type);
    if (IsVoidType(canon->base)) {
        report_warning(ctx->report, Loc, "invalid application of '%s' to a void type", keyword);
    } else if (IsFunctionProtoType(canon->base)) {
        report_warning(ctx->report, Loc, "invalid application of '%s' to a function type", keyword);
    } else if (!is_sizeof && IsIncompleteArrayType(canon->base)) {
        report_warning(ctx->report, Loc, "'%s' on an incomplete array type is a C2y extension", keyword);
    } else if (!IsCompleteType(ctx, type->base)) {
        report_error(ctx->report, Loc, "invalid application of '%s' to an incomplete type '%T'", keyword, type);
        return CreateRecoveryExpr(ctx, Loc, SubExpr ? 1 : 0, SubExpr);
    }

    if (SubExpr != nullptr) {
        if (IsBitfieldExpr(SubExpr)) {
            report_error(ctx->report, Loc, "invalid application of '%s' to bit-field", keyword);
            return CreateRecoveryExpr(ctx, Loc, SubExpr ? 1 : 0, SubExpr);
        }

        if (!is_sizeof) {
            report_warning(ctx->report, Loc, "'alignof' applied to an expression is a GNU extension");
        }
    }

    return NewUnaryExprOrTypeTraitExpr(ctx, Loc, SubExpr, SubType, is_sizeof, GetSizeType(ctx));
}

struct OffsetOfNode *CreateOffsetOfNode(struct ASTContext *ctx, struct Expr *index, struct FieldDecl *field)
{
    struct OffsetOfNode *new = arena_bump(&ctx->arena, sizeof *new);
    new->index = index;
    new->field = field;
    INIT_LIST_HEAD(&new->node);
    return new;
}

struct Expr *CreateOffsetOfExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *base,
                                struct list_head *nodes)
{
    struct OffsetOfExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, OffsetOfExpr, false, false, false);
    new->base = base;
    new->type = GetSizeType(ctx);
    list_cut_before(&new->nodes, nodes, nodes);
    return &new->expr;
}

static inline void InitAPValue(struct APValue *value, enum APValueKind kind)
{
    value->kind = kind;
}

static struct APValue *apint_u64(struct ASTContext *ctx, struct Type *type, u64 value);
static struct APValue *APValue_Zero(struct ASTContext *ctx, struct Type *type);
static struct APValue *eval_init_record(struct ASTContext *ctx, struct InitListExpr *init, struct RecordType *type);
static struct APValue *eval_unary_expr_or_type_trait(struct ASTContext *ctx, struct UnaryExprOrTypeTraitExpr *expr);
static struct APValue *eval_unary_expr(struct ASTContext *ctx, struct UnaryExpr *expr);
static struct APValue *eval_binary_expr(struct ASTContext *ctx, struct BinaryExpr *expr);
static struct APValue *eval_conditional_expr(struct ASTContext *ctx, struct ConditionalExpr *expr);
static struct APValue *eval_decl_ref_expr(struct ASTContext *ctx, struct DeclRefExpr *expr);
static struct APValue *eval_cast_expr(struct ASTContext *ctx, struct CastExpr *expr);
static struct APValue *eval_call_expr(struct ASTContext *ctx, struct CallExpr *expr);
static struct APValue *eval_offsetof_expr(struct ASTContext *ctx, struct OffsetOfExpr *expr);

struct APValue *CreateAPInvalid(struct ASTContext *ctx)
{
    struct APValue *new = arena_bump(&ctx->arena, sizeof(struct APValue));
    new->kind = APV_Invalid;
    return new;
}

struct APValue *EvalExpr(struct ASTContext *ctx, struct Expr *expr)
{
    struct Expr *base = expr_unsugar(expr);
    switch (base->kind) {
    case NullptrLiteralExpr:
        return apint_u64(ctx, GetUIntPtrType(ctx)->base, 0);

    case IntegerLiteral: {
        auto expr = container_of(base, struct IntegerLiteral, expr);
        return CreateAPInt(ctx, expr->val);
    }

    case BoolLiteralExpr: {
        auto expr = container_of(base, struct BoolLiteral, expr);
        return apint_u64(ctx, expr->type->base, expr->val);
    }

    case CharacterLiteral: {
        auto expr = container_of(base, struct CharacterLiteral, expr);
        return apint_u64(ctx, expr->type->base, expr->val);
    }

    case FloatingLiteral: {
        auto expr = container_of(base, struct FloatingLiteral, expr);
        return CreateAPFloat(ctx, expr->val);
    }

    case StringLiteral:
    case PredefinedExpr: {
        auto expr = container_of(base, struct StringLiteral, expr);

        struct APValue *result = CreateAPArray(ctx);
        auto arr = container_of(result, struct APArray, base);

        struct sv str = expr->val;
        for (size_t i = 0; i < str.size; i++) {
            struct APValue *elem = apint_u64(ctx, GetCharType(ctx)->base, str.data[i]);
            list_add_tail(&elem->node, &arr->elems);
        }

        struct APValue *elem = apint_u64(ctx, GetCharType(ctx)->base, 0);
        list_add_tail(&elem->node, &arr->elems);

        return result;
    }

    case ImplicitValueInitExpr:
        return APValue_Zero(ctx, base->type->base);

    case InitListExpr: {
        auto expr = container_of(base, struct InitListExpr, expr);

        struct QualType *canon = type_canonical(ctx, expr->type);
        if (IsRecordType(canon->base)) {
            auto record_ty = type_container_of(canon, struct RecordType);
            return eval_init_record(ctx, expr, record_ty);
        }

        if (IsConstantArrayType(canon->base)) {
            struct APValue *new = CreateAPArray(ctx);
            auto arr = container_of(new, struct APArray, base);

            struct Expr *it;
            list_for_each_entry (it, &expr->inits, node) {
                struct APValue *value = EvalExpr(ctx, it);
                list_add_tail(&value->node, &arr->elems);
            }

            return new;
        }

        unreachable();
    }

    case CompoundLiteralExpr: {
        auto expr = container_of(base, struct CompoundLiteralExpr, expr);
        return EvalExpr(ctx, &expr->init->expr);
    }

    case UnaryExpr: {
        auto expr = container_of(base, struct UnaryExpr, expr);
        return eval_unary_expr(ctx, expr);
    }

    case BinaryExpr: {
        auto expr = container_of(base, struct BinaryExpr, expr);
        return eval_binary_expr(ctx, expr);
    }

    case ConditionalExpr:
    case BinaryConditionalExpr: {
        auto expr = container_of(base, struct ConditionalExpr, expr);
        return eval_conditional_expr(ctx, expr);
    }

    case ImplicitCastExpr:
    case CStyleCastExpr: {
        auto expr = container_of(base, struct CastExpr, expr);
        return eval_cast_expr(ctx, expr);
    }

    case DeclRefExpr: {
        auto expr = container_of(base, struct DeclRefExpr, expr);
        return eval_decl_ref_expr(ctx, expr);
    }

    case CallExpr: {
        auto expr = container_of(base, struct CallExpr, expr);
        return eval_call_expr(ctx, expr);
    }

    case UnaryExprOrTypeTraitExpr: {
        auto expr = container_of(base, struct UnaryExprOrTypeTraitExpr, expr);
        return eval_unary_expr_or_type_trait(ctx, expr);
    }

    case OffsetOfExpr: {
        auto expr = container_of(base, struct OffsetOfExpr, expr);
        return eval_offsetof_expr(ctx, expr);
    }

    default:
        return CreateAPInvalid(ctx);
    }
}

struct APValue *CreateAPInt(struct ASTContext *ctx, struct mps value)
{
    struct APInt *new = arena_bump(&ctx->arena, sizeof(struct APInt));
    InitAPValue(&new->base, APV_Int);
    new->value = value;
    return &new->base;
}

struct APInt *EvalIntegerExpr(struct ASTContext *ctx, struct Expr *expr)
{
    struct APValue *val = EvalExpr(ctx, expr);

    if (IsAPInvalid(val) || IsAPLValue(val)) {
        report_error(ctx->report, expr->Loc, "expression is not an integer constant expression");
        return nullptr;
    }

    if (!IsAPInt(val)) {
        report_error(ctx->report, expr->Loc, "integer constant expression must have integer type, not '%T'",
                     expr->type);
        return nullptr;
    }

    return container_of(val, struct APInt, base);
}

bool IntegerValueEquals(struct APInt *a, struct APInt *b)
{
    if (mps_sign(a->value) != mps_sign(b->value))
        return false;

    struct mps lhs = mps_resize(a->value, 128);
    struct mps rhs = mps_resize(b->value, 128);
    return !mpi_ucmp(lhs.base, rhs.base);
}

static inline struct APValue *apint_u64(struct ASTContext *ctx, struct Type *type, u64 value)
{
    struct Type *canon = type_desugar(type);
    struct mpi bits = mpi_new(0, value, type_bitsof(ctx, canon));
    return CreateAPInt(ctx, mps_new(bits, IsSignedIntegerOrEnumerationType(ctx, canon)));
}

struct APValue *CreateAPFloat(struct ASTContext *ctx, f64 val)
{
    struct APFloat *new = arena_bump(&ctx->arena, sizeof(struct APFloat));
    InitAPValue(&new->base, APV_Float);
    new->val = val;
    return &new->base;
}

struct APValue *CreateAPString(struct ASTContext *ctx, struct sv val)
{
    struct APString *new = arena_bump(&ctx->arena, sizeof *new);
    InitAPValue(&new->base, APV_String);
    new->val = val;
    return &new->base;
}

struct APValue *CreateAPArray(struct ASTContext *ctx)
{
    struct APArray *new = arena_bump(&ctx->arena, sizeof(struct APArray));
    InitAPValue(&new->base, APV_Array);
    INIT_LIST_HEAD(&new->elems);
    return &new->base;
}

struct APValue *CreateAPStruct(struct ASTContext *ctx)
{
    struct APStruct *new = arena_bump(&ctx->arena, sizeof(struct APStruct));
    InitAPValue(&new->base, APV_Struct);
    INIT_LIST_HEAD(&new->fields);
    return &new->base;
}

struct APValue *CreateAPUnion(struct ASTContext *ctx, struct FieldDecl *field, struct APValue *value)
{
    struct APUnion *new = arena_bump(&ctx->arena, sizeof *new);
    InitAPValue(&new->base, APV_Union);
    new->field = field;
    new->value = value;
    return &new->base;
}

struct APValue *CreateAPLValue(struct ASTContext *ctx, struct ValueDecl *symbol)
{
    struct APLValue *new = arena_bump(&ctx->arena, sizeof(struct APLValue));
    InitAPValue(&new->base, APV_LValue);
    new->symbol = symbol;
    return &new->base;
}

bool IsAPZero(struct APValue *base)
{
    switch (base->kind) {
    case APV_Int: {
        auto value = container_of(base, struct APInt, base);
        return !mps_sign(value->value);
    }

    case APV_Float: {
        auto value = container_of(base, struct APFloat, base);
        return value->val == 0;
    }

    case APV_Array: {
        auto value = container_of(base, struct APArray, base);

        struct APValue *it;
        list_for_each_entry (it, &value->elems, node) {
            if (!IsAPZero(it))
                return false;
        }

        return true;
    }

    case APV_Struct: {
        auto value = container_of(base, struct APStruct, base);

        struct APValue *it;
        list_for_each_entry (it, &value->fields, node) {
            if (!IsAPZero(it))
                return false;
        }

        return true;
    }

    case APV_Union: {
        auto value = container_of(base, struct APUnion, base);
        return !value->field || IsAPZero(value->value);
    }

    default:
        return false;
    }
}

bool IsAPConst(struct APValue *base)
{
    switch (base->kind) {
    case APV_Int:
    case APV_Float:
    case APV_String:
        return true;

    case APV_Array: {
        auto value = container_of(base, struct APArray, base);

        struct APValue *it;
        list_for_each_entry (it, &value->elems, node) {
            if (!IsAPConst(it))
                return false;
        }

        return true;
    }

    case APV_Struct: {
        auto value = container_of(base, struct APStruct, base);

        struct APValue *it;
        list_for_each_entry (it, &value->fields, node) {
            if (!IsAPConst(it))
                return false;
        }

        return true;
    }

    case APV_Union: {
        auto value = container_of(base, struct APUnion, base);
        return !value->field || IsAPConst(value->value);
    }

    default:
        return false;
    }
}

static struct APValue *APValue_Zero(struct ASTContext *ctx, struct Type *type)
{
    struct Type *canon = type_desugar(type);

    if (IsPointerType(canon))
        return apint_u64(ctx, GetUIntPtrType(ctx)->base, 0);

    if (IsIntegerType(canon))
        return apint_u64(ctx, canon, 0);

    if (IsFloatingType(canon))
        return CreateAPFloat(ctx, 0);

    if (IsArrayType(canon)) {
        auto arr_ty = container_of(canon, struct ConstantArrayType, type);

        struct APValue *val = CreateAPArray(ctx);
        auto arr = container_of(val, struct APArray, base);

        for (size_t i = 0; i < arr_ty->size; i++) {
            struct APValue *elem = APValue_Zero(ctx, arr_ty->elem->base);
            list_add_tail(&elem->node, &arr->elems);
        }

        return val;
    }

    if (IsRecordType(canon)) {
        auto record_ty = container_of(canon, struct RecordType, type);
        struct RecordDecl *record = type_record_decl(record_ty);

        if (record->is_union) {
            struct ValueDecl *it = nullptr;
            while ((it = record_next(it, record))) {
                if (it->kind == FieldDecl) {
                    auto field = container_of(it, struct FieldDecl, vdecl);
                    return CreateAPUnion(ctx, field, APValue_Zero(ctx, field->type->base));
                }
            }
        } else {
            struct APValue *result = CreateAPStruct(ctx);
            auto v_struct = container_of(result, struct APStruct, base);

            struct ValueDecl *it = nullptr;
            while ((it = record_next(it, record))) {
                if (it->kind == FieldDecl) {
                    auto field = container_of(it, struct FieldDecl, vdecl);
                    struct APValue *field_v = APValue_Zero(ctx, field->type->base);
                    list_add_tail(&field_v->node, &v_struct->fields);
                }
            }

            return result;
        }
    }

    unreachable();
}

static void record_set_path(struct ASTContext *ctx, struct APValue *record, struct FieldDecl **paths, size_t num_paths,
                            struct APValue *value)
{
    for (size_t i = 0; i < num_paths; i++) {
        struct FieldDecl *head = paths[i];
        bool end = (i == num_paths - 1);

        if (IsAPStruct(record)) {
            auto struct_v = container_of(record, struct APStruct, base);

            auto it = list_first_entry(&struct_v->fields, struct APValue, node);
            for (size_t j = 0; j < head->index; j++) {
                it = list_next_entry(it, node);
            }

            if (end) {
                list_replace_init(&it->node, &value->node);
                return;
            }

            record = it;
        } else {
            auto union_v = container_of(record, struct APUnion, base);
            if (end) {
                union_v->field = head;
                union_v->value = value;
                return;
            }

            if (union_v->field != head) {
                union_v->field = head;
                union_v->value = APValue_Zero(ctx, head->type->base);
            }

            record = union_v->value;
        }
    }
}

static struct APValue *eval_init_record(struct ASTContext *ctx, struct InitListExpr *init, struct RecordType *type)
{
    struct RecordDecl *record = type_record_decl(type);
    struct APValue *result = APValue_Zero(ctx, init->type->base);

    if (record->is_union) {
        auto it = list_first_entry_or_null(&init->inits, struct Expr, node);
        if (it && it->kind != ImplicitValueInitExpr) {
            struct APValue *v = EvalExpr(ctx, it);
            record_set_path(ctx, result, &init->field, 1, v);
        }

        return result;
    } else {
        struct Expr *it;
        struct ValueDecl *field = nullptr;

        list_for_each_entry (it, &init->inits, node) {
            while ((field = record_next(field, record))) {
                if (field->kind == FieldDecl)
                    break;
            }

            if (!field)
                break;

            if (it->kind == ImplicitValueInitExpr)
                continue;

            struct APValue *v = EvalExpr(ctx, it);
            if (field->kind == FieldDecl) {
                auto decl = container_of(field, struct FieldDecl, vdecl);
                record_set_path(ctx, result, &decl, 1, v);
            } else {
                assert(field->kind == IndirectFieldDecl);
                auto idecl = container_of(field, struct IndirectFieldDecl, vdecl);
                record_set_path(ctx, result, idecl->paths, idecl->num_paths, v);
            }
        }

        return result;
    }
}

static struct APValue *eval_unary_expr_or_type_trait(struct ASTContext *ctx, struct UnaryExprOrTypeTraitExpr *expr)
{
    struct QualType *type = expr->SubType ? expr->SubType : expr->SubExpr->type;
    size_t value = expr->is_sizeof ? type_sizeof(ctx, type->base) : type_alignof(ctx, type->base);
    return apint_u64(ctx, GetSizeType(ctx)->base, value);
}

static struct APValue *eval_unary_expr(struct ASTContext *ctx, struct UnaryExpr *expr)
{
    if (expr->opcode == UE_AddrOf) {
        struct Expr *sub = expr_unsugar(expr->Sub);
        if (sub->kind != DeclRefExpr)
            return CreateAPInvalid(ctx);

        auto ref = container_of(sub, struct DeclRefExpr, expr);
        if (IsLocalStorage(ref->decl))
            return CreateAPInvalid(ctx);

        return CreateAPLValue(ctx, ref->decl);
    }

    struct APValue *val = EvalExpr(ctx, expr->Sub);
    if (IsAPFloat(val)) {
        auto fval = container_of(val, struct APFloat, base);
        switch (expr->opcode) {
        case UE_Plus:
            return CreateAPFloat(ctx, fval->val);
        case UE_Minus:
            return CreateAPFloat(ctx, -fval->val);
        case UE_LNot:
            return apint_u64(ctx, expr->type->base, fval->val == 0);
        default:
            return CreateAPInvalid(ctx);
        }
    }

    if (IsAPInt(val)) {
        auto ival = container_of(val, struct APInt, base);
        switch (expr->opcode) {
        case UE_Plus:
            return CreateAPInt(ctx, ival->value);
        case UE_Minus:
            return CreateAPInt(ctx, mps_neg(ival->value));
        case UE_Not:
            return CreateAPInt(ctx, mps_not(ival->value));
        case UE_LNot:
            return apint_u64(ctx, expr->type->base, !mps_sign(ival->value));
        default:
            return CreateAPInvalid(ctx);
        }
    }

    return CreateAPInvalid(ctx);
}

static struct APValue *eval_binary_expr(struct ASTContext *ctx, struct BinaryExpr *expr)
{
    struct APValue *LHS = EvalExpr(ctx, expr->LHS);
    struct APValue *RHS = EvalExpr(ctx, expr->RHS);

    if (IsAPInvalid(LHS) || IsAPInvalid(RHS))
        return CreateAPInvalid(ctx);

    if (IsAPLValue(LHS) || IsAPLValue(RHS)) {
        if (expr->opcode == BE_Comma)
            return RHS;

        return CreateAPInvalid(ctx);
    }

    if (IsAPFloat(LHS) || IsAPFloat(RHS)) {
        double fLHS, fRHS;
        if (IsAPFloat(LHS)) {
            auto fval = container_of(LHS, struct APFloat, base);
            fLHS = fval->val;
        } else {
            auto ival = container_of(LHS, struct APInt, base);
            fLHS = mps_i64(ival->value);
        }

        if (IsAPFloat(RHS)) {
            auto fval = container_of(RHS, struct APFloat, base);
            fRHS = fval->val;
        } else {
            auto ival = container_of(RHS, struct APInt, base);
            fRHS = mps_i64(ival->value);
        }

        switch (expr->opcode) {
        case BE_Mul:
            return CreateAPFloat(ctx, fLHS * fRHS);
        case BE_Div:
            return CreateAPFloat(ctx, fLHS / fRHS);
        case BE_Add:
            return CreateAPFloat(ctx, fLHS + fRHS);
        case BE_Sub:
            return CreateAPFloat(ctx, fLHS - fRHS);
        case BE_LT:
            return apint_u64(ctx, expr->type->base, fLHS < fRHS);
        case BE_GT:
            return apint_u64(ctx, expr->type->base, fLHS > fRHS);
        case BE_LE:
            return apint_u64(ctx, expr->type->base, fLHS <= fRHS);
        case BE_GE:
            return apint_u64(ctx, expr->type->base, fLHS >= fRHS);
        case BE_EQ:
            return apint_u64(ctx, expr->type->base, fLHS == fRHS);
        case BE_NE:
            return apint_u64(ctx, expr->type->base, fLHS != fRHS);
        case BE_Comma:
            return RHS;
        default:
            unreachable();
        }
    }

    if (IsAPInt(LHS) || IsAPInt(RHS)) {
        auto iLHS = container_of(LHS, struct APInt, base);
        auto iRHS = container_of(RHS, struct APInt, base);

        struct mps lhs = apint_cast(ctx, iLHS->value, expr->LHS->type->base);
        struct mps rhs = apint_cast(ctx, iRHS->value, expr->RHS->type->base);

        switch (expr->opcode) {
        case BE_Mul:
            return CreateAPInt(ctx, mps_mul(lhs, rhs));
        case BE_Div:
            return CreateAPInt(ctx, mps_div(lhs, rhs));
        case BE_Rem:
            return CreateAPInt(ctx, mps_rem(lhs, rhs));
        case BE_Add:
            return CreateAPInt(ctx, mps_add(lhs, rhs));
        case BE_Sub:
            return CreateAPInt(ctx, mps_sub(lhs, rhs));
        case BE_Shl:
            return CreateAPInt(ctx, mps_shl(lhs, rhs));
        case BE_Shr:
            return CreateAPInt(ctx, mps_shr(lhs, rhs));
        case BE_LT:
            return apint_u64(ctx, expr->type->base, mps_cmp(lhs, rhs) < 0);
        case BE_GT:
            return apint_u64(ctx, expr->type->base, mps_cmp(lhs, rhs) > 0);
        case BE_LE:
            return apint_u64(ctx, expr->type->base, mps_cmp(lhs, rhs) <= 0);
        case BE_GE:
            return apint_u64(ctx, expr->type->base, mps_cmp(lhs, rhs) >= 0);
        case BE_EQ:
            return apint_u64(ctx, expr->type->base, mps_cmp(lhs, rhs) == 0);
        case BE_NE:
            return apint_u64(ctx, expr->type->base, mps_cmp(lhs, rhs) != 0);
        case BE_And:
            return CreateAPInt(ctx, mps_and(lhs, rhs));
        case BE_Xor:
            return CreateAPInt(ctx, mps_xor(lhs, rhs));
        case BE_Or:
            return CreateAPInt(ctx, mps_or(lhs, rhs));
        case BE_LAnd:
            return apint_u64(ctx, expr->type->base, mps_sign(lhs) && mps_sign(rhs));
        case BE_LOr:
            return apint_u64(ctx, expr->type->base, mps_sign(lhs) || mps_sign(rhs));
        case BE_Comma:
            return RHS;
        default:
            unreachable();
        }
    }

    unreachable();
}

static struct APValue *eval_conditional_expr(struct ASTContext *ctx, struct ConditionalExpr *expr)
{
    struct APValue *cond = EvalExpr(ctx, expr->Cond);

    if (IsAPInvalid(cond) || IsAPLValue(cond))
        return CreateAPInvalid(ctx);

    bool b_true;
    if (IsAPInt(cond)) {
        auto ival = container_of(cond, struct APInt, base);
        b_true = mps_sign(ival->value);
    } else {
        auto fval = container_of(cond, struct APFloat, base);
        b_true = (fval->val != 0);
    }

    if (b_true) {
        return EvalExpr(ctx, expr->LHS);
    } else {
        return EvalExpr(ctx, expr->RHS);
    }
}

static struct APValue *eval_decl_ref_expr(struct ASTContext *ctx, struct DeclRefExpr *expr)
{
    struct ValueDecl *decl = expr->decl;
    if (decl->kind == VarDecl) {
        auto var = container_of(decl, struct VarDecl, vdecl);
        return var->value ? var->value : CreateAPInvalid(ctx);
    }

    if (decl->kind == FunctionDecl) {
        auto func = container_of(decl, struct FunctionDecl, vdecl);
        return CreateAPLValue(ctx, &func->vdecl);
    }

    if (decl->kind == EnumConstantDecl) {
        auto enum_const = container_of(decl, struct EnumConstantDecl, decl);
        return &enum_const->value->base;
    }

    return CreateAPInvalid(ctx);
}

static struct APValue *eval_call_expr(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (expr->callee->kind != DeclRefExpr)
        return CreateAPInvalid(ctx);

    auto ref = container_of(expr->callee, struct DeclRefExpr, expr);
    if (ref->decl->kind != FunctionDecl)
        return CreateAPInvalid(ctx);

    auto fn = container_of(ref->decl, struct FunctionDecl, decl);
    if (!sv_strcmp(fn->symbol, sv("__builtin_bswap32")) || !sv_strcmp(fn->symbol, sv("__builtin_bswap64"))) {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct APValue *value = EvalExpr(ctx, arg);
        if (!IsAPInt(value))
            return CreateAPInvalid(ctx);

        auto ival = container_of(value, struct APInt, base);
        struct mps result = mps_new(mpi_bswap(ival->value.base), false);
        return CreateAPInt(ctx, result);
    }

    return CreateAPInvalid(ctx);
}

static struct APValue *eval_cast_expr(struct ASTContext *ctx, struct CastExpr *expr)
{
    struct APValue *val = EvalExpr(ctx, expr->Sub);
    if (IsAPInvalid(val) || IsAPLValue(val))
        return val;

    switch (expr->cast_kind) {
    case CE_NoOp:
    case CE_LValueToRValue:
    case CE_FunctionToPointerDecay:
        return val;

    case CE_ToVoid:
        return CreateAPInvalid(ctx);

    case CE_BitCast:
    case CE_IntegralToPointer:
    case CE_NullToPointer:
    case CE_IntegralCast:
    case CE_PointerToIntegral: {
        if (!IsAPInt(val))
            return CreateAPInvalid(ctx);

        auto ival = container_of(val, struct APInt, base);
        struct mps value = apint_cast(ctx, ival->value, expr->type->base);
        return CreateAPInt(ctx, value);
    }

    case CE_IntegralToBoolean: {
        if (!IsAPInt(val))
            return CreateAPInvalid(ctx);

        auto ival = container_of(val, struct APInt, base);
        return apint_u64(ctx, expr->type->base, mps_sign(ival->value));
    }

    case CE_IntegralToFloating: {
        if (!IsAPInt(val))
            return CreateAPInvalid(ctx);

        auto ival = container_of(val, struct APInt, base);
        return CreateAPFloat(ctx, mps_i64(ival->value));
    }

    case CE_FloatingCast: {
        if (!IsAPFloat(val))
            return CreateAPInvalid(ctx);

        auto fval = container_of(val, struct APFloat, base);
        return CreateAPFloat(ctx, fval->val);
    }

    case CE_FloatingToIntegral: {
        if (!IsAPFloat(val))
            return CreateAPInvalid(ctx);

        auto fval = container_of(val, struct APFloat, base);
        return apint_u64(ctx, expr->type->base, fval->val);
    }

    case CE_FloatingToBoolean: {
        if (!IsAPFloat(val))
            return CreateAPInvalid(ctx);

        auto fval = container_of(val, struct APFloat, base);
        return apint_u64(ctx, expr->type->base, fval->val != 0);
    }

    case CE_PointerToBoolean: {
        if (!IsAPInt(val))
            return CreateAPInvalid(ctx);

        auto ival = container_of(val, struct APInt, base);
        return apint_u64(ctx, expr->type->base, mps_sign(ival->value));
    }

    case CE_ArrayToPointerDecay: {
        struct Expr *sub = expr_unsugar(expr->Sub);
        if (sub->kind == StringLiteral || sub->kind == PredefinedExpr) {
            auto str = container_of(sub, struct StringLiteral, expr);
            return CreateAPString(ctx, str->val);
        }
    }

    default:
        unreachable();
    }
}

static struct APValue *eval_offsetof_expr(struct ASTContext *ctx, struct OffsetOfExpr *expr)
{
    size_t offset = 0;
    struct QualType *type = expr->base;

    struct OffsetOfNode *it;
    list_for_each_entry (it, &expr->nodes, node) {
        struct QualType *canon = type_canonical(ctx, type);

        if (it->field) {
            assert(IsRecordType(canon->base));
            auto record_ty = type_container_of(canon, struct RecordType);
            struct RecordDecl *record = type_record_decl(record_ty);

            offset += record->layout->field_offsets[it->field->index] / 8;
            type = it->field->type;
            continue;
        }

        if (it->index) {
            assert(IsArrayType(canon->base));
            auto arr_ty = type_container_of(canon, struct IncompleteArrayType);

            struct APValue *val = EvalExpr(ctx, it->index);
            if (!IsAPInt(val))
                return CreateAPLValue(ctx, nullptr);

            auto ival = container_of(val, struct APInt, base);
            offset += mps_u64(ival->value) * type_sizeof(ctx, arr_ty->elem->base);
            type = arr_ty->elem;
            continue;
        }

        return CreateAPInvalid(ctx);
    }

    return apint_u64(ctx, GetSizeType(ctx)->base, offset);
}
