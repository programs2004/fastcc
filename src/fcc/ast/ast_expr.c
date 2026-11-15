#include "ast_expr.h"

#include "ast_type.h"

#include "linux/minmax.h"
#include "linux/overflow.h"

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

    struct Type *type = type_canonical(lvalue->symbol->type->base);
    if (!IsObjectType(ctx, type) || !IsCompleteType(ctx, type) ||
        (IsArrayType(type) && IsVariablyModifiedType(ctx, type)))
        return 0;

    size_t size = type_sizeof(ctx, type);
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

        struct QualType *canon = type_desugar(ctx, derived->sub->type);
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

bool IsNullPointerConstant(struct ASTContext *ctx, struct Expr *expr)
{
    struct Type *type = type_canonical(expr->type->base);
    if (IsNullptrType(type))
        return true;

    if (IsIntegralType(type)) {
        struct APValue *value = eval_expr(ctx, expr);
        return IsAPInt(value) && IsAPZero(value);
    }

    expr = expr_unsugar(expr);
    if (expr->kind == CStyleCastExpr) {
        auto cast = container_of(expr, struct CastExpr, expr);

        struct Type *canon = type_canonical(expr->type->base);
        if (!IsPointerType(canon))
            return false;

        struct QualType *pointee = GetPointeeType(expr->type->base);
        if (!IsVoidType(pointee->base))
            return false;

        return IsNullPointerConstant(ctx, cast->sub);
    }

    return false;
}

static bool IsCompatiblePointerTypes(struct ASTContext *ctx, struct Type *a, struct Type *b)
{
    struct Type *canonA = type_canonical(a);
    struct Type *canonB = type_canonical(b);

    if (!IsPointerType(canonA) || !IsPointerType(canonB))
        return false;

    canonA = type_canonical(GetPointeeType(a)->base);
    canonB = type_canonical(GetPointeeType(b)->base);

    if (IsVoidType(canonA) && IsVoidType(canonB))
        return true;

    if (IsVoidType(canonA))
        return IsObjectType(ctx, canonB);

    if (IsVoidType(canonB))
        return IsObjectType(ctx, canonA);

    return type_unqual_equals(ctx, canonA, canonB);
}

static bool IsLaxVectorConversion(struct ASTContext *ctx, struct Type *VT, struct Type *OT)
{
    auto vector = container_of(VT, struct VectorType, type);
    size_t size = vector->count * type_sizeof(ctx, vector->elem->base);

    if (IsVectorType(OT)) {
        auto other = container_of(OT, struct VectorType, type);
        return size == other->count * type_sizeof(ctx, other->elem->base);
    }

    if (IsExtVectorType(VT))
        return false;

    if (!IsIntegralType(OT) && !IsFloatingType(OT))
        return false;

    return size == type_sizeof(ctx, OT);
}

static bool IsAssignmentCompatibleTypes(struct ASTContext *ctx, struct Type *dst, struct Type *src)
{
    struct Type *canonDst = type_canonical(dst);
    struct Type *canonSrc = type_canonical(src);

    if (IsArithmeticType(canonDst) && IsArithmeticType(canonSrc))
        return true;

    if (IsRecordType(canonDst) && IsRecordType(canonSrc))
        return type_unqual_equals(ctx, canonDst, canonSrc);

    if (IsPointerType(canonDst) && IsPointerType(canonSrc))
        return true;

    if ((IsPointerType(canonDst) || IsNullptrType(canonDst)) && IsNullptrType(canonSrc))
        return true;

    if (IsBoolType(canonDst) && (IsPointerType(canonSrc) || IsNullptrType(canonSrc)))
        return true;

    if (IsExtVectorType(canonDst) && IsExtVectorType(canonSrc)) {
        if (type_unqual_equals(ctx, canonDst, canonSrc))
            return true;

        auto VT = container_of(canonDst, struct VectorType, type);
        auto OT = container_of(canonSrc, struct VectorType, type);
        return IsBoolType(VT->elem->base) && IsIntegralType(OT->elem->base) && VT->count == OT->count;
    }

    if (IsExtVectorType(canonDst) && (IsIntegralType(canonSrc) || IsFloatingType(canonSrc)))
        return true;

    if (IsVectorType(canonSrc)) {
        auto vector = container_of(canonSrc, struct VectorType, type);
        if (IsVectorType(canonDst) || vector->count == 1)
            return IsLaxVectorConversion(ctx, canonSrc, canonDst);
    }

    return false;
}

bool IsAssignmentCompatible(struct ASTContext *ctx, struct Expr *expr, struct Type *type)
{
    FunctionArrayLValueConversion(ctx, &expr);

    if (IsAssignmentCompatibleTypes(ctx, type, expr->type->base))
        return true;

    struct Type *dst = type_canonical(type);
    return (IsPointerType(dst) || IsNullptrType(dst)) && IsNullPointerConstant(ctx, expr);
}

bool IsExprDiscardsQualifiers(struct ASTContext *ctx, struct Type *dst, struct Type *src)
{
    struct Type *canonDst = type_canonical(dst);
    struct Type *canonSrc = type_canonical(src);

    if (!IsPointerType(canonDst) || !IsPointerType(canonSrc))
        return false;

    struct QualType *pointeeDst = type_desugar(ctx, GetPointeeType(dst));
    struct QualType *pointeeSrc = type_desugar(ctx, GetPointeeType(src));

    if (!(pointeeDst->quals & TQ_CONST) && (pointeeSrc->quals & TQ_CONST))
        return true;

    if (!(pointeeDst->quals & TQ_RESTRICT) && (pointeeSrc->quals & TQ_RESTRICT))
        return true;

    if (!(pointeeDst->quals & TQ_VOLATILE) && (pointeeSrc->quals & TQ_VOLATILE))
        return true;

    return false;
}

static void ImpCastExprToType(struct ASTContext *ctx, struct Expr **expr, struct QualType *type, enum CastKind kind)
{
    if ((*expr)->kind == ImplicitCastExpr) {
        auto imp = container_of(*expr, struct CastExpr, expr);
        if (imp->opcode == kind) {
            imp->type = type;
            return;
        }
    }

    *expr = CreateImplicitCastExpr(ctx, kind, type, *expr);
}

struct QualType *FunctionArrayConversion(struct ASTContext *ctx, struct Expr **expr)
{
    struct Type *canon = type_canonical((*expr)->type->base);
    if (IsArrayType(canon)) {
        struct QualType *elem = GetElementType(ctx, (*expr)->type);
        struct QualType *pointer = CreatePointerType(ctx, elem);
        ImpCastExprToType(ctx, expr, pointer, CE_ArrayToPointerDecay);
    } else if (IsFunctionProtoType(canon)) {
        struct QualType *ptr_ty = CreatePointerType(ctx, (*expr)->type);
        ImpCastExprToType(ctx, expr, ptr_ty, CE_FunctionToPointerDecay);
    }

    return (*expr)->type;
}

struct QualType *LValueConversion(struct ASTContext *ctx, struct Expr **expr)
{
    struct Type *canon = type_canonical((*expr)->type->base);
    if (IsArrayType(canon) || IsFunctionProtoType(canon) || IsVoidType(canon))
        return (*expr)->type;

    if (IsGLValueExpr(*expr)) {
        struct QualType *unqual = type_unqual(ctx, (*expr)->type);
        ImpCastExprToType(ctx, expr, unqual, CE_LValueToRValue);
    }

    return (*expr)->type;
}

struct QualType *FunctionArrayLValueConversion(struct ASTContext *ctx, struct Expr **expr)
{
    FunctionArrayConversion(ctx, expr);
    return LValueConversion(ctx, expr);
}

void IgnoredValueConversions(struct ASTContext *ctx, struct Expr **expr)
{
    struct Type *canon = type_canonical((*expr)->type->base);
    if (IsGLValueExpr(*expr) && IsEnumType(canon) && !IsCompleteType(ctx, canon)) {
        ImpCastExprToType(ctx, expr, GetVoidType(ctx), CE_ToVoid);
        return;
    }

    struct QualType *type = FunctionArrayLValueConversion(ctx, expr);

    canon = type_canonical(type->base);
    if (!IsVoidType(canon) && !IsCompleteType(ctx, canon)) {
        report_error(ctx->report, (*expr)->Loc, "incomplete type '%T' where a complete type is required", type);
    }
}

static void PrepareVectorSplat(struct ASTContext *ctx, struct Expr **expr, struct QualType *type)
{
    struct Type *src = type_canonical((*expr)->type->base);
    struct QualType *elem = GetElementType(ctx, type);

    struct Type *canon = type_canonical(type->base);
    if (IsExtVectorType(canon) && IsBoolType(src) && !IsBoolType(elem->base)) {
        struct QualType *IntegralTy = IsFloatingType(elem->base) ? GetIntType(ctx) : elem;
        ImpCastExprToType(ctx, expr, IntegralTy, CE_BooleanToSignedIntegral);
    }

    TryImplicitConversion(ctx, expr, elem);
}

void TryImplicitConversion(struct ASTContext *ctx, struct Expr **expr, struct QualType *type)
{
    struct QualType *from = FunctionArrayLValueConversion(ctx, expr);

    struct Type *src = type_canonical(from->base);
    struct Type *dst = type_canonical(type->base);

    if (IsErrorType(src))
        return;

    if (IsErrorType(dst)) {
        ImpCastExprToType(ctx, expr, type, CE_NoOp);
        return;
    }

    if (type_unqual_equals(ctx, src, dst))
        return;

    if (IsVoidType(dst)) {
        ImpCastExprToType(ctx, expr, type, CE_ToVoid);
        return;
    }

    if (IsNullptrType(dst) && IsNullPointerConstant(ctx, *expr)) {
        ImpCastExprToType(ctx, expr, type, CE_NoOp);
        return;
    }

    if (IsExtVectorType(dst) && IsExtVectorType(src)) {
        ImpCastExprToType(ctx, expr, type, CE_IntegralToBoolean);
        return;
    }

    if (IsVectorType(src)) {
        ImpCastExprToType(ctx, expr, type, CE_BitCast);
        return;
    }

    if (IsComplexIntegerType(src)) {
        if (IsBoolType(dst)) {
            ImpCastExprToType(ctx, expr, type, CE_IntegralComplexToBoolean);
            return;
        }

        if (IsComplexIntegerType(dst)) {
            ImpCastExprToType(ctx, expr, type, CE_IntegralComplexCast);
            return;
        }

        if (IsComplexFloatingType(dst)) {
            ImpCastExprToType(ctx, expr, type, CE_IntegralComplexToFloatingComplex);
            return;
        }

        if (IsIntegralType(dst) || IsFloatingType(dst)) {
            struct QualType *elem = GetElementType(ctx, (*expr)->type);
            if (type_unqual_equals(ctx, elem->base, dst)) {
                ImpCastExprToType(ctx, expr, type, CE_IntegralComplexToReal);
                return;
            }

            *expr = CreateImplicitCastExpr(ctx, CE_IntegralComplexToReal, elem, *expr);
            TryImplicitConversion(ctx, expr, type);
            return;
        }
    }

    if (IsComplexFloatingType(src)) {
        if (IsBoolType(dst)) {
            ImpCastExprToType(ctx, expr, type, CE_FloatingComplexToBoolean);
            return;
        }

        if (IsComplexFloatingType(dst)) {
            ImpCastExprToType(ctx, expr, type, CE_FloatingComplexCast);
            return;
        }

        if (IsComplexIntegerType(dst)) {
            ImpCastExprToType(ctx, expr, type, CE_FloatingComplexToIntegralComplex);
            return;
        }

        if (IsIntegralType(dst) || IsFloatingType(dst)) {
            struct QualType *elem = GetElementType(ctx, (*expr)->type);
            if (type_unqual_equals(ctx, elem->base, dst)) {
                ImpCastExprToType(ctx, expr, type, CE_FloatingComplexToReal);
                return;
            }

            *expr = CreateImplicitCastExpr(ctx, CE_FloatingComplexToReal, elem, *expr);
            TryImplicitConversion(ctx, expr, type);
            return;
        }
    }

    if (IsIntegralType(src)) {
        if (IsBoolType(dst)) {
            ImpCastExprToType(ctx, expr, type, CE_IntegralToBoolean);
            return;
        }

        if (IsIntegralType(dst)) {
            ImpCastExprToType(ctx, expr, type, CE_IntegralCast);
            return;
        }

        if (IsFloatingType(dst)) {
            ImpCastExprToType(ctx, expr, type, CE_IntegralToFloating);
            return;
        }

        if (IsComplexIntegerType(dst)) {
            TryImplicitConversion(ctx, expr, GetElementType(ctx, type));
            ImpCastExprToType(ctx, expr, type, CE_IntegralRealToComplex);
            return;
        }

        if (IsComplexFloatingType(dst)) {
            TryImplicitConversion(ctx, expr, GetElementType(ctx, type));
            ImpCastExprToType(ctx, expr, type, CE_FloatingRealToComplex);
            return;
        }

        if (IsPointerType(dst) && IsNullPointerConstant(ctx, *expr)) {
            ImpCastExprToType(ctx, expr, type, CE_IntegralToPointer);
            return;
        }
    }

    if (IsFloatingType(src)) {
        if (IsBoolType(dst)) {
            ImpCastExprToType(ctx, expr, type, CE_FloatingToBoolean);
            return;
        }

        if (IsFloatingType(dst)) {
            ImpCastExprToType(ctx, expr, type, CE_FloatingCast);
            return;
        }

        if (IsIntegralType(dst)) {
            ImpCastExprToType(ctx, expr, type, CE_FloatingToIntegral);
            return;
        }

        if (IsComplexFloatingType(dst)) {
            TryImplicitConversion(ctx, expr, GetElementType(ctx, type));
            ImpCastExprToType(ctx, expr, type, CE_FloatingRealToComplex);
            return;
        }

        if (IsComplexIntegerType(dst)) {
            TryImplicitConversion(ctx, expr, GetElementType(ctx, type));
            ImpCastExprToType(ctx, expr, type, CE_IntegralRealToComplex);
            return;
        }
    }

    if (IsPointerType(src)) {
        if (IsPointerType(dst)) {
            ImpCastExprToType(ctx, expr, type, CE_BitCast);
            return;
        }

        if (IsBoolType(dst)) {
            ImpCastExprToType(ctx, expr, type, CE_PointerToBoolean);
            return;
        }

        if (IsIntegralType(dst)) {
            ImpCastExprToType(ctx, expr, type, CE_PointerToIntegral);
            return;
        }
    }

    if (IsNullptrType(src)) {
        if (IsPointerType(dst)) {
            ImpCastExprToType(ctx, expr, type, CE_NullToPointer);
            return;
        }

        if (IsBoolType(dst)) {
            struct QualType *ty_vptr = CreatePointerType(ctx, GetVoidType(ctx));
            ImpCastExprToType(ctx, expr, ty_vptr, CE_NullToPointer);
            ImpCastExprToType(ctx, expr, type, CE_PointerToBoolean);
            return;
        }
    }

    if (IsVectorType(dst)) {
        PrepareVectorSplat(ctx, expr, type);
        ImpCastExprToType(ctx, expr, type, CE_VectorSplat);
        return;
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
    struct Type *type = type_canonical(field->type->base);

    if (IsBitIntType(type))
        return field->type;

    struct APInt *width = EvalIntegerExpr(ctx, field->bits);
    size_t bit_width = mps_to_u64(width->value);
    size_t int_width = type_bitsof(ctx, GetIntType(ctx)->base);

    if (bit_width < int_width)
        return GetIntType(ctx);

    if (bit_width == int_width)
        return IsSignedIntegerOrEnumerationType(ctx, type) ? GetIntType(ctx) : GetUIntType(ctx);

    return nullptr;
}

static struct QualType *E_UsualUnaryConversions(struct ASTContext *ctx, struct Expr **expr)
{
    struct QualType *result = IsPromotableBitField(ctx, *expr);
    struct QualType *decay = FunctionArrayLValueConversion(ctx, expr);

    if (!result)
        result = UsualUnaryConversions(ctx, decay);

    TryImplicitConversion(ctx, expr, result);
    return (*expr)->type;
}

static inline struct QualType *E_UsualArithmeticConversions(struct ASTContext *ctx, struct Expr **LHS,
                                                            struct Expr **RHS)
{
    struct QualType *ResultTy = UsualArithmeticConversions(ctx, (*LHS)->type, (*RHS)->type);
    struct Type *canonLT = type_canonical((*LHS)->type->base);
    struct Type *canonRT = type_canonical((*RHS)->type->base);

    if (IsComplexFloatingType(canonLT) || IsComplexFloatingType(canonRT)) {
        struct QualType *elem = GetElementType(ctx, ResultTy);
        TryImplicitConversion(ctx, LHS, IsComplexType(canonLT) ? ResultTy : elem);
        TryImplicitConversion(ctx, RHS, IsComplexType(canonRT) ? ResultTy : elem);
        return ResultTy;
    }

    TryImplicitConversion(ctx, LHS, ResultTy);
    TryImplicitConversion(ctx, RHS, ResultTy);
    return ResultTy;
}

static bool IsIntegerToIntegerSplatConvertible(struct ASTContext *ctx, struct Expr *expr, struct Type *elem)
{
    struct Type *type = type_canonical(expr->type->base);

    int order = GetIntegerTypeOrder(ctx, elem, type);
    if (order > 0)
        return true;

    if (order == 0)
        return !IsEnumType(type);

    struct APValue *value = eval_expr(ctx, expr);
    if (!IsAPInt(value))
        return false;

    auto integral = container_of(value, struct APInt, base);
    bool negative = mps_sign(integral->value) < 0;

    struct mps magnitude = negative ? mps_not(integral->value) : integral->value;
    size_t width = mps_log2(magnitude) + 1 + negative;
    return width <= type_bitsof(ctx, elem);
}

static bool IsFloatingToIntegerSplatConvertible(struct ASTContext *ctx, struct Expr *expr, struct Type *elem)
{
    struct Type *type = type_canonical(expr->type->base);
    return type_sizeof(ctx, elem) == type_sizeof(ctx, type);
}

static bool IsIntegerToFloatingSplatConvertible(struct ASTContext *ctx, struct Expr *expr, struct Type *elem)
{
    struct Type *type = type_canonical(expr->type->base);
    struct mpf_type semantics = type_float_semantics(ctx, elem);

    struct APValue *value = eval_expr(ctx, expr);
    if (!IsAPInt(value))
        return type_sizeof(ctx, type) * 8 <= semantics.mantissas;

    auto integral = container_of(value, struct APInt, base);
    struct mpf floating = mps_to_mpf(integral->value, semantics);
    struct mps roundtrip = mpf_to_mps(floating, integral->value.size, integral->value.sign);
    return mps_eq(roundtrip, integral->value);
}

static bool IsFloatingToFloatingSplatConvertible(struct ASTContext *ctx, struct Expr *expr, struct Type *elem)
{
    struct Type *type = type_canonical(expr->type->base);

    struct APValue *value = eval_expr(ctx, expr);
    if (!IsAPFloat(value))
        return GetFloatingTypeOrder(ctx, elem, type) >= 0;

    auto floating = container_of(value, struct APFloat, base);
    struct mpf converted = mpf_convert(floating->value, type_float_semantics(ctx, elem));
    struct mpf roundtrip = mpf_convert(converted, mpf_typeof(floating->value));
    return mpf_isnan(roundtrip) || mpf_oeq(roundtrip, floating->value);
}

static bool TryVectorSplat(struct ASTContext *ctx, struct Expr **expr, struct QualType *type)
{
    struct Type *canonVT = type_canonical(type->base);
    struct Type *canonOT = type_canonical((*expr)->type->base);

    auto vector = container_of(canonVT, struct VectorType, type);
    struct Type *elem = vector->elem->base;

    if (IsExtVectorType(canonVT)) {
        if (!IsIntegralType(canonOT) && !(IsFloatingType(elem) && IsFloatingType(canonOT)))
            return false;
    } else {
        if (IsIntegralType(elem) && IsIntegralType(canonOT)) {
            if (!IsIntegerToIntegerSplatConvertible(ctx, *expr, elem))
                return false;
        } else if (IsIntegralType(elem) && IsFloatingType(canonOT)) {
            if (!IsFloatingToIntegerSplatConvertible(ctx, *expr, elem))
                return false;
        } else if (IsFloatingType(elem) && IsIntegralType(canonOT)) {
            if (!IsIntegerToFloatingSplatConvertible(ctx, *expr, elem))
                return false;
        } else if (IsFloatingType(elem) && IsFloatingType(canonOT)) {
            if (!IsFloatingToFloatingSplatConvertible(ctx, *expr, elem))
                return false;
        } else {
            return false;
        }
    }

    TryImplicitConversion(ctx, expr, GetElementType(ctx, type));
    ImpCastExprToType(ctx, expr, type, CE_VectorSplat);
    return true;
}

static struct QualType *E_UsualVectorConversions(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                                 struct Expr **RHS)
{
    FunctionArrayLValueConversion(ctx, LHS);
    FunctionArrayLValueConversion(ctx, RHS);

    struct Type *canonLT = type_canonical((*LHS)->type->base);
    struct Type *canonRT = type_canonical((*RHS)->type->base);

    if (type_unqual_equals(ctx, canonLT, canonRT))
        return (*LHS)->type;

    if (type_compatible(ctx, (*LHS)->type, (*RHS)->type)) {
        if (IsExtVectorType(canonLT)) {
            ImpCastExprToType(ctx, RHS, (*LHS)->type, CE_BitCast);
            return (*LHS)->type;
        } else {
            ImpCastExprToType(ctx, LHS, (*RHS)->type, CE_BitCast);
            return (*RHS)->type;
        }
    }

    if (!IsVectorType(canonRT) && TryVectorSplat(ctx, RHS, (*LHS)->type))
        return (*LHS)->type;

    if (!IsVectorType(canonLT) && TryVectorSplat(ctx, LHS, (*RHS)->type))
        return (*RHS)->type;

    struct Expr *vector = IsVectorType(canonLT) ? *LHS : *RHS;
    struct Expr **other = IsVectorType(canonLT) ? RHS : LHS;

    struct QualType *VT = vector->type;
    struct QualType *OT = (*other)->type;

    struct Type *canonVT = type_canonical(VT->base);
    struct Type *canonOT = type_canonical(OT->base);

    if (IsLaxVectorConversion(ctx, canonVT, canonOT)) {
        ImpCastExprToType(ctx, other, VT, CE_BitCast);
        return VT;
    }

    if (!IsVectorType(canonOT) && !IsIntegralType(canonOT) && !IsFloatingType(canonOT)) {
        report_error(ctx->report, Loc, "cannot convert between vector and non-scalar values ('%T' and '%T')",
                     (*LHS)->type, (*RHS)->type);
        return nullptr;
    }

    if (IsExtVectorType(canonVT) && !IsGNUVectorType(canonOT)) {
        report_error(ctx->report, Loc, "cannot convert between vector values of different size ('%T' and '%T')",
                     (*LHS)->type, (*RHS)->type);
        return nullptr;
    }

    if (IsVectorType(canonOT)) {
        report_error(
            ctx->report, Loc,
            "cannot convert between vector type '%T' and vector type '%T' as implicit conversion would cause truncation",
            OT, VT);
        return nullptr;
    }

    report_error(
        ctx->report, Loc,
        "cannot convert between scalar type '%T' and vector type '%T' as implicit conversion would cause truncation",
        OT, VT);
    return nullptr;
}

static inline void expr_init(struct Expr *expr, struct SrcLoc Loc, struct QualType *type, enum ExprClass kind,
                             bool IsLValue, bool IsXValue, bool IsBitField, bool IsRegister, bool IsVectorElement)
{
    expr->Loc = Loc;
    expr->type = type;
    expr->kind = kind;

    expr->IsLValue = IsLValue;
    expr->IsXValue = IsXValue;
    expr->IsBitField = IsBitField;
    expr->IsRegister = IsRegister;
    expr->IsVectorElement = IsVectorElement;
}

struct Expr *CreateRecoveryExpr(struct ASTContext *ctx, struct SrcLoc Loc)
{
    struct RecoveryExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, CreateErrorType(ctx), RecoveryExpr, false, false, false, false, false);
    return &new->expr;
}

struct Expr *CreateBoolLiteral(struct ASTContext *ctx, struct SrcLoc Loc, bool value)
{
    struct BoolLiteral *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, GetBoolType(ctx), BoolLiteralExpr, false, false, false, false, false);
    new->value = value;
    return &new->expr;
}

struct Expr *CreateCharacterLiteral(struct ASTContext *ctx, struct SrcLoc Loc, char value)
{
    struct CharacterLiteral *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, GetCharType(ctx), CharacterLiteral, false, false, false, false, false);
    new->value = value;
    return &new->expr;
}

