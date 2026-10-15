#include "ast_expr.h"
#include "ast_type.h"

#include "minmax.h"
#include "overflow.h"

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

static struct sv sv_unescape(struct ASTContext *ctx, struct SrcLoc Loc, struct sv s)
{
    const char *p = s.data;
    const char *end = p + s.size;

    struct sv unescaped = sv("");
    while (p < end) {
        char c = *p++;
        if (c != '\\') {
            unescaped = sv_strcat(&ctx->arena, unescaped, sv_new(p - 1, 1));
            continue;
        }

        char e = *p++;
        switch (e) {
        case '\\':
            unescaped = sv_strcat(&ctx->arena, unescaped, sv("\\"));
            break;
        case '\"':
            unescaped = sv_strcat(&ctx->arena, unescaped, sv("\""));
            break;
        case '\'':
            unescaped = sv_strcat(&ctx->arena, unescaped, sv("\'"));
            break;
        case 'a':
            unescaped = sv_strcat(&ctx->arena, unescaped, sv("\a"));
            break;
        case 'b':
            unescaped = sv_strcat(&ctx->arena, unescaped, sv("\b"));
            break;
        case 'f':
            unescaped = sv_strcat(&ctx->arena, unescaped, sv("\f"));
            break;
        case 'n':
            unescaped = sv_strcat(&ctx->arena, unescaped, sv("\n"));
            break;
        case 'r':
            unescaped = sv_strcat(&ctx->arena, unescaped, sv("\r"));
            break;
        case 't':
            unescaped = sv_strcat(&ctx->arena, unescaped, sv("\t"));
            break;
        case 'v':
            unescaped = sv_strcat(&ctx->arena, unescaped, sv("\v"));
            break;
        case '?':
            unescaped = sv_strcat(&ctx->arena, unescaped, sv("?"));
            break;

        case 'x': {
            int num = 0;
            for (int i = 0; i < 2; i++) {
                if (p >= end || hexval(*p) < 0)
                    break;

                num = (num << 4) | hexval(*p++);
            }

            char byte = num & 0xFF;
            unescaped = sv_strcat(&ctx->arena, unescaped, sv_new(&byte, 1));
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
            unescaped = sv_strcat(&ctx->arena, unescaped, sv_new(&byte, 1));
            break;
        }

        default:
            report_warning(ctx->report, Loc, "unknown escape sequence '\\%c'", e);
            unescaped = sv_strcat(&ctx->arena, unescaped, sv_new(&e, 1));
            break;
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

static void expr_put(FFILE *ctx, struct Expr *expr)
{
    switch (expr->kind) {
    case BinaryConditionalExpr: {
        auto derived = container_of(expr, struct ConditionalExpr, expr);
        fcc_putf(ctx, "%E ?: %E", derived->Cond, derived->RHS);
        break;
    }

    case ConstantExpr: {
        auto derived = container_of(expr, struct ConstantExpr, expr);
        expr_put(ctx, derived->sub);
        break;
    }

    case ImplicitCastExpr: {
        auto derived = container_of(expr, struct CastExpr, expr);
        expr_put(ctx, derived->sub);
        break;
    }

    case BoolLiteralExpr: {
        auto derived = container_of(expr, struct BoolLiteral, expr);
        fcc_puts(ctx, derived->value ? "true" : "false");
        break;
    }

    case IntegerLiteral: {
        auto derived = container_of(expr, struct IntegerLiteral, expr);
        fcc_putf(ctx, "%I", derived->value);
        break;
    }

    case FloatingLiteral: {
        auto derived = container_of(expr, struct FloatingLiteral, expr);
        fcc_putf(ctx, "%f", mpf_to_f64(derived->value));
        break;
    }

    case CharacterLiteral: {
        auto derived = container_of(expr, struct CharacterLiteral, expr);
        fcc_putc(ctx, '\'');
        sv_escape_put(ctx, sv_new(&derived->value, 1), true);
        fcc_putc(ctx, '\'');
        break;
    }

    case StringLiteral: {
        auto derived = container_of(expr, struct StringLiteral, expr);
        fcc_putc(ctx, '\"');
        sv_escape_put(ctx, derived->value, false);
        fcc_putc(ctx, '\"');
        break;
    }

    case PredefinedExpr: {
        auto derived = container_of(expr, struct PredefinedExpr, expr);
        fcc_putf(ctx, "%S", derived->value);
        break;
    }

    case NullptrLiteralExpr:
        fcc_puts(ctx, "nullptr");
        break;

    case ParenExpr: {
        auto derived = container_of(expr, struct ParenExpr, expr);
        fcc_putf(ctx, "(%E)", derived->sub);
        break;
    }

    case StmtExpr:
        // todo: print the compound body instead of this placeholder
        fcc_puts(ctx, "({ ... })");
        break;

    case DeclRefExpr: {
        auto derived = container_of(expr, struct DeclRefExpr, expr);
        fcc_putf(ctx, "%S", derived->decl->symbol);
        break;
    }

    case UnaryExpr: {
        static const char *str_uniop[] = {
            [UE_PostInc] = "++", [UE_PostDec] = "--", [UE_PreInc] = "++", [UE_PreDec] = "--", [UE_AddrOf] = "&",
            [UE_Deref] = "*",    [UE_Plus] = "+",     [UE_Minus] = "-",   [UE_Not] = "~",     [UE_LNot] = "!",
        };

        auto derived = container_of(expr, struct UnaryExpr, expr);
        if (derived->opcode == UE_PostInc || derived->opcode == UE_PostDec) {
            fcc_putf(ctx, "%E%s", derived->sub, str_uniop[derived->opcode]);
        } else {
            fcc_putf(ctx, "%s%E", str_uniop[derived->opcode], derived->sub);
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

        auto derived = container_of(expr, struct BinaryExpr, expr);
        if (derived->opcode == BE_Comma) {
            fcc_putf(ctx, "%E , %E", derived->LHS, derived->RHS);
        } else {
            fcc_putf(ctx, "%E %s %E", derived->LHS, str_binop[derived->opcode], derived->RHS);
        }

        break;
    }

    case ConditionalExpr: {
        auto derived = container_of(expr, struct ConditionalExpr, expr);
        fcc_putf(ctx, "%E ? %E : %E", derived->Cond, derived->LHS, derived->RHS);
        break;
    }

    case CStyleCastExpr: {
        auto derived = container_of(expr, struct CastExpr, expr);
        fcc_putf(ctx, "(%T)%E", derived->type, derived->sub);
        break;
    }

    case ArraySubscriptExpr: {
        auto derived = container_of(expr, struct ArraySubscriptExpr, expr);
        fcc_putf(ctx, "%E[%E]", derived->LHS, derived->RHS);
        break;
    }

    case AtomicExpr: {
        auto derived = container_of(expr, struct AtomicExpr, expr);
        if (derived->opcode == AtomicLoad) {
            fcc_putf(ctx, "__atomic_load_n(%E, %E)", derived->ptr, derived->order);
        } else {
            fcc_putf(ctx, "__atomic_store_n(%E, %E, %E)", derived->ptr, derived->value, derived->order);
        }
        break;
    }

    case CallExpr: {
        auto derived = container_of(expr, struct CallExpr, expr);
        fcc_putf(ctx, "%E(", derived->callee);
        exprs_format(ctx, &derived->args);
        fcc_putc(ctx, ')');
        break;
    }

    case MaterializeTemporaryExpr: {
        auto derived = container_of(expr, struct MaterializeTemporaryExpr, expr);
        fcc_putf(ctx, "%E", derived->sub);
        break;
    }

    case MemberExpr: {
        auto derived = container_of(expr, struct MemberExpr, expr);
        const char *op = derived->IsArrow ? "->" : ".";
        fcc_putf(ctx, "%E%s%S", derived->base, op, derived->member->symbol);
        break;
    }

    case ImplicitValueInitExpr:
        fcc_puts(ctx, "{}");
        break;

    case InitListExpr: {
        auto derived = container_of(expr, struct InitListExpr, expr);
        fcc_putc(ctx, '{');
        exprs_format(ctx, &derived->inits);
        fcc_putc(ctx, '}');
        break;
    }

    case CompoundLiteralExpr: {
        auto derived = container_of(expr, struct CompoundLiteralExpr, expr);
        fcc_putf(ctx, "(%T)%E", derived->type, &derived->init->expr);
        break;
    }

    case VaArgExpr: {
        auto derived = container_of(expr, struct VaArgExpr, expr);
        fcc_putf(ctx, "__builtin_va_arg(%E, %T)", derived->sub, derived->type);
        break;
    }

    case UnaryExprOrTypeTraitExpr: {
        auto derived = container_of(expr, struct UnaryExprOrTypeTraitExpr, expr);
        if (derived->SubExpr) {
            fcc_putf(ctx, derived->IsSizeof ? "sizeof %E" : "_Alignof %E", derived->SubExpr);
        } else {
            fcc_putf(ctx, derived->IsSizeof ? "sizeof(%T)" : "_Alignof(%T)", derived->SubType);
        }
        break;
    }

    case OffsetOfExpr: {
        auto derived = container_of(expr, struct OffsetOfExpr, expr);
        fcc_putf(ctx, "__builtin_offsetof(%T, ", derived->base);

        struct OffsetOfNode *it;
        list_for_each_entry (it, &derived->nodes, node) {
            if (it->field) {
                if (!list_is_first(&it->node, &derived->nodes))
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
        auto derived = container_of(expr, struct GenericExpr, expr);
        fcc_putf(ctx, "_Generic(%E", derived->cond);

        struct Assoc *it;
        list_for_each_entry (it, &derived->assocs, node) {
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
        fcc_puts(ctx, "<recovery-expr>");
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

struct Expr *expr_unsugar(struct Expr *expr)
{
    while (true) {
        switch (expr->kind) {
        case ConstantExpr: {
            auto derived = container_of(expr, struct ConstantExpr, expr);
            expr = derived->sub;
            break;
        }

        case GenericSelectionExpr: {
            auto derived = container_of(expr, struct GenericExpr, expr);
            expr = derived->selected;
            break;
        }

        case ParenExpr: {
            auto derived = container_of(expr, struct ParenExpr, expr);
            expr = derived->sub;
            break;
        }

        default:
            return expr;
        }
    }
}

struct Expr *expr_unsugar_cast(struct Expr *expr)
{
    while (true) {
        expr = expr_unsugar(expr);
        if (expr->kind != CStyleCastExpr && expr->kind != ImplicitCastExpr)
            return expr;

        auto cast = container_of(expr, struct CastExpr, expr);
        expr = cast->sub;
    }
}

static size_t expr_sizeof(struct Expr *expr)
{
    switch (expr->kind) {
    case ArraySubscriptExpr:
        return sizeof(struct ArraySubscriptExpr);
    case AtomicExpr:
        return sizeof(struct AtomicExpr);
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
    case MaterializeTemporaryExpr:
        return sizeof(struct MaterializeTemporaryExpr);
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

bool expr_zero(struct ASTContext *ctx, struct Expr *expr)
{
    struct APValue *value = eval_expr(ctx, expr);
    return IsAPZero(value);
}

size_t expr_nonzero(struct ASTContext *ctx, struct Expr *expr)
{
    expr = expr_unsugar(expr);
    if (expr_zero(ctx, expr))
        return 0;

    if (expr->kind != InitListExpr)
        return type_sizeof(ctx, expr->type->base);

    size_t bytes = 0;
    auto init = container_of(expr, struct InitListExpr, expr);

    struct Expr *it;
    list_for_each_entry (it, &init->inits, node) {
        bytes += expr_nonzero(ctx, it);
    }

    return bytes;
}

size_t expr_object_size(struct ASTContext *ctx, struct Expr *expr)
{
    struct APValue *value = eval_expr(ctx, expr);
    if (IsAPString(value)) {
        auto string = container_of(value, struct APString, base);
        return (string->value.size + 1) - string->offset;
    }

    if (IsAPWideString(value)) {
        auto string = container_of(value, struct APWideString, base);
        size_t count = (string->value.size + 1) - string->offset;
        return count * type_sizeof(ctx, GetWCharType(ctx)->base);
    }

    if (!IsAPLValue(value))
        return 0;

    auto lvalue = container_of(value, struct APLValue, base);
    if (!lvalue->symbol)
        return 0;

    struct QualType *type = type_canonical(ctx, lvalue->symbol->type);
    if (!IsObjectType(ctx, type->base) || !IsCompleteType(ctx, type->base) ||
        (IsArrayType(type->base) && IsVariablyModifiedType(ctx, type->base)))
        return 0;

    size_t size = type_sizeof(ctx, type->base);
    if (lvalue->offset >= size)
        return 0;

    return size - lvalue->offset;
}

bool expr_has_side_effects(struct ASTContext *ctx, struct Expr *expr)
{
    expr = expr_unsugar(expr);

    switch (expr->kind) {
    case AtomicExpr:
    case CallExpr:
    case CompoundAssignExpr:
    case StmtExpr:
    case VaArgExpr:
        return true;

    case ArraySubscriptExpr: {
        auto derived = container_of(expr, struct ArraySubscriptExpr, expr);
        return expr_has_side_effects(ctx, derived->LHS) || expr_has_side_effects(ctx, derived->RHS);
    }

    case BinaryConditionalExpr:
    case ConditionalExpr: {
        auto derived = container_of(expr, struct ConditionalExpr, expr);
        return expr_has_side_effects(ctx, derived->Cond) || expr_has_side_effects(ctx, derived->LHS) ||
               expr_has_side_effects(ctx, derived->RHS);
    }

    case BinaryExpr: {
        auto derived = container_of(expr, struct BinaryExpr, expr);
        if (derived->opcode == BE_Assign)
            return true;

        return expr_has_side_effects(ctx, derived->LHS) || expr_has_side_effects(ctx, derived->RHS);
    }

    case CompoundLiteralExpr: {
        auto derived = container_of(expr, struct CompoundLiteralExpr, expr);
        return expr_has_side_effects(ctx, &derived->init->expr);
    }

    case CStyleCastExpr:
    case ImplicitCastExpr: {
        auto derived = container_of(expr, struct CastExpr, expr);

        struct QualType *canon = type_canonical(ctx, derived->sub->type);
        if (derived->opcode == CE_LValueToRValue && (canon->quals & TQ_VOLATILE))
            return true;

        return expr_has_side_effects(ctx, derived->sub);
    }

    case DesignatedInitExpr: {
        auto derived = container_of(expr, struct DesignatedInitExpr, expr);
        return expr_has_side_effects(ctx, derived->init);
    }

    case InitListExpr: {
        auto derived = container_of(expr, struct InitListExpr, expr);

        struct Expr *it;
        list_for_each_entry (it, &derived->inits, node) {
            if (expr_has_side_effects(ctx, it))
                return true;
        }

        return false;
    }

    case MaterializeTemporaryExpr: {
        auto derived = container_of(expr, struct MaterializeTemporaryExpr, expr);
        return expr_has_side_effects(ctx, derived->sub);
    }

    case MemberExpr: {
        auto derived = container_of(expr, struct MemberExpr, expr);
        return expr_has_side_effects(ctx, derived->base);
    }

    case OffsetOfExpr: {
        auto derived = container_of(expr, struct OffsetOfExpr, expr);

        struct OffsetOfNode *it;
        list_for_each_entry (it, &derived->nodes, node) {
            if (it->index && expr_has_side_effects(ctx, it->index))
                return true;
        }

        return false;
    }

    case UnaryExpr: {
        auto derived = container_of(expr, struct UnaryExpr, expr);
        if (derived->opcode == UE_PostInc || derived->opcode == UE_PostDec || derived->opcode == UE_PreInc ||
            derived->opcode == UE_PreDec)
            return true;

        return expr_has_side_effects(ctx, derived->sub);
    }

    default:
        return false;
    }
}

bool IsErrorExpr(struct Expr *expr)
{
    return IsErrorType(expr->type->base);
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

bool IsNullPointerConstant(struct ASTContext *ctx, struct Expr *expr)
{
    struct QualType *type = type_canonical(ctx, expr->type);
    if (IsNullptrType(type->base))
        return true;

    if (IsIntegerType(type->base)) {
        struct APValue *value = eval_expr(ctx, expr);
        return IsAPInt(value) && IsAPZero(value);
    }

    expr = expr_unsugar(expr);
    if (expr->kind == CStyleCastExpr) {
        auto cast = container_of(expr, struct CastExpr, expr);

        struct QualType *canon = type_canonical(ctx, expr->type);
        if (!IsPointerType(canon->base))
            return false;

        struct QualType *pointee = type_canonical(ctx, GetPointeeType(ctx, canon));
        if (!IsVoidType(pointee->base))
            return false;

        return IsNullPointerConstant(ctx, cast->sub);
    }

    return false;
}

static bool IsCompatiblePointerTypes(struct ASTContext *ctx, struct QualType *a, struct QualType *b)
{
    a = type_canonical(ctx, a);
    b = type_canonical(ctx, b);

    if (!IsPointerType(a->base) || !IsPointerType(b->base))
        return false;

    a = type_canonical(ctx, GetPointeeType(ctx, a));
    b = type_canonical(ctx, GetPointeeType(ctx, b));

    if (IsVoidType(a->base) && IsVoidType(b->base))
        return true;

    if (IsVoidType(a->base))
        return IsObjectType(ctx, b->base);

    if (IsVoidType(b->base))
        return IsObjectType(ctx, a->base);

    return type_unqual_equals(ctx, a->base, b->base);
}

bool IsAssignmentCompatible(struct ASTContext *ctx, struct Expr *expr, struct QualType *type)
{
    expr = FunctionArrayLValueConversion(ctx, expr);

    struct QualType *dst = type_canonical(ctx, type);
    struct QualType *src = type_canonical(ctx, expr->type);

    if (IsArithmeticType(dst->base) && IsArithmeticType(src->base))
        return true;

    if (IsRecordType(dst->base) && IsRecordType(src->base))
        return type_compatible(ctx, type_unqual(ctx, dst), type_unqual(ctx, src));

    if (IsPointerType(dst->base) && IsPointerType(src->base))
        return true;

    if (IsNullptrType(dst->base) && (IsNullPointerConstant(ctx, expr) || IsNullptrType(src->base)))
        return true;

    if (IsPointerType(dst->base) && (IsNullPointerConstant(ctx, expr) || IsNullptrType(src->base)))
        return true;

    if (IsBoolType(dst->base) && (IsPointerType(src->base) || IsNullptrType(src->base)))
        return true;

    return false;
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
        if (imp->opcode == kind) {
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
    if (!IsGLValueExpr(expr))
        return expr;

    struct QualType *canon = type_canonical(ctx, expr->type);
    if (IsArrayExpr(ctx, expr) || IsFunctionProtoType(canon->base) || IsVoidType(canon->base))
        return expr;

    struct QualType *unqual = type_unqual(ctx, expr->type);
    return ImpCastExprToType(ctx, expr, unqual, CE_LValueToRValue);
}

struct Expr *FunctionArrayLValueConversion(struct ASTContext *ctx, struct Expr *expr)
{
    struct Expr *decay = FunctionArrayConversion(ctx, expr);
    return LValueConversion(ctx, decay);
}

struct Expr *IgnoredValueConversions(struct ASTContext *ctx, struct Expr *expr)
{
    struct QualType *canon = type_canonical(ctx, expr->type);
    if (IsGLValueExpr(expr) && IsEnumType(canon->base) && !IsCompleteType(ctx, canon->base))
        return ImpCastExprToType(ctx, expr, GetVoidType(ctx), CE_ToVoid);

    expr = FunctionArrayLValueConversion(ctx, expr);

    canon = type_canonical(ctx, expr->type);
    if (!IsVoidType(canon->base) && !IsCompleteType(ctx, canon->base)) {
        report_error(ctx->report, expr->Loc, "incomplete type '%T' where a complete type is required", expr->type);
    }

    return expr;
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

    if (IsNullptrType(dst->base) && IsNullPointerConstant(ctx, expr))
        return ImpCastExprToType(ctx, expr, type, CE_NoOp);

    if (IsComplexIntegerType(src->base)) {
        if (IsBoolType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_IntegralComplexToBoolean);

        if (IsComplexIntegerType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_IntegralComplexCast);

        if (IsComplexFloatingType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_IntegralComplexToFloatingComplex);

        if (IsIntegerType(dst->base) || IsFloatingType(dst->base)) {
            struct QualType *elem = GetElementType(ctx, src);
            if (type_unqual_equals(ctx, elem->base, dst->base))
                return ImpCastExprToType(ctx, expr, type, CE_IntegralComplexToReal);

            expr = CreateImplicitCastExpr(ctx, CE_IntegralComplexToReal, elem, expr);
            return TryImplicitConversion(ctx, expr, type);
        }
    }

    if (IsComplexFloatingType(src->base)) {
        if (IsBoolType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_FloatingComplexToBoolean);

        if (IsComplexFloatingType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_FloatingComplexCast);

        if (IsComplexIntegerType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_FloatingComplexToIntegralComplex);

        if (IsIntegerType(dst->base) || IsFloatingType(dst->base)) {
            struct QualType *elem = GetElementType(ctx, src);
            if (type_unqual_equals(ctx, elem->base, dst->base))
                return ImpCastExprToType(ctx, expr, type, CE_FloatingComplexToReal);

            expr = CreateImplicitCastExpr(ctx, CE_FloatingComplexToReal, elem, expr);
            return TryImplicitConversion(ctx, expr, type);
        }
    }

    if (IsIntegerType(src->base)) {
        if (IsBoolType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_IntegralToBoolean);

        if (IsIntegerType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_IntegralCast);

        if (IsFloatingType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_IntegralToFloating);

        if (IsComplexIntegerType(dst->base)) {
            expr = TryImplicitConversion(ctx, expr, GetElementType(ctx, dst));
            return ImpCastExprToType(ctx, expr, type, CE_IntegralRealToComplex);
        }

        if (IsComplexFloatingType(dst->base)) {
            expr = TryImplicitConversion(ctx, expr, GetElementType(ctx, dst));
            return ImpCastExprToType(ctx, expr, type, CE_FloatingRealToComplex);
        }

        if (IsPointerType(dst->base) && IsNullPointerConstant(ctx, expr))
            return ImpCastExprToType(ctx, expr, type, CE_IntegralToPointer);
    }

    if (IsFloatingType(src->base)) {
        if (IsBoolType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_FloatingToBoolean);

        if (IsFloatingType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_FloatingCast);

        if (IsIntegerType(dst->base))
            return ImpCastExprToType(ctx, expr, type, CE_FloatingToIntegral);

        if (IsComplexFloatingType(dst->base)) {
            expr = TryImplicitConversion(ctx, expr, GetElementType(ctx, dst));
            return ImpCastExprToType(ctx, expr, type, CE_FloatingRealToComplex);
        }

        if (IsComplexIntegerType(dst->base)) {
            expr = TryImplicitConversion(ctx, expr, GetElementType(ctx, dst));
            return ImpCastExprToType(ctx, expr, type, CE_IntegralRealToComplex);
        }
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

static struct QualType *IsPromotableBitField(struct ASTContext *ctx, struct Expr *expr)
{
    if (!IsBitfieldExpr(expr))
        return nullptr;

    expr = expr_unsugar(expr);
    assert(expr->kind == MemberExpr);

    auto member = container_of(expr, struct MemberExpr, expr);
    struct FieldDecl *field = member->member;
    struct QualType *type = type_canonical(ctx, field->type);

    if (IsBitIntType(type->base))
        return field->type;

    struct APInt *width = EvalIntegerExpr(ctx, field->bits);
    size_t bit_width = mps_to_u64(width->value);
    size_t int_width = type_bitsof(ctx, GetIntType(ctx)->base);

    if (bit_width < int_width)
        return GetIntType(ctx);

    if (bit_width == int_width)
        return IsSignedIntegerOrEnumerationType(ctx, type->base) ? GetIntType(ctx) : GetUIntType(ctx);

    return nullptr;
}

static inline void E_UsualUnaryConversions(struct ASTContext *ctx, struct Expr **expr)
{
    struct Expr *decay = FunctionArrayLValueConversion(ctx, *expr);
    struct QualType *ResultTy = IsPromotableBitField(ctx, *expr);
    if (!ResultTy) {
        ResultTy = UsualUnaryConversions(ctx, decay->type);
    }
    *expr = TryImplicitConversion(ctx, decay, ResultTy);
}

static inline struct QualType *E_UsualArithmeticConversions(struct ASTContext *ctx, struct Expr **LHS,
                                                            struct Expr **RHS)
{
    struct QualType *ResultTy = UsualArithmeticConversions(ctx, (*LHS)->type, (*RHS)->type);
    struct QualType *canonLT = type_canonical(ctx, (*LHS)->type);
    struct QualType *canonRT = type_canonical(ctx, (*RHS)->type);

    if (IsComplexFloatingType(canonLT->base) || IsComplexFloatingType(canonRT->base)) {
        struct QualType *elem = GetElementType(ctx, ResultTy);
        *LHS = TryImplicitConversion(ctx, *LHS, IsComplexType(canonLT->base) ? ResultTy : elem);
        *RHS = TryImplicitConversion(ctx, *RHS, IsComplexType(canonRT->base) ? ResultTy : elem);
        return ResultTy;
    }

    *LHS = TryImplicitConversion(ctx, *LHS, ResultTy);
    *RHS = TryImplicitConversion(ctx, *RHS, ResultTy);
    return ResultTy;
}

static inline void expr_init(struct Expr *expr, struct SrcLoc Loc, struct QualType *type, enum ExprClass kind,
                             bool IsLValue, bool IsBitField, bool IsRegister)
{
    expr->Loc = Loc;
    expr->type = type;
    expr->kind = kind;

    expr->IsXValue = false;
    expr->IsLValue = IsLValue;
    expr->IsBitField = IsBitField;
    expr->IsRegister = IsRegister;
}

struct Expr *CreateRecoveryExpr(struct ASTContext *ctx, struct SrcLoc Loc)
{
    struct RecoveryExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, CreateErrorType(ctx), RecoveryExpr, false, false, false);
    return &new->expr;
}

struct Expr *CreateBoolLiteral(struct ASTContext *ctx, struct SrcLoc Loc, bool value)
{
    struct BoolLiteral *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, GetBoolType(ctx), BoolLiteralExpr, false, false, false);
    new->value = value;
    return &new->expr;
}

struct Expr *CreateCharacterLiteral(struct ASTContext *ctx, struct SrcLoc Loc, char value)
{
    struct CharacterLiteral *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, GetCharType(ctx), CharacterLiteral, false, false, false);
    new->value = value;
    return &new->expr;
}

struct Expr *CreateNullptrLiteral(struct ASTContext *ctx, struct SrcLoc Loc)
{
    struct NullptrLiteral *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, GetNullptrType(ctx), NullptrLiteralExpr, false, false, false);
    return &new->expr;
}

struct Expr *CreateFloatingLiteral(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type, struct mpf value)
{
    struct FloatingLiteral *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, type, FloatingLiteral, false, false, false);
    new->value = mpf_convert(value, type_float_semantics(ctx, type->base));
    return &new->expr;
}

static inline struct mps apint_cast(struct ASTContext *ctx, struct mps value, struct Type *type)
{
    struct Type *canon = type_desugar(type);
    size_t size = type_bitsof(ctx, canon);

    if (value.size > size)
        value = mps_reduce(value, size);

    if (value.size < size)
        value = mps_extend(value, size);

    return mps_signed(value, IsSignedIntegerOrEnumerationType(ctx, canon));
}

struct Expr *CreateIntegerLiteral(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type, struct mps value)
{
    struct IntegerLiteral *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, type, IntegerLiteral, false, false, false);
    new->value = apint_cast(ctx, value, type->base);
    return &new->expr;
}

struct Expr *CreateStringLiteral(struct ASTContext *ctx, struct SrcLoc Loc, struct sv value)
{
    struct StringLiteral *new = arena_bump(&ctx->arena, sizeof *new);
    new->value = sv_unescape(ctx, Loc, value);
    struct QualType *type = CreateConstantArrayType(ctx, GetCharType(ctx), new->value.size + 1, TQ_NONE);
    expr_init(&new->expr, Loc, type, StringLiteral, true, false, false);
    return &new->expr;
}

struct Expr *CreateWideStringLiteral(struct ASTContext *ctx, struct SrcLoc Loc, struct sv value)
{
    struct StringLiteral *new = arena_bump(&ctx->arena, sizeof *new);
    new->value = sv_unescape(ctx, Loc, value);
    struct QualType *type = CreateConstantArrayType(ctx, GetWCharType(ctx), new->value.size + 1, TQ_NONE);
    expr_init(&new->expr, Loc, type, StringLiteral, true, false, false);
    return &new->expr;
}

struct Expr *CreatePredefinedExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct sv value)
{
    struct PredefinedExpr *new = arena_bump(&ctx->arena, sizeof *new);
    struct QualType *elem = CreateQualType(ctx, GetCharType(ctx)->base, TQ_CONST);
    struct QualType *type = CreateConstantArrayType(ctx, elem, value.size + 1, TQ_NONE);
    expr_init(&new->expr, Loc, type, PredefinedExpr, true, false, false);
    new->value = value;
    return &new->expr;
}

struct Expr *CreateDeclRefExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct FunctionDecl *func,
                               struct ValueDecl *decl)
{
    if (func && func->is_inline && !func->is_static && decl->is_static) {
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

    bool IsLValue = decl->kind == VarDecl || decl->kind == ParmVarDecl;

    struct DeclRefExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, decl->type, DeclRefExpr, IsLValue, false, decl->is_register);

    new->decl = decl;
    decl->is_referenced = true;

    return &new->expr;
}

struct Expr *CreateConstantExpr(struct ASTContext *ctx, struct Expr *sub)
{
    if (IsErrorExpr(sub))
        return CreateRecoveryExpr(ctx, sub->Loc);

    sub = LValueConversion(ctx, sub);

    struct ConstantExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, sub->Loc, sub->type, ConstantExpr, sub->IsLValue, IsBitfieldExpr(sub), IsRegisterExpr(sub));
    new->sub = sub;
    new->value = eval_expr(ctx, sub);
    new->IsXValue = IsXValueExpr(sub);
    return &new->expr;
}

struct Expr *CreateParenExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *sub)
{
    if (IsErrorExpr(sub))
        return CreateRecoveryExpr(ctx, Loc);

    struct ParenExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, sub->type, ParenExpr, sub->IsLValue, IsBitfieldExpr(sub), IsRegisterExpr(sub));
    new->sub = sub;
    new->IsXValue = IsXValueExpr(sub);
    return &new->expr;
}

struct Expr *CreateStmtExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct CompoundStmt *sub)
{
    struct QualType *type = GetVoidType(ctx);

    auto it = list_last_entry_or_null(&sub->stmts, struct Stmt, node);
    if (it && it->kind == ExprStmt) {
        auto stmt = container_of(it, struct ExprStmt, stmt);
        stmt->expr = FunctionArrayLValueConversion(ctx, stmt->expr);
        type = stmt->expr->type;
    }

    struct StmtExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, type, StmtExpr, false, false, false);
    new->sub = sub;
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
    if (IsFunctionProtoType(canon->base)) {
        report_error(ctx->report, Loc, "non-object type '%T' is not assignable", LHS->type);
        return false;
    }

    if (!IsLValueExpr(LHS)) {
        report_error(ctx->report, Loc, "expression is not assignable");
        return false;
    }

    if (IsArrayType(canon->base)) {
        report_error(ctx->report, Loc, "array type '%T' is not assignable", LHS->type);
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

static inline struct QualType *CheckIncDecExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **sub)
{
    struct QualType *T = (*sub)->type;
    if (!CheckAssignable(ctx, Loc, *sub))
        return nullptr;

    if (IsPointerExpr(ctx, *sub)) {
        struct QualType *pointee = GetPointeeType(ctx, (*sub)->type);
        if (!CheckPointerArithmetic(ctx, Loc, pointee))
            return nullptr;
    }

    if (!IsScalarExpr(ctx, *sub)) {
        report_error(ctx->report, Loc, "invalid argument type '%T' to unary expression", T);
        return nullptr;
    }

    return (*sub)->type;
}

static inline struct QualType *CheckAddrOfExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **sub)
{
    struct QualType *canon = type_canonical(ctx, (*sub)->type);
    if (!IsFunctionProtoType(canon->base)) {
        if (!IsLValueExpr(*sub)) {
            report_error(ctx->report, Loc, "cannot take the address of an rvalue of type '%T'", (*sub)->type);
            return nullptr;
        }

        if (IsBitfieldExpr(*sub)) {
            report_error(ctx->report, Loc, "address of bit-field requested");
            return nullptr;
        }

        if (IsRegisterExpr(*sub)) {
            report_error(ctx->report, Loc, "address of register variable requested");
            return nullptr;
        }
    }

    return CreatePointerType(ctx, (*sub)->type);
}

static inline struct QualType *CheckDerefExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **sub)
{
    struct QualType *T = (*sub)->type;
    E_UsualUnaryConversions(ctx, sub);

    if (!IsPointerExpr(ctx, *sub)) {
        report_error(ctx->report, Loc, "indirection requires pointer operand ('%T' invalid)", T);
        return nullptr;
    }

    return GetPointeeType(ctx, (*sub)->type);
}

static inline struct QualType *CheckPlusExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **sub)
{
    struct QualType *T = (*sub)->type;
    E_UsualUnaryConversions(ctx, sub);

    if (!IsArithmeticExpr(ctx, *sub)) {
        report_error(ctx->report, Loc, "invalid argument type '%T' to unary expression", T);
        return nullptr;
    }

    return (*sub)->type;
}

static inline struct QualType *CheckMinusExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **sub)
{
    struct QualType *T = (*sub)->type;
    E_UsualUnaryConversions(ctx, sub);

    if (!IsArithmeticExpr(ctx, *sub)) {
        report_error(ctx->report, Loc, "invalid argument type '%T' to unary expression", T);
        return nullptr;
    }

    return (*sub)->type;
}

