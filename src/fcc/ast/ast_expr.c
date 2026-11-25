#include "ast_expr.h"

#include "ast_type.h"

#include "linux/ilog2.h"
#include "linux/minmax.h"
#include "linux/overflow.h"

#include <assert.h>
#include <ctype.h>
#include <string.h>

static int octval(int c)
{
    if ('0' <= c && c <= '7')
        return c - '0';

    return -1;
}

static int hexval(int c)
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

static void exprs_format(FFILE *ctx, struct list_head *exprs)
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

    case ConvertVectorExpr: {
        auto derived = container_of(expr, struct ConvertVectorExpr, expr);
        fcc_putf(ctx, "__builtin_convertvector(%E, %T)", derived->sub, derived->type);
        break;
    }

    case ShuffleVectorExpr: {
        auto derived = container_of(expr, struct ShuffleVectorExpr, expr);
        fcc_putf(ctx, "__builtin_shufflevector(%E, %E", derived->LHS, derived->RHS);

        for (u32 i = 0; i < derived->count; i++) {
            fcc_putf(ctx, ", %d", derived->indices[i]);
        }

        fcc_putc(ctx, ')');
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
    case ConvertVectorExpr:
        return sizeof(struct ConvertVectorExpr);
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
    case ShuffleVectorExpr: {
        auto derived = container_of(expr, struct ShuffleVectorExpr, expr);
        return struct_size(derived, indices, derived->count);
    }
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
    struct ExprConstant *constant = expr_evaluate(ctx, expr);
    return IsZeroConstant(constant);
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
    struct ExprConstant *constant = expr_evaluate(ctx, expr);
    if (!IsLValueConstant(constant))
        return 0;

    auto lvalue = container_of(constant, struct LValueConstant, constant);
    struct QualType *base = lvalue->expr ? lvalue->expr->type : lvalue->decl->type;

    struct Type *type = type_canonical(base->base);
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

    case ConvertVectorExpr: {
        auto derived = container_of(expr, struct ConvertVectorExpr, expr);
        return expr_has_side_effects(ctx, derived->sub);
    }

    case ShuffleVectorExpr: {
        auto derived = container_of(expr, struct ShuffleVectorExpr, expr);
        return expr_has_side_effects(ctx, derived->LHS) || expr_has_side_effects(ctx, derived->RHS);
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
        struct ExprConstant *constant = expr_evaluate(ctx, expr);
        return IsIntegerConstant(constant) && IsZeroConstant(constant);
    }

    expr = expr_unsugar(expr);
    if (expr->kind == CStyleCastExpr) {
        auto cast = container_of(expr, struct CastExpr, expr);

        struct Type *canon = type_canonical(expr->type->base);
        if (!IsPointerType(canon))
            return false;

        // 6.3.2.3p3: an integer constant expression with the value 0 cast to type void *.
        struct QualType *pointee = GetPointeeType(expr->type->base);
        pointee = type_desugar(ctx, pointee);

        if (!IsVoidType(pointee->base) || pointee->quals)
            return false;

        struct Type *sub = type_canonical(cast->sub->type->base);
        if (!IsIntegralType(sub))
            return false;

        return IsNullPointerConstant(ctx, cast->sub);
    }

    return false;
}

static bool IsCompatiblePointerTypes(struct ASTContext *ctx, struct Type *a, struct Type *b)
{
    struct QualType *pointeeA = GetPointeeType(a);
    struct QualType *pointeeB = GetPointeeType(b);

    pointeeA = type_desugar(ctx, pointeeA);
    pointeeB = type_desugar(ctx, pointeeB);

    pointeeA = type_unqual(ctx, pointeeA);
    pointeeB = type_unqual(ctx, pointeeB);
    return type_compatible(ctx, pointeeA, pointeeB);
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

    struct Type *dst = type_canonical(type);
    if (IsAtomicType(dst)) {
        if (type_unqual_equals(ctx, dst, expr->type->base))
            return true;

        auto atomic = container_of(dst, struct AtomicType, type);
        return IsAssignmentCompatible(ctx, expr, atomic->value->base);
    }

    if (IsAssignmentCompatibleTypes(ctx, type, expr->type->base))
        return true;

    return (IsPointerType(dst) || IsNullptrType(dst)) && IsNullPointerConstant(ctx, expr);
}

bool IsExprDiscardsQualifiers(struct ASTContext *ctx, struct Type *dst, struct Type *src)
{
    struct Type *canonDst = type_canonical(dst);
    struct Type *canonSrc = type_canonical(src);

    if (IsAtomicType(canonDst)) {
        auto atomic = container_of(canonDst, struct AtomicType, type);
        return IsExprDiscardsQualifiers(ctx, atomic->value->base, src);
    }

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

        // 6.3.2.1p2: the value of an atomic lvalue has the non-atomic version of its type.
        if (IsAtomicType(canon)) {
            auto atomic = container_of(canon, struct AtomicType, type);
            ImpCastExprToType(ctx, expr, atomic->value, CE_AtomicToNonAtomic);
        }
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

    if (IsAtomicType(dst)) {
        auto atomic = container_of(dst, struct AtomicType, type);
        TryImplicitConversion(ctx, expr, atomic->value);
        ImpCastExprToType(ctx, expr, type, CE_NonAtomicToAtomic);
        return;
    }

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

    struct IntegerConstant *width = expr_evaluate_integer(ctx, field->bits);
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

static struct QualType *E_UsualArithmeticConversions(struct ASTContext *ctx, struct Expr **LHS, struct Expr **RHS)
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

    struct ExprConstant *constant = expr_evaluate(ctx, expr);
    if (!IsIntegerConstant(constant))
        return false;

    auto integral = container_of(constant, struct IntegerConstant, constant);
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

    struct ExprConstant *constant = expr_evaluate(ctx, expr);
    if (!IsIntegerConstant(constant))
        return type_sizeof(ctx, type) * 8 <= semantics.mantissas;

    auto integral = container_of(constant, struct IntegerConstant, constant);
    struct mpf floating = mps_to_mpf(integral->value, semantics);
    struct mps roundtrip = mpf_to_mps(floating, integral->value.size, integral->value.sign);
    return mps_eq(roundtrip, integral->value);
}

static bool IsFloatingToFloatingSplatConvertible(struct ASTContext *ctx, struct Expr *expr, struct Type *elem)
{
    struct Type *type = type_canonical(expr->type->base);

    struct ExprConstant *constant = expr_evaluate(ctx, expr);
    if (!IsFloatingConstant(constant))
        return GetFloatingTypeOrder(ctx, elem, type) >= 0;

    auto floating = container_of(constant, struct FloatingConstant, constant);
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

static void expr_init(struct Expr *expr, struct SrcLoc Loc, struct QualType *type, enum ExprClass kind, bool IsLValue,
                      bool IsXValue, bool IsBitField, bool IsRegister, bool IsVectorElement)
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

struct Expr *CreateIntegerLiteral(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *type, struct mps value)
{
    struct IntegerLiteral *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, type, IntegerLiteral, false, false, false, false, false);
    new->value = type_normalize_integer(ctx, type->base, value);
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
    new->constant = expr_evaluate(ctx, sub);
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

static bool IsModifiableLValueExpr(struct ASTContext *ctx, struct Expr *expr)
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

static bool CheckPointerArithmetic(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *pointee)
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

static bool CheckAssignable(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *LHS)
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

static bool CheckBoolVectorOperands(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *LT, struct QualType *RT)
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

static struct QualType *CheckIncExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **sub)
{
    struct QualType *T = (*sub)->type;

    struct Type *canon = type_canonical(T->base);
    if (IsAtomicType(canon)) {
        T = container_of(canon, struct AtomicType, type)->value;
        canon = type_canonical(T->base);
    }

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

    return type_atomic_unqual(ctx, T);
}

static struct QualType *CheckDecExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **sub)
{
    struct QualType *T = (*sub)->type;

    struct Type *canon = type_canonical(T->base);
    if (IsAtomicType(canon)) {
        T = container_of(canon, struct AtomicType, type)->value;
        canon = type_canonical(T->base);
    }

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

    return type_atomic_unqual(ctx, T);
}

static struct QualType *CheckAddrOfExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **sub)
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

static struct QualType *CheckDerefExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **sub)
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

static struct QualType *CheckPlusMinusExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **sub)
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

static struct QualType *CheckNotExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **sub)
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

static struct QualType *CheckLNotExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **sub)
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

static struct QualType *CheckUnaryExpr(struct ASTContext *ctx, enum UnaryClass opcode, struct SrcLoc Loc,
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

static struct QualType *CheckMulDivExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS, struct Expr **RHS)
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

static bool HasIntegerRepresentation(struct Type *type)
{
    if (IsVectorType(type)) {
        auto vector = container_of(type, struct VectorType, type);
        type = vector->elem->base;
    }

    return IsIntegralType(type);
}

static struct QualType *CheckBitwiseExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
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

static struct QualType *CheckRemExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS, struct Expr **RHS)
{
    if (!CheckBoolVectorOperands(ctx, Loc, (*LHS)->type, (*RHS)->type))
        return nullptr;

    return CheckBitwiseExpr(ctx, Loc, LHS, RHS);
}

static struct QualType *CheckAddExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS, struct Expr **RHS)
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

static bool CheckPointerSubtraction(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *pointee)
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

static struct QualType *CheckSubExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS, struct Expr **RHS)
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
        if (!IsCompatiblePointerTypes(ctx, canonLT, canonRT)) {
            report_error(ctx->report, Loc, "'%T' and '%T' are not pointers to compatible types", ConvLT, ConvRT);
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

static struct QualType *CheckShiftExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS, struct Expr **RHS)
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

static struct QualType *CheckRelExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS, struct Expr **RHS)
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
        struct QualType *pLT = GetPointeeType(canonLT);
        struct QualType *pRT = GetPointeeType(canonRT);

        struct Type *canonPLT = type_canonical(pLT->base);
        struct Type *canonPRT = type_canonical(pRT->base);

        if (IsFunctionProtoType(canonPLT) && IsFunctionProtoType(canonPRT)) {
            report_warning(ctx->report, Loc, "ordered comparison of function pointers ('%T' and '%T')", ConvLT, ConvRT);
        }

        if (!IsCompatiblePointerTypes(ctx, canonLT, canonRT)) {
            report_warning(ctx->report, Loc, "comparison of distinct pointer types ('%T' and '%T')", ConvLT, ConvRT);
        }

        TryImplicitConversion(ctx, RHS, ConvLT);
        return GetIntType(ctx);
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

static struct QualType *CheckEqExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS, struct Expr **RHS)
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
        struct QualType *pLT = GetPointeeType(canonLT);
        struct QualType *pRT = GetPointeeType(canonRT);

        bool IsVoid = IsVoidType(pLT->base) || IsVoidType(pRT->base);
        if (!IsVoid && !IsCompatiblePointerTypes(ctx, canonLT, canonRT)) {
            report_warning(ctx->report, Loc, "comparison of distinct pointer types ('%T' and '%T')", ConvLT, ConvRT);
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

static struct QualType *CheckLogicalExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr **LHS,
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

static struct QualType *CheckCommaExpr(struct ASTContext *ctx, struct Expr **LHS, struct Expr **RHS)
{
    IgnoredValueConversions(ctx, LHS);
    return FunctionArrayLValueConversion(ctx, RHS);
}

static void report_incompatible_assignment(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *LT,
                                           struct QualType *RT)
{
    struct QualType *unqual = type_atomic_unqual(ctx, LT);
    struct Type *canonLT = type_canonical(unqual->base);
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

static struct QualType *CheckAssignExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *LHS, struct Expr **RHS)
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
    return type_atomic_unqual(ctx, LHS->type);
}