struct Expr *CreateNullptrLiteral(struct ASTContext *ctx, struct SrcLoc Loc)
{
    struct NullptrLiteral *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, GetNullptrType(ctx), NullptrLiteralExpr, false, false, false, false, false);
    return &new->expr;
}

struct Expr *CreateFloatingLiteral(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type, struct mpf value)
{
    struct FloatingLiteral *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, type, FloatingLiteral, false, false, false, false, false);
    new->value = mpf_convert(value, type_float_semantics(ctx, type->base));
    return &new->expr;
}

static inline struct mps apint_cast(struct ASTContext *ctx, struct mps value, struct Type *type)
{
    struct Type *canon = type_canonical(type);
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
    expr_init(&new->expr, Loc, type, IntegerLiteral, false, false, false, false, false);
    new->value = apint_cast(ctx, value, type->base);
    return &new->expr;
}

struct Expr *CreateStringLiteral(struct ASTContext *ctx, struct SrcLoc Loc, struct sv value)
{
    struct StringLiteral *new = arena_bump(&ctx->arena, sizeof *new);
    new->value = sv_unescape(ctx, Loc, value);
    struct QualType *type = CreateConstantArrayType(ctx, GetCharType(ctx), new->value.size + 1, TQ_NONE);
    expr_init(&new->expr, Loc, type, StringLiteral, true, false, false, false, false);
    return &new->expr;
}

struct Expr *CreateWideStringLiteral(struct ASTContext *ctx, struct SrcLoc Loc, struct sv value)
{
    struct StringLiteral *new = arena_bump(&ctx->arena, sizeof *new);
    new->value = sv_unescape(ctx, Loc, value);
    struct QualType *type = CreateConstantArrayType(ctx, GetWCharType(ctx), new->value.size + 1, TQ_NONE);
    expr_init(&new->expr, Loc, type, StringLiteral, true, false, false, false, false);
    return &new->expr;
}

struct Expr *CreatePredefinedExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct sv value)
{
    struct PredefinedExpr *new = arena_bump(&ctx->arena, sizeof *new);
    struct QualType *elem = CreateQualType(ctx, GetCharType(ctx)->base, TQ_CONST);
    struct QualType *type = CreateConstantArrayType(ctx, elem, value.size + 1, TQ_NONE);
    expr_init(&new->expr, Loc, type, PredefinedExpr, true, false, false, false, false);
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
    expr_init(&new->expr, Loc, decl->type, DeclRefExpr, IsLValue, false, false, decl->is_register, false);

    new->decl = decl;
    decl->is_referenced = true;

    return &new->expr;
}

struct Expr *CreateConstantExpr(struct ASTContext *ctx, struct Expr *sub)
{
    if (IsErrorType(sub->type->base))
        return CreateRecoveryExpr(ctx, sub->Loc);

    LValueConversion(ctx, &sub);

    struct ConstantExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, sub->Loc, sub->type, ConstantExpr, sub->IsLValue, IsXValueExpr(sub), IsBitfieldExpr(sub),
              IsRegisterExpr(sub), IsVectorElementExpr(sub));
    new->sub = sub;
    new->value = eval_expr(ctx, sub);
    return &new->expr;
}

struct Expr *CreateParenExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *sub)
{
    if (IsErrorType(sub->type->base))
        return CreateRecoveryExpr(ctx, Loc);

    struct ParenExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, sub->type, ParenExpr, sub->IsLValue, IsXValueExpr(sub), IsBitfieldExpr(sub),
              IsRegisterExpr(sub), IsVectorElementExpr(sub));
    new->sub = sub;
    return &new->expr;
}

struct Expr *CreateStmtExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct CompoundStmt *sub)
{
    struct QualType *type = GetVoidType(ctx);

    auto it = list_last_entry_or_null(&sub->stmts, struct Stmt, node);
    if (it && it->kind == ExprStmt) {
        auto stmt = container_of(it, struct ExprStmt, stmt);
        FunctionArrayLValueConversion(ctx, &stmt->expr);
        type = stmt->expr->type;
    }

    struct StmtExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, type, StmtExpr, false, false, false, false, false);
    new->sub = sub;
    return &new->expr;
}

static inline bool IsModifiableLValueExpr(struct ASTContext *ctx, struct Expr *expr)
{
    if (!IsLValueExpr(expr))
        return false;

    struct QualType *canon = type_desugar(ctx, expr->type);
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
    struct Type *canon = type_canonical(pointee->base);
    if (IsVoidType(canon)) {
        report_warning(ctx->report, Loc, "arithmetic on a pointer to void is a GNU extension");
        return true;
    }

    if (IsFunctionProtoType(canon)) {
        report_warning(ctx->report, Loc, "arithmetic on a pointer to the function type '%T' is a GNU extension",
                       pointee);
        return true;
    }

    if (!IsCompleteType(ctx, canon)) {
        report_error(ctx->report, Loc, "arithmetic on a pointer to an incomplete type '%T'", pointee);
        return false;
    }

    return true;
}

static inline bool CheckAssignable(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *LHS)
{
    if (IsModifiableLValueExpr(ctx, LHS))
        return true;

    struct Type *canon = type_canonical(LHS->type->base);
    if (IsFunctionProtoType(canon)) {
        report_error(ctx->report, Loc, "non-object type '%T' is not assignable", LHS->type);
        return false;
    }

    if (!IsLValueExpr(LHS)) {
        report_error(ctx->report, Loc, "expression is not assignable");
        return false;
    }

    if (IsArrayType(canon)) {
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
        if (IsRecordType(canon)) {
            auto record_ty = container_of(canon, struct RecordType, type);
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

static inline bool CheckBoolVectorOperands(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *LT,
                                           struct QualType *RT)
{
    struct Type *canonLT = type_canonical(LT->base);
    struct Type *canonRT = type_canonical(RT->base);

    bool boolVLT = false;
    if (IsVectorType(canonLT)) {
        auto vector = container_of(canonLT, struct VectorType, type);
        boolVLT = IsBoolType(vector->elem->base);
    }

    bool boolVRT = false;
    if (IsVectorType(canonRT)) {
        auto vector = container_of(canonRT, struct VectorType, type);
        boolVRT = IsBoolType(vector->elem->base);
    }

    if (!boolVLT && !boolVRT)
        return true;

    report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
    return false;
}

static inline struct QualType *CheckIncExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **sub)
{
    struct QualType *T = (*sub)->type;

    struct Type *canon = type_canonical(T->base);
    if (!IsArithmeticType(canon) && !IsPointerType(canon)) {
        report_error(ctx->report, Loc, "cannot increment value of type '%T'", T);
        return nullptr;
    }

    if (IsPointerType(canon)) {
        struct QualType *pointee = GetPointeeType(T->base);
        if (!CheckPointerArithmetic(ctx, Loc, pointee))
            return nullptr;
    }

    if (!CheckAssignable(ctx, Loc, *sub))
        return nullptr;

    return T;
}

static inline struct QualType *CheckDecExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **sub)
{
    struct QualType *T = (*sub)->type;

    struct Type *canon = type_canonical(T->base);
    if (!IsArithmeticType(canon) && !IsPointerType(canon)) {
        report_error(ctx->report, Loc, "cannot decrement value of type '%T'", T);
        return nullptr;
    }

    if (IsPointerType(canon)) {
        struct QualType *pointee = GetPointeeType(T->base);
        if (!CheckPointerArithmetic(ctx, Loc, pointee))
            return nullptr;
    }

    if (!CheckAssignable(ctx, Loc, *sub))
        return nullptr;

    return T;
}

static inline struct QualType *CheckAddrOfExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **sub)
{
    struct Type *canon = type_canonical((*sub)->type->base);
    if (!IsFunctionProtoType(canon)) {
        if (!IsLValueExpr(*sub)) {
            report_error(ctx->report, Loc, "cannot take the address of an rvalue of type '%T'", (*sub)->type);
            return nullptr;
        }

        if (IsBitfieldExpr(*sub)) {
            report_error(ctx->report, Loc, "address of bit-field requested");
            return nullptr;
        }

        if (IsVectorElementExpr(*sub)) {
            report_error(ctx->report, Loc, "address of vector element requested");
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
    struct QualType *type = E_UsualUnaryConversions(ctx, sub);

    struct Type *canon = type_canonical(type->base);
    if (!IsPointerType(canon)) {
        report_error(ctx->report, Loc, "indirection requires pointer operand ('%T' invalid)", T);
        return nullptr;
    }

    return GetPointeeType(type->base);
}

static inline struct QualType *CheckPlusMinusExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **sub)
{
    struct QualType *T = (*sub)->type;
    struct QualType *type = E_UsualUnaryConversions(ctx, sub);

    struct Type *canon = type_canonical(type->base);
    if (!IsArithmeticType(canon) && !IsVectorType(canon)) {
        report_error(ctx->report, Loc, "invalid argument type '%T' to unary expression", T);
        return nullptr;
    }

    return type;
}

static inline struct QualType *CheckNotExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **sub)
{
    struct QualType *T = (*sub)->type;
    struct QualType *type = E_UsualUnaryConversions(ctx, sub);

    struct Type *canon = type_canonical(type->base);
    if (IsVectorType(canon)) {
        struct QualType *elem = GetElementType(ctx, type);
        if (IsIntegralType(elem->base))
            return type;

        report_error(ctx->report, Loc, "invalid argument type '%T' to unary expression", T);
        return nullptr;
    }

    if (!IsIntegralType(canon) && !IsComplexType(canon)) {
        report_error(ctx->report, Loc, "invalid argument type '%T' to unary expression", T);
        return nullptr;
    }

    return type;
}

static struct QualType *GetSignedVectorType(struct ASTContext *ctx, struct QualType *type)
{
    struct Type *canon = type_canonical(type->base);
    auto vector = container_of(canon, struct VectorType, type);

    struct QualType *elem;
    switch (type_sizeof(ctx, vector->elem->base)) {
    case 16:
        elem = CreateBuiltinType(ctx, Int128);
        break;
    case 8:
        elem = IsExtVectorType(canon) ? GetLongType(ctx) : GetLongLongType(ctx);
        break;
    case 4:
        elem = GetIntType(ctx);
        break;
    case 2:
        elem = GetShortType(ctx);
        break;
    case 1:
        elem = IsBoolType(vector->elem->base) ? GetBoolType(ctx) : GetCharType(ctx);
        break;
    default:
        unreachable();
    }

    if (IsExtVectorType(canon))
        return CreateExtVectorType(ctx, elem->base, vector->count);

    return CreateGNUVectorType(ctx, elem->base, vector->count);
}

static inline struct QualType *CheckLNotExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **sub)
{
    struct QualType *T = (*sub)->type;
    struct QualType *type = FunctionArrayLValueConversion(ctx, sub);

    struct Type *canon = type_canonical(type->base);
    if (IsExtVectorType(canon))
        return GetSignedVectorType(ctx, type);

    if (!IsScalarType(canon)) {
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
    case UE_PreInc:
        return CheckIncExpr(ctx, Loc, sub);
    case UE_PostDec:
    case UE_PreDec:
        return CheckDecExpr(ctx, Loc, sub);
    case UE_AddrOf:
        return CheckAddrOfExpr(ctx, Loc, sub);
    case UE_Deref:
        return CheckDerefExpr(ctx, Loc, sub);
    case UE_Plus:
    case UE_Minus:
        return CheckPlusMinusExpr(ctx, Loc, sub);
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
    if (IsErrorType(sub->type->base))
        return CreateRecoveryExpr(ctx, Loc);

    struct QualType *ResultTy = CheckUnaryExpr(ctx, opcode, Loc, &sub);
    if (!ResultTy)
        return CreateRecoveryExpr(ctx, Loc);

    bool IsLValue = false;
    if (opcode == UE_Deref) {
        struct Type *canon = type_canonical(ResultTy->base);
        IsLValue = !IsFunctionProtoType(canon);
    }

    struct UnaryExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, ResultTy, UnaryExpr, IsLValue, false, false, false, false);
    new->opcode = opcode;
    new->sub = sub;

    return &new->expr;
}

static inline struct QualType *CheckMulDivExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                               struct Expr **RHS)
{
    struct QualType *LT = (*LHS)->type;
    struct QualType *RT = (*RHS)->type;

    struct Type *canonLT = type_canonical(LT->base);
    struct Type *canonRT = type_canonical(RT->base);

    if (!CheckBoolVectorOperands(ctx, Loc, LT, RT))
        return nullptr;

    if (IsVectorType(canonLT) || IsVectorType(canonRT))
        return E_UsualVectorConversions(ctx, Loc, LHS, RHS);

    struct QualType *ConvLT = E_UsualUnaryConversions(ctx, LHS);
    struct QualType *ConvRT = E_UsualUnaryConversions(ctx, RHS);

    canonLT = type_canonical(ConvLT->base);
    canonRT = type_canonical(ConvRT->base);

    if (!IsArithmeticType(canonLT) || !IsArithmeticType(canonRT)) {
        report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
        return nullptr;
    }

    return E_UsualArithmeticConversions(ctx, LHS, RHS);
}

static inline bool HasIntegerRepresentation(struct Type *type)
{
    if (IsVectorType(type)) {
        auto vector = container_of(type, struct VectorType, type);
        type = vector->elem->base;
    }

    return IsIntegralType(type);
}

static inline struct QualType *CheckBitwiseExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                                struct Expr **RHS)
{
    struct QualType *LT = (*LHS)->type;
    struct QualType *RT = (*RHS)->type;

    struct Type *canonLT = type_canonical(LT->base);
    struct Type *canonRT = type_canonical(RT->base);

    if (IsVectorType(canonLT) || IsVectorType(canonRT)) {
        if (!HasIntegerRepresentation(canonLT) || !HasIntegerRepresentation(canonRT)) {
            report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
            return nullptr;
        }

        return E_UsualVectorConversions(ctx, Loc, LHS, RHS);
    }

    struct QualType *ConvLT = E_UsualUnaryConversions(ctx, LHS);
    struct QualType *ConvRT = E_UsualUnaryConversions(ctx, RHS);

    canonLT = type_canonical(ConvLT->base);
    canonRT = type_canonical(ConvRT->base);

    if (!IsIntegralType(canonLT) || !IsIntegralType(canonRT)) {
        report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
        return nullptr;
    }

    return E_UsualArithmeticConversions(ctx, LHS, RHS);
}

static inline struct QualType *CheckRemExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                            struct Expr **RHS)
{
    if (!CheckBoolVectorOperands(ctx, Loc, (*LHS)->type, (*RHS)->type))
        return nullptr;

    return CheckBitwiseExpr(ctx, Loc, LHS, RHS);
}

static inline struct QualType *CheckAddExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                            struct Expr **RHS)
{
    struct QualType *LT = (*LHS)->type;
    struct QualType *RT = (*RHS)->type;

    struct Type *canonLT = type_canonical(LT->base);
    struct Type *canonRT = type_canonical(RT->base);

    if (!CheckBoolVectorOperands(ctx, Loc, LT, RT))
        return nullptr;

    if (IsVectorType(canonLT) || IsVectorType(canonRT))
        return E_UsualVectorConversions(ctx, Loc, LHS, RHS);

    struct QualType *ConvLT = E_UsualUnaryConversions(ctx, LHS);
    struct QualType *ConvRT = E_UsualUnaryConversions(ctx, RHS);

    canonLT = type_canonical(ConvLT->base);
    canonRT = type_canonical(ConvRT->base);

    if (IsPointerType(canonLT) && IsIntegralType(canonRT)) {
        struct QualType *pointee = GetPointeeType(ConvLT->base);
        if (!CheckPointerArithmetic(ctx, Loc, pointee))
            return nullptr;

        return ConvLT;
    }

    if (IsIntegralType(canonLT) && IsPointerType(canonRT)) {
        struct QualType *pointee = GetPointeeType(ConvRT->base);
        if (!CheckPointerArithmetic(ctx, Loc, pointee))
            return nullptr;

        return ConvRT;
    }

    if (!IsArithmeticType(canonLT) || !IsArithmeticType(canonRT)) {
        report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
        return nullptr;
    }

    return E_UsualArithmeticConversions(ctx, LHS, RHS);
}

static inline bool CheckPointerSubtraction(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *pointee)
{
    struct Type *canon = type_canonical(pointee->base);
    if (IsVoidType(canon)) {
        report_warning(ctx->report, Loc, "arithmetic on pointers to void is a GNU extension");
        return true;
    }

    if (IsFunctionProtoType(canon)) {
        report_warning(ctx->report, Loc, "arithmetic on pointers to the function type '%T' is a GNU extension",
                       pointee);
        return true;
    }

    if (!IsCompleteType(ctx, canon)) {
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

    struct Type *canonLT = type_canonical(LT->base);
    struct Type *canonRT = type_canonical(RT->base);

    if (!CheckBoolVectorOperands(ctx, Loc, LT, RT))
        return nullptr;

    if (IsVectorType(canonLT) || IsVectorType(canonRT))
        return E_UsualVectorConversions(ctx, Loc, LHS, RHS);

    struct QualType *ConvLT = E_UsualUnaryConversions(ctx, LHS);
    struct QualType *ConvRT = E_UsualUnaryConversions(ctx, RHS);

    canonLT = type_canonical(ConvLT->base);
    canonRT = type_canonical(ConvRT->base);

    if (IsPointerType(canonLT) && IsIntegralType(canonRT)) {
        struct QualType *pointee = GetPointeeType(ConvLT->base);
        if (!CheckPointerArithmetic(ctx, Loc, pointee))
            return nullptr;

        return ConvLT;
    }

    if (IsPointerType(canonLT) && IsPointerType(canonRT)) {
        if (!type_unqual_equals(ctx, ConvLT->base, ConvRT->base)) {
            report_error(ctx->report, Loc, "'%T' and '%T' are not pointers to compatible types", LT, RT);
            return nullptr;
        }

        struct QualType *pointee = GetPointeeType(ConvLT->base);
        if (!CheckPointerSubtraction(ctx, Loc, pointee))
            return nullptr;

        return GetPtrdiffType(ctx);
    }

    if (!IsArithmeticType(canonLT) || !IsArithmeticType(canonRT)) {
        report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
        return nullptr;
    }

    return E_UsualArithmeticConversions(ctx, LHS, RHS);
}

static struct QualType *CheckVectorShiftOperands(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                                 struct Expr **RHS)
{
    struct QualType *LT = E_UsualUnaryConversions(ctx, LHS);
    struct QualType *RT = E_UsualUnaryConversions(ctx, RHS);

    struct Type *canonLT = type_canonical(LT->base);
    struct Type *canonRT = type_canonical(RT->base);

    if (!CheckBoolVectorOperands(ctx, Loc, LT, RT))
        return nullptr;

    struct Type *elemLT = canonLT;
    if (IsVectorType(canonLT)) {
        auto vector = container_of(canonLT, struct VectorType, type);
        elemLT = vector->elem->base;
    }

    struct Type *elemRT = canonRT;
    if (IsVectorType(canonRT)) {
        auto vector = container_of(canonRT, struct VectorType, type);
        elemRT = vector->elem->base;
    }

    if (!IsIntegralType(elemLT)) {
        report_error(ctx->report, Loc, "used type '%T' where integer is required", LT);
        return nullptr;
    }

    if (!IsIntegralType(elemRT)) {
        report_error(ctx->report, Loc, "used type '%T' where integer is required", RT);
        return nullptr;
    }

    if (!IsVectorType(canonLT)) {
        auto vector = container_of(canonRT, struct VectorType, type);
        struct QualType *type = CreateExtVectorType(ctx, elemRT, vector->count);
        TryImplicitConversion(ctx, LHS, type);
        return type;
    }

    auto vector = container_of(canonLT, struct VectorType, type);
    if (!IsVectorType(canonRT)) {
        struct QualType *type = CreateExtVectorType(ctx, elemRT, vector->count);
        TryImplicitConversion(ctx, RHS, type);
        return LT;
    }

    auto other = container_of(canonRT, struct VectorType, type);
    if (vector->count != other->count) {
        report_error(ctx->report, Loc, "vector operands do not have the same number of elements ('%T' and '%T')", LT,
                     RT);
        return nullptr;
    }

    if (type_sizeof(ctx, elemLT) != type_sizeof(ctx, elemRT))
        report_error(ctx->report, Loc, "vector operands do not have the same elements sizes ('%T' and '%T')", LT, RT);

    return LT;
}

static inline struct QualType *CheckShiftExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                              struct Expr **RHS)
{
    struct QualType *LT = (*LHS)->type;
    struct QualType *RT = (*RHS)->type;

    struct Type *canonLT = type_canonical(LT->base);
    struct Type *canonRT = type_canonical(RT->base);

    if (IsVectorType(canonLT) || IsVectorType(canonRT))
        return CheckVectorShiftOperands(ctx, Loc, LHS, RHS);

    struct QualType *ConvLT = E_UsualUnaryConversions(ctx, LHS);
    struct QualType *ConvRT = E_UsualUnaryConversions(ctx, RHS);

    canonLT = type_canonical(ConvLT->base);
    canonRT = type_canonical(ConvRT->base);

    if (!IsIntegralType(canonLT) || !IsIntegralType(canonRT)) {
        report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
        return nullptr;
    }

    return ConvLT;
}

static inline struct QualType *CheckRelExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
                                            struct Expr **RHS)
{
    struct QualType *LT = (*LHS)->type;
    struct QualType *RT = (*RHS)->type;

    struct Type *canonLT = type_canonical(LT->base);
    struct Type *canonRT = type_canonical(RT->base);

    if (IsVectorType(canonLT) || IsVectorType(canonRT)) {
        struct QualType *type = E_UsualVectorConversions(ctx, Loc, LHS, RHS);
        if (!type)
            return nullptr;

        return GetSignedVectorType(ctx, type);
    }

    struct QualType *ConvLT = E_UsualUnaryConversions(ctx, LHS);
    struct QualType *ConvRT = E_UsualUnaryConversions(ctx, RHS);

    canonLT = type_canonical(ConvLT->base);
    canonRT = type_canonical(ConvRT->base);

    if (IsPointerType(canonLT) && IsPointerType(canonRT)) {
        if (type_unqual_equals(ctx, canonLT, canonRT))
            return GetIntType(ctx);

        report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
        return nullptr;
    }

    if (IsComplexType(canonLT) || IsComplexType(canonRT)) {
        report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
        return nullptr;
    }

    if (IsArithmeticType(canonLT) && IsArithmeticType(canonRT)) {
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

    struct Type *canonLT = type_canonical(LT->base);
    struct Type *canonRT = type_canonical(RT->base);

    if (IsVectorType(canonLT) || IsVectorType(canonRT)) {
        struct QualType *type = E_UsualVectorConversions(ctx, Loc, LHS, RHS);
        if (!type)
            return nullptr;

        return GetSignedVectorType(ctx, type);
    }

    struct QualType *ConvLT = E_UsualUnaryConversions(ctx, LHS);
    struct QualType *ConvRT = E_UsualUnaryConversions(ctx, RHS);

    canonLT = type_canonical(ConvLT->base);
    canonRT = type_canonical(ConvRT->base);

    if (IsArithmeticType(canonLT) && IsArithmeticType(canonRT)) {
        E_UsualArithmeticConversions(ctx, LHS, RHS);
        return GetIntType(ctx);
    }

    if (IsPointerType(canonLT) && IsPointerType(canonRT)) {
        if (!IsCompatiblePointerTypes(ctx, ConvLT->base, ConvRT->base)) {
            report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
            return nullptr;
        }

        TryImplicitConversion(ctx, RHS, ConvLT);
        return GetIntType(ctx);
    }

    if (IsNullptrType(canonLT) && IsNullptrType(canonRT))
        return GetIntType(ctx);

    if (IsNullptrType(canonLT) && IsNullPointerConstant(ctx, *RHS)) {
        TryImplicitConversion(ctx, RHS, ConvLT);
        return GetIntType(ctx);
    }

    if (IsNullptrType(canonRT) && IsNullPointerConstant(ctx, *LHS)) {
        TryImplicitConversion(ctx, LHS, ConvRT);
        return GetIntType(ctx);
    }

    if (IsPointerType(canonLT) && (IsNullptrType(canonRT) || IsNullPointerConstant(ctx, *RHS))) {
        TryImplicitConversion(ctx, RHS, ConvLT);
        return GetIntType(ctx);
    }

    if (IsPointerType(canonRT) && (IsNullptrType(canonLT) || IsNullPointerConstant(ctx, *LHS))) {
        TryImplicitConversion(ctx, LHS, ConvRT);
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

    struct Type *canonLT = type_canonical(LT->base);
    struct Type *canonRT = type_canonical(RT->base);

    if (!CheckBoolVectorOperands(ctx, Loc, LT, RT))
        return nullptr;

    if (IsVectorType(canonLT) || IsVectorType(canonRT)) {
        struct QualType *type = E_UsualVectorConversions(ctx, Loc, LHS, RHS);
        if (!type) {
            report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
            return nullptr;
        }

        struct Type *canon = type_canonical(type->base);
        if (IsExtVectorType(canon))
            return GetSignedVectorType(ctx, type);

        if (IsVectorType(canonLT) && IsVectorType(canonRT)) {
            report_error(ctx->report, Loc,
                         "logical expression with vector types '%T' and '%T' is only supported in C++", LT, RT);
            return nullptr;
        }

        struct QualType *VT = IsVectorType(canonLT) ? LT : RT;
        struct QualType *OT = IsVectorType(canonLT) ? RT : LT;

        report_error(ctx->report, Loc,
                     "logical expression with vector type '%T' and non-vector type '%T' is only supported in C++", VT,
                     OT);
        return nullptr;
    }

    struct QualType *ConvLT = E_UsualUnaryConversions(ctx, LHS);
    struct QualType *ConvRT = E_UsualUnaryConversions(ctx, RHS);

    canonLT = type_canonical(ConvLT->base);
    canonRT = type_canonical(ConvRT->base);

    if (!IsScalarType(canonLT) || !IsScalarType(canonRT)) {
        report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LT, RT);
        return nullptr;
    }

    return GetIntType(ctx);
}

static inline struct QualType *CheckCommaExpr(struct ASTContext *ctx, struct Expr **LHS, struct Expr **RHS)
{
    IgnoredValueConversions(ctx, LHS);
    return FunctionArrayLValueConversion(ctx, RHS);
}

static void report_incompatible_assignment(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *LT,
                                           struct QualType *RT)
{
    struct Type *canonLT = type_canonical(LT->base);
    struct Type *canonRT = type_canonical(RT->base);