static inline struct QualType *CheckNotExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **sub)
{
    struct QualType *T = (*sub)->type;
    E_UsualUnaryConversions(ctx, sub);

    struct QualType *canon = type_canonical(ctx, (*sub)->type);
    if (!IsIntegerType(canon->base) && !IsComplexType(canon->base)) {
        report_error(ctx->report, Loc, "invalid argument type '%T' to unary expression", T);
        return nullptr;
    }

    return (*sub)->type;
}

static inline struct QualType *CheckLNotExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **sub)
{
    struct QualType *T = (*sub)->type;
    *sub = FunctionArrayLValueConversion(ctx, *sub);

    if (!IsScalarExpr(ctx, *sub)) {
        report_error(ctx->report, Loc, "invalid argument type '%T' to unary expression", T);
        return nullptr;
    }

    return GetIntType(ctx);
}

static inline struct QualType *CheckUnaryExpr(struct ASTContext *ctx, enum UnaryClass opcode, struct SrcLoc Loc,
                                              struct Expr **sub)
{
    switch (opcode) {
    case UE_PostInc:
    case UE_PostDec:
    case UE_PreInc:
    case UE_PreDec:
        return CheckIncDecExpr(ctx, Loc, sub);
    case UE_AddrOf:
        return CheckAddrOfExpr(ctx, Loc, sub);
    case UE_Deref:
        return CheckDerefExpr(ctx, Loc, sub);
    case UE_Plus:
        return CheckPlusExpr(ctx, Loc, sub);
    case UE_Minus:
        return CheckMinusExpr(ctx, Loc, sub);
    case UE_Not:
        return CheckNotExpr(ctx, Loc, sub);
    case UE_LNot:
        return CheckLNotExpr(ctx, Loc, sub);
    default:
        unreachable();
    }
}

struct Expr *CreateUnaryExpr(struct ASTContext *ctx, struct SrcLoc Loc, enum UnaryClass opcode, struct Expr *sub)
{
    if (IsErrorExpr(sub))
        return CreateRecoveryExpr(ctx, Loc);

    struct QualType *ResultTy = CheckUnaryExpr(ctx, opcode, Loc, &sub);
    if (!ResultTy)
        return CreateRecoveryExpr(ctx, Loc);

    bool IsLValue = false;
    if (opcode == UE_Deref) {
        struct QualType *canon = type_canonical(ctx, ResultTy);
        IsLValue = !IsFunctionProtoType(canon->base);
    }

    struct UnaryExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, ResultTy, UnaryExpr, IsLValue, false, false);
    new->opcode = opcode;
    new->sub = sub;

    return &new->expr;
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

    struct QualType *canonLT = type_canonical(ctx, (*LHS)->type);
    struct QualType *canonRT = type_canonical(ctx, (*RHS)->type);

    if (IsPointerType(canonLT->base) && IsPointerType(canonRT->base)) {
        if (type_unqual_equals(ctx, canonLT->base, canonRT->base))
            return GetIntType(ctx);

        report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
        return nullptr;
    }

    if (IsComplexType(canonLT->base) || IsComplexType(canonRT->base)) {
        report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
        return nullptr;
    }

    if (IsArithmeticType(canonLT->base) && IsArithmeticType(canonRT->base)) {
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
        if (!IsCompatiblePointerTypes(ctx, (*LHS)->type, (*RHS)->type)) {
            report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
            return nullptr;
        }

        *RHS = TryImplicitConversion(ctx, *RHS, (*LHS)->type);
        return GetIntType(ctx);
    }

    if (IsNullptrExpr(ctx, *LHS) && IsNullptrExpr(ctx, *RHS))
        return GetIntType(ctx);

    if (IsNullptrExpr(ctx, *LHS) && IsNullPointerConstant(ctx, *RHS)) {
        *RHS = TryImplicitConversion(ctx, *RHS, (*LHS)->type);
        return GetIntType(ctx);
    }

    if (IsNullptrExpr(ctx, *RHS) && IsNullPointerConstant(ctx, *LHS)) {
        *LHS = TryImplicitConversion(ctx, *LHS, (*RHS)->type);
        return GetIntType(ctx);
    }

    if (IsPointerExpr(ctx, *LHS) && (IsNullptrExpr(ctx, *RHS) || IsNullPointerConstant(ctx, *RHS))) {
        *RHS = TryImplicitConversion(ctx, *RHS, (*LHS)->type);
        return GetIntType(ctx);
    }

    if (IsPointerExpr(ctx, *RHS) && (IsNullptrExpr(ctx, *LHS) || IsNullPointerConstant(ctx, *LHS))) {
        *LHS = TryImplicitConversion(ctx, *LHS, (*RHS)->type);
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
    *LHS = IgnoredValueConversions(ctx, *LHS);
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

    if (!IsAssignmentCompatible(ctx, *RHS, LHS->type)) {
        struct QualType *dst = type_canonical(ctx, LHS->type);
        struct QualType *src = type_canonical(ctx, (*RHS)->type);
        if (IsPointerType(src->base) && IsIntegerType(dst->base)) {
            report_error(ctx->report, Loc, "incompatible pointer to integer conversion assigning to '%T' from '%T'",
                         LHS->type, (*RHS)->type);
        } else if (IsIntegerType(src->base) && IsPointerType(dst->base)) {
            report_error(ctx->report, Loc, "incompatible integer to pointer conversion assigning to '%T' from '%T'",
                         LHS->type, (*RHS)->type);
        } else {
            report_error(ctx->report, Loc, "incompatible types in assignment ('%T' and '%T')", LHS->type, (*RHS)->type);
        }
        return nullptr;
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

struct Expr *CreateBinaryExpr(struct ASTContext *ctx, struct SrcLoc Loc, enum BinaryClass opcode, struct Expr *LHS,
                              struct Expr *RHS)
{
    if (IsErrorExpr(LHS) || IsErrorExpr(RHS))
        return CreateRecoveryExpr(ctx, Loc);

    struct QualType *ResultTy = CheckBinaryExpr(ctx, opcode, Loc, &LHS, &RHS);
    if (!ResultTy)
        return CreateRecoveryExpr(ctx, Loc);

    struct BinaryExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, ResultTy, BinaryExpr, false, false, false);
    new->opcode = opcode;
    new->LHS = LHS;
    new->RHS = RHS;

    return &new->expr;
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

struct Expr *CreateCompoundAssignExpr(struct ASTContext *ctx, struct SrcLoc Loc, enum BinaryClass opcode,
                                      struct Expr *LHS, struct Expr *RHS)
{
    if (IsErrorExpr(LHS) || IsErrorExpr(RHS))
        return CreateRecoveryExpr(ctx, Loc);

    if (!CheckAssignable(ctx, Loc, LHS))
        return CreateRecoveryExpr(ctx, Loc);

    struct Expr *LValue = LHS;
    struct QualType *ResultTy = CheckCompoundAssignExpr(ctx, opcode, Loc, &LHS, &RHS);
    if (!ResultTy)
        return CreateRecoveryExpr(ctx, Loc);

    struct CompoundAssignExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, LValue->type, CompoundAssignExpr, false, false, false);
    new->opcode = opcode;
    new->LHS = LValue;
    new->RHS = RHS;
    new->ComputeLHSTy = LHS->type;
    new->ComputeResultTy = ResultTy;

    return &new->expr;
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

    if (IsArithmeticExpr(ctx, *LHS) && IsArithmeticExpr(ctx, *RHS)) {
        struct QualType *ResultTy = UsualArithmeticConversions(ctx, (*LHS)->type, (*RHS)->type);
        *LHS = TryImplicitConversion(ctx, *LHS, ResultTy);
        *RHS = TryImplicitConversion(ctx, *RHS, ResultTy);
        return ResultTy;
    }

    if (IsRecordExpr(ctx, *LHS) && IsRecordExpr(ctx, *RHS)) {
        if (!type_unqual_equals(ctx, (*LHS)->type->base, (*RHS)->type->base)) {
            report_error(ctx->report, Loc, "incompatible operand types ('%T' and '%T')", LT, RT);
            return nullptr;
        }

        return (*LHS)->type;
    }

    if (IsVoidExpr(ctx, *LHS) && IsVoidExpr(ctx, *RHS))
        return GetVoidType(ctx);

    if (IsPointerExpr(ctx, *LHS) && IsPointerExpr(ctx, *RHS)) {
        struct QualType *pLT = GetPointeeType(ctx, (*LHS)->type);
        struct QualType *pRT = GetPointeeType(ctx, (*RHS)->type);

        pLT = type_canonical(ctx, pLT);
        pRT = type_canonical(ctx, pRT);

        if (!IsCompatiblePointerTypes(ctx, (*LHS)->type, (*RHS)->type)) {
            report_error(ctx->report, Loc, "pointer type mismatch ('%T' and '%T')", LT, RT);
            return nullptr;
        }

        if (IsVoidType(pLT->base)) {
            *RHS = TryImplicitConversion(ctx, *RHS, (*LHS)->type);
            return (*LHS)->type;
        }

        if (IsVoidType(pRT->base)) {
            *LHS = TryImplicitConversion(ctx, *LHS, (*RHS)->type);
            return (*RHS)->type;
        }

        return (*LHS)->type;
    }

    if (IsNullptrExpr(ctx, *LHS) && IsNullptrExpr(ctx, *RHS))
        return GetNullptrType(ctx);

    if (IsPointerExpr(ctx, *LHS) && (IsNullptrExpr(ctx, *RHS) || IsNullPointerConstant(ctx, *RHS))) {
        *RHS = TryImplicitConversion(ctx, *RHS, (*LHS)->type);
        return (*LHS)->type;
    }

    if (IsPointerExpr(ctx, *RHS) && (IsNullptrExpr(ctx, *LHS) || IsNullPointerConstant(ctx, *LHS))) {
        *LHS = TryImplicitConversion(ctx, *LHS, (*RHS)->type);
        return (*RHS)->type;
    }

    if (IsNullptrExpr(ctx, *LHS) && !IsPointerExpr(ctx, *RHS)) {
        report_error(ctx->report, Loc, "non-pointer operand type '%T' incompatible with nullptr", (*RHS)->type);
        return nullptr;
    }

    if (!IsPointerExpr(ctx, *LHS) && IsNullptrExpr(ctx, *RHS)) {
        report_error(ctx->report, Loc, "non-pointer operand type '%T' incompatible with nullptr", (*LHS)->type);
        return nullptr;
    }

    report_error(ctx->report, Loc, "incompatible operands to conditional operator ('%T' and '%T')", LT, RT);
    return nullptr;
}

struct Expr *CreateConditionalExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *Cond, struct Expr *LHS,
                                   struct Expr *RHS)
{
    if (IsErrorExpr(Cond) || IsErrorExpr(LHS) || IsErrorExpr(RHS))
        return CreateRecoveryExpr(ctx, Loc);

    struct QualType *ResultTy = CheckConditionalOperands(ctx, Loc, &Cond, &LHS, &RHS);
    if (!ResultTy)
        return CreateRecoveryExpr(ctx, Loc);

    struct ConditionalExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, ResultTy, ConditionalExpr, false, false, false);
    new->LHS = LHS;
    new->RHS = RHS;
    new->Cond = Cond;

    return &new->expr;
}

struct Expr *CreateBinaryConditionalExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *LHS, struct Expr *RHS)
{
    if (IsErrorExpr(LHS) || IsErrorExpr(RHS))
        return CreateRecoveryExpr(ctx, Loc);

    struct Expr *Cond = LHS;
    struct QualType *ResultTy = CheckConditionalOperands(ctx, Loc, &Cond, &LHS, &RHS);
    if (!ResultTy)
        return CreateRecoveryExpr(ctx, Loc);

    struct ConditionalExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, ResultTy, BinaryConditionalExpr, false, false, false);
    new->Cond = Cond;
    new->LHS = LHS;
    new->RHS = RHS;

    return &new->expr;
}

struct Assoc *CreateAssoc(struct ASTContext *ctx, struct QualType *type, struct Expr *expr)
{
    struct Assoc *new = arena_bump(&ctx->arena, sizeof *new);
    new->type = type;
    new->expr = expr;
    new->IsSelected = false;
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
    if (IsErrorExpr(cond))
        return CreateRecoveryExpr(ctx, Loc);