static struct QualType *CheckBinaryExpr(struct ASTContext *ctx, enum BinaryClass opcode, struct SrcLoc Loc,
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

static struct QualType *CheckCompoundAssignExpr(struct ASTContext *ctx, enum BinaryClass opcode, struct SrcLoc Loc,
                                                struct Expr **LHS, struct Expr **RHS)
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

    // todo: 6.5.17.3p1 allows an atomic pointer as the left operand of += and -=.
    // Clang looks through an atomic left operand only for arithmetic operands and rejects pointer arithmetic,
    // so this temporarily follows Clang to keep the diagnostics identical.

    struct Type *canon = type_canonical(LValue->type->base);
    struct Type *canonLT = type_canonical(LHS->type->base);
    struct Type *canonRT = type_canonical(RHS->type->base);

    if (IsAtomicType(canon) && (IsPointerType(canonLT) || IsPointerType(canonRT))) {
        report_error(ctx->report, Loc, "invalid operands to binary expression ('%T' and '%T')", LValue->type,
                     RHS->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct QualType *LT = type_atomic_unqual(ctx, LValue->type);
    if (!IsAssignmentCompatibleTypes(ctx, LT->base, ResultTy->base)) {
        report_incompatible_assignment(ctx, Loc, LValue->type, ResultTy);
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct CompoundAssignExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, LT, CompoundAssignExpr, false, false, false, false, false);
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

    if (IsPointerType(canonLT) && IsPointerType(canonRT)) {
        if (type_equals(ctx, ConvLT, ConvRT))
            return ConvLT;

        struct QualType *pLT = GetPointeeType(canonLT);
        struct QualType *pRT = GetPointeeType(canonRT);

        pLT = type_desugar(ctx, pLT);
        pRT = type_desugar(ctx, pRT);

        struct QualType *uLT = type_unqual(ctx, pLT);
        struct QualType *uRT = type_unqual(ctx, pRT);

        // 6.5.15p6: the result points to the composite type with the qualifiers of both pointees.
        enum typequal quals = pLT->quals | pRT->quals;

        struct QualType *pointee = nullptr;
        if (IsVoidType(pLT->base) && !IsFunctionProtoType(pRT->base)) {
            pointee = CreateQualType(ctx, pLT->base, quals);
        } else if (IsVoidType(pRT->base) && !IsFunctionProtoType(pLT->base)) {
            pointee = CreateQualType(ctx, pRT->base, quals);
        } else if (type_compatible(ctx, uLT, uRT)) {
            struct QualType *composite = type_composite(ctx, uLT, uRT);
            pointee = CreateQualType(ctx, composite->base, quals);
        } else {
            report_warning(ctx->report, Loc, "pointer type mismatch ('%T' and '%T')", ConvLT, ConvRT);
            pointee = GetVoidType(ctx);
        }

        struct QualType *ResultTy = CreatePointerType(ctx, pointee);
        TryImplicitConversion(ctx, LHS, ResultTy);
        TryImplicitConversion(ctx, RHS, ResultTy);

        return ResultTy;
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

static struct QualType *init_expr_typeof(struct ASTContext *ast, struct InitListExpr *expr, size_t index)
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

static struct Expr *__writer_reserve(struct InitWriter *ctx, struct ASTContext *ast, size_t index)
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

static void __writer_prev(struct InitWriter *ctx)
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

static struct QualType *InitListSemanticType(struct ASTContext *ctx, struct QualType *type)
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

bool IsStringLiteralInit(struct ASTContext *ctx, struct Expr *expr, struct Type *type)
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
        struct QualType *unqual = type_atomic_unqual(ctx, type);
        struct Type *dst = type_canonical(unqual->base);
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
    struct IntegerConstant *integral = expr_evaluate_integer(ctx, expr);
    if (!integral)
        return zu(-1);

    if (mps_sign(integral->value) < 0) {
        report_error(ctx->report, expr->Loc, "array designator value is negative");
        return zu(-1);
    }

    return mps_to_u64(integral->value);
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
    } else if (top && IsAtomicType(canon)) {
        // todo: 6.7.11p12 allows a braced or empty initializer for an atomic scalar.
        // Clang rejects any braced initializer for an atomic type,
        // so this temporarily follows Clang to keep the diagnostics identical.

        report_error(ctx->report, dst->init->Loc, "illegal initializer type '%T'", dst->init->type);
        while (!reader_empty(src)) {
            reader_next(src);
        }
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

    if (IsArrow) {
        FunctionArrayLValueConversion(ctx, &base);
    } else {
        FunctionArrayConversion(ctx, &base);
    }

    struct Type *canon = type_canonical(base->type->base);
    if (IsArrow) {
        if (!IsPointerType(canon)) {
            report_error(ctx->report, Loc, "member reference type '%T' is not a pointer", base->type);
            return CreateRecoveryExpr(ctx, Loc);
        }

        struct QualType *pointee = GetPointeeType(base->type->base);
        canon = type_canonical(pointee->base);
    }

    if (IsAtomicType(canon)) {
        report_error(ctx->report, Loc, "accessing a member of an atomic structure or union is undefined behavior");
        return CreateRecoveryExpr(ctx, Loc);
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

struct Expr *CreateConvertVectorExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *expr,
                                     struct QualType *type)
{
    if (IsErrorType(expr->type->base))
        return CreateRecoveryExpr(ctx, Loc);

    FunctionArrayLValueConversion(ctx, &expr);

    struct Type *src = type_canonical(expr->type->base);
    if (!IsVectorType(src)) {
        report_error(ctx->report, Loc, "first argument to __builtin_convertvector must be a vector");
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct Type *dst = type_canonical(type->base);
    if (!IsVectorType(dst)) {
        report_error(ctx->report, Loc, "second argument to __builtin_convertvector must be of vector type");
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto LT = container_of(src, struct VectorType, type);
    auto RT = container_of(dst, struct VectorType, type);

    if (LT->count != RT->count) {
        report_error(ctx->report, Loc,
                     "first two arguments to __builtin_convertvector must have the same number of elements");
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct ConvertVectorExpr *new = arena_bump(&ctx->arena, sizeof *new);
    expr_init(&new->expr, Loc, type, ConvertVectorExpr, false, false, false, false, false);
    new->sub = expr;
    return &new->expr;
}

struct Expr *CreateShuffleVectorExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *LHS, struct Expr *RHS,
                                     struct list_head *indices)
{
    FunctionArrayLValueConversion(ctx, &LHS);
    FunctionArrayLValueConversion(ctx, &RHS);

    struct Type *LT = type_canonical(LHS->type->base);
    struct Type *RT = type_canonical(RHS->type->base);

    if (!IsVectorType(LT) || !IsVectorType(RT)) {
        report_error(ctx->report, Loc, "first two arguments to '__builtin_shufflevector' must be vectors");
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto VLT = container_of(LT, struct VectorType, type);
    auto VRT = container_of(RT, struct VectorType, type);

    u32 count = list_count_nodes(indices);
    bool compatible =
        count == 0 ? IsIntegralType(VRT->elem->base) && VRT->count == VLT->count : type_unqual_equals(ctx, LT, RT);

    if (!compatible) {
        report_error(ctx->report, Loc, "first two arguments to '__builtin_shufflevector' must have the same type");
        return CreateRecoveryExpr(ctx, Loc);
    }

    struct QualType *type;
    if (count == 0 || count == VLT->count) {
        type = LHS->type;
    } else if (IsExtVectorType(LT)) {
        type = CreateExtVectorType(ctx, VLT->elem->base, count);
    } else {
        type = CreateGNUVectorType(ctx, VLT->elem->base, count);
    }

    struct ShuffleVectorExpr *new = arena_bump(&ctx->arena, struct_size(new, indices, count));
    expr_init(&new->expr, Loc, type, ShuffleVectorExpr, false, false, false, false, false);

    new->LHS = LHS;
    new->RHS = RHS;
    new->count = count;

    u32 i = 0;
    struct Expr *it;

    list_for_each_entry (it, indices, node) {
        struct Type *canon = type_canonical(it->type->base);
        struct ExprConstant *constant = expr_evaluate(ctx, it);

        if (!IsIntegralType(canon) || !IsIntegerConstant(constant)) {
            report_error(ctx->report, Loc, "index for __builtin_shufflevector must be a constant integer");
            return CreateRecoveryExpr(ctx, Loc);
        }

        struct mps index = container_of(constant, struct IntegerConstant, constant)->value;
        if (mps_sign(index) < 0 ? !mps_eq_imm_s(index, -1) : mps_ge_imm_u(index, VLT->count * 2)) {
            report_error(ctx->report, Loc,
                         "index for __builtin_shufflevector must be less than the total number of vector elements");
            return CreateRecoveryExpr(ctx, Loc);
        }

        new->indices[i++] = mps_to_s64(index);
    }

    return &new->expr;
}

static void report_incompatible_argument(struct ASTContext *ctx, struct Expr *expr, struct QualType *type)
{
    struct Expr *decayed = expr;
    struct QualType *decay = FunctionArrayLValueConversion(ctx, &decayed);

    struct QualType *unqual = type_atomic_unqual(ctx, type);
    struct Type *dst = type_canonical(unqual->base);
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

static bool ConvertCallArgument(struct ASTContext *ctx, struct Expr **expr, struct QualType *type)
{
    struct Expr *decayed = *expr;
    FunctionArrayLValueConversion(ctx, &decayed);

    if (IsExprDiscardsQualifiers(ctx, type->base, decayed->type->base)) {
        report_warning(ctx->report, decayed->Loc, "passing '%T' to parameter of type '%T' discards qualifiers",
                       (*expr)->type, type);
    }

    if (!IsAssignmentCompatible(ctx, decayed, type->base)) {
        report_incompatible_argument(ctx, *expr, type);
        return false;
    }

    TryImplicitConversion(ctx, &decayed, type);
    *expr = decayed;
    return true;
}

static bool IsValidAtomicOrdering(struct ASTContext *ctx, struct Expr *order, s64 *value)
{
    *value = 0;

    struct ExprConstant *constant = expr_evaluate(ctx, order);
    if (!IsIntegerConstant(constant))
        return true;

    auto integral = container_of(constant, struct IntegerConstant, constant);
    if (mps_sign(integral->value) < 0 || mps_log2(integral->value) >= 3)
        return false;

    *value = mps_to_s64(integral->value);
    return *value <= 5;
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

    // 6.5.5p6: a cast converts to the unqualified, non-atomic version of the named type.
    type = type_atomic_unqual(ctx, type);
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

static struct Expr *NewImplicitCastExpr(struct ASTContext *ctx, struct SrcLoc Loc, enum CastKind kind,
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

static struct Expr *NewArraySubscriptExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *LHS, struct Expr *RHS,
                                          bool IsRegister, struct QualType *type)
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

static bool CheckSubscriptType(struct ASTContext *ctx, struct SrcLoc Loc, struct QualType *pointee)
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

enum BuiltinFunctionClass expr_builtin_function(struct Expr *expr)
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

static bool IsAtomicFloatingType(struct ASTContext *ctx, struct Type *type)
{
    if (IsBuiltinClass(type, LongDouble) && ctx->target->bits_long_double == 80)
        return false;

    return IsFloatingType(type) || IsComplexFloatingType(type);
}

static bool CheckAtomicPointer(struct ASTContext *ctx, struct CallExpr *expr, struct Expr **ptr)
{
    FunctionArrayLValueConversion(ctx, ptr);

    struct Type *canon = type_canonical((*ptr)->type->base);
    if (!IsPointerType(canon)) {
        report_error(ctx->report, expr->Loc, "address argument to atomic builtin must be a pointer ('%T' invalid)",
                     (*ptr)->type);
        return false;
    }

    return true;
}

static bool CheckAtomicObject(struct ASTContext *ctx, struct CallExpr *expr, struct Expr *ptr)
{
    struct QualType *pointee = GetPointeeType(ptr->type->base);

    struct Type *canon = type_canonical(pointee->base);
    if (!IsCompleteType(ctx, canon)) {
        report_error(ctx->report, ptr->Loc, "incomplete type '%T' where a complete type is required", pointee);
        return false;
    }

    if (type_sizeof(ctx, canon) == 0) {
        report_error(ctx->report, expr->Loc,
                     "address argument to atomic builtin must be a pointer to a non-zero-sized object ('%T' invalid)",
                     ptr->type);
        return false;
    }

    return true;
}

static bool CheckAtomicNonConst(struct ASTContext *ctx, struct CallExpr *expr, struct Expr *ptr)
{
    struct QualType *pointee = GetPointeeType(ptr->type->base);

    struct QualType *canon = type_desugar(ctx, pointee);
    if (canon->quals & TQ_CONST) {
        report_error(ctx->report, expr->Loc,
                     "address argument to atomic operation must be a pointer to non-const type ('%T' invalid)",
                     ptr->type);
        return false;
    }

    return true;
}

static bool CheckAtomicFetchOperands(struct ASTContext *ctx, struct CallExpr *expr, struct Expr *ptr,
                                     struct QualType *type, struct Expr *value, struct Expr *order)
{
    struct Type *canon = type_canonical(type->base);
    struct QualType *operand = IsPointerType(canon) ? GetPtrdiffType(ctx) : type;

    if (!ConvertCallArgument(ctx, &value, operand) || !ConvertCallArgument(ctx, &order, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering))
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&value->node, &expr->args);
    list_add_tail(&order->node, &expr->args);

    expr->type = type;
    return true;
}

static bool CheckBuiltinAtomicLoadN(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 2))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto order = list_next_entry(ptr, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    if (!IsIntegralType(canon) && !IsPointerType(canon) && !IsAtomicFloatingType(ctx, canon)) {
        report_error(
            ctx->report, expr->Loc,
            "address argument to atomic operation must be a pointer to integer, pointer or supported floating point type ('%T' invalid)",
            ptr->type);
        return false;
    }

    if (!ConvertCallArgument(ctx, &order, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering) || ordering == 3 || ordering == 4)
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&order->node, &expr->args);

    expr->type = type_unqual(ctx, pointee);
    return true;
}

static bool CheckBuiltinAtomicLoad(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 3))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto ret = list_next_entry(ptr, node);
    auto order = list_next_entry(ret, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    struct QualType *type = type_unqual(ctx, pointee);
    struct QualType *pointer = CreatePointerType(ctx, type);

    if (!ConvertCallArgument(ctx, &ret, pointer) || !ConvertCallArgument(ctx, &order, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering) || ordering == 3 || ordering == 4)
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&ret->node, &expr->args);
    list_add_tail(&order->node, &expr->args);

    return true;
}

static bool CheckBuiltinAtomicStoreN(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 3))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    if (!IsIntegralType(canon) && !IsPointerType(canon) && !IsAtomicFloatingType(ctx, canon)) {
        report_error(
            ctx->report, expr->Loc,
            "address argument to atomic operation must be a pointer to integer, pointer or supported floating point type ('%T' invalid)",
            ptr->type);
        return false;
    }

    struct QualType *type = type_unqual(ctx, pointee);
    if (!ConvertCallArgument(ctx, &value, type) || !ConvertCallArgument(ctx, &order, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering) || ordering == 1 || ordering == 2 || ordering == 4)
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&value->node, &expr->args);
    list_add_tail(&order->node, &expr->args);

    return true;
}

static bool CheckBuiltinAtomicStore(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 3))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    if (!ConvertCallArgument(ctx, &value, ptr->type) || !ConvertCallArgument(ctx, &order, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering) || ordering == 1 || ordering == 2 || ordering == 4)
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&value->node, &expr->args);
    list_add_tail(&order->node, &expr->args);

    return true;
}

static bool CheckBuiltinAtomicExchangeN(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 3))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    if (!IsIntegralType(canon) && !IsPointerType(canon) && !IsAtomicFloatingType(ctx, canon)) {
        report_error(
            ctx->report, expr->Loc,
            "address argument to atomic operation must be a pointer to integer, pointer or supported floating point type ('%T' invalid)",
            ptr->type);
        return false;
    }

    struct QualType *type = type_unqual(ctx, pointee);
    if (!ConvertCallArgument(ctx, &value, type) || !ConvertCallArgument(ctx, &order, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering))
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&value->node, &expr->args);
    list_add_tail(&order->node, &expr->args);

    expr->type = type;
    return true;
}

static bool CheckBuiltinAtomicExchange(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 4))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto ret = list_next_entry(value, node);
    auto order = list_next_entry(ret, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    struct QualType *type = type_unqual(ctx, pointee);
    struct QualType *pointer = CreatePointerType(ctx, type);

    if (!ConvertCallArgument(ctx, &value, pointer) || !ConvertCallArgument(ctx, &ret, ptr->type) ||
        !ConvertCallArgument(ctx, &order, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering))
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&value->node, &expr->args);
    list_add_tail(&ret->node, &expr->args);
    list_add_tail(&order->node, &expr->args);

    return true;
}

static bool CheckBuiltinAtomicCompareExchangeN(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 6))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto expected = list_next_entry(ptr, node);
    auto desired = list_next_entry(expected, node);
    auto weak = list_next_entry(desired, node);
    auto success = list_next_entry(weak, node);
    auto failure = list_next_entry(success, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    if (!IsIntegralType(canon) && !IsPointerType(canon)) {
        report_error(ctx->report, expr->Loc,
                     "address argument to atomic operation must be a pointer to integer or pointer ('%T' invalid)",
                     ptr->type);
        return false;
    }

    struct QualType *type = type_unqual(ctx, pointee);
    struct QualType *pointer = CreatePointerType(ctx, type);

    if (!ConvertCallArgument(ctx, &expected, pointer) || !ConvertCallArgument(ctx, &desired, type) ||
        !ConvertCallArgument(ctx, &weak, GetBoolType(ctx)) || !ConvertCallArgument(ctx, &success, GetIntType(ctx)) ||
        !ConvertCallArgument(ctx, &failure, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, success, &ordering))
        report_warning(ctx->report, success->Loc, "success memory order argument to atomic operation is invalid");

    if (!IsValidAtomicOrdering(ctx, failure, &ordering) || ordering == 3 || ordering == 4)
        report_warning(ctx->report, failure->Loc, "failure memory order argument to atomic operation is invalid");

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&expected->node, &expr->args);
    list_add_tail(&desired->node, &expr->args);
    list_add_tail(&weak->node, &expr->args);
    list_add_tail(&success->node, &expr->args);
    list_add_tail(&failure->node, &expr->args);

    expr->type = GetBoolType(ctx);
    return true;
}