    if (IsPointerType(canonRT) && IsIntegralType(canonLT)) {
        report_error(ctx->report, Loc, "incompatible pointer to integer conversion assigning to '%T' from '%T'", LT,
                     RT);
        return;
    }

    if (IsIntegralType(canonRT) && IsPointerType(canonLT)) {
        report_error(ctx->report, Loc, "incompatible integer to pointer conversion assigning to '%T' from '%T'", LT,
                     RT);
        return;
    }

    report_error(ctx->report, Loc, "assigning to '%T' from incompatible type '%T'", LT, RT);
}

static inline struct QualType *CheckAssignExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *LHS,
                                               struct Expr **RHS)
{
    if (!CheckAssignable(ctx, Loc, LHS))
        return nullptr;

    struct QualType *RT = FunctionArrayLValueConversion(ctx, RHS);
    if (IsExprDiscardsQualifiers(ctx, LHS->type->base, RT->base)) {
        report_warning(ctx->report, Loc, "assigning to '%T' from '%T' discards qualifiers", LHS->type, RT);
    }

    if (!IsAssignmentCompatible(ctx, *RHS, LHS->type->base)) {
        report_incompatible_assignment(ctx, Loc, LHS->type, RT);
        return nullptr;
    }

    TryImplicitConversion(ctx, RHS, LHS->type);
    return LHS->type;
}

static inline struct QualType *CheckBinaryExpr(struct ASTContext *ctx, enum BinaryClass opcode, struct SrcLoc Loc,
                                               struct Expr **LHS, struct Expr **RHS)
{
    switch (opcode) {
    case BE_Mul:
    case BE_Div:
        return CheckMulDivExpr(ctx, Loc, LHS, RHS);
    case BE_Rem:
        return CheckRemExpr(ctx, Loc, LHS, RHS);
    case BE_And:
    case BE_Xor:
    case BE_Or:
        return CheckBitwiseExpr(ctx, Loc, LHS, RHS);
    case BE_Add:
        return CheckAddExpr(ctx, Loc, LHS, RHS);
    case BE_Sub:
        return CheckSubExpr(ctx, Loc, LHS, RHS);
    case BE_Shl:
    case BE_Shr:
        return CheckShiftExpr(ctx, Loc, LHS, RHS);
    case BE_LT:
    case BE_GT:
    case BE_LE:
    case BE_GE:
        return CheckRelExpr(ctx, Loc, LHS, RHS);
    case BE_EQ:
    case BE_NE:
        return CheckEqExpr(ctx, Loc, LHS, RHS);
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
    if (IsErrorType(LHS->type->base) || IsErrorType(RHS->type->base))
        return CreateRecoveryExpr(ctx, Loc);

    struct QualType *ResultTy = CheckBinaryExpr(ctx, opcode, Loc, &LHS, &RHS);
    if (!ResultTy)
        return CreateRecoveryExpr(ctx, Loc);

    struct BinaryExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, ResultTy, BinaryExpr, false, false, false, false, false);
    new->opcode = opcode;
    new->LHS = LHS;
    new->RHS = RHS;

    return &new->expr;
}

static inline struct QualType *CheckCompoundAssignExpr(struct ASTContext *ctx, enum BinaryClass opcode,
                                                       struct SrcLoc Loc, struct Expr **LHS, struct Expr **RHS)
{
    switch (opcode) {
    case BE_MulAssign:
    case BE_DivAssign:
        return CheckMulDivExpr(ctx, Loc, LHS, RHS);
    case BE_RemAssign:
        return CheckRemExpr(ctx, Loc, LHS, RHS);
    case BE_AndAssign:
    case BE_XorAssign:
    case BE_OrAssign:
        return CheckBitwiseExpr(ctx, Loc, LHS, RHS);
    case BE_AddAssign:
        return CheckAddExpr(ctx, Loc, LHS, RHS);
    case BE_SubAssign:
        return CheckSubExpr(ctx, Loc, LHS, RHS);
    case BE_ShlAssign:
    case BE_ShrAssign:
        return CheckShiftExpr(ctx, Loc, LHS, RHS);
    default:
        unreachable();
    }
}

struct Expr *CreateCompoundAssignExpr(struct ASTContext *ctx, struct SrcLoc Loc, enum BinaryClass opcode,
                                      struct Expr *LHS, struct Expr *RHS)
{
    if (IsErrorType(LHS->type->base) || IsErrorType(RHS->type->base))
        return CreateRecoveryExpr(ctx, Loc);

    if (!CheckAssignable(ctx, Loc, LHS))
        return CreateRecoveryExpr(ctx, Loc);

    struct Expr *LValue = LHS;
    struct QualType *ResultTy = CheckCompoundAssignExpr(ctx, opcode, Loc, &LHS, &RHS);
    if (!ResultTy)
        return CreateRecoveryExpr(ctx, Loc);

    if (!IsAssignmentCompatibleTypes(ctx, LValue->type->base, ResultTy->base)) {
        report_incompatible_assignment(ctx, Loc, LValue->type, ResultTy);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CompoundAssignExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, LValue->type, CompoundAssignExpr, false, false, false, false, false);
    new->opcode = opcode;
    new->LHS = LValue;
    new->RHS = RHS;
    new->ComputeLHSTy = LHS->type;
    new->ComputeResultTy = ResultTy;

    return &new->expr;
}

static struct QualType *CheckVectorConditional(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *Cond,
                                               struct Expr **LHS, struct Expr **RHS)
{
    struct Type *canon = type_canonical(Cond->base);
    auto cond = container_of(canon, struct VectorType, type);

    if (!IsIntegralType(cond->elem->base)) {
        report_error(ctx->report, Loc, "used type '%T' where floating point type is not allowed", Cond);
        return nullptr;
    }

    size_t size = type_sizeof(ctx, cond->elem->base);
    struct Type *canonLT = type_canonical((*LHS)->type->base);
    struct Type *canonRT = type_canonical((*RHS)->type->base);

    if (IsVectorType(canonLT) || IsVectorType(canonRT)) {
        struct QualType *ResultTy = E_UsualVectorConversions(ctx, Loc, LHS, RHS);
        if (!ResultTy)
            return nullptr;

        struct Type *canon = type_canonical(ResultTy->base);
        auto result = container_of(canon, struct VectorType, type);

        if (cond->count != result->count) {
            report_error(ctx->report, Loc,
                         "vector condition type '%T' and result type '%T' do not have the same number of elements",
                         Cond, ResultTy);
            return nullptr;
        }

        if (!IsBoolType(cond->elem->base) && size != type_sizeof(ctx, result->elem->base)) {
            report_error(ctx->report, Loc,
                         "vector condition type '%T' and result type '%T' do not have elements of the same size", Cond,
                         ResultTy);
            return nullptr;
        }

        return ResultTy;
    }

    FunctionArrayLValueConversion(ctx, LHS);
    FunctionArrayLValueConversion(ctx, RHS);

    struct QualType *LT = type_unqual(ctx, type_desugar(ctx, (*LHS)->type));
    struct QualType *RT = type_unqual(ctx, type_desugar(ctx, (*RHS)->type));

    if (!IsIntegralType(LT->base) && !IsFloatingType(LT->base)) {
        report_error(ctx->report, Loc, "used type '%T' where integer or floating point type is required", LT);
        return nullptr;
    }

    if (!IsIntegralType(RT->base) && !IsFloatingType(RT->base)) {
        report_error(ctx->report, Loc, "used type '%T' where integer or floating point type is required", RT);
        return nullptr;
    }

    struct QualType *elem = ArithmeticConversions(ctx, LT, RT);
    if (size != type_sizeof(ctx, elem->base)) {
        report_error(
            ctx->report, Loc,
            "vector condition type '%T' and result type (vector of %zu '%T' values) do not have elements of the same size",
            Cond, cond->count, elem);
        return nullptr;
    }

    struct QualType *ResultTy = CreateExtVectorType(ctx, elem->base, cond->count);

    TryImplicitConversion(ctx, LHS, elem);
    ImpCastExprToType(ctx, LHS, ResultTy, CE_VectorSplat);

    TryImplicitConversion(ctx, RHS, elem);
    ImpCastExprToType(ctx, RHS, ResultTy, CE_VectorSplat);

    return ResultTy;
}

static struct QualType *CheckConditionalOperands(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **Cond,
                                                 struct Expr **LHS, struct Expr **RHS)
{
    struct QualType *LT = (*LHS)->type;
    struct QualType *RT = (*RHS)->type;
    struct QualType *CondTy = E_UsualUnaryConversions(ctx, Cond);

    struct Type *canon = type_canonical(CondTy->base);
    if (IsExtVectorType(canon))
        return CheckVectorConditional(ctx, Loc, CondTy, LHS, RHS);

    if (!IsScalarType(canon)) {
        if (IsGNUVectorType(canon)) {
            report_error(ctx->report, Loc, "used type '%T' where arithmetic or pointer type is required", CondTy);
            return nullptr;
        }

        report_error(ctx->report, Loc, "conditional operator applied to non-scalar type");
        return nullptr;
    }

    struct Type *canonLT = type_canonical(LT->base);
    struct Type *canonRT = type_canonical(RT->base);

    if (!CheckBoolVectorOperands(ctx, Loc, LT, RT))
        return nullptr;

    if (IsVectorType(canonLT) || IsVectorType(canonRT))
        return E_UsualVectorConversions(ctx, Loc, LHS, RHS);

    struct QualType *ConvLT = E_UsualUnaryConversions(ctx, LHS);
    struct QualType *ConvRT = E_UsualUnaryConversions(ctx, RHS);

    canonLT = type_canonical(ConvLT->base);
    canonRT = type_canonical(ConvRT->base);

    if (IsArithmeticType(canonLT) && IsArithmeticType(canonRT)) {
        struct QualType *ResultTy = UsualArithmeticConversions(ctx, ConvLT, ConvRT);
        TryImplicitConversion(ctx, LHS, ResultTy);
        TryImplicitConversion(ctx, RHS, ResultTy);
        return ResultTy;
    }

    if (IsRecordType(canonLT) && IsRecordType(canonRT)) {
        if (!type_unqual_equals(ctx, ConvLT->base, ConvRT->base)) {
            report_error(ctx->report, Loc, "incompatible operand types ('%T' and '%T')", LT, RT);
            return nullptr;
        }

        return ConvLT;
    }

    if (IsVoidType(canonLT) && IsVoidType(canonRT))
        return GetVoidType(ctx);

    if (IsPointerType(canonLT) && IsPointerType(canonRT)) {
        struct QualType *pLT = GetPointeeType(ConvLT->base);
        struct QualType *pRT = GetPointeeType(ConvRT->base);

        if (!IsCompatiblePointerTypes(ctx, ConvLT->base, ConvRT->base)) {
            report_error(ctx->report, Loc, "pointer type mismatch ('%T' and '%T')", LT, RT);
            return nullptr;
        }

        if (IsVoidType(pLT->base)) {
            TryImplicitConversion(ctx, RHS, ConvLT);
            return ConvLT;
        }

        if (IsVoidType(pRT->base)) {
            TryImplicitConversion(ctx, LHS, ConvRT);
            return ConvRT;
        }

        return ConvLT;
    }

    if (IsNullptrType(canonLT) && IsNullptrType(canonRT))
        return GetNullptrType(ctx);

    if (IsPointerType(canonLT) && (IsNullptrType(canonRT) || IsNullPointerConstant(ctx, *RHS))) {
        TryImplicitConversion(ctx, RHS, ConvLT);
        return ConvLT;
    }

    if (IsPointerType(canonRT) && (IsNullptrType(canonLT) || IsNullPointerConstant(ctx, *LHS))) {
        TryImplicitConversion(ctx, LHS, ConvRT);
        return ConvRT;
    }

    if (IsNullptrType(canonLT) && !IsPointerType(canonRT)) {
        report_error(ctx->report, Loc, "non-pointer operand type '%T' incompatible with nullptr", ConvRT);
        return nullptr;
    }

    if (!IsPointerType(canonLT) && IsNullptrType(canonRT)) {
        report_error(ctx->report, Loc, "non-pointer operand type '%T' incompatible with nullptr", ConvLT);
        return nullptr;
    }

    report_error(ctx->report, Loc, "incompatible operands to conditional operator ('%T' and '%T')", LT, RT);
    return nullptr;
}

struct Expr *CreateConditionalExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *Cond, struct Expr *LHS,
                                   struct Expr *RHS)
{
    if (IsErrorType(Cond->type->base) || IsErrorType(LHS->type->base) || IsErrorType(RHS->type->base))
        return CreateRecoveryExpr(ctx, Loc);

    struct QualType *ResultTy = CheckConditionalOperands(ctx, Loc, &Cond, &LHS, &RHS);
    if (!ResultTy)
        return CreateRecoveryExpr(ctx, Loc);

    struct ConditionalExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, ResultTy, ConditionalExpr, false, false, false, false, false);
    new->LHS = LHS;
    new->RHS = RHS;
    new->Cond = Cond;

    return &new->expr;
}

struct Expr *CreateBinaryConditionalExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *LHS, struct Expr *RHS)
{
    if (IsErrorType(LHS->type->base) || IsErrorType(RHS->type->base))
        return CreateRecoveryExpr(ctx, Loc);

    struct Expr *Cond = LHS;
    struct QualType *ResultTy = CheckConditionalOperands(ctx, Loc, &Cond, &LHS, &RHS);
    if (!ResultTy)
        return CreateRecoveryExpr(ctx, Loc);

    struct ConditionalExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, ResultTy, BinaryConditionalExpr, false, false, false, false, false);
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
    if (IsErrorType(cond->type->base))
        return CreateRecoveryExpr(ctx, Loc);

    FunctionArrayLValueConversion(ctx, &cond);

    struct GenericExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, CreateErrorType(ctx), GenericSelectionExpr, false, false, false, false, false);

    new->cond = cond;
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

        struct Type *assoc_ty = type_canonical(it->type->base);
        if (IsErrorType(assoc_ty))
            continue;

        if (!IsObjectType(ctx, assoc_ty)) {
            report_error(ctx->report, it->expr->Loc, "type '%T' in generic association not an object type", (it->type));
            return &new->expr;
        }

        if (IsVariablyModifiedType(ctx, assoc_ty)) {
            report_error(ctx->report, it->expr->Loc, "type '%T' in generic association is a variably modified type",
                         it->type);
            return &new->expr;
        }

        if (!IsCompleteType(ctx, assoc_ty)) {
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
    new->IsVectorElement = IsVectorElementExpr(selected);

    return &new->expr;
}

struct Expr *CreateImplicitValueInitExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type)
{
    struct ImplicitValueInitExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, type, ImplicitValueInitExpr, false, false, false, false, false);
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
    expr_init(&new->expr, Loc, init->type, DesignatedInitExpr, false, false, false, false, false);
    new->init = init;
    list_cut_before(&new->designators, designators, designators);
    return &new->expr;
}

static inline struct QualType *init_expr_typeof(struct ASTContext *ast, struct InitListExpr *expr, size_t index)
{
    struct Type *canon = type_canonical(expr->type->base);
    if (IsArrayType(canon) || IsVectorType(canon))
        return GetElementType(ast, expr->type);

    if (IsRecordType(canon)) {
        auto record_ty = container_of(canon, struct RecordType, type);
        struct RecordDecl *record = type_record_decl(record_ty);
        struct FieldDecl *field = record_indexof(record, index);
        return field->type;
    }

    return expr->type;
}

struct Expr *CreateInitListExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct list_head *inits)
{
    struct InitListExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, CreateErrorType(ctx), InitListExpr, false, false, false, false, false);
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
    struct Type *canon = type_canonical(type->base);
    if (IsRecordType(canon))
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

static inline bool IsStringLiteralInit(struct ASTContext *ctx, struct Expr *expr, struct Type *type)
{
    if (!IsStringLiteralExpr(expr))
        return false;

    struct Type *canon = type_canonical(type);
    if (!IsArrayType(canon))
        return false;

    struct QualType *src = GetElementType(ctx, expr->type);
    auto array = container_of(canon, struct IncompleteArrayType, type);
    struct QualType *dst = array->elem;
    return type_unqual_equals(ctx, src->base, dst->base);
}

static void CheckStringInit(struct ASTContext *ctx, struct Expr *expr, struct QualType **type)
{
    auto string = container_of(expr, struct StringLiteral, expr);
    size_t length = string->value.size + 1;

    struct Type *canon = type_canonical((*type)->base);
    if (IsIncompleteArrayType(canon)) {
        auto array = container_of(canon, struct IncompleteArrayType, type);
        *type = CreateConstantArrayType(ctx, array->elem, length, array->quals);
    } else {
        assert(IsConstantArrayType(canon));
        auto array = container_of(canon, struct ConstantArrayType, type);

        if (array->size < length - 1)
            report_warning(ctx->report, expr->Loc, "initializer-string for char array is too long");
    }

    expr->type = *type;
}

static struct Expr *CompleteInitListSingle(struct ASTContext *ctx, struct Expr *expr, struct QualType *type)
{
    if (IsStringLiteralInit(ctx, expr, type->base)) {
        CheckStringInit(ctx, expr, &type);
        return expr;
    }

    if (expr->kind == InitListExpr) {
        auto init = container_of(expr, struct InitListExpr, expr);
        if (list_is_singular(&init->inits)) {
            struct Expr *value = list_first_entry(&init->inits, struct Expr, node);
            if (IsStringLiteralInit(ctx, value, type->base)) {
                CheckStringInit(ctx, value, &type);
                return value;
            }
        }

        return CompleteInitListExpr(ctx, init, type);
    }

    struct Expr *conv = expr;
    struct QualType *ConvTy = FunctionArrayLValueConversion(ctx, &conv);

    if (!IsAssignmentCompatible(ctx, conv, type->base)) {
        struct Type *dst = type_canonical(type->base);
        struct Type *src = type_canonical(ConvTy->base);

        if (IsPointerType(src) && IsIntegralType(dst)) {
            report_error(ctx->report, expr->Loc,
                         "incompatible pointer to integer conversion initializing '%T' with an expression of type '%T'",
                         type, expr->type);
            return CreateRecoveryExpr(ctx, expr->Loc);
        }

        if (IsIntegralType(src) && IsPointerType(dst)) {
            report_error(ctx->report, expr->Loc,
                         "incompatible integer to pointer conversion initializing '%T' with an expression of type '%T'",
                         type, expr->type);
            return CreateRecoveryExpr(ctx, expr->Loc);
        }

        report_error(ctx->report, expr->Loc, "initializing '%T' with an expression of incompatible type '%T'", type,
                     expr->type);
        return CreateRecoveryExpr(ctx, expr->Loc);
    }

    TryImplicitConversion(ctx, &conv, type);
    return conv;
}

static void CheckArrayType(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst, bool top);

static void CheckRecordType(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst, bool top);

static struct Expr *CheckImplicitInitList(struct ASTContext *ctx, struct InitReader *src, struct QualType *type);

static struct Expr *CheckSubElementType(struct ASTContext *ctx, struct InitReader *src, struct QualType *type)
{
    struct Expr *expr = reader_peek(src);
    if (IsStringLiteralInit(ctx, expr, type->base)) {
        reader_next(src);
        CheckStringInit(ctx, expr, &type);
        return expr;
    }

    if (expr->kind == InitListExpr) {
        reader_next(src);
        return CompleteInitListSingle(ctx, expr, type);
    }

    if (IsAssignmentCompatible(ctx, expr, type->base)) {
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
    struct Type *canon = type_canonical(init->type->base);

    auto record_ty = container_of(canon, struct RecordType, type);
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

        struct Type *canon = type_canonical(dst->init->type->base);
        assert(IsRecordType(canon));

        auto record_ty = container_of(canon, struct RecordType, type);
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

    struct Type *canon = type_canonical(init->type->base);
    if (!IsRecordType(canon)) {
        report_error(ctx->report, it->Loc, "field designator cannot initialize non-record type '%T'", init->type);
        return;
    }

    auto record_ty = container_of(canon, struct RecordType, type);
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

    struct Type *canon = type_canonical(init->type->base);
    if (!IsArrayType(canon)) {
        report_error(ctx->report, it->Loc, "array designator cannot initialize non-array type '%T'", init->type);
        return nullptr;
    }

    *max = zu(-1);
    if (IsConstantArrayType(canon)) {
        auto array = container_of(canon, struct ConstantArrayType, type);
        *max = array->size;
    }

    return GetElementType(ctx, init->type);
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
        if (IsStringLiteralInit(ctx, next, init->type->base)) {
            reader_next(src);
            CheckStringInit(ctx, next, &init->type);
            writer_put(dst, ctx, next);
            return;
        }
    }

    struct Type *canon = type_canonical(init->type->base);
    struct QualType *elem = GetElementType(ctx, init->type);