    struct GenericExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, CreateErrorType(ctx), GenericSelectionExpr, false, false, false);

    new->cond = FunctionArrayLValueConversion(ctx, cond);
    new->selected = nullptr;
    list_cut_before(&new->assocs, assocs, assocs);

    struct Assoc *default_assoc = nullptr;
    struct Assoc *selected_assoc = nullptr;

    struct Assoc *it;
    list_for_each_entry (it, &new->assocs, node) {
        if (!it->type) {
            if (default_assoc != nullptr) {
                report_error(ctx->report, it->expr->Loc, "duplicate default generic association");
                return CreateRecoveryExpr(ctx, Loc);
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

        if (!type_compatible(ctx, new->cond->type, it->type))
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

    selected_assoc->IsSelected = true;
    struct Expr *selected = selected_assoc->expr;

    new->selected = selected;
    new->type = selected->type;
    new->IsLValue = IsLValueExpr(selected);
    new->IsXValue = IsXValueExpr(selected);
    new->IsBitField = IsBitfieldExpr(selected);
    new->IsRegister = IsRegisterExpr(selected);

    return &new->expr;
}

struct Expr *CreateImplicitValueInitExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type)
{
    struct ImplicitValueInitExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, type, ImplicitValueInitExpr, false, false, false);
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
    expr_init(&new->expr, Loc, init->type, DesignatedInitExpr, false, false, false);
    new->init = init;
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
    expr_init(&new->expr, Loc, CreateErrorType(ctx), InitListExpr, false, false, false);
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

static inline bool IsStringLiteralInit(struct ASTContext *ctx, struct Expr *expr, struct QualType *type)
{
    if (!IsStringLiteralExpr(expr))
        return false;

    struct QualType *canon = type_canonical(ctx, type);
    if (!IsArrayType(canon->base))
        return false;

    struct QualType *src = GetElementType(ctx, expr->type);
    struct QualType *dst = GetElementType(ctx, canon);
    return type_unqual_equals(ctx, src->base, dst->base);
}

static void CheckStringInit(struct ASTContext *ctx, struct Expr *expr, struct QualType **type)
{
    auto string = container_of(expr, struct StringLiteral, expr);
    size_t length = string->value.size + 1;

    struct QualType *canon = type_canonical(ctx, *type);
    if (IsIncompleteArrayType(canon->base)) {
        auto array = type_container_of(canon, struct IncompleteArrayType);
        *type = CreateConstantArrayType(ctx, array->elem, length, array->quals);
    } else {
        assert(IsConstantArrayType(canon->base));
        auto array = type_container_of(canon, struct ConstantArrayType);

        if (array->size < length - 1)
            report_warning(ctx->report, expr->Loc, "initializer-string for char array is too long");
    }

    expr->type = *type;
}

static struct Expr *CompleteInitListSingle(struct ASTContext *ctx, struct Expr *expr, struct QualType *type)
{
    if (IsStringLiteralInit(ctx, expr, type)) {
        CheckStringInit(ctx, expr, &type);
        return expr;
    }

    if (expr->kind == InitListExpr) {
        auto init = container_of(expr, struct InitListExpr, expr);
        if (list_is_singular(&init->inits)) {
            struct Expr *value = list_first_entry(&init->inits, struct Expr, node);
            if (IsStringLiteralInit(ctx, value, type)) {
                CheckStringInit(ctx, value, &type);
                return value;
            }
        }

        return CompleteInitListExpr(ctx, init, type);
    }

    if (!IsAssignmentCompatible(ctx, expr, type)) {
        struct QualType *dst = type_canonical(ctx, type);
        struct QualType *src = type_canonical(ctx, expr->type);
        if (IsNullptrType(dst->base)) {
            report_error(ctx->report, expr->Loc,
                         "initializing '%T' (aka 'nullptr_t') with an expression of incompatible type '%T'", type,
                         expr->type);
        } else if (IsPointerType(src->base) && IsIntegerType(dst->base)) {
            report_error(ctx->report, expr->Loc,
                         "incompatible pointer to integer conversion initializing '%T' with an expression of type '%T'",
                         type, expr->type);
        } else if (IsIntegerType(src->base) && IsPointerType(dst->base)) {
            report_error(ctx->report, expr->Loc,
                         "incompatible integer to pointer conversion initializing '%T' with an expression of type '%T'",
                         type, expr->type);
        } else {
            report_error(ctx->report, expr->Loc, "incompatible types in initialization ('%T' and '%T')", type,
                         expr->type);
        }
        return CreateRecoveryExpr(ctx, expr->Loc);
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
    if (IsStringLiteralInit(ctx, expr, type)) {
        reader_next(src);
        CheckStringInit(ctx, expr, &type);
        return expr;
    }

    if (expr->kind == InitListExpr) {
        reader_next(src);
        return CompleteInitListSingle(ctx, expr, type);
    }

    if (IsAssignmentCompatible(ctx, expr, type)) {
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

        struct QualType *canon = type_canonical(ctx, dst->init->type);
        assert(IsRecordType(canon->base));

        auto record_ty = type_container_of(canon, struct RecordType);
        struct RecordDecl *record = type_record_decl(record_ty);

        if (record->is_union)
            dst->init->field = field;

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

    return mps_to_u64(ival->value);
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
    if (!reader_empty(src)) {
        struct Expr *next = reader_peek(src);
        if (IsStringLiteralInit(ctx, next, init->type)) {
            reader_next(src);
            CheckStringInit(ctx, next, &init->type);
            writer_put(dst, ctx, next);
            return;
        }
    }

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

static void CheckComplexType(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst)
{
    if (list_empty(src->head))
        return;

    if (list_is_singular(src->head)) {
        CheckScalarType(ctx, src, dst);
        return;
    }

    struct QualType *elem = GetElementType(ctx, dst->init->type);
    for (size_t i = 0; i < 2; i++) {
        struct Expr *expr = CheckSubElementType(ctx, src, elem);
        writer_put(dst, ctx, expr);
    }
}

static void CheckListElementTypes(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst, bool top)
{
    struct QualType *canon = type_canonical(ctx, dst->init->type);
    if (top && IsComplexType(canon->base)) {
        CheckComplexType(ctx, src, dst);
    } else if (IsArrayType(canon->base)) {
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

struct Expr *CreateCompoundLiteralExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type,
                                       struct Expr *expr)
{
    if (IsErrorExpr(expr))
        return CreateRecoveryExpr(ctx, Loc);

    auto init = container_of(expr, struct InitListExpr, expr);
    assert(init->kind == InitListExpr);

    struct QualType *canon = type_canonical(ctx, type);
    if (IsVariableArrayType(canon->base)) {
        report_error(ctx->report, Loc, "compound literal cannot be of variable-length array type");
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (IsIncompleteArrayType(canon->base)) {
        struct QualType *elem_ty = GetElementType(ctx, canon);
        type = CreateConstantArrayType(ctx, elem_ty, list_count_nodes(&init->inits), TQ_NONE);
    }

    if (!IsCompleteType(ctx, type->base)) {
        report_error(ctx->report, Loc, "variable has incomplete type '%T'", type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CompoundLiteralExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, type, CompoundLiteralExpr, true, false, false);
    new->init = init;

    return &new->expr;
}

static struct Expr *TemporaryMaterializationConversion(struct ASTContext *ctx, struct Expr *sub)
{
    struct MaterializeTemporaryExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, sub->Loc, sub->type, MaterializeTemporaryExpr, false, false, false);
    new->sub = sub;
    new->IsXValue = true;
    return &new->expr;
}

struct Expr *CreateMemberExpr(struct ASTContext *ctx, struct SrcLoc Loc, bool IsArrow, struct Expr *base,
                              struct sv member)
{
    if (IsErrorExpr(base))
        return CreateRecoveryExpr(ctx, Loc);

    base = FunctionArrayConversion(ctx, base);
    struct QualType *canon = type_canonical(ctx, base->type);

    if (IsArrow) {
        if (!IsPointerType(canon->base)) {
            report_error(ctx->report, Loc, "member reference type '%T' is not a pointer", base->type);
            return CreateRecoveryExpr(ctx, Loc);
        }

        struct QualType *pointee = GetPointeeType(ctx, canon);
        canon = type_canonical(ctx, pointee);
    }

    if (!IsRecordType(canon->base)) {
        report_error(ctx->report, Loc, "member reference base type '%T' is not a structure or union", base->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto record_ty = type_container_of(canon, struct RecordType);
    struct RecordDecl *decl = type_record_decl(record_ty);

    if (!decl) {
        report_error(ctx->report, Loc, "incomplete definition of type '%T'", base->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct ValueDecl *found = record_lookup(decl, member);
    if (!found) {
        report_error(ctx->report, Loc, "no member named '%S' in '%T'", member, base->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct FieldDecl *field = field_canonical(found);
    struct QualType *base_ty = IsArrow ? GetPointeeType(ctx, base->type) : base->type;
    struct QualType *member_ty = type_mergequal(ctx, field->type, base_ty);

    if (!IsArrow && !IsGLValueExpr(base)) {
        base = TemporaryMaterializationConversion(ctx, base);
    }

    bool IsLValue = IsArrow || IsLValueExpr(base);
    bool IsRegister = !IsArrow && IsRegisterExpr(base);

    struct MemberExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, member_ty, MemberExpr, IsLValue, field->bits, IsRegister);

    new->base = base;
    new->member = field;
    new->IsArrow = IsArrow;
    new->IsXValue = !IsArrow && IsXValueExpr(base);

    return &new->expr;
}

struct Expr *CreateVaArgExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *sub, struct QualType *ResultTy)
{
    if (IsErrorExpr(sub))
        return CreateRecoveryExpr(ctx, Loc);

    struct VaArgExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, ResultTy, VaArgExpr, false, false, false);
    new->sub = FunctionArrayConversion(ctx, sub);

    return &new->expr;
}

static void diagnose_atomic_argument(struct ASTContext *ctx, struct Expr *expr, struct QualType *type)
{
    struct Expr *decayed = FunctionArrayConversion(ctx, expr);

    struct QualType *dst = type_canonical(ctx, type);
    struct QualType *src = type_canonical(ctx, decayed->type);

    if (IsPointerType(src->base) && IsIntegerType(dst->base)) {
        report_error(ctx->report, expr->Loc,
                     "incompatible pointer to integer conversion passing '%T' to parameter of type '%T'", expr->type,
                     type);
        return;
    }

    if (IsIntegerType(src->base) && IsPointerType(dst->base)) {
        report_error(ctx->report, expr->Loc,
                     "incompatible integer to pointer conversion passing '%T' to parameter of type '%T'", expr->type,
                     type);
        return;
    }

    report_error(ctx->report, expr->Loc, "passing '%T' to parameter of incompatible type '%T'", expr->type, type);
}

struct Expr *CreateAtomicExpr(struct ASTContext *ctx, struct SrcLoc Loc, enum AtomicOpcode opcode,
                              struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    size_t expected = opcode == AtomicLoad ? 2 : 3;

    if (num_args < expected) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected %zu, have %zu", expected,
                     num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > expected) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected %zu, have %zu", expected,
                     num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct Expr *ptr = list_first_entry(args, struct Expr, node);
    struct Expr *order, *value = nullptr;
    if (opcode == AtomicLoad) {
        order = list_next_entry(ptr, node);
    } else {
        value = list_next_entry(ptr, node);
        order = list_next_entry(value, node);
    }

    if (IsErrorExpr(ptr) || IsErrorExpr(order) || (value && IsErrorExpr(value)))
        return CreateRecoveryExpr(ctx, Loc);

    ptr = FunctionArrayLValueConversion(ctx, ptr);

    struct QualType *canon = type_canonical(ctx, ptr->type);
    if (!IsPointerType(canon->base)) {
        report_error(ctx->report, Loc, "address argument to atomic builtin must be a pointer ('%T' invalid)",
                     ptr->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct QualType *unqual = type_unqual(ctx, GetPointeeType(ctx, canon));
    struct QualType *pointee = type_canonical(ctx, unqual);
    if (!IsCompleteType(ctx, pointee->base)) {
        report_error(ctx->report, ptr->Loc, "incomplete type '%T' where a complete type is required", unqual);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (IsFunctionProtoType(pointee->base) || type_sizeof(ctx, pointee->base) == 0) {
        report_error(ctx->report, Loc,
                     "address argument to atomic builtin must be a pointer to a non-zero-sized object ('%T' invalid)",
                     ptr->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (!IsIntegerType(pointee->base) && !IsPointerType(pointee->base)) {
        report_error(ctx->report, Loc,
                     "address argument to atomic operation must be a pointer to integer or pointer ('%T' invalid)",
                     ptr->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (!IsAssignmentCompatible(ctx, order, GetIntType(ctx))) {
        diagnose_atomic_argument(ctx, order, GetIntType(ctx));
        return CreateRecoveryExpr(ctx, Loc);
    }

    order = TryImplicitConversion(ctx, order, GetIntType(ctx));

    struct APValue *eval = eval_expr(ctx, order);
    if (IsAPInt(eval)) {
        auto ival = container_of(eval, struct APInt, base);
        u64 value = mps_to_u64(ival->value);

        bool valid = (opcode == AtomicLoad) ? value == 0 || value == 1 || value == 2 || value == 5
                                            : value == 0 || value == 3 || value == 5;
        if (!valid)
            report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");
    }

    if (value) {
        if (!IsAssignmentCompatible(ctx, value, unqual)) {
            diagnose_atomic_argument(ctx, value, unqual);
            return CreateRecoveryExpr(ctx, Loc);
        }

        value = TryImplicitConversion(ctx, value, unqual);
    }

    struct AtomicExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, opcode == AtomicLoad ? unqual : GetVoidType(ctx), AtomicExpr, false, false, false);
    new->opcode = opcode;
    new->ptr = ptr;
    new->order = order;
    new->value = value;

    return &new->expr;
}

static struct Expr *NewCastExpr(struct ASTContext *ctx, struct SrcLoc Loc, enum CastKind kind, struct QualType *type,
                                struct Expr *expr)
{
    struct CastExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, type, CStyleCastExpr, false, false, false);
    new->sub = expr;
    new->opcode = kind;
    return &new->expr;
}

struct Expr *CreateCastExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type, struct Expr *expr)
{
    if (IsErrorExpr(expr))
        return CreateRecoveryExpr(ctx, Loc);

    struct QualType *dst = type_canonical(ctx, type);
    if (IsVoidType(dst->base)) {
        expr = IgnoredValueConversions(ctx, expr);
    } else {
        expr = FunctionArrayLValueConversion(ctx, expr);
    }

    struct QualType *src = type_canonical(ctx, expr->type);

    if (IsErrorType(dst->base) || IsErrorType(src->base))
        return CreateRecoveryExpr(ctx, Loc);

    if (type_unqual_equals(ctx, src->base, dst->base))
        return NewCastExpr(ctx, Loc, CE_NoOp, type, expr);

    if (IsNullptrType(dst->base)) {
        if (!IsNullPointerConstant(ctx, expr)) {
            report_error(ctx->report, Loc, "cannot cast an object of type '%T' to 'nullptr_t'", expr->type);
            return CreateRecoveryExpr(ctx, Loc);
        }

        return NewCastExpr(ctx, Loc, CE_NoOp, type, expr);
    }

    if (IsVoidType(dst->base))
        return NewCastExpr(ctx, Loc, CE_ToVoid, type, expr);

    if (IsComplexIntegerType(src->base)) {
        if (IsBoolType(dst->base))
            return NewCastExpr(ctx, Loc, CE_IntegralComplexToBoolean, type, expr);

        if (IsComplexIntegerType(dst->base))
            return NewCastExpr(ctx, Loc, CE_IntegralComplexCast, type, expr);

        if (IsComplexFloatingType(dst->base))
            return NewCastExpr(ctx, Loc, CE_IntegralComplexToFloatingComplex, type, expr);

        if (IsIntegerType(dst->base) || IsFloatingType(dst->base)) {
            struct QualType *elem = GetElementType(ctx, src);
            if (type_unqual_equals(ctx, elem->base, dst->base))
                return NewCastExpr(ctx, Loc, CE_IntegralComplexToReal, type, expr);

            expr = CreateImplicitCastExpr(ctx, CE_IntegralComplexToReal, elem, expr);
            return CreateCastExpr(ctx, Loc, type, expr);
        }

        if (IsPointerType(dst->base)) {
            report_error(ctx->report, Loc, "operand of type '%T' cannot be cast to a pointer type", expr->type);
            return CreateRecoveryExpr(ctx, Loc);
        }
    }

    if (IsComplexFloatingType(src->base)) {
        if (IsBoolType(dst->base))
            return NewCastExpr(ctx, Loc, CE_FloatingComplexToBoolean, type, expr);

        if (IsComplexFloatingType(dst->base))
            return NewCastExpr(ctx, Loc, CE_FloatingComplexCast, type, expr);

        if (IsComplexIntegerType(dst->base))
            return NewCastExpr(ctx, Loc, CE_FloatingComplexToIntegralComplex, type, expr);

        if (IsIntegerType(dst->base) || IsFloatingType(dst->base)) {
            struct QualType *elem = GetElementType(ctx, src);
            if (type_unqual_equals(ctx, elem->base, dst->base))
                return NewCastExpr(ctx, Loc, CE_FloatingComplexToReal, type, expr);

            expr = CreateImplicitCastExpr(ctx, CE_FloatingComplexToReal, elem, expr);
            return CreateCastExpr(ctx, Loc, type, expr);
        }

        if (IsPointerType(dst->base)) {
            report_error(ctx->report, Loc, "operand of type '%T' cannot be cast to a pointer type", expr->type);
            return CreateRecoveryExpr(ctx, Loc);
        }
    }

    if (IsIntegerType(src->base)) {
        if (IsBoolType(dst->base))
            return NewCastExpr(ctx, Loc, CE_IntegralToBoolean, type, expr);

        if (IsIntegerType(dst->base))
            return NewCastExpr(ctx, Loc, CE_IntegralCast, type, expr);

        if (IsFloatingType(dst->base))
            return NewCastExpr(ctx, Loc, CE_IntegralToFloating, type, expr);

        if (IsComplexIntegerType(dst->base)) {
            expr = TryImplicitConversion(ctx, expr, GetElementType(ctx, dst));
            return NewCastExpr(ctx, Loc, CE_IntegralRealToComplex, type, expr);
        }

        if (IsComplexFloatingType(dst->base)) {
            expr = TryImplicitConversion(ctx, expr, GetElementType(ctx, dst));
            return NewCastExpr(ctx, Loc, CE_FloatingRealToComplex, type, expr);
        }

        if (IsPointerType(dst->base))
            return NewCastExpr(ctx, Loc, CE_IntegralToPointer, type, expr);
    }

    if (IsFloatingType(src->base)) {
        if (IsBoolType(dst->base))
            return NewCastExpr(ctx, Loc, CE_FloatingToBoolean, type, expr);

        if (IsFloatingType(dst->base))
            return NewCastExpr(ctx, Loc, CE_FloatingCast, type, expr);

        if (IsIntegerType(dst->base))
            return NewCastExpr(ctx, Loc, CE_FloatingToIntegral, type, expr);

        if (IsComplexFloatingType(dst->base)) {
            expr = TryImplicitConversion(ctx, expr, GetElementType(ctx, dst));
            return NewCastExpr(ctx, Loc, CE_FloatingRealToComplex, type, expr);
        }

        if (IsComplexIntegerType(dst->base)) {
            expr = TryImplicitConversion(ctx, expr, GetElementType(ctx, dst));
            return NewCastExpr(ctx, Loc, CE_IntegralRealToComplex, type, expr);
        }

        if (IsPointerType(dst->base)) {
            report_error(ctx->report, Loc, "operand of type '%T' cannot be cast to a pointer type", expr->type);
            return CreateRecoveryExpr(ctx, Loc);
        }
    }

    if (IsPointerType(src->base)) {
        if (IsPointerType(dst->base))
            return NewCastExpr(ctx, Loc, CE_BitCast, type, expr);

        if (IsBoolType(dst->base))
            return NewCastExpr(ctx, Loc, CE_PointerToBoolean, type, expr);

        if (IsIntegerType(dst->base))
            return NewCastExpr(ctx, Loc, CE_PointerToIntegral, type, expr);

        if (IsFloatingType(dst->base) || IsComplexType(dst->base)) {
            report_error(ctx->report, Loc, "pointer cannot be cast to type '%T'", type);
            return CreateRecoveryExpr(ctx, Loc);
        }
    }

    if (IsNullptrType(src->base)) {
        if (IsPointerType(dst->base))
            return NewCastExpr(ctx, Loc, CE_NullToPointer, type, expr);

        if (IsBoolType(dst->base)) {
            struct QualType *ty_vptr = CreatePointerType(ctx, GetVoidType(ctx));
            expr = NewCastExpr(ctx, Loc, CE_NullToPointer, ty_vptr, expr);
            return NewCastExpr(ctx, Loc, CE_PointerToBoolean, type, expr);
        }

        if (IsArithmeticType(dst->base)) {
            report_error(ctx->report, Loc, "invalid cast from 'nullptr_t' to '%T'", type);
            return CreateRecoveryExpr(ctx, Loc);
        }
    }

    report_error(ctx->report, Loc, "operand of type '%T' where arithmetic or pointer type is required", expr->type);
    return CreateRecoveryExpr(ctx, Loc);
}

static inline struct Expr *NewImplicitCastExpr(struct ASTContext *ctx, struct SrcLoc Loc, enum CastKind kind,
                                               struct QualType *type, struct Expr *sub, bool IsLValue)
{
    struct CastExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, type, ImplicitCastExpr, IsLValue, false, false);
    new->sub = sub;
    new->opcode = kind;
    return &new->expr;
}

struct Expr *CreateImplicitCastExpr(struct ASTContext *ctx, enum CastKind kind, struct QualType *type, struct Expr *sub)
{
    if (IsErrorExpr(sub))
        return CreateRecoveryExpr(ctx, sub->Loc);

    if (kind == CE_LValueToRValue) {
        assert(IsGLValueExpr(sub));
        return NewImplicitCastExpr(ctx, sub->Loc, kind, type, sub, false);
    } else if (kind == CE_ArrayToPointerDecay || kind == CE_FunctionToPointerDecay || kind == CE_ToVoid) {
        return NewImplicitCastExpr(ctx, sub->Loc, kind, type, sub, false);
    } else {
        return NewImplicitCastExpr(ctx, sub->Loc, kind, type, sub, IsLValueExpr(sub));
    }
}

static inline struct Expr *NewArraySubscriptExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *LHS,
                                                 struct Expr *RHS, bool IsRegister, struct QualType *type)
{
    struct ArraySubscriptExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, type, ArraySubscriptExpr, true, false, IsRegister);
    new->LHS = LHS;
    new->RHS = RHS;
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
        return CreateRecoveryExpr(ctx, Loc);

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

static enum BuiltinFunctionClass expr_builtin_function(struct Expr *expr)
{
    if (expr->kind != DeclRefExpr)
        return BuiltinNone;

    auto ref = container_of(expr, struct DeclRefExpr, expr);
    if (ref->decl->kind != FunctionDecl)
        return BuiltinNone;

    auto fn = container_of(ref->decl, struct FunctionDecl, decl);
    struct Attr *attr = attrs_lookup(&fn->attrs, BuiltinAttr);
    if (!attr)
        return BuiltinNone;

    return container_of(attr, struct BuiltinAttr, attr)->builtin;
}

static struct Expr *CreateBuiltinOverflow(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                          struct FunctionProtoType *proto, struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args < 3) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 3, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 3) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 3, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg1 = list_first_entry(args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    arg1 = FunctionArrayLValueConversion(ctx, arg1);
    arg2 = FunctionArrayLValueConversion(ctx, arg2);
    arg3 = FunctionArrayLValueConversion(ctx, arg3);

    struct QualType *LT = type_canonical(ctx, arg1->type);
    if (!IsIntegerType(LT->base)) {
        report_error(ctx->report, arg1->Loc,
                     "operand argument to overflow builtin must be an integer type ('%T' invalid)", arg1->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct QualType *RT = type_canonical(ctx, arg2->type);
    if (!IsIntegerType(RT->base)) {
        report_error(ctx->report, arg2->Loc,
                     "operand argument to overflow builtin must be an integer type ('%T' invalid)", arg2->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct QualType *ResultTy = type_canonical(ctx, arg3->type);
    if (!IsPointerType(ResultTy->base)) {
        report_error(ctx->report, arg3->Loc,
                     "result argument to overflow builtin must be a pointer to a non-const integer type ('%T' invalid)",
                     arg3->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct QualType *pointee = type_canonical(ctx, GetPointeeType(ctx, ResultTy));
    if (!IsIntegerType(pointee->base) || (pointee->quals & TQ_CONST)) {
        report_error(ctx->report, arg3->Loc,
                     "result argument to overflow builtin must be a pointer to a non-const integer type ('%T' invalid)",
                     arg3->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, proto->return_ty, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);

    list_add_tail(&arg1->node, &new->args);
    list_add_tail(&arg2->node, &new->args);
    list_add_tail(&arg3->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinAddressof(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                           struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args == 0) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 1, have 0");
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 1) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 1, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg = list_first_entry(args, struct Expr, node);
    struct QualType *type = CheckAddrOfExpr(ctx, Loc, &arg);

    if (!type)
        return CreateRecoveryExpr(ctx, Loc);

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, type, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&arg->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinAlignDown(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                           struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args < 2) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 2) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg1 = list_first_entry(args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct QualType *operand = arg1->type;
    arg1 = FunctionArrayLValueConversion(ctx, arg1);
    arg2 = FunctionArrayLValueConversion(ctx, arg2);

    struct Type *canon = type_desugar(arg1->type->base);
    if (IsPointerType(canon)) {
        struct QualType *pointee = GetPointeeType(ctx, arg1->type);

        struct Type *canon = type_desugar(pointee->base);
        if (IsFunctionProtoType(canon)) {
            report_error(ctx->report, arg1->Loc, "operand of type '%T' where arithmetic or pointer type is required",
                         operand);
            return CreateRecoveryExpr(ctx, Loc);
        }
    } else if (!IsIntegerType(canon) || IsBoolType(canon) || IsEnumType(canon)) {
        report_error(ctx->report, arg1->Loc, "operand of type '%T' where arithmetic or pointer type is required",
                     operand);
        return CreateRecoveryExpr(ctx, Loc);
    }

    canon = type_desugar(arg2->type->base);
    if (!IsIntegerType(canon) || IsBoolType(canon) || IsEnumType(canon)) {
        report_error(ctx->report, arg2->Loc, "used type '%T' where integer is required", arg2->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct APValue *alignment = eval_expr(ctx, arg2);
    if (IsAPInt(alignment)) {
        auto ivalue = container_of(alignment, struct APInt, base);
        if (mps_sign(ivalue->value) <= 0) {
            report_error(ctx->report, arg2->Loc, "requested alignment must be 1 or greater");
            return CreateRecoveryExpr(ctx, Loc);
        }

        size_t bits = type_bitsof(ctx, canon);
        size_t width = max(bits, zu(ivalue->value.size));

        struct mps value = mps_signed(mps_extend(ivalue->value, width), false);
        struct mps one = mps_new(mpi_new(width, 1, 0), false);
        struct mps maximum = mps_shl_imm_u(one, bits - 1);

        if (mps_gt(value, maximum)) {
            report_error(ctx->report, arg2->Loc, "requested alignment must be %I or smaller", maximum);
            return CreateRecoveryExpr(ctx, Loc);
        }

        if (mps_sign(mps_and(value, mps_sub_imm_u(value, 1)))) {
            report_error(ctx->report, arg2->Loc, "requested alignment is not a power of 2");
            return CreateRecoveryExpr(ctx, Loc);
        }
    }

    arg2 = TryImplicitConversion(ctx, arg2, GetSizeType(ctx));

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, arg1->type, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&arg1->node, &new->args);
    list_add_tail(&arg2->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinAlignUp(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                         struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args < 2) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 2) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg1 = list_first_entry(args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct QualType *operand = arg1->type;
    arg1 = FunctionArrayLValueConversion(ctx, arg1);
    arg2 = FunctionArrayLValueConversion(ctx, arg2);

    struct Type *canon = type_desugar(arg1->type->base);
    if (IsPointerType(canon)) {
        struct QualType *pointee = GetPointeeType(ctx, arg1->type);

        struct Type *canon = type_desugar(pointee->base);
        if (IsFunctionProtoType(canon)) {
            report_error(ctx->report, arg1->Loc, "operand of type '%T' where arithmetic or pointer type is required",
                         operand);
            return CreateRecoveryExpr(ctx, Loc);
        }
    } else if (!IsIntegerType(canon) || IsBoolType(canon) || IsEnumType(canon)) {
        report_error(ctx->report, arg1->Loc, "operand of type '%T' where arithmetic or pointer type is required",
                     operand);
        return CreateRecoveryExpr(ctx, Loc);
    }

    canon = type_desugar(arg2->type->base);
    if (!IsIntegerType(canon) || IsBoolType(canon) || IsEnumType(canon)) {
        report_error(ctx->report, arg2->Loc, "used type '%T' where integer is required", arg2->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct APValue *alignment = eval_expr(ctx, arg2);
    if (IsAPInt(alignment)) {
        auto ivalue = container_of(alignment, struct APInt, base);
        if (mps_sign(ivalue->value) <= 0) {
            report_error(ctx->report, arg2->Loc, "requested alignment must be 1 or greater");
            return CreateRecoveryExpr(ctx, Loc);
        }

        size_t bits = type_bitsof(ctx, canon);
        size_t width = max(bits, zu(ivalue->value.size));

        struct mps value = mps_signed(mps_extend(ivalue->value, width), false);
        struct mps one = mps_new(mpi_new(width, 1, 0), false);
        struct mps maximum = mps_shl_imm_u(one, bits - 1);

        if (mps_gt(value, maximum)) {
            report_error(ctx->report, arg2->Loc, "requested alignment must be %I or smaller", maximum);
            return CreateRecoveryExpr(ctx, Loc);
        }

        if (mps_sign(mps_and(value, mps_sub_imm_u(value, 1)))) {
            report_error(ctx->report, arg2->Loc, "requested alignment is not a power of 2");
            return CreateRecoveryExpr(ctx, Loc);
        }
    }

    arg2 = TryImplicitConversion(ctx, arg2, GetSizeType(ctx));

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, arg1->type, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&arg1->node, &new->args);
    list_add_tail(&arg2->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinArithmeticFence(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                                 struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args < 1) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 1, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 1) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 1, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg = list_first_entry(args, struct Expr, node);
    arg = FunctionArrayLValueConversion(ctx, arg);

    struct QualType *canon = type_canonical(ctx, arg->type);
    if (!IsFloatingType(canon->base)) {
        report_error(ctx->report, arg->Loc,
                     "invalid operand of type '%T' where floating, complex or a vector of such types is required",
                     arg->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, arg->type, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&arg->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinEhReturnDataRegno(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                                   struct FunctionProtoType *proto, struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args < 1) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 1, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 1) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 1, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg = list_first_entry(args, struct Expr, node);

    struct QualType *canon = type_canonical(ctx, arg->type);
    if (!IsIntegerType(canon->base)) {
        report_error(ctx->report, arg->Loc, "argument to '__builtin_eh_return_data_regno' must be a constant integer");
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value)) {
        report_error(ctx->report, arg->Loc, "argument to '__builtin_eh_return_data_regno' must be a constant integer");
        return CreateRecoveryExpr(ctx, Loc);
    }

    arg = FunctionArrayLValueConversion(ctx, arg);

    struct QualType *param = proto_next(ctx, nullptr, proto);
    arg = TryImplicitConversion(ctx, arg, param);

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, proto->return_ty, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&arg->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinAssumeAligned(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                               struct FunctionProtoType *proto, struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args < 2) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 3) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected at most 3, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg1 = list_first_entry(args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    arg1 = FunctionArrayLValueConversion(ctx, arg1);
    arg2 = FunctionArrayLValueConversion(ctx, arg2);

    struct QualType *canon = type_canonical(ctx, arg1->type);
    if (!IsPointerType(canon->base)) {
        report_error(ctx->report, arg1->Loc, "non-pointer argument to '__builtin_assume_aligned' is not allowed");
        return CreateRecoveryExpr(ctx, Loc);
    }

    canon = type_canonical(ctx, arg2->type);
    if (!IsIntegerType(canon->base)) {
        report_error(ctx->report, arg2->Loc, "argument to '__builtin_assume_aligned' must be a constant integer");
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct APValue *alignment = eval_expr(ctx, arg2);
    if (!IsAPInt(alignment)) {
        report_error(ctx->report, arg2->Loc, "argument to '__builtin_assume_aligned' must be a constant integer");
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto ival = container_of(alignment, struct APInt, base);
    if (mps_sign(ival->value) <= 0 || mps_sign(mps_and(ival->value, mps_sub_imm_u(ival->value, 1)))) {
        report_error(ctx->report, arg2->Loc, "requested alignment is not a power of 2");
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct QualType *param = proto_next(ctx, nullptr, proto);
    arg1 = TryImplicitConversion(ctx, arg1, param);

    param = proto_next(ctx, param, proto);
    arg2 = TryImplicitConversion(ctx, arg2, param);

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, proto->return_ty, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);

    list_add_tail(&arg1->node, &new->args);
    list_add_tail(&arg2->node, &new->args);

    if (!list_is_head(&arg3->node, args)) {
        arg3 = FunctionArrayLValueConversion(ctx, arg3);

        struct QualType *size = GetSizeType(ctx);
        if (!IsAssignmentCompatible(ctx, arg3, size)) {
            struct QualType *src = type_canonical(ctx, arg3->type);
            struct QualType *dst = type_canonical(ctx, size);

            if (IsPointerType(src->base)) {
                report_error(ctx->report, arg3->Loc,
                             "incompatible pointer to integer conversion passing '%T' to parameter of type '%T'",
                             arg3->type, dst);
                return CreateRecoveryExpr(ctx, Loc);
            }

            report_error(ctx->report, arg3->Loc, "passing '%T' to parameter of incompatible type '%T'", arg3->type,
                         dst);
            return CreateRecoveryExpr(ctx, Loc);
        }

        arg3 = TryImplicitConversion(ctx, arg3, size);
        list_add_tail(&arg3->node, &new->args);
    }

    return &new->expr;
}

static struct Expr *CreateBuiltinBitreverse(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                            struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args == 0) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 1, have 0");
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 1) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 1, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg = list_first_entry(args, struct Expr, node);
    struct Expr *decayed = FunctionArrayLValueConversion(ctx, arg);

    struct QualType *canon = type_canonical(ctx, decayed->type);
    if (!IsIntegerType(canon->base)) {
        report_error(ctx->report, decayed->Loc, "1st argument must be a scalar integer type (was '%T')", arg->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, decayed->type, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&decayed->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinBswap(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                       struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args == 0) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 1, have 0");
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 1) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 1, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg = list_first_entry(args, struct Expr, node);
    struct Expr *decayed = FunctionArrayLValueConversion(ctx, arg);

    struct QualType *canon = type_canonical(ctx, decayed->type);
    if (!IsIntegerType(canon->base)) {
        report_error(ctx->report, decayed->Loc, "1st argument must be a scalar integer type (was '%T')", arg->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    size_t bits = type_bitsof(ctx, canon->base);
    if (IsBitIntType(canon->base) && bits != 8 && bits % 16 != 0) {
        report_error(ctx->report, decayed->Loc,
                     "_BitInt type '%T' (%zu bits) must be a multiple of 16 bits for byte swapping", decayed->type,
                     bits);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, decayed->type, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&decayed->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinCountZero(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                           struct FunctionProtoType *proto, struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args == 0) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 1, have 0");
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 2) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected at most 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg1 = list_first_entry(args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct Expr *decayed = FunctionArrayConversion(ctx, arg1);

    struct QualType *canon = type_canonical(ctx, decayed->type);
    if (!IsUnsignedIntegerOrEnumerationType(ctx, canon->base)) {
        report_error(ctx->report, decayed->Loc, "1st argument must be a scalar unsigned integer type (was '%T')",
                     arg1->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    LIST_HEAD(casted);
    list_add_tail(&decayed->node, &casted);

    if (!list_is_singular(args)) {
        struct Expr *decayed = FunctionArrayConversion(ctx, arg2);

        struct QualType *promoted = UsualUnaryConversions(ctx, decayed->type);
        if (!IsBuiltinClass(promoted->base, Int)) {
            report_error(ctx->report, decayed->Loc, "2nd argument must be a scalar 'int' type (was '%T')", promoted);
            return CreateRecoveryExpr(ctx, Loc);
        }

        decayed = TryImplicitConversion(ctx, decayed, GetIntType(ctx));
        list_add_tail(&decayed->node, &casted);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, proto->return_ty, CallExpr, false, false, false);

    new->callee = callee;
    list_cut_before(&new->args, &casted, &casted);

    return &new->expr;
}

static struct Expr *CreateBuiltinElementwiseAbs(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                                struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args == 0) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 1, have 0");
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 1) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 1, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg = list_first_entry(args, struct Expr, node);
    struct Expr *value = FunctionArrayLValueConversion(ctx, arg);

    struct QualType *canon = type_canonical(ctx, value->type);
    if (!IsFloatingType(canon->base) && !IsSignedIntegerOrEnumerationType(ctx, canon->base)) {
        report_error(ctx->report, value->Loc,
                     "1st argument must be a scalar or vector of signed integer or floating-point types (was '%T')",
                     value->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, value->type, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&value->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinElementwiseSaturate(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                                     struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args < 2) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 2) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg1 = list_first_entry(args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct Expr *lhs = FunctionArrayLValueConversion(ctx, arg1);
    struct Expr *rhs = FunctionArrayLValueConversion(ctx, arg2);

    struct QualType *canon = type_canonical(ctx, lhs->type);
    if (!IsIntegerType(canon->base)) {
        report_error(ctx->report, lhs->Loc, "1st argument must be a scalar or vector of integer types (was '%T')",
                     lhs->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (!type_unqual_equals(ctx, lhs->type->base, rhs->type->base)) {
        report_error(ctx->report, Loc, "arguments are of different types ('%T' vs '%T')", lhs->type, rhs->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, lhs->type, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&lhs->node, &new->args);
    list_add_tail(&rhs->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinElementwiseBitreverse(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                                       struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args == 0) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 1, have 0");
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 1) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 1, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg = list_first_entry(args, struct Expr, node);
    struct Expr *value = FunctionArrayLValueConversion(ctx, arg);

    struct QualType *canon = type_canonical(ctx, value->type);
    if (!IsIntegerType(canon->base)) {
        report_error(ctx->report, value->Loc, "1st argument must be a scalar or vector of integer types (was '%T')",
                     value->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, value->type, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&value->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinElementwiseClmul(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                                  struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args < 2) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 2) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg1 = list_first_entry(args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct Expr *lhs = FunctionArrayLValueConversion(ctx, arg1);
    struct Expr *rhs = FunctionArrayLValueConversion(ctx, arg2);

    struct QualType *canon = type_canonical(ctx, lhs->type);
    if (!IsIntegerType(canon->base)) {
        report_error(ctx->report, lhs->Loc, "1st argument must be a scalar or vector of integer types (was '%T')",
                     lhs->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (!type_unqual_equals(ctx, lhs->type->base, rhs->type->base)) {
        report_error(ctx->report, Loc, "arguments are of different types ('%T' vs '%T')", lhs->type, rhs->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, lhs->type, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&lhs->node, &new->args);
    list_add_tail(&rhs->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinElementwiseCountZero(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                                      struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args == 0) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 1, have 0");
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 2) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg1 = list_first_entry(args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    struct Expr *value = FunctionArrayLValueConversion(ctx, arg1);

    struct QualType *canon = type_canonical(ctx, value->type);
    if (!IsIntegerType(canon->base)) {
        report_error(ctx->report, value->Loc, "1st argument must be a scalar or vector of integer types (was '%T')",
                     value->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, value->type, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&value->node, &new->args);

    if (!list_is_singular(args)) {
        struct Expr *fallback = FunctionArrayLValueConversion(ctx, arg2);
        if (!type_unqual_equals(ctx, value->type->base, fallback->type->base)) {
            report_error(ctx->report, Loc, "arguments are of different types ('%T' vs '%T')", value->type,
                         fallback->type);
            return CreateRecoveryExpr(ctx, Loc);
        }

        list_add_tail(&fallback->node, &new->args);
    }

    return &new->expr;
}

static struct Expr *CreateBuiltinElementwiseFma(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                                struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args < 3) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 3, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 3) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 3, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg1 = list_first_entry(args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct Expr *value = FunctionArrayLValueConversion(ctx, arg1);
    struct Expr *mul = FunctionArrayLValueConversion(ctx, arg2);
    struct Expr *add = FunctionArrayLValueConversion(ctx, arg3);

    struct QualType *canon = type_canonical(ctx, value->type);
    if (!IsFloatingType(canon->base)) {
        report_error(ctx->report, value->Loc,
                     "1st argument must be a scalar or vector of floating-point types (was '%T')", value->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (!type_unqual_equals(ctx, value->type->base, mul->type->base)) {
        report_error(ctx->report, Loc, "arguments are of different types ('%T' vs '%T')", value->type, mul->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (!type_unqual_equals(ctx, value->type->base, add->type->base)) {
        report_error(ctx->report, Loc, "arguments are of different types ('%T' vs '%T')", value->type, add->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, value->type, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&value->node, &new->args);
    list_add_tail(&mul->node, &new->args);
    list_add_tail(&add->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinElementwiseFunnelShift(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                                        struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args < 3) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 3, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 3) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 3, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg1 = list_first_entry(args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct Expr *lhs = FunctionArrayLValueConversion(ctx, arg1);
    struct Expr *rhs = FunctionArrayLValueConversion(ctx, arg2);
    struct Expr *amount = FunctionArrayLValueConversion(ctx, arg3);

    struct QualType *canon = type_canonical(ctx, lhs->type);
    if (!IsIntegerType(canon->base)) {
        report_error(ctx->report, lhs->Loc, "1st argument must be a scalar or vector of integer types (was '%T')",
                     lhs->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (!type_unqual_equals(ctx, lhs->type->base, rhs->type->base)) {
        report_error(ctx->report, Loc, "arguments are of different types ('%T' vs '%T')", lhs->type, rhs->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (!type_unqual_equals(ctx, lhs->type->base, amount->type->base)) {
        report_error(ctx->report, Loc, "arguments are of different types ('%T' vs '%T')", lhs->type, amount->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, lhs->type, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&lhs->node, &new->args);
    list_add_tail(&rhs->node, &new->args);
    list_add_tail(&amount->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinElementwiseMinMax(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                                   struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args < 2) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 2) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg1 = list_first_entry(args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct Expr *lhs = FunctionArrayLValueConversion(ctx, arg1);
    struct Expr *rhs = FunctionArrayLValueConversion(ctx, arg2);

    struct QualType *canon = type_canonical(ctx, lhs->type);
    if (!IsFloatingType(canon->base) &&
        (!IsIntegerType(canon->base) || IsBoolType(canon->base) || IsEnumType(canon->base))) {
        report_error(ctx->report, lhs->Loc, "1st argument must be a vector, integer or floating-point type (was '%T')",
                     lhs->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (!type_unqual_equals(ctx, lhs->type->base, rhs->type->base)) {
        report_error(ctx->report, Loc, "arguments are of different types ('%T' vs '%T')", lhs->type, rhs->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, lhs->type, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&lhs->node, &new->args);
    list_add_tail(&rhs->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinElementwisePdep(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                                 struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args < 2) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 2) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg1 = list_first_entry(args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct Expr *lhs = FunctionArrayLValueConversion(ctx, arg1);
    struct Expr *rhs = FunctionArrayLValueConversion(ctx, arg2);

    struct QualType *canon = type_canonical(ctx, lhs->type);
    if (!IsIntegerType(canon->base)) {
        report_error(ctx->report, lhs->Loc, "1st argument must be a scalar or vector of integer types (was '%T')",
                     lhs->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (!type_unqual_equals(ctx, lhs->type->base, rhs->type->base)) {
        report_error(ctx->report, Loc, "arguments are of different types ('%T' vs '%T')", lhs->type, rhs->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, lhs->type, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&lhs->node, &new->args);
    list_add_tail(&rhs->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinElementwisePext(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                                 struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args < 2) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 2) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg1 = list_first_entry(args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct Expr *lhs = FunctionArrayLValueConversion(ctx, arg1);
    struct Expr *rhs = FunctionArrayLValueConversion(ctx, arg2);

    struct QualType *canon = type_canonical(ctx, lhs->type);
    if (!IsIntegerType(canon->base)) {
        report_error(ctx->report, lhs->Loc, "1st argument must be a scalar or vector of integer types (was '%T')",
                     lhs->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (!type_unqual_equals(ctx, lhs->type->base, rhs->type->base)) {
        report_error(ctx->report, Loc, "arguments are of different types ('%T' vs '%T')", lhs->type, rhs->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, lhs->type, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&lhs->node, &new->args);
    list_add_tail(&rhs->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinElementwisePopcount(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                                     struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args == 0) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 1, have 0");
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 1) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 1, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg = list_first_entry(args, struct Expr, node);
    struct Expr *value = FunctionArrayLValueConversion(ctx, arg);

    struct QualType *canon = type_canonical(ctx, value->type);
    if (!IsIntegerType(canon->base)) {
        report_error(ctx->report, value->Loc, "1st argument must be a scalar or vector of integer types (was '%T')",
                     value->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, value->type, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&value->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinFpclassify(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                            struct FunctionProtoType *proto, struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args < 6) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 6, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 6) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 6, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, proto->return_ty, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);

    struct Expr *it, *next;
    list_for_each_entry_safe (it, next, args, node) {
        if (list_is_last(&it->node, args)) {
            struct Expr *decayed = FunctionArrayLValueConversion(ctx, it);

            struct QualType *canon = type_canonical(ctx, decayed->type);
            if (!IsFloatingType(canon->base)) {
                report_error(ctx->report, decayed->Loc,
                             "floating point classification requires argument of floating point type (passed in '%T')",
                             decayed->type);
                return CreateRecoveryExpr(ctx, Loc);
            }

            list_add_tail(&decayed->node, &new->args);
            continue;
        }

        struct Expr *decayed = FunctionArrayConversion(ctx, it);
        if (!IsAssignmentCompatible(ctx, decayed, GetIntType(ctx))) {
            struct QualType *canon = type_canonical(ctx, decayed->type);
            if (IsPointerType(canon->base)) {
                report_error(ctx->report, it->Loc,
                             "incompatible pointer to integer conversion passing '%T' to parameter of type 'int'",
                             decayed->type);
            } else {
                report_error(ctx->report, it->Loc, "passing '%T' to parameter of incompatible type 'int'", it->type);
            }
            return CreateRecoveryExpr(ctx, Loc);
        }

        decayed = TryImplicitConversion(ctx, decayed, GetIntType(ctx));
        list_add_tail(&decayed->node, &new->args);
    }

    return &new->expr;
}

static struct Expr *CreateBuiltinInvoke(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *,
                                        struct list_head *args)
{
    if (list_empty(args)) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected at least 1, have 0");
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto callee = list_first_entry(args, struct Expr, node);
    list_del_init(&callee->node);

    return CreateCallExpr(ctx, Loc, callee, args);
}

static struct Expr *CreateBuiltinIsAligned(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                           struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args < 2) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 2) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg1 = list_first_entry(args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct QualType *operand = arg1->type;
    arg1 = FunctionArrayLValueConversion(ctx, arg1);
    arg2 = FunctionArrayLValueConversion(ctx, arg2);

    struct Type *canon = type_desugar(arg1->type->base);
    if (IsPointerType(canon)) {
        struct QualType *pointee = GetPointeeType(ctx, arg1->type);

        struct Type *canon = type_desugar(pointee->base);
        if (IsFunctionProtoType(canon)) {
            report_error(ctx->report, arg1->Loc, "operand of type '%T' where arithmetic or pointer type is required",
                         operand);
            return CreateRecoveryExpr(ctx, Loc);
        }
    } else if (!IsIntegerType(canon) || IsBoolType(canon) || IsEnumType(canon)) {
        report_error(ctx->report, arg1->Loc, "operand of type '%T' where arithmetic or pointer type is required",
                     operand);
        return CreateRecoveryExpr(ctx, Loc);
    }

    canon = type_desugar(arg2->type->base);
    if (!IsIntegerType(canon) || IsBoolType(canon) || IsEnumType(canon)) {
        report_error(ctx->report, arg2->Loc, "used type '%T' where integer is required", arg2->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct APValue *alignment = eval_expr(ctx, arg2);
    if (IsAPInt(alignment)) {
        auto ivalue = container_of(alignment, struct APInt, base);
        if (mps_sign(ivalue->value) <= 0) {
            report_error(ctx->report, arg2->Loc, "requested alignment must be 1 or greater");
            return CreateRecoveryExpr(ctx, Loc);
        }

        size_t bits = type_bitsof(ctx, canon);
        size_t width = max(bits, zu(ivalue->value.size));

        struct mps value = mps_signed(mps_extend(ivalue->value, width), false);
        struct mps one = mps_new(mpi_new(width, 1, 0), false);
        struct mps maximum = mps_shl_imm_u(one, bits - 1);

        if (mps_gt(value, maximum)) {
            report_error(ctx->report, arg2->Loc, "requested alignment must be %I or smaller", maximum);
            return CreateRecoveryExpr(ctx, Loc);
        }

        if (mps_sign(mps_and(value, mps_sub_imm_u(value, 1)))) {
            report_error(ctx->report, arg2->Loc, "requested alignment is not a power of 2");
            return CreateRecoveryExpr(ctx, Loc);
        }
    }

    arg2 = TryImplicitConversion(ctx, arg2, GetSizeType(ctx));

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, GetBoolType(ctx), CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&arg1->node, &new->args);
    list_add_tail(&arg2->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinLaunder(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                         struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args < 1) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 1, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 1) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 1, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg = list_first_entry(args, struct Expr, node);
    arg = FunctionArrayLValueConversion(ctx, arg);

    struct QualType *canon = type_canonical(ctx, arg->type);
    if (!IsPointerType(canon->base)) {
        report_error(ctx->report, arg->Loc, "non-pointer argument to '__builtin_launder' is not allowed");
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct QualType *pointee = GetPointeeType(ctx, canon);
    struct QualType *unqual = type_unqual(ctx, pointee);

    canon = type_canonical(ctx, unqual);
    if (IsVoidType(canon->base)) {
        report_error(ctx->report, arg->Loc, "void pointer argument to '__builtin_launder' is not allowed");
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (IsFunctionProtoType(canon->base)) {
        report_error(ctx->report, arg->Loc, "function pointer argument to '__builtin_launder' is not allowed");
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (!IsCompleteType(ctx, canon->base)) {
        report_error(ctx->report, arg->Loc, "incomplete type '%T' where a complete type is required", unqual);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, arg->type, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&arg->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinFloatClassification(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                                     struct FunctionProtoType *proto, struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args == 0) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 1, have 0");
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 1) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 1, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg = list_first_entry(args, struct Expr, node);
    arg = FunctionArrayLValueConversion(ctx, arg);

    struct QualType *type = type_canonical(ctx, arg->type);
    if (!IsFloatingType(type->base)) {
        report_error(ctx->report, arg->Loc,
                     "floating point classification requires argument of floating point type (passed in '%T')",
                     arg->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, proto->return_ty, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&arg->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinIsfpclass(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                           struct FunctionProtoType *proto, struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args < 2) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 2) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg1 = list_first_entry(args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    arg1 = FunctionArrayLValueConversion(ctx, arg1);
    arg2 = FunctionArrayLValueConversion(ctx, arg2);

    struct QualType *canon = type_canonical(ctx, arg1->type);
    if (!IsFloatingType(canon->base)) {
        report_error(ctx->report, arg1->Loc,
                     "floating point classification requires argument of floating point type (passed in '%T')",
                     arg1->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    canon = type_canonical(ctx, arg2->type);
    if (!IsIntegerType(canon->base)) {
        report_error(ctx->report, arg2->Loc, "argument to '__builtin_isfpclass' must be a constant integer");
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct APValue *value = eval_expr(ctx, arg2);
    if (!IsAPInt(value)) {
        report_error(ctx->report, arg2->Loc, "argument to '__builtin_isfpclass' must be a constant integer");
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto mask = container_of(value, struct APInt, base);
    if (mps_sign(mask->value) < 0 || mps_log2(mask->value) >= 10) {
        report_error(ctx->report, arg2->Loc, "argument value %I is outside the valid range [0, 1023]", mask->value);
        return CreateRecoveryExpr(ctx, Loc);
    }

    arg2 = TryImplicitConversion(ctx, arg2, GetIntType(ctx));

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, proto->return_ty, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&arg1->node, &new->args);
    list_add_tail(&arg2->node, &new->args);
    return &new->expr;
}

static struct Expr *CreateBuiltinFloatCompare(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                              struct FunctionProtoType *proto, struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args < 2) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 2) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg1 = list_first_entry(args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    arg1 = FunctionArrayLValueConversion(ctx, arg1);
    arg2 = FunctionArrayLValueConversion(ctx, arg2);

    struct QualType *LT = type_canonical(ctx, arg1->type);
    struct QualType *RT = type_canonical(ctx, arg2->type);

    if (!IsFloatingType(LT->base) && !IsFloatingType(RT->base)) {
        report_error(ctx->report, Loc, "ordered compare requires two args of floating point type ('%T' and '%T')",
                     arg1->type, arg2->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (!IsArithmeticType(LT->base) || !IsArithmeticType(RT->base)) {
        report_error(ctx->report, Loc, "ordered compare requires two args of floating point type ('%T' and '%T')",
                     arg1->type, arg2->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct QualType *type = UsualArithmeticConversions(ctx, arg1->type, arg2->type);
    arg1 = TryImplicitConversion(ctx, arg1, type);
    arg2 = TryImplicitConversion(ctx, arg2, type);

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, proto->return_ty, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&arg1->node, &new->args);
    list_add_tail(&arg2->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinPopcount(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                          struct FunctionProtoType *proto, struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args == 0) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 1, have 0");
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 1) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 1, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg = list_first_entry(args, struct Expr, node);
    struct Expr *decayed = FunctionArrayConversion(ctx, arg);

    struct QualType *canon = type_canonical(ctx, decayed->type);
    if (!IsUnsignedIntegerOrEnumerationType(ctx, canon->base)) {
        report_error(ctx->report, decayed->Loc, "1st argument must be a scalar unsigned integer type (was '%T')",
                     arg->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, proto->return_ty, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&decayed->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinRotate(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                        struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args < 2) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 2) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 2, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg1 = list_first_entry(args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct Expr *value = FunctionArrayLValueConversion(ctx, arg1);
    struct Expr *amount = FunctionArrayConversion(ctx, arg2);

    struct QualType *canon = type_canonical(ctx, value->type);
    if (!IsUnsignedIntegerOrEnumerationType(ctx, canon->base)) {
        report_error(ctx->report, value->Loc, "1st argument must be a scalar unsigned integer type (was '%T')",
                     arg1->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    canon = type_canonical(ctx, amount->type);
    if (!IsIntegerType(canon->base)) {
        report_error(ctx->report, amount->Loc, "2nd argument must be a scalar integer type (was '%T')", arg2->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, value->type, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&value->node, &new->args);
    list_add_tail(&amount->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinStdcBitFloorCeil(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                                  struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args == 0) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 1, have 0");
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 1) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 1, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg = list_first_entry(args, struct Expr, node);
    struct Expr *decayed = FunctionArrayLValueConversion(ctx, arg);

    struct QualType *canon = type_canonical(ctx, decayed->type);
    if (!IsUnsignedInteger(canon->base) || IsBoolType(canon->base)) {
        report_error(ctx->report, decayed->Loc, "1st argument must be a scalar unsigned integer type (was '%T')",
                     arg->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, decayed->type, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&decayed->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinStdcBitCount(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                              struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args == 0) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 1, have 0");
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 1) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 1, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg = list_first_entry(args, struct Expr, node);
    struct Expr *decayed = FunctionArrayLValueConversion(ctx, arg);

    struct QualType *canon = type_canonical(ctx, decayed->type);
    if (!IsUnsignedInteger(canon->base) || IsBoolType(canon->base)) {
        report_error(ctx->report, decayed->Loc, "1st argument must be a scalar unsigned integer type (was '%T')",
                     arg->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, GetUIntType(ctx), CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&decayed->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinStdcHasSingleBit(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                                  struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args == 0) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 1, have 0");
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 1) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 1, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg = list_first_entry(args, struct Expr, node);
    struct Expr *decayed = FunctionArrayLValueConversion(ctx, arg);

    struct QualType *canon = type_canonical(ctx, decayed->type);
    if (!IsUnsignedInteger(canon->base) || IsBoolType(canon->base)) {
        report_error(ctx->report, decayed->Loc, "1st argument must be a scalar unsigned integer type (was '%T')",
                     arg->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, GetBoolType(ctx), CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&decayed->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinClassifyType(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                              struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args == 0) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 1, have 0");
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 1) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 1, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg = list_first_entry(args, struct Expr, node);
    arg = FunctionArrayLValueConversion(ctx, arg);

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, GetIntType(ctx), CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&arg->node, &new->args);

    return &new->expr;
}

static struct Expr *CreateBuiltinConstantP(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee,
                                           struct list_head *args)
{
    size_t num_args = list_count_nodes(args);
    if (num_args == 0) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected 1, have 0");
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (num_args > 1) {
        report_error(ctx->report, Loc, "too many arguments to function call, expected 1, have %zu", num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto arg = list_first_entry(args, struct Expr, node);
    arg = FunctionArrayLValueConversion(ctx, arg);

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, GetIntType(ctx), CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);
    list_add_tail(&arg->node, &new->args);

    return &new->expr;
}

static bool CheckBuiltinExpectWithProbability(struct ASTContext *ctx, struct Expr *expr)
{
    struct APValue *value = eval_expr(ctx, expr);
    if (!IsAPFloat(value)) {
        report_error(
            ctx->report, expr->Loc,
            "probability argument to __builtin_expect_with_probability must be constant floating-point expression");
        return false;
    }

    struct mps one = u64_to_mps(1);
    struct mpf minimum = f64_to_mpf(0.0, mpf_f64);
    struct mpf maximum = mps_to_mpf(one, mpf_f64);

    auto fvalue = container_of(value, struct APFloat, base);
    if (!mpf_oge(fvalue->value, minimum) || !mpf_ole(fvalue->value, maximum)) {
        report_error(ctx->report, expr->Loc,
                     "probability argument to __builtin_expect_with_probability is outside the range [0.0, 1.0]");
        return false;
    }

    return true;
}

static bool CheckBuiltinObjectSize(struct ASTContext *ctx, struct Expr *expr, enum BuiltinFunctionClass builtin)
{
    const char *name = (builtin == BuiltinObjectSize ? "__builtin_object_size" : "__builtin_dynamic_object_size");

    struct QualType *canon = type_canonical(ctx, expr->type);
    if (!IsIntegerType(canon->base)) {
        report_error(ctx->report, expr->Loc, "argument to '%s' must be a constant integer", name);
        return false;
    }

    struct APValue *value = eval_expr(ctx, expr);
    if (!IsAPInt(value)) {
        report_error(ctx->report, expr->Loc, "argument to '%s' must be a constant integer", name);
        return false;
    }

    auto ivalue = container_of(value, struct APInt, base);
    if (mps_sign(ivalue->value) < 0 || mps_log2(ivalue->value) >= 2) {
        report_error(ctx->report, expr->Loc, "argument value %I is outside the valid range [0, 3]", ivalue->value);
        return false;
    }

    return true;
}

struct Expr *CreateCallExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee, struct list_head *args)
{
    if (IsErrorExpr(callee))
        return CreateRecoveryExpr(ctx, Loc);

    struct QualType *canon = type_canonical(ctx, callee->type);
    if (IsPointerType(canon->base)) {
        canon = GetPointeeType(ctx, canon);
        canon = type_canonical(ctx, canon);
    }

    auto proto = type_container_of(canon, struct FunctionProtoType);
    if (proto->kind != FunctionProto) {
        report_error(ctx->report, callee->Loc, "called object type '%T' is not a function or function pointer",
                     callee->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    enum BuiltinFunctionClass builtin = expr_builtin_function(callee);
    switch (builtin) {
    case BuiltinArithmeticFence:
        return CreateBuiltinArithmeticFence(ctx, Loc, callee, args);
    case BuiltinEhReturnDataRegno:
        return CreateBuiltinEhReturnDataRegno(ctx, Loc, callee, proto, args);
    case BuiltinLaunder:
        return CreateBuiltinLaunder(ctx, Loc, callee, args);
    case BuiltinOperatorDelete:
        report_error(ctx->report, callee->Loc, "'__builtin_operator_delete' is only available in C++");
        return CreateRecoveryExpr(ctx, Loc);
    case BuiltinOperatorNew:
        report_error(ctx->report, callee->Loc, "'__builtin_operator_new' is only available in C++");
        return CreateRecoveryExpr(ctx, Loc);
    default:
        break;
    }

    if (proto->is_vararg) {
        switch (builtin) {
        case BuiltinAddOverflow:
            return CreateBuiltinOverflow(ctx, Loc, callee, proto, args);
        case BuiltinAddressof:
            return CreateBuiltinAddressof(ctx, Loc, callee, args);
        case BuiltinAlignDown:
            return CreateBuiltinAlignDown(ctx, Loc, callee, args);
        case BuiltinAlignUp:
            return CreateBuiltinAlignUp(ctx, Loc, callee, args);
        case BuiltinAssumeAligned:
            return CreateBuiltinAssumeAligned(ctx, Loc, callee, proto, args);
        case BuiltinBitreverse:
            return CreateBuiltinBitreverse(ctx, Loc, callee, args);
        case BuiltinBswap:
            return CreateBuiltinBswap(ctx, Loc, callee, args);
        case BuiltinClassifyType:
            return CreateBuiltinClassifyType(ctx, Loc, callee, args);
        case BuiltinClz:
        case BuiltinCtz:
            return CreateBuiltinCountZero(ctx, Loc, callee, proto, args);
        case BuiltinConstantP:
            return CreateBuiltinConstantP(ctx, Loc, callee, args);
        case BuiltinElementwiseAbs:
            return CreateBuiltinElementwiseAbs(ctx, Loc, callee, args);
        case BuiltinElementwiseAddSat:
        case BuiltinElementwiseSubSat:
            return CreateBuiltinElementwiseSaturate(ctx, Loc, callee, args);
        case BuiltinElementwiseBitreverse:
            return CreateBuiltinElementwiseBitreverse(ctx, Loc, callee, args);
        case BuiltinElementwiseClmul:
            return CreateBuiltinElementwiseClmul(ctx, Loc, callee, args);
        case BuiltinElementwiseClz:
        case BuiltinElementwiseCtz:
            return CreateBuiltinElementwiseCountZero(ctx, Loc, callee, args);
        case BuiltinElementwiseFma:
            return CreateBuiltinElementwiseFma(ctx, Loc, callee, args);
        case BuiltinElementwiseFshl:
        case BuiltinElementwiseFshr:
            return CreateBuiltinElementwiseFunnelShift(ctx, Loc, callee, args);
        case BuiltinElementwiseMax:
        case BuiltinElementwiseMin:
            return CreateBuiltinElementwiseMinMax(ctx, Loc, callee, args);
        case BuiltinElementwisePdep:
            return CreateBuiltinElementwisePdep(ctx, Loc, callee, args);
        case BuiltinElementwisePext:
            return CreateBuiltinElementwisePext(ctx, Loc, callee, args);
        case BuiltinElementwisePopcount:
            return CreateBuiltinElementwisePopcount(ctx, Loc, callee, args);
        case BuiltinFpclassify:
            return CreateBuiltinFpclassify(ctx, Loc, callee, proto, args);
        case BuiltinInvoke:
            return CreateBuiltinInvoke(ctx, Loc, callee, args);
        case BuiltinIsAligned:
            return CreateBuiltinIsAligned(ctx, Loc, callee, args);
        case BuiltinIsfinite:
            return CreateBuiltinFloatClassification(ctx, Loc, callee, proto, args);
        case BuiltinIsfpclass:
            return CreateBuiltinIsfpclass(ctx, Loc, callee, proto, args);
        case BuiltinIsgreater:
        case BuiltinIsgreaterequal:
            return CreateBuiltinFloatCompare(ctx, Loc, callee, proto, args);
        case BuiltinIsinf:
        case BuiltinIsinfSign:
            return CreateBuiltinFloatClassification(ctx, Loc, callee, proto, args);
        case BuiltinIsless:
        case BuiltinIslessequal:
        case BuiltinIslessgreater:
            return CreateBuiltinFloatCompare(ctx, Loc, callee, proto, args);
        case BuiltinIsnan:
        case BuiltinIsnormal:
        case BuiltinIssignaling:
        case BuiltinIssubnormal:
            return CreateBuiltinFloatClassification(ctx, Loc, callee, proto, args);
        case BuiltinIsunordered:
            return CreateBuiltinFloatCompare(ctx, Loc, callee, proto, args);
        case BuiltinIszero:
            return CreateBuiltinFloatClassification(ctx, Loc, callee, proto, args);
        case BuiltinMulOverflow:
            return CreateBuiltinOverflow(ctx, Loc, callee, proto, args);
        case BuiltinPopcount:
            return CreateBuiltinPopcount(ctx, Loc, callee, proto, args);
        case BuiltinRotateLeft:
        case BuiltinRotateRight:
            return CreateBuiltinRotate(ctx, Loc, callee, args);
        case BuiltinSignbit:
            return CreateBuiltinFloatClassification(ctx, Loc, callee, proto, args);
        case BuiltinStdcBitCeil:
        case BuiltinStdcBitFloor:
            return CreateBuiltinStdcBitFloorCeil(ctx, Loc, callee, args);
        case BuiltinStdcBitWidth:
        case BuiltinStdcCountOnes:
        case BuiltinStdcCountZeros:
        case BuiltinStdcFirstLeadingOne:
        case BuiltinStdcFirstLeadingZero:
        case BuiltinStdcFirstTrailingOne:
        case BuiltinStdcFirstTrailingZero:
            return CreateBuiltinStdcBitCount(ctx, Loc, callee, args);
        case BuiltinStdcHasSingleBit:
            return CreateBuiltinStdcHasSingleBit(ctx, Loc, callee, args);
        case BuiltinStdcLeadingOnes:
        case BuiltinStdcLeadingZeros:
        case BuiltinStdcTrailingOnes:
        case BuiltinStdcTrailingZeros:
            return CreateBuiltinStdcBitCount(ctx, Loc, callee, args);
        case BuiltinSubOverflow:
            return CreateBuiltinOverflow(ctx, Loc, callee, proto, args);
        default:
            break;
        }
    }

    size_t num_args = list_count_nodes(args);
    size_t num_params = proto->num_params;

    if (!proto->is_vararg) {
        if (num_args < num_params) {
            report_error(ctx->report, Loc, "too few arguments to function call, expected %zu, have %zu", num_params,
                         num_args);
            return CreateRecoveryExpr(ctx, Loc);
        } else if (num_args > num_params) {
            report_error(ctx->report, Loc, "too many arguments to function call, expected %zu, have %zu", num_params,
                         num_args);
            return CreateRecoveryExpr(ctx, Loc);
        }
    } else if (num_args < num_params) {
        report_error(ctx->report, Loc, "Too few arguments to function call, expected at least %zu, have %zu",
                     num_params, num_args);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, proto->return_ty, CallExpr, false, false, false);

    new->callee = callee;
    INIT_LIST_HEAD(&new->args);

    size_t i = 0;
    struct QualType *param = nullptr;

    struct Expr *it, *next;
    list_for_each_entry_safe (it, next, args, node) {
        struct Expr *decayed = FunctionArrayConversion(ctx, it);

        bool is_vaarg = (i++ >= num_params);
        if (!is_vaarg) {
            param = proto_next(ctx, param, proto);
            if (IsExprDiscardsQualifiers(ctx, param, decayed->type)) {
                report_warning(ctx->report, decayed->Loc, "passing '%T' to parameter of type '%T' discards qualifiers",
                               decayed->type, param);
            }

            if (!IsAssignmentCompatible(ctx, decayed, param)) {
                struct QualType *dst = type_canonical(ctx, param);
                struct QualType *src = type_canonical(ctx, decayed->type);

                if (IsPointerType(src->base) && IsIntegerType(dst->base)) {
                    report_error(ctx->report, decayed->Loc,
                                 "incompatible pointer to integer conversion passing '%T' to parameter of type '%T'",
                                 decayed->type, param);
                } else if (IsIntegerType(src->base) && IsPointerType(dst->base)) {
                    report_error(ctx->report, decayed->Loc,
                                 "incompatible integer to pointer conversion passing '%T' to parameter of type '%T'",
                                 decayed->type, param);
                } else {
                    report_error(ctx->report, decayed->Loc, "passing '%T' to parameter of incompatible type '%T'",
                                 decayed->type, param);
                }

                return CreateRecoveryExpr(ctx, Loc);
            }

            decayed = TryImplicitConversion(ctx, decayed, param);
        } else {
            struct QualType *promoted = UsualUnaryConversions(ctx, decayed->type);
            if (IsBuiltinClass(promoted->base, Float)) {
                promoted = GetDoubleType(ctx);
            }

            decayed = TryImplicitConversion(ctx, decayed, promoted);
        }

        switch (builtin) {
        case BuiltinExpectWithProbability:
            if (i != 3 || CheckBuiltinExpectWithProbability(ctx, decayed))
                break;

            return CreateRecoveryExpr(ctx, Loc);

        case BuiltinObjectSize:
        case BuiltinDynamicObjectSize:
            if (i != 2 || CheckBuiltinObjectSize(ctx, it, builtin))
                break;

            return CreateRecoveryExpr(ctx, Loc);

        default:
            break;
        }

        list_add_tail(&decayed->node, &new->args);
    }

    return &new->expr;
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

struct Expr *CreateUnaryExprOrTypeTraitExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *SubExpr,
                                            struct QualType *SubType, bool IsSizeof)
{
    if (SubExpr && IsErrorExpr(SubExpr))
        return CreateRecoveryExpr(ctx, Loc);

    const char *keyword = IsSizeof ? "sizeof" : "alignof";
    struct QualType *type = SubType ? SubType : SubExpr->type;

    struct QualType *canon = type_canonical(ctx, type);
    if (IsVoidType(canon->base)) {
        report_warning(ctx->report, Loc, "invalid application of '%s' to a void type", keyword);
    } else if (IsFunctionProtoType(canon->base)) {
        report_warning(ctx->report, Loc, "invalid application of '%s' to a function type", keyword);
    } else if (!IsSizeof && IsIncompleteArrayType(canon->base)) {
        report_warning(ctx->report, Loc, "'%s' on an incomplete array type is a C2y extension", keyword);
    } else if (!IsCompleteType(ctx, type->base)) {
        report_error(ctx->report, Loc, "invalid application of '%s' to an incomplete type '%T'", keyword, type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (SubExpr != nullptr) {
        if (IsBitfieldExpr(SubExpr)) {
            report_error(ctx->report, Loc, "invalid application of '%s' to bit-field", keyword);
            return CreateRecoveryExpr(ctx, Loc);
        }

        if (!IsSizeof) {
            report_warning(ctx->report, Loc, "'alignof' applied to an expression is a GNU extension");
        }
    }

    struct UnaryExprOrTypeTraitExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, GetSizeType(ctx), UnaryExprOrTypeTraitExpr, false, false, false);
    new->IsSizeof = IsSizeof;
    new->SubExpr = SubExpr;
    new->SubType = SubType;

    return &new->expr;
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
    expr_init(&new->expr, Loc, GetSizeType(ctx), OffsetOfExpr, false, false, false);
    new->base = base;
    list_cut_before(&new->nodes, nodes, nodes);
    return &new->expr;
}

static inline void InitAPValue(struct APValue *value, enum APValueKind kind)
{
    value->kind = kind;
}

struct APValue *CreateAPInvalid(struct ASTContext *ctx)
{
    struct APValue *new = arena_bump(&ctx->arena, sizeof *new);
    InitAPValue(new, APV_Invalid);
    return new;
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
    struct QualType *canon = type_canonical(ctx, expr->type);
    if (!IsIntegerType(canon->base)) {
        report_error(ctx->report, expr->Loc, "integer constant expression must have integer type, not '%T'",
                     expr->type);
        return nullptr;
    }

    struct APValue *value = eval_expr(ctx, expr);
    if (!IsAPInt(value)) {
        report_error(ctx->report, expr->Loc, "expression is not an integer constant expression");
        return nullptr;
    }

    return container_of(value, struct APInt, base);
}

bool IntegerValueEquals(struct APInt *a, struct APInt *b)
{
    if (mps_sign(a->value) != mps_sign(b->value))
        return false;

    struct mps lhs = mps_extend(a->value, 128);
    struct mps rhs = mps_extend(b->value, 128);
    return mpi_eq(lhs.mpi, rhs.mpi);
}

static inline struct APValue *apint_mps(struct ASTContext *ctx, struct Type *type, struct mps value)
{
    return CreateAPInt(ctx, apint_cast(ctx, value, type));
}

static inline struct APValue *apint_mpi(struct ASTContext *ctx, struct Type *type, struct mpi value)
{
    return apint_mps(ctx, type, mps_new(value, false));
}

static inline struct APValue *apint_u64(struct ASTContext *ctx, struct Type *type, u64 value)
{
    return apint_mpi(ctx, type, u64_to_mpi(value));
}

struct APValue *CreateAPFloat(struct ASTContext *ctx, struct mpf value)
{
    struct APFloat *new = arena_bump(&ctx->arena, sizeof(struct APFloat));
    InitAPValue(&new->base, APV_Float);
    new->value = value;
    return &new->base;
}

struct APValue *CreateAPComplexInt(struct ASTContext *ctx, struct mps real, struct mps imag)
{
    assert(real.size == imag.size && real.sign == imag.sign);

    struct APComplexInt *new = arena_bump(&ctx->arena, sizeof *new);
    InitAPValue(&new->base, APV_ComplexInt);
    new->real = real;
    new->imag = imag;
    return &new->base;
}

struct APValue *CreateAPComplexFloat(struct ASTContext *ctx, struct mpf real, struct mpf imag)
{
    assert(real.exponent.size == imag.exponent.size && real.mantissa.size == imag.mantissa.size);

    struct APComplexFloat *new = arena_bump(&ctx->arena, sizeof *new);
    InitAPValue(&new->base, APV_ComplexFloat);
    new->real = real;
    new->imag = imag;
    return &new->base;
}

struct APValue *CreateAPString(struct ASTContext *ctx, struct sv value, size_t offset)
{
    struct APString *new = arena_bump(&ctx->arena, sizeof *new);
    InitAPValue(&new->base, APV_String);
    new->value = value;
    new->offset = offset;
    return &new->base;
}

struct APValue *CreateAPWideString(struct ASTContext *ctx, struct sv value, size_t offset)
{
    struct APWideString *new = arena_bump(&ctx->arena, sizeof *new);
    InitAPValue(&new->base, APV_WideString);
    new->value = value;
    new->offset = offset;
    return &new->base;
}

struct APValue *CreateAPArray(struct ASTContext *ctx, size_t count)
{
    struct APArray *new = arena_bump(&ctx->arena, struct_size(new, elems, count));
    InitAPValue(&new->base, APV_Array);
    new->count = count;
    return &new->base;
}

struct APValue *CreateAPStruct(struct ASTContext *ctx, size_t count)
{
    struct APStruct *new = arena_bump(&ctx->arena, struct_size(new, fields, count));
    InitAPValue(&new->base, APV_Struct);
    new->count = count;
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

struct APValue *CreateAPLValue(struct ASTContext *ctx, struct ValueDecl *symbol, size_t offset)
{
    struct APLValue *new = arena_bump(&ctx->arena, sizeof(struct APLValue));
    InitAPValue(&new->base, APV_LValue);
    new->symbol = symbol;
    new->offset = offset;
    return &new->base;
}

bool IsAPZero(struct APValue *value)
{
    switch (value->kind) {
    case APV_Int: {
        auto derived = container_of(value, struct APInt, base);
        return !mps_sign(derived->value);
    }

    case APV_Float: {
        auto derived = container_of(value, struct APFloat, base);
        return !mpf_sign(derived->value);
    }

    case APV_ComplexInt: {
        auto derived = container_of(value, struct APComplexInt, base);
        return !mps_sign(derived->real) && !mps_sign(derived->imag);
    }

    case APV_ComplexFloat: {
        auto derived = container_of(value, struct APComplexFloat, base);
        return mpf_iszero(derived->real) && mpf_iszero(derived->imag);
    }

    case APV_Array: {
        auto derived = container_of(value, struct APArray, base);
        for (size_t i = 0; i < derived->count; i++) {
            if (!IsAPZero(derived->elems[i]))
                return false;
        }
        return true;
    }

    case APV_Struct: {
        auto derived = container_of(value, struct APStruct, base);
        for (size_t i = 0; i < derived->count; i++) {
            if (!IsAPZero(derived->fields[i]))
                return false;
        }
        return true;
    }

    case APV_Union: {
        auto derived = container_of(value, struct APUnion, base);
        return !derived->field || IsAPZero(derived->value);
    }

    default:
        return false;
    }
}

bool IsAPConst(struct APValue *value)
{
    switch (value->kind) {
    case APV_Int:
    case APV_Float:
    case APV_ComplexInt:
    case APV_ComplexFloat:
    case APV_String:
    case APV_WideString:
        return true;

    case APV_Array: {
        auto derived = container_of(value, struct APArray, base);
        for (size_t i = 0; i < derived->count; i++) {
            if (!IsAPConst(derived->elems[i]))
                return false;
        }
        return true;
    }

    case APV_Struct: {
        auto derived = container_of(value, struct APStruct, base);
        for (size_t i = 0; i < derived->count; i++) {
            if (!IsAPConst(derived->fields[i]))
                return false;
        }
        return true;
    }

    case APV_Union: {
        auto derived = container_of(value, struct APUnion, base);
        return !derived->field || IsAPConst(derived->value);
    }

    case APV_LValue: {
        auto derived = container_of(value, struct APLValue, base);
        if (derived->symbol && derived->symbol->kind == FunctionDecl)
            return true;

        return derived->symbol && !IsLocalStorage(derived->symbol);
    }

    default:
        return false;
    }
}

static struct APValue *APValue_Zero(struct ASTContext *ctx, struct Type *type)
{
    struct Type *canon = type_desugar(type);

    if (IsComplexType(canon)) {
        auto complex = container_of(canon, struct ComplexType, type);
        if (IsIntegerType(complex->elem->base)) {
            struct mps zero = apint_cast(ctx, u64_to_mps(0), complex->elem->base);
            return CreateAPComplexInt(ctx, zero, zero);
        }

        struct mpf zero = f64_to_mpf(0.0, type_float_semantics(ctx, complex->elem->base));
        return CreateAPComplexFloat(ctx, zero, zero);
    }

    if (IsPointerType(canon))
        return apint_u64(ctx, GetUIntPtrType(ctx)->base, 0);

    if (IsIntegerType(canon))
        return apint_u64(ctx, canon, 0);

    if (IsFloatingType(canon)) {
        struct mpf_type semantics = type_float_semantics(ctx, canon);
        return CreateAPFloat(ctx, f64_to_mpf(0.0, semantics));
    }

    if (IsArrayType(canon)) {
        auto arr_ty = container_of(canon, struct ConstantArrayType, type);

        struct APValue *value = CreateAPArray(ctx, arr_ty->size);
        auto arr = container_of(value, struct APArray, base);

        for (size_t i = 0; i < arr_ty->size; i++) {
            arr->elems[i] = APValue_Zero(ctx, arr_ty->elem->base);
        }

        return value;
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
            struct APValue *result = CreateAPStruct(ctx, record->num_fields);
            auto derived = container_of(result, struct APStruct, base);

            struct ValueDecl *it = nullptr;
            while ((it = record_next(it, record))) {
                if (it->kind == FieldDecl) {
                    auto field = container_of(it, struct FieldDecl, vdecl);
                    derived->fields[field->index] = APValue_Zero(ctx, field->type->base);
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
            auto derived = container_of(record, struct APStruct, base);
            if (end) {
                derived->fields[head->index] = value;
                return;
            }

            record = derived->fields[head->index];
        } else {
            auto derived = container_of(record, struct APUnion, base);
            if (end) {
                derived->field = head;
                derived->value = value;
                return;
            }

            if (derived->field != head) {
                derived->field = head;
                derived->value = APValue_Zero(ctx, head->type->base);
            }

            record = derived->value;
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
            struct APValue *v = eval_expr(ctx, it);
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

            struct APValue *v = eval_expr(ctx, it);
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

static struct APValue *eval_init_complex(struct ASTContext *ctx, struct InitListExpr *init)
{
    if (list_empty(&init->inits))
        return APValue_Zero(ctx, init->type->base);

    auto first = list_first_entry(&init->inits, struct Expr, node);
    struct APValue *real = eval_expr(ctx, first);

    if (list_is_singular(&init->inits))
        return real;

    auto second = list_next_entry(first, node);
    struct APValue *imag = eval_expr(ctx, second);

    struct QualType *canon = type_canonical(ctx, init->type);
    if (IsComplexIntegerType(canon->base)) {
        if (!IsAPInt(real) || !IsAPInt(imag))
            return CreateAPInvalid(ctx);

        auto a = container_of(real, struct APInt, base);
        auto b = container_of(imag, struct APInt, base);
        return CreateAPComplexInt(ctx, a->value, b->value);
    }

    if (IsComplexFloatingType(canon->base)) {
        if (!IsAPFloat(real) || !IsAPFloat(imag))
            return CreateAPInvalid(ctx);

        auto a = container_of(real, struct APFloat, base);
        auto b = container_of(imag, struct APFloat, base);
        return CreateAPComplexFloat(ctx, a->value, b->value);
    }

    unreachable();
}

static struct APValue *eval_unary_expr_or_type_trait(struct ASTContext *ctx, struct UnaryExprOrTypeTraitExpr *expr)
{
    struct QualType *type = expr->SubType ? expr->SubType : expr->SubExpr->type;
    size_t value = expr->IsSizeof ? type_sizeof(ctx, type->base) : type_alignof(ctx, type->base);
    return apint_u64(ctx, GetSizeType(ctx)->base, value);
}

static struct APValue *eval_lvalue_address(struct ASTContext *ctx, struct Expr *expr)
{
    expr = expr_unsugar(expr);
    if (expr->kind == DeclRefExpr) {
        auto ref = container_of(expr, struct DeclRefExpr, expr);
        return CreateAPLValue(ctx, ref->decl, 0);
    }

    if (expr->kind == UnaryExpr) {
        auto unary = container_of(expr, struct UnaryExpr, expr);
        if (unary->opcode != UE_Deref)
            return CreateAPInvalid(ctx);

        return eval_expr(ctx, unary->sub);
    }

    if (expr->kind == CStyleCastExpr || expr->kind == ImplicitCastExpr) {
        auto cast = container_of(expr, struct CastExpr, expr);
        if (cast->opcode != CE_NoOp)
            return CreateAPInvalid(ctx);

        return eval_lvalue_address(ctx, cast->sub);
    }

    if (expr->kind == MemberExpr) {
        auto member = container_of(expr, struct MemberExpr, expr);

        struct APValue *address;
        struct QualType *type = member->base->type;

        if (member->IsArrow) {
            address = eval_expr(ctx, member->base);
            type = GetPointeeType(ctx, type);
        } else {
            address = eval_lvalue_address(ctx, member->base);
        }

        if (!IsAPLValue(address))
            return CreateAPInvalid(ctx);

        struct QualType *canon = type_canonical(ctx, type);
        if (!IsRecordType(canon->base))
            return CreateAPInvalid(ctx);

        auto record_ty = type_container_of(canon, struct RecordType);
        struct RecordDecl *record = type_record_decl(record_ty);

        struct ValueDecl *decl = record_lookup(record, member->member->symbol);
        size_t offset = record_offset(ctx, record, decl);

        auto lvalue = container_of(address, struct APLValue, base);
        return CreateAPLValue(ctx, lvalue->symbol, lvalue->offset + offset);
    }

    if (expr->kind == ArraySubscriptExpr) {
        auto subscript = container_of(expr, struct ArraySubscriptExpr, expr);

        struct Expr *addr;
        struct Expr *index;
        if (IsPointerExpr(ctx, subscript->LHS)) {
            addr = subscript->LHS;
            index = subscript->RHS;
        } else {
            addr = subscript->RHS;
            index = subscript->LHS;
        }

        struct APValue *address = eval_expr(ctx, addr);
        if (!IsAPLValue(address))
            return CreateAPInvalid(ctx);

        struct APValue *value = eval_expr(ctx, index);
        if (!IsAPInt(value))
            return CreateAPInvalid(ctx);

        auto ival = container_of(value, struct APInt, base);
        if (mps_sign(ival->value) < 0)
            return CreateAPInvalid(ctx);

        if (zu(mps_log2(ival->value)) >= sizeof(size_t) * 8)
            return CreateAPInvalid(ctx);

        size_t elem = type_sizeof(ctx, subscript->type->base);
        size_t offset = elem * mps_to_u64(ival->value);

        auto lvalue = container_of(address, struct APLValue, base);
        return CreateAPLValue(ctx, lvalue->symbol, lvalue->offset + offset);
    }

    return CreateAPInvalid(ctx);
}

static struct APValue *eval_unary_expr(struct ASTContext *ctx, struct UnaryExpr *expr)
{
    if (expr->opcode == UE_AddrOf)
        return eval_lvalue_address(ctx, expr->sub);

    struct APValue *value = eval_expr(ctx, expr->sub);
    if (IsAPInt(value)) {
        auto ival = container_of(value, struct APInt, base);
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

    if (IsAPFloat(value)) {
        auto fval = container_of(value, struct APFloat, base);
        switch (expr->opcode) {
        case UE_Plus:
            return CreateAPFloat(ctx, fval->value);
        case UE_Minus:
            return CreateAPFloat(ctx, mpf_neg(fval->value));
        case UE_LNot:
            return apint_u64(ctx, expr->type->base, !mpf_sign(fval->value));
        default:
            return CreateAPInvalid(ctx);
        }
    }

    if (IsAPComplexInt(value)) {
        auto complex = container_of(value, struct APComplexInt, base);
        switch (expr->opcode) {
        case UE_Plus:
            return value;
        case UE_Minus:
            return CreateAPComplexInt(ctx, mps_neg(complex->real), mps_neg(complex->imag));
        case UE_Not:
            return CreateAPComplexInt(ctx, complex->real, mps_neg(complex->imag));
        case UE_LNot:
            return apint_u64(ctx, expr->type->base, IsAPZero(value));
        default:
            return CreateAPInvalid(ctx);
        }
    }

    if (IsAPComplexFloat(value)) {
        auto complex = container_of(value, struct APComplexFloat, base);
        switch (expr->opcode) {
        case UE_Plus:
            return value;
        case UE_Minus:
            return CreateAPComplexFloat(ctx, mpf_neg(complex->real), mpf_neg(complex->imag));
        case UE_Not:
            return CreateAPComplexFloat(ctx, complex->real, mpf_neg(complex->imag));
        case UE_LNot:
            return apint_u64(ctx, expr->type->base, IsAPZero(value));
        default:
            return CreateAPInvalid(ctx);
        }
    }

    return CreateAPInvalid(ctx);
}

static struct APValue *eval_pointer_arithmetic(struct ASTContext *ctx, struct BinaryExpr *expr, struct APValue *LHS,
                                               struct APValue *RHS)
{
    struct mps index;
    struct APValue *address;

    switch (expr->opcode) {
    case BE_Add:
        if (IsAPLValue(LHS) && IsAPInt(RHS)) {
            auto ival = container_of(RHS, struct APInt, base);
            index = ival->value;
            address = LHS;
        } else if (IsAPInt(LHS) && IsAPLValue(RHS)) {
            auto ival = container_of(LHS, struct APInt, base);
            index = ival->value;
            address = RHS;
        } else {
            return CreateAPInvalid(ctx);
        }
        break;

    case BE_Sub:
        if (!IsAPLValue(LHS) || !IsAPInt(RHS))
            return CreateAPInvalid(ctx);

        auto ival = container_of(RHS, struct APInt, base);
        index = mps_neg(ival->value);
        address = LHS;
        break;

    default:
        return CreateAPInvalid(ctx);
    }

    struct QualType *pointee = GetPointeeType(ctx, expr->type);
    size_t scale = type_sizeof(ctx, pointee->base);

    s64 count = mps_to_s64(index);
    size_t offset = count * scale;

    auto lvalue = container_of(address, struct APLValue, base);
    return CreateAPLValue(ctx, lvalue->symbol, lvalue->offset + offset);
}

static struct mpf complex_float_normalize_inf(struct mpf value)
{
    struct mpf_type type = mpf_typeof(value);
    return mpf_copysign(f64_to_mpf(mpf_isinf(value), type), value);
}

static struct mpf complex_float_normalize_nan(struct mpf value)
{
    struct mpf_type type = mpf_typeof(value);
    struct mpf zero = f64_to_mpf(0.0, type);
    return mpf_isnan(value) ? mpf_copysign(zero, value) : value;
}

static struct APValue *eval_complex_float_mul(struct ASTContext *ctx, struct mpf a, struct mpf b, struct mpf c,
                                              struct mpf d)
{
    struct mpf ac = mpf_mul(a, c);
    struct mpf bd = mpf_mul(b, d);
    struct mpf ad = mpf_mul(a, d);
    struct mpf bc = mpf_mul(b, c);

    struct mpf real = mpf_sub(ac, bd);
    struct mpf imag = mpf_add(ad, bc);

    if (mpf_isnan(real) && mpf_isnan(imag)) {
        bool recalculate = false;
        if (mpf_isinf(a) || mpf_isinf(b)) {
            recalculate = true;
            a = complex_float_normalize_inf(a);
            b = complex_float_normalize_inf(b);
            c = complex_float_normalize_nan(c);
            d = complex_float_normalize_nan(d);
        }

        if (mpf_isinf(c) || mpf_isinf(d)) {
            recalculate = true;
            a = complex_float_normalize_nan(a);
            b = complex_float_normalize_nan(b);
            c = complex_float_normalize_inf(c);
            d = complex_float_normalize_inf(d);
        }

        if (!recalculate && (mpf_isinf(ac) || mpf_isinf(bd) || mpf_isinf(ad) || mpf_isinf(bc))) {
            recalculate = true;
            a = complex_float_normalize_nan(a);
            b = complex_float_normalize_nan(b);
            c = complex_float_normalize_nan(c);
            d = complex_float_normalize_nan(d);
        }

        if (recalculate) {
            struct mpf_type type = mpf_typeof(a);
            struct mpf infinity = mpf_inf(false, type);
            real = mpf_mul(infinity, mpf_sub(mpf_mul(a, c), mpf_mul(b, d)));
            imag = mpf_mul(infinity, mpf_add(mpf_mul(a, d), mpf_mul(b, c)));
        }
    }

    return CreateAPComplexFloat(ctx, real, imag);
}

static struct APValue *eval_complex_float_div(struct ASTContext *ctx, struct mpf a, struct mpf b, struct mpf c,
                                              struct mpf d)
{
    struct mps scale = s64_to_mps(0);
    struct mpf maximum = mpf_maxnum(mpf_abs(c), mpf_abs(d));
    if (mpf_isfinite(maximum) && !mpf_iszero(maximum)) {
        scale = mps_neg(mpf_ilogb(maximum));
        c = mpf_scalbn(c, scale);
        d = mpf_scalbn(d, scale);
    }

    struct mpf denominator = mpf_add(mpf_mul(c, c), mpf_mul(d, d));
    struct mpf real = mpf_scalbn(mpf_div(mpf_add(mpf_mul(a, c), mpf_mul(b, d)), denominator), scale);
    struct mpf imag = mpf_scalbn(mpf_div(mpf_sub(mpf_mul(b, c), mpf_mul(a, d)), denominator), scale);

    if (mpf_isnan(real) && mpf_isnan(imag)) {
        struct mpf_type type = mpf_typeof(a);
        if (mpf_iszero(denominator) && (!mpf_isnan(a) || !mpf_isnan(b))) {
            struct mpf infinity = mpf_inf(mpf_signbit(c), type);
            real = mpf_mul(infinity, a);
            imag = mpf_mul(infinity, b);
        } else if ((mpf_isinf(a) || mpf_isinf(b)) && mpf_isfinite(c) && mpf_isfinite(d)) {
            a = complex_float_normalize_inf(a);
            b = complex_float_normalize_inf(b);

            struct mpf infinity = mpf_inf(false, type);
            real = mpf_mul(infinity, mpf_add(mpf_mul(a, c), mpf_mul(b, d)));
            imag = mpf_mul(infinity, mpf_sub(mpf_mul(b, c), mpf_mul(a, d)));
        } else if (mpf_isinf(maximum) && mpf_isfinite(a) && mpf_isfinite(b)) {
            c = complex_float_normalize_inf(c);
            d = complex_float_normalize_inf(d);

            struct mpf zero = f64_to_mpf(0.0, type);
            real = mpf_mul(zero, mpf_add(mpf_mul(a, c), mpf_mul(b, d)));
            imag = mpf_mul(zero, mpf_sub(mpf_mul(b, c), mpf_mul(a, d)));
        }
    }

    return CreateAPComplexFloat(ctx, real, imag);
}

static struct APValue *eval_complex_int_binary(struct ASTContext *ctx, struct BinaryExpr *expr, struct APValue *LHS,
                                               struct APValue *RHS)
{
    auto iLHS = container_of(LHS, struct APComplexInt, base);
    auto iRHS = container_of(RHS, struct APComplexInt, base);

    struct mps a = iLHS->real, b = iLHS->imag;
    struct mps c = iRHS->real, d = iRHS->imag;

    switch (expr->opcode) {
    case BE_Add:
        return CreateAPComplexInt(ctx, mps_add(a, c), mps_add(b, d));
    case BE_Sub:
        return CreateAPComplexInt(ctx, mps_sub(a, c), mps_sub(b, d));
    case BE_Mul: {
        struct mps real = mps_sub(mps_mul(a, c), mps_mul(b, d));
        struct mps imag = mps_add(mps_mul(a, d), mps_mul(b, c));
        return CreateAPComplexInt(ctx, real, imag);
    }
    case BE_Div: {
        struct mps denominator = mps_add(mps_mul(c, c), mps_mul(d, d));
        if (!mps_sign(denominator))
            return CreateAPInvalid(ctx);

        struct mps real = mps_div(mps_add(mps_mul(a, c), mps_mul(b, d)), denominator);
        struct mps imag = mps_div(mps_sub(mps_mul(b, c), mps_mul(a, d)), denominator);
        return CreateAPComplexInt(ctx, real, imag);
    }
    case BE_EQ:
        return apint_u64(ctx, expr->type->base, mps_eq(a, c) && mps_eq(b, d));
    case BE_NE:
        return apint_u64(ctx, expr->type->base, mps_ne(a, c) || mps_ne(b, d));
    default:
        return CreateAPInvalid(ctx);
    }
}

static struct APValue *eval_complex_float_binary(struct ASTContext *ctx, struct BinaryExpr *expr, struct APValue *LHS,
                                                 struct APValue *RHS)
{
    auto fLHS = container_of(LHS, struct APComplexFloat, base);
    auto fRHS = container_of(RHS, struct APComplexFloat, base);

    struct mpf a = fLHS->real, b = fLHS->imag;
    struct mpf c = fRHS->real, d = fRHS->imag;

    switch (expr->opcode) {
    case BE_Add:
        return CreateAPComplexFloat(ctx, mpf_add(a, c), mpf_add(b, d));
    case BE_Sub:
        return CreateAPComplexFloat(ctx, mpf_sub(a, c), mpf_sub(b, d));
    case BE_Mul:
        return eval_complex_float_mul(ctx, a, b, c, d);
    case BE_Div:
        return eval_complex_float_div(ctx, a, b, c, d);
    case BE_EQ:
        return apint_u64(ctx, expr->type->base, mpf_oeq(a, c) && mpf_oeq(b, d));
    case BE_NE:
        return apint_u64(ctx, expr->type->base, mpf_une(a, c) || mpf_une(b, d));
    default:
        return CreateAPInvalid(ctx);
    }
}

static struct APValue *eval_complex_float_real_binary(struct ASTContext *ctx, struct BinaryExpr *expr,
                                                      struct APFloat *real, struct APComplexFloat *complex,
                                                      bool RealLHS)
{
    struct mpf a = real->value;
    struct mpf c = complex->real, d = complex->imag;

    switch (expr->opcode) {
    case BE_Add:
        return CreateAPComplexFloat(ctx, mpf_add(a, c), d);
    case BE_Sub:
        return CreateAPComplexFloat(ctx, RealLHS ? mpf_sub(a, c) : mpf_sub(c, a), RealLHS ? mpf_neg(d) : d);
    case BE_Mul:
        return CreateAPComplexFloat(ctx, mpf_mul(a, c), mpf_mul(a, d));
    case BE_Div:
        if (RealLHS) {
            struct mpf_type semantics = mpf_typeof(a);
            struct mpf zero = f64_to_mpf(0.0, semantics);
            return eval_complex_float_div(ctx, a, zero, c, d);
        }

        return CreateAPComplexFloat(ctx, mpf_div(c, a), mpf_div(d, a));
    case BE_EQ:
        return apint_u64(ctx, expr->type->base, mpf_oeq(a, c) && mpf_iszero(d));
    case BE_NE:
        return apint_u64(ctx, expr->type->base, mpf_une(a, c) || !mpf_iszero(d));
    default:
        return CreateAPInvalid(ctx);
    }
}

static struct APValue *eval_binary_expr(struct ASTContext *ctx, struct BinaryExpr *expr)
{
    if (expr->opcode == BE_LAnd || expr->opcode == BE_LOr) {
        struct APValue *LHS = eval_expr(ctx, expr->LHS);
        if (IsAPInvalid(LHS) || IsAPArray(LHS) || IsAPLValue(LHS) || IsAPStruct(LHS) || IsAPUnion(LHS))
            return CreateAPInvalid(ctx);

        bool iLHS = !IsAPZero(LHS);
        if (expr->opcode == BE_LOr ? iLHS : !iLHS)
            return apint_u64(ctx, expr->type->base, iLHS);

        struct APValue *RHS = eval_expr(ctx, expr->RHS);
        if (IsAPInvalid(RHS) || IsAPArray(RHS) || IsAPLValue(RHS) || IsAPStruct(RHS) || IsAPUnion(RHS))
            return CreateAPInvalid(ctx);

        bool iRHS = !IsAPZero(RHS);
        return apint_u64(ctx, expr->type->base, iRHS);
    }

    struct APValue *LHS = eval_expr(ctx, expr->LHS);
    struct APValue *RHS = eval_expr(ctx, expr->RHS);

    if (expr->opcode == BE_Comma)
        return RHS;

    if (IsAPInvalid(LHS) || IsAPInvalid(RHS))
        return CreateAPInvalid(ctx);

    if (IsAPString(LHS) || IsAPWideString(LHS) || IsAPString(RHS) || IsAPWideString(RHS)) {
        if (expr->opcode != BE_EQ && expr->opcode != BE_NE)
            return CreateAPInvalid(ctx);

        if (IsAPString(LHS) && IsAPString(RHS)) {
            auto lhs = container_of(LHS, struct APString, base);
            auto rhs = container_of(RHS, struct APString, base);

            if (!sv_strcmp(lhs->value, rhs->value))
                return CreateAPInvalid(ctx);
        }

        if (IsAPWideString(LHS) && IsAPWideString(RHS)) {
            auto lhs = container_of(LHS, struct APWideString, base);
            auto rhs = container_of(RHS, struct APWideString, base);

            if (!sv_strcmp(lhs->value, rhs->value))
                return CreateAPInvalid(ctx);
        }

        return apint_u64(ctx, expr->type->base, expr->opcode == BE_NE);
    }

    if (IsAPLValue(LHS) || IsAPLValue(RHS)) {
        return eval_pointer_arithmetic(ctx, expr, LHS, RHS);
    }

    if (IsAPComplexInt(LHS) || IsAPComplexInt(RHS))
        return eval_complex_int_binary(ctx, expr, LHS, RHS);

    if (IsAPComplexFloat(LHS) || IsAPComplexFloat(RHS)) {
        if (IsAPFloat(LHS)) {
            auto fLHS = container_of(LHS, struct APFloat, base);
            auto fRHS = container_of(RHS, struct APComplexFloat, base);
            return eval_complex_float_real_binary(ctx, expr, fLHS, fRHS, true);
        }

        if (IsAPFloat(RHS)) {
            auto fLHS = container_of(LHS, struct APComplexFloat, base);
            auto fRHS = container_of(RHS, struct APFloat, base);
            return eval_complex_float_real_binary(ctx, expr, fRHS, fLHS, false);
        }

        return eval_complex_float_binary(ctx, expr, LHS, RHS);
    }

    if (IsAPFloat(LHS)) {
        auto fLHS = container_of(LHS, struct APFloat, base);
        auto fRHS = container_of(RHS, struct APFloat, base);

        switch (expr->opcode) {
        case BE_Mul:
            return CreateAPFloat(ctx, mpf_mul(fLHS->value, fRHS->value));
        case BE_Div:
            return CreateAPFloat(ctx, mpf_div(fLHS->value, fRHS->value));
        case BE_Add:
            return CreateAPFloat(ctx, mpf_add(fLHS->value, fRHS->value));
        case BE_Sub:
            return CreateAPFloat(ctx, mpf_sub(fLHS->value, fRHS->value));
        case BE_LT:
            return apint_u64(ctx, expr->type->base, mpf_olt(fLHS->value, fRHS->value));
        case BE_GT:
            return apint_u64(ctx, expr->type->base, mpf_ogt(fLHS->value, fRHS->value));
        case BE_LE:
            return apint_u64(ctx, expr->type->base, mpf_ole(fLHS->value, fRHS->value));
        case BE_GE:
            return apint_u64(ctx, expr->type->base, mpf_oge(fLHS->value, fRHS->value));
        case BE_EQ:
            return apint_u64(ctx, expr->type->base, mpf_oeq(fLHS->value, fRHS->value));
        case BE_NE:
            return apint_u64(ctx, expr->type->base, mpf_une(fLHS->value, fRHS->value));
        default:
            unreachable();
        }
    }

    if (IsAPInt(LHS)) {
        auto iLHS = container_of(LHS, struct APInt, base);
        auto iRHS = container_of(RHS, struct APInt, base);

        switch (expr->opcode) {
        case BE_Mul:
            return CreateAPInt(ctx, mps_mul(iLHS->value, iRHS->value));
        case BE_Div:
            return CreateAPInt(ctx, mps_div(iLHS->value, iRHS->value));
        case BE_Rem:
            return CreateAPInt(ctx, mps_rem(iLHS->value, iRHS->value));
        case BE_Add:
            return CreateAPInt(ctx, mps_add(iLHS->value, iRHS->value));
        case BE_Sub:
            return CreateAPInt(ctx, mps_sub(iLHS->value, iRHS->value));
        case BE_Shl:
            return CreateAPInt(ctx, mps_shl(iLHS->value, iRHS->value));
        case BE_Shr:
            return CreateAPInt(ctx, mps_shr(iLHS->value, iRHS->value));
        case BE_LT:
            return apint_u64(ctx, expr->type->base, mps_lt(iLHS->value, iRHS->value));
        case BE_GT:
            return apint_u64(ctx, expr->type->base, mps_gt(iLHS->value, iRHS->value));
        case BE_LE:
            return apint_u64(ctx, expr->type->base, mps_le(iLHS->value, iRHS->value));
        case BE_GE:
            return apint_u64(ctx, expr->type->base, mps_ge(iLHS->value, iRHS->value));
        case BE_EQ:
            return apint_u64(ctx, expr->type->base, mps_eq(iLHS->value, iRHS->value));
        case BE_NE:
            return apint_u64(ctx, expr->type->base, mps_ne(iLHS->value, iRHS->value));
        case BE_And:
            return CreateAPInt(ctx, mps_and(iLHS->value, iRHS->value));
        case BE_Xor:
            return CreateAPInt(ctx, mps_xor(iLHS->value, iRHS->value));
        case BE_Or:
            return CreateAPInt(ctx, mps_or(iLHS->value, iRHS->value));
        default:
            unreachable();
        }
    }

    unreachable();
}

static struct APValue *eval_conditional_expr(struct ASTContext *ctx, struct ConditionalExpr *expr)
{
    struct APValue *cond = eval_expr(ctx, expr->Cond);
    if (IsAPInvalid(cond) || IsAPLValue(cond))
        return CreateAPInvalid(ctx);

    return eval_expr(ctx, !IsAPZero(cond) ? expr->LHS : expr->RHS);
}

static struct APValue *eval_decl_ref_expr(struct ASTContext *ctx, struct DeclRefExpr *expr)
{
    struct ValueDecl *decl = expr->decl;
    if (decl->kind == VarDecl) {
        auto var = container_of(decl, struct VarDecl, vdecl);
        if (var->value)
            return var->value;

        if (!IsLocalStorage(decl))
            return CreateAPLValue(ctx, decl, 0);

        return CreateAPInvalid(ctx);
    }

    if (decl->kind == FunctionDecl) {
        auto func = container_of(decl, struct FunctionDecl, vdecl);
        return CreateAPLValue(ctx, &func->vdecl, 0);
    }

    if (decl->kind == EnumConstantDecl) {
        auto enum_const = container_of(decl, struct EnumConstantDecl, decl);
        return &enum_const->value->base;
    }

    return CreateAPInvalid(ctx);
}

static struct APValue *apstruct_field(struct APValue *value, size_t index)
{
    auto derived = container_of(value, struct APStruct, base);
    assert(index < derived->count);
    return derived->fields[index];
}

static struct APValue *eval_record_member(struct APValue *value, struct ValueDecl *member)
{
    if (member->kind == FieldDecl) {
        auto field = container_of(member, struct FieldDecl, vdecl);
        if (IsAPStruct(value))
            return apstruct_field(value, field->index);

        if (IsAPUnion(value)) {
            auto derived = container_of(value, struct APUnion, base);
            return derived->field == field ? derived->value : nullptr;
        }

        return nullptr;
    }

    assert(member->kind == IndirectFieldDecl);
    auto indirect = container_of(member, struct IndirectFieldDecl, vdecl);

    for (size_t i = 0; i < indirect->num_paths; i++) {
        struct FieldDecl *field = indirect->paths[i];
        if (IsAPStruct(value)) {
            value = apstruct_field(value, field->index);
            if (!value)
                return nullptr;

            continue;
        }

        if (IsAPUnion(value)) {
            auto derived = container_of(value, struct APUnion, base);
            if (derived->field != field)
                return nullptr;

            value = derived->value;
            if (!value)
                return nullptr;

            continue;
        }

        return nullptr;
    }

    return value;
}

static struct APValue *eval_member_expr(struct ASTContext *ctx, struct MemberExpr *expr)
{
    struct APValue *value = eval_expr(ctx, expr->base);
    if (expr->IsArrow) {
        if (!IsAPLValue(value))
            return CreateAPInvalid(ctx);

        auto lvalue = container_of(value, struct APLValue, base);
        if (!lvalue->symbol || lvalue->offset || lvalue->symbol->kind != VarDecl)
            return CreateAPInvalid(ctx);

        auto var = container_of(lvalue->symbol, struct VarDecl, vdecl);
        if (!var->value)
            return CreateAPInvalid(ctx);

        value = var->value;
    }

    if (!IsAPStruct(value) && !IsAPUnion(value))
        return CreateAPInvalid(ctx);

    struct QualType *canon = type_canonical(ctx, expr->base->type);
    if (expr->IsArrow) {
        canon = type_canonical(ctx, GetPointeeType(ctx, canon));
    }

    assert(IsRecordType(canon->base));

    auto record_ty = type_container_of(canon, struct RecordType);
    struct RecordDecl *record = type_record_decl(record_ty);
    struct ValueDecl *member = record_lookup(record, expr->member->symbol);

    struct APValue *result = eval_record_member(value, member);
    if (!result)
        return CreateAPInvalid(ctx);

    return result;
}

static struct APValue *eval_builtin_nan(struct ASTContext *ctx, struct CallExpr *expr, bool signaling)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPString(value))
        return CreateAPInvalid(ctx);

    auto string = container_of(value, struct APString, base);

    struct sv end;
    struct mpi payload = str_to_mpi(string->value, &end, 0);

    struct mpf_type semantics = type_float_semantics(ctx, expr->type->base);
    payload = mpi_ireduce(payload, semantics.mantissas);

    return CreateAPFloat(ctx, signaling ? mpf_nans(false, semantics, payload) : mpf_nan(false, semantics, payload));
}

static struct mpi eval_builtin_classify_type(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct QualType *canon = type_canonical(ctx, arg->type);

    switch (canon->base->kind) {
    case EnumType:
        return u64_to_mpi(1);

    case BuiltinType: {
        auto derived = container_of(canon->base, struct BuiltinType, type);

        switch (derived->class) {
        case Void:
            return u64_to_mpi(0);

        case Char:
        case SChar:
        case Short:
        case Int:
        case Long:
        case LongLong:
        case UChar:
        case UShort:
        case UInt:
        case ULong:
        case ULongLong:
        case Int128:
        case UInt128:
            return u64_to_mpi(1);

        case Bool:
            return u64_to_mpi(4);

        case Float:
        case Double:
        case LongDouble:
        case Float16:
        case Float128:
            return u64_to_mpi(8);

        default:
            return u64_to_mpi(-1);
        }
    }

    case ConstantArray:
    case VariableArray:
    case IncompleteArray:
    case FunctionProto:
    case PointerType:
        return u64_to_mpi(5);

    case RecordType: {
        auto derived = type_container_of(canon, struct RecordType);
        auto record = type_record_decl(derived);
        return u64_to_mpi(record->is_union ? 13 : 12);
    }

    case BitIntType:
        return u64_to_mpi(18);

    default:
        return u64_to_mpi(-1);
    }
}

static bool atomic_size_is_lock_free(struct ASTContext *ctx, size_t size)
{
    switch (size) {
    case 0:
    case 1:
    case 2:
    case 4:
    case 8:
        return true;

    case 16:
        return target_aarch64(ctx->target) || target_darwin(ctx->target);

    default:
        return false;
    }
}

static struct APValue *eval_builtin_atomic_always_lock_free(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *value = eval_expr(ctx, arg1);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    if (mps_sign(ival->value) < 0 || mps_log2(ival->value) >= 7)
        return CreateAPInvalid(ctx);

    size_t size = mps_to_u64(ival->value);
    struct APValue *ptr = eval_expr(ctx, arg2);
    if (IsAPInt(ptr) && IsAPZero(ptr))
        return apint_u64(ctx, expr->type->base, atomic_size_is_lock_free(ctx, size));

    arg2 = expr_unsugar_cast(arg2);

    struct QualType *canon = type_canonical(ctx, arg2->type);
    if (!IsPointerType(canon->base))
        return CreateAPInvalid(ctx);

    struct QualType *pointee = GetPointeeType(ctx, canon);
    size_t alignment = type_alignof(ctx, pointee->base);

    if (IsAPLValue(ptr)) {
        auto lvalue = container_of(ptr, struct APLValue, base);
        if (lvalue->offset % alignment) {
            alignment = 1;
        }
    }

    if (alignment < size)
        return apint_mpi(ctx, expr->type->base, u64_to_mpi(0));

    return apint_u64(ctx, expr->type->base, atomic_size_is_lock_free(ctx, size));
}

static struct APValue *eval_builtin_atomic_is_lock_free(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *value = eval_expr(ctx, arg1);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    if (mps_sign(ival->value) < 0 || mps_log2(ival->value) >= 7)
        return CreateAPInvalid(ctx);

    size_t size = mps_to_u64(ival->value);
    if (!atomic_size_is_lock_free(ctx, size))
        return CreateAPInvalid(ctx);

    struct APValue *ptr = eval_expr(ctx, arg2);
    if (IsAPInt(ptr) && IsAPZero(ptr))
        return apint_u64(ctx, expr->type->base, true);

    arg2 = expr_unsugar_cast(arg2);

    struct QualType *canon = type_canonical(ctx, arg2->type);
    if (!IsPointerType(canon->base))
        return CreateAPInvalid(ctx);

    size_t alignment = type_alignof(ctx, GetPointeeType(ctx, canon)->base);
    if (IsAPLValue(ptr)) {
        auto lvalue = container_of(ptr, struct APLValue, base);
        if (lvalue->offset % alignment) {
            alignment = 1;
        }
    }

    if (alignment < size)
        return CreateAPInvalid(ctx);

    return apint_u64(ctx, expr->type->base, true);
}

static struct APValue *eval_builtin_c11_atomic_is_lock_free(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    if (mps_sign(ival->value) < 0 || mps_log2(ival->value) >= 7)
        return CreateAPInvalid(ctx);

    size_t size = mps_to_u64(ival->value);
    if (!atomic_size_is_lock_free(ctx, size))
        return CreateAPInvalid(ctx);

    return apint_u64(ctx, expr->type->base, true);
}

static struct APValue *eval_builtin_abs(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    struct mps input = ival->value;

    if (mps_eq(input, mps_min_new(input.size, input.sign)))
        return CreateAPInvalid(ctx);

    return CreateAPInt(ctx, mps_abs(input));
}

static struct APValue *eval_builtin_align_down(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct QualType *canon = type_canonical(ctx, arg1->type);
    if (!IsIntegerType(canon->base) || IsBoolType(canon->base) || IsEnumType(canon->base))
        return CreateAPInvalid(ctx);

    struct APValue *value = eval_expr(ctx, arg1);
    struct APValue *alignment = eval_expr(ctx, arg2);

    if (!IsAPInt(value) || !IsAPInt(alignment))
        return CreateAPInvalid(ctx);

    auto a = container_of(value, struct APInt, base);
    auto b = container_of(alignment, struct APInt, base);

    struct mps input = a->value;
    struct mps amount = b->value;

    if (amount.size > input.size)
        amount = mps_reduce(amount, input.size);

    if (amount.size < input.size)
        amount = mps_extend(amount, input.size);

    amount = mps_signed(amount, input.sign);

    struct mps result = mps_and(input, mps_neg(amount));
    return apint_mps(ctx, expr->type->base, result);
}

static struct APValue *eval_builtin_align_up(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct QualType *canon = type_canonical(ctx, arg1->type);
    if (!IsIntegerType(canon->base) || IsBoolType(canon->base) || IsEnumType(canon->base))
        return CreateAPInvalid(ctx);

    struct APValue *value = eval_expr(ctx, arg1);
    struct APValue *alignment = eval_expr(ctx, arg2);

    if (!IsAPInt(value) || !IsAPInt(alignment))
        return CreateAPInvalid(ctx);

    auto a = container_of(value, struct APInt, base);
    auto b = container_of(alignment, struct APInt, base);

    struct mps input = a->value;
    struct mps amount = b->value;

    if (amount.size > input.size)
        amount = mps_reduce(amount, input.size);

    if (amount.size < input.size)
        amount = mps_extend(amount, input.size);

    amount = mps_signed(amount, input.sign);

    struct mps offset = mps_sub_imm_u(amount, 1);
    struct mps result = mps_and(mps_add(input, offset), mps_neg(amount));
    return apint_mps(ctx, expr->type->base, result);
}

static struct APValue *eval_builtin_is_aligned(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct QualType *canon = type_canonical(ctx, arg1->type);
    if (!IsIntegerType(canon->base) || IsBoolType(canon->base) || IsEnumType(canon->base))
        return CreateAPInvalid(ctx);

    struct APValue *value = eval_expr(ctx, arg1);
    struct APValue *alignment = eval_expr(ctx, arg2);

    if (!IsAPInt(value) || !IsAPInt(alignment))
        return CreateAPInvalid(ctx);

    auto a = container_of(value, struct APInt, base);
    auto b = container_of(alignment, struct APInt, base);

    struct mps input = a->value;
    struct mps amount = b->value;

    if (amount.size > input.size)
        amount = mps_reduce(amount, input.size);

    if (amount.size < input.size)
        amount = mps_extend(amount, input.size);

    amount = mps_signed(amount, input.sign);

    struct mps result = mps_and(input, mps_sub_imm_u(amount, 1));
    return apint_u64(ctx, expr->type->base, !mps_sign(result));
}

static struct APValue *eval_builtin_bitreverse(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    bool sign = IsSignedIntegerOrEnumerationType(ctx, expr->type->base);
    struct mps result = mps_new(mpi_bitrev(ival->value.mpi), sign);
    return CreateAPInt(ctx, result);
}

static struct APValue *eval_builtin_bswap(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    bool sign = IsSignedIntegerOrEnumerationType(ctx, expr->type->base);
    struct mps result = mps_new(mpi_bswap(ival->value.mpi), sign);
    return CreateAPInt(ctx, result);
}

static struct APValue *eval_builtin_clrsb(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    return apint_mpi(ctx, expr->type->base, mpi_cls(ival->value.mpi));
}

static struct APValue *eval_builtin_clz(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *value = eval_expr(ctx, arg1);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    struct APValue *fallback = nullptr;
    if (!list_is_singular(&expr->args)) {
        fallback = eval_expr(ctx, arg2);
        if (!IsAPInt(fallback))
            return CreateAPInvalid(ctx);
    }

    auto ival = container_of(value, struct APInt, base);
    if (!mpi_usign(ival->value.mpi))
        return fallback ?: CreateAPInvalid(ctx);

    return apint_mpi(ctx, expr->type->base, mpi_clz(ival->value.mpi));
}

static struct APValue *eval_builtin_copysign(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (IsBuiltinClass(expr->type->base, Float16))
        return CreateAPInvalid(ctx);

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *LHS = eval_expr(ctx, arg1);
    if (!IsAPFloat(LHS))
        return CreateAPInvalid(ctx);

    struct APValue *RHS = eval_expr(ctx, arg2);
    if (!IsAPFloat(RHS))
        return CreateAPInvalid(ctx);

    auto fLHS = container_of(LHS, struct APFloat, base);
    auto fRHS = container_of(RHS, struct APFloat, base);
    return CreateAPFloat(ctx, mpf_copysign(fLHS->value, fRHS->value));
}

static struct APValue *eval_builtin_ctz(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *value = eval_expr(ctx, arg1);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    struct APValue *fallback = nullptr;
    if (!list_is_singular(&expr->args)) {
        fallback = eval_expr(ctx, arg2);
        if (!IsAPInt(fallback))
            return CreateAPInvalid(ctx);
    }

    auto ival = container_of(value, struct APInt, base);
    if (!mpi_usign(ival->value.mpi))
        return fallback ?: CreateAPInvalid(ctx);

    return apint_mpi(ctx, expr->type->base, mpi_ctz(ival->value.mpi));
}

static struct APValue *eval_builtin_eh_return_data_regno(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ivalue = container_of(value, struct APInt, base);
    u64 result = mps_to_u64(ivalue->value);

    return apint_mpi(ctx, expr->type->base, u64_to_mpi(result < 2 ? result : -1));
}

static struct APValue *eval_builtin_elementwise_abs(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (IsAPFloat(value)) {
        auto fvalue = container_of(value, struct APFloat, base);
        return CreateAPFloat(ctx, mpf_convert(mpf_abs(fvalue->value), type_float_semantics(ctx, expr->type->base)));
    }

    if (IsAPInt(value)) {
        auto ivalue = container_of(value, struct APInt, base);
        return CreateAPInt(ctx, mps_abs(ivalue->value));
    }

    return CreateAPInvalid(ctx);
}

static struct APValue *eval_builtin_elementwise_add_sat(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *LHS = eval_expr(ctx, arg1);
    if (!IsAPInt(LHS))
        return CreateAPInvalid(ctx);

    struct APValue *RHS = eval_expr(ctx, arg2);
    if (!IsAPInt(RHS))
        return CreateAPInvalid(ctx);

    auto iLHS = container_of(LHS, struct APInt, base);
    auto iRHS = container_of(RHS, struct APInt, base);
    return CreateAPInt(ctx, mps_add_sat(iLHS->value, iRHS->value));
}

static struct APValue *eval_builtin_elementwise_fma(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct APValue *value = eval_expr(ctx, arg1);
    if (!IsAPFloat(value))
        return CreateAPInvalid(ctx);

    struct APValue *mul = eval_expr(ctx, arg2);
    if (!IsAPFloat(mul))
        return CreateAPInvalid(ctx);

    struct APValue *add = eval_expr(ctx, arg3);
    if (!IsAPFloat(add))
        return CreateAPInvalid(ctx);

    auto fval = container_of(value, struct APFloat, base);
    auto fmul = container_of(mul, struct APFloat, base);
    auto fadd = container_of(add, struct APFloat, base);

    struct mpf_type semantics = type_float_semantics(ctx, expr->type->base);
    return CreateAPFloat(ctx, mpf_fma(mpf_convert(fval->value, semantics), mpf_convert(fmul->value, semantics),
                                      mpf_convert(fadd->value, semantics)));
}

static struct APValue *eval_builtin_elementwise_sub_sat(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *LHS = eval_expr(ctx, arg1);
    if (!IsAPInt(LHS))
        return CreateAPInvalid(ctx);

    struct APValue *RHS = eval_expr(ctx, arg2);
    if (!IsAPInt(RHS))
        return CreateAPInvalid(ctx);

    auto iLHS = container_of(LHS, struct APInt, base);
    auto iRHS = container_of(RHS, struct APInt, base);
    return CreateAPInt(ctx, mps_sub_sat(iLHS->value, iRHS->value));
}

static struct APValue *eval_builtin_elementwise_clmul(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *LHS = eval_expr(ctx, arg1);
    if (!IsAPInt(LHS))
        return CreateAPInvalid(ctx);

    struct APValue *RHS = eval_expr(ctx, arg2);
    if (!IsAPInt(RHS))
        return CreateAPInvalid(ctx);

    auto iLHS = container_of(LHS, struct APInt, base);
    auto iRHS = container_of(RHS, struct APInt, base);

    struct mpi lhs = iLHS->value.mpi;
    struct mpi rhs = iRHS->value.mpi;
    return apint_mpi(ctx, expr->type->base, mpi_clmul(lhs, rhs));
}

static struct APValue *eval_builtin_elementwise_funnel_shift(struct ASTContext *ctx, struct CallExpr *expr, bool left)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct APValue *LHS = eval_expr(ctx, arg1);
    if (!IsAPInt(LHS))
        return CreateAPInvalid(ctx);

    struct APValue *RHS = eval_expr(ctx, arg2);
    if (!IsAPInt(RHS))
        return CreateAPInvalid(ctx);

    struct APValue *amount = eval_expr(ctx, arg3);
    if (!IsAPInt(amount))
        return CreateAPInvalid(ctx);

    auto iLHS = container_of(LHS, struct APInt, base);
    auto iRHS = container_of(RHS, struct APInt, base);
    auto iamount = container_of(amount, struct APInt, base);

    struct mpi lhs = iLHS->value.mpi;
    struct mpi rhs = iRHS->value.mpi;
    struct mpi shift = iamount->value.mpi;

    return apint_mpi(ctx, expr->type->base, left ? mpi_fshl(lhs, rhs, shift) : mpi_fshr(lhs, rhs, shift));
}

static struct APValue *eval_builtin_elementwise_pdep(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *LHS = eval_expr(ctx, arg1);
    if (!IsAPInt(LHS))
        return CreateAPInvalid(ctx);

    struct APValue *RHS = eval_expr(ctx, arg2);
    if (!IsAPInt(RHS))
        return CreateAPInvalid(ctx);

    auto iLHS = container_of(LHS, struct APInt, base);
    auto iRHS = container_of(RHS, struct APInt, base);

    struct mpi lhs = iLHS->value.mpi;
    struct mpi rhs = iRHS->value.mpi;
    return apint_mpi(ctx, expr->type->base, mpi_pdep(lhs, rhs));
}

static struct APValue *eval_builtin_elementwise_pext(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *LHS = eval_expr(ctx, arg1);
    if (!IsAPInt(LHS))
        return CreateAPInvalid(ctx);

    struct APValue *RHS = eval_expr(ctx, arg2);
    if (!IsAPInt(RHS))
        return CreateAPInvalid(ctx);

    auto iLHS = container_of(LHS, struct APInt, base);
    auto iRHS = container_of(RHS, struct APInt, base);

    struct mpi lhs = iLHS->value.mpi;
    struct mpi rhs = iRHS->value.mpi;
    return apint_mpi(ctx, expr->type->base, mpi_pext(lhs, rhs));
}

static struct APValue *eval_builtin_elementwise_max(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *LHS = eval_expr(ctx, arg1);
    if (!IsAPInt(LHS))
        return CreateAPInvalid(ctx);

    struct APValue *RHS = eval_expr(ctx, arg2);
    if (!IsAPInt(RHS))
        return CreateAPInvalid(ctx);

    auto iLHS = container_of(LHS, struct APInt, base);
    auto iRHS = container_of(RHS, struct APInt, base);
    return CreateAPInt(ctx, mps_max(iLHS->value, iRHS->value));
}

static struct APValue *eval_builtin_elementwise_min(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *LHS = eval_expr(ctx, arg1);
    if (!IsAPInt(LHS))
        return CreateAPInvalid(ctx);

    struct APValue *RHS = eval_expr(ctx, arg2);
    if (!IsAPInt(RHS))
        return CreateAPInvalid(ctx);

    auto iLHS = container_of(LHS, struct APInt, base);
    auto iRHS = container_of(RHS, struct APInt, base);
    return CreateAPInt(ctx, mps_min(iLHS->value, iRHS->value));
}

static struct APValue *eval_builtin_fabs(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    if (IsBuiltinClass(arg->type->base, Float16))
        return CreateAPInvalid(ctx);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPFloat(value))
        return CreateAPInvalid(ctx);

    auto fval = container_of(value, struct APFloat, base);
    return CreateAPFloat(ctx, mpf_convert(mpf_abs(fval->value), type_float_semantics(ctx, expr->type->base)));
}

static struct APValue *eval_builtin_ffs(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    if (!mpi_usign(ival->value.mpi))
        return apint_u64(ctx, expr->type->base, 0);

    return apint_mpi(ctx, expr->type->base, mpi_iadd_imm_u(mpi_ctz(ival->value.mpi), 1));
}

static struct APValue *eval_builtin_fmax(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *LHS = eval_expr(ctx, arg1);
    if (!IsAPFloat(LHS))
        return CreateAPInvalid(ctx);

    struct APValue *RHS = eval_expr(ctx, arg2);
    if (!IsAPFloat(RHS))
        return CreateAPInvalid(ctx);

    auto fLHS = container_of(LHS, struct APFloat, base);
    auto fRHS = container_of(RHS, struct APFloat, base);
    return CreateAPFloat(ctx, mpf_maxnum(fLHS->value, fRHS->value));
}

static struct APValue *eval_builtin_fmaximum_num(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *LHS = eval_expr(ctx, arg1);
    if (!IsAPFloat(LHS))
        return CreateAPInvalid(ctx);

    struct APValue *RHS = eval_expr(ctx, arg2);
    if (!IsAPFloat(RHS))
        return CreateAPInvalid(ctx);

    auto fLHS = container_of(LHS, struct APFloat, base);
    auto fRHS = container_of(RHS, struct APFloat, base);
    return CreateAPFloat(ctx, mpf_maximumnum(fLHS->value, fRHS->value));
}

static struct APValue *eval_builtin_fmin(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *LHS = eval_expr(ctx, arg1);
    if (!IsAPFloat(LHS))
        return CreateAPInvalid(ctx);

    struct APValue *RHS = eval_expr(ctx, arg2);
    if (!IsAPFloat(RHS))
        return CreateAPInvalid(ctx);

    auto fLHS = container_of(LHS, struct APFloat, base);
    auto fRHS = container_of(RHS, struct APFloat, base);
    return CreateAPFloat(ctx, mpf_minnum(fLHS->value, fRHS->value));
}

static struct APValue *eval_builtin_fminimum_num(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *LHS = eval_expr(ctx, arg1);
    if (!IsAPFloat(LHS))
        return CreateAPInvalid(ctx);

    struct APValue *RHS = eval_expr(ctx, arg2);
    if (!IsAPFloat(RHS))
        return CreateAPInvalid(ctx);

    auto fLHS = container_of(LHS, struct APFloat, base);
    auto fRHS = container_of(RHS, struct APFloat, base);
    return CreateAPFloat(ctx, mpf_minimumnum(fLHS->value, fRHS->value));
}

static struct APValue *eval_builtin_fpclassify(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct Expr *classes[5];
    for (size_t i = 0; i < 5; i++) {
        classes[i] = arg;
        arg = list_next_entry(arg, node);
    }

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPFloat(value))
        return CreateAPInvalid(ctx);

    auto fval = container_of(value, struct APFloat, base);
    struct Expr *selected = classes[4];
    if (mpf_isnan(fval->value)) {
        selected = classes[0];
    } else if (mpf_isinf(fval->value)) {
        selected = classes[1];
    } else if (mpf_isnormal(fval->value)) {
        selected = classes[2];
    } else if (mpf_issubnormal(fval->value)) {
        selected = classes[3];
    }

    struct APValue *result = eval_expr(ctx, selected);
    if (!IsAPInt(result))
        return CreateAPInvalid(ctx);

    return result;
}

static struct APValue *eval_builtin_isfinite(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPFloat(value))
        return CreateAPInvalid(ctx);

    auto fval = container_of(value, struct APFloat, base);
    return apint_u64(ctx, expr->type->base, mpf_isfinite(fval->value));
}

static struct APValue *eval_builtin_isfpclass(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *value = eval_expr(ctx, arg1);
    if (!IsAPFloat(value))
        return CreateAPInvalid(ctx);

    struct APValue *mask = eval_expr(ctx, arg2);
    if (!IsAPInt(mask))
        return CreateAPInvalid(ctx);

    auto fval = container_of(value, struct APFloat, base);
    auto imask = container_of(mask, struct APInt, base);
    return apint_u64(ctx, expr->type->base, mpf_isfpclass(fval->value, mps_to_s64(imask->value)));
}

static struct APValue *eval_builtin_isgreater(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *LHS = eval_expr(ctx, arg1);
    if (!IsAPFloat(LHS))
        return CreateAPInvalid(ctx);

    struct APValue *RHS = eval_expr(ctx, arg2);
    if (!IsAPFloat(RHS))
        return CreateAPInvalid(ctx);

    auto fLHS = container_of(LHS, struct APFloat, base);
    auto fRHS = container_of(RHS, struct APFloat, base);
    return apint_u64(ctx, expr->type->base, mpf_ogt(fLHS->value, fRHS->value));
}

static struct APValue *eval_builtin_isgreaterequal(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *LHS = eval_expr(ctx, arg1);
    if (!IsAPFloat(LHS))
        return CreateAPInvalid(ctx);

    struct APValue *RHS = eval_expr(ctx, arg2);
    if (!IsAPFloat(RHS))
        return CreateAPInvalid(ctx);

    auto fLHS = container_of(LHS, struct APFloat, base);
    auto fRHS = container_of(RHS, struct APFloat, base);
    return apint_u64(ctx, expr->type->base, mpf_oge(fLHS->value, fRHS->value));
}

static struct APValue *eval_builtin_isless(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *LHS = eval_expr(ctx, arg1);
    if (!IsAPFloat(LHS))
        return CreateAPInvalid(ctx);

    struct APValue *RHS = eval_expr(ctx, arg2);
    if (!IsAPFloat(RHS))
        return CreateAPInvalid(ctx);

    auto fLHS = container_of(LHS, struct APFloat, base);
    auto fRHS = container_of(RHS, struct APFloat, base);
    return apint_u64(ctx, expr->type->base, mpf_olt(fLHS->value, fRHS->value));
}

static struct APValue *eval_builtin_islessequal(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *LHS = eval_expr(ctx, arg1);
    if (!IsAPFloat(LHS))
        return CreateAPInvalid(ctx);

    struct APValue *RHS = eval_expr(ctx, arg2);
    if (!IsAPFloat(RHS))
        return CreateAPInvalid(ctx);

    auto fLHS = container_of(LHS, struct APFloat, base);
    auto fRHS = container_of(RHS, struct APFloat, base);
    return apint_u64(ctx, expr->type->base, mpf_ole(fLHS->value, fRHS->value));
}

static struct APValue *eval_builtin_islessgreater(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *LHS = eval_expr(ctx, arg1);
    if (!IsAPFloat(LHS))
        return CreateAPInvalid(ctx);

    struct APValue *RHS = eval_expr(ctx, arg2);
    if (!IsAPFloat(RHS))
        return CreateAPInvalid(ctx);

    auto fLHS = container_of(LHS, struct APFloat, base);
    auto fRHS = container_of(RHS, struct APFloat, base);
    return apint_u64(ctx, expr->type->base, mpf_one(fLHS->value, fRHS->value));
}

static struct APValue *eval_builtin_isunordered(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *LHS = eval_expr(ctx, arg1);
    if (!IsAPFloat(LHS))
        return CreateAPInvalid(ctx);

    struct APValue *RHS = eval_expr(ctx, arg2);
    if (!IsAPFloat(RHS))
        return CreateAPInvalid(ctx);

    auto fLHS = container_of(LHS, struct APFloat, base);
    auto fRHS = container_of(RHS, struct APFloat, base);
    return apint_u64(ctx, expr->type->base, mpf_uno(fLHS->value, fRHS->value));
}

static struct APValue *eval_builtin_isinf(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPFloat(value))
        return CreateAPInvalid(ctx);

    auto fval = container_of(value, struct APFloat, base);
    return apint_u64(ctx, expr->type->base, mpf_isinf(fval->value));
}

static struct APValue *eval_builtin_isinf_sign(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPFloat(value))
        return CreateAPInvalid(ctx);

    auto fval = container_of(value, struct APFloat, base);

    int sign = 0;
    if (mpf_isinf(fval->value)) {
        sign = mpf_signbit(fval->value) ? -1 : 1;
    }

    return apint_u64(ctx, expr->type->base, sign);
}

static struct APValue *eval_builtin_isnan(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPFloat(value))
        return CreateAPInvalid(ctx);

    auto fval = container_of(value, struct APFloat, base);
    return apint_u64(ctx, expr->type->base, mpf_isnan(fval->value));
}

static struct APValue *eval_builtin_isnormal(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPFloat(value))
        return CreateAPInvalid(ctx);

    auto fval = container_of(value, struct APFloat, base);
    return apint_u64(ctx, expr->type->base, mpf_isnormal(fval->value));
}

static struct APValue *eval_builtin_issignaling(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPFloat(value))
        return CreateAPInvalid(ctx);

    auto fval = container_of(value, struct APFloat, base);
    return apint_u64(ctx, expr->type->base, mpf_issignaling(fval->value));
}

static struct APValue *eval_builtin_issubnormal(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPFloat(value))
        return CreateAPInvalid(ctx);

    auto fval = container_of(value, struct APFloat, base);
    return apint_u64(ctx, expr->type->base, mpf_issubnormal(fval->value));
}

static struct APValue *eval_builtin_iszero(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPFloat(value))
        return CreateAPInvalid(ctx);

    auto fval = container_of(value, struct APFloat, base);
    return apint_u64(ctx, expr->type->base, mpf_iszero(fval->value));
}

static struct APValue *eval_builtin_memchr(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct APValue *ptr = eval_expr(ctx, arg1);
    struct APValue *chr = eval_expr(ctx, arg2);
    struct APValue *len = eval_expr(ctx, arg3);

    if (IsAPInvalid(ptr) || !IsAPInt(chr) || !IsAPInt(len))
        return CreateAPInvalid(ctx);

    auto ival = container_of(len, struct APInt, base);
    size_t size = mps_to_u64(ival->value);

    if (!size)
        return apint_u64(ctx, expr->type->base, 0);

    if (IsAPString(ptr)) {
        auto string = container_of(ptr, struct APString, base);
        struct sv sv = sv_slice(string->value, string->offset, string->value.size);

        if (size > sv.size + 1)
            return CreateAPInvalid(ctx);

        auto ivalue = container_of(chr, struct APInt, base);
        unsigned char target = mps_to_u64(ivalue->value);

        for (size_t i = 0; i < size; i++) {
            unsigned char byte = i < sv.size ? sv.data[i] : 0;

            if (byte == target)
                return CreateAPString(ctx, sv, i);
        }

        return apint_u64(ctx, expr->type->base, 0);
    }

    return CreateAPInvalid(ctx);
}

static struct APValue *eval_builtin_memcmp(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct APValue *lhs = eval_expr(ctx, arg1);
    struct APValue *rhs = eval_expr(ctx, arg2);
    struct APValue *len = eval_expr(ctx, arg3);

    if (IsAPInvalid(lhs) || IsAPInvalid(rhs) || !IsAPInt(len))
        return CreateAPInvalid(ctx);

    auto ival = container_of(len, struct APInt, base);
    size_t size = mps_to_u64(ival->value);

    if (!size)
        return apint_mpi(ctx, expr->type->base, u64_to_mpi(0));

    if (IsAPString(lhs) && IsAPString(rhs)) {
        auto lhs_string = container_of(lhs, struct APString, base);
        auto rhs_string = container_of(rhs, struct APString, base);

        struct sv lhs_value = sv_slice(lhs_string->value, lhs_string->offset, lhs_string->value.size);
        struct sv rhs_value = sv_slice(rhs_string->value, rhs_string->offset, rhs_string->value.size);

        if (size > lhs_value.size + 1 || size > rhs_value.size + 1)
            return CreateAPInvalid(ctx);

        for (size_t i = 0; i < size; i++) {
            unsigned char lhs_byte = i < lhs_value.size ? lhs_value.data[i] : 0;
            unsigned char rhs_byte = i < rhs_value.size ? rhs_value.data[i] : 0;

            if (lhs_byte != rhs_byte)
                return apint_mpi(ctx, expr->type->base, u64_to_mpi(lhs_byte < rhs_byte ? -1 : 1));
        }

        return apint_mpi(ctx, expr->type->base, u64_to_mpi(0));
    }

    return CreateAPInvalid(ctx);
}

static struct APValue *eval_builtin_memcpy(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct APValue *dst = eval_expr(ctx, arg1);
    struct APValue *src = eval_expr(ctx, arg2);
    struct APValue *len = eval_expr(ctx, arg3);

    if (IsAPInvalid(dst) || IsAPInvalid(src) || !IsAPInt(len))
        return CreateAPInvalid(ctx);

    auto ival = container_of(len, struct APInt, base);
    if (mps_sign(ival->value))
        return CreateAPInvalid(ctx);

    return dst;
}

static struct APValue *eval_builtin_memmove(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct APValue *dst = eval_expr(ctx, arg1);
    struct APValue *src = eval_expr(ctx, arg2);
    struct APValue *len = eval_expr(ctx, arg3);

    if (IsAPInvalid(dst) || IsAPInvalid(src) || !IsAPInt(len))
        return CreateAPInvalid(ctx);

    auto ival = container_of(len, struct APInt, base);
    if (mps_sign(ival->value))
        return CreateAPInvalid(ctx);

    return dst;
}

static struct APValue *eval_builtin_wmemcpy(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct APValue *dst = eval_expr(ctx, arg1);
    struct APValue *src = eval_expr(ctx, arg2);
    struct APValue *len = eval_expr(ctx, arg3);

    if (IsAPInvalid(dst) || IsAPInvalid(src) || !IsAPInt(len))
        return CreateAPInvalid(ctx);

    auto ival = container_of(len, struct APInt, base);
    if (mps_sign(ival->value))
        return CreateAPInvalid(ctx);

    return dst;
}

static struct APValue *eval_builtin_wmemmove(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct APValue *dst = eval_expr(ctx, arg1);
    struct APValue *src = eval_expr(ctx, arg2);
    struct APValue *len = eval_expr(ctx, arg3);

    if (IsAPInvalid(dst) || IsAPInvalid(src) || !IsAPInt(len))
        return CreateAPInvalid(ctx);

    auto ival = container_of(len, struct APInt, base);
    if (mps_sign(ival->value))
        return CreateAPInvalid(ctx);

    return dst;
}

static struct APValue *eval_builtin_object_size(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto type = list_next_entry(ptr, node);

    struct APValue *value = eval_expr(ctx, type);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    u64 mode = mps_to_u64(ival->value);
    assert(mode <= 3);

    size_t size = expr_object_size(ctx, ptr);
    if (size > 0)
        return apint_u64(ctx, expr->type->base, size);

    if (mode == 3)
        return apint_u64(ctx, expr->type->base, 0);

    return CreateAPInvalid(ctx);
}

static struct APValue *eval_builtin_parity(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    return apint_mpi(ctx, expr->type->base, mpi_band_imm_u(mpi_popcnt(ival->value.mpi), 1));
}

static struct APValue *eval_builtin_popcount(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    return apint_mpi(ctx, expr->type->base, mpi_popcnt(ival->value.mpi));
}

static struct APValue *eval_builtin_rotate_left(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *value = eval_expr(ctx, arg1);
    struct APValue *amount = eval_expr(ctx, arg2);

    if (!IsAPInt(value) || !IsAPInt(amount))
        return CreateAPInvalid(ctx);

    auto ivalue = container_of(value, struct APInt, base);
    auto iamount = container_of(amount, struct APInt, base);

    struct mpi input = ivalue->value.mpi;
    struct mpi shift = iamount->value.mpi;

    if (shift.size < input.size)
        shift = mpi_uextend(shift, input.size);

    if (shift.size > input.size)
        shift = mpi_ireduce(shift, input.size);

    return apint_mpi(ctx, expr->type->base, mpi_rotl(input, shift));
}

static struct APValue *eval_builtin_rotate_right(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *value = eval_expr(ctx, arg1);
    struct APValue *amount = eval_expr(ctx, arg2);

    if (!IsAPInt(value) || !IsAPInt(amount))
        return CreateAPInvalid(ctx);

    auto ivalue = container_of(value, struct APInt, base);
    auto iamount = container_of(amount, struct APInt, base);

    struct mpi input = ivalue->value.mpi;
    struct mpi shift = iamount->value.mpi;

    if (shift.size < input.size)
        shift = mpi_uextend(shift, input.size);

    if (shift.size > input.size)
        shift = mpi_ireduce(shift, input.size);

    return apint_mpi(ctx, expr->type->base, mpi_rotr(input, shift));
}

static struct APValue *eval_builtin_signbit(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPFloat(value))
        return CreateAPInvalid(ctx);

    auto fval = container_of(value, struct APFloat, base);
    return apint_u64(ctx, expr->type->base, mpf_signbit(fval->value));
}

static struct APValue *eval_builtin_stdc_bit_ceil(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    struct mpi input = ival->value.mpi;

    struct mpi one = mpi_new(input.size, 1, 0);
    if (mpi_ule_imm_u(input, 1))
        return apint_mpi(ctx, expr->type->base, one);

    int shift = mpi_ilog2(mpi_isub_imm_u(input, 1)) + 1;
    return apint_mpi(ctx, expr->type->base, mpi_ishl_imm_u(one, shift));
}

static struct APValue *eval_builtin_stdc_bit_floor(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    struct mpi input = ival->value.mpi;

    if (!mpi_usign(input))
        return apint_mpi(ctx, expr->type->base, mpi_umin_new(input.size));

    struct mpi one = mpi_new(input.size, 1, 0);
    return apint_mpi(ctx, expr->type->base, mpi_ishl_imm_u(one, mpi_ilog2(input)));
}

static struct APValue *eval_builtin_stdc_bit_width(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    struct mpi input = ival->value.mpi;
    return apint_mpi(ctx, expr->type->base, mpi_ineg(mpi_isub_imm_u(mpi_clz(input), input.size)));
}

static struct APValue *eval_builtin_stdc_count_ones(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    return apint_mpi(ctx, expr->type->base, mpi_popcnt(ival->value.mpi));
}

static struct APValue *eval_builtin_stdc_count_zeros(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    return apint_mpi(ctx, expr->type->base, mpi_popcnt(mpi_bnot(ival->value.mpi)));
}

static struct APValue *eval_builtin_stdc_first_leading_one(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    struct mpi input = ival->value.mpi;

    struct mpi result;
    if (!mpi_usign(input))
        result = mpi_umin_new(input.size);
    else
        result = mpi_iadd_imm_u(mpi_clz(input), 1);

    return apint_mpi(ctx, expr->type->base, result);
}

static struct APValue *eval_builtin_stdc_first_leading_zero(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    struct mpi input = mpi_bnot(ival->value.mpi);

    struct mpi result;
    if (!mpi_usign(input))
        result = mpi_umin_new(input.size);
    else
        result = mpi_iadd_imm_u(mpi_clz(input), 1);

    return apint_mpi(ctx, expr->type->base, result);
}

static struct APValue *eval_builtin_stdc_first_trailing_one(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    struct mpi input = ival->value.mpi;

    struct mpi result;
    if (!mpi_usign(input))
        result = mpi_umin_new(input.size);
    else
        result = mpi_iadd_imm_u(mpi_ctz(input), 1);

    return apint_mpi(ctx, expr->type->base, result);
}

static struct APValue *eval_builtin_stdc_first_trailing_zero(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    struct mpi input = mpi_bnot(ival->value.mpi);

    struct mpi result;
    if (!mpi_usign(input))
        result = mpi_umin_new(input.size);
    else
        result = mpi_iadd_imm_u(mpi_ctz(input), 1);

    return apint_mpi(ctx, expr->type->base, result);
}

static struct APValue *eval_builtin_stdc_has_single_bit(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    return apint_u64(ctx, expr->type->base, mpi_eq_imm_u(mpi_popcnt(ival->value.mpi), 1));
}

static struct APValue *eval_builtin_stdc_leading_ones(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    return apint_mpi(ctx, expr->type->base, mpi_clz(mpi_bnot(ival->value.mpi)));
}

static struct APValue *eval_builtin_stdc_leading_zeros(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    return apint_mpi(ctx, expr->type->base, mpi_clz(ival->value.mpi));
}

static struct APValue *eval_builtin_stdc_trailing_ones(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    return apint_mpi(ctx, expr->type->base, mpi_ctz(mpi_bnot(ival->value.mpi)));
}

static struct APValue *eval_builtin_stdc_trailing_zeros(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value))
        return CreateAPInvalid(ctx);

    auto ival = container_of(value, struct APInt, base);
    return apint_mpi(ctx, expr->type->base, mpi_ctz(ival->value.mpi));
}

static struct APValue *eval_builtin_strchr(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *ptr = eval_expr(ctx, arg1);
    struct APValue *chr = eval_expr(ctx, arg2);

    if (!IsAPString(ptr) || !IsAPInt(chr))
        return CreateAPInvalid(ctx);

    auto string = container_of(ptr, struct APString, base);
    struct sv sv = sv_slice(string->value, string->offset, string->value.size);

    auto ivalue = container_of(chr, struct APInt, base);
    unsigned char target = mps_to_u64(ivalue->value);

    for (size_t i = 0; i <= sv.size; i++) {
        unsigned char byte = i < sv.size ? sv.data[i] : 0;

        if (byte == target)
            return CreateAPString(ctx, sv, i);

        if (byte == '\0')
            return apint_u64(ctx, expr->type->base, 0);
    }

    return apint_u64(ctx, expr->type->base, 0);
}

static struct APValue *eval_builtin_strcmp(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *lhs = eval_expr(ctx, arg1);
    struct APValue *rhs = eval_expr(ctx, arg2);

    if (!IsAPString(lhs) || !IsAPString(rhs))
        return CreateAPInvalid(ctx);

    auto lhs_string = container_of(lhs, struct APString, base);
    auto rhs_string = container_of(rhs, struct APString, base);

    struct sv lhs_value = sv_slice(lhs_string->value, lhs_string->offset, lhs_string->value.size);
    struct sv rhs_value = sv_slice(rhs_string->value, rhs_string->offset, rhs_string->value.size);

    size_t lhs_length = lhs_value.size;
    size_t rhs_length = rhs_value.size;

    size_t length = max(lhs_length, rhs_length);
    for (size_t i = 0; i <= length; i++) {
        unsigned char lhs_byte = i < lhs_length ? lhs_value.data[i] : 0;
        unsigned char rhs_byte = i < rhs_length ? rhs_value.data[i] : 0;

        if (lhs_byte != rhs_byte)
            return apint_mpi(ctx, expr->type->base, u64_to_mpi(lhs_byte < rhs_byte ? -1 : 1));

        if (lhs_byte == '\0')
            return apint_mpi(ctx, expr->type->base, u64_to_mpi(0));
    }

    return apint_mpi(ctx, expr->type->base, u64_to_mpi(0));
}

static struct APValue *eval_builtin_strlen(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPString(value))
        return CreateAPInvalid(ctx);

    auto string = container_of(value, struct APString, base);
    struct sv sv = sv_slice(string->value, string->offset, string->value.size);

    for (size_t i = 0; i < sv.size; i++) {
        if (sv.data[i] == '\0')
            return apint_u64(ctx, expr->type->base, i);
    }

    return apint_u64(ctx, expr->type->base, sv.size);
}

static struct APValue *eval_builtin_strncmp(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct APValue *lhs = eval_expr(ctx, arg1);
    struct APValue *rhs = eval_expr(ctx, arg2);
    struct APValue *len = eval_expr(ctx, arg3);

    if (IsAPInvalid(lhs) || IsAPInvalid(rhs) || !IsAPInt(len))
        return CreateAPInvalid(ctx);

    auto ival = container_of(len, struct APInt, base);
    size_t size = mps_to_u64(ival->value);

    if (size == 0)
        return apint_mpi(ctx, expr->type->base, u64_to_mpi(0));

    if (!IsAPString(lhs) || !IsAPString(rhs))
        return CreateAPInvalid(ctx);

    auto lhs_string = container_of(lhs, struct APString, base);
    auto rhs_string = container_of(rhs, struct APString, base);

    struct sv lhs_value = sv_slice(lhs_string->value, lhs_string->offset, lhs_string->value.size);
    struct sv rhs_value = sv_slice(rhs_string->value, rhs_string->offset, rhs_string->value.size);

    size_t lhs_length = lhs_value.size;
    size_t rhs_length = rhs_value.size;

    if (size > lhs_length + 1 || size > rhs_length + 1)
        return CreateAPInvalid(ctx);

    for (size_t i = 0; i < size; i++) {
        unsigned char lhs_byte = i < lhs_length ? lhs_value.data[i] : 0;
        unsigned char rhs_byte = i < rhs_length ? rhs_value.data[i] : 0;

        if (lhs_byte != rhs_byte)
            return apint_mpi(ctx, expr->type->base, u64_to_mpi(lhs_byte < rhs_byte ? -1 : 1));

        if (lhs_byte == '\0')
            return apint_mpi(ctx, expr->type->base, u64_to_mpi(0));
    }

    return apint_mpi(ctx, expr->type->base, u64_to_mpi(0));
}

static struct APValue *eval_builtin_wcschr(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *ptr = eval_expr(ctx, arg1);
    struct APValue *chr = eval_expr(ctx, arg2);

    if (!IsAPWideString(ptr) || !IsAPInt(chr))
        return CreateAPInvalid(ctx);

    auto string = container_of(ptr, struct APWideString, base);
    struct sv sv = sv_slice(string->value, string->offset, string->value.size);

    auto ivalue = container_of(chr, struct APInt, base);
    unsigned char target = mps_to_u64(ivalue->value);

    for (size_t i = 0; i <= sv.size; i++) {
        unsigned char byte = i < sv.size ? sv.data[i] : 0;

        if (byte == target)
            return CreateAPWideString(ctx, sv, i);

        if (byte == '\0')
            return apint_u64(ctx, expr->type->base, 0);
    }

    return apint_u64(ctx, expr->type->base, 0);
}

static struct APValue *eval_builtin_wcscmp(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APValue *lhs = eval_expr(ctx, arg1);
    struct APValue *rhs = eval_expr(ctx, arg2);

    if (!IsAPWideString(lhs) || !IsAPWideString(rhs))
        return CreateAPInvalid(ctx);

    auto lhs_string = container_of(lhs, struct APWideString, base);
    auto rhs_string = container_of(rhs, struct APWideString, base);

    struct sv lhs_value = sv_slice(lhs_string->value, lhs_string->offset, lhs_string->value.size);
    struct sv rhs_value = sv_slice(rhs_string->value, rhs_string->offset, rhs_string->value.size);

    size_t lhs_length = lhs_value.size;
    size_t rhs_length = rhs_value.size;

    size_t length = max(lhs_length, rhs_length);
    for (size_t i = 0; i <= length; i++) {
        unsigned char lhs_byte = i < lhs_length ? lhs_value.data[i] : 0;
        unsigned char rhs_byte = i < rhs_length ? rhs_value.data[i] : 0;

        if (lhs_byte != rhs_byte)
            return apint_mpi(ctx, expr->type->base, u64_to_mpi(lhs_byte < rhs_byte ? -1 : 1));

        if (lhs_byte == '\0')
            return apint_mpi(ctx, expr->type->base, u64_to_mpi(0));
    }

    return apint_mpi(ctx, expr->type->base, u64_to_mpi(0));
}

static struct APValue *eval_builtin_wcslen(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPWideString(value))
        return CreateAPInvalid(ctx);

    auto string = container_of(value, struct APWideString, base);
    struct sv sv = sv_slice(string->value, string->offset, string->value.size);

    for (size_t i = 0; i < sv.size; i++) {
        if (sv.data[i] == '\0')
            return apint_u64(ctx, expr->type->base, i);
    }

    return apint_u64(ctx, expr->type->base, sv.size);
}

static struct APValue *eval_builtin_wcsncmp(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct APValue *lhs = eval_expr(ctx, arg1);
    struct APValue *rhs = eval_expr(ctx, arg2);
    struct APValue *len = eval_expr(ctx, arg3);

    if (IsAPInvalid(lhs) || IsAPInvalid(rhs) || !IsAPInt(len))
        return CreateAPInvalid(ctx);

    auto ival = container_of(len, struct APInt, base);
    size_t size = mps_to_u64(ival->value);

    if (!size)
        return apint_mpi(ctx, expr->type->base, u64_to_mpi(0));

    if (!IsAPWideString(lhs) || !IsAPWideString(rhs))
        return CreateAPInvalid(ctx);

    auto lhs_string = container_of(lhs, struct APWideString, base);
    auto rhs_string = container_of(rhs, struct APWideString, base);

    struct sv lhs_value = sv_slice(lhs_string->value, lhs_string->offset, lhs_string->value.size);
    struct sv rhs_value = sv_slice(rhs_string->value, rhs_string->offset, rhs_string->value.size);

    if (size > lhs_value.size + 1 || size > rhs_value.size + 1)
        return CreateAPInvalid(ctx);

    for (size_t i = 0; i < size; i++) {
        unsigned char lhs_byte = i < lhs_value.size ? lhs_value.data[i] : 0;
        unsigned char rhs_byte = i < rhs_value.size ? rhs_value.data[i] : 0;

        if (lhs_byte != rhs_byte)
            return apint_mpi(ctx, expr->type->base, u64_to_mpi(lhs_byte < rhs_byte ? -1 : 1));

        if (lhs_byte == '\0')
            return apint_mpi(ctx, expr->type->base, u64_to_mpi(0));
    }

    return apint_mpi(ctx, expr->type->base, u64_to_mpi(0));
}

static struct APValue *eval_builtin_wmemchr(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct APValue *ptr = eval_expr(ctx, arg1);
    struct APValue *chr = eval_expr(ctx, arg2);
    struct APValue *len = eval_expr(ctx, arg3);

    if (IsAPInvalid(ptr) || !IsAPInt(chr) || !IsAPInt(len))
        return CreateAPInvalid(ctx);

    auto ival = container_of(len, struct APInt, base);
    size_t size = mps_to_u64(ival->value);

    if (!size)
        return apint_u64(ctx, expr->type->base, 0);

    if (!IsAPWideString(ptr))
        return CreateAPInvalid(ctx);

    auto string = container_of(ptr, struct APWideString, base);
    struct sv sv = sv_slice(string->value, string->offset, string->value.size);

    if (size > sv.size + 1)
        return CreateAPInvalid(ctx);

    auto ivalue = container_of(chr, struct APInt, base);
    unsigned char target = mps_to_u64(ivalue->value);

    for (size_t i = 0; i < size; i++) {
        unsigned char byte = i < sv.size ? sv.data[i] : 0;

        if (byte == target)
            return CreateAPWideString(ctx, sv, i);
    }

    return apint_u64(ctx, expr->type->base, 0);
}

static struct APValue *eval_builtin_wmemcmp(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct APValue *lhs = eval_expr(ctx, arg1);
    struct APValue *rhs = eval_expr(ctx, arg2);
    struct APValue *len = eval_expr(ctx, arg3);

    if (IsAPInvalid(lhs) || IsAPInvalid(rhs) || !IsAPInt(len))
        return CreateAPInvalid(ctx);

    auto ival = container_of(len, struct APInt, base);
    size_t size = mps_to_u64(ival->value);

    if (!size)
        return apint_mpi(ctx, expr->type->base, u64_to_mpi(0));

    if (!IsAPWideString(lhs) || !IsAPWideString(rhs))
        return CreateAPInvalid(ctx);

    auto lhs_string = container_of(lhs, struct APWideString, base);
    auto rhs_string = container_of(rhs, struct APWideString, base);

    struct sv lhs_value = sv_slice(lhs_string->value, lhs_string->offset, lhs_string->value.size);
    struct sv rhs_value = sv_slice(rhs_string->value, rhs_string->offset, rhs_string->value.size);

    if (size > lhs_value.size + 1 || size > rhs_value.size + 1)
        return CreateAPInvalid(ctx);

    for (size_t i = 0; i < size; i++) {
        unsigned char lhs_byte = i < lhs_value.size ? lhs_value.data[i] : 0;
        unsigned char rhs_byte = i < rhs_value.size ? rhs_value.data[i] : 0;

        if (lhs_byte != rhs_byte)
            return apint_mpi(ctx, expr->type->base, u64_to_mpi(lhs_byte < rhs_byte ? -1 : 1));
    }

    return apint_mpi(ctx, expr->type->base, u64_to_mpi(0));
}

static struct APValue *eval_call_expr(struct ASTContext *ctx, struct CallExpr *expr)
{
    enum BuiltinFunctionClass builtin = expr_builtin_function(expr->callee);
    if (builtin == BuiltinNone)
        return CreateAPInvalid(ctx);

    switch (builtin) {
    case BuiltinAbs:
        return eval_builtin_abs(ctx, expr);

    case BuiltinAddressof: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        return eval_lvalue_address(ctx, arg);
    }

    case BuiltinAlignDown:
        return eval_builtin_align_down(ctx, expr);

    case BuiltinAlignUp:
        return eval_builtin_align_up(ctx, expr);

    case BuiltinArithmeticFence: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        return eval_expr(ctx, arg);
    }

    case BuiltinAtomicAlwaysLockFree:
        return eval_builtin_atomic_always_lock_free(ctx, expr);

    case BuiltinAtomicIsLockFree:
        return eval_builtin_atomic_is_lock_free(ctx, expr);

    case BuiltinBcmp:
        return eval_builtin_memcmp(ctx, expr);

    case BuiltinBitreverse:
        return eval_builtin_bitreverse(ctx, expr);

    case BuiltinBswap:
        return eval_builtin_bswap(ctx, expr);

    case BuiltinC11AtomicIsLockFree:
        return eval_builtin_c11_atomic_is_lock_free(ctx, expr);

    case BuiltinCharMemchr:
        return eval_builtin_memchr(ctx, expr);

    case BuiltinClassifyType: {
        struct mpi value = eval_builtin_classify_type(ctx, expr);
        return apint_mpi(ctx, expr->type->base, value);
    }

    case BuiltinClrsb:
        return eval_builtin_clrsb(ctx, expr);

    case BuiltinClz:
        return eval_builtin_clz(ctx, expr);

    case BuiltinConstantP: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct APValue *value = eval_expr(ctx, arg);
        return apint_u64(ctx, expr->type->base, IsAPConst(value) && !IsAPLValue(value));
    }

    case BuiltinCopysign:
        return eval_builtin_copysign(ctx, expr);

    case BuiltinCtz:
        return eval_builtin_ctz(ctx, expr);

    case BuiltinDynamicObjectSize:
        return eval_builtin_object_size(ctx, expr);

    case BuiltinEhReturnDataRegno:
        return eval_builtin_eh_return_data_regno(ctx, expr);

    case BuiltinElementwiseAbs:
        return eval_builtin_elementwise_abs(ctx, expr);

    case BuiltinElementwiseAddSat:
        return eval_builtin_elementwise_add_sat(ctx, expr);

    case BuiltinElementwiseBitreverse:
        return eval_builtin_bitreverse(ctx, expr);

    case BuiltinElementwiseClmul:
        return eval_builtin_elementwise_clmul(ctx, expr);

    case BuiltinElementwiseClz:
        return eval_builtin_clz(ctx, expr);

    case BuiltinElementwiseCtz:
        return eval_builtin_ctz(ctx, expr);

    case BuiltinElementwiseFma:
        return eval_builtin_elementwise_fma(ctx, expr);

    case BuiltinElementwiseFshl:
        return eval_builtin_elementwise_funnel_shift(ctx, expr, true);

    case BuiltinElementwiseFshr:
        return eval_builtin_elementwise_funnel_shift(ctx, expr, false);

    case BuiltinElementwiseMax:
        return eval_builtin_elementwise_max(ctx, expr);

    case BuiltinElementwiseMin:
        return eval_builtin_elementwise_min(ctx, expr);

    case BuiltinElementwisePdep:
        return eval_builtin_elementwise_pdep(ctx, expr);

    case BuiltinElementwisePext:
        return eval_builtin_elementwise_pext(ctx, expr);

    case BuiltinElementwisePopcount:
        return eval_builtin_popcount(ctx, expr);

    case BuiltinElementwiseSubSat:
        return eval_builtin_elementwise_sub_sat(ctx, expr);

    case BuiltinExpect:
    case BuiltinExpectWithProbability: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        return eval_expr(ctx, arg);
    }

    case BuiltinFabs:
        return eval_builtin_fabs(ctx, expr);

    case BuiltinFfs:
        return eval_builtin_ffs(ctx, expr);

    case BuiltinFmax:
        return eval_builtin_fmax(ctx, expr);

    case BuiltinFmaximumNum:
        return eval_builtin_fmaximum_num(ctx, expr);

    case BuiltinFmin:
        return eval_builtin_fmin(ctx, expr);

    case BuiltinFminimumNum:
        return eval_builtin_fminimum_num(ctx, expr);

    case BuiltinFpclassify:
        return eval_builtin_fpclassify(ctx, expr);

    case BuiltinInf: {
        struct mpf_type semantics = type_float_semantics(ctx, expr->type->base);
        return CreateAPFloat(ctx, mpf_inf(false, semantics));
    }

    case BuiltinIsAligned:
        return eval_builtin_is_aligned(ctx, expr);

    case BuiltinIsfinite:
        return eval_builtin_isfinite(ctx, expr);

    case BuiltinIsfpclass:
        return eval_builtin_isfpclass(ctx, expr);

    case BuiltinIsgreater:
        return eval_builtin_isgreater(ctx, expr);

    case BuiltinIsgreaterequal:
        return eval_builtin_isgreaterequal(ctx, expr);

    case BuiltinIsless:
        return eval_builtin_isless(ctx, expr);

    case BuiltinIslessequal:
        return eval_builtin_islessequal(ctx, expr);

    case BuiltinIslessgreater:
        return eval_builtin_islessgreater(ctx, expr);

    case BuiltinIsunordered:
        return eval_builtin_isunordered(ctx, expr);

    case BuiltinIsinf:
        return eval_builtin_isinf(ctx, expr);

    case BuiltinIsinfSign:
        return eval_builtin_isinf_sign(ctx, expr);

    case BuiltinIsnan:
        return eval_builtin_isnan(ctx, expr);

    case BuiltinIsnormal:
        return eval_builtin_isnormal(ctx, expr);

    case BuiltinIssignaling:
        return eval_builtin_issignaling(ctx, expr);

    case BuiltinIssubnormal:
        return eval_builtin_issubnormal(ctx, expr);

    case BuiltinIszero:
        return eval_builtin_iszero(ctx, expr);

    case BuiltinLaunder: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        return eval_expr(ctx, arg);
    }

    case BuiltinMemchr:
        return eval_builtin_memchr(ctx, expr);

    case BuiltinMemcmp:
        return eval_builtin_memcmp(ctx, expr);

    case BuiltinMemcpy:
        return eval_builtin_memcpy(ctx, expr);

    case BuiltinMemmove:
        return eval_builtin_memmove(ctx, expr);

    case BuiltinWmemcpy:
        return eval_builtin_wmemcpy(ctx, expr);

    case BuiltinWmemmove:
        return eval_builtin_wmemmove(ctx, expr);

    case BuiltinNan:
        return eval_builtin_nan(ctx, expr, false);

    case BuiltinNans:
        return eval_builtin_nan(ctx, expr, true);

    case BuiltinObjectSize:
        return eval_builtin_object_size(ctx, expr);

    case BuiltinParity:
        return eval_builtin_parity(ctx, expr);

    case BuiltinPopcount:
        return eval_builtin_popcount(ctx, expr);

    case BuiltinRotateLeft:
        return eval_builtin_rotate_left(ctx, expr);

    case BuiltinRotateRight:
        return eval_builtin_rotate_right(ctx, expr);

    case BuiltinSignbit:
        return eval_builtin_signbit(ctx, expr);

    case BuiltinStdcBitCeil:
        return eval_builtin_stdc_bit_ceil(ctx, expr);

    case BuiltinStdcBitFloor:
        return eval_builtin_stdc_bit_floor(ctx, expr);

    case BuiltinStdcBitWidth:
        return eval_builtin_stdc_bit_width(ctx, expr);

    case BuiltinStdcCountOnes:
        return eval_builtin_stdc_count_ones(ctx, expr);

    case BuiltinStdcCountZeros:
        return eval_builtin_stdc_count_zeros(ctx, expr);

    case BuiltinStdcFirstLeadingOne:
        return eval_builtin_stdc_first_leading_one(ctx, expr);

    case BuiltinStdcFirstLeadingZero:
        return eval_builtin_stdc_first_leading_zero(ctx, expr);

    case BuiltinStdcFirstTrailingOne:
        return eval_builtin_stdc_first_trailing_one(ctx, expr);

    case BuiltinStdcFirstTrailingZero:
        return eval_builtin_stdc_first_trailing_zero(ctx, expr);

    case BuiltinStdcHasSingleBit:
        return eval_builtin_stdc_has_single_bit(ctx, expr);

    case BuiltinStdcLeadingOnes:
        return eval_builtin_stdc_leading_ones(ctx, expr);

    case BuiltinStdcLeadingZeros:
        return eval_builtin_stdc_leading_zeros(ctx, expr);

    case BuiltinStdcTrailingOnes:
        return eval_builtin_stdc_trailing_ones(ctx, expr);

    case BuiltinStdcTrailingZeros:
        return eval_builtin_stdc_trailing_zeros(ctx, expr);

    case BuiltinStrchr:
        return eval_builtin_strchr(ctx, expr);

    case BuiltinStrcmp:
        return eval_builtin_strcmp(ctx, expr);

    case BuiltinStrlen:
        return eval_builtin_strlen(ctx, expr);

    case BuiltinStrncmp:
        return eval_builtin_strncmp(ctx, expr);

    case BuiltinWcschr:
        return eval_builtin_wcschr(ctx, expr);

    case BuiltinWcscmp:
        return eval_builtin_wcscmp(ctx, expr);

    case BuiltinWcslen:
        return eval_builtin_wcslen(ctx, expr);

    case BuiltinWcsncmp:
        return eval_builtin_wcsncmp(ctx, expr);

    case BuiltinWmemchr:
        return eval_builtin_wmemchr(ctx, expr);

    case BuiltinWmemcmp:
        return eval_builtin_wmemcmp(ctx, expr);

    default:
        return CreateAPInvalid(ctx);
    }
}

static struct APValue *eval_cast_expr(struct ASTContext *ctx, struct CastExpr *expr)
{
    struct Expr *sub = expr_unsugar(expr->sub);
    struct APValue *value = eval_expr(ctx, sub);

    switch (expr->opcode) {
    case CE_NoOp:
    case CE_FunctionToPointerDecay:
        return value;

    case CE_LValueToRValue:
        if (IsAPLValue(value))
            return CreateAPInvalid(ctx);

        return value;

    case CE_ToVoid:
        return CreateAPInvalid(ctx);

    case CE_BitCast:
        if (IsAPLValue(value) || IsAPArray(value) || IsAPString(value) || IsAPWideString(value))
            return value;

    case CE_IntegralToPointer:
    case CE_NullToPointer:
    case CE_IntegralCast:
    case CE_PointerToIntegral: {
        if (!IsAPInt(value))
            return CreateAPInvalid(ctx);

        auto ival = container_of(value, struct APInt, base);
        struct mps value = apint_cast(ctx, ival->value, expr->type->base);
        return CreateAPInt(ctx, value);
    }

    case CE_IntegralToBoolean: {
        if (!IsAPInt(value))
            return CreateAPInvalid(ctx);

        auto ival = container_of(value, struct APInt, base);
        return apint_u64(ctx, expr->type->base, mps_sign(ival->value));
    }

    case CE_IntegralToFloating: {
        if (!IsAPInt(value))
            return CreateAPInvalid(ctx);

        auto ival = container_of(value, struct APInt, base);
        struct mpf_type semantics = type_float_semantics(ctx, expr->type->base);
        return CreateAPFloat(ctx, mps_to_mpf(ival->value, semantics));
    }

    case CE_FloatingCast: {
        if (!IsAPFloat(value))
            return CreateAPInvalid(ctx);

        auto fval = container_of(value, struct APFloat, base);
        return CreateAPFloat(ctx, mpf_convert(fval->value, type_float_semantics(ctx, expr->type->base)));
    }

    case CE_FloatingToIntegral: {
        if (!IsAPFloat(value))
            return CreateAPInvalid(ctx);

        auto fval = container_of(value, struct APFloat, base);
        struct Type *canon = type_desugar(expr->type->base);

        size_t size = type_bitsof(ctx, canon);
        return CreateAPInt(ctx, mpf_to_mps(fval->value, size, IsSignedIntegerOrEnumerationType(ctx, canon)));
    }

    case CE_FloatingToBoolean: {
        if (!IsAPFloat(value))
            return CreateAPInvalid(ctx);

        auto fval = container_of(value, struct APFloat, base);
        return apint_u64(ctx, expr->type->base, mpf_sign(fval->value));
    }

    case CE_PointerToBoolean: {
        if (IsAPString(value) || IsAPWideString(value))
            return apint_u64(ctx, expr->type->base, 1);

        if (!IsAPInt(value))
            return CreateAPInvalid(ctx);

        auto ival = container_of(value, struct APInt, base);
        return apint_u64(ctx, expr->type->base, mps_sign(ival->value));
    }

    case CE_ArrayToPointerDecay: {
        if (sub->kind == StringLiteral || sub->kind == PredefinedExpr) {
            auto str = container_of(sub, struct StringLiteral, expr);
            struct QualType *element = GetElementType(ctx, sub->type);

            if (IsCharType(element->base))
                return CreateAPString(ctx, str->value, 0);

            return CreateAPWideString(ctx, str->value, 0);
        }

        struct APValue *address = eval_lvalue_address(ctx, sub);
        if (IsAPLValue(address))
            return address;

        if (IsAPArray(value))
            return value;

        return CreateAPInvalid(ctx);
    }

    case CE_IntegralRealToComplex: {
        if (!IsAPInt(value))
            return CreateAPInvalid(ctx);

        auto integer = container_of(value, struct APInt, base);
        struct QualType *elem = GetElementType(ctx, expr->type);
        struct mps zero = apint_cast(ctx, u64_to_mps(0), elem->base);
        return CreateAPComplexInt(ctx, integer->value, zero);
    }

    case CE_FloatingRealToComplex: {
        if (!IsAPFloat(value))
            return CreateAPInvalid(ctx);

        auto floating = container_of(value, struct APFloat, base);
        struct QualType *elem = GetElementType(ctx, expr->type);
        struct mpf zero = f64_to_mpf(0.0, type_float_semantics(ctx, elem->base));
        return CreateAPComplexFloat(ctx, floating->value, zero);
    }

    case CE_IntegralComplexToReal: {
        if (!IsAPComplexInt(value))
            return CreateAPInvalid(ctx);

        auto complex = container_of(value, struct APComplexInt, base);
        return CreateAPInt(ctx, complex->real);
    }

    case CE_FloatingComplexToReal: {
        if (!IsAPComplexFloat(value))
            return CreateAPInvalid(ctx);

        auto complex = container_of(value, struct APComplexFloat, base);
        return CreateAPFloat(ctx, complex->real);
    }

    case CE_IntegralComplexCast: {
        if (!IsAPComplexInt(value))
            return CreateAPInvalid(ctx);

        auto complex = container_of(value, struct APComplexInt, base);
        struct QualType *elem = GetElementType(ctx, expr->type);

        struct mps real = apint_cast(ctx, complex->real, elem->base);
        struct mps imag = apint_cast(ctx, complex->imag, elem->base);
        return CreateAPComplexInt(ctx, real, imag);
    }

    case CE_FloatingComplexCast: {
        if (!IsAPComplexFloat(value))
            return CreateAPInvalid(ctx);

        auto complex = container_of(value, struct APComplexFloat, base);
        struct QualType *elem = GetElementType(ctx, expr->type);
        struct mpf_type semantics = type_float_semantics(ctx, elem->base);

        struct mpf real = mpf_convert(complex->real, semantics);
        struct mpf imag = mpf_convert(complex->imag, semantics);
        return CreateAPComplexFloat(ctx, real, imag);
    }

    case CE_IntegralComplexToFloatingComplex: {
        if (!IsAPComplexInt(value))
            return CreateAPInvalid(ctx);

        auto complex = container_of(value, struct APComplexInt, base);
        struct QualType *elem = GetElementType(ctx, expr->type);
        struct mpf_type semantics = type_float_semantics(ctx, elem->base);

        struct mpf real = mps_to_mpf(complex->real, semantics);
        struct mpf imag = mps_to_mpf(complex->imag, semantics);
        return CreateAPComplexFloat(ctx, real, imag);
    }

    case CE_FloatingComplexToIntegralComplex: {
        if (!IsAPComplexFloat(value))
            return CreateAPInvalid(ctx);

        auto complex = container_of(value, struct APComplexFloat, base);
        struct QualType *elem = GetElementType(ctx, expr->type);

        size_t bits = type_bitsof(ctx, elem->base);
        bool is_signed = IsSignedIntegerOrEnumerationType(ctx, elem->base);

        struct mps real = mpf_to_mps(complex->real, bits, is_signed);
        struct mps imag = mpf_to_mps(complex->imag, bits, is_signed);
        return CreateAPComplexInt(ctx, real, imag);
    }

    case CE_IntegralComplexToBoolean:
        if (!IsAPComplexInt(value))
            return CreateAPInvalid(ctx);

        return apint_u64(ctx, expr->type->base, !IsAPZero(value));

    case CE_FloatingComplexToBoolean:
        if (!IsAPComplexFloat(value))
            return CreateAPInvalid(ctx);

        return apint_u64(ctx, expr->type->base, !IsAPZero(value));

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

            offset += record_offset(ctx, record, &it->field->vdecl);
            type = it->field->type;
            continue;
        }

        if (it->index) {
            assert(IsArrayType(canon->base));
            auto arr_ty = type_container_of(canon, struct IncompleteArrayType);

            struct APValue *value = eval_expr(ctx, it->index);
            if (!IsAPInt(value))
                return CreateAPLValue(ctx, nullptr, 0);

            auto ival = container_of(value, struct APInt, base);
            offset += mps_to_s64(ival->value) * type_sizeof(ctx, arr_ty->elem->base);
            type = arr_ty->elem;
            continue;
        }

        return CreateAPInvalid(ctx);
    }

    return apint_u64(ctx, GetSizeType(ctx)->base, offset);
}

struct APValue *eval_expr(struct ASTContext *ctx, struct Expr *expr)
{
    expr = expr_unsugar(expr);
    switch (expr->kind) {
    case NullptrLiteralExpr:
        return apint_u64(ctx, GetUIntPtrType(ctx)->base, 0);

    case IntegerLiteral: {
        auto derived = container_of(expr, struct IntegerLiteral, expr);
        return CreateAPInt(ctx, derived->value);
    }

    case BoolLiteralExpr: {
        auto derived = container_of(expr, struct BoolLiteral, expr);
        return apint_u64(ctx, derived->type->base, derived->value);
    }

    case CharacterLiteral: {
        auto derived = container_of(expr, struct CharacterLiteral, expr);
        return apint_u64(ctx, derived->type->base, derived->value);
    }

    case FloatingLiteral: {
        auto derived = container_of(expr, struct FloatingLiteral, expr);
        return CreateAPFloat(ctx, derived->value);
    }

    case StringLiteral:
    case PredefinedExpr: {
        auto derived = container_of(expr, struct StringLiteral, expr);

        struct sv str = derived->value;
        struct QualType *element = GetElementType(ctx, derived->type);

        struct APValue *result = CreateAPArray(ctx, str.size + 1);
        auto array = container_of(result, struct APArray, base);

        for (size_t i = 0; i < str.size; i++) {
            array->elems[i] = apint_u64(ctx, element->base, str.data[i]);
        }

        array->elems[str.size] = apint_u64(ctx, element->base, 0);
        return result;
    }

    case ImplicitValueInitExpr:
        return APValue_Zero(ctx, expr->type->base);

    case InitListExpr: {
        auto derived = container_of(expr, struct InitListExpr, expr);

        struct QualType *canon = type_canonical(ctx, derived->type);
        if (IsComplexType(canon->base))
            return eval_init_complex(ctx, derived);

        if (IsRecordType(canon->base)) {
            auto record_ty = type_container_of(canon, struct RecordType);
            return eval_init_record(ctx, derived, record_ty);
        }

        if (IsConstantArrayType(canon->base)) {
            auto first = list_first_entry_or_null(&derived->inits, struct Expr, node);
            if (first && IsStringLiteralInit(ctx, first, canon))
                return eval_expr(ctx, first);

            size_t index = 0;
            size_t count = list_count_nodes(&derived->inits);

            struct APValue *new = CreateAPArray(ctx, count);
            auto array = container_of(new, struct APArray, base);

            struct Expr *it;
            list_for_each_entry (it, &derived->inits, node) {
                array->elems[index++] = eval_expr(ctx, it);
            }

            return new;
        }

        unreachable();
    }

    case CompoundLiteralExpr: {
        auto derived = container_of(expr, struct CompoundLiteralExpr, expr);
        return eval_expr(ctx, &derived->init->expr);
    }

    case UnaryExpr: {
        auto derived = container_of(expr, struct UnaryExpr, expr);
        return eval_unary_expr(ctx, derived);
    }

    case BinaryExpr: {
        auto derived = container_of(expr, struct BinaryExpr, expr);
        return eval_binary_expr(ctx, derived);
    }

    case ConditionalExpr:
    case BinaryConditionalExpr: {
        auto derived = container_of(expr, struct ConditionalExpr, expr);
        return eval_conditional_expr(ctx, derived);
    }

    case ImplicitCastExpr:
    case CStyleCastExpr: {
        auto derived = container_of(expr, struct CastExpr, expr);
        return eval_cast_expr(ctx, derived);
    }

    case DeclRefExpr: {
        auto derived = container_of(expr, struct DeclRefExpr, expr);
        return eval_decl_ref_expr(ctx, derived);
    }

    case MaterializeTemporaryExpr: {
        auto derived = container_of(expr, struct MaterializeTemporaryExpr, expr);
        return eval_expr(ctx, derived->sub);
    }

    case MemberExpr: {
        auto derived = container_of(expr, struct MemberExpr, expr);
        return eval_member_expr(ctx, derived);
    }

    case CallExpr: {
        auto derived = container_of(expr, struct CallExpr, expr);
        return eval_call_expr(ctx, derived);
    }

    case UnaryExprOrTypeTraitExpr: {
        auto derived = container_of(expr, struct UnaryExprOrTypeTraitExpr, expr);
        return eval_unary_expr_or_type_trait(ctx, derived);
    }

    case OffsetOfExpr: {
        auto derived = container_of(expr, struct OffsetOfExpr, expr);
        return eval_offsetof_expr(ctx, derived);
    }

    default:
        return CreateAPInvalid(ctx);
    }
}

bool eval_bool_expr(struct ASTContext *ctx, struct Expr *expr, bool *eval)
{
    struct APValue *value = eval_expr(ctx, expr);
    if (!IsAPInt(value) && !IsAPFloat(value) && !IsAPComplexInt(value) && !IsAPComplexFloat(value))
        return false;

    *eval = !IsAPZero(value);
    return true;
}