static bool CheckBuiltinAtomicCompareExchange(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 6))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto expected = list_next_entry(ptr, node);
    auto desired = list_next_entry(expected, node);
    auto weak = list_next_entry(desired, node);
    auto success = list_next_entry(weak, node);
    auto failure = list_next_entry(success, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    struct QualType *type = type_unqual(ctx, pointee);
    struct QualType *pointer = CreatePointerType(ctx, type);

    if (!ConvertCallArgument(ctx, &expected, pointer) || !ConvertCallArgument(ctx, &desired, ptr->type) ||
        !ConvertCallArgument(ctx, &weak, GetBoolType(ctx)) || !ConvertCallArgument(ctx, &success, GetIntType(ctx)) ||
        !ConvertCallArgument(ctx, &failure, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, success, &ordering))
        report_warning(ctx->report, success->Loc, "success memory order argument to atomic operation is invalid");

    if (!IsValidAtomicOrdering(ctx, failure, &ordering) || ordering == 3 || ordering == 4)
        report_warning(ctx->report, failure->Loc, "failure memory order argument to atomic operation is invalid");

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&expected->node, &expr->args);
    list_add_tail(&desired->node, &expr->args);
    list_add_tail(&weak->node, &expr->args);
    list_add_tail(&success->node, &expr->args);
    list_add_tail(&failure->node, &expr->args);

    expr->type = GetBoolType(ctx);
    return true;
}

static bool CheckBuiltinAtomicFetchAddSub(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 3))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    if (!IsIntegralType(canon) && !IsPointerType(canon) && !IsAtomicFloatingType(ctx, canon)) {
        report_error(
            ctx->report, expr->Loc,
            "address argument to atomic operation must be a pointer to integer, pointer or supported floating point type ('%T' invalid)",
            ptr->type);
        return false;
    }

    struct QualType *type = type_unqual(ctx, pointee);
    return CheckAtomicFetchOperands(ctx, expr, ptr, type, value, order);
}

static bool CheckBuiltinAtomicFetchBitwise(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 3))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    if (!IsIntegralType(canon)) {
        report_error(ctx->report, expr->Loc,
                     "address argument to atomic operation must be a pointer to integer ('%T' invalid)", ptr->type);
        return false;
    }

    struct QualType *type = type_unqual(ctx, pointee);
    return CheckAtomicFetchOperands(ctx, expr, ptr, type, value, order);
}

static bool CheckBuiltinAtomicFetchMinMax(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 3))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    if (!IsIntegralType(canon) && !IsAtomicFloatingType(ctx, canon)) {
        report_error(
            ctx->report, expr->Loc,
            "address argument to atomic operation must be a pointer to integer or supported floating point type ('%T' invalid)",
            ptr->type);
        return false;
    }

    struct QualType *type = type_unqual(ctx, pointee);
    return CheckAtomicFetchOperands(ctx, expr, ptr, type, value, order);
}

static bool CheckBuiltinAtomicFetchFloatMinMax(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 3))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    if (!IsAtomicFloatingType(ctx, canon)) {
        report_error(ctx->report, expr->Loc,
                     "address argument to atomic operation must be a pointer to floating point type ('%T' invalid)",
                     ptr->type);
        return false;
    }

    struct QualType *type = type_unqual(ctx, pointee);
    return CheckAtomicFetchOperands(ctx, expr, ptr, type, value, order);
}

static void ConvertAtomicBytePointer(struct ASTContext *ctx, struct Expr **ptr)
{
    struct QualType *pointee = GetPointeeType((*ptr)->type->base);
    struct QualType *canon = type_desugar(ctx, pointee);

    enum typequal quals = canon->quals & (TQ_CONST | TQ_VOLATILE | TQ_RESTRICT);
    struct QualType *byte = CreateQualType(ctx, GetCharType(ctx)->base, quals);

    struct QualType *type = CreatePointerType(ctx, byte);
    *ptr = CreateImplicitCastExpr(ctx, CE_BitCast, type, *ptr);
}

static bool CheckBuiltinAtomicTestAndSet(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 2))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto order = list_next_entry(ptr, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr))
        return false;

    ConvertAtomicBytePointer(ctx, &ptr);

    if (!ConvertCallArgument(ctx, &order, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering))
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&order->node, &expr->args);

    expr->type = GetBoolType(ctx);
    return true;
}

static bool CheckBuiltinAtomicClear(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 2))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto order = list_next_entry(ptr, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr))
        return false;

    ConvertAtomicBytePointer(ctx, &ptr);

    if (!ConvertCallArgument(ctx, &order, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering) || ordering == 1 || ordering == 2 || ordering == 4)
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&order->node, &expr->args);

    return true;
}

static bool CheckSyncArgCount(struct ASTContext *ctx, struct CallExpr *expr, size_t minimum)
{
    size_t num_args = list_count_nodes(&expr->args);
    if (num_args < minimum) {
        report_error(ctx->report, expr->Loc, "too few arguments to function call, expected at least %zu, have %zu",
                     minimum, num_args);
        return false;
    }

    return true;
}

static bool CheckSyncPointer(struct ASTContext *ctx, struct CallExpr *expr, struct Expr **ptr)
{
    if (!CheckAtomicPointer(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType((*ptr)->type->base);

    struct QualType *canon = type_desugar(ctx, pointee);
    if (!IsIntegralType(canon->base) && !IsPointerType(canon->base)) {
        report_error(ctx->report, expr->Loc,
                     "address argument to atomic builtin must be a pointer to integer or pointer ('%T' invalid)",
                     (*ptr)->type);
        return false;
    }

    if (canon->quals & TQ_CONST) {
        report_error(ctx->report, expr->Loc,
                     "address argument to atomic builtin cannot be const-qualified ('%T' invalid)", (*ptr)->type);
        return false;
    }

    u64 size = type_sizeof(ctx, canon->base);
    if (!is_power_of_2(size) || size > 16) {
        report_error(ctx->report, expr->Loc,
                     "address argument to atomic builtin must be a pointer to 1,2,4,8 or 16 byte type ('%T' invalid)",
                     (*ptr)->type);
        return false;
    }

    return true;
}

static bool CheckSyncBitInt(struct ASTContext *ctx, struct Expr *ptr)
{
    struct QualType *pointee = GetPointeeType(ptr->type->base);

    struct Type *canon = type_canonical(pointee->base);
    if (!IsBitIntType(canon))
        return true;

    size_t bits = container_of(canon, struct BitIntType, type)->bit_width;
    if (!is_power_of_2(bits)) {
        report_error(ctx->report, ptr->Loc, "atomic memory operand must have a power-of-two size");
        return false;
    }

    return true;
}

static bool CheckBuiltinSyncFetch(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckSyncArgCount(ctx, expr, 1))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);

    if (!CheckSyncPointer(ctx, expr, &ptr) || !CheckSyncArgCount(ctx, expr, 2))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct QualType *type = type_unqual(ctx, pointee);

    if (!ConvertCallArgument(ctx, &value, type) || !CheckSyncBitInt(ctx, ptr))
        return false;

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&value->node, &expr->args);

    expr->type = type;
    return true;
}

static bool CheckBuiltinSyncFetchNand(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckSyncArgCount(ctx, expr, 1))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);

    if (!CheckSyncPointer(ctx, expr, &ptr) || !CheckSyncArgCount(ctx, expr, 2))
        return false;

    report_warning(
        ctx->report, expr->Loc,
        "the semantics of this intrinsic changed with GCC version 4.4 - the newer semantics are provided here");

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct QualType *type = type_unqual(ctx, pointee);

    if (!ConvertCallArgument(ctx, &value, type) || !CheckSyncBitInt(ctx, ptr))
        return false;

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&value->node, &expr->args);

    expr->type = type;
    return true;
}

static bool CheckBuiltinSyncBoolCompareAndSwap(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckSyncArgCount(ctx, expr, 1))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto expected = list_next_entry(ptr, node);
    auto desired = list_next_entry(expected, node);

    if (!CheckSyncPointer(ctx, expr, &ptr) || !CheckSyncArgCount(ctx, expr, 3))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct QualType *type = type_unqual(ctx, pointee);

    if (!ConvertCallArgument(ctx, &expected, type) || !ConvertCallArgument(ctx, &desired, type) ||
        !CheckSyncBitInt(ctx, ptr))
        return false;

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&expected->node, &expr->args);
    list_add_tail(&desired->node, &expr->args);

    expr->type = GetBoolType(ctx);
    return true;
}

static bool CheckBuiltinSyncValCompareAndSwap(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckSyncArgCount(ctx, expr, 1))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto expected = list_next_entry(ptr, node);
    auto desired = list_next_entry(expected, node);

    if (!CheckSyncPointer(ctx, expr, &ptr) || !CheckSyncArgCount(ctx, expr, 3))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct QualType *type = type_unqual(ctx, pointee);

    if (!ConvertCallArgument(ctx, &expected, type) || !ConvertCallArgument(ctx, &desired, type) ||
        !CheckSyncBitInt(ctx, ptr))
        return false;

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&expected->node, &expr->args);
    list_add_tail(&desired->node, &expr->args);

    expr->type = type;
    return true;
}

static bool CheckBuiltinSyncLockRelease(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckSyncArgCount(ctx, expr, 1))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    if (!CheckSyncPointer(ctx, expr, &ptr) || !CheckSyncBitInt(ctx, ptr))
        return false;

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    return true;
}

static bool CheckC11AtomicPointer(struct ASTContext *ctx, struct CallExpr *expr, struct Expr **ptr)
{
    if (!CheckAtomicPointer(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType((*ptr)->type->base);

    struct Type *canon = type_canonical(pointee->base);
    if (!IsAtomicType(canon)) {
        report_error(ctx->report, expr->Loc,
                     "address argument to atomic operation must be a pointer to _Atomic type ('%T' invalid)",
                     (*ptr)->type);
        return false;
    }

    return true;
}

static bool CheckC11AtomicNonConst(struct ASTContext *ctx, struct CallExpr *expr, struct Expr *ptr)
{
    struct QualType *pointee = GetPointeeType(ptr->type->base);

    struct QualType *canon = type_desugar(ctx, pointee);
    if (canon->quals & TQ_CONST) {
        report_error(ctx->report, expr->Loc,
                     "address argument to atomic operation must be a pointer to non-const _Atomic type ('%T' invalid)",
                     ptr->type);
        return false;
    }

    return true;
}

static bool CheckBuiltinC11AtomicInit(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 2))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);

    if (!CheckC11AtomicPointer(ctx, expr, &ptr) || !CheckC11AtomicNonConst(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct QualType *unqual = type_atomic_unqual(ctx, pointee);

    if (!ConvertCallArgument(ctx, &value, unqual))
        return false;

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&value->node, &expr->args);

    return true;
}

static bool CheckBuiltinC11AtomicLoad(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 2))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto order = list_next_entry(ptr, node);

    if (!CheckC11AtomicPointer(ctx, expr, &ptr) || !ConvertCallArgument(ctx, &order, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering) || ordering == 3 || ordering == 4)
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&order->node, &expr->args);

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    expr->type = type_atomic_unqual(ctx, pointee);
    return true;
}

static bool CheckBuiltinC11AtomicStore(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 3))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);

    if (!CheckC11AtomicPointer(ctx, expr, &ptr) || !CheckC11AtomicNonConst(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct QualType *unqual = type_atomic_unqual(ctx, pointee);

    if (!ConvertCallArgument(ctx, &value, unqual) || !ConvertCallArgument(ctx, &order, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering) || ordering == 1 || ordering == 2 || ordering == 4)
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&value->node, &expr->args);
    list_add_tail(&order->node, &expr->args);

    return true;
}

static bool CheckBuiltinC11AtomicExchange(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 3))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);

    if (!CheckC11AtomicPointer(ctx, expr, &ptr) || !CheckC11AtomicNonConst(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct QualType *unqual = type_atomic_unqual(ctx, pointee);

    if (!ConvertCallArgument(ctx, &value, unqual) || !ConvertCallArgument(ctx, &order, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering))
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&value->node, &expr->args);
    list_add_tail(&order->node, &expr->args);

    expr->type = unqual;
    return true;
}

static bool CheckBuiltinC11AtomicCompareExchange(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 5))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto expected = list_next_entry(ptr, node);
    auto desired = list_next_entry(expected, node);
    auto success = list_next_entry(desired, node);
    auto failure = list_next_entry(success, node);

    if (!CheckC11AtomicPointer(ctx, expr, &ptr) || !CheckC11AtomicNonConst(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct QualType *unqual = type_atomic_unqual(ctx, pointee);
    struct QualType *pointer = CreatePointerType(ctx, unqual);

    if (!ConvertCallArgument(ctx, &expected, pointer) || !ConvertCallArgument(ctx, &desired, unqual) ||
        !ConvertCallArgument(ctx, &success, GetIntType(ctx)) || !ConvertCallArgument(ctx, &failure, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, success, &ordering))
        report_warning(ctx->report, success->Loc, "success memory order argument to atomic operation is invalid");

    if (!IsValidAtomicOrdering(ctx, failure, &ordering) || ordering == 3 || ordering == 4)
        report_warning(ctx->report, failure->Loc, "failure memory order argument to atomic operation is invalid");

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&expected->node, &expr->args);
    list_add_tail(&desired->node, &expr->args);
    list_add_tail(&success->node, &expr->args);
    list_add_tail(&failure->node, &expr->args);

    expr->type = GetBoolType(ctx);
    return true;
}