    size_t max = zu(-1);
    if (IsConstantArrayType(canon)) {
        auto array = container_of(canon, struct ConstantArrayType, type);
        max = array->size;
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

    if (top && IsIncompleteArrayType(canon)) {
        size_t count = list_count_nodes(&init->inits);
        auto array = container_of(canon, struct IncompleteArrayType, type);
        init->type = CreateConstantArrayType(ctx, array->elem, count, array->quals);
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
    struct Type *canon = type_canonical(dst->init->type->base);
    auto record_ty = container_of(canon, struct RecordType, type);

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

    struct Expr *expr = CompleteInitListSingle(ctx, reader_next(src), init->type);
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

static void CheckVectorType(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst)
{
    struct Type *canon = type_canonical(dst->init->type->base);
    auto vector = container_of(canon, struct VectorType, type);

    if (!reader_empty(src)) {
        struct Type *canon = type_canonical(reader_peek(src)->type->base);
        if (IsVectorType(canon)) {
            struct Expr *expr = reader_next(src);
            writer_put(dst, ctx, CompleteInitListSingle(ctx, expr, dst->init->type));
            return;
        }
    }

    while (!reader_empty(src) && dst->index < vector->count) {
        struct Expr *next = reader_peek(src);
        if (next->kind == DesignatedInitExpr) {
            reader_next(src);
            report_error(ctx->report, next->Loc,
                         "initialization of non-aggregate type '%T' with a designated initializer list",
                         dst->init->type);
            return;
        }

        struct Expr *elem = CheckSubElementType(ctx, src, vector->elem);
        writer_put(dst, ctx, elem);
    }
}

static void CheckListElementTypes(struct ASTContext *ctx, struct InitReader *src, struct InitWriter *dst, bool top)
{
    struct Type *canon = type_canonical(dst->init->type->base);
    if (IsVectorType(canon)) {
        CheckVectorType(ctx, src, dst);
    } else if (top && IsComplexType(canon)) {
        CheckComplexType(ctx, src, dst);
    } else if (IsArrayType(canon)) {
        CheckArrayType(ctx, src, dst, top);
    } else if (IsRecordType(canon)) {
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
        struct Type *canon = type_canonical(type->base);

        if (IsVectorType(canon))
            report_warning(ctx->report, expr->Loc, "excess elements in vector initializer");
        else
            report_warning(ctx->report, expr->Loc, "excess elements in initializer");
    }

    return &new->expr;
}

struct Expr *CreateCompoundLiteralExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type,
                                       struct Expr *expr)
{
    if (IsErrorType(expr->type->base))
        return CreateRecoveryExpr(ctx, Loc);

    auto init = container_of(expr, struct InitListExpr, expr);
    assert(init->kind == InitListExpr);

    struct Type *canon = type_canonical(type->base);
    if (IsVariableArrayType(canon)) {
        report_error(ctx->report, Loc, "compound literal cannot be of variable-length array type");
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (IsIncompleteArrayType(canon)) {
        struct QualType *elem_ty = GetElementType(ctx, type);
        type = CreateConstantArrayType(ctx, elem_ty, list_count_nodes(&init->inits), TQ_NONE);
    }

    if (!IsCompleteType(ctx, type->base)) {
        report_error(ctx->report, Loc, "variable has incomplete type '%T'", type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CompoundLiteralExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, type, CompoundLiteralExpr, true, false, false, false, false);
    new->init = init;

    return &new->expr;
}

static struct Expr *TemporaryMaterializationConversion(struct ASTContext *ctx, struct Expr *sub)
{
    struct MaterializeTemporaryExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, sub->Loc, sub->type, MaterializeTemporaryExpr, false, true, false, false, false);
    new->sub = sub;
    return &new->expr;
}

struct Expr *CreateMemberExpr(struct ASTContext *ctx, struct SrcLoc Loc, bool IsArrow, struct Expr *base,
                              struct sv member)
{
    if (IsErrorType(base->type->base))
        return CreateRecoveryExpr(ctx, Loc);

    FunctionArrayConversion(ctx, &base);

    struct Type *canon = type_canonical(base->type->base);
    if (IsArrow) {
        if (!IsPointerType(canon)) {
            report_error(ctx->report, Loc, "member reference type '%T' is not a pointer", base->type);
            return CreateRecoveryExpr(ctx, Loc);
        }

        struct QualType *pointee = GetPointeeType(base->type->base);
        canon = type_canonical(pointee->base);
    }

    if (!IsRecordType(canon)) {
        report_error(ctx->report, Loc, "member reference base type '%T' is not a structure or union", base->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto record_ty = container_of(canon, struct RecordType, type);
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
    struct QualType *base_ty = IsArrow ? GetPointeeType(base->type->base) : base->type;
    base_ty = type_desugar(ctx, base_ty);
    struct QualType *member_ty = type_mergequal(ctx, field->type, base_ty);

    if (!IsArrow && !IsGLValueExpr(base)) {
        base = TemporaryMaterializationConversion(ctx, base);
    }

    bool IsLValue = IsArrow || IsLValueExpr(base);
    bool IsRegister = !IsArrow && IsRegisterExpr(base);

    struct MemberExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, member_ty, MemberExpr, IsLValue, !IsArrow && IsXValueExpr(base), field->bits, IsRegister,
              false);

    new->base = base;
    new->member = field;
    new->IsArrow = IsArrow;

    return &new->expr;
}

struct Expr *CreateVaArgExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *sub, struct QualType *ResultTy)
{
    if (IsErrorType(sub->type->base))
        return CreateRecoveryExpr(ctx, Loc);

    FunctionArrayConversion(ctx, &sub);

    struct VaArgExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, ResultTy, VaArgExpr, false, false, false, false, false);
    new->sub = sub;
    return &new->expr;
}

static void report_incompatible_argument(struct ASTContext *ctx, struct Expr *expr, struct QualType *type)
{
    struct Expr *decayed = expr;
    struct QualType *decay = FunctionArrayConversion(ctx, &decayed);

    struct Type *dst = type_canonical(type->base);
    struct Type *src = type_canonical(decay->base);

    if (IsPointerType(src) && IsIntegralType(dst)) {
        report_error(ctx->report, expr->Loc,
                     "incompatible pointer to integer conversion passing '%T' to parameter of type '%T'", expr->type,
                     type);
        return;
    }

    if (IsIntegralType(src) && IsPointerType(dst)) {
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

    if (IsErrorType(ptr->type->base) || IsErrorType(order->type->base) || (value && IsErrorType(value->type->base)))
        return CreateRecoveryExpr(ctx, Loc);

    FunctionArrayLValueConversion(ctx, &ptr);

    struct Type *canon = type_canonical(ptr->type->base);
    if (!IsPointerType(canon)) {
        report_error(ctx->report, Loc, "address argument to atomic builtin must be a pointer ('%T' invalid)",
                     ptr->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct QualType *qualified = type_desugar(ctx, GetPointeeType(ptr->type->base));
    if (opcode == AtomicStore && (qualified->quals & TQ_CONST)) {
        report_error(ctx->report, Loc,
                     "address argument to atomic operation must be a pointer to non-const type ('%T' invalid)",
                     ptr->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct QualType *unqual = type_unqual(ctx, qualified);
    struct Type *pointee = type_canonical(unqual->base);
    if (!IsCompleteType(ctx, pointee)) {
        report_error(ctx->report, ptr->Loc, "incomplete type '%T' where a complete type is required", unqual);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (IsFunctionProtoType(pointee) || type_sizeof(ctx, pointee) == 0) {
        report_error(ctx->report, Loc,
                     "address argument to atomic builtin must be a pointer to a non-zero-sized object ('%T' invalid)",
                     ptr->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    bool floating = IsFloatingType(pointee) || IsComplexFloatingType(pointee);
    if (IsBuiltinClass(pointee, LongDouble) && ctx->target->bits_long_double == 80)
        floating = false;

    if (!IsPointerType(pointee) && !IsIntegralType(pointee) && !floating) {
        report_error(
            ctx->report, Loc,
            "address argument to atomic operation must be a pointer to integer, pointer or supported floating point type ('%T' invalid)",
            ptr->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (!IsAssignmentCompatible(ctx, order, GetIntType(ctx)->base)) {
        report_incompatible_argument(ctx, order, GetIntType(ctx));
        return CreateRecoveryExpr(ctx, Loc);
    }

    TryImplicitConversion(ctx, &order, GetIntType(ctx));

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
        if (!IsAssignmentCompatible(ctx, value, unqual->base)) {
            report_incompatible_argument(ctx, value, unqual);
            return CreateRecoveryExpr(ctx, Loc);
        }

        TryImplicitConversion(ctx, &value, unqual);
    }

    struct AtomicExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, opcode == AtomicLoad ? unqual : GetVoidType(ctx), AtomicExpr, false, false, false, false,
              false);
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
    expr_init(&new->expr, Loc, type, CStyleCastExpr, false, false, false, false, false);
    new->sub = expr;
    new->opcode = kind;
    return &new->expr;
}

struct Expr *CreateCastExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type, struct Expr *expr)
{
    if (IsErrorType(expr->type->base))
        return CreateRecoveryExpr(ctx, Loc);

    struct Type *dst = type_canonical(type->base);

    if (IsVoidType(dst)) {
        IgnoredValueConversions(ctx, &expr);
    } else {
        FunctionArrayLValueConversion(ctx, &expr);
    }

    struct Type *src = type_canonical(expr->type->base);
    if (IsErrorType(dst) || IsErrorType(src))
        return CreateRecoveryExpr(ctx, Loc);

    if (type_unqual_equals(ctx, src, dst))
        return NewCastExpr(ctx, Loc, CE_NoOp, type, expr);

    if (IsNullptrType(dst)) {
        if (!IsNullPointerConstant(ctx, expr)) {
            report_error(ctx->report, Loc, "cannot cast an object of type '%T' to 'nullptr_t'", expr->type);
            return CreateRecoveryExpr(ctx, Loc);
        }

        return NewCastExpr(ctx, Loc, CE_NoOp, type, expr);
    }

    if (IsVoidType(dst))
        return NewCastExpr(ctx, Loc, CE_ToVoid, type, expr);

    if (IsExtVectorType(dst) && IsArithmeticType(src)) {
        PrepareVectorSplat(ctx, &expr, type);
        return NewCastExpr(ctx, Loc, CE_VectorSplat, type, expr);
    }

    if (IsVectorType(src) || IsVectorType(dst)) {
        struct QualType *VT = IsVectorType(dst) ? type : expr->type;
        struct QualType *OT = IsVectorType(dst) ? expr->type : type;

        struct Type *canonVT = type_canonical(VT->base);
        struct Type *canonOT = type_canonical(OT->base);

        if (!IsVectorType(canonOT) && !IsIntegralType(canonOT)) {
            report_error(ctx->report, Loc, "invalid conversion between vector type '%T' and scalar type '%T'", VT, OT);
            return CreateRecoveryExpr(ctx, Loc);
        }

        if (IsLaxVectorConversion(ctx, canonVT, canonOT))
            return NewCastExpr(ctx, Loc, CE_BitCast, type, expr);

        if (IsExtVectorType(dst)) {
            report_error(ctx->report, Loc, "invalid conversion between ext-vector type '%T' and '%T'", VT, OT);
            return CreateRecoveryExpr(ctx, Loc);
        }

        if (IsVectorType(canonOT)) {
            report_error(ctx->report, Loc, "invalid conversion between vector type '%T' and '%T' of different size", VT,
                         OT);
            return CreateRecoveryExpr(ctx, Loc);
        }

        report_error(ctx->report, Loc,
                     "invalid conversion between vector type '%T' and integer type '%T' of different size", VT, OT);
        return CreateRecoveryExpr(ctx, Loc);
    }

    if (IsComplexIntegerType(src)) {
        if (IsBoolType(dst))
            return NewCastExpr(ctx, Loc, CE_IntegralComplexToBoolean, type, expr);

        if (IsComplexIntegerType(dst))
            return NewCastExpr(ctx, Loc, CE_IntegralComplexCast, type, expr);

        if (IsComplexFloatingType(dst))
            return NewCastExpr(ctx, Loc, CE_IntegralComplexToFloatingComplex, type, expr);

        if (IsIntegralType(dst) || IsFloatingType(dst)) {
            struct QualType *elem = GetElementType(ctx, expr->type);
            if (type_unqual_equals(ctx, elem->base, dst))
                return NewCastExpr(ctx, Loc, CE_IntegralComplexToReal, type, expr);

            expr = CreateImplicitCastExpr(ctx, CE_IntegralComplexToReal, elem, expr);
            return CreateCastExpr(ctx, Loc, type, expr);
        }

        if (IsPointerType(dst)) {
            report_error(ctx->report, Loc, "operand of type '%T' cannot be cast to a pointer type", expr->type);
            return CreateRecoveryExpr(ctx, Loc);
        }
    }

    if (IsComplexFloatingType(src)) {
        if (IsBoolType(dst))
            return NewCastExpr(ctx, Loc, CE_FloatingComplexToBoolean, type, expr);

        if (IsComplexFloatingType(dst))
            return NewCastExpr(ctx, Loc, CE_FloatingComplexCast, type, expr);

        if (IsComplexIntegerType(dst))
            return NewCastExpr(ctx, Loc, CE_FloatingComplexToIntegralComplex, type, expr);

        if (IsIntegralType(dst) || IsFloatingType(dst)) {
            struct QualType *elem = GetElementType(ctx, expr->type);
            if (type_unqual_equals(ctx, elem->base, dst))
                return NewCastExpr(ctx, Loc, CE_FloatingComplexToReal, type, expr);

            expr = CreateImplicitCastExpr(ctx, CE_FloatingComplexToReal, elem, expr);
            return CreateCastExpr(ctx, Loc, type, expr);
        }

        if (IsPointerType(dst)) {
            report_error(ctx->report, Loc, "operand of type '%T' cannot be cast to a pointer type", expr->type);
            return CreateRecoveryExpr(ctx, Loc);
        }
    }

    if (IsIntegralType(src)) {
        if (IsBoolType(dst))
            return NewCastExpr(ctx, Loc, CE_IntegralToBoolean, type, expr);

        if (IsIntegralType(dst))
            return NewCastExpr(ctx, Loc, CE_IntegralCast, type, expr);

        if (IsFloatingType(dst))
            return NewCastExpr(ctx, Loc, CE_IntegralToFloating, type, expr);

        if (IsComplexIntegerType(dst)) {
            TryImplicitConversion(ctx, &expr, GetElementType(ctx, type));
            return NewCastExpr(ctx, Loc, CE_IntegralRealToComplex, type, expr);
        }

        if (IsComplexFloatingType(dst)) {
            TryImplicitConversion(ctx, &expr, GetElementType(ctx, type));
            return NewCastExpr(ctx, Loc, CE_FloatingRealToComplex, type, expr);
        }

        if (IsPointerType(dst))
            return NewCastExpr(ctx, Loc, CE_IntegralToPointer, type, expr);
    }

    if (IsFloatingType(src)) {
        if (IsBoolType(dst))
            return NewCastExpr(ctx, Loc, CE_FloatingToBoolean, type, expr);

        if (IsFloatingType(dst))
            return NewCastExpr(ctx, Loc, CE_FloatingCast, type, expr);

        if (IsIntegralType(dst))
            return NewCastExpr(ctx, Loc, CE_FloatingToIntegral, type, expr);

        if (IsComplexFloatingType(dst)) {
            TryImplicitConversion(ctx, &expr, GetElementType(ctx, type));
            return NewCastExpr(ctx, Loc, CE_FloatingRealToComplex, type, expr);
        }

        if (IsComplexIntegerType(dst)) {
            TryImplicitConversion(ctx, &expr, GetElementType(ctx, type));
            return NewCastExpr(ctx, Loc, CE_IntegralRealToComplex, type, expr);
        }

        if (IsPointerType(dst)) {
            report_error(ctx->report, Loc, "operand of type '%T' cannot be cast to a pointer type", expr->type);
            return CreateRecoveryExpr(ctx, Loc);
        }
    }

    if (IsPointerType(src)) {
        if (IsPointerType(dst))
            return NewCastExpr(ctx, Loc, CE_BitCast, type, expr);

        if (IsBoolType(dst))
            return NewCastExpr(ctx, Loc, CE_PointerToBoolean, type, expr);

        if (IsIntegralType(dst))
            return NewCastExpr(ctx, Loc, CE_PointerToIntegral, type, expr);

        if (IsFloatingType(dst) || IsComplexType(dst)) {
            report_error(ctx->report, Loc, "pointer cannot be cast to type '%T'", type);
            return CreateRecoveryExpr(ctx, Loc);
        }
    }

    if (IsNullptrType(src)) {
        if (IsPointerType(dst))
            return NewCastExpr(ctx, Loc, CE_NullToPointer, type, expr);

        if (IsBoolType(dst)) {
            struct QualType *ty_vptr = CreatePointerType(ctx, GetVoidType(ctx));
            expr = NewCastExpr(ctx, Loc, CE_NullToPointer, ty_vptr, expr);
            return NewCastExpr(ctx, Loc, CE_PointerToBoolean, type, expr);
        }

        if (IsArithmeticType(dst)) {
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
    expr_init(&new->expr, Loc, type, ImplicitCastExpr, IsLValue, false, false, false, false);
    new->sub = sub;
    new->opcode = kind;
    return &new->expr;
}

struct Expr *CreateImplicitCastExpr(struct ASTContext *ctx, enum CastKind kind, struct QualType *type, struct Expr *sub)
{
    if (IsErrorType(sub->type->base))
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
    struct Type *canon = type_canonical(LHS->type->base);
    bool IsVectorElement = IsVectorType(canon);
    bool IsLValue = !IsVectorElement || IsLValueExpr(LHS);

    struct ArraySubscriptExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, type, ArraySubscriptExpr, IsLValue, false, false, IsRegister, IsVectorElement);
    new->LHS = LHS;
    new->RHS = RHS;
    return &new->expr;
}

static inline bool CheckSubscriptType(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *pointee)
{
    struct Type *canon = type_canonical(pointee->base);
    if (IsVoidType(canon)) {
        report_warning(ctx->report, Loc, "subscript of a pointer to void is a GNU extension");
        return true;
    }

    if (IsFunctionProtoType(canon)) {
        report_error(ctx->report, Loc, "subscript of pointer to function type '%T'", pointee);
        return false;
    }

    if (!IsCompleteType(ctx, canon)) {
        report_error(ctx->report, Loc, "subscript of pointer to incomplete type '%T'", pointee);
        return false;
    }

    return true;
}

struct Expr *CreateArraySubscriptExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *LHS, struct Expr *RHS)
{
    if (IsErrorType(LHS->type->base) || IsErrorType(RHS->type->base))
        return CreateRecoveryExpr(ctx, Loc);

    struct Type *canonLT = type_canonical(LHS->type->base);
    struct Type *canonRT = type_canonical(RHS->type->base);

    if (IsVectorType(canonLT)) {
        FunctionArrayLValueConversion(ctx, &RHS);
        canonRT = type_canonical(RHS->type->base);

        if (!IsIntegralType(canonRT)) {
            report_error(ctx->report, Loc, "array subscript is not an integer");
            return CreateRecoveryExpr(ctx, Loc);
        }

        return NewArraySubscriptExpr(ctx, Loc, LHS, RHS, IsRegisterExpr(LHS), GetElementType(ctx, LHS->type));
    }

    bool is_lhs_register = IsRegisterExpr(LHS) && IsArrayType(canonLT);
    bool is_rhs_register = IsRegisterExpr(RHS) && IsArrayType(canonRT);

    FunctionArrayLValueConversion(ctx, &LHS);
    FunctionArrayLValueConversion(ctx, &RHS);

    canonLT = type_canonical(LHS->type->base);
    canonRT = type_canonical(RHS->type->base);

    if (IsPointerType(canonLT) && IsIntegralType(canonRT)) {
        struct QualType *pointee = GetPointeeType(LHS->type->base);
        if (!CheckSubscriptType(ctx, Loc, pointee))
            goto panic;

        return NewArraySubscriptExpr(ctx, Loc, LHS, RHS, is_lhs_register, pointee);
    }

    if (IsPointerType(canonRT) && IsIntegralType(canonLT)) {
        struct QualType *pointee = GetPointeeType(RHS->type->base);
        if (!CheckSubscriptType(ctx, Loc, pointee))
            goto panic;

        return NewArraySubscriptExpr(ctx, Loc, LHS, RHS, is_rhs_register, pointee);
    }

    report_error(ctx->report, Loc, "subscripted value is not an array, pointer, or vector");

panic:
    return NewArraySubscriptExpr(ctx, Loc, LHS, RHS, false, CreateErrorType(ctx));
}

static struct FunctionProtoType *call_function_type(struct CallExpr *expr)
{
    struct Type *canon = type_canonical(expr->callee->type->base);
    if (IsPointerType(canon)) {
        canon = type_canonical(GetPointeeType(expr->callee->type->base)->base);
    }

    return container_of(canon, struct FunctionProtoType, type);
}

static enum BuiltinFunctionClass expr_builtin_function(struct Expr *expr)
{
    if (expr->kind != DeclRefExpr)
        return BI_NONE;

    auto ref = container_of(expr, struct DeclRefExpr, expr);
    if (ref->decl->kind != FunctionDecl)
        return BI_NONE;

    auto fn = container_of(ref->decl, struct FunctionDecl, decl);
    struct Attr *attr = attrs_lookup(&fn->attrs, BuiltinAttr);
    if (!attr)
        return BI_NONE;

    return container_of(attr, struct BuiltinAttr, attr)->builtin;
}

static bool CheckArgCountRange(struct ASTContext *ctx, struct CallExpr *expr, size_t minimum, size_t maximum)
{
    size_t num_args = list_count_nodes(&expr->args);
    if (num_args < minimum) {
        report_error(ctx->report, expr->Loc, "too few arguments to function call, expected %zu, have %zu", minimum,
                     num_args);
        return false;
    }

    if (num_args > maximum) {
        report_error(ctx->report, expr->Loc,
                     minimum == maximum ? "too many arguments to function call, expected %zu, have %zu"
                                        : "too many arguments to function call, expected at most %zu, have %zu",
                     maximum, num_args);
        return false;
    }

    return true;
}

static bool CheckArgCount(struct ASTContext *ctx, struct CallExpr *expr, size_t expected)
{
    return CheckArgCountRange(ctx, expr, expected, expected);
}

static bool CheckBuiltinOverflow(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 3))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    FunctionArrayLValueConversion(ctx, &arg1);
    FunctionArrayLValueConversion(ctx, &arg2);
    FunctionArrayLValueConversion(ctx, &arg3);

    struct Type *LT = type_canonical(arg1->type->base);
    if (!IsIntegralType(LT)) {
        report_error(ctx->report, arg1->Loc,
                     "operand argument to overflow builtin must be an integer type ('%T' invalid)", arg1->type);
        return false;
    }

    struct Type *RT = type_canonical(arg2->type->base);
    if (!IsIntegralType(RT)) {
        report_error(ctx->report, arg2->Loc,
                     "operand argument to overflow builtin must be an integer type ('%T' invalid)", arg2->type);
        return false;
    }

    struct Type *ResultTy = type_canonical(arg3->type->base);
    if (!IsPointerType(ResultTy)) {
        report_error(ctx->report, arg3->Loc,
                     "result argument to overflow builtin must be a pointer to a non-const integer type ('%T' invalid)",
                     arg3->type);
        return false;
    }

    struct QualType *pointee = type_desugar(ctx, GetPointeeType(arg3->type->base));
    if (!IsIntegralType(pointee->base) || (pointee->quals & TQ_CONST)) {
        report_error(ctx->report, arg3->Loc,
                     "result argument to overflow builtin must be a pointer to a non-const integer type ('%T' invalid)",
                     arg3->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg1->node, &expr->args);
    list_add_tail(&arg2->node, &expr->args);
    list_add_tail(&arg3->node, &expr->args);

    return true;
}

static bool CheckBuiltinAddressof(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 1))
        return false;

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct QualType *type = CheckAddrOfExpr(ctx, expr->Loc, &arg);

    if (!type)
        return false;

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg->node, &expr->args);

    expr->type = type;
    return true;
}

static bool CheckBuiltinAlignDown(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 2))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct QualType *operand = arg1->type;
    FunctionArrayLValueConversion(ctx, &arg1);
    FunctionArrayLValueConversion(ctx, &arg2);

    struct Type *canon = type_canonical(arg1->type->base);
    if (IsPointerType(canon)) {
        struct QualType *pointee = GetPointeeType(arg1->type->base);

        struct Type *canon = type_canonical(pointee->base);
        if (IsFunctionProtoType(canon)) {
            report_error(ctx->report, arg1->Loc, "operand of type '%T' where arithmetic or pointer type is required",
                         operand);
            return false;
        }
    } else if (!IsIntegerType(canon) && !IsBitIntType(canon)) {
        report_error(ctx->report, arg1->Loc, "operand of type '%T' where arithmetic or pointer type is required",
                     operand);
        return false;
    }

    canon = type_canonical(arg2->type->base);
    if (!IsIntegerType(canon) && !IsBitIntType(canon)) {
        report_error(ctx->report, arg2->Loc, "used type '%T' where integer is required", arg2->type);
        return false;
    }

    struct APValue *alignment = eval_expr(ctx, arg2);
    if (IsAPInt(alignment)) {
        auto ivalue = container_of(alignment, struct APInt, base);
        if (mps_sign(ivalue->value) <= 0) {
            report_error(ctx->report, arg2->Loc, "requested alignment must be 1 or greater");
            return false;
        }

        size_t bits = type_bitsof(ctx, canon);
        size_t width = max(bits, zu(ivalue->value.size));

        struct mps value = mps_signed(mps_extend(ivalue->value, width), false);
        struct mps one = mps_new(mpi_new(width, 1, 0), false);
        struct mps maximum = mps_shl_imm_u(one, bits - 1);

        if (mps_gt(value, maximum)) {
            report_error(ctx->report, arg2->Loc, "requested alignment must be %I or smaller", maximum);
            return false;
        }

        if (mps_sign(mps_and(value, mps_sub_imm_u(value, 1)))) {
            report_error(ctx->report, arg2->Loc, "requested alignment is not a power of 2");
            return false;
        }
    }

    TryImplicitConversion(ctx, &arg2, GetSizeType(ctx));

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg1->node, &expr->args);
    list_add_tail(&arg2->node, &expr->args);

    expr->type = arg1->type;
    return true;
}

static bool CheckBuiltinAlignUp(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 2))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct QualType *operand = arg1->type;
    FunctionArrayLValueConversion(ctx, &arg1);
    FunctionArrayLValueConversion(ctx, &arg2);

    struct Type *canon = type_canonical(arg1->type->base);
    if (IsPointerType(canon)) {
        struct QualType *pointee = GetPointeeType(arg1->type->base);

        struct Type *canon = type_canonical(pointee->base);
        if (IsFunctionProtoType(canon)) {
            report_error(ctx->report, arg1->Loc, "operand of type '%T' where arithmetic or pointer type is required",
                         operand);
            return false;
        }
    } else if (!IsIntegerType(canon) && !IsBitIntType(canon)) {
        report_error(ctx->report, arg1->Loc, "operand of type '%T' where arithmetic or pointer type is required",
                     operand);
        return false;
    }