static bool CheckBuiltinC11AtomicFetchAddSub(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 3))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);

    if (!CheckC11AtomicPointer(ctx, expr, &ptr) || !CheckC11AtomicNonConst(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct QualType *unqual = type_atomic_unqual(ctx, pointee);

    struct Type *canon = type_canonical(unqual->base);
    if (!IsIntegralType(canon) && !IsPointerType(canon) && !IsAtomicFloatingType(ctx, canon)) {
        report_error(
            ctx->report, expr->Loc,
            "address argument to atomic operation must be a pointer to atomic integer, pointer or supported floating point type ('%T' invalid)",
            ptr->type);
        return false;
    }

    if (IsPointerType(canon)) {
        struct QualType *pointee = GetPointeeType(canon);
        if (!IsCompleteType(ctx, pointee->base)) {
            report_error(ctx->report, ptr->Loc, "incomplete type '%T' where a complete type is required", pointee);
            return false;
        }
    }

    return CheckAtomicFetchOperands(ctx, expr, ptr, unqual, value, order);
}

static bool CheckBuiltinC11AtomicFetchBitwise(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 3))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);

    if (!CheckC11AtomicPointer(ctx, expr, &ptr) || !CheckC11AtomicNonConst(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct QualType *type = type_atomic_unqual(ctx, pointee);
    struct Type *canon = type_canonical(type->base);

    if (!IsIntegralType(canon)) {
        report_error(ctx->report, expr->Loc,
                     "address argument to atomic operation must be a pointer to atomic integer ('%T' invalid)",
                     ptr->type);
        return false;
    }

    return CheckAtomicFetchOperands(ctx, expr, ptr, type, value, order);
}

static bool CheckBuiltinC11AtomicFetchMinMax(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 3))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);

    if (!CheckC11AtomicPointer(ctx, expr, &ptr) || !CheckC11AtomicNonConst(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct QualType *type = type_atomic_unqual(ctx, pointee);
    struct Type *canon = type_canonical(type->base);

    if (!IsIntegralType(canon) && !IsAtomicFloatingType(ctx, canon)) {
        report_error(
            ctx->report, expr->Loc,
            "address argument to atomic operation must be a pointer to atomic integer or supported floating point type ('%T' invalid)",
            ptr->type);
        return false;
    }

    return CheckAtomicFetchOperands(ctx, expr, ptr, type, value, order);
}

static void CheckAtomicScope(struct ASTContext *ctx, struct Expr *scope)
{
    struct ExprConstant *constant = expr_evaluate(ctx, scope);
    if (!IsIntegerConstant(constant))
        return;

    auto integral = container_of(constant, struct IntegerConstant, constant);
    if (mps_sign(integral->value) < 0 || mps_log2(integral->value) >= 3 || mps_to_s64(integral->value) > 5) {
        report_error(ctx->report, scope->Loc, "synchronization scope argument to atomic operation is invalid");
    }
}

static bool CheckScopedAtomicFetchOperands(struct ASTContext *ctx, struct CallExpr *expr, struct Expr *ptr,
                                           struct QualType *type, struct Expr *value, struct Expr *order,
                                           struct Expr *scope)
{
    struct Type *canon = type_canonical(type->base);
    struct QualType *operand = IsPointerType(canon) ? GetPtrdiffType(ctx) : type;

    if (!ConvertCallArgument(ctx, &value, operand) || !ConvertCallArgument(ctx, &order, GetIntType(ctx)) ||
        !ConvertCallArgument(ctx, &scope, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering))
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    CheckAtomicScope(ctx, scope);

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&value->node, &expr->args);
    list_add_tail(&order->node, &expr->args);
    list_add_tail(&scope->node, &expr->args);

    expr->type = type;
    return true;
}

static bool CheckBuiltinScopedAtomicLoadN(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 3))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto order = list_next_entry(ptr, node);
    auto scope = list_next_entry(order, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    if (!IsIntegralType(canon) && !IsPointerType(canon) && !IsAtomicFloatingType(ctx, canon)) {
        report_error(
            ctx->report, expr->Loc,
            "address argument to atomic operation must be a pointer to integer, pointer or supported floating point type ('%T' invalid)",
            ptr->type);
        return false;
    }

    if (!ConvertCallArgument(ctx, &order, GetIntType(ctx)) || !ConvertCallArgument(ctx, &scope, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering) || ordering == 3 || ordering == 4)
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    CheckAtomicScope(ctx, scope);

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&order->node, &expr->args);
    list_add_tail(&scope->node, &expr->args);

    expr->type = type_unqual(ctx, pointee);
    return true;
}

static bool CheckBuiltinScopedAtomicLoad(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 4))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto ret = list_next_entry(ptr, node);
    auto order = list_next_entry(ret, node);
    auto scope = list_next_entry(order, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    struct QualType *type = type_unqual(ctx, pointee);
    struct QualType *pointer = CreatePointerType(ctx, type);

    if (!ConvertCallArgument(ctx, &ret, pointer) || !ConvertCallArgument(ctx, &order, GetIntType(ctx)) ||
        !ConvertCallArgument(ctx, &scope, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering) || ordering == 3 || ordering == 4)
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    CheckAtomicScope(ctx, scope);

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&ret->node, &expr->args);
    list_add_tail(&order->node, &expr->args);
    list_add_tail(&scope->node, &expr->args);

    return true;
}

static bool CheckBuiltinScopedAtomicStoreN(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 4))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);
    auto scope = list_next_entry(order, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    if (!IsIntegralType(canon) && !IsPointerType(canon) && !IsAtomicFloatingType(ctx, canon)) {
        report_error(
            ctx->report, expr->Loc,
            "address argument to atomic operation must be a pointer to integer, pointer or supported floating point type ('%T' invalid)",
            ptr->type);
        return false;
    }

    struct QualType *type = type_unqual(ctx, pointee);
    if (!ConvertCallArgument(ctx, &value, type) || !ConvertCallArgument(ctx, &order, GetIntType(ctx)) ||
        !ConvertCallArgument(ctx, &scope, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering) || ordering == 1 || ordering == 2 || ordering == 4)
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    CheckAtomicScope(ctx, scope);

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&value->node, &expr->args);
    list_add_tail(&order->node, &expr->args);
    list_add_tail(&scope->node, &expr->args);

    return true;
}

static bool CheckBuiltinScopedAtomicStore(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 4))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);
    auto scope = list_next_entry(order, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    if (!ConvertCallArgument(ctx, &value, ptr->type) || !ConvertCallArgument(ctx, &order, GetIntType(ctx)) ||
        !ConvertCallArgument(ctx, &scope, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering) || ordering == 1 || ordering == 2 || ordering == 4)
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    CheckAtomicScope(ctx, scope);

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&value->node, &expr->args);
    list_add_tail(&order->node, &expr->args);
    list_add_tail(&scope->node, &expr->args);

    return true;
}

static bool CheckBuiltinScopedAtomicExchangeN(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 4))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);
    auto scope = list_next_entry(order, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    if (!IsIntegralType(canon) && !IsPointerType(canon) && !IsAtomicFloatingType(ctx, canon)) {
        report_error(
            ctx->report, expr->Loc,
            "address argument to atomic operation must be a pointer to integer, pointer or supported floating point type ('%T' invalid)",
            ptr->type);
        return false;
    }

    struct QualType *type = type_unqual(ctx, pointee);
    if (!ConvertCallArgument(ctx, &value, type) || !ConvertCallArgument(ctx, &order, GetIntType(ctx)) ||
        !ConvertCallArgument(ctx, &scope, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering))
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    CheckAtomicScope(ctx, scope);

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&value->node, &expr->args);
    list_add_tail(&order->node, &expr->args);
    list_add_tail(&scope->node, &expr->args);

    expr->type = type;
    return true;
}

static bool CheckBuiltinScopedAtomicExchange(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 5))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto ret = list_next_entry(value, node);
    auto order = list_next_entry(ret, node);
    auto scope = list_next_entry(order, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    struct QualType *type = type_unqual(ctx, pointee);
    struct QualType *pointer = CreatePointerType(ctx, type);

    if (!ConvertCallArgument(ctx, &value, pointer) || !ConvertCallArgument(ctx, &ret, ptr->type) ||
        !ConvertCallArgument(ctx, &order, GetIntType(ctx)) || !ConvertCallArgument(ctx, &scope, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering))
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    CheckAtomicScope(ctx, scope);

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&value->node, &expr->args);
    list_add_tail(&ret->node, &expr->args);
    list_add_tail(&order->node, &expr->args);
    list_add_tail(&scope->node, &expr->args);

    return true;
}

static bool CheckBuiltinScopedAtomicCompareExchangeN(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 7))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto expected = list_next_entry(ptr, node);
    auto desired = list_next_entry(expected, node);
    auto weak = list_next_entry(desired, node);
    auto success = list_next_entry(weak, node);
    auto failure = list_next_entry(success, node);
    auto scope = list_next_entry(failure, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    if (!IsIntegralType(canon) && !IsPointerType(canon)) {
        report_error(ctx->report, expr->Loc,
                     "address argument to atomic operation must be a pointer to integer or pointer ('%T' invalid)",
                     ptr->type);
        return false;
    }

    struct QualType *type = type_unqual(ctx, pointee);
    struct QualType *pointer = CreatePointerType(ctx, type);

    if (!ConvertCallArgument(ctx, &expected, pointer) || !ConvertCallArgument(ctx, &desired, type) ||
        !ConvertCallArgument(ctx, &weak, GetBoolType(ctx)) || !ConvertCallArgument(ctx, &success, GetIntType(ctx)) ||
        !ConvertCallArgument(ctx, &failure, GetIntType(ctx)) || !ConvertCallArgument(ctx, &scope, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, success, &ordering))
        report_warning(ctx->report, success->Loc, "success memory order argument to atomic operation is invalid");

    if (!IsValidAtomicOrdering(ctx, failure, &ordering) || ordering == 3 || ordering == 4)
        report_warning(ctx->report, failure->Loc, "failure memory order argument to atomic operation is invalid");

    CheckAtomicScope(ctx, scope);

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&expected->node, &expr->args);
    list_add_tail(&desired->node, &expr->args);
    list_add_tail(&weak->node, &expr->args);
    list_add_tail(&success->node, &expr->args);
    list_add_tail(&failure->node, &expr->args);
    list_add_tail(&scope->node, &expr->args);

    expr->type = GetBoolType(ctx);
    return true;
}

static bool CheckBuiltinScopedAtomicCompareExchange(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 7))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto expected = list_next_entry(ptr, node);
    auto desired = list_next_entry(expected, node);
    auto weak = list_next_entry(desired, node);
    auto success = list_next_entry(weak, node);
    auto failure = list_next_entry(success, node);
    auto scope = list_next_entry(failure, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    struct QualType *type = type_unqual(ctx, pointee);
    struct QualType *pointer = CreatePointerType(ctx, type);

    if (!ConvertCallArgument(ctx, &expected, pointer) || !ConvertCallArgument(ctx, &desired, ptr->type) ||
        !ConvertCallArgument(ctx, &weak, GetBoolType(ctx)) || !ConvertCallArgument(ctx, &success, GetIntType(ctx)) ||
        !ConvertCallArgument(ctx, &failure, GetIntType(ctx)) || !ConvertCallArgument(ctx, &scope, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, success, &ordering))
        report_warning(ctx->report, success->Loc, "success memory order argument to atomic operation is invalid");

    if (!IsValidAtomicOrdering(ctx, failure, &ordering) || ordering == 3 || ordering == 4)
        report_warning(ctx->report, failure->Loc, "failure memory order argument to atomic operation is invalid");

    CheckAtomicScope(ctx, scope);

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&expected->node, &expr->args);
    list_add_tail(&desired->node, &expr->args);
    list_add_tail(&weak->node, &expr->args);
    list_add_tail(&success->node, &expr->args);
    list_add_tail(&failure->node, &expr->args);
    list_add_tail(&scope->node, &expr->args);

    expr->type = GetBoolType(ctx);
    return true;
}

static bool CheckBuiltinScopedAtomicFetchAddSub(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 4))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);
    auto scope = list_next_entry(order, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    if (!IsIntegralType(canon) && !IsPointerType(canon) && !IsAtomicFloatingType(ctx, canon)) {
        report_error(
            ctx->report, expr->Loc,
            "address argument to atomic operation must be a pointer to integer, pointer or supported floating point type ('%T' invalid)",
            ptr->type);
        return false;
    }

    struct QualType *type = type_unqual(ctx, pointee);
    return CheckScopedAtomicFetchOperands(ctx, expr, ptr, type, value, order, scope);
}

static bool CheckBuiltinScopedAtomicFetchBitwise(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 4))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);
    auto scope = list_next_entry(order, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    if (!IsIntegralType(canon)) {
        report_error(ctx->report, expr->Loc,
                     "address argument to atomic operation must be a pointer to integer ('%T' invalid)", ptr->type);
        return false;
    }

    struct QualType *type = type_unqual(ctx, pointee);
    return CheckScopedAtomicFetchOperands(ctx, expr, ptr, type, value, order, scope);
}

static bool CheckBuiltinScopedAtomicFetchMinMax(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 4))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);
    auto scope = list_next_entry(order, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    if (!IsIntegralType(canon) && !IsAtomicFloatingType(ctx, canon)) {
        report_error(
            ctx->report, expr->Loc,
            "address argument to atomic operation must be a pointer to integer or supported floating point type ('%T' invalid)",
            ptr->type);
        return false;
    }

    struct QualType *type = type_unqual(ctx, pointee);
    return CheckScopedAtomicFetchOperands(ctx, expr, ptr, type, value, order, scope);
}

static bool CheckBuiltinScopedAtomicFetchFloatMinMax(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 4))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);
    auto scope = list_next_entry(order, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    if (!IsAtomicFloatingType(ctx, canon)) {
        report_error(ctx->report, expr->Loc,
                     "address argument to atomic operation must be a pointer to floating point type ('%T' invalid)",
                     ptr->type);
        return false;
    }

    struct QualType *type = type_unqual(ctx, pointee);
    return CheckScopedAtomicFetchOperands(ctx, expr, ptr, type, value, order, scope);
}

static void CheckHipAtomicScope(struct ASTContext *ctx, struct Expr *scope)
{
    struct ExprConstant *constant = expr_evaluate(ctx, scope);
    if (!IsIntegerConstant(constant))
        return;

    auto integral = container_of(constant, struct IntegerConstant, constant);
    if (mps_sign(integral->value) <= 0 || mps_log2(integral->value) >= 3 || mps_to_s64(integral->value) > 6) {
        report_error(ctx->report, scope->Loc, "synchronization scope argument to atomic operation is invalid");
    }
}

static bool CheckHipAtomicFetchOperands(struct ASTContext *ctx, struct CallExpr *expr, struct Expr *ptr,
                                        struct QualType *type, struct Expr *value, struct Expr *order,
                                        struct Expr *scope)
{
    struct Type *canon = type_canonical(type->base);
    struct QualType *operand = IsPointerType(canon) ? GetPtrdiffType(ctx) : type;

    if (!ConvertCallArgument(ctx, &value, operand) || !ConvertCallArgument(ctx, &order, GetIntType(ctx)) ||
        !ConvertCallArgument(ctx, &scope, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering))
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    CheckHipAtomicScope(ctx, scope);

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&value->node, &expr->args);
    list_add_tail(&order->node, &expr->args);
    list_add_tail(&scope->node, &expr->args);

    expr->type = type;
    return true;
}

static bool CheckBuiltinHipAtomicLoad(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 3))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto order = list_next_entry(ptr, node);
    auto scope = list_next_entry(order, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicObject(ctx, expr, ptr))
        return false;

    if (!ConvertCallArgument(ctx, &order, GetIntType(ctx)) || !ConvertCallArgument(ctx, &scope, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering) || ordering == 3 || ordering == 4)
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    CheckHipAtomicScope(ctx, scope);

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&order->node, &expr->args);
    list_add_tail(&scope->node, &expr->args);

    expr->type = type_unqual(ctx, pointee);
    return true;
}

static bool CheckBuiltinHipAtomicStore(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 4))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);
    auto scope = list_next_entry(order, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    struct QualType *type = type_unqual(ctx, pointee);
    if (!ConvertCallArgument(ctx, &value, type) || !ConvertCallArgument(ctx, &order, GetIntType(ctx)) ||
        !ConvertCallArgument(ctx, &scope, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering) || ordering == 1 || ordering == 2 || ordering == 4)
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    CheckHipAtomicScope(ctx, scope);

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&value->node, &expr->args);
    list_add_tail(&order->node, &expr->args);
    list_add_tail(&scope->node, &expr->args);

    return true;
}

static bool CheckBuiltinHipAtomicExchange(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 4))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);
    auto scope = list_next_entry(order, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    struct QualType *type = type_unqual(ctx, pointee);
    if (!ConvertCallArgument(ctx, &value, type) || !ConvertCallArgument(ctx, &order, GetIntType(ctx)) ||
        !ConvertCallArgument(ctx, &scope, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering))
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    CheckHipAtomicScope(ctx, scope);

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&value->node, &expr->args);
    list_add_tail(&order->node, &expr->args);
    list_add_tail(&scope->node, &expr->args);

    expr->type = type;
    return true;
}

static bool CheckBuiltinHipAtomicCompareExchange(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 6))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto expected = list_next_entry(ptr, node);
    auto desired = list_next_entry(expected, node);
    auto success = list_next_entry(desired, node);
    auto failure = list_next_entry(success, node);
    auto scope = list_next_entry(failure, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    struct QualType *type = type_unqual(ctx, pointee);
    struct QualType *pointer = CreatePointerType(ctx, type);

    if (!ConvertCallArgument(ctx, &expected, pointer) || !ConvertCallArgument(ctx, &desired, type) ||
        !ConvertCallArgument(ctx, &success, GetIntType(ctx)) || !ConvertCallArgument(ctx, &failure, GetIntType(ctx)) ||
        !ConvertCallArgument(ctx, &scope, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, success, &ordering))
        report_warning(ctx->report, success->Loc, "success memory order argument to atomic operation is invalid");

    if (!IsValidAtomicOrdering(ctx, failure, &ordering) || ordering == 3 || ordering == 4)
        report_warning(ctx->report, failure->Loc, "failure memory order argument to atomic operation is invalid");

    CheckHipAtomicScope(ctx, scope);

    if (IsBitIntType(canon)) {
        report_error(ctx->report, ptr->Loc, "argument to atomic builtin of type '_BitInt' is not supported");
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&expected->node, &expr->args);
    list_add_tail(&desired->node, &expr->args);
    list_add_tail(&success->node, &expr->args);
    list_add_tail(&failure->node, &expr->args);
    list_add_tail(&scope->node, &expr->args);

    expr->type = GetBoolType(ctx);
    return true;
}

static bool CheckBuiltinHipAtomicFetchAddSub(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 4))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);
    auto scope = list_next_entry(order, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    if (!IsIntegralType(canon) && !IsPointerType(canon) && !IsAtomicFloatingType(ctx, canon)) {
        report_error(
            ctx->report, expr->Loc,
            "address argument to atomic operation must be a pointer to integer, pointer or supported floating point type ('%T' invalid)",
            ptr->type);
        return false;
    }

    struct QualType *type = type_unqual(ctx, pointee);
    return CheckHipAtomicFetchOperands(ctx, expr, ptr, type, value, order, scope);
}

static bool CheckBuiltinHipAtomicFetchBitwise(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 4))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);
    auto scope = list_next_entry(order, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    if (!IsIntegralType(canon)) {
        report_error(ctx->report, expr->Loc,
                     "address argument to atomic operation must be a pointer to integer ('%T' invalid)", ptr->type);
        return false;
    }

    struct QualType *type = type_unqual(ctx, pointee);
    return CheckHipAtomicFetchOperands(ctx, expr, ptr, type, value, order, scope);
}

static bool CheckBuiltinHipAtomicFetchMinMax(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 4))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);
    auto scope = list_next_entry(order, node);

    if (!CheckAtomicPointer(ctx, expr, &ptr) || !CheckAtomicNonConst(ctx, expr, ptr) ||
        !CheckAtomicObject(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct Type *canon = type_canonical(pointee->base);

    if (!IsIntegralType(canon) && !IsAtomicFloatingType(ctx, canon)) {
        report_error(
            ctx->report, expr->Loc,
            "address argument to atomic operation must be a pointer to integer or supported floating point type ('%T' invalid)",
            ptr->type);
        return false;
    }

    struct QualType *type = type_unqual(ctx, pointee);
    return CheckHipAtomicFetchOperands(ctx, expr, ptr, type, value, order, scope);
}

static void CheckOpenCLAtomicScope(struct ASTContext *ctx, struct Expr *scope)
{
    struct ExprConstant *constant = expr_evaluate(ctx, scope);
    if (!IsIntegerConstant(constant))
        return;

    auto integral = container_of(constant, struct IntegerConstant, constant);
    if (mps_sign(integral->value) <= 0 || mps_log2(integral->value) >= 3 || mps_to_s64(integral->value) > 4) {
        report_error(ctx->report, scope->Loc, "synchronization scope argument to atomic operation is invalid");
    }
}

static bool CheckOpenCLAtomicFetchOperands(struct ASTContext *ctx, struct CallExpr *expr, struct Expr *ptr,
                                           struct QualType *type, struct Expr *value, struct Expr *order,
                                           struct Expr *scope)
{
    struct Type *canon = type_canonical(type->base);
    struct QualType *operand = IsPointerType(canon) ? GetPtrdiffType(ctx) : type;

    if (!ConvertCallArgument(ctx, &value, operand) || !ConvertCallArgument(ctx, &order, GetIntType(ctx)) ||
        !ConvertCallArgument(ctx, &scope, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering))
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    CheckOpenCLAtomicScope(ctx, scope);

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&value->node, &expr->args);
    list_add_tail(&order->node, &expr->args);
    list_add_tail(&scope->node, &expr->args);

    expr->type = type;
    return true;
}

static bool CheckBuiltinOpenCLAtomicLoad(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 3))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto order = list_next_entry(ptr, node);
    auto scope = list_next_entry(order, node);

    if (!CheckC11AtomicPointer(ctx, expr, &ptr))
        return false;

    if (!ConvertCallArgument(ctx, &order, GetIntType(ctx)) || !ConvertCallArgument(ctx, &scope, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering) || ordering == 3 || ordering == 4)
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    CheckOpenCLAtomicScope(ctx, scope);

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&order->node, &expr->args);
    list_add_tail(&scope->node, &expr->args);

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    expr->type = type_atomic_unqual(ctx, pointee);
    return true;
}

static bool CheckBuiltinOpenCLAtomicStore(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 4))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);
    auto scope = list_next_entry(order, node);

    if (!CheckC11AtomicPointer(ctx, expr, &ptr) || !CheckC11AtomicNonConst(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct QualType *unqual = type_atomic_unqual(ctx, pointee);

    if (!ConvertCallArgument(ctx, &value, unqual) || !ConvertCallArgument(ctx, &order, GetIntType(ctx)) ||
        !ConvertCallArgument(ctx, &scope, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering) || ordering == 1 || ordering == 2 || ordering == 4)
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    CheckOpenCLAtomicScope(ctx, scope);

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&value->node, &expr->args);
    list_add_tail(&order->node, &expr->args);
    list_add_tail(&scope->node, &expr->args);

    return true;
}

static bool CheckBuiltinOpenCLAtomicExchange(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 4))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);
    auto scope = list_next_entry(order, node);

    if (!CheckC11AtomicPointer(ctx, expr, &ptr) || !CheckC11AtomicNonConst(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct QualType *unqual = type_atomic_unqual(ctx, pointee);

    if (!ConvertCallArgument(ctx, &value, unqual) || !ConvertCallArgument(ctx, &order, GetIntType(ctx)) ||
        !ConvertCallArgument(ctx, &scope, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, order, &ordering))
        report_warning(ctx->report, order->Loc, "memory order argument to atomic operation is invalid");

    CheckOpenCLAtomicScope(ctx, scope);

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&value->node, &expr->args);
    list_add_tail(&order->node, &expr->args);
    list_add_tail(&scope->node, &expr->args);

    expr->type = unqual;
    return true;
}

static bool CheckBuiltinOpenCLAtomicCompareExchange(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 6))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto expected = list_next_entry(ptr, node);
    auto desired = list_next_entry(expected, node);
    auto success = list_next_entry(desired, node);
    auto failure = list_next_entry(success, node);
    auto scope = list_next_entry(failure, node);

    if (!CheckC11AtomicPointer(ctx, expr, &ptr) || !CheckC11AtomicNonConst(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct QualType *unqual = type_atomic_unqual(ctx, pointee);
    struct QualType *pointer = CreatePointerType(ctx, unqual);

    if (!ConvertCallArgument(ctx, &expected, pointer) || !ConvertCallArgument(ctx, &desired, unqual) ||
        !ConvertCallArgument(ctx, &success, GetIntType(ctx)) || !ConvertCallArgument(ctx, &failure, GetIntType(ctx)) ||
        !ConvertCallArgument(ctx, &scope, GetIntType(ctx)))
        return false;

    s64 ordering;
    if (!IsValidAtomicOrdering(ctx, success, &ordering))
        report_warning(ctx->report, success->Loc, "success memory order argument to atomic operation is invalid");

    if (!IsValidAtomicOrdering(ctx, failure, &ordering) || ordering == 3 || ordering == 4)
        report_warning(ctx->report, failure->Loc, "failure memory order argument to atomic operation is invalid");

    CheckOpenCLAtomicScope(ctx, scope);

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&ptr->node, &expr->args);
    list_add_tail(&expected->node, &expr->args);
    list_add_tail(&desired->node, &expr->args);
    list_add_tail(&success->node, &expr->args);
    list_add_tail(&failure->node, &expr->args);
    list_add_tail(&scope->node, &expr->args);

    expr->type = GetBoolType(ctx);
    return true;
}

static bool CheckBuiltinOpenCLAtomicFetchAddSub(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 4))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);
    auto scope = list_next_entry(order, node);

    if (!CheckC11AtomicPointer(ctx, expr, &ptr) || !CheckC11AtomicNonConst(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct QualType *unqual = type_atomic_unqual(ctx, pointee);

    struct Type *canon = type_canonical(unqual->base);
    if (!IsIntegralType(canon) && !IsPointerType(canon) && !IsAtomicFloatingType(ctx, canon)) {
        report_error(
            ctx->report, expr->Loc,
            "address argument to atomic operation must be a pointer to atomic integer, pointer or supported floating point type ('%T' invalid)",
            ptr->type);
        return false;
    }

    if (IsPointerType(canon)) {
        struct QualType *pointee = GetPointeeType(canon);
        if (!IsCompleteType(ctx, pointee->base)) {
            report_error(ctx->report, ptr->Loc, "incomplete type '%T' where a complete type is required", pointee);
            return false;
        }
    }

    return CheckOpenCLAtomicFetchOperands(ctx, expr, ptr, unqual, value, order, scope);
}

static bool CheckBuiltinOpenCLAtomicFetchBitwise(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 4))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);
    auto scope = list_next_entry(order, node);

    if (!CheckC11AtomicPointer(ctx, expr, &ptr) || !CheckC11AtomicNonConst(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct QualType *type = type_atomic_unqual(ctx, pointee);
    struct Type *canon = type_canonical(type->base);

    if (!IsIntegralType(canon)) {
        report_error(ctx->report, expr->Loc,
                     "address argument to atomic operation must be a pointer to atomic integer ('%T' invalid)",
                     ptr->type);
        return false;
    }

    return CheckOpenCLAtomicFetchOperands(ctx, expr, ptr, type, value, order, scope);
}

static bool CheckBuiltinOpenCLAtomicFetchMinMax(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 4))
        return false;

    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(ptr, node);
    auto order = list_next_entry(value, node);
    auto scope = list_next_entry(order, node);

    if (!CheckC11AtomicPointer(ctx, expr, &ptr) || !CheckC11AtomicNonConst(ctx, expr, ptr))
        return false;

    struct QualType *pointee = GetPointeeType(ptr->type->base);
    struct QualType *type = type_atomic_unqual(ctx, pointee);
    struct Type *canon = type_canonical(type->base);

    if (!IsIntegralType(canon) && !IsAtomicFloatingType(ctx, canon)) {
        report_error(
            ctx->report, expr->Loc,
            "address argument to atomic operation must be a pointer to atomic integer or supported floating point type ('%T' invalid)",
            ptr->type);
        return false;
    }

    return CheckOpenCLAtomicFetchOperands(ctx, expr, ptr, type, value, order, scope);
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

    struct ExprConstant *alignment = expr_evaluate(ctx, arg2);
    if (IsIntegerConstant(alignment)) {
        auto integral = container_of(alignment, struct IntegerConstant, constant);
        if (mps_sign(integral->value) <= 0) {
            report_error(ctx->report, arg2->Loc, "requested alignment must be 1 or greater");
            return false;
        }

        size_t bits = type_bitsof(ctx, canon);
        size_t width = max(bits, zu(integral->value.size));

        struct mps value = mps_signed(mps_extend(integral->value, width), false);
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

    struct ExprConstant *alignment = expr_evaluate(ctx, arg2);
    if (IsIntegerConstant(alignment)) {
        auto integral = container_of(alignment, struct IntegerConstant, constant);
        if (mps_sign(integral->value) <= 0) {
            report_error(ctx->report, arg2->Loc, "requested alignment must be 1 or greater");
            return false;
        }

        size_t bits = type_bitsof(ctx, canon);
        size_t width = max(bits, zu(integral->value.size));

        struct mps value = mps_signed(mps_extend(integral->value, width), false);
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

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsIntegerConstant(constant)) {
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

    struct ExprConstant *alignment = expr_evaluate(ctx, arg2);
    if (!IsIntegerConstant(alignment)) {
        report_error(ctx->report, arg2->Loc, "argument to '__builtin_assume_aligned' must be a constant integer");
        return false;
    }

    auto integral = container_of(alignment, struct IntegerConstant, constant);
    if (mps_sign(integral->value) <= 0 || mps_sign(mps_and(integral->value, mps_sub_imm_u(integral->value, 1)))) {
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

static bool CheckBuiltinElementwiseFloatingUnary(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 1))
        return false;

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    FunctionArrayLValueConversion(ctx, &arg);

    struct Type *canon = GetScalarType(arg->type->base);
    if (!IsFloatingType(canon)) {
        report_error(ctx->report, arg->Loc,
                     "1st argument must be a scalar or vector of floating-point types (was '%T')", arg->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg->node, &expr->args);

    expr->type = arg->type;
    return true;
}

static bool CheckBuiltinElementwiseFloatingBinary(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 2))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    FunctionArrayLValueConversion(ctx, &arg1);
    FunctionArrayLValueConversion(ctx, &arg2);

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

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg1->node, &expr->args);
    list_add_tail(&arg2->node, &expr->args);

    expr->type = arg1->type;
    return true;
}