    canon = type_canonical(arg2->type->base);
    if (!IsIntegerType(canon) && !IsBitIntType(canon)) {
        report_error(ctx->report, arg2->Loc, "used type '%T' where integer is required", arg2->type);
        return false;
    }

    struct APValue *alignment = eval_expr(ctx, arg2);
    if (IsAPInt(alignment)) {
        auto ivalue = container_of(alignment, struct APInt, base);
        if (mps_sign(ivalue->value) <= 0) {
            report_error(ctx->report, arg2->Loc, "requested alignment must be 1 or greater");
            return false;
        }

        size_t bits = type_bitsof(ctx, canon);
        size_t width = max(bits, zu(ivalue->value.size));

        struct mps value = mps_signed(mps_extend(ivalue->value, width), false);
        struct mps one = mps_new(mpi_new(width, 1, 0), false);
        struct mps maximum = mps_shl_imm_u(one, bits - 1);

        if (mps_gt(value, maximum)) {
            report_error(ctx->report, arg2->Loc, "requested alignment must be %I or smaller", maximum);
            return false;
        }

        if (mps_sign(mps_and(value, mps_sub_imm_u(value, 1)))) {
            report_error(ctx->report, arg2->Loc, "requested alignment is not a power of 2");
            return false;
        }
    }

    TryImplicitConversion(ctx, &arg2, GetSizeType(ctx));

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg1->node, &expr->args);
    list_add_tail(&arg2->node, &expr->args);

    expr->type = arg1->type;
    return true;
}

static bool CheckBuiltinArithmeticFence(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 1))
        return false;

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    FunctionArrayLValueConversion(ctx, &arg);

    struct Type *canon = GetScalarType(arg->type->base);
    if (!IsFloatingType(canon) && !IsComplexFloatingType(canon)) {
        report_error(ctx->report, arg->Loc,
                     "invalid operand of type '%T' where floating, complex or a vector of such types is required",
                     arg->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg->node, &expr->args);

    expr->type = arg->type;
    return true;
}

static bool CheckBuiltinEhReturnDataRegno(struct ASTContext *ctx, struct CallExpr *expr)
{
    struct FunctionProtoType *proto = call_function_type(expr);
    if (!CheckArgCount(ctx, expr, 1))
        return false;

    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct Type *canon = type_canonical(arg->type->base);
    if (!IsIntegralType(canon)) {
        report_error(ctx->report, arg->Loc, "argument to '__builtin_eh_return_data_regno' must be a constant integer");
        return false;
    }

    struct APValue *value = eval_expr(ctx, arg);
    if (!IsAPInt(value)) {
        report_error(ctx->report, arg->Loc, "argument to '__builtin_eh_return_data_regno' must be a constant integer");
        return false;
    }

    FunctionArrayLValueConversion(ctx, &arg);

    struct QualType *param = proto_next(ctx, nullptr, proto);
    TryImplicitConversion(ctx, &arg, param);

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg->node, &expr->args);

    return true;
}

static bool CheckBuiltinAssumeAligned(struct ASTContext *ctx, struct CallExpr *expr)
{
    size_t num_args = list_count_nodes(&expr->args);
    if (!CheckArgCountRange(ctx, expr, 2, 3))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    FunctionArrayLValueConversion(ctx, &arg1);
    FunctionArrayLValueConversion(ctx, &arg2);

    struct Type *canonLT = type_canonical(arg1->type->base);
    struct Type *canonRT = type_canonical(arg2->type->base);
    if (!IsPointerType(canonLT)) {
        report_error(ctx->report, arg1->Loc, "non-pointer argument to '__builtin_assume_aligned' is not allowed");
        return false;
    }

    if (!IsIntegralType(canonRT)) {
        report_error(ctx->report, arg2->Loc, "argument to '__builtin_assume_aligned' must be a constant integer");
        return false;
    }

    struct APValue *alignment = eval_expr(ctx, arg2);
    if (!IsAPInt(alignment)) {
        report_error(ctx->report, arg2->Loc, "argument to '__builtin_assume_aligned' must be a constant integer");
        return false;
    }

    auto ival = container_of(alignment, struct APInt, base);
    if (mps_sign(ival->value) <= 0 || mps_sign(mps_and(ival->value, mps_sub_imm_u(ival->value, 1)))) {
        report_error(ctx->report, arg2->Loc, "requested alignment is not a power of 2");
        return false;
    }

    struct FunctionProtoType *proto = call_function_type(expr);
    struct QualType *param = proto_next(ctx, nullptr, proto);
    TryImplicitConversion(ctx, &arg1, param);

    param = proto_next(ctx, param, proto);
    TryImplicitConversion(ctx, &arg2, param);

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg1->node, &expr->args);
    list_add_tail(&arg2->node, &expr->args);

    if (num_args == 3) {
        FunctionArrayLValueConversion(ctx, &arg3);

        struct QualType *size = GetSizeType(ctx);
        if (!IsAssignmentCompatible(ctx, arg3, size->base)) {
            struct Type *src = type_canonical(arg3->type->base);
            struct QualType *dst = type_desugar(ctx, size);

            if (IsPointerType(src)) {
                report_error(ctx->report, arg3->Loc,
                             "incompatible pointer to integer conversion passing '%T' to parameter of type '%T'",
                             arg3->type, dst);
                return false;
            }

            report_error(ctx->report, arg3->Loc, "passing '%T' to parameter of incompatible type '%T'", arg3->type,
                         dst);
            return false;
        }

        TryImplicitConversion(ctx, &arg3, size);
        list_add_tail(&arg3->node, &expr->args);
    }

    return true;
}

static bool CheckBuiltinBitreverseg(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 1))
        return false;

    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct Expr *decayed = arg;
    FunctionArrayLValueConversion(ctx, &decayed);

    struct Type *canon = type_canonical(decayed->type->base);
    if (!IsIntegralType(canon)) {
        report_error(ctx->report, decayed->Loc, "1st argument must be a scalar integer type (was '%T')", arg->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&decayed->node, &expr->args);

    expr->type = decayed->type;
    return true;
}

static bool CheckBuiltinBswapg(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 1))
        return false;

    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct Expr *decayed = arg;
    FunctionArrayLValueConversion(ctx, &decayed);

    struct Type *canon = type_canonical(decayed->type->base);
    if (!IsIntegralType(canon)) {
        report_error(ctx->report, decayed->Loc, "1st argument must be a scalar integer type (was '%T')", arg->type);
        return false;
    }

    size_t bits = type_bitsof(ctx, canon);
    if (IsBitIntType(canon) && bits != 8 && bits % 16 != 0) {
        report_error(ctx->report, decayed->Loc,
                     "_BitInt type '%T' (%zu bits) must be a multiple of 16 bits for byte swapping", decayed->type,
                     bits);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&decayed->node, &expr->args);

    expr->type = decayed->type;
    return true;
}

static bool CheckBuiltinCountZeroGeneric(struct ASTContext *ctx, struct CallExpr *expr)
{
    size_t num_args = list_count_nodes(&expr->args);
    if (!CheckArgCountRange(ctx, expr, 1, 2))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct Expr *decayed = arg1;
    struct QualType *decay = FunctionArrayConversion(ctx, &decayed);

    struct Type *canon = type_canonical(decay->base);
    if (!IsUnsignedIntegerOrEnumerationType(ctx, canon)) {
        report_error(ctx->report, decayed->Loc, "1st argument must be a scalar unsigned integer type (was '%T')",
                     arg1->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&decayed->node, &expr->args);

    if (num_args == 2) {
        struct QualType *decay = FunctionArrayConversion(ctx, &arg2);

        struct QualType *promoted = UsualUnaryConversions(ctx, decay);
        if (!IsBuiltinClass(promoted->base, Int)) {
            report_error(ctx->report, arg2->Loc, "2nd argument must be a scalar 'int' type (was '%T')", promoted);
            return false;
        }

        TryImplicitConversion(ctx, &arg2, GetIntType(ctx));
        list_add_tail(&arg2->node, &expr->args);
    }

    return true;
}

static bool IsSameElementwiseType(struct ASTContext *ctx, struct Type *LT, struct Type *RT)
{
    struct Type *canonLT = type_canonical(LT);
    struct Type *canonRT = type_canonical(RT);

    if (!IsVectorType(canonLT) || !IsVectorType(canonRT))
        return type_unqual_equals(ctx, canonLT, canonRT);

    auto VLT = container_of(canonLT, struct VectorType, type);
    auto VRT = container_of(canonRT, struct VectorType, type);
    return VLT->count == VRT->count && type_unqual_equals(ctx, VLT->elem->base, VRT->elem->base);
}

static bool CheckBuiltinElementwiseAbs(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 1))
        return false;

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    FunctionArrayLValueConversion(ctx, &arg);

    struct Type *canon = GetScalarType(arg->type->base);
    if (!IsFloatingType(canon) && !IsSignedIntegerOrEnumerationType(ctx, canon)) {
        report_error(ctx->report, arg->Loc,
                     "1st argument must be a scalar or vector of signed integer or floating-point types (was '%T')",
                     arg->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg->node, &expr->args);

    expr->type = arg->type;
    return true;
}

static bool CheckBuiltinElementwiseSaturate(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 2))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    FunctionArrayLValueConversion(ctx, &arg1);
    FunctionArrayLValueConversion(ctx, &arg2);

    struct Type *canon = GetScalarType(arg1->type->base);
    if (!IsIntegralType(canon)) {
        report_error(ctx->report, arg1->Loc, "1st argument must be a scalar or vector of integer types (was '%T')",
                     arg1->type);
        return false;
    }

    if (!IsSameElementwiseType(ctx, arg1->type->base, arg2->type->base)) {
        report_error(ctx->report, expr->Loc, "arguments are of different types ('%T' vs '%T')", arg1->type, arg2->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg1->node, &expr->args);
    list_add_tail(&arg2->node, &expr->args);

    expr->type = arg1->type;
    return true;
}

static bool CheckBuiltinElementwiseBitreverse(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 1))
        return false;

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    FunctionArrayLValueConversion(ctx, &arg);

    struct Type *canon = GetScalarType(arg->type->base);
    if (!IsIntegralType(canon)) {
        report_error(ctx->report, arg->Loc, "1st argument must be a scalar or vector of integer types (was '%T')",
                     arg->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg->node, &expr->args);

    expr->type = arg->type;
    return true;
}

static bool CheckBuiltinElementwiseClmul(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 2))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    FunctionArrayLValueConversion(ctx, &arg1);
    FunctionArrayLValueConversion(ctx, &arg2);

    struct Type *canon = GetScalarType(arg1->type->base);
    if (!IsIntegralType(canon)) {
        report_error(ctx->report, arg1->Loc, "1st argument must be a scalar or vector of integer types (was '%T')",
                     arg1->type);
        return false;
    }

    if (!IsSameElementwiseType(ctx, arg1->type->base, arg2->type->base)) {
        report_error(ctx->report, expr->Loc, "arguments are of different types ('%T' vs '%T')", arg1->type, arg2->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg1->node, &expr->args);
    list_add_tail(&arg2->node, &expr->args);

    expr->type = arg1->type;
    return true;
}

static bool CheckBuiltinElementwiseCountZero(struct ASTContext *ctx, struct CallExpr *expr)
{
    size_t num_args = list_count_nodes(&expr->args);
    if (!CheckArgCount(ctx, expr, num_args < 2 ? 1 : 2))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    FunctionArrayLValueConversion(ctx, &arg1);

    struct Type *canon = GetScalarType(arg1->type->base);
    if (!IsIntegralType(canon)) {
        report_error(ctx->report, arg1->Loc, "1st argument must be a scalar or vector of integer types (was '%T')",
                     arg1->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg1->node, &expr->args);

    if (num_args == 2) {
        FunctionArrayLValueConversion(ctx, &arg2);
        if (!IsSameElementwiseType(ctx, arg1->type->base, arg2->type->base)) {
            report_error(ctx->report, expr->Loc, "arguments are of different types ('%T' vs '%T')", arg1->type,
                         arg2->type);
            return false;
        }

        list_add_tail(&arg2->node, &expr->args);
    }

    expr->type = arg1->type;
    return true;
}

static bool CheckBuiltinElementwiseFma(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 3))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    FunctionArrayLValueConversion(ctx, &arg1);
    FunctionArrayLValueConversion(ctx, &arg2);
    FunctionArrayLValueConversion(ctx, &arg3);

    struct Type *canon = GetScalarType(arg1->type->base);
    if (!IsFloatingType(canon)) {
        report_error(ctx->report, arg1->Loc,
                     "1st argument must be a scalar or vector of floating-point types (was '%T')", arg1->type);
        return false;
    }

    if (!IsSameElementwiseType(ctx, arg1->type->base, arg2->type->base)) {
        report_error(ctx->report, expr->Loc, "arguments are of different types ('%T' vs '%T')", arg1->type, arg2->type);
        return false;
    }

    if (!IsSameElementwiseType(ctx, arg1->type->base, arg3->type->base)) {
        report_error(ctx->report, expr->Loc, "arguments are of different types ('%T' vs '%T')", arg1->type, arg3->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg1->node, &expr->args);
    list_add_tail(&arg2->node, &expr->args);
    list_add_tail(&arg3->node, &expr->args);

    expr->type = arg1->type;
    return true;
}

static bool CheckBuiltinElementwiseFunnelShift(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 3))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    FunctionArrayLValueConversion(ctx, &arg1);
    FunctionArrayLValueConversion(ctx, &arg2);
    FunctionArrayLValueConversion(ctx, &arg3);

    struct Type *canon = GetScalarType(arg1->type->base);
    if (!IsIntegralType(canon)) {
        report_error(ctx->report, arg1->Loc, "1st argument must be a scalar or vector of integer types (was '%T')",
                     arg1->type);
        return false;
    }

    if (!IsSameElementwiseType(ctx, arg1->type->base, arg2->type->base)) {
        report_error(ctx->report, expr->Loc, "arguments are of different types ('%T' vs '%T')", arg1->type, arg2->type);
        return false;
    }

    if (!IsSameElementwiseType(ctx, arg1->type->base, arg3->type->base)) {
        report_error(ctx->report, expr->Loc, "arguments are of different types ('%T' vs '%T')", arg1->type, arg3->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg1->node, &expr->args);
    list_add_tail(&arg2->node, &expr->args);
    list_add_tail(&arg3->node, &expr->args);

    expr->type = arg1->type;
    return true;
}

static bool CheckBuiltinElementwiseMinMax(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 2))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    FunctionArrayLValueConversion(ctx, &arg1);
    FunctionArrayLValueConversion(ctx, &arg2);

    struct Type *canon = type_canonical(arg1->type->base);
    if (!IsVectorType(canon) && !IsFloatingType(canon) && !IsIntegerType(canon) && !IsBitIntType(canon)) {
        report_error(ctx->report, arg1->Loc, "1st argument must be a vector, integer or floating-point type (was '%T')",
                     arg1->type);
        return false;
    }

    if (!IsSameElementwiseType(ctx, arg1->type->base, arg2->type->base)) {
        report_error(ctx->report, expr->Loc, "arguments are of different types ('%T' vs '%T')", arg1->type, arg2->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg1->node, &expr->args);
    list_add_tail(&arg2->node, &expr->args);

    expr->type = arg1->type;
    return true;
}

static bool CheckBuiltinElementwisePdep(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 2))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    FunctionArrayLValueConversion(ctx, &arg1);
    FunctionArrayLValueConversion(ctx, &arg2);

    struct Type *canon = GetScalarType(arg1->type->base);
    if (!IsIntegralType(canon)) {
        report_error(ctx->report, arg1->Loc, "1st argument must be a scalar or vector of integer types (was '%T')",
                     arg1->type);
        return false;
    }

    if (!IsSameElementwiseType(ctx, arg1->type->base, arg2->type->base)) {
        report_error(ctx->report, expr->Loc, "arguments are of different types ('%T' vs '%T')", arg1->type, arg2->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg1->node, &expr->args);
    list_add_tail(&arg2->node, &expr->args);

    expr->type = arg1->type;
    return true;
}

static bool CheckBuiltinElementwisePext(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 2))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    FunctionArrayLValueConversion(ctx, &arg1);
    FunctionArrayLValueConversion(ctx, &arg2);

    struct Type *canon = GetScalarType(arg1->type->base);
    if (!IsIntegralType(canon)) {
        report_error(ctx->report, arg1->Loc, "1st argument must be a scalar or vector of integer types (was '%T')",
                     arg1->type);
        return false;
    }

    if (!IsSameElementwiseType(ctx, arg1->type->base, arg2->type->base)) {
        report_error(ctx->report, expr->Loc, "arguments are of different types ('%T' vs '%T')", arg1->type, arg2->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg1->node, &expr->args);
    list_add_tail(&arg2->node, &expr->args);

    expr->type = arg1->type;
    return true;
}

static bool CheckBuiltinElementwisePopcount(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 1))
        return false;

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    FunctionArrayLValueConversion(ctx, &arg);

    struct Type *canon = GetScalarType(arg->type->base);
    if (!IsIntegralType(canon)) {
        report_error(ctx->report, arg->Loc, "1st argument must be a scalar or vector of integer types (was '%T')",
                     arg->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg->node, &expr->args);

    expr->type = arg->type;
    return true;
}

static bool CheckBuiltinFpclassify(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 6))
        return false;

    struct Expr *it, *next;
    list_for_each_entry_safe (it, next, &expr->args, node) {
        if (list_is_last(&it->node, &expr->args)) {
            struct Expr *decayed = it;
            FunctionArrayLValueConversion(ctx, &decayed);

            struct Type *canon = type_canonical(decayed->type->base);
            if (!IsFloatingType(canon)) {
                report_error(ctx->report, decayed->Loc,
                             "floating point classification requires argument of floating point type (passed in '%T')",
                             decayed->type);
                return false;
            }

            list_replace(&it->node, &decayed->node);
            continue;
        }

        struct Expr *decayed = it;
        FunctionArrayConversion(ctx, &decayed);

        if (!IsAssignmentCompatible(ctx, decayed, GetIntType(ctx)->base)) {
            struct Type *canon = type_canonical(decayed->type->base);
            if (IsPointerType(canon)) {
                report_error(ctx->report, it->Loc,
                             "incompatible pointer to integer conversion passing '%T' to parameter of type 'int'",
                             decayed->type);
                return false;
            }

            report_error(ctx->report, it->Loc, "passing '%T' to parameter of incompatible type 'int'", it->type);
            return false;
        }

        TryImplicitConversion(ctx, &decayed, GetIntType(ctx));
        list_replace(&it->node, &decayed->node);
    }

    return true;
}

static struct Expr *BuildBuiltinInvoke(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (list_empty(&expr->args)) {
        report_error(ctx->report, expr->Loc, "too few arguments to function call, expected at least 1, have 0");
        return CreateRecoveryExpr(ctx, expr->Loc);
    }

    auto callee = list_first_entry(&expr->args, struct Expr, node);
    list_del_init(&callee->node);

    return CreateCallExpr(ctx, expr->Loc, callee, &expr->args);
}

static bool CheckBuiltinIsAligned(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 2))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct QualType *operand = arg1->type;
    FunctionArrayLValueConversion(ctx, &arg1);
    FunctionArrayLValueConversion(ctx, &arg2);

    struct Type *canon = type_canonical(arg1->type->base);
    if (IsPointerType(canon)) {
        struct QualType *pointee = GetPointeeType(arg1->type->base);

        struct Type *canon = type_canonical(pointee->base);
        if (IsFunctionProtoType(canon)) {
            report_error(ctx->report, arg1->Loc, "operand of type '%T' where arithmetic or pointer type is required",
                         operand);
            return false;
        }
    } else if (!IsIntegerType(canon) && !IsBitIntType(canon)) {
        report_error(ctx->report, arg1->Loc, "operand of type '%T' where arithmetic or pointer type is required",
                     operand);
        return false;
    }

    canon = type_canonical(arg2->type->base);
    if (!IsIntegerType(canon) && !IsBitIntType(canon)) {
        report_error(ctx->report, arg2->Loc, "used type '%T' where integer is required", arg2->type);
        return false;
    }

    struct APValue *alignment = eval_expr(ctx, arg2);
    if (IsAPInt(alignment)) {
        auto ivalue = container_of(alignment, struct APInt, base);
        if (mps_sign(ivalue->value) <= 0) {
            report_error(ctx->report, arg2->Loc, "requested alignment must be 1 or greater");
            return false;
        }

        size_t bits = type_bitsof(ctx, canon);
        size_t width = max(bits, zu(ivalue->value.size));

        struct mps value = mps_signed(mps_extend(ivalue->value, width), false);
        struct mps one = mps_new(mpi_new(width, 1, 0), false);
        struct mps maximum = mps_shl_imm_u(one, bits - 1);

        if (mps_gt(value, maximum)) {
            report_error(ctx->report, arg2->Loc, "requested alignment must be %I or smaller", maximum);
            return false;
        }

        if (mps_sign(mps_and(value, mps_sub_imm_u(value, 1)))) {
            report_error(ctx->report, arg2->Loc, "requested alignment is not a power of 2");
            return false;
        }
    }

    TryImplicitConversion(ctx, &arg2, GetSizeType(ctx));

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg1->node, &expr->args);
    list_add_tail(&arg2->node, &expr->args);

    expr->type = GetBoolType(ctx);
    return true;
}

static bool CheckBuiltinLaunder(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 1))
        return false;

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    FunctionArrayLValueConversion(ctx, &arg);

    struct Type *canon = type_canonical(arg->type->base);
    if (!IsPointerType(canon)) {
        report_error(ctx->report, arg->Loc, "non-pointer argument to '__builtin_launder' is not allowed");
        return false;
    }

    struct QualType *pointee = GetPointeeType(arg->type->base);
    struct QualType *unqual = type_unqual(ctx, pointee);

    canon = type_canonical(unqual->base);
    if (IsVoidType(canon)) {
        report_error(ctx->report, arg->Loc, "void pointer argument to '__builtin_launder' is not allowed");
        return false;
    }

    if (IsFunctionProtoType(canon)) {
        report_error(ctx->report, arg->Loc, "function pointer argument to '__builtin_launder' is not allowed");
        return false;
    }

    if (!IsCompleteType(ctx, canon)) {
        report_error(ctx->report, arg->Loc, "incomplete type '%T' where a complete type is required", unqual);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg->node, &expr->args);

    expr->type = arg->type;
    return true;
}

static bool CheckBuiltinFloatClassification(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 1))
        return false;

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    FunctionArrayLValueConversion(ctx, &arg);

    struct Type *type = type_canonical(arg->type->base);
    if (!IsFloatingType(type)) {
        report_error(ctx->report, arg->Loc,
                     "floating point classification requires argument of floating point type (passed in '%T')",
                     arg->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg->node, &expr->args);
    return true;
}

static bool CheckBuiltinIsfpclass(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 2))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    FunctionArrayLValueConversion(ctx, &arg1);
    FunctionArrayLValueConversion(ctx, &arg2);

    struct Type *canonLT = GetScalarType(arg1->type->base);
    struct Type *canonRT = type_canonical(arg2->type->base);

    if (!IsFloatingType(canonLT)) {
        report_error(ctx->report, arg1->Loc,
                     "floating point classification requires argument of floating point type (passed in '%T')",
                     arg1->type);
        return false;
    }

    if (!IsIntegralType(canonRT)) {
        report_error(ctx->report, arg2->Loc, "argument to '__builtin_isfpclass' must be a constant integer");
        return false;
    }

    struct APValue *value = eval_expr(ctx, arg2);
    if (!IsAPInt(value)) {
        report_error(ctx->report, arg2->Loc, "argument to '__builtin_isfpclass' must be a constant integer");
        return false;
    }

    auto mask = container_of(value, struct APInt, base);
    if (mps_sign(mask->value) < 0 || mps_log2(mask->value) >= 10) {
        report_error(ctx->report, arg2->Loc, "argument value %I is outside the valid range [0, 1023]", mask->value);
        return false;
    }

    TryImplicitConversion(ctx, &arg2, GetIntType(ctx));

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg1->node, &expr->args);
    list_add_tail(&arg2->node, &expr->args);

    struct Type *canon = type_canonical(arg1->type->base);
    if (IsVectorType(canon)) {
        expr->type = GetSignedVectorType(ctx, arg1->type);
    }

    return true;
}