static bool CheckBuiltinElementwiseLdexp(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 2))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    FunctionArrayLValueConversion(ctx, &arg1);
    E_UsualUnaryConversions(ctx, &arg2);

    struct Type *canon1 = type_canonical(arg1->type->base);
    struct Type *canon2 = type_canonical(arg2->type->base);

    struct Type *elem1 = GetScalarType(canon1);
    if (!IsFloatingType(elem1)) {
        report_error(ctx->report, arg1->Loc,
                     "1st argument must be a scalar or vector of floating-point types (was '%T')", arg1->type);
        return false;
    }

    struct Type *elem2 = GetScalarType(canon2);
    if (!IsIntegralType(elem2)) {
        report_error(ctx->report, arg2->Loc, "2nd argument must be a scalar or vector of integer types (was '%T')",
                     arg2->type);
        return false;
    }

    auto vector1 = container_of(canon1, struct VectorType, type);
    auto vector2 = container_of(canon2, struct VectorType, type);

    size_t count1 = IsVectorType(canon1) ? vector1->count : 0;
    size_t count2 = IsVectorType(canon2) ? vector2->count : 0;

    if (count1 != count2) {
        report_error(ctx->report, arg2->Loc, "vector operands do not have the same number of elements ('%T' and '%T')",
                     arg1->type, arg2->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg1->node, &expr->args);
    list_add_tail(&arg2->node, &expr->args);

    expr->type = arg1->type;
    return true;
}

static bool CheckBuiltinReduceIntegral(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 1))
        return false;

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    FunctionArrayLValueConversion(ctx, &arg);

    struct Type *canon = type_canonical(arg->type->base);
    struct Type *elem = GetScalarType(canon);

    if (!IsVectorType(canon) || !IsIntegralType(elem)) {
        report_error(ctx->report, arg->Loc, "1st argument must be a vector of integer types (was '%T')", arg->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg->node, &expr->args);

    auto vector = container_of(canon, struct VectorType, type);
    expr->type = vector->elem;
    return true;
}

static bool CheckBuiltinReduceMinMax(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 1))
        return false;

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    FunctionArrayLValueConversion(ctx, &arg);

    struct Type *canon = type_canonical(arg->type->base);
    if (!IsVectorType(canon)) {
        report_error(ctx->report, arg->Loc, "1st argument must be a vector type (was '%T')", arg->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg->node, &expr->args);

    auto vector = container_of(canon, struct VectorType, type);
    expr->type = vector->elem;
    return true;
}

static bool CheckBuiltinReduceFloating(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 1))
        return false;

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    FunctionArrayLValueConversion(ctx, &arg);

    struct Type *canon = type_canonical(arg->type->base);
    struct Type *elem = GetScalarType(canon);

    if (!IsVectorType(canon) || !IsFloatingType(elem)) {
        report_error(ctx->report, arg->Loc, "1st argument must be a vector of floating-point types (was '%T')",
                     arg->type);
        return false;
    }

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg->node, &expr->args);

    auto vector = container_of(canon, struct VectorType, type);
    expr->type = vector->elem;
    return true;
}

static bool CheckBuiltinReduceAssocFadd(struct ASTContext *ctx, struct CallExpr *expr)
{
    size_t num_args = list_count_nodes(&expr->args);
    if (!CheckArgCountRange(ctx, expr, 1, 2))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    FunctionArrayLValueConversion(ctx, &arg1);

    struct Type *canon = type_canonical(arg1->type->base);
    struct Type *elem = GetScalarType(canon);

    if (!IsVectorType(canon) || !IsFloatingType(elem)) {
        report_error(ctx->report, arg1->Loc, "1st argument must be a vector of floating-point types (was '%T')",
                     arg1->type);
        return false;
    }

    auto vector = container_of(canon, struct VectorType, type);

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg1->node, &expr->args);

    if (num_args == 2) {
        FunctionArrayLValueConversion(ctx, &arg2);

        struct Type *canon = type_canonical(arg2->type->base);
        if (!IsFloatingType(canon)) {
            report_error(ctx->report, arg2->Loc, "2nd argument must be a scalar floating-point type (was '%T')",
                         arg2->type);
            return false;
        }

        TryImplicitConversion(ctx, &arg2, vector->elem);
        list_add_tail(&arg2->node, &expr->args);
    }

    expr->type = vector->elem;
    return true;
}

static bool CheckBuiltinReduceInOrderFadd(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 2))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    FunctionArrayLValueConversion(ctx, &arg1);
    FunctionArrayLValueConversion(ctx, &arg2);

    struct Type *canon1 = type_canonical(arg1->type->base);
    struct Type *elem = GetScalarType(canon1);

    if (!IsVectorType(canon1) || !IsFloatingType(elem)) {
        report_error(ctx->report, arg1->Loc, "1st argument must be a vector of floating-point types (was '%T')",
                     arg1->type);
        return false;
    }

    struct Type *canon2 = type_canonical(arg2->type->base);
    if (!IsFloatingType(canon2)) {
        report_error(ctx->report, arg2->Loc, "2nd argument must be a scalar floating-point type (was '%T')",
                     arg2->type);
        return false;
    }

    auto vector = container_of(canon1, struct VectorType, type);
    TryImplicitConversion(ctx, &arg2, vector->elem);

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg1->node, &expr->args);
    list_add_tail(&arg2->node, &expr->args);

    expr->type = vector->elem;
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

    struct ExprConstant *alignment = expr_evaluate(ctx, arg2);
    if (IsIntegerConstant(alignment)) {
        auto integral = container_of(alignment, struct IntegerConstant, constant);
        if (mps_sign(integral->value) <= 0) {
            report_error(ctx->report, arg2->Loc, "requested alignment must be 1 or greater");
            return false;
        }

        size_t bits = type_bitsof(ctx, canon);
        size_t width = max(bits, zu(integral->value.size));

        struct mps value = mps_signed(mps_extend(integral->value, width), false);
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

    struct ExprConstant *constant = expr_evaluate(ctx, arg2);
    if (!IsIntegerConstant(constant)) {
        report_error(ctx->report, arg2->Loc, "argument to '__builtin_isfpclass' must be a constant integer");
        return false;
    }

    auto mask = container_of(constant, struct IntegerConstant, constant);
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

    struct ExprConstant *constant = expr_evaluate(ctx, arg1);
    if (!IsFloatingConstant(constant)) {
        report_error(
            ctx->report, arg1->Loc,
            "probability argument to __builtin_expect_with_probability must be constant floating-point expression");
        return false;
    }

    struct mps one = u64_to_mps(1);
    struct mpf minimum = f64_to_mpf(0.0, mpf_f64);
    struct mpf maximum = mps_to_mpf(one, mpf_f64);

    auto floating = container_of(constant, struct FloatingConstant, constant);
    if (!mpf_oge(floating->value, minimum) || !mpf_ole(floating->value, maximum)) {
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

    struct ExprConstant *constant = expr_evaluate(ctx, arg1);
    if (!IsIntegerConstant(constant)) {
        report_error(ctx->report, arg1->Loc, "argument to '%s' must be a constant integer", name);
        return false;
    }

    auto integral = container_of(constant, struct IntegerConstant, constant);
    if (mps_sign(integral->value) < 0 || mps_log2(integral->value) >= 2) {
        report_error(ctx->report, arg1->Loc, "argument value %I is outside the valid range [0, 3]", integral->value);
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
        struct Expr *arg = it;

        if (i++ >= num_params) {
            // todo: 6.5.3.3p6 promotes _Atomic(float) to double, since lvalue conversion yields float.
            // Clang decides the float promotion by the type before lvalue conversion and passes an atomic float as float,
            // so this temporarily follows Clang to keep the LLVM IR identical.

            struct Type *original = type_canonical(arg->type->base);
            FunctionArrayLValueConversion(ctx, &arg);

            struct Type *canon = type_canonical(arg->type->base);
            if (!IsErrorType(canon) && IsCompleteType(ctx, canon) && !IsPODType(ctx, canon)) {
                report_error(
                    ctx->report, arg->Loc,
                    "cannot pass object of non-POD type '%T' through variadic function; call will abort at runtime",
                    arg->type);
                return false;
            }

            struct QualType *promoted = UsualUnaryConversions(ctx, arg->type);
            if (IsBuiltinClass(original, Float)) {
                promoted = GetDoubleType(ctx);
            }

            TryImplicitConversion(ctx, &arg, promoted);
        } else {
            param = proto_next(ctx, param, type);

            if (!ConvertCallArgument(ctx, &arg, param))
                return false;
        }

        list_replace(&it->node, &arg->node);
    }

    return true;
}

static bool CheckBuiltinMemcpyInline(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 3))
        return false;

    auto len = list_last_entry(&expr->args, struct Expr, node);
    struct Type *canon = type_canonical(len->type->base);

    if (!CheckCallArguments(ctx, expr))
        return false;

    len = list_last_entry(&expr->args, struct Expr, node);
    struct ExprConstant *constant = expr_evaluate(ctx, len);

    if (!IsIntegralType(canon) || !IsIntegerConstant(constant)) {
        report_error(ctx->report, expr->Loc, "argument to '__builtin_memcpy_inline' must be a constant integer");
        return false;
    }

    return true;
}

static bool CheckBuiltinAllocaWithAlign(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 2))
        return false;

    auto alignment = list_last_entry(&expr->args, struct Expr, node);
    struct Type *canon = type_canonical(alignment->type->base);

    if (!CheckCallArguments(ctx, expr))
        return false;

    alignment = list_last_entry(&expr->args, struct Expr, node);
    struct ExprConstant *constant = expr_evaluate(ctx, alignment);

    if (!IsIntegralType(canon) || !IsIntegerConstant(constant)) {
        auto ref = container_of(expr->callee, struct DeclRefExpr, expr);
        report_error(ctx->report, expr->Loc, "argument to '%S' must be a constant integer", ref->decl->symbol);
        return false;
    }

    auto integral = container_of(constant, struct IntegerConstant, constant);
    struct mps value = integral->value;

    if (mps_sign(value) <= 0 || mps_sign(mps_and(value, mps_sub_imm_u(value, 1)))) {
        report_error(ctx->report, expr->Loc, "requested alignment is not a power of 2");
        return false;
    }

    if (mps_log2(value) < 3) {
        report_error(ctx->report, expr->Loc, "requested alignment must be 8 or greater");
        return false;
    }

    if (mps_log2(value) > 30) {
        report_error(ctx->report, expr->Loc, "requested alignment must be 2147483647 or smaller");
        return false;
    }

    return true;
}

static bool CheckBuiltinC23VAStart(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCountRange(ctx, expr, 1, 2))
        return false;

    return CheckCallArguments(ctx, expr);
}

static bool CheckBuiltinVAStart(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 2))
        return false;

    return CheckCallArguments(ctx, expr);
}

static bool CheckBuiltinMemsetInline(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 3))
        return false;

    auto len = list_last_entry(&expr->args, struct Expr, node);
    struct Type *canon = type_canonical(len->type->base);

    if (!CheckCallArguments(ctx, expr))
        return false;

    len = list_last_entry(&expr->args, struct Expr, node);
    struct ExprConstant *constant = expr_evaluate(ctx, len);

    if (!IsIntegralType(canon) || !IsIntegerConstant(constant)) {
        report_error(ctx->report, expr->Loc, "argument to '__builtin_memset_inline' must be a constant integer");
        return false;
    }

    return true;
}

static bool CheckBuiltinTriviallyRelocate(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (!CheckArgCount(ctx, expr, 3))
        return false;

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct QualType *dst = type_desugar(ctx, arg1->type);
    struct Type *canon = type_canonical(dst->base);

    if (!IsPointerType(canon) || (dst->quals & (TQ_CONST | TQ_VOLATILE | TQ_RESTRICT))) {
        report_error(ctx->report, arg1->Loc, "first argument to '__builtin_trivially_relocate' must be a pointer");
        return false;
    }

    struct QualType *pointee = GetPointeeType(dst->base);
    if (!IsCompleteType(ctx, pointee->base)) {
        report_error(ctx->report, expr->Loc, "incomplete type '%T' where a complete type is required", pointee);
        return false;
    }

    struct QualType *object = type_desugar(ctx, pointee);
    if (object->quals & TQ_CONST) {
        report_error(ctx->report, arg1->Loc, "first argument to '__builtin_trivially_relocate' must be non-const");
        return false;
    }

    if (!IsTriviallyRelocatableType(ctx, object->base)) {
        report_error(ctx->report, arg1->Loc, "first argument to '__builtin_trivially_relocate' must be relocatable");
        return false;
    }

    if (!type_equals(ctx, arg1->type, arg2->type)) {
        report_error(ctx->report, arg2->Loc,
                     "first and second arguments to '__builtin_trivially_relocate' must be of the same type");
        return false;
    }

    struct QualType *size = GetSizeType(ctx);
    if (!IsAssignmentCompatible(ctx, arg3, size->base)) {
        struct Expr *decayed = arg3;
        struct QualType *decay = FunctionArrayConversion(ctx, &decayed);

        struct Type *src = type_canonical(decay->base);
        if (IsPointerType(src)) {
            report_error(ctx->report, arg3->Loc, "incompatible pointer to integer conversion casting '%T' to type '%T'",
                         arg3->type, size);
            return false;
        }

        report_error(ctx->report, arg3->Loc, "casting '%T' to incompatible type '%T'", arg3->type, size);
        return false;
    }

    FunctionArrayLValueConversion(ctx, &arg1);
    FunctionArrayLValueConversion(ctx, &arg2);
    FunctionArrayLValueConversion(ctx, &arg3);
    TryImplicitConversion(ctx, &arg3, size);

    INIT_LIST_HEAD(&expr->args);
    list_add_tail(&arg1->node, &expr->args);
    list_add_tail(&arg2->node, &expr->args);
    list_add_tail(&arg3->node, &expr->args);

    expr->type = arg1->type;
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
    case BI__builtin_alloca_with_align:
    case BI__builtin_alloca_with_align_uninitialized:
        return CheckBuiltinAllocaWithAlign(ctx, expr);
    case BI__arithmetic_fence:
        return CheckBuiltinArithmeticFence(ctx, expr);
    case BI__builtin_assume_aligned:
        return CheckBuiltinAssumeAligned(ctx, expr);
    case BI__atomic_add_fetch:
        return CheckBuiltinAtomicFetchAddSub(ctx, expr);
    case BI__atomic_and_fetch:
        return CheckBuiltinAtomicFetchBitwise(ctx, expr);
    case BI__atomic_clear:
        return CheckBuiltinAtomicClear(ctx, expr);
    case BI__atomic_compare_exchange:
        return CheckBuiltinAtomicCompareExchange(ctx, expr);
    case BI__atomic_compare_exchange_n:
        return CheckBuiltinAtomicCompareExchangeN(ctx, expr);
    case BI__atomic_exchange:
        return CheckBuiltinAtomicExchange(ctx, expr);
    case BI__atomic_exchange_n:
        return CheckBuiltinAtomicExchangeN(ctx, expr);
    case BI__atomic_fetch_add:
        return CheckBuiltinAtomicFetchAddSub(ctx, expr);
    case BI__atomic_fetch_and:
        return CheckBuiltinAtomicFetchBitwise(ctx, expr);
    case BI__atomic_fetch_fmaximum:
    case BI__atomic_fetch_fmaximum_num:
    case BI__atomic_fetch_fminimum:
    case BI__atomic_fetch_fminimum_num:
        return CheckBuiltinAtomicFetchFloatMinMax(ctx, expr);
    case BI__atomic_fetch_max:
    case BI__atomic_fetch_min:
        return CheckBuiltinAtomicFetchMinMax(ctx, expr);
    case BI__atomic_fetch_nand:
    case BI__atomic_fetch_or:
        return CheckBuiltinAtomicFetchBitwise(ctx, expr);
    case BI__atomic_fetch_sub:
        return CheckBuiltinAtomicFetchAddSub(ctx, expr);
    case BI__atomic_fetch_udec:
    case BI__atomic_fetch_uinc:
    case BI__atomic_fetch_xor:
        return CheckBuiltinAtomicFetchBitwise(ctx, expr);
    case BI__atomic_load:
        return CheckBuiltinAtomicLoad(ctx, expr);
    case BI__atomic_load_n:
        return CheckBuiltinAtomicLoadN(ctx, expr);
    case BI__atomic_max_fetch:
    case BI__atomic_min_fetch:
        return CheckBuiltinAtomicFetchMinMax(ctx, expr);
    case BI__atomic_nand_fetch:
    case BI__atomic_or_fetch:
        return CheckBuiltinAtomicFetchBitwise(ctx, expr);
    case BI__atomic_store:
        return CheckBuiltinAtomicStore(ctx, expr);
    case BI__atomic_store_n:
        return CheckBuiltinAtomicStoreN(ctx, expr);
    case BI__atomic_sub_fetch:
        return CheckBuiltinAtomicFetchAddSub(ctx, expr);
    case BI__atomic_test_and_set:
        return CheckBuiltinAtomicTestAndSet(ctx, expr);
    case BI__atomic_xor_fetch:
        return CheckBuiltinAtomicFetchBitwise(ctx, expr);
    case BI__builtin_bitreverseg:
        return CheckBuiltinBitreverseg(ctx, expr);
    case BI__builtin_bswapg:
        return CheckBuiltinBswapg(ctx, expr);
    case BI__c11_atomic_compare_exchange_strong:
    case BI__c11_atomic_compare_exchange_weak:
        return CheckBuiltinC11AtomicCompareExchange(ctx, expr);
    case BI__c11_atomic_exchange:
        return CheckBuiltinC11AtomicExchange(ctx, expr);
    case BI__c11_atomic_fetch_add:
        return CheckBuiltinC11AtomicFetchAddSub(ctx, expr);
    case BI__c11_atomic_fetch_and:
        return CheckBuiltinC11AtomicFetchBitwise(ctx, expr);
    case BI__c11_atomic_fetch_max:
    case BI__c11_atomic_fetch_min:
        return CheckBuiltinC11AtomicFetchMinMax(ctx, expr);
    case BI__c11_atomic_fetch_nand:
    case BI__c11_atomic_fetch_or:
        return CheckBuiltinC11AtomicFetchBitwise(ctx, expr);
    case BI__c11_atomic_fetch_sub:
        return CheckBuiltinC11AtomicFetchAddSub(ctx, expr);
    case BI__c11_atomic_fetch_xor:
        return CheckBuiltinC11AtomicFetchBitwise(ctx, expr);
    case BI__c11_atomic_init:
        return CheckBuiltinC11AtomicInit(ctx, expr);
    case BI__c11_atomic_load:
        return CheckBuiltinC11AtomicLoad(ctx, expr);
    case BI__c11_atomic_store:
        return CheckBuiltinC11AtomicStore(ctx, expr);
    case BI__builtin_c23_va_start:
        return CheckBuiltinC23VAStart(ctx, expr);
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
    case BI__builtin_elementwise_acos:
        return CheckBuiltinElementwiseFloatingUnary(ctx, expr);
    case BI__builtin_elementwise_add_sat:
    case BI__builtin_elementwise_sub_sat:
        return CheckBuiltinElementwiseSaturate(ctx, expr);
    case BI__builtin_elementwise_asin:
    case BI__builtin_elementwise_atan:
        return CheckBuiltinElementwiseFloatingUnary(ctx, expr);
    case BI__builtin_elementwise_atan2:
        return CheckBuiltinElementwiseFloatingBinary(ctx, expr);
    case BI__builtin_elementwise_bitreverse:
        return CheckBuiltinElementwiseBitreverse(ctx, expr);
    case BI__builtin_elementwise_canonicalize:
    case BI__builtin_elementwise_ceil:
        return CheckBuiltinElementwiseFloatingUnary(ctx, expr);
    case BI__builtin_elementwise_clmul:
        return CheckBuiltinElementwiseClmul(ctx, expr);
    case BI__builtin_elementwise_clzg:
    case BI__builtin_elementwise_ctzg:
        return CheckBuiltinElementwiseCountZero(ctx, expr);
    case BI__builtin_elementwise_copysign:
        return CheckBuiltinElementwiseFloatingBinary(ctx, expr);
    case BI__builtin_elementwise_cos:
    case BI__builtin_elementwise_cosh:
    case BI__builtin_elementwise_exp:
    case BI__builtin_elementwise_exp10:
    case BI__builtin_elementwise_exp2:
    case BI__builtin_elementwise_floor:
        return CheckBuiltinElementwiseFloatingUnary(ctx, expr);
    case BI__builtin_elementwise_fma:
        return CheckBuiltinElementwiseFma(ctx, expr);
    case BI__builtin_elementwise_fmod:
        return CheckBuiltinElementwiseFloatingBinary(ctx, expr);
    case BI__builtin_elementwise_fshl:
    case BI__builtin_elementwise_fshr:
        return CheckBuiltinElementwiseFunnelShift(ctx, expr);
    case BI__builtin_elementwise_ldexp:
        return CheckBuiltinElementwiseLdexp(ctx, expr);
    case BI__builtin_elementwise_log:
    case BI__builtin_elementwise_log10:
    case BI__builtin_elementwise_log2:
        return CheckBuiltinElementwiseFloatingUnary(ctx, expr);
    case BI__builtin_elementwise_max:
        return CheckBuiltinElementwiseMinMax(ctx, expr);
    case BI__builtin_elementwise_maximum:
    case BI__builtin_elementwise_maximumnum:
    case BI__builtin_elementwise_maxnum:
        return CheckBuiltinElementwiseFloatingBinary(ctx, expr);
    case BI__builtin_elementwise_min:
        return CheckBuiltinElementwiseMinMax(ctx, expr);
    case BI__builtin_elementwise_minimum:
    case BI__builtin_elementwise_minimumnum:
    case BI__builtin_elementwise_minnum:
        return CheckBuiltinElementwiseFloatingBinary(ctx, expr);
    case BI__builtin_elementwise_nearbyint:
        return CheckBuiltinElementwiseFloatingUnary(ctx, expr);
    case BI__builtin_elementwise_pdep:
        return CheckBuiltinElementwisePdep(ctx, expr);
    case BI__builtin_elementwise_pext:
        return CheckBuiltinElementwisePext(ctx, expr);
    case BI__builtin_elementwise_popcount:
        return CheckBuiltinElementwisePopcount(ctx, expr);
    case BI__builtin_elementwise_pow:
        return CheckBuiltinElementwiseFloatingBinary(ctx, expr);
    case BI__builtin_elementwise_rint:
    case BI__builtin_elementwise_round:
    case BI__builtin_elementwise_roundeven:
    case BI__builtin_elementwise_sin:
    case BI__builtin_elementwise_sinh:
    case BI__builtin_elementwise_sqrt:
    case BI__builtin_elementwise_tan:
    case BI__builtin_elementwise_tanh:
    case BI__builtin_elementwise_trunc:
        return CheckBuiltinElementwiseFloatingUnary(ctx, expr);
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
    case BI__builtin_memcpy_inline:
        return CheckBuiltinMemcpyInline(ctx, expr);
    case BI__builtin_memset_inline:
        return CheckBuiltinMemsetInline(ctx, expr);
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
    case BI__builtin_reduce_add:
    case BI__builtin_reduce_and:
        return CheckBuiltinReduceIntegral(ctx, expr);
    case BI__builtin_reduce_assoc_fadd:
        return CheckBuiltinReduceAssocFadd(ctx, expr);
    case BI__builtin_reduce_in_order_fadd:
        return CheckBuiltinReduceInOrderFadd(ctx, expr);
    case BI__builtin_reduce_max:
        return CheckBuiltinReduceMinMax(ctx, expr);
    case BI__builtin_reduce_maximum:
        return CheckBuiltinReduceFloating(ctx, expr);
    case BI__builtin_reduce_min:
        return CheckBuiltinReduceMinMax(ctx, expr);
    case BI__builtin_reduce_minimum:
        return CheckBuiltinReduceFloating(ctx, expr);
    case BI__builtin_reduce_mul:
    case BI__builtin_reduce_or:
    case BI__builtin_reduce_xor:
        return CheckBuiltinReduceIntegral(ctx, expr);
    case BI__hip_atomic_compare_exchange_strong:
    case BI__hip_atomic_compare_exchange_weak:
        return CheckBuiltinHipAtomicCompareExchange(ctx, expr);
    case BI__hip_atomic_exchange:
        return CheckBuiltinHipAtomicExchange(ctx, expr);
    case BI__hip_atomic_fetch_add:
        return CheckBuiltinHipAtomicFetchAddSub(ctx, expr);
    case BI__hip_atomic_fetch_and:
        return CheckBuiltinHipAtomicFetchBitwise(ctx, expr);
    case BI__hip_atomic_fetch_max:
    case BI__hip_atomic_fetch_min:
        return CheckBuiltinHipAtomicFetchMinMax(ctx, expr);
    case BI__hip_atomic_fetch_or:
        return CheckBuiltinHipAtomicFetchBitwise(ctx, expr);
    case BI__hip_atomic_fetch_sub:
        return CheckBuiltinHipAtomicFetchAddSub(ctx, expr);
    case BI__hip_atomic_fetch_xor:
        return CheckBuiltinHipAtomicFetchBitwise(ctx, expr);
    case BI__hip_atomic_load:
        return CheckBuiltinHipAtomicLoad(ctx, expr);
    case BI__hip_atomic_store:
        return CheckBuiltinHipAtomicStore(ctx, expr);
    case BI__opencl_atomic_compare_exchange_strong:
    case BI__opencl_atomic_compare_exchange_weak:
        return CheckBuiltinOpenCLAtomicCompareExchange(ctx, expr);
    case BI__opencl_atomic_exchange:
        return CheckBuiltinOpenCLAtomicExchange(ctx, expr);
    case BI__opencl_atomic_fetch_add:
        return CheckBuiltinOpenCLAtomicFetchAddSub(ctx, expr);
    case BI__opencl_atomic_fetch_and:
        return CheckBuiltinOpenCLAtomicFetchBitwise(ctx, expr);
    case BI__opencl_atomic_fetch_max:
    case BI__opencl_atomic_fetch_min:
        return CheckBuiltinOpenCLAtomicFetchMinMax(ctx, expr);
    case BI__opencl_atomic_fetch_or:
        return CheckBuiltinOpenCLAtomicFetchBitwise(ctx, expr);
    case BI__opencl_atomic_fetch_sub:
        return CheckBuiltinOpenCLAtomicFetchAddSub(ctx, expr);
    case BI__opencl_atomic_fetch_xor:
        return CheckBuiltinOpenCLAtomicFetchBitwise(ctx, expr);
    case BI__opencl_atomic_init:
        return CheckBuiltinC11AtomicInit(ctx, expr);
    case BI__opencl_atomic_load:
        return CheckBuiltinOpenCLAtomicLoad(ctx, expr);
    case BI__opencl_atomic_store:
        return CheckBuiltinOpenCLAtomicStore(ctx, expr);
    case BI__scoped_atomic_add_fetch:
        return CheckBuiltinScopedAtomicFetchAddSub(ctx, expr);
    case BI__scoped_atomic_and_fetch:
        return CheckBuiltinScopedAtomicFetchBitwise(ctx, expr);
    case BI__scoped_atomic_compare_exchange:
        return CheckBuiltinScopedAtomicCompareExchange(ctx, expr);
    case BI__scoped_atomic_compare_exchange_n:
        return CheckBuiltinScopedAtomicCompareExchangeN(ctx, expr);
    case BI__scoped_atomic_exchange:
        return CheckBuiltinScopedAtomicExchange(ctx, expr);
    case BI__scoped_atomic_exchange_n:
        return CheckBuiltinScopedAtomicExchangeN(ctx, expr);
    case BI__scoped_atomic_fetch_add:
        return CheckBuiltinScopedAtomicFetchAddSub(ctx, expr);
    case BI__scoped_atomic_fetch_and:
        return CheckBuiltinScopedAtomicFetchBitwise(ctx, expr);
    case BI__scoped_atomic_fetch_fmaximum:
    case BI__scoped_atomic_fetch_fmaximum_num:
    case BI__scoped_atomic_fetch_fminimum:
    case BI__scoped_atomic_fetch_fminimum_num:
        return CheckBuiltinScopedAtomicFetchFloatMinMax(ctx, expr);
    case BI__scoped_atomic_fetch_max:
    case BI__scoped_atomic_fetch_min:
        return CheckBuiltinScopedAtomicFetchMinMax(ctx, expr);
    case BI__scoped_atomic_fetch_nand:
    case BI__scoped_atomic_fetch_or:
        return CheckBuiltinScopedAtomicFetchBitwise(ctx, expr);
    case BI__scoped_atomic_fetch_sub:
        return CheckBuiltinScopedAtomicFetchAddSub(ctx, expr);
    case BI__scoped_atomic_fetch_udec:
    case BI__scoped_atomic_fetch_uinc:
    case BI__scoped_atomic_fetch_xor:
        return CheckBuiltinScopedAtomicFetchBitwise(ctx, expr);
    case BI__scoped_atomic_load:
        return CheckBuiltinScopedAtomicLoad(ctx, expr);
    case BI__scoped_atomic_load_n:
        return CheckBuiltinScopedAtomicLoadN(ctx, expr);
    case BI__scoped_atomic_max_fetch:
    case BI__scoped_atomic_min_fetch:
        return CheckBuiltinScopedAtomicFetchMinMax(ctx, expr);
    case BI__scoped_atomic_nand_fetch:
    case BI__scoped_atomic_or_fetch:
        return CheckBuiltinScopedAtomicFetchBitwise(ctx, expr);
    case BI__scoped_atomic_store:
        return CheckBuiltinScopedAtomicStore(ctx, expr);
    case BI__scoped_atomic_store_n:
        return CheckBuiltinScopedAtomicStoreN(ctx, expr);
    case BI__scoped_atomic_sub_fetch:
        return CheckBuiltinScopedAtomicFetchAddSub(ctx, expr);
    case BI__scoped_atomic_xor_fetch:
        return CheckBuiltinScopedAtomicFetchBitwise(ctx, expr);
    case BI__builtin_signbit:
        return CheckBuiltinFloatClassification(ctx, expr);
    case BI__builtin_stdarg_start:
        return CheckBuiltinVAStart(ctx, expr);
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
    case BI__sync_add_and_fetch:
    case BI__sync_add_and_fetch_1:
    case BI__sync_add_and_fetch_2:
    case BI__sync_add_and_fetch_4:
    case BI__sync_add_and_fetch_8:
    case BI__sync_add_and_fetch_16:
    case BI__sync_and_and_fetch:
    case BI__sync_and_and_fetch_1:
    case BI__sync_and_and_fetch_2:
    case BI__sync_and_and_fetch_4:
    case BI__sync_and_and_fetch_8:
    case BI__sync_and_and_fetch_16:
        return CheckBuiltinSyncFetch(ctx, expr);
    case BI__sync_bool_compare_and_swap:
    case BI__sync_bool_compare_and_swap_1:
    case BI__sync_bool_compare_and_swap_2:
    case BI__sync_bool_compare_and_swap_4:
    case BI__sync_bool_compare_and_swap_8:
    case BI__sync_bool_compare_and_swap_16:
        return CheckBuiltinSyncBoolCompareAndSwap(ctx, expr);
    case BI__sync_fetch_and_add:
    case BI__sync_fetch_and_add_1:
    case BI__sync_fetch_and_add_2:
    case BI__sync_fetch_and_add_4:
    case BI__sync_fetch_and_add_8:
    case BI__sync_fetch_and_add_16:
    case BI__sync_fetch_and_and:
    case BI__sync_fetch_and_and_1:
    case BI__sync_fetch_and_and_2:
    case BI__sync_fetch_and_and_4:
    case BI__sync_fetch_and_and_8:
    case BI__sync_fetch_and_and_16:
        return CheckBuiltinSyncFetch(ctx, expr);
    case BI__sync_fetch_and_nand:
    case BI__sync_fetch_and_nand_1:
    case BI__sync_fetch_and_nand_2:
    case BI__sync_fetch_and_nand_4:
    case BI__sync_fetch_and_nand_8:
    case BI__sync_fetch_and_nand_16:
        return CheckBuiltinSyncFetchNand(ctx, expr);
    case BI__sync_fetch_and_or:
    case BI__sync_fetch_and_or_1:
    case BI__sync_fetch_and_or_2:
    case BI__sync_fetch_and_or_4:
    case BI__sync_fetch_and_or_8:
    case BI__sync_fetch_and_or_16:
    case BI__sync_fetch_and_sub:
    case BI__sync_fetch_and_sub_1:
    case BI__sync_fetch_and_sub_2:
    case BI__sync_fetch_and_sub_4:
    case BI__sync_fetch_and_sub_8:
    case BI__sync_fetch_and_sub_16:
    case BI__sync_fetch_and_xor:
    case BI__sync_fetch_and_xor_1:
    case BI__sync_fetch_and_xor_2:
    case BI__sync_fetch_and_xor_4:
    case BI__sync_fetch_and_xor_8:
    case BI__sync_fetch_and_xor_16:
        return CheckBuiltinSyncFetch(ctx, expr);
    case BI__sync_lock_release:
    case BI__sync_lock_release_1:
    case BI__sync_lock_release_2:
    case BI__sync_lock_release_4:
    case BI__sync_lock_release_8:
    case BI__sync_lock_release_16:
        return CheckBuiltinSyncLockRelease(ctx, expr);
    case BI__sync_lock_test_and_set:
    case BI__sync_lock_test_and_set_1:
    case BI__sync_lock_test_and_set_2:
    case BI__sync_lock_test_and_set_4:
    case BI__sync_lock_test_and_set_8:
    case BI__sync_lock_test_and_set_16:
        return CheckBuiltinSyncFetch(ctx, expr);
    case BI__sync_nand_and_fetch:
    case BI__sync_nand_and_fetch_1:
    case BI__sync_nand_and_fetch_2:
    case BI__sync_nand_and_fetch_4:
    case BI__sync_nand_and_fetch_8:
    case BI__sync_nand_and_fetch_16:
        return CheckBuiltinSyncFetchNand(ctx, expr);
    case BI__sync_or_and_fetch:
    case BI__sync_or_and_fetch_1:
    case BI__sync_or_and_fetch_2:
    case BI__sync_or_and_fetch_4:
    case BI__sync_or_and_fetch_8:
    case BI__sync_or_and_fetch_16:
    case BI__sync_sub_and_fetch:
    case BI__sync_sub_and_fetch_1:
    case BI__sync_sub_and_fetch_2:
    case BI__sync_sub_and_fetch_4:
    case BI__sync_sub_and_fetch_8:
    case BI__sync_sub_and_fetch_16:
    case BI__sync_swap:
    case BI__sync_swap_1:
    case BI__sync_swap_2:
    case BI__sync_swap_4:
    case BI__sync_swap_8:
    case BI__sync_swap_16:
        return CheckBuiltinSyncFetch(ctx, expr);
    case BI__sync_val_compare_and_swap:
    case BI__sync_val_compare_and_swap_1:
    case BI__sync_val_compare_and_swap_2:
    case BI__sync_val_compare_and_swap_4:
    case BI__sync_val_compare_and_swap_8:
    case BI__sync_val_compare_and_swap_16:
        return CheckBuiltinSyncValCompareAndSwap(ctx, expr);
    case BI__sync_xor_and_fetch:
    case BI__sync_xor_and_fetch_1:
    case BI__sync_xor_and_fetch_2:
    case BI__sync_xor_and_fetch_4:
    case BI__sync_xor_and_fetch_8:
    case BI__sync_xor_and_fetch_16:
        return CheckBuiltinSyncFetch(ctx, expr);
    case BI__builtin_trivially_relocate:
        return CheckBuiltinTriviallyRelocate(ctx, expr);
    case BI__builtin_va_start:
        return CheckBuiltinVAStart(ctx, expr);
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

static bool fortified_object_size(struct ASTContext *ctx, struct Expr *dst, struct mps *result)
{
    size_t size = expr_object_size(ctx, dst);
    if (!size)
        return false;

    *result = u64_to_mps(size);
    return true;
}

static bool fortified_explicit_size(struct ASTContext *ctx, struct Expr *size, struct mps *result)
{
    struct ExprConstant *constant = expr_evaluate(ctx, size);
    if (!IsIntegerConstant(constant))
        return false;

    auto integral = container_of(constant, struct IntegerConstant, constant);
    *result = integral->value;
    return true;
}

static struct sv fortified_function_name(struct CallExpr *expr)
{
    auto ref = container_of(expr->callee, struct DeclRefExpr, expr);
    struct sv symbol = ref->decl->symbol;

    struct sv chk_prefix = sv("__builtin___");
    if (!sv_strncmp(symbol.data, chk_prefix)) {
        size_t suffix = strlen("_chk");
        return sv_slice(symbol, chk_prefix.size, symbol.size - suffix);
    }

    struct sv prefix = sv("__builtin_");
    if (!sv_strncmp(symbol.data, prefix))
        return sv_slice(symbol, prefix.size, symbol.size);

    return symbol;
}

static void CheckFortifiedSizeOverflow(struct ASTContext *ctx, struct CallExpr *expr, struct Expr *len,
                                       struct mps bound)
{
    struct mps access;
    if (!fortified_explicit_size(ctx, len, &access) || mps_cmp(access, bound) <= 0)
        return;

    struct sv name = fortified_function_name(expr);
    report_warning(ctx->report, expr->Loc,
                   "'%S' will always overflow; destination buffer has size %I, but size argument is %I", name, bound,
                   access);
}

static void CheckFortifiedSizeMismatch(struct ASTContext *ctx, struct CallExpr *expr, struct Expr *len,
                                       struct mps bound)
{
    struct mps access;
    if (!fortified_explicit_size(ctx, len, &access) || mps_cmp(access, bound) <= 0)
        return;

    struct sv name = fortified_function_name(expr);
    report_warning(ctx->report, expr->Loc,
                   "'%S' size argument is too large; destination buffer has size %I, but size argument is %I", name,
                   bound, access);
}

static void CheckFortifiedStrlenOverflow(struct ASTContext *ctx, struct CallExpr *expr, struct Expr *src,
                                         struct mps bound)
{
    u64 length;
    if (!expr_evaluate_strlen(ctx, src, &length))
        return;

    struct mps access = u64_to_mps(length + 1);
    if (mps_cmp(access, bound) <= 0)
        return;

    struct sv name = fortified_function_name(expr);
    report_warning(
        ctx->report, expr->Loc,
        "'%S' will always overflow; destination buffer has size %I, but the source string has length %I (including NUL byte)",
        name, bound, access);
}

static void CheckFortifiedBuiltinMemoryFunction(struct ASTContext *ctx, struct CallExpr *expr)
{
    enum BuiltinFunctionClass builtin = expr_builtin_function(expr->callee);
    switch (builtin) {
    case BI__builtin___memccpy_chk: {
        auto dst = list_first_entry(&expr->args, struct Expr, node);
        auto src = list_next_entry(dst, node);
        auto value = list_next_entry(src, node);
        auto len = list_next_entry(value, node);
        auto size = list_next_entry(len, node);

        struct mps bound;
        if (fortified_explicit_size(ctx, size, &bound)) {
            CheckFortifiedSizeOverflow(ctx, expr, len, bound);
        }

        return;
    }

    case BI__builtin___memcpy_chk:
    case BI__builtin___memmove_chk:
    case BI__builtin___mempcpy_chk:
    case BI__builtin___memset_chk:
    case BI__builtin___stpncpy_chk:
    case BI__builtin___strlcat_chk:
    case BI__builtin___strlcpy_chk:
    case BI__builtin___strncat_chk:
    case BI__builtin___strncpy_chk: {
        auto dst = list_first_entry(&expr->args, struct Expr, node);
        auto src = list_next_entry(dst, node);
        auto len = list_next_entry(src, node);
        auto size = list_next_entry(len, node);

        struct mps bound;
        if (fortified_explicit_size(ctx, size, &bound)) {
            CheckFortifiedSizeOverflow(ctx, expr, len, bound);
        }

        return;
    }

    case BI__builtin___snprintf_chk:
    case BI__builtin___vsnprintf_chk: {
        auto dst = list_first_entry(&expr->args, struct Expr, node);
        auto len = list_next_entry(dst, node);
        auto flag = list_next_entry(len, node);
        auto size = list_next_entry(flag, node);

        struct mps bound;
        if (fortified_explicit_size(ctx, size, &bound)) {
            CheckFortifiedSizeOverflow(ctx, expr, len, bound);
        }

        return;
    }

    case BI__builtin___stpcpy_chk:
    case BI__builtin___strcat_chk:
    case BI__builtin___strcpy_chk: {
        auto dst = list_first_entry(&expr->args, struct Expr, node);
        auto src = list_next_entry(dst, node);
        auto size = list_next_entry(src, node);

        struct mps bound;
        if (fortified_explicit_size(ctx, size, &bound))
            CheckFortifiedStrlenOverflow(ctx, expr, src, bound);

        return;
    }

    case BI__builtin_bcopy: {
        auto src = list_first_entry(&expr->args, struct Expr, node);
        auto dst = list_next_entry(src, node);
        auto len = list_next_entry(dst, node);

        struct mps bound;
        if (fortified_object_size(ctx, dst, &bound)) {
            CheckFortifiedSizeOverflow(ctx, expr, len, bound);
        }

        return;
    }

    case BI__builtin_bzero: {
        auto dst = list_first_entry(&expr->args, struct Expr, node);
        auto len = list_next_entry(dst, node);

        struct mps bound;
        if (fortified_object_size(ctx, dst, &bound)) {
            CheckFortifiedSizeOverflow(ctx, expr, len, bound);
        }

        return;
    }

    case BI__builtin_memcpy:
    case BImemcpy:
    case BI__builtin_memmove:
    case BImemmove:
    case BI__builtin_mempcpy:
    case BI__builtin_memset:
    case BImemset: {
        auto dst = list_first_entry(&expr->args, struct Expr, node);
        auto src = list_next_entry(dst, node);
        auto len = list_next_entry(src, node);

        struct mps bound;
        if (fortified_object_size(ctx, dst, &bound)) {
            CheckFortifiedSizeOverflow(ctx, expr, len, bound);
        }

        return;
    }

    case BI__builtin_snprintf:
    case BIsnprintf:
    case BI__builtin_vsnprintf:
    case BIvsnprintf: {
        auto dst = list_first_entry(&expr->args, struct Expr, node);
        auto len = list_next_entry(dst, node);

        struct mps bound;
        if (fortified_object_size(ctx, dst, &bound)) {
            CheckFortifiedSizeMismatch(ctx, expr, len, bound);
        }

        return;
    }

    case BI__builtin_stpcpy:
    case BI__builtin_strcat:
    case BIstrcat:
    case BI__builtin_strcpy:
    case BIstrcpy: {
        auto dst = list_first_entry(&expr->args, struct Expr, node);
        auto src = list_next_entry(dst, node);

        struct mps bound;
        if (fortified_object_size(ctx, dst, &bound)) {
            CheckFortifiedStrlenOverflow(ctx, expr, src, bound);
        }

        return;
    }

    case BI__builtin_stpncpy:
    case BI__builtin_strncat:
    case BIstrncat:
    case BI__builtin_strncpy:
    case BIstrncpy: {
        auto dst = list_first_entry(&expr->args, struct Expr, node);
        auto src = list_next_entry(dst, node);
        auto len = list_next_entry(src, node);

        struct mps bound;
        if (fortified_object_size(ctx, dst, &bound)) {
            CheckFortifiedSizeMismatch(ctx, expr, len, bound);
        }

        return;
    }

    default:
        return;
    }
}

struct Expr *CreateCallExpr(struct ASTContext *ctx, struct SrcLoc Loc, struct Expr *callee, struct list_head *args)
{
    if (IsErrorType(callee->type->base))
        return CreateRecoveryExpr(ctx, Loc);

    struct Type *canon = type_canonical(callee->type->base);
    if (!IsFunctionProtoType(canon)) {
        LValueConversion(ctx, &callee);
        canon = type_canonical(callee->type->base);
    }

    if (IsPointerType(canon)) {
        struct QualType *pointee = GetPointeeType(callee->type->base);
        canon = type_canonical(pointee->base);
    }

    if (!IsFunctionProtoType(canon)) {
        report_error(ctx->report, callee->Loc, "called object type '%T' is not a function or function pointer",
                     callee->type);
        return CreateRecoveryExpr(ctx, Loc);
    }

    auto function = container_of(canon, struct FunctionProtoType, type);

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

    CheckFortifiedBuiltinMemoryFunction(ctx, new);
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