static bool CheckBuiltinFloatCompare(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 2))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    FunctionArrayLValueConversion(ctx, &arg1);
    FunctionArrayLValueConversion(ctx, &arg2);

    struct Type *LT = type_canonical(arg1->type->base);
    struct Type *RT = type_canonical(arg2->type->base);

    if (!IsFloatingType(LT) && !IsFloatingType(RT)) {
        report_error(ctx->report, expr->Loc, "ordered compare requires two args of floating point type ('%T' and '%T')",
                     arg1->type, arg2->type);
        return false;
    }

    if (!IsArithmeticType(LT) || !IsArithmeticType(RT)) {
        report_error(ctx->report, expr->Loc, "ordered compare requires two args of floating point type ('%T' and '%T')",
                     arg1->type, arg2->type);
        return false;
    }

    struct QualType *type = UsualArithmeticConversions(ctx, arg1->type, arg2->type);
    TryImplicitConversion(ctx, &arg1, type);
    TryImplicitConversion(ctx, &arg2, type);

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg1->node, &expr->args);
    list_add_tail(&arg2->node, &expr->args);

    return true;
}

static bool CheckBuiltinPopcountg(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 1))
        return false;

    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct Expr *decayed = arg;
    FunctionArrayConversion(ctx, &decayed);

    struct Type *canon = type_canonical(decayed->type->base);
    if (!IsUnsignedIntegerOrEnumerationType(ctx, canon)) {
        report_error(ctx->report, decayed->Loc, "1st argument must be a scalar unsigned integer type (was '%T')",
                     arg->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&decayed->node, &expr->args);

    return true;
}

static bool CheckBuiltinStdcRotate(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 2))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct Expr *value = arg1;
    FunctionArrayLValueConversion(ctx, &value);

    struct Expr *amount = arg2;
    FunctionArrayConversion(ctx, &amount);

    struct Type *canonLT = type_canonical(value->type->base);
    struct Type *canonRT = type_canonical(amount->type->base);

    if (!IsUnsignedIntegerOrEnumerationType(ctx, canonLT)) {
        report_error(ctx->report, value->Loc, "1st argument must be a scalar unsigned integer type (was '%T')",
                     arg1->type);
        return false;
    }

    if (!IsIntegralType(canonRT)) {
        report_error(ctx->report, amount->Loc, "2nd argument must be a scalar integer type (was '%T')", arg2->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&value->node, &expr->args);
    list_add_tail(&amount->node, &expr->args);

    expr->type = value->type;
    return true;
}

static bool CheckBuiltinStdcBitFloorCeil(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 1))
        return false;

    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct Expr *decayed = arg;
    FunctionArrayLValueConversion(ctx, &decayed);

    struct Type *canon = type_canonical(decayed->type->base);
    if (!IsUnsignedInteger(canon) || IsBoolType(canon)) {
        report_error(ctx->report, decayed->Loc, "1st argument must be a scalar unsigned integer type (was '%T')",
                     arg->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&decayed->node, &expr->args);

    expr->type = decayed->type;
    return true;
}

static bool CheckBuiltinStdcBitCount(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 1))
        return false;

    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct Expr *decayed = arg;
    FunctionArrayLValueConversion(ctx, &decayed);

    struct Type *canon = type_canonical(decayed->type->base);
    if (!IsUnsignedInteger(canon) || IsBoolType(canon)) {
        report_error(ctx->report, decayed->Loc, "1st argument must be a scalar unsigned integer type (was '%T')",
                     arg->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&decayed->node, &expr->args);

    expr->type = GetUIntType(ctx);
    return true;
}

static bool CheckBuiltinStdcHasSingleBit(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 1))
        return false;

    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct Expr *decayed = arg;
    FunctionArrayLValueConversion(ctx, &decayed);

    struct Type *canon = type_canonical(decayed->type->base);
    if (!IsUnsignedInteger(canon) || IsBoolType(canon)) {
        report_error(ctx->report, decayed->Loc, "1st argument must be a scalar unsigned integer type (was '%T')",
                     arg->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&decayed->node, &expr->args);

    expr->type = GetBoolType(ctx);
    return true;
}

static bool CheckBuiltinClassifyType(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 1))
        return false;

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    FunctionArrayLValueConversion(ctx, &arg);

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg->node, &expr->args);

    expr->type = GetIntType(ctx);
    return true;
}

static bool CheckBuiltinConstantP(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 1))
        return false;

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    FunctionArrayLValueConversion(ctx, &arg);

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg->node, &expr->args);

    expr->type = GetIntType(ctx);
    return true;
}

static bool CheckBuiltinComplex(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 2))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct Type *LT = type_canonical(arg1->type->base);
    if (!IsFloatingType(LT)) {
        report_error(ctx->report, arg1->Loc, "argument type '%T' is not a real floating point type", arg1->type);
        return false;
    }

    struct Type *RT = type_canonical(arg2->type->base);
    if (!IsFloatingType(RT)) {
        report_error(ctx->report, arg2->Loc, "argument type '%T' is not a real floating point type", arg2->type);
        return false;
    }

    if (!type_unqual_equals(ctx, LT, RT)) {
        report_error(ctx->report, arg1->Loc, "arguments are of different types ('%T' vs '%T')", arg1->type, arg2->type);
        return false;
    }

    FunctionArrayLValueConversion(ctx, &arg1);
    FunctionArrayLValueConversion(ctx, &arg2);

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg1->node, &expr->args);
    list_add_tail(&arg2->node, &expr->args);

    expr->type = CreateComplexType(ctx, arg1->type->base);
    return true;
}

static bool CheckBuiltinExpectWithProbability(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_last_entry(&expr->args, struct Expr, node);

    struct APValue *value = eval_expr(ctx, arg1);
    if (!IsAPFloat(value)) {
        report_error(
            ctx->report, arg1->Loc,
            "probability argument to __builtin_expect_with_probability must be constant floating-point expression");
        return false;
    }

    struct mps one = u64_to_mps(1);
    struct mpf minimum = f64_to_mpf(0.0, mpf_f64);
    struct mpf maximum = mps_to_mpf(one, mpf_f64);

    auto fvalue = container_of(value, struct APFloat, base);
    if (!mpf_oge(fvalue->value, minimum) || !mpf_ole(fvalue->value, maximum)) {
        report_error(ctx->report, arg1->Loc,
                     "probability argument to __builtin_expect_with_probability is outside the range [0.0, 1.0]");
        return false;
    }

    return true;
}

static bool CheckBuiltinObjectSize(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_last_entry(&expr->args, struct Expr, node);

    enum BuiltinFunctionClass builtin = expr_builtin_function(expr->callee);
    const char *name = (builtin == BI__builtin_object_size ? "__builtin_object_size" : "__builtin_dynamic_object_size");

    struct Type *canon = type_canonical(arg1->type->base);
    if (!IsIntegralType(canon)) {
        report_error(ctx->report, arg1->Loc, "argument to '%s' must be a constant integer", name);
        return false;
    }

    struct APValue *value = eval_expr(ctx, arg1);
    if (!IsAPInt(value)) {
        report_error(ctx->report, arg1->Loc, "argument to '%s' must be a constant integer", name);
        return false;
    }

    auto ivalue = container_of(value, struct APInt, base);
    if (mps_sign(ivalue->value) < 0 || mps_log2(ivalue->value) >= 2) {
        report_error(ctx->report, arg1->Loc, "argument value %I is outside the valid range [0, 3]", ivalue->value);
        return false;
    }

    return true;
}

static bool CheckCallArguments(struct ASTContext *ctx, struct CallExpr *expr)
{
    struct FunctionProtoType *type = call_function_type(expr);

    size_t num_args = list_count_nodes(&expr->args);
    size_t num_params = type->num_params;

    if (num_args < num_params) {
        report_error(ctx->report, expr->Loc,
                     type->is_vararg ? "too few arguments to function call, expected at least %zu, have %zu"
                                     : "too few arguments to function call, expected %zu, have %zu",
                     num_params, num_args);
        return false;
    }

    if (num_args > num_params && !type->is_vararg) {
        report_error(ctx->report, expr->Loc, "too many arguments to function call, expected %zu, have %zu", num_params,
                     num_args);
        return false;
    }

    size_t i = 0;
    struct QualType *param = nullptr;

    struct Expr *it, *next;
    list_for_each_entry_safe (it, next, &expr->args, node) {
        struct Expr *decayed = it;
        FunctionArrayConversion(ctx, &decayed);

        bool is_vaarg = (i++ >= num_params);
        if (!is_vaarg) {
            param = proto_next(ctx, param, type);
            if (IsExprDiscardsQualifiers(ctx, param->base, decayed->type->base)) {
                report_warning(ctx->report, decayed->Loc, "passing '%T' to parameter of type '%T' discards qualifiers",
                               it->type, param);
            }

            if (!IsAssignmentCompatible(ctx, decayed, param->base)) {
                report_incompatible_argument(ctx, it, param);
                return false;
            }

            TryImplicitConversion(ctx, &decayed, param);
        } else {
            struct QualType *promoted = UsualUnaryConversions(ctx, decayed->type);
            if (IsBuiltinClass(promoted->base, Float)) {
                promoted = GetDoubleType(ctx);
            }

            TryImplicitConversion(ctx, &decayed, promoted);
        }

        list_replace(&it->node, &decayed->node);
    }

    return true;
}

static bool CheckBuiltinCustomType(struct ASTContext *ctx, struct CallExpr *expr)
{
    enum BuiltinFunctionClass builtin = expr_builtin_function(expr->callee);
    switch (builtin) {
    case BI__builtin_add_overflow:
        return CheckBuiltinOverflow(ctx, expr);
    case BI__builtin_addressof:
        return CheckBuiltinAddressof(ctx, expr);
    case BI__builtin_align_down:
        return CheckBuiltinAlignDown(ctx, expr);
    case BI__builtin_align_up:
        return CheckBuiltinAlignUp(ctx, expr);
    case BI__arithmetic_fence:
        return CheckBuiltinArithmeticFence(ctx, expr);
    case BI__builtin_assume_aligned:
        return CheckBuiltinAssumeAligned(ctx, expr);
    case BI__builtin_bitreverseg:
        return CheckBuiltinBitreverseg(ctx, expr);
    case BI__builtin_bswapg:
        return CheckBuiltinBswapg(ctx, expr);
    case BI__builtin_classify_type:
        return CheckBuiltinClassifyType(ctx, expr);
    case BI__builtin_clzg:
    case BI__builtin_ctzg:
        return CheckBuiltinCountZeroGeneric(ctx, expr);
    case BI__builtin_complex:
        return CheckBuiltinComplex(ctx, expr);
    case BI__builtin_constant_p:
        return CheckBuiltinConstantP(ctx, expr);
    case BI__builtin_eh_return_data_regno:
        return CheckBuiltinEhReturnDataRegno(ctx, expr);
    case BI__builtin_elementwise_abs:
        return CheckBuiltinElementwiseAbs(ctx, expr);
    case BI__builtin_elementwise_add_sat:
    case BI__builtin_elementwise_sub_sat:
        return CheckBuiltinElementwiseSaturate(ctx, expr);
    case BI__builtin_elementwise_bitreverse:
        return CheckBuiltinElementwiseBitreverse(ctx, expr);
    case BI__builtin_elementwise_clmul:
        return CheckBuiltinElementwiseClmul(ctx, expr);
    case BI__builtin_elementwise_clzg:
    case BI__builtin_elementwise_ctzg:
        return CheckBuiltinElementwiseCountZero(ctx, expr);
    case BI__builtin_elementwise_fma:
        return CheckBuiltinElementwiseFma(ctx, expr);
    case BI__builtin_elementwise_fshl:
    case BI__builtin_elementwise_fshr:
        return CheckBuiltinElementwiseFunnelShift(ctx, expr);
    case BI__builtin_elementwise_max:
    case BI__builtin_elementwise_min:
        return CheckBuiltinElementwiseMinMax(ctx, expr);
    case BI__builtin_elementwise_pdep:
        return CheckBuiltinElementwisePdep(ctx, expr);
    case BI__builtin_elementwise_pext:
        return CheckBuiltinElementwisePext(ctx, expr);
    case BI__builtin_elementwise_popcount:
        return CheckBuiltinElementwisePopcount(ctx, expr);
    case BI__builtin_fpclassify:
        return CheckBuiltinFpclassify(ctx, expr);
    case BI__builtin_is_aligned:
        return CheckBuiltinIsAligned(ctx, expr);
    case BI__builtin_isfinite:
        return CheckBuiltinFloatClassification(ctx, expr);
    case BI__builtin_isfpclass:
        return CheckBuiltinIsfpclass(ctx, expr);
    case BI__builtin_isgreater:
    case BI__builtin_isgreaterequal:
        return CheckBuiltinFloatCompare(ctx, expr);
    case BI__builtin_isinf:
    case BI__builtin_isinf_sign:
        return CheckBuiltinFloatClassification(ctx, expr);
    case BI__builtin_isless:
    case BI__builtin_islessequal:
    case BI__builtin_islessgreater:
        return CheckBuiltinFloatCompare(ctx, expr);
    case BI__builtin_isnan:
    case BI__builtin_isnormal:
    case BI__builtin_issignaling:
    case BI__builtin_issubnormal:
        return CheckBuiltinFloatClassification(ctx, expr);
    case BI__builtin_isunordered:
        return CheckBuiltinFloatCompare(ctx, expr);
    case BI__builtin_iszero:
        return CheckBuiltinFloatClassification(ctx, expr);
    case BI__builtin_launder:
        return CheckBuiltinLaunder(ctx, expr);
    case BI__builtin_mul_overflow:
        return CheckBuiltinOverflow(ctx, expr);
    case BI__builtin_operator_delete:
        report_error(ctx->report, expr->Loc, "'__builtin_operator_delete' is only available in C++");
        return false;
    case BI__builtin_operator_new:
        report_error(ctx->report, expr->Loc, "'__builtin_operator_new' is only available in C++");
        return false;
    case BI__builtin_popcountg:
        return CheckBuiltinPopcountg(ctx, expr);
    case BI__builtin_signbit:
        return CheckBuiltinFloatClassification(ctx, expr);
    case BI__builtin_stdc_bit_ceil:
    case BI__builtin_stdc_bit_floor:
        return CheckBuiltinStdcBitFloorCeil(ctx, expr);
    case BI__builtin_stdc_bit_width:
    case BI__builtin_stdc_count_ones:
    case BI__builtin_stdc_count_zeros:
    case BI__builtin_stdc_first_leading_one:
    case BI__builtin_stdc_first_leading_zero:
    case BI__builtin_stdc_first_trailing_one:
    case BI__builtin_stdc_first_trailing_zero:
        return CheckBuiltinStdcBitCount(ctx, expr);
    case BI__builtin_stdc_has_single_bit:
        return CheckBuiltinStdcHasSingleBit(ctx, expr);
    case BI__builtin_stdc_leading_ones:
    case BI__builtin_stdc_leading_zeros:
    case BI__builtin_stdc_trailing_ones:
    case BI__builtin_stdc_trailing_zeros:
        return CheckBuiltinStdcBitCount(ctx, expr);
    case BI__builtin_stdc_rotate_left:
    case BI__builtin_stdc_rotate_right:
        return CheckBuiltinStdcRotate(ctx, expr);
    case BI__builtin_sub_overflow:
        return CheckBuiltinOverflow(ctx, expr);
    default:
        return CheckCallArguments(ctx, expr);
    }
}

static bool CheckBuiltinConstantArguments(struct ASTContext *ctx, struct CallExpr *expr)
{
    enum BuiltinFunctionClass builtin = expr_builtin_function(expr->callee);
    switch (builtin) {
    case BI__builtin_expect_with_probability:
        return CheckBuiltinExpectWithProbability(ctx, expr);
    case BI__builtin_object_size:
    case BI__builtin_dynamic_object_size:
        return CheckBuiltinObjectSize(ctx, expr);
    default:
        return true;
    }
}

struct Expr *CreateCallExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee, struct list_head *args)
{
    if (IsErrorType(callee->type->base))
        return CreateRecoveryExpr(ctx, Loc);

    struct Type *canon = type_canonical(callee->type->base);
    if (IsPointerType(canon)) {
        canon = type_canonical(GetPointeeType(callee->type->base)->base);
    }

    auto function = container_of(canon, struct FunctionProtoType, type);
    if (function->kind != FunctionProto) {
        report_error(ctx->report, callee->Loc, "called object type '%T' is not a function or function pointer",
                     callee->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CallExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, function->return_ty, CallExpr, false, false, false, false, false);
    new->callee = callee;
    list_cut_before(&new->args, args, args);

    enum BuiltinFunctionClass builtin = expr_builtin_function(callee);
    if (builtin == BI__builtin_invoke)
        return BuildBuiltinInvoke(ctx, new);

    if (!CheckBuiltinCustomType(ctx, new))
        return CreateRecoveryExpr(ctx, Loc);

    if (!CheckBuiltinConstantArguments(ctx, new))
        return CreateRecoveryExpr(ctx, Loc);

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
    if (SubExpr && IsErrorType(SubExpr->type->base))
        return CreateRecoveryExpr(ctx, Loc);

    const char *keyword = IsSizeof ? "sizeof" : "alignof";
    struct QualType *type = SubType ? SubType : SubExpr->type;

    struct Type *canon = type_canonical(type->base);
    if (IsVoidType(canon)) {
        report_warning(ctx->report, Loc, "invalid application of '%s' to a void type", keyword);
    } else if (IsFunctionProtoType(canon)) {
        report_warning(ctx->report, Loc, "invalid application of '%s' to a function type", keyword);
    } else if (!IsSizeof && IsIncompleteArrayType(canon)) {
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
    expr_init(&new->expr, Loc, GetSizeType(ctx), UnaryExprOrTypeTraitExpr, false, false, false, false, false);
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
    expr_init(&new->expr, Loc, GetSizeType(ctx), OffsetOfExpr, false, false, false, false, false);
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
    struct Type *canon = type_canonical(expr->type->base);
    if (!IsIntegralType(canon)) {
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

struct APValue *CreateAPVector(struct ASTContext *ctx, size_t count)
{
    struct APVector *new = arena_bump(&ctx->arena, struct_size(new, elems, count));
    InitAPValue(&new->base, APV_Vector);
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

    case APV_Vector: {
        auto vector = container_of(value, struct APVector, base);
        for (size_t i = 0; i < vector->count; i++) {
            if (!IsAPZero(vector->elems[i]))
                return false;
        }
        return true;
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

    case APV_Vector: {
        auto vector = container_of(value, struct APVector, base);
        for (size_t i = 0; i < vector->count; i++) {
            if (!IsAPConst(vector->elems[i]))
                return false;
        }
        return true;
    }

    default:
        return false;
    }
}

static struct APValue *APValue_Zero(struct ASTContext *ctx, struct Type *type)
{
    struct Type *canon = type_canonical(type);

    if (IsVectorType(canon)) {
        auto vector = container_of(canon, struct VectorType, type);
        struct APValue *value = CreateAPVector(ctx, vector->count);

        auto result = container_of(value, struct APVector, base);
        for (size_t i = 0; i < vector->count; i++) {
            result->elems[i] = APValue_Zero(ctx, vector->elem->base);
        }

        return value;
    }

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

    if (IsIntegralType(canon))
        return apint_u64(ctx, canon, 0);

    if (IsFloatingType(canon)) {
        struct mpf_type semantics = type_float_semantics(ctx, canon);
        return CreateAPFloat(ctx, f64_to_mpf(0.0, semantics));
    }

    if (IsArrayType(canon)) {
        auto array_ty = container_of(canon, struct ConstantArrayType, type);

        struct APValue *value = CreateAPArray(ctx, array_ty->size);
        auto array = container_of(value, struct APArray, base);

        for (size_t i = 0; i < array_ty->size; i++) {
            array->elems[i] = APValue_Zero(ctx, array_ty->elem->base);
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

static struct APValue *eval_init_record(struct ASTContext *ctx, struct InitListExpr *init)
{
    struct Type *canon = type_canonical(init->type->base);
    auto type = container_of(canon, struct RecordType, type);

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

    struct Type *canon = type_canonical(init->type->base);
    if (IsComplexIntegerType(canon)) {
        if (!IsAPInt(real) || !IsAPInt(imag))
            return CreateAPInvalid(ctx);

        auto a = container_of(real, struct APInt, base);
        auto b = container_of(imag, struct APInt, base);
        return CreateAPComplexInt(ctx, a->value, b->value);
    }

    if (IsComplexFloatingType(canon)) {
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
            type = GetPointeeType(type->base);
        } else {
            address = eval_lvalue_address(ctx, member->base);
        }

        if (!IsAPLValue(address))
            return CreateAPInvalid(ctx);

        struct Type *canon = type_canonical(type->base);
        if (!IsRecordType(canon))
            return CreateAPInvalid(ctx);

        auto record_ty = container_of(canon, struct RecordType, type);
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

        struct Type *canon = type_canonical(subscript->LHS->type->base);
        if (IsPointerType(canon)) {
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

static struct APValue *eval_scalar_unary(struct ASTContext *ctx, struct UnaryExpr *expr, struct APValue *value)
{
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

static struct APValue *eval_vector_unary(struct ASTContext *ctx, struct UnaryExpr *expr, struct APValue *value)
{
    auto src = container_of(value, struct APVector, base);

    struct APValue *result = CreateAPVector(ctx, src->count);
    auto dst = container_of(result, struct APVector, base);

    switch (expr->opcode) {
    case UE_Plus:
        for (size_t i = 0; i < src->count; i++) {
            dst->elems[i] = src->elems[i];
        }
        break;

    case UE_Minus:
        for (size_t i = 0; i < src->count; i++) {
            if (IsAPInt(src->elems[i])) {
                auto ival = container_of(src->elems[i], struct APInt, base);
                dst->elems[i] = CreateAPInt(ctx, mps_neg(ival->value));
            } else {
                auto fval = container_of(src->elems[i], struct APFloat, base);
                dst->elems[i] = CreateAPFloat(ctx, mpf_neg(fval->value));
            }
        }
        break;

    case UE_Not:
        for (size_t i = 0; i < src->count; i++) {
            auto ival = container_of(src->elems[i], struct APInt, base);
            dst->elems[i] = CreateAPInt(ctx, mps_not(ival->value));
        }
        break;

    case UE_LNot: {
        struct QualType *elem = GetElementType(ctx, expr->type);
        for (size_t i = 0; i < src->count; i++) {
            struct APValue *mask = apint_u64(ctx, elem->base, IsAPZero(src->elems[i]));
            auto ivalue = container_of(mask, struct APInt, base);
            dst->elems[i] = CreateAPInt(ctx, mps_neg(ivalue->value));
        }
        break;
    }

    default:
        return CreateAPInvalid(ctx);
    }

    return result;
}

static struct APValue *eval_unary_expr(struct ASTContext *ctx, struct UnaryExpr *expr)
{
    if (expr->opcode == UE_AddrOf)
        return eval_lvalue_address(ctx, expr->sub);

    struct APValue *value = eval_expr(ctx, expr->sub);
    if (IsAPVector(value))
        return eval_vector_unary(ctx, expr, value);

    return eval_scalar_unary(ctx, expr, value);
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

    struct QualType *pointee = GetPointeeType(expr->type->base);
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
                                                      struct APValue *LHS, struct APValue *RHS)
{
    auto real = container_of(IsAPFloat(LHS) ? LHS : RHS, struct APFloat, base);
    auto complex = container_of(!IsAPFloat(LHS) ? LHS : RHS, struct APComplexFloat, base);

    struct mpf a = real->value;
    struct mpf c = complex->real, d = complex->imag;

    switch (expr->opcode) {
    case BE_Add:
        return CreateAPComplexFloat(ctx, mpf_add(a, c), d);
    case BE_Sub:
        struct mpf real = IsAPFloat(LHS) ? mpf_sub(a, c) : mpf_sub(c, a);
        struct mpf imag = IsAPFloat(LHS) ? mpf_neg(d) : d;
        return CreateAPComplexFloat(ctx, real, imag);
    case BE_Mul:
        return CreateAPComplexFloat(ctx, mpf_mul(a, c), mpf_mul(a, d));
    case BE_Div:
        if (IsAPFloat(LHS)) {
            struct mpf zero = f64_to_mpf(0.0, mpf_typeof(a));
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

static struct APValue *eval_scalar_binary(struct ASTContext *ctx, struct BinaryExpr *expr, struct APValue *LHS,
                                          struct APValue *RHS)
{
    struct Type *canon = type_canonical(expr->type->base);
    struct QualType *type = IsVectorType(canon) ? GetElementType(ctx, expr->type) : expr->type;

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
            return apint_u64(ctx, type->base, mpf_olt(fLHS->value, fRHS->value));
        case BE_GT:
            return apint_u64(ctx, type->base, mpf_ogt(fLHS->value, fRHS->value));
        case BE_LE:
            return apint_u64(ctx, type->base, mpf_ole(fLHS->value, fRHS->value));
        case BE_GE:
            return apint_u64(ctx, type->base, mpf_oge(fLHS->value, fRHS->value));
        case BE_EQ:
            return apint_u64(ctx, type->base, mpf_oeq(fLHS->value, fRHS->value));
        case BE_NE:
            return apint_u64(ctx, type->base, mpf_une(fLHS->value, fRHS->value));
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
            if (!mps_sign(iRHS->value))
                return CreateAPInvalid(ctx);

            return CreateAPInt(ctx, mps_div(iLHS->value, iRHS->value));
        case BE_Rem:
            if (!mps_sign(iRHS->value))
                return CreateAPInvalid(ctx);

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
            return apint_u64(ctx, type->base, mps_lt(iLHS->value, iRHS->value));
        case BE_GT:
            return apint_u64(ctx, type->base, mps_gt(iLHS->value, iRHS->value));
        case BE_LE:
            return apint_u64(ctx, type->base, mps_le(iLHS->value, iRHS->value));
        case BE_GE:
            return apint_u64(ctx, type->base, mps_ge(iLHS->value, iRHS->value));
        case BE_EQ:
            return apint_u64(ctx, type->base, mps_eq(iLHS->value, iRHS->value));
        case BE_NE:
            return apint_u64(ctx, type->base, mps_ne(iLHS->value, iRHS->value));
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

static struct APValue *eval_vector_binary(struct ASTContext *ctx, struct BinaryExpr *expr, struct APValue *LHS,
                                          struct APValue *RHS)
{
    auto vLHS = container_of(LHS, struct APVector, base);
    auto vRHS = container_of(RHS, struct APVector, base);

    struct APValue *result = CreateAPVector(ctx, vLHS->count);
    auto dst = container_of(result, struct APVector, base);

    switch (expr->opcode) {
    case BE_Add:
        for (size_t i = 0; i < vLHS->count; i++) {
            if (IsAPInt(vLHS->elems[i])) {
                auto iLHS = container_of(vLHS->elems[i], struct APInt, base);
                auto iRHS = container_of(vRHS->elems[i], struct APInt, base);
                dst->elems[i] = CreateAPInt(ctx, mps_add(iLHS->value, iRHS->value));
            } else {
                auto fLHS = container_of(vLHS->elems[i], struct APFloat, base);
                auto fRHS = container_of(vRHS->elems[i], struct APFloat, base);
                dst->elems[i] = CreateAPFloat(ctx, mpf_add(fLHS->value, fRHS->value));
            }
        }
        break;

    case BE_Sub:
        for (size_t i = 0; i < vLHS->count; i++) {
            if (IsAPInt(vLHS->elems[i])) {
                auto iLHS = container_of(vLHS->elems[i], struct APInt, base);
                auto iRHS = container_of(vRHS->elems[i], struct APInt, base);
                dst->elems[i] = CreateAPInt(ctx, mps_sub(iLHS->value, iRHS->value));
            } else {
                auto fLHS = container_of(vLHS->elems[i], struct APFloat, base);
                auto fRHS = container_of(vRHS->elems[i], struct APFloat, base);
                dst->elems[i] = CreateAPFloat(ctx, mpf_sub(fLHS->value, fRHS->value));
            }
        }
        break;

    case BE_Mul:
        for (size_t i = 0; i < vLHS->count; i++) {
            if (IsAPInt(vLHS->elems[i])) {
                auto iLHS = container_of(vLHS->elems[i], struct APInt, base);
                auto iRHS = container_of(vRHS->elems[i], struct APInt, base);
                dst->elems[i] = CreateAPInt(ctx, mps_mul(iLHS->value, iRHS->value));
            } else {
                auto fLHS = container_of(vLHS->elems[i], struct APFloat, base);
                auto fRHS = container_of(vRHS->elems[i], struct APFloat, base);
                dst->elems[i] = CreateAPFloat(ctx, mpf_mul(fLHS->value, fRHS->value));
            }
        }
        break;

    case BE_Div:
        for (size_t i = 0; i < vLHS->count; i++) {
            if (IsAPZero(vRHS->elems[i]))
                return CreateAPInvalid(ctx);

            if (IsAPInt(vLHS->elems[i])) {
                auto iLHS = container_of(vLHS->elems[i], struct APInt, base);
                auto iRHS = container_of(vRHS->elems[i], struct APInt, base);
                dst->elems[i] = CreateAPInt(ctx, mps_div(iLHS->value, iRHS->value));
            } else {
                auto fLHS = container_of(vLHS->elems[i], struct APFloat, base);
                auto fRHS = container_of(vRHS->elems[i], struct APFloat, base);
                dst->elems[i] = CreateAPFloat(ctx, mpf_div(fLHS->value, fRHS->value));
            }
        }
        break;

    case BE_Rem:
        for (size_t i = 0; i < vLHS->count; i++) {
            if (IsAPZero(vRHS->elems[i]))
                return CreateAPInvalid(ctx);

            auto iLHS = container_of(vLHS->elems[i], struct APInt, base);
            auto iRHS = container_of(vRHS->elems[i], struct APInt, base);
            dst->elems[i] = CreateAPInt(ctx, mps_rem(iLHS->value, iRHS->value));
        }
        break;

    case BE_Shl:
        for (size_t i = 0; i < vLHS->count; i++) {
            auto iLHS = container_of(vLHS->elems[i], struct APInt, base);
            auto iRHS = container_of(vRHS->elems[i], struct APInt, base);

            if (mps_sign(iLHS->value) < 0)
                return CreateAPInvalid(ctx);

            if (mps_sign(iRHS->value) < 0 || mps_ge_imm_u(iRHS->value, iLHS->value.size))
                return CreateAPInvalid(ctx);

            dst->elems[i] = CreateAPInt(ctx, mps_shl(iLHS->value, iRHS->value));
        }
        break;

    case BE_Shr:
        for (size_t i = 0; i < vLHS->count; i++) {
            auto iLHS = container_of(vLHS->elems[i], struct APInt, base);
            auto iRHS = container_of(vRHS->elems[i], struct APInt, base);

            if (mps_sign(iRHS->value) < 0 || mps_ge_imm_u(iRHS->value, iLHS->value.size))
                return CreateAPInvalid(ctx);

            dst->elems[i] = CreateAPInt(ctx, mps_shr(iLHS->value, iRHS->value));
        }
        break;

    case BE_And:
        for (size_t i = 0; i < vLHS->count; i++) {
            auto iLHS = container_of(vLHS->elems[i], struct APInt, base);
            auto iRHS = container_of(vRHS->elems[i], struct APInt, base);
            dst->elems[i] = CreateAPInt(ctx, mps_and(iLHS->value, iRHS->value));
        }
        break;

    case BE_Xor:
        for (size_t i = 0; i < vLHS->count; i++) {
            auto iLHS = container_of(vLHS->elems[i], struct APInt, base);
            auto iRHS = container_of(vRHS->elems[i], struct APInt, base);
            dst->elems[i] = CreateAPInt(ctx, mps_xor(iLHS->value, iRHS->value));
        }
        break;

    case BE_Or:
        for (size_t i = 0; i < vLHS->count; i++) {
            auto iLHS = container_of(vLHS->elems[i], struct APInt, base);
            auto iRHS = container_of(vRHS->elems[i], struct APInt, base);
            dst->elems[i] = CreateAPInt(ctx, mps_or(iLHS->value, iRHS->value));
        }
        break;

    case BE_LT:
    case BE_GT:
    case BE_LE:
    case BE_GE:
    case BE_EQ:
    case BE_NE:
        for (size_t i = 0; i < vLHS->count; i++) {
            struct APValue *value = eval_scalar_binary(ctx, expr, vLHS->elems[i], vRHS->elems[i]);
            auto mask = container_of(value, struct APInt, base);
            dst->elems[i] = CreateAPInt(ctx, mps_neg(mask->value));
        }
        break;

    case BE_LAnd: {
        struct QualType *elem = GetElementType(ctx, expr->type);
        for (size_t i = 0; i < vLHS->count; i++) {
            bool value = !IsAPZero(vLHS->elems[i]) && !IsAPZero(vRHS->elems[i]);
            dst->elems[i] = apint_u64(ctx, elem->base, value);
        }
        break;
    }

    case BE_LOr: {
        struct QualType *elem = GetElementType(ctx, expr->type);
        for (size_t i = 0; i < vLHS->count; i++) {
            bool value = !IsAPZero(vLHS->elems[i]) || !IsAPZero(vRHS->elems[i]);
            dst->elems[i] = apint_u64(ctx, elem->base, value);
        }
        break;
    }

    default:
        unreachable();
    }

    return result;
}

static struct APValue *eval_binary_expr(struct ASTContext *ctx, struct BinaryExpr *expr)
{
    struct Type *canon = type_canonical(expr->type->base);
    if ((expr->opcode == BE_LAnd || expr->opcode == BE_LOr) && !IsVectorType(canon)) {
        struct APValue *LHS = eval_expr(ctx, expr->LHS);
        if (IsAPInvalid(LHS) || IsAPArray(LHS) || IsAPLValue(LHS))
            return CreateAPInvalid(ctx);

        bool iLHS = !IsAPZero(LHS);
        if (expr->opcode == BE_LOr ? iLHS : !iLHS)
            return apint_u64(ctx, expr->type->base, iLHS);

        struct APValue *RHS = eval_expr(ctx, expr->RHS);
        if (IsAPInvalid(RHS) || IsAPArray(RHS) || IsAPLValue(RHS))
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

    if (IsAPVector(LHS)) {
        if (expr->opcode == BE_Assign)
            return CreateAPInvalid(ctx);

        return eval_vector_binary(ctx, expr, LHS, RHS);
    }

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
        if (IsAPFloat(LHS) || IsAPFloat(RHS))
            return eval_complex_float_real_binary(ctx, expr, LHS, RHS);

        return eval_complex_float_binary(ctx, expr, LHS, RHS);
    }

    return eval_scalar_binary(ctx, expr, LHS, RHS);
}

static struct APValue *eval_conditional_expr(struct ASTContext *ctx, struct ConditionalExpr *expr)
{
    struct APValue *cond = eval_expr(ctx, expr->Cond);
    if (IsAPInvalid(cond) || IsAPLValue(cond) || IsAPVector(cond))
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

    struct Type *canon = type_canonical(expr->base->type->base);
    if (expr->IsArrow) {
        canon = type_canonical(GetPointeeType(expr->base->type->base)->base);
    }

    assert(IsRecordType(canon));

    auto record_ty = container_of(canon, struct RecordType, type);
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
    struct Type *canon = type_canonical(arg->type->base);

    switch (canon->kind) {
    case EnumType:
        return u64_to_mpi(1);

    case BuiltinType: {
        auto derived = container_of(canon, struct BuiltinType, type);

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

    case ComplexType:
        return u64_to_mpi(9);

    case RecordType: {
        auto derived = container_of(canon, struct RecordType, type);
        auto record = type_record_decl(derived);
        return u64_to_mpi(record->is_union ? 13 : 12);
    }

    case BitIntType:
        return u64_to_mpi(18);

    case ExtVectorType:
    case GNUVectorType:
        return u64_to_mpi(19);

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

    struct Type *canon = type_canonical(arg2->type->base);
    if (!IsPointerType(canon))
        return CreateAPInvalid(ctx);

    struct QualType *pointee = GetPointeeType(arg2->type->base);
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

    struct Type *canon = type_canonical(arg2->type->base);
    if (!IsPointerType(canon))
        return CreateAPInvalid(ctx);

    size_t alignment = type_alignof(ctx, GetPointeeType(arg2->type->base)->base);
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

    struct Type *canon = type_canonical(arg1->type->base);
    if (!IsIntegerType(canon) && !IsBitIntType(canon))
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

    struct Type *canon = type_canonical(arg1->type->base);
    if (!IsIntegerType(canon) && !IsBitIntType(canon))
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

    struct Type *canon = type_canonical(arg1->type->base);
    if (!IsIntegerType(canon) && !IsBitIntType(canon))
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

static struct APVector *eval_lanes(struct ASTContext *ctx, struct Expr *expr)
{
    struct APValue *value = eval_expr(ctx, expr);
    if (IsAPVector(value))
        return container_of(value, struct APVector, base);

    struct APValue *lanes = CreateAPVector(ctx, 1);
    auto vector = container_of(lanes, struct APVector, base);
    vector->elems[0] = value;

    return vector;
}

static struct APValue *lanes_value(struct Type *type, struct APVector *lanes)
{
    struct Type *canon = type_canonical(type);
    return IsVectorType(canon) ? &lanes->base : lanes->elems[0];
}

static struct APValue *eval_builtin_bitreverse(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APVector *value = eval_lanes(ctx, arg);
    struct Type *type = GetScalarType(expr->type->base);
    bool sign = IsSignedIntegerOrEnumerationType(ctx, type);

    struct APValue *lanes = CreateAPVector(ctx, value->count);
    auto result = container_of(lanes, struct APVector, base);

    for (size_t i = 0; i < value->count; i++) {
        if (!IsAPInt(value->elems[i]))
            return CreateAPInvalid(ctx);

        auto ival = container_of(value->elems[i], struct APInt, base);
        result->elems[i] = CreateAPInt(ctx, mps_new(mpi_bitrev(ival->value.mpi), sign));
    }

    return lanes_value(expr->type->base, result);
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

    struct APVector *value = eval_lanes(ctx, arg1);
    struct APVector *fallback = !list_is_singular(&expr->args) ? eval_lanes(ctx, arg2) : nullptr;
    struct Type *type = GetScalarType(expr->type->base);

    struct APValue *lanes = CreateAPVector(ctx, value->count);
    auto result = container_of(lanes, struct APVector, base);

    for (size_t i = 0; i < value->count; i++) {
        if (!IsAPInt(value->elems[i]) || (fallback && !IsAPInt(fallback->elems[i])))
            return CreateAPInvalid(ctx);

        auto ival = container_of(value->elems[i], struct APInt, base);
        if (mpi_usign(ival->value.mpi)) {
            result->elems[i] = apint_mpi(ctx, type, mpi_clz(ival->value.mpi));
            continue;
        }

        if (!fallback)
            return CreateAPInvalid(ctx);

        result->elems[i] = fallback->elems[i];
    }

    return lanes_value(expr->type->base, result);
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

    struct APVector *value = eval_lanes(ctx, arg1);
    struct APVector *fallback = !list_is_singular(&expr->args) ? eval_lanes(ctx, arg2) : nullptr;
    struct Type *type = GetScalarType(expr->type->base);

    struct APValue *lanes = CreateAPVector(ctx, value->count);
    auto result = container_of(lanes, struct APVector, base);

    for (size_t i = 0; i < value->count; i++) {
        if (!IsAPInt(value->elems[i]) || (fallback && !IsAPInt(fallback->elems[i])))
            return CreateAPInvalid(ctx);

        auto ival = container_of(value->elems[i], struct APInt, base);
        if (mpi_usign(ival->value.mpi)) {
            result->elems[i] = apint_mpi(ctx, type, mpi_ctz(ival->value.mpi));
            continue;
        }

        if (!fallback)
            return CreateAPInvalid(ctx);

        result->elems[i] = fallback->elems[i];
    }

    return lanes_value(expr->type->base, result);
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

    struct APVector *value = eval_lanes(ctx, arg);
    struct Type *type = GetScalarType(expr->type->base);

    struct APValue *lanes = CreateAPVector(ctx, value->count);
    auto result = container_of(lanes, struct APVector, base);

    for (size_t i = 0; i < value->count; i++) {
        if (IsAPInt(value->elems[i])) {
            auto ival = container_of(value->elems[i], struct APInt, base);
            result->elems[i] = CreateAPInt(ctx, mps_abs(ival->value));
            continue;
        }

        if (IsAPFloat(value->elems[i])) {
            auto fval = container_of(value->elems[i], struct APFloat, base);
            struct mpf_type semantics = type_float_semantics(ctx, type);
            result->elems[i] = CreateAPFloat(ctx, mpf_convert(mpf_abs(fval->value), semantics));
            continue;
        }

        return CreateAPInvalid(ctx);
    }

    return lanes_value(expr->type->base, result);
}

static struct APValue *eval_builtin_elementwise_add_sat(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APVector *LHS = eval_lanes(ctx, arg1);
    struct APVector *RHS = eval_lanes(ctx, arg2);

    struct APValue *lanes = CreateAPVector(ctx, LHS->count);
    auto result = container_of(lanes, struct APVector, base);

    for (size_t i = 0; i < LHS->count; i++) {
        if (!IsAPInt(LHS->elems[i]) || !IsAPInt(RHS->elems[i]))
            return CreateAPInvalid(ctx);

        auto iLHS = container_of(LHS->elems[i], struct APInt, base);
        auto iRHS = container_of(RHS->elems[i], struct APInt, base);
        result->elems[i] = CreateAPInt(ctx, mps_add_sat(iLHS->value, iRHS->value));
    }

    return lanes_value(expr->type->base, result);
}

static struct APValue *eval_builtin_elementwise_fma(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct APVector *a = eval_lanes(ctx, arg1);
    struct APVector *b = eval_lanes(ctx, arg2);
    struct APVector *c = eval_lanes(ctx, arg3);

    struct Type *type = GetScalarType(expr->type->base);
    struct mpf_type semantics = type_float_semantics(ctx, type);

    struct APValue *lanes = CreateAPVector(ctx, a->count);
    auto result = container_of(lanes, struct APVector, base);

    for (size_t i = 0; i < a->count; i++) {
        if (!IsAPFloat(a->elems[i]) || !IsAPFloat(b->elems[i]) || !IsAPFloat(c->elems[i]))
            return CreateAPInvalid(ctx);

        auto fval = container_of(a->elems[i], struct APFloat, base);
        auto fmul = container_of(b->elems[i], struct APFloat, base);
        auto fadd = container_of(c->elems[i], struct APFloat, base);

        struct mpf a = mpf_convert(fval->value, semantics);
        struct mpf b = mpf_convert(fmul->value, semantics);
        struct mpf c = mpf_convert(fadd->value, semantics);
        result->elems[i] = CreateAPFloat(ctx, mpf_fma(a, b, c));
    }

    return lanes_value(expr->type->base, result);
}

static struct APValue *eval_builtin_elementwise_sub_sat(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APVector *LHS = eval_lanes(ctx, arg1);
    struct APVector *RHS = eval_lanes(ctx, arg2);

    struct APValue *lanes = CreateAPVector(ctx, LHS->count);
    auto result = container_of(lanes, struct APVector, base);

    for (size_t i = 0; i < LHS->count; i++) {
        if (!IsAPInt(LHS->elems[i]) || !IsAPInt(RHS->elems[i]))
            return CreateAPInvalid(ctx);

        auto iLHS = container_of(LHS->elems[i], struct APInt, base);
        auto iRHS = container_of(RHS->elems[i], struct APInt, base);
        result->elems[i] = CreateAPInt(ctx, mps_sub_sat(iLHS->value, iRHS->value));
    }

    return lanes_value(expr->type->base, result);
}

static struct APValue *eval_builtin_elementwise_clmul(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APVector *LHS = eval_lanes(ctx, arg1);
    struct APVector *RHS = eval_lanes(ctx, arg2);
    struct Type *type = GetScalarType(expr->type->base);

    struct APValue *lanes = CreateAPVector(ctx, LHS->count);
    auto result = container_of(lanes, struct APVector, base);

    for (size_t i = 0; i < LHS->count; i++) {
        if (!IsAPInt(LHS->elems[i]) || !IsAPInt(RHS->elems[i]))
            return CreateAPInvalid(ctx);

        auto iLHS = container_of(LHS->elems[i], struct APInt, base);
        auto iRHS = container_of(RHS->elems[i], struct APInt, base);
        result->elems[i] = apint_mpi(ctx, type, mpi_clmul(iLHS->value.mpi, iRHS->value.mpi));
    }

    return lanes_value(expr->type->base, result);
}

static struct APValue *eval_builtin_elementwise_funnel_shift(struct ASTContext *ctx, struct CallExpr *expr, bool left)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct APVector *LHS = eval_lanes(ctx, arg1);
    struct APVector *RHS = eval_lanes(ctx, arg2);
    struct APVector *amount = eval_lanes(ctx, arg3);
    struct Type *type = GetScalarType(expr->type->base);

    struct APValue *lanes = CreateAPVector(ctx, LHS->count);
    auto result = container_of(lanes, struct APVector, base);

    for (size_t i = 0; i < LHS->count; i++) {
        if (!IsAPInt(LHS->elems[i]) || !IsAPInt(RHS->elems[i]) || !IsAPInt(amount->elems[i]))
            return CreateAPInvalid(ctx);

        auto iLHS = container_of(LHS->elems[i], struct APInt, base);
        auto iRHS = container_of(RHS->elems[i], struct APInt, base);
        auto iamount = container_of(amount->elems[i], struct APInt, base);

        struct mpi lhs = iLHS->value.mpi;
        struct mpi rhs = iRHS->value.mpi;
        struct mpi shift = iamount->value.mpi;
        result->elems[i] = apint_mpi(ctx, type, left ? mpi_fshl(lhs, rhs, shift) : mpi_fshr(lhs, rhs, shift));
    }

    return lanes_value(expr->type->base, result);
}

static struct APValue *eval_builtin_elementwise_pdep(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APVector *LHS = eval_lanes(ctx, arg1);
    struct APVector *RHS = eval_lanes(ctx, arg2);
    struct Type *type = GetScalarType(expr->type->base);

    struct APValue *lanes = CreateAPVector(ctx, LHS->count);
    auto result = container_of(lanes, struct APVector, base);

    for (size_t i = 0; i < LHS->count; i++) {
        if (!IsAPInt(LHS->elems[i]) || !IsAPInt(RHS->elems[i]))
            return CreateAPInvalid(ctx);

        auto iLHS = container_of(LHS->elems[i], struct APInt, base);
        auto iRHS = container_of(RHS->elems[i], struct APInt, base);
        result->elems[i] = apint_mpi(ctx, type, mpi_pdep(iLHS->value.mpi, iRHS->value.mpi));
    }

    return lanes_value(expr->type->base, result);
}

static struct APValue *eval_builtin_elementwise_pext(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APVector *LHS = eval_lanes(ctx, arg1);
    struct APVector *RHS = eval_lanes(ctx, arg2);
    struct Type *type = GetScalarType(expr->type->base);

    struct APValue *lanes = CreateAPVector(ctx, LHS->count);
    auto result = container_of(lanes, struct APVector, base);

    for (size_t i = 0; i < LHS->count; i++) {
        if (!IsAPInt(LHS->elems[i]) || !IsAPInt(RHS->elems[i]))
            return CreateAPInvalid(ctx);

        auto iLHS = container_of(LHS->elems[i], struct APInt, base);
        auto iRHS = container_of(RHS->elems[i], struct APInt, base);
        result->elems[i] = apint_mpi(ctx, type, mpi_pext(iLHS->value.mpi, iRHS->value.mpi));
    }

    return lanes_value(expr->type->base, result);
}

static struct APValue *eval_builtin_elementwise_max(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APVector *LHS = eval_lanes(ctx, arg1);
    struct APVector *RHS = eval_lanes(ctx, arg2);

    struct APValue *lanes = CreateAPVector(ctx, LHS->count);
    auto result = container_of(lanes, struct APVector, base);

    for (size_t i = 0; i < LHS->count; i++) {
        if (!IsAPInt(LHS->elems[i]) || !IsAPInt(RHS->elems[i]))
            return CreateAPInvalid(ctx);

        auto iLHS = container_of(LHS->elems[i], struct APInt, base);
        auto iRHS = container_of(RHS->elems[i], struct APInt, base);
        result->elems[i] = CreateAPInt(ctx, mps_max(iLHS->value, iRHS->value));
    }

    return lanes_value(expr->type->base, result);
}

static struct APValue *eval_builtin_elementwise_min(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APVector *LHS = eval_lanes(ctx, arg1);
    struct APVector *RHS = eval_lanes(ctx, arg2);

    struct APValue *lanes = CreateAPVector(ctx, LHS->count);
    auto result = container_of(lanes, struct APVector, base);

    for (size_t i = 0; i < LHS->count; i++) {
        if (!IsAPInt(LHS->elems[i]) || !IsAPInt(RHS->elems[i]))
            return CreateAPInvalid(ctx);

        auto iLHS = container_of(LHS->elems[i], struct APInt, base);
        auto iRHS = container_of(RHS->elems[i], struct APInt, base);
        result->elems[i] = CreateAPInt(ctx, mps_min(iLHS->value, iRHS->value));
    }

    return lanes_value(expr->type->base, result);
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

    struct APVector *value = eval_lanes(ctx, arg);
    struct Type *type = GetScalarType(expr->type->base);

    struct APValue *lanes = CreateAPVector(ctx, value->count);
    auto result = container_of(lanes, struct APVector, base);

    for (size_t i = 0; i < value->count; i++) {
        if (!IsAPInt(value->elems[i]))
            return CreateAPInvalid(ctx);

        auto ival = container_of(value->elems[i], struct APInt, base);
        result->elems[i] = apint_mpi(ctx, type, mpi_popcnt(ival->value.mpi));
    }

    return lanes_value(expr->type->base, result);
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
    if (builtin == BI_NONE)
        return CreateAPInvalid(ctx);

    switch (builtin) {
    case BI__builtin_abs:
    case BI__builtin_labs:
    case BI__builtin_llabs:
        return eval_builtin_abs(ctx, expr);

    case BI__builtin_addressof: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        return eval_lvalue_address(ctx, arg);
    }

    case BI__builtin_align_down:
        return eval_builtin_align_down(ctx, expr);

    case BI__builtin_align_up:
        return eval_builtin_align_up(ctx, expr);

    case BI__arithmetic_fence: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct APValue *value = eval_expr(ctx, arg);
        return IsAPVector(value) ? CreateAPInvalid(ctx) : value;
    }

    case BI__atomic_always_lock_free:
        return eval_builtin_atomic_always_lock_free(ctx, expr);

    case BI__atomic_is_lock_free:
        return eval_builtin_atomic_is_lock_free(ctx, expr);

    case BI__builtin_bcmp:
        return eval_builtin_memcmp(ctx, expr);

    case BI__builtin_bitreverse8:
    case BI__builtin_bitreverse16:
    case BI__builtin_bitreverse32:
    case BI__builtin_bitreverse64:
    case BI__builtin_bitreverseg:
        return eval_builtin_bitreverse(ctx, expr);

    case BI__builtin_bswap16:
    case BI__builtin_bswap32:
    case BI__builtin_bswap64:
    case BI__builtin_bswapg:
        return eval_builtin_bswap(ctx, expr);

    case BI__c11_atomic_is_lock_free:
        return eval_builtin_c11_atomic_is_lock_free(ctx, expr);

    case BI__builtin_char_memchr:
        return eval_builtin_memchr(ctx, expr);

    case BI__builtin_classify_type: {
        struct mpi value = eval_builtin_classify_type(ctx, expr);
        return apint_mpi(ctx, expr->type->base, value);
    }

    case BI__builtin_clrsb:
    case BI__builtin_clrsbl:
    case BI__builtin_clrsbll:
        return eval_builtin_clrsb(ctx, expr);

    case BI__builtin_clzs:
    case BI__builtin_clz:
    case BI__builtin_clzl:
    case BI__builtin_clzll:
    case BI__builtin_clzg:
        return eval_builtin_clz(ctx, expr);

    case BI__builtin_complex: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);

        struct APValue *real = eval_expr(ctx, arg1);
        struct APValue *imag = eval_expr(ctx, arg2);

        if (!IsAPFloat(real) || !IsAPFloat(imag))
            return CreateAPInvalid(ctx);

        auto a = container_of(real, struct APFloat, base);
        auto b = container_of(imag, struct APFloat, base);
        return CreateAPComplexFloat(ctx, a->value, b->value);
    }

    case BI__builtin_constant_p: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct Type *canon = type_canonical(arg->type->base);
        if (!IsScalarType(canon))
            return apint_u64(ctx, expr->type->base, 0);

        struct APValue *value = eval_expr(ctx, arg);
        return apint_u64(ctx, expr->type->base, IsAPConst(value) && !IsAPLValue(value));
    }

    case BI__builtin_copysignf:
    case BI__builtin_copysign:
    case BI__builtin_copysignl:
    case BI__builtin_copysignf16:
    case BI__builtin_copysignf128:
        return eval_builtin_copysign(ctx, expr);

    case BI__builtin_ctzs:
    case BI__builtin_ctz:
    case BI__builtin_ctzl:
    case BI__builtin_ctzll:
    case BI__builtin_ctzg:
        return eval_builtin_ctz(ctx, expr);

    case BI__builtin_dynamic_object_size:
        return eval_builtin_object_size(ctx, expr);

    case BI__builtin_eh_return_data_regno:
        return eval_builtin_eh_return_data_regno(ctx, expr);

    case BI__builtin_elementwise_abs:
        return eval_builtin_elementwise_abs(ctx, expr);

    case BI__builtin_elementwise_add_sat:
        return eval_builtin_elementwise_add_sat(ctx, expr);

    case BI__builtin_elementwise_bitreverse:
        return eval_builtin_bitreverse(ctx, expr);

    case BI__builtin_elementwise_clmul:
        return eval_builtin_elementwise_clmul(ctx, expr);

    case BI__builtin_elementwise_clzg:
        return eval_builtin_clz(ctx, expr);

    case BI__builtin_elementwise_ctzg:
        return eval_builtin_ctz(ctx, expr);

    case BI__builtin_elementwise_fma:
        return eval_builtin_elementwise_fma(ctx, expr);

    case BI__builtin_elementwise_fshl:
        return eval_builtin_elementwise_funnel_shift(ctx, expr, true);

    case BI__builtin_elementwise_fshr:
        return eval_builtin_elementwise_funnel_shift(ctx, expr, false);

    case BI__builtin_elementwise_max:
        return eval_builtin_elementwise_max(ctx, expr);

    case BI__builtin_elementwise_min:
        return eval_builtin_elementwise_min(ctx, expr);

    case BI__builtin_elementwise_pdep:
        return eval_builtin_elementwise_pdep(ctx, expr);

    case BI__builtin_elementwise_pext:
        return eval_builtin_elementwise_pext(ctx, expr);

    case BI__builtin_elementwise_popcount:
        return eval_builtin_popcount(ctx, expr);

    case BI__builtin_elementwise_sub_sat:
        return eval_builtin_elementwise_sub_sat(ctx, expr);

    case BI__builtin_expect:
    case BI__builtin_expect_with_probability: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        return eval_expr(ctx, arg);
    }

    case BI__builtin_fabsf:
    case BI__builtin_fabs:
    case BI__builtin_fabsl:
    case BI__builtin_fabsf16:
    case BI__builtin_fabsf128:
    case BIfabsf:
    case BIfabs:
    case BIfabsl:
        return eval_builtin_fabs(ctx, expr);

    case BI__builtin_ffs:
    case BI__builtin_ffsl:
    case BI__builtin_ffsll:
        return eval_builtin_ffs(ctx, expr);

    case BI__builtin_fmaxf:
    case BI__builtin_fmax:
    case BI__builtin_fmaxl:
    case BI__builtin_fmaxf16:
    case BI__builtin_fmaxf128:
        return eval_builtin_fmax(ctx, expr);

    case BI__builtin_fmaximum_numf:
    case BI__builtin_fmaximum_num:
    case BI__builtin_fmaximum_numl:
    case BI__builtin_fmaximum_numf16:
    case BI__builtin_fmaximum_numf128:
        return eval_builtin_fmaximum_num(ctx, expr);

    case BI__builtin_fminf:
    case BI__builtin_fmin:
    case BI__builtin_fminl:
    case BI__builtin_fminf16:
    case BI__builtin_fminf128:
        return eval_builtin_fmin(ctx, expr);

    case BI__builtin_fminimum_numf:
    case BI__builtin_fminimum_num:
    case BI__builtin_fminimum_numl:
    case BI__builtin_fminimum_numf16:
    case BI__builtin_fminimum_numf128:
        return eval_builtin_fminimum_num(ctx, expr);

    case BI__builtin_fpclassify:
        return eval_builtin_fpclassify(ctx, expr);

    case BI__builtin_huge_valf:
    case BI__builtin_huge_val:
    case BI__builtin_huge_vall:
    case BI__builtin_huge_valf16:
    case BI__builtin_huge_valf128:
    case BI__builtin_inff:
    case BI__builtin_inf:
    case BI__builtin_infl:
    case BI__builtin_inff16:
    case BI__builtin_inff128: {
        struct mpf_type semantics = type_float_semantics(ctx, expr->type->base);
        return CreateAPFloat(ctx, mpf_inf(false, semantics));
    }

    case BI__builtin_is_aligned:
        return eval_builtin_is_aligned(ctx, expr);

    case BI__builtin_isfinite:
        return eval_builtin_isfinite(ctx, expr);

    case BI__builtin_isfpclass:
        return eval_builtin_isfpclass(ctx, expr);

    case BI__builtin_isgreater:
        return eval_builtin_isgreater(ctx, expr);

    case BI__builtin_isgreaterequal:
        return eval_builtin_isgreaterequal(ctx, expr);

    case BI__builtin_isless:
        return eval_builtin_isless(ctx, expr);

    case BI__builtin_islessequal:
        return eval_builtin_islessequal(ctx, expr);

    case BI__builtin_islessgreater:
        return eval_builtin_islessgreater(ctx, expr);

    case BI__builtin_isunordered:
        return eval_builtin_isunordered(ctx, expr);

    case BI__builtin_isinf:
        return eval_builtin_isinf(ctx, expr);

    case BI__builtin_isinf_sign:
        return eval_builtin_isinf_sign(ctx, expr);

    case BI__builtin_isnan:
        return eval_builtin_isnan(ctx, expr);

    case BI__builtin_isnormal:
        return eval_builtin_isnormal(ctx, expr);

    case BI__builtin_issignaling:
        return eval_builtin_issignaling(ctx, expr);

    case BI__builtin_issubnormal:
        return eval_builtin_issubnormal(ctx, expr);

    case BI__builtin_iszero:
        return eval_builtin_iszero(ctx, expr);

    case BI__builtin_launder: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        return eval_expr(ctx, arg);
    }

    case BI__builtin_memchr:
    case BImemchr:
        return eval_builtin_memchr(ctx, expr);

    case BI__builtin_memcmp:
    case BImemcmp:
        return eval_builtin_memcmp(ctx, expr);

    case BI__builtin_memcpy:
    case BImemcpy:
        return eval_builtin_memcpy(ctx, expr);

    case BI__builtin_memmove:
    case BImemmove:
        return eval_builtin_memmove(ctx, expr);

    case BI__builtin_wmemcpy:
    case BIwmemcpy:
        return eval_builtin_wmemcpy(ctx, expr);

    case BI__builtin_wmemmove:
    case BIwmemmove:
        return eval_builtin_wmemmove(ctx, expr);

    case BI__builtin_nanf:
    case BI__builtin_nan:
    case BI__builtin_nanl:
    case BI__builtin_nanf16:
    case BI__builtin_nanf128:
        return eval_builtin_nan(ctx, expr, false);

    case BI__builtin_nansf:
    case BI__builtin_nans:
    case BI__builtin_nansl:
    case BI__builtin_nansf16:
    case BI__builtin_nansf128:
        return eval_builtin_nan(ctx, expr, true);

    case BI__builtin_object_size:
        return eval_builtin_object_size(ctx, expr);

    case BI__builtin_parity:
    case BI__builtin_parityl:
    case BI__builtin_parityll:
        return eval_builtin_parity(ctx, expr);

    case BI__builtin_popcount:
    case BI__builtin_popcountl:
    case BI__builtin_popcountll:
    case BI__builtin_popcountg:
        return eval_builtin_popcount(ctx, expr);

    case BI__builtin_rotateleft8:
    case BI__builtin_rotateleft16:
    case BI__builtin_rotateleft32:
    case BI__builtin_rotateleft64:
    case BI__builtin_stdc_rotate_left:
        return eval_builtin_rotate_left(ctx, expr);

    case BI__builtin_rotateright8:
    case BI__builtin_rotateright16:
    case BI__builtin_rotateright32:
    case BI__builtin_rotateright64:
    case BI__builtin_stdc_rotate_right:
        return eval_builtin_rotate_right(ctx, expr);

    case BI__builtin_signbitf:
    case BI__builtin_signbit:
    case BI__builtin_signbitl:
        return eval_builtin_signbit(ctx, expr);

    case BI__builtin_stdc_bit_ceil:
    case BIstdc_bit_ceil_uc:
    case BIstdc_bit_ceil_us:
    case BIstdc_bit_ceil_ui:
    case BIstdc_bit_ceil_ul:
    case BIstdc_bit_ceil_ull:
        return eval_builtin_stdc_bit_ceil(ctx, expr);

    case BI__builtin_stdc_bit_floor:
    case BIstdc_bit_floor_uc:
    case BIstdc_bit_floor_us:
    case BIstdc_bit_floor_ui:
    case BIstdc_bit_floor_ul:
    case BIstdc_bit_floor_ull:
        return eval_builtin_stdc_bit_floor(ctx, expr);

    case BI__builtin_stdc_bit_width:
    case BIstdc_bit_width_uc:
    case BIstdc_bit_width_us:
    case BIstdc_bit_width_ui:
    case BIstdc_bit_width_ul:
    case BIstdc_bit_width_ull:
        return eval_builtin_stdc_bit_width(ctx, expr);

    case BI__builtin_stdc_count_ones:
    case BIstdc_count_ones_uc:
    case BIstdc_count_ones_us:
    case BIstdc_count_ones_ui:
    case BIstdc_count_ones_ul:
    case BIstdc_count_ones_ull:
        return eval_builtin_stdc_count_ones(ctx, expr);

    case BI__builtin_stdc_count_zeros:
    case BIstdc_count_zeros_uc:
    case BIstdc_count_zeros_us:
    case BIstdc_count_zeros_ui:
    case BIstdc_count_zeros_ul:
    case BIstdc_count_zeros_ull:
        return eval_builtin_stdc_count_zeros(ctx, expr);

    case BI__builtin_stdc_first_leading_one:
    case BIstdc_first_leading_one_uc:
    case BIstdc_first_leading_one_us:
    case BIstdc_first_leading_one_ui:
    case BIstdc_first_leading_one_ul:
    case BIstdc_first_leading_one_ull:
        return eval_builtin_stdc_first_leading_one(ctx, expr);

    case BI__builtin_stdc_first_leading_zero:
    case BIstdc_first_leading_zero_uc:
    case BIstdc_first_leading_zero_us:
    case BIstdc_first_leading_zero_ui:
    case BIstdc_first_leading_zero_ul:
    case BIstdc_first_leading_zero_ull:
        return eval_builtin_stdc_first_leading_zero(ctx, expr);

    case BI__builtin_stdc_first_trailing_one:
    case BIstdc_first_trailing_one_uc:
    case BIstdc_first_trailing_one_us:
    case BIstdc_first_trailing_one_ui:
    case BIstdc_first_trailing_one_ul:
    case BIstdc_first_trailing_one_ull:
        return eval_builtin_stdc_first_trailing_one(ctx, expr);

    case BI__builtin_stdc_first_trailing_zero:
    case BIstdc_first_trailing_zero_uc:
    case BIstdc_first_trailing_zero_us:
    case BIstdc_first_trailing_zero_ui:
    case BIstdc_first_trailing_zero_ul:
    case BIstdc_first_trailing_zero_ull:
        return eval_builtin_stdc_first_trailing_zero(ctx, expr);

    case BI__builtin_stdc_has_single_bit:
    case BIstdc_has_single_bit_uc:
    case BIstdc_has_single_bit_us:
    case BIstdc_has_single_bit_ui:
    case BIstdc_has_single_bit_ul:
    case BIstdc_has_single_bit_ull:
        return eval_builtin_stdc_has_single_bit(ctx, expr);

    case BI__builtin_stdc_leading_ones:
    case BIstdc_leading_ones_uc:
    case BIstdc_leading_ones_us:
    case BIstdc_leading_ones_ui:
    case BIstdc_leading_ones_ul:
    case BIstdc_leading_ones_ull:
        return eval_builtin_stdc_leading_ones(ctx, expr);

    case BI__builtin_stdc_leading_zeros:
    case BIstdc_leading_zeros_uc:
    case BIstdc_leading_zeros_us:
    case BIstdc_leading_zeros_ui:
    case BIstdc_leading_zeros_ul:
    case BIstdc_leading_zeros_ull:
        return eval_builtin_stdc_leading_zeros(ctx, expr);

    case BI__builtin_stdc_trailing_ones:
    case BIstdc_trailing_ones_uc:
    case BIstdc_trailing_ones_us:
    case BIstdc_trailing_ones_ui:
    case BIstdc_trailing_ones_ul:
    case BIstdc_trailing_ones_ull:
        return eval_builtin_stdc_trailing_ones(ctx, expr);

    case BI__builtin_stdc_trailing_zeros:
    case BIstdc_trailing_zeros_uc:
    case BIstdc_trailing_zeros_us:
    case BIstdc_trailing_zeros_ui:
    case BIstdc_trailing_zeros_ul:
    case BIstdc_trailing_zeros_ull:
        return eval_builtin_stdc_trailing_zeros(ctx, expr);

    case BI__builtin_strchr:
    case BIstrchr:
        return eval_builtin_strchr(ctx, expr);

    case BI__builtin_strcmp:
    case BIstrcmp:
        return eval_builtin_strcmp(ctx, expr);

    case BI__builtin_strlen:
    case BIstrlen:
        return eval_builtin_strlen(ctx, expr);

    case BI__builtin_strncmp:
    case BIstrncmp:
        return eval_builtin_strncmp(ctx, expr);

    case BI__builtin_wcschr:
    case BIwcschr:
        return eval_builtin_wcschr(ctx, expr);

    case BI__builtin_wcscmp:
    case BIwcscmp:
        return eval_builtin_wcscmp(ctx, expr);

    case BI__builtin_wcslen:
    case BIwcslen:
        return eval_builtin_wcslen(ctx, expr);

    case BI__builtin_wcsncmp:
    case BIwcsncmp:
        return eval_builtin_wcsncmp(ctx, expr);

    case BI__builtin_wmemchr:
    case BIwmemchr:
        return eval_builtin_wmemchr(ctx, expr);

    case BI__builtin_wmemcmp:
    case BIwmemcmp:
        return eval_builtin_wmemcmp(ctx, expr);

    default:
        return CreateAPInvalid(ctx);
    }
}

static struct APValue *eval_vector_bitcast(struct ASTContext *ctx, struct CastExpr *expr, struct APValue *value)
{
    if (IsAPInvalid(value))
        return value;

    struct Type *src = type_canonical(expr->sub->type->base);
    struct Type *dst = type_canonical(expr->type->base);

    size_t src_count = 1;
    size_t dst_count = container_of(dst, struct VectorType, type)->count;

    struct APValue **input = &value;
    if (IsAPVector(value)) {
        auto vector = container_of(value, struct APVector, base);
        input = vector->elems;
        src_count = vector->count;
        src = type_canonical(GetElementType(ctx, expr->sub->type)->base);
    }

    dst = type_canonical(GetElementType(ctx, expr->type)->base);
    if (IsBitIntType(dst))
        return CreateAPInvalid(ctx);

    size_t src_size = type_sizeof(ctx, src);
    size_t src_bits = type_bitsof(ctx, src);

    size_t dst_size = type_sizeof(ctx, dst);
    size_t dst_bits = type_bitsof(ctx, dst);

    if (src_bits != src_size * 8 || dst_bits != dst_size * 8)
        return CreateAPInvalid(ctx);

    unsigned char *bytes = arena_bump(&ctx->arena, src_count * src_size);
    for (size_t i = 0; i < src_count; i++) {
        if (IsAPInt(input[i])) {
            auto integer = container_of(input[i], struct APInt, base);
            mpi_memcpy(bytes + i * src_size, integer->value.mpi);
        } else {
            auto floating = container_of(input[i], struct APFloat, base);
            mpf_memcpy(bytes + i * src_size, floating->value);
        }
    }

    struct APValue *result = CreateAPVector(ctx, dst_count);
    auto output = container_of(result, struct APVector, base);

    for (size_t i = 0; i < output->count; i++) {
        u64 words[2] = {};
        memcpy(words, bytes + i * dst_size, dst_size);

        struct mpi bits = mpi_new(dst_bits, words[0], words[1]);
        if (IsIntegerType(dst)) {
            bool sign = IsSignedIntegerOrEnumerationType(ctx, dst);
            output->elems[i] = CreateAPInt(ctx, mps_new(bits, sign));
        } else {
            struct mpf_type type = type_float_semantics(ctx, dst);
            output->elems[i] = CreateAPFloat(ctx, mpi_to_mpf(bits, type));
        }
    }

    return result;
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

    case CE_BitCast: {
        struct Type *dst = type_canonical(expr->type->base);
        if (IsVectorType(dst))
            return eval_vector_bitcast(ctx, expr, value);

        struct Type *src = type_canonical(sub->type->base);
        if (IsVectorType(src))
            return CreateAPInvalid(ctx);

        if (IsAPLValue(value) || IsAPArray(value) || IsAPString(value) || IsAPWideString(value))
            return value;
    }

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
        if (IsAPInt(value)) {
            auto ival = container_of(value, struct APInt, base);
            return apint_u64(ctx, expr->type->base, mps_sign(ival->value));
        }

        if (IsAPVector(value)) {
            auto src = container_of(value, struct APVector, base);
            struct APValue *result = CreateAPVector(ctx, src->count);

            auto dst = container_of(result, struct APVector, base);
            struct QualType *elem = GetElementType(ctx, expr->type);

            for (size_t i = 0; i < src->count; i++) {
                dst->elems[i] = apint_u64(ctx, elem->base, !IsAPZero(src->elems[i]));
            }

            return result;
        }

        return CreateAPInvalid(ctx);
    }

    case CE_BooleanToSignedIntegral: {
        if (!IsAPInt(value))
            return CreateAPInvalid(ctx);

        auto ival = container_of(value, struct APInt, base);
        struct mps mask = apint_cast(ctx, ival->value, expr->type->base);
        return CreateAPInt(ctx, mps_neg(mask));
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
        struct Type *canon = type_canonical(expr->type->base);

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

    case CE_VectorSplat: {
        if (IsAPInvalid(value))
            return CreateAPInvalid(ctx);

        struct Type *canon = type_canonical(expr->type->base);
        auto type = container_of(canon, struct VectorType, type);

        struct APValue *result = CreateAPVector(ctx, type->count);
        auto vector = container_of(result, struct APVector, base);

        for (size_t i = 0; i < type->count; i++) {
            vector->elems[i] = value;
        }

        return result;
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
        struct Type *canon = type_canonical(type->base);

        if (it->field) {
            assert(IsRecordType(canon));
            auto record_ty = container_of(canon, struct RecordType, type);
            struct RecordDecl *record = type_record_decl(record_ty);

            offset += record_offset(ctx, record, &it->field->vdecl);
            type = it->field->type;
            continue;
        }

        if (it->index) {
            assert(IsArrayType(canon));
            auto array = container_of(canon, struct IncompleteArrayType, type);

            struct APValue *value = eval_expr(ctx, it->index);
            if (!IsAPInt(value))
                return CreateAPLValue(ctx, nullptr, 0);

            auto ival = container_of(value, struct APInt, base);
            offset += mps_to_s64(ival->value) * type_sizeof(ctx, array->elem->base);
            type = array->elem;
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

        struct Type *canon = type_canonical(derived->type->base);
        if (IsComplexType(canon))
            return eval_init_complex(ctx, derived);

        if (IsRecordType(canon))
            return eval_init_record(ctx, derived);

        if (IsConstantArrayType(canon)) {
            auto first = list_first_entry_or_null(&derived->inits, struct Expr, node);
            if (first && IsStringLiteralInit(ctx, first, derived->type->base))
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

        if (IsVectorType(canon)) {
            if (!list_empty(&derived->inits)) {
                auto first = list_first_entry(&derived->inits, struct Expr, node);
                struct Type *canon = type_canonical(first->type->base);

                if (IsVectorType(canon))
                    return eval_expr(ctx, first);
            }

            struct APValue *value = APValue_Zero(ctx, canon);
            auto vector = container_of(value, struct APVector, base);

            size_t index = 0;

            struct Expr *it;
            list_for_each_entry (it, &derived->inits, node) {
                struct APValue *elem = eval_expr(ctx, it);
                if (IsAPInvalid(elem))
                    return elem;

                vector->elems[index++] = elem;
            }

            return value;
        }

        unreachable();
    }

    case CompoundLiteralExpr: {
        auto derived = container_of(expr, struct CompoundLiteralExpr, expr);
        return eval_expr(ctx, &derived->init->expr);
    }

    case ArraySubscriptExpr: {
        auto derived = container_of(expr, struct ArraySubscriptExpr, expr);
        struct Type *canon = type_canonical(derived->LHS->type->base);
        if (!IsVectorType(canon) || !IsGLValueExpr(derived->LHS))
            return CreateAPInvalid(ctx);

        struct APValue *value = eval_expr(ctx, derived->LHS);
        struct APValue *index = eval_expr(ctx, derived->RHS);
        if (IsAPInvalid(value) || IsAPInvalid(index))
            return CreateAPInvalid(ctx);

        auto vector = container_of(value, struct APVector, base);
        auto integer = container_of(index, struct APInt, base);
        if (mps_sign(integer->value) < 0 || mps_ge_imm_u(integer->value, vector->count))
            return CreateAPInvalid(ctx);

        return vector->elems[mps_to_u64(integer->value)];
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
