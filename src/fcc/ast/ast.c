#include "ast.h"

#include "ast_expr.h"
#include "ast_type.h"

#include "linux/minmax.h"
#include "linux/overflow.h"

#include <assert.h>
#include <string.h>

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

static inline void InitExprConstant(struct ExprConstant *constant, enum ExprConstantClass kind)
{
    constant->kind = kind;
}

struct ExprConstant *CreateInvalidConstant(struct ASTContext *ctx)
{
    struct ExprConstant *new = arena_bump(&ctx->arena, sizeof *new);
    InitExprConstant(new, InvalidConstant);
    return new;
}

struct ExprConstant *CreateIntegerConstant(struct ASTContext *ctx, struct mps value)
{
    struct IntegerConstant *new = arena_bump(&ctx->arena, sizeof(struct IntegerConstant));
    InitExprConstant(&new->constant, IntegerConstant);
    new->value = value;
    return &new->constant;
}

static inline struct ExprConstant *CreateIntegerConstantAs(struct ASTContext *ctx, struct Type *type, struct mps value)
{
    return CreateIntegerConstant(ctx, type_normalize_integer(ctx, type, value));
}

struct IntegerConstant *expr_evaluate_integer(struct ASTContext *ctx, struct Expr *expr)
{
    struct Type *canon = type_canonical(expr->type->base);
    if (!IsIntegralType(canon)) {
        report_error(ctx->report, expr->Loc, "integer constant expression must have integer type, not '%T'",
                     expr->type);
        return nullptr;
    }

    struct ExprConstant *constant = expr_evaluate(ctx, expr);
    if (!IsIntegerConstant(constant)) {
        report_error(ctx->report, expr->Loc, "expression is not an integer constant expression");
        return nullptr;
    }

    return container_of(constant, struct IntegerConstant, constant);
}

bool integer_constant_equals(struct IntegerConstant *a, struct IntegerConstant *b)
{
    if (mps_sign(a->value) != mps_sign(b->value))
        return false;

    struct mps lhs = mps_extend(a->value, 128);
    struct mps rhs = mps_extend(b->value, 128);
    return mpi_eq(lhs.mpi, rhs.mpi);
}

struct ExprConstant *CreateFloatingConstant(struct ASTContext *ctx, struct mpf value)
{
    struct FloatingConstant *new = arena_bump(&ctx->arena, sizeof(struct FloatingConstant));
    InitExprConstant(&new->constant, FloatingConstant);
    new->value = value;
    return &new->constant;
}

struct ExprConstant *CreateComplexIntegerConstant(struct ASTContext *ctx, struct mps real, struct mps imag)
{
    assert(real.size == imag.size && real.sign == imag.sign);

    struct ComplexIntegerConstant *new = arena_bump(&ctx->arena, sizeof *new);
    InitExprConstant(&new->constant, ComplexIntegerConstant);
    new->real = real;
    new->imag = imag;
    return &new->constant;
}

struct ExprConstant *CreateComplexFloatingConstant(struct ASTContext *ctx, struct mpf real, struct mpf imag)
{
    assert(real.exponent.size == imag.exponent.size && real.mantissa.size == imag.mantissa.size);

    struct ComplexFloatingConstant *new = arena_bump(&ctx->arena, sizeof *new);
    InitExprConstant(&new->constant, ComplexFloatingConstant);
    new->real = real;
    new->imag = imag;
    return &new->constant;
}

struct ExprConstant *CreateStringConstant(struct ASTContext *ctx, struct sv value, size_t offset)
{
    struct StringConstant *new = arena_bump(&ctx->arena, sizeof *new);
    InitExprConstant(&new->constant, StringConstant);
    new->value = value;
    new->offset = offset;
    return &new->constant;
}

struct ExprConstant *CreateWideStringConstant(struct ASTContext *ctx, struct sv value, size_t offset)
{
    struct WideStringConstant *new = arena_bump(&ctx->arena, sizeof *new);
    InitExprConstant(&new->constant, WideStringConstant);
    new->value = value;
    new->offset = offset;
    return &new->constant;
}

struct ExprConstant *CreateArrayConstant(struct ASTContext *ctx, size_t count)
{
    struct ArrayConstant *new = arena_bump(&ctx->arena, struct_size(new, elems, count));
    InitExprConstant(&new->constant, ArrayConstant);
    new->count = count;
    return &new->constant;
}

struct ExprConstant *CreateVectorConstant(struct ASTContext *ctx, size_t count)
{
    struct VectorConstant *new = arena_bump(&ctx->arena, struct_size(new, elems, count));
    InitExprConstant(&new->constant, VectorConstant);
    new->count = count;
    return &new->constant;
}

struct ExprConstant *CreateStructConstant(struct ASTContext *ctx, size_t count)
{
    struct StructConstant *new = arena_bump(&ctx->arena, struct_size(new, fields, count));
    InitExprConstant(&new->constant, StructConstant);
    new->count = count;
    return &new->constant;
}

struct ExprConstant *CreateUnionConstant(struct ASTContext *ctx, struct FieldDecl *field, struct ExprConstant *constant)
{
    struct UnionConstant *new = arena_bump(&ctx->arena, sizeof *new);
    InitExprConstant(&new->constant, UnionConstant);
    new->field = field;
    new->member = constant;
    return &new->constant;
}

struct ExprConstant *CreateLValueConstant(struct ASTContext *ctx, struct ValueDecl *symbol, size_t offset)
{
    struct LValueConstant *new = arena_bump(&ctx->arena, sizeof(struct LValueConstant));
    InitExprConstant(&new->constant, LValueConstant);
    new->symbol = symbol;
    new->offset = offset;
    return &new->constant;
}

bool IsZeroConstant(struct ExprConstant *constant)
{
    switch (constant->kind) {
    case IntegerConstant: {
        auto derived = container_of(constant, struct IntegerConstant, constant);
        return !mps_sign(derived->value);
    }

    case FloatingConstant: {
        auto derived = container_of(constant, struct FloatingConstant, constant);
        return !mpf_sign(derived->value);
    }

    case ComplexIntegerConstant: {
        auto derived = container_of(constant, struct ComplexIntegerConstant, constant);
        return !mps_sign(derived->real) && !mps_sign(derived->imag);
    }

    case ComplexFloatingConstant: {
        auto derived = container_of(constant, struct ComplexFloatingConstant, constant);
        return mpf_iszero(derived->real) && mpf_iszero(derived->imag);
    }

    case ArrayConstant: {
        auto derived = container_of(constant, struct ArrayConstant, constant);
        for (size_t i = 0; i < derived->count; i++) {
            if (!IsZeroConstant(derived->elems[i]))
                return false;
        }
        return true;
    }

    case StructConstant: {
        auto derived = container_of(constant, struct StructConstant, constant);
        for (size_t i = 0; i < derived->count; i++) {
            if (!IsZeroConstant(derived->fields[i]))
                return false;
        }
        return true;
    }

    case UnionConstant: {
        auto derived = container_of(constant, struct UnionConstant, constant);
        return !derived->field || IsZeroConstant(derived->member);
    }

    case VectorConstant: {
        auto derived = container_of(constant, struct VectorConstant, constant);
        for (size_t i = 0; i < derived->count; i++) {
            if (!IsZeroConstant(derived->elems[i]))
                return false;
        }
        return true;
    }

    default:
        return false;
    }
}

bool IsCompileTimeConstant(struct ExprConstant *constant)
{
    switch (constant->kind) {
    case IntegerConstant:
    case FloatingConstant:
    case ComplexIntegerConstant:
    case ComplexFloatingConstant:
    case StringConstant:
    case WideStringConstant:
        return true;

    case ArrayConstant: {
        auto derived = container_of(constant, struct ArrayConstant, constant);
        for (size_t i = 0; i < derived->count; i++) {
            if (!IsCompileTimeConstant(derived->elems[i]))
                return false;
        }
        return true;
    }

    case StructConstant: {
        auto derived = container_of(constant, struct StructConstant, constant);
        for (size_t i = 0; i < derived->count; i++) {
            if (!IsCompileTimeConstant(derived->fields[i]))
                return false;
        }
        return true;
    }

    case UnionConstant: {
        auto derived = container_of(constant, struct UnionConstant, constant);
        return !derived->field || IsCompileTimeConstant(derived->member);
    }

    case LValueConstant: {
        auto derived = container_of(constant, struct LValueConstant, constant);
        if (derived->symbol && derived->symbol->kind == FunctionDecl)
            return true;

        return derived->symbol && !IsLocalStorage(derived->symbol);
    }

    case VectorConstant: {
        auto vector = container_of(constant, struct VectorConstant, constant);
        for (size_t i = 0; i < vector->count; i++) {
            if (!IsCompileTimeConstant(vector->elems[i]))
                return false;
        }
        return true;
    }

    default:
        return false;
    }
}

static struct ExprConstant *CreateZeroConstant(struct ASTContext *ctx, struct Type *type)
{
    struct Type *canon = type_canonical(type);

    if (IsVectorType(canon)) {
        auto vector = container_of(canon, struct VectorType, type);
        struct ExprConstant *constant = CreateVectorConstant(ctx, vector->count);

        auto result = container_of(constant, struct VectorConstant, constant);
        for (size_t i = 0; i < vector->count; i++) {
            result->elems[i] = CreateZeroConstant(ctx, vector->elem->base);
        }

        return constant;
    }

    if (IsComplexType(canon)) {
        auto complex = container_of(canon, struct ComplexType, type);
        if (IsIntegerType(complex->elem->base)) {
            struct mps zero = type_normalize_integer(ctx, complex->elem->base, u64_to_mps(0));
            return CreateComplexIntegerConstant(ctx, zero, zero);
        }

        struct mpf zero = f64_to_mpf(0.0, type_float_semantics(ctx, complex->elem->base));
        return CreateComplexFloatingConstant(ctx, zero, zero);
    }

    if (IsPointerType(canon))
        return CreateIntegerConstantAs(ctx, GetUIntPtrType(ctx)->base, u64_to_mps(0));

    if (IsIntegralType(canon))
        return CreateIntegerConstantAs(ctx, canon, u64_to_mps(0));

    if (IsFloatingType(canon)) {
        struct mpf_type semantics = type_float_semantics(ctx, canon);
        return CreateFloatingConstant(ctx, f64_to_mpf(0.0, semantics));
    }

    if (IsArrayType(canon)) {
        auto array_ty = container_of(canon, struct ConstantArrayType, type);

        struct ExprConstant *constant = CreateArrayConstant(ctx, array_ty->size);
        auto array = container_of(constant, struct ArrayConstant, constant);

        for (size_t i = 0; i < array_ty->size; i++) {
            array->elems[i] = CreateZeroConstant(ctx, array_ty->elem->base);
        }

        return constant;
    }

    if (IsRecordType(canon)) {
        auto record_ty = container_of(canon, struct RecordType, type);
        struct RecordDecl *record = type_record_decl(record_ty);

        if (record->is_union) {
            struct ValueDecl *it = nullptr;
            while ((it = record_next(it, record))) {
                if (it->kind == FieldDecl) {
                    auto field = container_of(it, struct FieldDecl, vdecl);
                    return CreateUnionConstant(ctx, field, CreateZeroConstant(ctx, field->type->base));
                }
            }
        } else {
            struct ExprConstant *result = CreateStructConstant(ctx, record->num_fields);
            auto derived = container_of(result, struct StructConstant, constant);

            struct ValueDecl *it = nullptr;
            while ((it = record_next(it, record))) {
                if (it->kind == FieldDecl) {
                    auto field = container_of(it, struct FieldDecl, vdecl);
                    derived->fields[field->index] = CreateZeroConstant(ctx, field->type->base);
                }
            }

            return result;
        }
    }

    unreachable();
}

static void record_set_path(struct ASTContext *ctx, struct ExprConstant *record, struct FieldDecl **paths,
                            size_t num_paths, struct ExprConstant *constant)
{
    for (size_t i = 0; i < num_paths; i++) {
        struct FieldDecl *head = paths[i];
        bool end = (i == num_paths - 1);

        if (IsStructConstant(record)) {
            auto derived = container_of(record, struct StructConstant, constant);
            if (end) {
                derived->fields[head->index] = constant;
                return;
            }

            record = derived->fields[head->index];
        } else {
            auto derived = container_of(record, struct UnionConstant, constant);
            if (end) {
                derived->field = head;
                derived->member = constant;
                return;
            }

            if (derived->field != head) {
                derived->field = head;
                derived->member = CreateZeroConstant(ctx, head->type->base);
            }

            record = derived->member;
        }
    }
}

static struct ExprConstant *eval_init_record(struct ASTContext *ctx, struct InitListExpr *init)
{
    struct Type *canon = type_canonical(init->type->base);
    auto type = container_of(canon, struct RecordType, type);

    struct RecordDecl *record = type_record_decl(type);
    struct ExprConstant *result = CreateZeroConstant(ctx, init->type->base);

    if (record->is_union) {
        auto it = list_first_entry_or_null(&init->inits, struct Expr, node);
        if (it && it->kind != ImplicitValueInitExpr) {
            struct ExprConstant *constant = expr_evaluate(ctx, it);
            record_set_path(ctx, result, &init->field, 1, constant);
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

            struct ExprConstant *constant = expr_evaluate(ctx, it);
            if (field->kind == FieldDecl) {
                auto decl = container_of(field, struct FieldDecl, vdecl);
                record_set_path(ctx, result, &decl, 1, constant);
            } else {
                assert(field->kind == IndirectFieldDecl);
                auto idecl = container_of(field, struct IndirectFieldDecl, vdecl);
                record_set_path(ctx, result, idecl->paths, idecl->num_paths, constant);
            }
        }

        return result;
    }
}

static struct ExprConstant *eval_init_complex(struct ASTContext *ctx, struct InitListExpr *init)
{
    if (list_empty(&init->inits))
        return CreateZeroConstant(ctx, init->type->base);

    auto first = list_first_entry(&init->inits, struct Expr, node);
    struct ExprConstant *real = expr_evaluate(ctx, first);

    if (list_is_singular(&init->inits))
        return real;

    auto second = list_next_entry(first, node);
    struct ExprConstant *imag = expr_evaluate(ctx, second);

    struct Type *canon = type_canonical(init->type->base);
    if (IsComplexIntegerType(canon)) {
        if (!IsIntegerConstant(real) || !IsIntegerConstant(imag))
            return CreateInvalidConstant(ctx);

        auto a = container_of(real, struct IntegerConstant, constant);
        auto b = container_of(imag, struct IntegerConstant, constant);
        return CreateComplexIntegerConstant(ctx, a->value, b->value);
    }

    if (IsComplexFloatingType(canon)) {
        if (!IsFloatingConstant(real) || !IsFloatingConstant(imag))
            return CreateInvalidConstant(ctx);

        auto a = container_of(real, struct FloatingConstant, constant);
        auto b = container_of(imag, struct FloatingConstant, constant);
        return CreateComplexFloatingConstant(ctx, a->value, b->value);
    }

    unreachable();
}

static struct ExprConstant *eval_unary_expr_or_type_trait(struct ASTContext *ctx, struct UnaryExprOrTypeTraitExpr *expr)
{
    struct QualType *type = expr->SubType ? expr->SubType : expr->SubExpr->type;
    size_t value = expr->IsSizeof ? type_sizeof(ctx, type->base) : type_alignof(ctx, type->base);
    return CreateIntegerConstantAs(ctx, GetSizeType(ctx)->base, u64_to_mps(value));
}

static struct ExprConstant *eval_lvalue_address(struct ASTContext *ctx, struct Expr *expr)
{
    expr = expr_unsugar(expr);
    if (expr->kind == DeclRefExpr) {
        auto ref = container_of(expr, struct DeclRefExpr, expr);
        return CreateLValueConstant(ctx, ref->decl, 0);
    }

    if (expr->kind == UnaryExpr) {
        auto unary = container_of(expr, struct UnaryExpr, expr);
        if (unary->opcode != UE_Deref)
            return CreateInvalidConstant(ctx);

        return expr_evaluate(ctx, unary->sub);
    }

    if (expr->kind == CStyleCastExpr || expr->kind == ImplicitCastExpr) {
        auto cast = container_of(expr, struct CastExpr, expr);
        if (cast->opcode != CE_NoOp)
            return CreateInvalidConstant(ctx);

        return eval_lvalue_address(ctx, cast->sub);
    }

    if (expr->kind == MemberExpr) {
        auto member = container_of(expr, struct MemberExpr, expr);

        struct ExprConstant *address;
        struct QualType *type = member->base->type;

        if (member->IsArrow) {
            address = expr_evaluate(ctx, member->base);
            type = GetPointeeType(type->base);
        } else {
            address = eval_lvalue_address(ctx, member->base);
        }

        if (!IsLValueConstant(address))
            return CreateInvalidConstant(ctx);

        struct Type *canon = type_canonical(type->base);
        if (!IsRecordType(canon))
            return CreateInvalidConstant(ctx);

        auto record_ty = container_of(canon, struct RecordType, type);
        struct RecordDecl *record = type_record_decl(record_ty);

        struct ValueDecl *decl = record_lookup(record, member->member->symbol);
        size_t offset = record_offset(ctx, record, decl);

        auto lvalue = container_of(address, struct LValueConstant, constant);
        return CreateLValueConstant(ctx, lvalue->symbol, lvalue->offset + offset);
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

        struct ExprConstant *address = expr_evaluate(ctx, addr);
        if (!IsLValueConstant(address))
            return CreateInvalidConstant(ctx);

        struct ExprConstant *constant = expr_evaluate(ctx, index);
        if (!IsIntegerConstant(constant))
            return CreateInvalidConstant(ctx);

        auto integral = container_of(constant, struct IntegerConstant, constant);
        if (mps_sign(integral->value) < 0)
            return CreateInvalidConstant(ctx);

        if (zu(mps_log2(integral->value)) >= sizeof(size_t) * 8)
            return CreateInvalidConstant(ctx);

        size_t elem = type_sizeof(ctx, subscript->type->base);
        size_t offset = elem * mps_to_u64(integral->value);

        auto lvalue = container_of(address, struct LValueConstant, constant);
        return CreateLValueConstant(ctx, lvalue->symbol, lvalue->offset + offset);
    }

    return CreateInvalidConstant(ctx);
}

static struct ExprConstant *eval_scalar_unary(struct ASTContext *ctx, struct UnaryExpr *expr,
                                              struct ExprConstant *constant)
{
    if (IsIntegerConstant(constant)) {
        auto integral = container_of(constant, struct IntegerConstant, constant);
        switch (expr->opcode) {
        case UE_Plus:
            return CreateIntegerConstant(ctx, integral->value);
        case UE_Minus:
            return CreateIntegerConstant(ctx, mps_neg(integral->value));
        case UE_Not:
            return CreateIntegerConstant(ctx, mps_not(integral->value));
        case UE_LNot:
            return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(!mps_sign(integral->value)));
        default:
            return CreateInvalidConstant(ctx);
        }
    }

    if (IsFloatingConstant(constant)) {
        auto floating = container_of(constant, struct FloatingConstant, constant);
        switch (expr->opcode) {
        case UE_Plus:
            return CreateFloatingConstant(ctx, floating->value);
        case UE_Minus:
            return CreateFloatingConstant(ctx, mpf_neg(floating->value));
        case UE_LNot:
            return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(!mpf_sign(floating->value)));
        default:
            return CreateInvalidConstant(ctx);
        }
    }

    if (IsComplexIntegerConstant(constant)) {
        auto complex = container_of(constant, struct ComplexIntegerConstant, constant);
        switch (expr->opcode) {
        case UE_Plus:
            return constant;
        case UE_Minus:
            return CreateComplexIntegerConstant(ctx, mps_neg(complex->real), mps_neg(complex->imag));
        case UE_Not:
            return CreateComplexIntegerConstant(ctx, complex->real, mps_neg(complex->imag));
        case UE_LNot:
            return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(IsZeroConstant(constant)));
        default:
            return CreateInvalidConstant(ctx);
        }
    }

    if (IsComplexFloatingConstant(constant)) {
        auto complex = container_of(constant, struct ComplexFloatingConstant, constant);
        switch (expr->opcode) {
        case UE_Plus:
            return constant;
        case UE_Minus:
            return CreateComplexFloatingConstant(ctx, mpf_neg(complex->real), mpf_neg(complex->imag));
        case UE_Not:
            return CreateComplexFloatingConstant(ctx, complex->real, mpf_neg(complex->imag));
        case UE_LNot:
            return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(IsZeroConstant(constant)));
        default:
            return CreateInvalidConstant(ctx);
        }
    }

    return CreateInvalidConstant(ctx);
}

static struct ExprConstant *eval_vector_unary(struct ASTContext *ctx, struct UnaryExpr *expr,
                                              struct ExprConstant *constant)
{
    auto src = container_of(constant, struct VectorConstant, constant);

    struct ExprConstant *result = CreateVectorConstant(ctx, src->count);
    auto dst = container_of(result, struct VectorConstant, constant);

    switch (expr->opcode) {
    case UE_Plus:
        for (size_t i = 0; i < src->count; i++) {
            dst->elems[i] = src->elems[i];
        }
        break;

    case UE_Minus:
        for (size_t i = 0; i < src->count; i++) {
            if (IsIntegerConstant(src->elems[i])) {
                auto integral = container_of(src->elems[i], struct IntegerConstant, constant);
                dst->elems[i] = CreateIntegerConstant(ctx, mps_neg(integral->value));
            } else {
                auto floating = container_of(src->elems[i], struct FloatingConstant, constant);
                dst->elems[i] = CreateFloatingConstant(ctx, mpf_neg(floating->value));
            }
        }
        break;

    case UE_Not:
        for (size_t i = 0; i < src->count; i++) {
            auto integral = container_of(src->elems[i], struct IntegerConstant, constant);
            dst->elems[i] = CreateIntegerConstant(ctx, mps_not(integral->value));
        }
        break;

    case UE_LNot: {
        struct QualType *elem = GetElementType(ctx, expr->type);
        for (size_t i = 0; i < src->count; i++) {
            struct ExprConstant *mask =
                CreateIntegerConstantAs(ctx, elem->base, u64_to_mps(IsZeroConstant(src->elems[i])));
            auto integral = container_of(mask, struct IntegerConstant, constant);
            dst->elems[i] = CreateIntegerConstant(ctx, mps_neg(integral->value));
        }
        break;
    }

    default:
        return CreateInvalidConstant(ctx);
    }

    return result;
}

static struct ExprConstant *eval_unary_expr(struct ASTContext *ctx, struct UnaryExpr *expr)
{
    if (expr->opcode == UE_AddrOf)
        return eval_lvalue_address(ctx, expr->sub);

    struct ExprConstant *constant = expr_evaluate(ctx, expr->sub);
    if (IsVectorConstant(constant))
        return eval_vector_unary(ctx, expr, constant);

    return eval_scalar_unary(ctx, expr, constant);
}

static struct ExprConstant *eval_pointer_arithmetic(struct ASTContext *ctx, struct BinaryExpr *expr,
                                                    struct ExprConstant *LHS, struct ExprConstant *RHS)
{
    struct mps index;
    struct ExprConstant *address;

    switch (expr->opcode) {
    case BE_Add:
        if (IsLValueConstant(LHS) && IsIntegerConstant(RHS)) {
            auto integral = container_of(RHS, struct IntegerConstant, constant);
            index = integral->value;
            address = LHS;
        } else if (IsIntegerConstant(LHS) && IsLValueConstant(RHS)) {
            auto integral = container_of(LHS, struct IntegerConstant, constant);
            index = integral->value;
            address = RHS;
        } else {
            return CreateInvalidConstant(ctx);
        }
        break;

    case BE_Sub:
        if (!IsLValueConstant(LHS) || !IsIntegerConstant(RHS))
            return CreateInvalidConstant(ctx);

        auto integral = container_of(RHS, struct IntegerConstant, constant);
        index = mps_neg(integral->value);
        address = LHS;
        break;

    default:
        return CreateInvalidConstant(ctx);
    }

    struct QualType *pointee = GetPointeeType(expr->type->base);
    size_t scale = type_sizeof(ctx, pointee->base);

    s64 count = mps_to_s64(index);
    size_t offset = count * scale;

    auto lvalue = container_of(address, struct LValueConstant, constant);
    return CreateLValueConstant(ctx, lvalue->symbol, lvalue->offset + offset);
}

static struct mpf complex_floating_normalize_inf(struct mpf value)
{
    struct mpf_type type = mpf_typeof(value);
    return mpf_copysign(f64_to_mpf(mpf_isinf(value), type), value);
}

static struct mpf complex_floating_normalize_nan(struct mpf value)
{
    struct mpf_type type = mpf_typeof(value);
    struct mpf zero = f64_to_mpf(0.0, type);
    return mpf_isnan(value) ? mpf_copysign(zero, value) : value;
}

static struct ExprConstant *eval_complex_floating_mul(struct ASTContext *ctx, struct mpf a, struct mpf b, struct mpf c,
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
            a = complex_floating_normalize_inf(a);
            b = complex_floating_normalize_inf(b);
            c = complex_floating_normalize_nan(c);
            d = complex_floating_normalize_nan(d);
        }

        if (mpf_isinf(c) || mpf_isinf(d)) {
            recalculate = true;
            a = complex_floating_normalize_nan(a);
            b = complex_floating_normalize_nan(b);
            c = complex_floating_normalize_inf(c);
            d = complex_floating_normalize_inf(d);
        }

        if (!recalculate && (mpf_isinf(ac) || mpf_isinf(bd) || mpf_isinf(ad) || mpf_isinf(bc))) {
            recalculate = true;
            a = complex_floating_normalize_nan(a);
            b = complex_floating_normalize_nan(b);
            c = complex_floating_normalize_nan(c);
            d = complex_floating_normalize_nan(d);
        }

        if (recalculate) {
            struct mpf_type type = mpf_typeof(a);
            struct mpf infinity = mpf_inf(false, type);
            real = mpf_mul(infinity, mpf_sub(mpf_mul(a, c), mpf_mul(b, d)));
            imag = mpf_mul(infinity, mpf_add(mpf_mul(a, d), mpf_mul(b, c)));
        }
    }

    return CreateComplexFloatingConstant(ctx, real, imag);
}

static struct ExprConstant *eval_complex_floating_div(struct ASTContext *ctx, struct mpf a, struct mpf b, struct mpf c,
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
            a = complex_floating_normalize_inf(a);
            b = complex_floating_normalize_inf(b);

            struct mpf infinity = mpf_inf(false, type);
            real = mpf_mul(infinity, mpf_add(mpf_mul(a, c), mpf_mul(b, d)));
            imag = mpf_mul(infinity, mpf_sub(mpf_mul(b, c), mpf_mul(a, d)));
        } else if (mpf_isinf(maximum) && mpf_isfinite(a) && mpf_isfinite(b)) {
            c = complex_floating_normalize_inf(c);
            d = complex_floating_normalize_inf(d);

            struct mpf zero = f64_to_mpf(0.0, type);
            real = mpf_mul(zero, mpf_add(mpf_mul(a, c), mpf_mul(b, d)));
            imag = mpf_mul(zero, mpf_sub(mpf_mul(b, c), mpf_mul(a, d)));
        }
    }

    return CreateComplexFloatingConstant(ctx, real, imag);
}

static struct ExprConstant *eval_complex_integer_binary(struct ASTContext *ctx, struct BinaryExpr *expr,
                                                        struct ExprConstant *LHS, struct ExprConstant *RHS)
{
    auto iLHS = container_of(LHS, struct ComplexIntegerConstant, constant);
    auto iRHS = container_of(RHS, struct ComplexIntegerConstant, constant);

    struct mps a = iLHS->real, b = iLHS->imag;
    struct mps c = iRHS->real, d = iRHS->imag;

    switch (expr->opcode) {
    case BE_Add:
        return CreateComplexIntegerConstant(ctx, mps_add(a, c), mps_add(b, d));
    case BE_Sub:
        return CreateComplexIntegerConstant(ctx, mps_sub(a, c), mps_sub(b, d));
    case BE_Mul: {
        struct mps real = mps_sub(mps_mul(a, c), mps_mul(b, d));
        struct mps imag = mps_add(mps_mul(a, d), mps_mul(b, c));
        return CreateComplexIntegerConstant(ctx, real, imag);
    }
    case BE_Div: {
        struct mps denominator = mps_add(mps_mul(c, c), mps_mul(d, d));
        if (!mps_sign(denominator))
            return CreateInvalidConstant(ctx);

        struct mps real = mps_div(mps_add(mps_mul(a, c), mps_mul(b, d)), denominator);
        struct mps imag = mps_div(mps_sub(mps_mul(b, c), mps_mul(a, d)), denominator);
        return CreateComplexIntegerConstant(ctx, real, imag);
    }
    case BE_EQ:
        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mps_eq(a, c) && mps_eq(b, d)));
    case BE_NE:
        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mps_ne(a, c) || mps_ne(b, d)));
    default:
        return CreateInvalidConstant(ctx);
    }
}

static struct ExprConstant *eval_complex_floating_binary(struct ASTContext *ctx, struct BinaryExpr *expr,
                                                         struct ExprConstant *LHS, struct ExprConstant *RHS)
{
    auto fLHS = container_of(LHS, struct ComplexFloatingConstant, constant);
    auto fRHS = container_of(RHS, struct ComplexFloatingConstant, constant);

    struct mpf a = fLHS->real, b = fLHS->imag;
    struct mpf c = fRHS->real, d = fRHS->imag;

    switch (expr->opcode) {
    case BE_Add:
        return CreateComplexFloatingConstant(ctx, mpf_add(a, c), mpf_add(b, d));
    case BE_Sub:
        return CreateComplexFloatingConstant(ctx, mpf_sub(a, c), mpf_sub(b, d));
    case BE_Mul:
        return eval_complex_floating_mul(ctx, a, b, c, d);
    case BE_Div:
        return eval_complex_floating_div(ctx, a, b, c, d);
    case BE_EQ:
        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mpf_oeq(a, c) && mpf_oeq(b, d)));
    case BE_NE:
        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mpf_une(a, c) || mpf_une(b, d)));
    default:
        return CreateInvalidConstant(ctx);
    }
}

static struct ExprConstant *eval_complex_floating_real_binary(struct ASTContext *ctx, struct BinaryExpr *expr,
                                                              struct ExprConstant *LHS, struct ExprConstant *RHS)
{
    auto real = container_of(IsFloatingConstant(LHS) ? LHS : RHS, struct FloatingConstant, constant);
    auto complex = container_of(!IsFloatingConstant(LHS) ? LHS : RHS, struct ComplexFloatingConstant, constant);

    struct mpf a = real->value;
    struct mpf c = complex->real, d = complex->imag;

    switch (expr->opcode) {
    case BE_Add:
        return CreateComplexFloatingConstant(ctx, mpf_add(a, c), d);
    case BE_Sub:
        struct mpf real = IsFloatingConstant(LHS) ? mpf_sub(a, c) : mpf_sub(c, a);
        struct mpf imag = IsFloatingConstant(LHS) ? mpf_neg(d) : d;
        return CreateComplexFloatingConstant(ctx, real, imag);
    case BE_Mul:
        return CreateComplexFloatingConstant(ctx, mpf_mul(a, c), mpf_mul(a, d));
    case BE_Div:
        if (IsFloatingConstant(LHS)) {
            struct mpf zero = f64_to_mpf(0.0, mpf_typeof(a));
            return eval_complex_floating_div(ctx, a, zero, c, d);
        }

        return CreateComplexFloatingConstant(ctx, mpf_div(c, a), mpf_div(d, a));
    case BE_EQ:
        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mpf_oeq(a, c) && mpf_iszero(d)));
    case BE_NE:
        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mpf_une(a, c) || !mpf_iszero(d)));
    default:
        return CreateInvalidConstant(ctx);
    }
}

static struct ExprConstant *eval_scalar_binary(struct ASTContext *ctx, struct BinaryExpr *expr,
                                               struct ExprConstant *LHS, struct ExprConstant *RHS)
{
    struct Type *canon = type_canonical(expr->type->base);
    struct QualType *type = IsVectorType(canon) ? GetElementType(ctx, expr->type) : expr->type;

    if (IsFloatingConstant(LHS)) {
        auto fLHS = container_of(LHS, struct FloatingConstant, constant);
        auto fRHS = container_of(RHS, struct FloatingConstant, constant);

        switch (expr->opcode) {
        case BE_Mul:
            return CreateFloatingConstant(ctx, mpf_mul(fLHS->value, fRHS->value));
        case BE_Div:
            return CreateFloatingConstant(ctx, mpf_div(fLHS->value, fRHS->value));
        case BE_Add:
            return CreateFloatingConstant(ctx, mpf_add(fLHS->value, fRHS->value));
        case BE_Sub:
            return CreateFloatingConstant(ctx, mpf_sub(fLHS->value, fRHS->value));
        case BE_LT:
            return CreateIntegerConstantAs(ctx, type->base, u64_to_mps(mpf_olt(fLHS->value, fRHS->value)));
        case BE_GT:
            return CreateIntegerConstantAs(ctx, type->base, u64_to_mps(mpf_ogt(fLHS->value, fRHS->value)));
        case BE_LE:
            return CreateIntegerConstantAs(ctx, type->base, u64_to_mps(mpf_ole(fLHS->value, fRHS->value)));
        case BE_GE:
            return CreateIntegerConstantAs(ctx, type->base, u64_to_mps(mpf_oge(fLHS->value, fRHS->value)));
        case BE_EQ:
            return CreateIntegerConstantAs(ctx, type->base, u64_to_mps(mpf_oeq(fLHS->value, fRHS->value)));
        case BE_NE:
            return CreateIntegerConstantAs(ctx, type->base, u64_to_mps(mpf_une(fLHS->value, fRHS->value)));
        default:
            unreachable();
        }
    }

    if (IsIntegerConstant(LHS)) {
        auto iLHS = container_of(LHS, struct IntegerConstant, constant);
        auto iRHS = container_of(RHS, struct IntegerConstant, constant);

        switch (expr->opcode) {
        case BE_Mul:
            return CreateIntegerConstant(ctx, mps_mul(iLHS->value, iRHS->value));
        case BE_Div:
            if (!mps_sign(iRHS->value))
                return CreateInvalidConstant(ctx);

            return CreateIntegerConstant(ctx, mps_div(iLHS->value, iRHS->value));
        case BE_Rem:
            if (!mps_sign(iRHS->value))
                return CreateInvalidConstant(ctx);

            return CreateIntegerConstant(ctx, mps_rem(iLHS->value, iRHS->value));
        case BE_Add:
            return CreateIntegerConstant(ctx, mps_add(iLHS->value, iRHS->value));
        case BE_Sub:
            return CreateIntegerConstant(ctx, mps_sub(iLHS->value, iRHS->value));
        case BE_Shl:
            return CreateIntegerConstant(ctx, mps_shl(iLHS->value, iRHS->value));
        case BE_Shr:
            return CreateIntegerConstant(ctx, mps_shr(iLHS->value, iRHS->value));
        case BE_LT:
            return CreateIntegerConstantAs(ctx, type->base, u64_to_mps(mps_lt(iLHS->value, iRHS->value)));
        case BE_GT:
            return CreateIntegerConstantAs(ctx, type->base, u64_to_mps(mps_gt(iLHS->value, iRHS->value)));
        case BE_LE:
            return CreateIntegerConstantAs(ctx, type->base, u64_to_mps(mps_le(iLHS->value, iRHS->value)));
        case BE_GE:
            return CreateIntegerConstantAs(ctx, type->base, u64_to_mps(mps_ge(iLHS->value, iRHS->value)));
        case BE_EQ:
            return CreateIntegerConstantAs(ctx, type->base, u64_to_mps(mps_eq(iLHS->value, iRHS->value)));
        case BE_NE:
            return CreateIntegerConstantAs(ctx, type->base, u64_to_mps(mps_ne(iLHS->value, iRHS->value)));
        case BE_And:
            return CreateIntegerConstant(ctx, mps_and(iLHS->value, iRHS->value));
        case BE_Xor:
            return CreateIntegerConstant(ctx, mps_xor(iLHS->value, iRHS->value));
        case BE_Or:
            return CreateIntegerConstant(ctx, mps_or(iLHS->value, iRHS->value));
        default:
            unreachable();
        }
    }

    unreachable();
}

static struct ExprConstant *eval_vector_binary(struct ASTContext *ctx, struct BinaryExpr *expr,
                                               struct ExprConstant *LHS, struct ExprConstant *RHS)
{
    auto vLHS = container_of(LHS, struct VectorConstant, constant);
    auto vRHS = container_of(RHS, struct VectorConstant, constant);

    struct ExprConstant *result = CreateVectorConstant(ctx, vLHS->count);
    auto dst = container_of(result, struct VectorConstant, constant);

    switch (expr->opcode) {
    case BE_Add:
        for (size_t i = 0; i < vLHS->count; i++) {
            if (IsIntegerConstant(vLHS->elems[i])) {
                auto iLHS = container_of(vLHS->elems[i], struct IntegerConstant, constant);
                auto iRHS = container_of(vRHS->elems[i], struct IntegerConstant, constant);
                dst->elems[i] = CreateIntegerConstant(ctx, mps_add(iLHS->value, iRHS->value));
            } else {
                auto fLHS = container_of(vLHS->elems[i], struct FloatingConstant, constant);
                auto fRHS = container_of(vRHS->elems[i], struct FloatingConstant, constant);
                dst->elems[i] = CreateFloatingConstant(ctx, mpf_add(fLHS->value, fRHS->value));
            }
        }
        break;

    case BE_Sub:
        for (size_t i = 0; i < vLHS->count; i++) {
            if (IsIntegerConstant(vLHS->elems[i])) {
                auto iLHS = container_of(vLHS->elems[i], struct IntegerConstant, constant);
                auto iRHS = container_of(vRHS->elems[i], struct IntegerConstant, constant);
                dst->elems[i] = CreateIntegerConstant(ctx, mps_sub(iLHS->value, iRHS->value));
            } else {
                auto fLHS = container_of(vLHS->elems[i], struct FloatingConstant, constant);
                auto fRHS = container_of(vRHS->elems[i], struct FloatingConstant, constant);
                dst->elems[i] = CreateFloatingConstant(ctx, mpf_sub(fLHS->value, fRHS->value));
            }
        }
        break;

    case BE_Mul:
        for (size_t i = 0; i < vLHS->count; i++) {
            if (IsIntegerConstant(vLHS->elems[i])) {
                auto iLHS = container_of(vLHS->elems[i], struct IntegerConstant, constant);
                auto iRHS = container_of(vRHS->elems[i], struct IntegerConstant, constant);
                dst->elems[i] = CreateIntegerConstant(ctx, mps_mul(iLHS->value, iRHS->value));
            } else {
                auto fLHS = container_of(vLHS->elems[i], struct FloatingConstant, constant);
                auto fRHS = container_of(vRHS->elems[i], struct FloatingConstant, constant);
                dst->elems[i] = CreateFloatingConstant(ctx, mpf_mul(fLHS->value, fRHS->value));
            }
        }
        break;

    case BE_Div:
        for (size_t i = 0; i < vLHS->count; i++) {
            if (IsZeroConstant(vRHS->elems[i]))
                return CreateInvalidConstant(ctx);

            if (IsIntegerConstant(vLHS->elems[i])) {
                auto iLHS = container_of(vLHS->elems[i], struct IntegerConstant, constant);
                auto iRHS = container_of(vRHS->elems[i], struct IntegerConstant, constant);
                dst->elems[i] = CreateIntegerConstant(ctx, mps_div(iLHS->value, iRHS->value));
            } else {
                auto fLHS = container_of(vLHS->elems[i], struct FloatingConstant, constant);
                auto fRHS = container_of(vRHS->elems[i], struct FloatingConstant, constant);
                dst->elems[i] = CreateFloatingConstant(ctx, mpf_div(fLHS->value, fRHS->value));
            }
        }
        break;

    case BE_Rem:
        for (size_t i = 0; i < vLHS->count; i++) {
            if (IsZeroConstant(vRHS->elems[i]))
                return CreateInvalidConstant(ctx);

            auto iLHS = container_of(vLHS->elems[i], struct IntegerConstant, constant);
            auto iRHS = container_of(vRHS->elems[i], struct IntegerConstant, constant);
            dst->elems[i] = CreateIntegerConstant(ctx, mps_rem(iLHS->value, iRHS->value));
        }
        break;

    case BE_Shl:
        for (size_t i = 0; i < vLHS->count; i++) {
            auto iLHS = container_of(vLHS->elems[i], struct IntegerConstant, constant);
            auto iRHS = container_of(vRHS->elems[i], struct IntegerConstant, constant);

            if (mps_sign(iLHS->value) < 0)
                return CreateInvalidConstant(ctx);

            if (mps_sign(iRHS->value) < 0 || mps_ge_imm_u(iRHS->value, iLHS->value.size))
                return CreateInvalidConstant(ctx);

            dst->elems[i] = CreateIntegerConstant(ctx, mps_shl(iLHS->value, iRHS->value));
        }
        break;

    case BE_Shr:
        for (size_t i = 0; i < vLHS->count; i++) {
            auto iLHS = container_of(vLHS->elems[i], struct IntegerConstant, constant);
            auto iRHS = container_of(vRHS->elems[i], struct IntegerConstant, constant);

            if (mps_sign(iRHS->value) < 0 || mps_ge_imm_u(iRHS->value, iLHS->value.size))
                return CreateInvalidConstant(ctx);

            dst->elems[i] = CreateIntegerConstant(ctx, mps_shr(iLHS->value, iRHS->value));
        }
        break;

    case BE_And:
        for (size_t i = 0; i < vLHS->count; i++) {
            auto iLHS = container_of(vLHS->elems[i], struct IntegerConstant, constant);
            auto iRHS = container_of(vRHS->elems[i], struct IntegerConstant, constant);
            dst->elems[i] = CreateIntegerConstant(ctx, mps_and(iLHS->value, iRHS->value));
        }
        break;

    case BE_Xor:
        for (size_t i = 0; i < vLHS->count; i++) {
            auto iLHS = container_of(vLHS->elems[i], struct IntegerConstant, constant);
            auto iRHS = container_of(vRHS->elems[i], struct IntegerConstant, constant);
            dst->elems[i] = CreateIntegerConstant(ctx, mps_xor(iLHS->value, iRHS->value));
        }
        break;

    case BE_Or:
        for (size_t i = 0; i < vLHS->count; i++) {
            auto iLHS = container_of(vLHS->elems[i], struct IntegerConstant, constant);
            auto iRHS = container_of(vRHS->elems[i], struct IntegerConstant, constant);
            dst->elems[i] = CreateIntegerConstant(ctx, mps_or(iLHS->value, iRHS->value));
        }
        break;

    case BE_LT:
    case BE_GT:
    case BE_LE:
    case BE_GE:
    case BE_EQ:
    case BE_NE:
        for (size_t i = 0; i < vLHS->count; i++) {
            struct ExprConstant *constant = eval_scalar_binary(ctx, expr, vLHS->elems[i], vRHS->elems[i]);
            auto mask = container_of(constant, struct IntegerConstant, constant);
            dst->elems[i] = CreateIntegerConstant(ctx, mps_neg(mask->value));
        }
        break;

    case BE_LAnd: {
        struct QualType *elem = GetElementType(ctx, expr->type);
        for (size_t i = 0; i < vLHS->count; i++) {
            bool value = !IsZeroConstant(vLHS->elems[i]) && !IsZeroConstant(vRHS->elems[i]);
            dst->elems[i] = CreateIntegerConstantAs(ctx, elem->base, u64_to_mps(value));
        }
        break;
    }

    case BE_LOr: {
        struct QualType *elem = GetElementType(ctx, expr->type);
        for (size_t i = 0; i < vLHS->count; i++) {
            bool value = !IsZeroConstant(vLHS->elems[i]) || !IsZeroConstant(vRHS->elems[i]);
            dst->elems[i] = CreateIntegerConstantAs(ctx, elem->base, u64_to_mps(value));
        }
        break;
    }

    default:
        unreachable();
    }

    return result;
}

static struct ExprConstant *eval_binary_expr(struct ASTContext *ctx, struct BinaryExpr *expr)
{
    struct Type *canon = type_canonical(expr->type->base);
    if ((expr->opcode == BE_LAnd || expr->opcode == BE_LOr) && !IsVectorType(canon)) {
        struct ExprConstant *LHS = expr_evaluate(ctx, expr->LHS);
        if (IsInvalidConstant(LHS) || IsArrayConstant(LHS) || IsLValueConstant(LHS))
            return CreateInvalidConstant(ctx);

        bool bLHS = !IsZeroConstant(LHS);
        if (expr->opcode == BE_LOr ? bLHS : !bLHS)
            return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(bLHS));

        struct ExprConstant *RHS = expr_evaluate(ctx, expr->RHS);
        if (IsInvalidConstant(RHS) || IsArrayConstant(RHS) || IsLValueConstant(RHS))
            return CreateInvalidConstant(ctx);

        bool bRHS = !IsZeroConstant(RHS);
        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(bRHS));
    }

    struct ExprConstant *LHS = expr_evaluate(ctx, expr->LHS);
    struct ExprConstant *RHS = expr_evaluate(ctx, expr->RHS);

    if (expr->opcode == BE_Comma)
        return RHS;

    if (IsInvalidConstant(LHS) || IsInvalidConstant(RHS))
        return CreateInvalidConstant(ctx);

    if (IsVectorConstant(LHS)) {
        if (expr->opcode == BE_Assign)
            return CreateInvalidConstant(ctx);

        return eval_vector_binary(ctx, expr, LHS, RHS);
    }

    if (IsStringConstant(LHS) || IsWideStringConstant(LHS) || IsStringConstant(RHS) || IsWideStringConstant(RHS)) {
        if (expr->opcode != BE_EQ && expr->opcode != BE_NE)
            return CreateInvalidConstant(ctx);

        if (IsStringConstant(LHS) && IsStringConstant(RHS)) {
            auto sLHS = container_of(LHS, struct StringConstant, constant);
            auto sRHS = container_of(RHS, struct StringConstant, constant);

            if (!sv_strcmp(sLHS->value, sRHS->value))
                return CreateInvalidConstant(ctx);
        }

        if (IsWideStringConstant(LHS) && IsWideStringConstant(RHS)) {
            auto wLHS = container_of(LHS, struct WideStringConstant, constant);
            auto wRHS = container_of(RHS, struct WideStringConstant, constant);

            if (!sv_strcmp(wLHS->value, wRHS->value))
                return CreateInvalidConstant(ctx);
        }

        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(expr->opcode == BE_NE));
    }

    if (IsLValueConstant(LHS) || IsLValueConstant(RHS)) {
        return eval_pointer_arithmetic(ctx, expr, LHS, RHS);
    }

    if (IsComplexIntegerConstant(LHS) || IsComplexIntegerConstant(RHS))
        return eval_complex_integer_binary(ctx, expr, LHS, RHS);

    if (IsComplexFloatingConstant(LHS) || IsComplexFloatingConstant(RHS)) {
        if (IsFloatingConstant(LHS) || IsFloatingConstant(RHS))
            return eval_complex_floating_real_binary(ctx, expr, LHS, RHS);

        return eval_complex_floating_binary(ctx, expr, LHS, RHS);
    }

    return eval_scalar_binary(ctx, expr, LHS, RHS);
}

static struct ExprConstant *eval_conditional_expr(struct ASTContext *ctx, struct ConditionalExpr *expr)
{
    struct ExprConstant *cond = expr_evaluate(ctx, expr->Cond);
    if (IsInvalidConstant(cond) || IsLValueConstant(cond) || IsVectorConstant(cond))
        return CreateInvalidConstant(ctx);

    return expr_evaluate(ctx, !IsZeroConstant(cond) ? expr->LHS : expr->RHS);
}

static struct ExprConstant *eval_decl_ref_expr(struct ASTContext *ctx, struct DeclRefExpr *expr)
{
    struct ValueDecl *decl = expr->decl;
    if (decl->kind == VarDecl) {
        auto derived = container_of(decl, struct VarDecl, vdecl);
        if (derived->constant)
            return derived->constant;

        if (!IsLocalStorage(decl))
            return CreateLValueConstant(ctx, decl, 0);

        return CreateInvalidConstant(ctx);
    }

    if (decl->kind == FunctionDecl) {
        auto derived = container_of(decl, struct FunctionDecl, vdecl);
        return CreateLValueConstant(ctx, &derived->vdecl, 0);
    }

    if (decl->kind == EnumConstantDecl) {
        auto derived = container_of(decl, struct EnumConstantDecl, decl);
        return &derived->constant->constant;
    }

    return CreateInvalidConstant(ctx);
}

static struct ExprConstant *apstruct_field(struct ExprConstant *constant, size_t index)
{
    auto derived = container_of(constant, struct StructConstant, constant);
    assert(index < derived->count);
    return derived->fields[index];
}

static struct ExprConstant *eval_record_member(struct ExprConstant *constant, struct ValueDecl *member)
{
    if (member->kind == FieldDecl) {
        auto field = container_of(member, struct FieldDecl, vdecl);
        if (IsStructConstant(constant))
            return apstruct_field(constant, field->index);

        if (IsUnionConstant(constant)) {
            auto derived = container_of(constant, struct UnionConstant, constant);
            return derived->field == field ? derived->member : nullptr;
        }

        return nullptr;
    }

    assert(member->kind == IndirectFieldDecl);
    auto indirect = container_of(member, struct IndirectFieldDecl, vdecl);

    for (size_t i = 0; i < indirect->num_paths; i++) {
        struct FieldDecl *field = indirect->paths[i];
        if (IsStructConstant(constant)) {
            constant = apstruct_field(constant, field->index);
            if (!constant)
                return nullptr;

            continue;
        }

        if (IsUnionConstant(constant)) {
            auto derived = container_of(constant, struct UnionConstant, constant);
            if (derived->field != field)
                return nullptr;

            constant = derived->member;
            if (!constant)
                return nullptr;

            continue;
        }

        return nullptr;
    }

    return constant;
}

static struct ExprConstant *eval_member_expr(struct ASTContext *ctx, struct MemberExpr *expr)
{
    struct ExprConstant *constant = expr_evaluate(ctx, expr->base);
    if (expr->IsArrow) {
        if (!IsLValueConstant(constant))
            return CreateInvalidConstant(ctx);

        auto lvalue = container_of(constant, struct LValueConstant, constant);
        if (!lvalue->symbol || lvalue->offset || lvalue->symbol->kind != VarDecl)
            return CreateInvalidConstant(ctx);

        auto var = container_of(lvalue->symbol, struct VarDecl, vdecl);
        if (!var->constant)
            return CreateInvalidConstant(ctx);

        constant = var->constant;
    }

    if (!IsStructConstant(constant) && !IsUnionConstant(constant))
        return CreateInvalidConstant(ctx);

    struct Type *canon = type_canonical(expr->base->type->base);
    if (expr->IsArrow) {
        canon = type_canonical(GetPointeeType(expr->base->type->base)->base);
    }

    assert(IsRecordType(canon));

    auto record_ty = container_of(canon, struct RecordType, type);
    struct RecordDecl *record = type_record_decl(record_ty);
    struct ValueDecl *member = record_lookup(record, expr->member->symbol);

    struct ExprConstant *result = eval_record_member(constant, member);
    if (!result)
        return CreateInvalidConstant(ctx);

    return result;
}

static struct ExprConstant *eval_builtin_nan(struct ASTContext *ctx, struct CallExpr *expr, bool signaling)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsStringConstant(constant))
        return CreateInvalidConstant(ctx);

    auto string = container_of(constant, struct StringConstant, constant);

    struct sv end;
    struct mpi payload = str_to_mpi(string->value, &end, 0);

    struct mpf_type semantics = type_float_semantics(ctx, expr->type->base);
    payload = mpi_ireduce(payload, semantics.mantissas);

    struct mpf result = signaling ? mpf_nans(false, semantics, payload) : mpf_nan(false, semantics, payload);
    return CreateFloatingConstant(ctx, result);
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

static struct ExprConstant *eval_builtin_atomic_always_lock_free(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg1);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    if (mps_sign(integral->value) < 0 || mps_log2(integral->value) >= 7)
        return CreateInvalidConstant(ctx);

    size_t size = mps_to_u64(integral->value);
    struct ExprConstant *ptr = expr_evaluate(ctx, arg2);
    if (IsIntegerConstant(ptr) && IsZeroConstant(ptr))
        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(atomic_size_is_lock_free(ctx, size)));

    arg2 = expr_unsugar_cast(arg2);

    struct Type *canon = type_canonical(arg2->type->base);
    if (!IsPointerType(canon))
        return CreateInvalidConstant(ctx);

    struct QualType *pointee = GetPointeeType(arg2->type->base);
    size_t alignment = type_alignof(ctx, pointee->base);

    if (IsLValueConstant(ptr)) {
        auto lvalue = container_of(ptr, struct LValueConstant, constant);
        if (lvalue->offset % alignment) {
            alignment = 1;
        }
    }

    if (alignment < size)
        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));

    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(atomic_size_is_lock_free(ctx, size)));
}

static struct ExprConstant *eval_builtin_atomic_is_lock_free(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg1);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    if (mps_sign(integral->value) < 0 || mps_log2(integral->value) >= 7)
        return CreateInvalidConstant(ctx);

    size_t size = mps_to_u64(integral->value);
    if (!atomic_size_is_lock_free(ctx, size))
        return CreateInvalidConstant(ctx);

    struct ExprConstant *ptr = expr_evaluate(ctx, arg2);
    if (IsIntegerConstant(ptr) && IsZeroConstant(ptr))
        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(true));

    arg2 = expr_unsugar_cast(arg2);

    struct Type *canon = type_canonical(arg2->type->base);
    if (!IsPointerType(canon))
        return CreateInvalidConstant(ctx);

    size_t alignment = type_alignof(ctx, GetPointeeType(arg2->type->base)->base);
    if (IsLValueConstant(ptr)) {
        auto lvalue = container_of(ptr, struct LValueConstant, constant);
        if (lvalue->offset % alignment) {
            alignment = 1;
        }
    }

    if (alignment < size)
        return CreateInvalidConstant(ctx);

    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(true));
}

static struct ExprConstant *eval_builtin_c11_atomic_is_lock_free(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    if (mps_sign(integral->value) < 0 || mps_log2(integral->value) >= 7)
        return CreateInvalidConstant(ctx);

    size_t size = mps_to_u64(integral->value);
    if (!atomic_size_is_lock_free(ctx, size))
        return CreateInvalidConstant(ctx);

    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(true));
}

static struct ExprConstant *eval_builtin_abs(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    struct mps input = integral->value;

    if (mps_eq(input, mps_min_new(input.size, input.sign)))
        return CreateInvalidConstant(ctx);

    return CreateIntegerConstant(ctx, mps_abs(input));
}

static struct ExprConstant *eval_builtin_align_down(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct Type *canon = type_canonical(arg1->type->base);
    if (!IsIntegerType(canon) && !IsBitIntType(canon))
        return CreateInvalidConstant(ctx);

    struct ExprConstant *constant = expr_evaluate(ctx, arg1);
    struct ExprConstant *alignment = expr_evaluate(ctx, arg2);

    if (!IsIntegerConstant(constant) || !IsIntegerConstant(alignment))
        return CreateInvalidConstant(ctx);

    auto a = container_of(constant, struct IntegerConstant, constant);
    auto b = container_of(alignment, struct IntegerConstant, constant);

    struct mps input = a->value;
    struct mps amount = b->value;

    if (amount.size > input.size)
        amount = mps_reduce(amount, input.size);

    if (amount.size < input.size)
        amount = mps_extend(amount, input.size);

    amount = mps_signed(amount, input.sign);

    struct mps result = mps_and(input, mps_neg(amount));
    return CreateIntegerConstantAs(ctx, expr->type->base, result);
}

static struct ExprConstant *eval_builtin_align_up(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct Type *canon = type_canonical(arg1->type->base);
    if (!IsIntegerType(canon) && !IsBitIntType(canon))
        return CreateInvalidConstant(ctx);

    struct ExprConstant *constant = expr_evaluate(ctx, arg1);
    struct ExprConstant *alignment = expr_evaluate(ctx, arg2);

    if (!IsIntegerConstant(constant) || !IsIntegerConstant(alignment))
        return CreateInvalidConstant(ctx);

    auto a = container_of(constant, struct IntegerConstant, constant);
    auto b = container_of(alignment, struct IntegerConstant, constant);

    struct mps input = a->value;
    struct mps amount = b->value;

    if (amount.size > input.size)
        amount = mps_reduce(amount, input.size);

    if (amount.size < input.size)
        amount = mps_extend(amount, input.size);

    amount = mps_signed(amount, input.sign);

    struct mps offset = mps_sub_imm_u(amount, 1);
    struct mps result = mps_and(mps_add(input, offset), mps_neg(amount));
    return CreateIntegerConstantAs(ctx, expr->type->base, result);
}

static struct ExprConstant *eval_builtin_is_aligned(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct Type *canon = type_canonical(arg1->type->base);
    if (!IsIntegerType(canon) && !IsBitIntType(canon))
        return CreateInvalidConstant(ctx);

    struct ExprConstant *constant = expr_evaluate(ctx, arg1);
    struct ExprConstant *alignment = expr_evaluate(ctx, arg2);

    if (!IsIntegerConstant(constant) || !IsIntegerConstant(alignment))
        return CreateInvalidConstant(ctx);

    auto a = container_of(constant, struct IntegerConstant, constant);
    auto b = container_of(alignment, struct IntegerConstant, constant);

    struct mps input = a->value;
    struct mps amount = b->value;

    if (amount.size > input.size)
        amount = mps_reduce(amount, input.size);

    if (amount.size < input.size)
        amount = mps_extend(amount, input.size);

    amount = mps_signed(amount, input.sign);

    struct mps result = mps_and(input, mps_sub_imm_u(amount, 1));
    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(!mps_sign(result)));
}

static struct VectorConstant *eval_lanes(struct ASTContext *ctx, struct Expr *expr)
{
    struct ExprConstant *constant = expr_evaluate(ctx, expr);
    if (IsVectorConstant(constant))
        return container_of(constant, struct VectorConstant, constant);

    struct ExprConstant *lanes = CreateVectorConstant(ctx, 1);
    auto vector = container_of(lanes, struct VectorConstant, constant);
    vector->elems[0] = constant;

    return vector;
}

static struct ExprConstant *lanes_value(struct Type *type, struct VectorConstant *lanes)
{
    struct Type *canon = type_canonical(type);
    return IsVectorType(canon) ? &lanes->constant : lanes->elems[0];
}

static struct ExprConstant *eval_builtin_bitreverse(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct VectorConstant *constant = eval_lanes(ctx, arg);
    struct Type *type = GetScalarType(expr->type->base);
    bool sign = IsSignedIntegerOrEnumerationType(ctx, type);

    struct ExprConstant *lanes = CreateVectorConstant(ctx, constant->count);
    auto result = container_of(lanes, struct VectorConstant, constant);

    for (size_t i = 0; i < constant->count; i++) {
        if (!IsIntegerConstant(constant->elems[i]))
            return CreateInvalidConstant(ctx);

        auto integral = container_of(constant->elems[i], struct IntegerConstant, constant);
        result->elems[i] = CreateIntegerConstant(ctx, mps_new(mpi_bitrev(integral->value.mpi), sign));
    }

    return lanes_value(expr->type->base, result);
}

static struct ExprConstant *eval_builtin_bswap(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    bool sign = IsSignedIntegerOrEnumerationType(ctx, expr->type->base);
    struct mps result = mps_new(mpi_bswap(integral->value.mpi), sign);
    return CreateIntegerConstant(ctx, result);
}

static struct ExprConstant *eval_builtin_clrsb(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base, mps_new(mpi_cls(integral->value.mpi), false));
}

static struct ExprConstant *eval_builtin_clz(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct VectorConstant *constant = eval_lanes(ctx, arg1);
    struct VectorConstant *fallback = !list_is_singular(&expr->args) ? eval_lanes(ctx, arg2) : nullptr;
    struct Type *type = GetScalarType(expr->type->base);

    struct ExprConstant *lanes = CreateVectorConstant(ctx, constant->count);
    auto result = container_of(lanes, struct VectorConstant, constant);

    for (size_t i = 0; i < constant->count; i++) {
        if (!IsIntegerConstant(constant->elems[i]) || (fallback && !IsIntegerConstant(fallback->elems[i])))
            return CreateInvalidConstant(ctx);

        auto integral = container_of(constant->elems[i], struct IntegerConstant, constant);
        if (mpi_usign(integral->value.mpi)) {
            result->elems[i] = CreateIntegerConstantAs(ctx, type, mps_new(mpi_clz(integral->value.mpi), false));
            continue;
        }

        if (!fallback)
            return CreateInvalidConstant(ctx);

        result->elems[i] = fallback->elems[i];
    }

    return lanes_value(expr->type->base, result);
}

static struct ExprConstant *eval_builtin_copysign(struct ASTContext *ctx, struct CallExpr *expr)
{
    if (IsBuiltinClass(expr->type->base, Float16))
        return CreateInvalidConstant(ctx);

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct ExprConstant *LHS = expr_evaluate(ctx, arg1);
    if (!IsFloatingConstant(LHS))
        return CreateInvalidConstant(ctx);

    struct ExprConstant *RHS = expr_evaluate(ctx, arg2);
    if (!IsFloatingConstant(RHS))
        return CreateInvalidConstant(ctx);

    auto fLHS = container_of(LHS, struct FloatingConstant, constant);
    auto fRHS = container_of(RHS, struct FloatingConstant, constant);
    return CreateFloatingConstant(ctx, mpf_copysign(fLHS->value, fRHS->value));
}

static struct ExprConstant *eval_builtin_ctz(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct VectorConstant *constant = eval_lanes(ctx, arg1);
    struct VectorConstant *fallback = !list_is_singular(&expr->args) ? eval_lanes(ctx, arg2) : nullptr;
    struct Type *type = GetScalarType(expr->type->base);

    struct ExprConstant *lanes = CreateVectorConstant(ctx, constant->count);
    auto result = container_of(lanes, struct VectorConstant, constant);

    for (size_t i = 0; i < constant->count; i++) {
        if (!IsIntegerConstant(constant->elems[i]) || (fallback && !IsIntegerConstant(fallback->elems[i])))
            return CreateInvalidConstant(ctx);

        auto integral = container_of(constant->elems[i], struct IntegerConstant, constant);
        if (mpi_usign(integral->value.mpi)) {
            result->elems[i] = CreateIntegerConstantAs(ctx, type, mps_new(mpi_ctz(integral->value.mpi), false));
            continue;
        }

        if (!fallback)
            return CreateInvalidConstant(ctx);

        result->elems[i] = fallback->elems[i];
    }

    return lanes_value(expr->type->base, result);
}

static struct ExprConstant *eval_builtin_eh_return_data_regno(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    u64 result = mps_to_u64(integral->value);

    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(result < 2 ? result : -1));
}

static struct ExprConstant *eval_builtin_elementwise_abs(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct VectorConstant *constant = eval_lanes(ctx, arg);
    struct Type *type = GetScalarType(expr->type->base);

    struct ExprConstant *lanes = CreateVectorConstant(ctx, constant->count);
    auto result = container_of(lanes, struct VectorConstant, constant);

    for (size_t i = 0; i < constant->count; i++) {
        if (IsIntegerConstant(constant->elems[i])) {
            auto integral = container_of(constant->elems[i], struct IntegerConstant, constant);
            result->elems[i] = CreateIntegerConstant(ctx, mps_abs(integral->value));
            continue;
        }

        if (IsFloatingConstant(constant->elems[i])) {
            auto floating = container_of(constant->elems[i], struct FloatingConstant, constant);
            struct mpf_type semantics = type_float_semantics(ctx, type);
            result->elems[i] = CreateFloatingConstant(ctx, mpf_convert(mpf_abs(floating->value), semantics));
            continue;
        }

        return CreateInvalidConstant(ctx);
    }

    return lanes_value(expr->type->base, result);
}

static struct ExprConstant *eval_builtin_elementwise_add_sat(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct VectorConstant *LHS = eval_lanes(ctx, arg1);
    struct VectorConstant *RHS = eval_lanes(ctx, arg2);

    struct ExprConstant *lanes = CreateVectorConstant(ctx, LHS->count);
    auto result = container_of(lanes, struct VectorConstant, constant);

    for (size_t i = 0; i < LHS->count; i++) {
        if (!IsIntegerConstant(LHS->elems[i]) || !IsIntegerConstant(RHS->elems[i]))
            return CreateInvalidConstant(ctx);

        auto iLHS = container_of(LHS->elems[i], struct IntegerConstant, constant);
        auto iRHS = container_of(RHS->elems[i], struct IntegerConstant, constant);
        result->elems[i] = CreateIntegerConstant(ctx, mps_add_sat(iLHS->value, iRHS->value));
    }

    return lanes_value(expr->type->base, result);
}

static struct ExprConstant *eval_builtin_elementwise_fma(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct VectorConstant *a = eval_lanes(ctx, arg1);
    struct VectorConstant *b = eval_lanes(ctx, arg2);
    struct VectorConstant *c = eval_lanes(ctx, arg3);

    struct Type *type = GetScalarType(expr->type->base);
    struct mpf_type semantics = type_float_semantics(ctx, type);

    struct ExprConstant *lanes = CreateVectorConstant(ctx, a->count);
    auto result = container_of(lanes, struct VectorConstant, constant);

    for (size_t i = 0; i < a->count; i++) {
        if (!IsFloatingConstant(a->elems[i]) || !IsFloatingConstant(b->elems[i]) || !IsFloatingConstant(c->elems[i]))
            return CreateInvalidConstant(ctx);

        auto fval = container_of(a->elems[i], struct FloatingConstant, constant);
        auto fmul = container_of(b->elems[i], struct FloatingConstant, constant);
        auto fadd = container_of(c->elems[i], struct FloatingConstant, constant);

        struct mpf a = mpf_convert(fval->value, semantics);
        struct mpf b = mpf_convert(fmul->value, semantics);
        struct mpf c = mpf_convert(fadd->value, semantics);
        result->elems[i] = CreateFloatingConstant(ctx, mpf_fma(a, b, c));
    }

    return lanes_value(expr->type->base, result);
}

static struct ExprConstant *eval_builtin_elementwise_sub_sat(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct VectorConstant *LHS = eval_lanes(ctx, arg1);
    struct VectorConstant *RHS = eval_lanes(ctx, arg2);

    struct ExprConstant *lanes = CreateVectorConstant(ctx, LHS->count);
    auto result = container_of(lanes, struct VectorConstant, constant);

    for (size_t i = 0; i < LHS->count; i++) {
        if (!IsIntegerConstant(LHS->elems[i]) || !IsIntegerConstant(RHS->elems[i]))
            return CreateInvalidConstant(ctx);

        auto iLHS = container_of(LHS->elems[i], struct IntegerConstant, constant);
        auto iRHS = container_of(RHS->elems[i], struct IntegerConstant, constant);
        result->elems[i] = CreateIntegerConstant(ctx, mps_sub_sat(iLHS->value, iRHS->value));
    }

    return lanes_value(expr->type->base, result);
}

static struct ExprConstant *eval_builtin_elementwise_clmul(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct VectorConstant *LHS = eval_lanes(ctx, arg1);
    struct VectorConstant *RHS = eval_lanes(ctx, arg2);
    struct Type *type = GetScalarType(expr->type->base);

    struct ExprConstant *lanes = CreateVectorConstant(ctx, LHS->count);
    auto result = container_of(lanes, struct VectorConstant, constant);

    for (size_t i = 0; i < LHS->count; i++) {
        if (!IsIntegerConstant(LHS->elems[i]) || !IsIntegerConstant(RHS->elems[i]))
            return CreateInvalidConstant(ctx);

        auto iLHS = container_of(LHS->elems[i], struct IntegerConstant, constant);
        auto iRHS = container_of(RHS->elems[i], struct IntegerConstant, constant);
        result->elems[i] =
            CreateIntegerConstantAs(ctx, type, mps_new(mpi_clmul(iLHS->value.mpi, iRHS->value.mpi), false));
    }

    return lanes_value(expr->type->base, result);
}

static struct ExprConstant *eval_builtin_elementwise_funnel_shift(struct ASTContext *ctx, struct CallExpr *expr,
                                                                  bool left)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct VectorConstant *LHS = eval_lanes(ctx, arg1);
    struct VectorConstant *RHS = eval_lanes(ctx, arg2);
    struct VectorConstant *amount = eval_lanes(ctx, arg3);
    struct Type *type = GetScalarType(expr->type->base);

    struct ExprConstant *lanes = CreateVectorConstant(ctx, LHS->count);
    auto result = container_of(lanes, struct VectorConstant, constant);

    for (size_t i = 0; i < LHS->count; i++) {
        if (!IsIntegerConstant(LHS->elems[i]) || !IsIntegerConstant(RHS->elems[i]) ||
            !IsIntegerConstant(amount->elems[i]))
            return CreateInvalidConstant(ctx);

        auto iLHS = container_of(LHS->elems[i], struct IntegerConstant, constant);
        auto iRHS = container_of(RHS->elems[i], struct IntegerConstant, constant);
        auto iamount = container_of(amount->elems[i], struct IntegerConstant, constant);

        struct mpi lhs = iLHS->value.mpi;
        struct mpi rhs = iRHS->value.mpi;
        struct mpi shift = iamount->value.mpi;

        result->elems[i] = CreateIntegerConstantAs(
            ctx, type, mps_new(left ? mpi_fshl(lhs, rhs, shift) : mpi_fshr(lhs, rhs, shift), false));
    }

    return lanes_value(expr->type->base, result);
}

static struct ExprConstant *eval_builtin_elementwise_pdep(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct VectorConstant *LHS = eval_lanes(ctx, arg1);
    struct VectorConstant *RHS = eval_lanes(ctx, arg2);
    struct Type *type = GetScalarType(expr->type->base);

    struct ExprConstant *lanes = CreateVectorConstant(ctx, LHS->count);
    auto result = container_of(lanes, struct VectorConstant, constant);

    for (size_t i = 0; i < LHS->count; i++) {
        if (!IsIntegerConstant(LHS->elems[i]) || !IsIntegerConstant(RHS->elems[i]))
            return CreateInvalidConstant(ctx);

        auto iLHS = container_of(LHS->elems[i], struct IntegerConstant, constant);
        auto iRHS = container_of(RHS->elems[i], struct IntegerConstant, constant);
        result->elems[i] =
            CreateIntegerConstantAs(ctx, type, mps_new(mpi_pdep(iLHS->value.mpi, iRHS->value.mpi), false));
    }

    return lanes_value(expr->type->base, result);
}

static struct ExprConstant *eval_builtin_elementwise_pext(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct VectorConstant *LHS = eval_lanes(ctx, arg1);
    struct VectorConstant *RHS = eval_lanes(ctx, arg2);
    struct Type *type = GetScalarType(expr->type->base);

    struct ExprConstant *lanes = CreateVectorConstant(ctx, LHS->count);
    auto result = container_of(lanes, struct VectorConstant, constant);

    for (size_t i = 0; i < LHS->count; i++) {
        if (!IsIntegerConstant(LHS->elems[i]) || !IsIntegerConstant(RHS->elems[i]))
            return CreateInvalidConstant(ctx);

        auto iLHS = container_of(LHS->elems[i], struct IntegerConstant, constant);
        auto iRHS = container_of(RHS->elems[i], struct IntegerConstant, constant);
        result->elems[i] =
            CreateIntegerConstantAs(ctx, type, mps_new(mpi_pext(iLHS->value.mpi, iRHS->value.mpi), false));
    }

    return lanes_value(expr->type->base, result);
}

static struct ExprConstant *eval_builtin_elementwise_max(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct VectorConstant *LHS = eval_lanes(ctx, arg1);
    struct VectorConstant *RHS = eval_lanes(ctx, arg2);

    struct ExprConstant *lanes = CreateVectorConstant(ctx, LHS->count);
    auto result = container_of(lanes, struct VectorConstant, constant);

    for (size_t i = 0; i < LHS->count; i++) {
        if (!IsIntegerConstant(LHS->elems[i]) || !IsIntegerConstant(RHS->elems[i]))
            return CreateInvalidConstant(ctx);

        auto iLHS = container_of(LHS->elems[i], struct IntegerConstant, constant);
        auto iRHS = container_of(RHS->elems[i], struct IntegerConstant, constant);
        result->elems[i] = CreateIntegerConstant(ctx, mps_max(iLHS->value, iRHS->value));
    }

    return lanes_value(expr->type->base, result);
}

static struct ExprConstant *eval_builtin_elementwise_min(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct VectorConstant *LHS = eval_lanes(ctx, arg1);
    struct VectorConstant *RHS = eval_lanes(ctx, arg2);

    struct ExprConstant *lanes = CreateVectorConstant(ctx, LHS->count);
    auto result = container_of(lanes, struct VectorConstant, constant);

    for (size_t i = 0; i < LHS->count; i++) {
        if (!IsIntegerConstant(LHS->elems[i]) || !IsIntegerConstant(RHS->elems[i]))
            return CreateInvalidConstant(ctx);

        auto iLHS = container_of(LHS->elems[i], struct IntegerConstant, constant);
        auto iRHS = container_of(RHS->elems[i], struct IntegerConstant, constant);
        result->elems[i] = CreateIntegerConstant(ctx, mps_min(iLHS->value, iRHS->value));
    }

    return lanes_value(expr->type->base, result);
}

static struct ExprConstant *eval_builtin_fabs(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    if (IsBuiltinClass(arg->type->base, Float16))
        return CreateInvalidConstant(ctx);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsFloatingConstant(constant))
        return CreateInvalidConstant(ctx);

    auto floating = container_of(constant, struct FloatingConstant, constant);
    return CreateFloatingConstant(ctx,
                                  mpf_convert(mpf_abs(floating->value), type_float_semantics(ctx, expr->type->base)));
}

static struct ExprConstant *eval_builtin_ffs(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    if (!mpi_usign(integral->value.mpi))
        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));

    return CreateIntegerConstantAs(ctx, expr->type->base,
                                   mps_new(mpi_iadd_imm_u(mpi_ctz(integral->value.mpi), 1), false));
}

static struct ExprConstant *eval_builtin_fmax(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct ExprConstant *LHS = expr_evaluate(ctx, arg1);
    if (!IsFloatingConstant(LHS))
        return CreateInvalidConstant(ctx);

    struct ExprConstant *RHS = expr_evaluate(ctx, arg2);
    if (!IsFloatingConstant(RHS))
        return CreateInvalidConstant(ctx);

    auto fLHS = container_of(LHS, struct FloatingConstant, constant);
    auto fRHS = container_of(RHS, struct FloatingConstant, constant);
    return CreateFloatingConstant(ctx, mpf_maxnum(fLHS->value, fRHS->value));
}

static struct ExprConstant *eval_builtin_fmaximum_num(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct ExprConstant *LHS = expr_evaluate(ctx, arg1);
    if (!IsFloatingConstant(LHS))
        return CreateInvalidConstant(ctx);

    struct ExprConstant *RHS = expr_evaluate(ctx, arg2);
    if (!IsFloatingConstant(RHS))
        return CreateInvalidConstant(ctx);

    auto fLHS = container_of(LHS, struct FloatingConstant, constant);
    auto fRHS = container_of(RHS, struct FloatingConstant, constant);
    return CreateFloatingConstant(ctx, mpf_maximumnum(fLHS->value, fRHS->value));
}

static struct ExprConstant *eval_builtin_fmin(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct ExprConstant *LHS = expr_evaluate(ctx, arg1);
    if (!IsFloatingConstant(LHS))
        return CreateInvalidConstant(ctx);

    struct ExprConstant *RHS = expr_evaluate(ctx, arg2);
    if (!IsFloatingConstant(RHS))
        return CreateInvalidConstant(ctx);

    auto fLHS = container_of(LHS, struct FloatingConstant, constant);
    auto fRHS = container_of(RHS, struct FloatingConstant, constant);
    return CreateFloatingConstant(ctx, mpf_minnum(fLHS->value, fRHS->value));
}

static struct ExprConstant *eval_builtin_fminimum_num(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct ExprConstant *LHS = expr_evaluate(ctx, arg1);
    if (!IsFloatingConstant(LHS))
        return CreateInvalidConstant(ctx);

    struct ExprConstant *RHS = expr_evaluate(ctx, arg2);
    if (!IsFloatingConstant(RHS))
        return CreateInvalidConstant(ctx);

    auto fLHS = container_of(LHS, struct FloatingConstant, constant);
    auto fRHS = container_of(RHS, struct FloatingConstant, constant);
    return CreateFloatingConstant(ctx, mpf_minimumnum(fLHS->value, fRHS->value));
}

static struct ExprConstant *eval_builtin_fpclassify(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct Expr *classes[5];
    for (size_t i = 0; i < 5; i++) {
        classes[i] = arg;
        arg = list_next_entry(arg, node);
    }

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsFloatingConstant(constant))
        return CreateInvalidConstant(ctx);

    auto floating = container_of(constant, struct FloatingConstant, constant);
    struct Expr *selected = classes[4];
    if (mpf_isnan(floating->value)) {
        selected = classes[0];
    } else if (mpf_isinf(floating->value)) {
        selected = classes[1];
    } else if (mpf_isnormal(floating->value)) {
        selected = classes[2];
    } else if (mpf_issubnormal(floating->value)) {
        selected = classes[3];
    }

    struct ExprConstant *result = expr_evaluate(ctx, selected);
    if (!IsIntegerConstant(result))
        return CreateInvalidConstant(ctx);

    return result;
}

static struct ExprConstant *eval_builtin_isfinite(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsFloatingConstant(constant))
        return CreateInvalidConstant(ctx);

    auto floating = container_of(constant, struct FloatingConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mpf_isfinite(floating->value)));
}

static struct ExprConstant *eval_builtin_isfpclass(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg1);
    if (!IsFloatingConstant(constant))
        return CreateInvalidConstant(ctx);

    struct ExprConstant *mask = expr_evaluate(ctx, arg2);
    if (!IsIntegerConstant(mask))
        return CreateInvalidConstant(ctx);

    auto floating = container_of(constant, struct FloatingConstant, constant);
    auto integral = container_of(mask, struct IntegerConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base,
                                   u64_to_mps(mpf_isfpclass(floating->value, mps_to_s64(integral->value))));
}

static struct ExprConstant *eval_builtin_isgreater(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct ExprConstant *LHS = expr_evaluate(ctx, arg1);
    if (!IsFloatingConstant(LHS))
        return CreateInvalidConstant(ctx);

    struct ExprConstant *RHS = expr_evaluate(ctx, arg2);
    if (!IsFloatingConstant(RHS))
        return CreateInvalidConstant(ctx);

    auto fLHS = container_of(LHS, struct FloatingConstant, constant);
    auto fRHS = container_of(RHS, struct FloatingConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mpf_ogt(fLHS->value, fRHS->value)));
}

static struct ExprConstant *eval_builtin_isgreaterequal(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct ExprConstant *LHS = expr_evaluate(ctx, arg1);
    if (!IsFloatingConstant(LHS))
        return CreateInvalidConstant(ctx);

    struct ExprConstant *RHS = expr_evaluate(ctx, arg2);
    if (!IsFloatingConstant(RHS))
        return CreateInvalidConstant(ctx);

    auto fLHS = container_of(LHS, struct FloatingConstant, constant);
    auto fRHS = container_of(RHS, struct FloatingConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mpf_oge(fLHS->value, fRHS->value)));
}

static struct ExprConstant *eval_builtin_isless(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct ExprConstant *LHS = expr_evaluate(ctx, arg1);
    if (!IsFloatingConstant(LHS))
        return CreateInvalidConstant(ctx);

    struct ExprConstant *RHS = expr_evaluate(ctx, arg2);
    if (!IsFloatingConstant(RHS))
        return CreateInvalidConstant(ctx);

    auto fLHS = container_of(LHS, struct FloatingConstant, constant);
    auto fRHS = container_of(RHS, struct FloatingConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mpf_olt(fLHS->value, fRHS->value)));
}

static struct ExprConstant *eval_builtin_islessequal(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct ExprConstant *LHS = expr_evaluate(ctx, arg1);
    if (!IsFloatingConstant(LHS))
        return CreateInvalidConstant(ctx);

    struct ExprConstant *RHS = expr_evaluate(ctx, arg2);
    if (!IsFloatingConstant(RHS))
        return CreateInvalidConstant(ctx);

    auto fLHS = container_of(LHS, struct FloatingConstant, constant);
    auto fRHS = container_of(RHS, struct FloatingConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mpf_ole(fLHS->value, fRHS->value)));
}

static struct ExprConstant *eval_builtin_islessgreater(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct ExprConstant *LHS = expr_evaluate(ctx, arg1);
    if (!IsFloatingConstant(LHS))
        return CreateInvalidConstant(ctx);

    struct ExprConstant *RHS = expr_evaluate(ctx, arg2);
    if (!IsFloatingConstant(RHS))
        return CreateInvalidConstant(ctx);

    auto fLHS = container_of(LHS, struct FloatingConstant, constant);
    auto fRHS = container_of(RHS, struct FloatingConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mpf_one(fLHS->value, fRHS->value)));
}

static struct ExprConstant *eval_builtin_isunordered(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct ExprConstant *LHS = expr_evaluate(ctx, arg1);
    if (!IsFloatingConstant(LHS))
        return CreateInvalidConstant(ctx);

    struct ExprConstant *RHS = expr_evaluate(ctx, arg2);
    if (!IsFloatingConstant(RHS))
        return CreateInvalidConstant(ctx);

    auto fLHS = container_of(LHS, struct FloatingConstant, constant);
    auto fRHS = container_of(RHS, struct FloatingConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mpf_uno(fLHS->value, fRHS->value)));
}

static struct ExprConstant *eval_builtin_isinf(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsFloatingConstant(constant))
        return CreateInvalidConstant(ctx);

    auto floating = container_of(constant, struct FloatingConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mpf_isinf(floating->value)));
}

static struct ExprConstant *eval_builtin_isinf_sign(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsFloatingConstant(constant))
        return CreateInvalidConstant(ctx);

    auto floating = container_of(constant, struct FloatingConstant, constant);

    int sign = 0;
    if (mpf_isinf(floating->value)) {
        sign = mpf_signbit(floating->value) ? -1 : 1;
    }

    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(sign));
}

static struct ExprConstant *eval_builtin_isnan(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsFloatingConstant(constant))
        return CreateInvalidConstant(ctx);

    auto floating = container_of(constant, struct FloatingConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mpf_isnan(floating->value)));
}

static struct ExprConstant *eval_builtin_isnormal(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsFloatingConstant(constant))
        return CreateInvalidConstant(ctx);

    auto floating = container_of(constant, struct FloatingConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mpf_isnormal(floating->value)));
}

static struct ExprConstant *eval_builtin_issignaling(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsFloatingConstant(constant))
        return CreateInvalidConstant(ctx);

    auto floating = container_of(constant, struct FloatingConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mpf_issignaling(floating->value)));
}

static struct ExprConstant *eval_builtin_issubnormal(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsFloatingConstant(constant))
        return CreateInvalidConstant(ctx);

    auto floating = container_of(constant, struct FloatingConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mpf_issubnormal(floating->value)));
}

static struct ExprConstant *eval_builtin_iszero(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsFloatingConstant(constant))
        return CreateInvalidConstant(ctx);

    auto floating = container_of(constant, struct FloatingConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mpf_iszero(floating->value)));
}

static struct ExprConstant *eval_builtin_memchr(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct ExprConstant *ptr = expr_evaluate(ctx, arg1);
    struct ExprConstant *chr = expr_evaluate(ctx, arg2);
    struct ExprConstant *len = expr_evaluate(ctx, arg3);

    if (IsInvalidConstant(ptr) || !IsIntegerConstant(chr) || !IsIntegerConstant(len))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(len, struct IntegerConstant, constant);
    size_t size = mps_to_u64(integral->value);

    if (!size)
        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));

    if (IsStringConstant(ptr)) {
        auto string = container_of(ptr, struct StringConstant, constant);
        struct sv sv = sv_slice(string->value, string->offset, string->value.size);

        if (size > sv.size + 1)
            return CreateInvalidConstant(ctx);

        auto integral = container_of(chr, struct IntegerConstant, constant);
        unsigned char target = mps_to_u64(integral->value);

        for (size_t i = 0; i < size; i++) {
            unsigned char byte = i < sv.size ? sv.data[i] : 0;

            if (byte == target)
                return CreateStringConstant(ctx, sv, i);
        }

        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));
    }

    return CreateInvalidConstant(ctx);
}

static struct ExprConstant *eval_builtin_memcmp(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct ExprConstant *lhs = expr_evaluate(ctx, arg1);
    struct ExprConstant *rhs = expr_evaluate(ctx, arg2);
    struct ExprConstant *len = expr_evaluate(ctx, arg3);

    if (IsInvalidConstant(lhs) || IsInvalidConstant(rhs) || !IsIntegerConstant(len))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(len, struct IntegerConstant, constant);
    size_t size = mps_to_u64(integral->value);

    if (!size)
        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));

    if (IsStringConstant(lhs) && IsStringConstant(rhs)) {
        auto sLHS = container_of(lhs, struct StringConstant, constant);
        auto sRHS = container_of(rhs, struct StringConstant, constant);

        struct sv a = sv_slice(sLHS->value, sLHS->offset, sLHS->value.size);
        struct sv b = sv_slice(sRHS->value, sRHS->offset, sRHS->value.size);

        if (size > a.size + 1 || size > b.size + 1)
            return CreateInvalidConstant(ctx);

        for (size_t i = 0; i < size; i++) {
            unsigned char lhs_byte = i < a.size ? a.data[i] : 0;
            unsigned char rhs_byte = i < b.size ? b.data[i] : 0;

            if (lhs_byte != rhs_byte)
                return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(lhs_byte < rhs_byte ? -1 : 1));
        }

        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));
    }

    return CreateInvalidConstant(ctx);
}

static struct ExprConstant *eval_builtin_memcpy(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct ExprConstant *dst = expr_evaluate(ctx, arg1);
    struct ExprConstant *src = expr_evaluate(ctx, arg2);
    struct ExprConstant *len = expr_evaluate(ctx, arg3);

    if (IsInvalidConstant(dst) || IsInvalidConstant(src) || !IsIntegerConstant(len))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(len, struct IntegerConstant, constant);
    if (mps_sign(integral->value))
        return CreateInvalidConstant(ctx);

    return dst;
}

static struct ExprConstant *eval_builtin_memmove(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct ExprConstant *dst = expr_evaluate(ctx, arg1);
    struct ExprConstant *src = expr_evaluate(ctx, arg2);
    struct ExprConstant *len = expr_evaluate(ctx, arg3);

    if (IsInvalidConstant(dst) || IsInvalidConstant(src) || !IsIntegerConstant(len))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(len, struct IntegerConstant, constant);
    if (mps_sign(integral->value))
        return CreateInvalidConstant(ctx);

    return dst;
}

static struct ExprConstant *eval_builtin_wmemcpy(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct ExprConstant *dst = expr_evaluate(ctx, arg1);
    struct ExprConstant *src = expr_evaluate(ctx, arg2);
    struct ExprConstant *len = expr_evaluate(ctx, arg3);

    if (IsInvalidConstant(dst) || IsInvalidConstant(src) || !IsIntegerConstant(len))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(len, struct IntegerConstant, constant);
    if (mps_sign(integral->value))
        return CreateInvalidConstant(ctx);

    return dst;
}

static struct ExprConstant *eval_builtin_wmemmove(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct ExprConstant *dst = expr_evaluate(ctx, arg1);
    struct ExprConstant *src = expr_evaluate(ctx, arg2);
    struct ExprConstant *len = expr_evaluate(ctx, arg3);

    if (IsInvalidConstant(dst) || IsInvalidConstant(src) || !IsIntegerConstant(len))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(len, struct IntegerConstant, constant);
    if (mps_sign(integral->value))
        return CreateInvalidConstant(ctx);

    return dst;
}

static struct ExprConstant *eval_builtin_object_size(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto ptr = list_first_entry(&expr->args, struct Expr, node);
    auto type = list_next_entry(ptr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, type);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    u64 mode = mps_to_u64(integral->value);
    assert(mode <= 3);

    size_t size = expr_object_size(ctx, ptr);
    if (size > 0)
        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(size));

    if (mode == 3)
        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));

    return CreateInvalidConstant(ctx);
}

static struct ExprConstant *eval_builtin_parity(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base,
                                   mps_new(mpi_band_imm_u(mpi_popcnt(integral->value.mpi), 1), false));
}

static struct ExprConstant *eval_builtin_popcount(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct VectorConstant *constant = eval_lanes(ctx, arg);
    struct Type *type = GetScalarType(expr->type->base);

    struct ExprConstant *lanes = CreateVectorConstant(ctx, constant->count);
    auto result = container_of(lanes, struct VectorConstant, constant);

    for (size_t i = 0; i < constant->count; i++) {
        if (!IsIntegerConstant(constant->elems[i]))
            return CreateInvalidConstant(ctx);

        auto integral = container_of(constant->elems[i], struct IntegerConstant, constant);
        result->elems[i] = CreateIntegerConstantAs(ctx, type, mps_new(mpi_popcnt(integral->value.mpi), false));
    }

    return lanes_value(expr->type->base, result);
}

static struct ExprConstant *eval_builtin_rotate_left(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg1);
    struct ExprConstant *amount = expr_evaluate(ctx, arg2);

    if (!IsIntegerConstant(constant) || !IsIntegerConstant(amount))
        return CreateInvalidConstant(ctx);

    auto ivalue = container_of(constant, struct IntegerConstant, constant);
    auto iamount = container_of(amount, struct IntegerConstant, constant);

    struct mpi input = ivalue->value.mpi;
    struct mpi shift = iamount->value.mpi;

    if (shift.size < input.size)
        shift = mpi_uextend(shift, input.size);

    if (shift.size > input.size)
        shift = mpi_ireduce(shift, input.size);

    return CreateIntegerConstantAs(ctx, expr->type->base, mps_new(mpi_rotl(input, shift), false));
}

static struct ExprConstant *eval_builtin_rotate_right(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg1);
    struct ExprConstant *amount = expr_evaluate(ctx, arg2);

    if (!IsIntegerConstant(constant) || !IsIntegerConstant(amount))
        return CreateInvalidConstant(ctx);

    auto ivalue = container_of(constant, struct IntegerConstant, constant);
    auto iamount = container_of(amount, struct IntegerConstant, constant);

    struct mpi input = ivalue->value.mpi;
    struct mpi shift = iamount->value.mpi;

    if (shift.size < input.size)
        shift = mpi_uextend(shift, input.size);

    if (shift.size > input.size)
        shift = mpi_ireduce(shift, input.size);

    return CreateIntegerConstantAs(ctx, expr->type->base, mps_new(mpi_rotr(input, shift), false));
}

static struct ExprConstant *eval_builtin_signbit(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsFloatingConstant(constant))
        return CreateInvalidConstant(ctx);

    auto floating = container_of(constant, struct FloatingConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mpf_signbit(floating->value)));
}

static struct ExprConstant *eval_builtin_stdc_bit_ceil(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    struct mpi input = integral->value.mpi;

    struct mpi one = mpi_new(input.size, 1, 0);
    if (mpi_ule_imm_u(input, 1))
        return CreateIntegerConstantAs(ctx, expr->type->base, mps_new(one, false));

    int shift = mpi_ilog2(mpi_isub_imm_u(input, 1)) + 1;
    return CreateIntegerConstantAs(ctx, expr->type->base, mps_new(mpi_ishl_imm_u(one, shift), false));
}

static struct ExprConstant *eval_builtin_stdc_bit_floor(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    struct mpi input = integral->value.mpi;

    if (!mpi_usign(input))
        return CreateIntegerConstantAs(ctx, expr->type->base, mps_new(mpi_umin_new(input.size), false));

    struct mpi one = mpi_new(input.size, 1, 0);
    return CreateIntegerConstantAs(ctx, expr->type->base, mps_new(mpi_ishl_imm_u(one, mpi_ilog2(input)), false));
}

static struct ExprConstant *eval_builtin_stdc_bit_width(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    struct mpi input = integral->value.mpi;
    return CreateIntegerConstantAs(ctx, expr->type->base,
                                   mps_new(mpi_ineg(mpi_isub_imm_u(mpi_clz(input), input.size)), false));
}

static struct ExprConstant *eval_builtin_stdc_count_ones(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base, mps_new(mpi_popcnt(integral->value.mpi), false));
}

static struct ExprConstant *eval_builtin_stdc_count_zeros(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base, mps_new(mpi_popcnt(mpi_bnot(integral->value.mpi)), false));
}

static struct ExprConstant *eval_builtin_stdc_first_leading_one(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    struct mpi input = integral->value.mpi;

    struct mpi result;
    if (!mpi_usign(input))
        result = mpi_umin_new(input.size);
    else
        result = mpi_iadd_imm_u(mpi_clz(input), 1);

    return CreateIntegerConstantAs(ctx, expr->type->base, mps_new(result, false));
}

static struct ExprConstant *eval_builtin_stdc_first_leading_zero(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    struct mpi input = mpi_bnot(integral->value.mpi);

    struct mpi result;
    if (!mpi_usign(input))
        result = mpi_umin_new(input.size);
    else
        result = mpi_iadd_imm_u(mpi_clz(input), 1);

    return CreateIntegerConstantAs(ctx, expr->type->base, mps_new(result, false));
}

static struct ExprConstant *eval_builtin_stdc_first_trailing_one(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    struct mpi input = integral->value.mpi;

    struct mpi result;
    if (!mpi_usign(input))
        result = mpi_umin_new(input.size);
    else
        result = mpi_iadd_imm_u(mpi_ctz(input), 1);

    return CreateIntegerConstantAs(ctx, expr->type->base, mps_new(result, false));
}

static struct ExprConstant *eval_builtin_stdc_first_trailing_zero(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    struct mpi input = mpi_bnot(integral->value.mpi);

    struct mpi result;
    if (!mpi_usign(input))
        result = mpi_umin_new(input.size);
    else
        result = mpi_iadd_imm_u(mpi_ctz(input), 1);

    return CreateIntegerConstantAs(ctx, expr->type->base, mps_new(result, false));
}

static struct ExprConstant *eval_builtin_stdc_has_single_bit(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mpi_eq_imm_u(mpi_popcnt(integral->value.mpi), 1)));
}

static struct ExprConstant *eval_builtin_stdc_leading_ones(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base, mps_new(mpi_clz(mpi_bnot(integral->value.mpi)), false));
}

static struct ExprConstant *eval_builtin_stdc_leading_zeros(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base, mps_new(mpi_clz(integral->value.mpi), false));
}

static struct ExprConstant *eval_builtin_stdc_trailing_ones(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base, mps_new(mpi_ctz(mpi_bnot(integral->value.mpi)), false));
}

static struct ExprConstant *eval_builtin_stdc_trailing_zeros(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsIntegerConstant(constant))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(constant, struct IntegerConstant, constant);
    return CreateIntegerConstantAs(ctx, expr->type->base, mps_new(mpi_ctz(integral->value.mpi), false));
}

static struct ExprConstant *eval_builtin_strchr(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct ExprConstant *ptr = expr_evaluate(ctx, arg1);
    struct ExprConstant *chr = expr_evaluate(ctx, arg2);

    if (!IsStringConstant(ptr) || !IsIntegerConstant(chr))
        return CreateInvalidConstant(ctx);

    auto string = container_of(ptr, struct StringConstant, constant);
    struct sv sv = sv_slice(string->value, string->offset, string->value.size);

    auto integral = container_of(chr, struct IntegerConstant, constant);
    unsigned char target = mps_to_u64(integral->value);

    for (size_t i = 0; i <= sv.size; i++) {
        unsigned char byte = i < sv.size ? sv.data[i] : 0;

        if (byte == target)
            return CreateStringConstant(ctx, sv, i);

        if (byte == '\0')
            return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));
    }

    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));
}

static struct ExprConstant *eval_builtin_strcmp(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct ExprConstant *lhs = expr_evaluate(ctx, arg1);
    struct ExprConstant *rhs = expr_evaluate(ctx, arg2);

    if (!IsStringConstant(lhs) || !IsStringConstant(rhs))
        return CreateInvalidConstant(ctx);

    auto sLHS = container_of(lhs, struct StringConstant, constant);
    auto sRHS = container_of(rhs, struct StringConstant, constant);

    struct sv lhs_value = sv_slice(sLHS->value, sLHS->offset, sLHS->value.size);
    struct sv rhs_value = sv_slice(sRHS->value, sRHS->offset, sRHS->value.size);

    size_t lhs_length = lhs_value.size;
    size_t rhs_length = rhs_value.size;

    size_t length = max(lhs_length, rhs_length);
    for (size_t i = 0; i <= length; i++) {
        unsigned char lhs_byte = i < lhs_length ? lhs_value.data[i] : 0;
        unsigned char rhs_byte = i < rhs_length ? rhs_value.data[i] : 0;

        if (lhs_byte != rhs_byte)
            return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(lhs_byte < rhs_byte ? -1 : 1));

        if (lhs_byte == '\0')
            return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));
    }

    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));
}

static struct ExprConstant *eval_builtin_strlen(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsStringConstant(constant))
        return CreateInvalidConstant(ctx);

    auto string = container_of(constant, struct StringConstant, constant);
    struct sv sv = sv_slice(string->value, string->offset, string->value.size);

    for (size_t i = 0; i < sv.size; i++) {
        if (sv.data[i] == '\0')
            return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(i));
    }

    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(sv.size));
}

static struct ExprConstant *eval_builtin_strncmp(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct ExprConstant *lhs = expr_evaluate(ctx, arg1);
    struct ExprConstant *rhs = expr_evaluate(ctx, arg2);
    struct ExprConstant *len = expr_evaluate(ctx, arg3);

    if (IsInvalidConstant(lhs) || IsInvalidConstant(rhs) || !IsIntegerConstant(len))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(len, struct IntegerConstant, constant);
    size_t size = mps_to_u64(integral->value);

    if (size == 0)
        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));

    if (!IsStringConstant(lhs) || !IsStringConstant(rhs))
        return CreateInvalidConstant(ctx);

    auto sLHS = container_of(lhs, struct StringConstant, constant);
    auto sRHS = container_of(rhs, struct StringConstant, constant);

    struct sv lhs_value = sv_slice(sLHS->value, sLHS->offset, sLHS->value.size);
    struct sv rhs_value = sv_slice(sRHS->value, sRHS->offset, sRHS->value.size);

    size_t lhs_length = lhs_value.size;
    size_t rhs_length = rhs_value.size;

    if (size > lhs_length + 1 || size > rhs_length + 1)
        return CreateInvalidConstant(ctx);

    for (size_t i = 0; i < size; i++) {
        unsigned char lhs_byte = i < lhs_length ? lhs_value.data[i] : 0;
        unsigned char rhs_byte = i < rhs_length ? rhs_value.data[i] : 0;

        if (lhs_byte != rhs_byte)
            return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(lhs_byte < rhs_byte ? -1 : 1));

        if (lhs_byte == '\0')
            return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));
    }

    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));
}

static struct ExprConstant *eval_builtin_wcschr(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct ExprConstant *ptr = expr_evaluate(ctx, arg1);
    struct ExprConstant *chr = expr_evaluate(ctx, arg2);

    if (!IsWideStringConstant(ptr) || !IsIntegerConstant(chr))
        return CreateInvalidConstant(ctx);

    auto string = container_of(ptr, struct WideStringConstant, constant);
    struct sv sv = sv_slice(string->value, string->offset, string->value.size);

    auto integral = container_of(chr, struct IntegerConstant, constant);
    unsigned char target = mps_to_u64(integral->value);

    for (size_t i = 0; i <= sv.size; i++) {
        unsigned char byte = i < sv.size ? sv.data[i] : 0;

        if (byte == target)
            return CreateWideStringConstant(ctx, sv, i);

        if (byte == '\0')
            return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));
    }

    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));
}

static struct ExprConstant *eval_builtin_wcscmp(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct ExprConstant *lhs = expr_evaluate(ctx, arg1);
    struct ExprConstant *rhs = expr_evaluate(ctx, arg2);

    if (!IsWideStringConstant(lhs) || !IsWideStringConstant(rhs))
        return CreateInvalidConstant(ctx);

    auto sLHS = container_of(lhs, struct WideStringConstant, constant);
    auto sRHS = container_of(rhs, struct WideStringConstant, constant);

    struct sv lhs_value = sv_slice(sLHS->value, sLHS->offset, sLHS->value.size);
    struct sv rhs_value = sv_slice(sRHS->value, sRHS->offset, sRHS->value.size);

    size_t lhs_length = lhs_value.size;
    size_t rhs_length = rhs_value.size;

    size_t length = max(lhs_length, rhs_length);
    for (size_t i = 0; i <= length; i++) {
        unsigned char lhs_byte = i < lhs_length ? lhs_value.data[i] : 0;
        unsigned char rhs_byte = i < rhs_length ? rhs_value.data[i] : 0;

        if (lhs_byte != rhs_byte)
            return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(lhs_byte < rhs_byte ? -1 : 1));

        if (lhs_byte == '\0')
            return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));
    }

    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));
}

static struct ExprConstant *eval_builtin_wcslen(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx, arg);
    if (!IsWideStringConstant(constant))
        return CreateInvalidConstant(ctx);

    auto string = container_of(constant, struct WideStringConstant, constant);
    struct sv sv = sv_slice(string->value, string->offset, string->value.size);

    for (size_t i = 0; i < sv.size; i++) {
        if (sv.data[i] == '\0')
            return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(i));
    }

    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(sv.size));
}

static struct ExprConstant *eval_builtin_wcsncmp(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct ExprConstant *lhs = expr_evaluate(ctx, arg1);
    struct ExprConstant *rhs = expr_evaluate(ctx, arg2);
    struct ExprConstant *len = expr_evaluate(ctx, arg3);

    if (IsInvalidConstant(lhs) || IsInvalidConstant(rhs) || !IsIntegerConstant(len))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(len, struct IntegerConstant, constant);
    size_t size = mps_to_u64(integral->value);

    if (!size)
        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));

    if (!IsWideStringConstant(lhs) || !IsWideStringConstant(rhs))
        return CreateInvalidConstant(ctx);

    auto LHS = container_of(lhs, struct WideStringConstant, constant);
    auto RHS = container_of(rhs, struct WideStringConstant, constant);

    struct sv sLHS = sv_slice(LHS->value, LHS->offset, LHS->value.size);
    struct sv sRHS = sv_slice(RHS->value, RHS->offset, RHS->value.size);

    if (size > sLHS.size + 1 || size > sRHS.size + 1)
        return CreateInvalidConstant(ctx);

    for (size_t i = 0; i < size; i++) {
        unsigned char a = i < sLHS.size ? sLHS.data[i] : 0;
        unsigned char b = i < sRHS.size ? sRHS.data[i] : 0;

        if (a != b)
            return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(a < b ? -1 : 1));

        if (a == '\0')
            return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));
    }

    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));
}

static struct ExprConstant *eval_builtin_wmemchr(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct ExprConstant *ptr = expr_evaluate(ctx, arg1);
    struct ExprConstant *chr = expr_evaluate(ctx, arg2);
    struct ExprConstant *len = expr_evaluate(ctx, arg3);

    if (IsInvalidConstant(ptr) || !IsIntegerConstant(chr) || !IsIntegerConstant(len))
        return CreateInvalidConstant(ctx);

    auto ilen = container_of(len, struct IntegerConstant, constant);
    size_t size = mps_to_u64(ilen->value);

    if (!size)
        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));

    if (!IsWideStringConstant(ptr))
        return CreateInvalidConstant(ctx);

    auto string = container_of(ptr, struct WideStringConstant, constant);
    struct sv sv = sv_slice(string->value, string->offset, string->value.size);

    if (size > sv.size + 1)
        return CreateInvalidConstant(ctx);

    auto ichr = container_of(chr, struct IntegerConstant, constant);
    unsigned char target = mps_to_u64(ichr->value);

    for (size_t i = 0; i < size; i++) {
        unsigned char byte = i < sv.size ? sv.data[i] : 0;

        if (byte == target)
            return CreateWideStringConstant(ctx, sv, i);
    }

    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));
}

static struct ExprConstant *eval_builtin_wmemcmp(struct ASTContext *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct ExprConstant *lhs = expr_evaluate(ctx, arg1);
    struct ExprConstant *rhs = expr_evaluate(ctx, arg2);
    struct ExprConstant *len = expr_evaluate(ctx, arg3);

    if (IsInvalidConstant(lhs) || IsInvalidConstant(rhs) || !IsIntegerConstant(len))
        return CreateInvalidConstant(ctx);

    auto integral = container_of(len, struct IntegerConstant, constant);
    size_t size = mps_to_u64(integral->value);

    if (!size)
        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));

    if (!IsWideStringConstant(lhs) || !IsWideStringConstant(rhs))
        return CreateInvalidConstant(ctx);

    auto LHS = container_of(lhs, struct WideStringConstant, constant);
    auto RHS = container_of(rhs, struct WideStringConstant, constant);

    struct sv sLHS = sv_slice(LHS->value, LHS->offset, LHS->value.size);
    struct sv sRHS = sv_slice(RHS->value, RHS->offset, RHS->value.size);

    if (size > sLHS.size + 1 || size > sRHS.size + 1)
        return CreateInvalidConstant(ctx);

    for (size_t i = 0; i < size; i++) {
        unsigned char a = i < sLHS.size ? sLHS.data[i] : 0;
        unsigned char b = i < sRHS.size ? sRHS.data[i] : 0;

        if (a != b)
            return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(a < b ? -1 : 1));
    }

    return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));
}

static struct ExprConstant *eval_call_expr(struct ASTContext *ctx, struct CallExpr *expr)
{
    enum BuiltinFunctionClass builtin = expr_builtin_function(expr->callee);
    if (builtin == BI_NONE)
        return CreateInvalidConstant(ctx);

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
        struct ExprConstant *constant = expr_evaluate(ctx, arg);
        return IsVectorConstant(constant) ? CreateInvalidConstant(ctx) : constant;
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
        return CreateIntegerConstantAs(ctx, expr->type->base, mps_new(value, false));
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

        struct ExprConstant *real = expr_evaluate(ctx, arg1);
        struct ExprConstant *imag = expr_evaluate(ctx, arg2);

        if (!IsFloatingConstant(real) || !IsFloatingConstant(imag))
            return CreateInvalidConstant(ctx);

        auto a = container_of(real, struct FloatingConstant, constant);
        auto b = container_of(imag, struct FloatingConstant, constant);
        return CreateComplexFloatingConstant(ctx, a->value, b->value);
    }

    case BI__builtin_constant_p: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct Type *canon = type_canonical(arg->type->base);
        if (!IsScalarType(canon))
            return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(0));

        struct ExprConstant *constant = expr_evaluate(ctx, arg);
        return CreateIntegerConstantAs(ctx, expr->type->base,
                                       u64_to_mps(IsCompileTimeConstant(constant) && !IsLValueConstant(constant)));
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
        return expr_evaluate(ctx, arg);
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
        return CreateFloatingConstant(ctx, mpf_inf(false, semantics));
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
        return expr_evaluate(ctx, arg);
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
        return CreateInvalidConstant(ctx);
    }
}

static struct ExprConstant *eval_vector_bitcast(struct ASTContext *ctx, struct CastExpr *expr,
                                                struct ExprConstant *constant)
{
    if (IsInvalidConstant(constant))
        return constant;

    struct Type *src = type_canonical(expr->sub->type->base);
    struct Type *dst = type_canonical(expr->type->base);

    size_t src_count = 1;
    size_t dst_count = container_of(dst, struct VectorType, type)->count;

    struct ExprConstant **input = &constant;
    if (IsVectorConstant(constant)) {
        auto vector = container_of(constant, struct VectorConstant, constant);
        input = vector->elems;
        src_count = vector->count;
        src = type_canonical(GetElementType(ctx, expr->sub->type)->base);
    }

    dst = type_canonical(GetElementType(ctx, expr->type)->base);
    if (IsBitIntType(dst))
        return CreateInvalidConstant(ctx);

    size_t src_size = type_sizeof(ctx, src);
    size_t src_bits = type_bitsof(ctx, src);

    size_t dst_size = type_sizeof(ctx, dst);
    size_t dst_bits = type_bitsof(ctx, dst);

    if (src_bits != src_size * 8 || dst_bits != dst_size * 8)
        return CreateInvalidConstant(ctx);

    unsigned char *bytes = arena_bump(&ctx->arena, src_count * src_size);
    for (size_t i = 0; i < src_count; i++) {
        if (IsIntegerConstant(input[i])) {
            auto integer = container_of(input[i], struct IntegerConstant, constant);
            mpi_memcpy(bytes + i * src_size, integer->value.mpi);
        } else {
            auto floating = container_of(input[i], struct FloatingConstant, constant);
            mpf_memcpy(bytes + i * src_size, floating->value);
        }
    }

    struct ExprConstant *result = CreateVectorConstant(ctx, dst_count);
    auto output = container_of(result, struct VectorConstant, constant);

    for (size_t i = 0; i < output->count; i++) {
        u64 words[2] = {};
        memcpy(words, bytes + i * dst_size, dst_size);

        struct mpi bits = mpi_new(dst_bits, words[0], words[1]);
        if (IsIntegerType(dst)) {
            bool sign = IsSignedIntegerOrEnumerationType(ctx, dst);
            output->elems[i] = CreateIntegerConstant(ctx, mps_new(bits, sign));
        } else {
            struct mpf_type type = type_float_semantics(ctx, dst);
            output->elems[i] = CreateFloatingConstant(ctx, mpi_to_mpf(bits, type));
        }
    }

    return result;
}

static struct ExprConstant *eval_cast_expr(struct ASTContext *ctx, struct CastExpr *expr)
{
    struct Expr *sub = expr_unsugar(expr->sub);
    struct ExprConstant *constant = expr_evaluate(ctx, sub);

    switch (expr->opcode) {
    case CE_NoOp:
    case CE_FunctionToPointerDecay:
        return constant;

    case CE_LValueToRValue:
        if (IsLValueConstant(constant))
            return CreateInvalidConstant(ctx);

        return constant;

    case CE_ToVoid:
        return CreateInvalidConstant(ctx);

    case CE_BitCast: {
        struct Type *dst = type_canonical(expr->type->base);
        if (IsVectorType(dst))
            return eval_vector_bitcast(ctx, expr, constant);

        struct Type *src = type_canonical(sub->type->base);
        if (IsVectorType(src))
            return CreateInvalidConstant(ctx);

        if (IsLValueConstant(constant) || IsArrayConstant(constant) || IsStringConstant(constant) ||
            IsWideStringConstant(constant))
            return constant;
    }

    case CE_IntegralToPointer:
    case CE_NullToPointer:
    case CE_IntegralCast:
    case CE_PointerToIntegral: {
        if (!IsIntegerConstant(constant))
            return CreateInvalidConstant(ctx);

        auto integral = container_of(constant, struct IntegerConstant, constant);
        struct mps value = type_normalize_integer(ctx, expr->type->base, integral->value);
        return CreateIntegerConstant(ctx, value);
    }

    case CE_IntegralToBoolean: {
        if (IsIntegerConstant(constant)) {
            auto integral = container_of(constant, struct IntegerConstant, constant);
            return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mps_sign(integral->value)));
        }

        if (IsVectorConstant(constant)) {
            auto src = container_of(constant, struct VectorConstant, constant);
            struct ExprConstant *result = CreateVectorConstant(ctx, src->count);

            auto dst = container_of(result, struct VectorConstant, constant);
            struct QualType *elem = GetElementType(ctx, expr->type);

            for (size_t i = 0; i < src->count; i++) {
                dst->elems[i] = CreateIntegerConstantAs(ctx, elem->base, u64_to_mps(!IsZeroConstant(src->elems[i])));
            }

            return result;
        }

        return CreateInvalidConstant(ctx);
    }

    case CE_BooleanToSignedIntegral: {
        if (!IsIntegerConstant(constant))
            return CreateInvalidConstant(ctx);

        auto integral = container_of(constant, struct IntegerConstant, constant);
        struct mps mask = type_normalize_integer(ctx, expr->type->base, integral->value);
        return CreateIntegerConstant(ctx, mps_neg(mask));
    }

    case CE_IntegralToFloating: {
        if (!IsIntegerConstant(constant))
            return CreateInvalidConstant(ctx);

        auto integral = container_of(constant, struct IntegerConstant, constant);
        struct mpf_type semantics = type_float_semantics(ctx, expr->type->base);
        return CreateFloatingConstant(ctx, mps_to_mpf(integral->value, semantics));
    }

    case CE_FloatingCast: {
        if (!IsFloatingConstant(constant))
            return CreateInvalidConstant(ctx);

        auto floating = container_of(constant, struct FloatingConstant, constant);
        return CreateFloatingConstant(ctx, mpf_convert(floating->value, type_float_semantics(ctx, expr->type->base)));
    }

    case CE_FloatingToIntegral: {
        if (!IsFloatingConstant(constant))
            return CreateInvalidConstant(ctx);

        auto floating = container_of(constant, struct FloatingConstant, constant);
        struct Type *canon = type_canonical(expr->type->base);

        size_t size = type_bitsof(ctx, canon);
        return CreateIntegerConstant(ctx,
                                     mpf_to_mps(floating->value, size, IsSignedIntegerOrEnumerationType(ctx, canon)));
    }

    case CE_FloatingToBoolean: {
        if (!IsFloatingConstant(constant))
            return CreateInvalidConstant(ctx);

        auto floating = container_of(constant, struct FloatingConstant, constant);
        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mpf_sign(floating->value)));
    }

    case CE_PointerToBoolean: {
        if (IsStringConstant(constant) || IsWideStringConstant(constant))
            return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(1));

        if (!IsIntegerConstant(constant))
            return CreateInvalidConstant(ctx);

        auto integral = container_of(constant, struct IntegerConstant, constant);
        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(mps_sign(integral->value)));
    }

    case CE_ArrayToPointerDecay: {
        if (sub->kind == StringLiteral || sub->kind == PredefinedExpr) {
            auto str = container_of(sub, struct StringLiteral, expr);
            struct QualType *element = GetElementType(ctx, sub->type);

            if (IsCharType(element->base))
                return CreateStringConstant(ctx, str->value, 0);

            return CreateWideStringConstant(ctx, str->value, 0);
        }

        struct ExprConstant *address = eval_lvalue_address(ctx, sub);
        if (IsLValueConstant(address))
            return address;

        if (IsArrayConstant(constant))
            return constant;

        return CreateInvalidConstant(ctx);
    }

    case CE_IntegralRealToComplex: {
        if (!IsIntegerConstant(constant))
            return CreateInvalidConstant(ctx);

        auto integer = container_of(constant, struct IntegerConstant, constant);
        struct QualType *elem = GetElementType(ctx, expr->type);
        struct mps zero = type_normalize_integer(ctx, elem->base, u64_to_mps(0));
        return CreateComplexIntegerConstant(ctx, integer->value, zero);
    }

    case CE_FloatingRealToComplex: {
        if (!IsFloatingConstant(constant))
            return CreateInvalidConstant(ctx);

        auto floating = container_of(constant, struct FloatingConstant, constant);
        struct QualType *elem = GetElementType(ctx, expr->type);
        struct mpf zero = f64_to_mpf(0.0, type_float_semantics(ctx, elem->base));
        return CreateComplexFloatingConstant(ctx, floating->value, zero);
    }

    case CE_IntegralComplexToReal: {
        if (!IsComplexIntegerConstant(constant))
            return CreateInvalidConstant(ctx);

        auto complex = container_of(constant, struct ComplexIntegerConstant, constant);
        return CreateIntegerConstant(ctx, complex->real);
    }

    case CE_FloatingComplexToReal: {
        if (!IsComplexFloatingConstant(constant))
            return CreateInvalidConstant(ctx);

        auto complex = container_of(constant, struct ComplexFloatingConstant, constant);
        return CreateFloatingConstant(ctx, complex->real);
    }

    case CE_IntegralComplexCast: {
        if (!IsComplexIntegerConstant(constant))
            return CreateInvalidConstant(ctx);

        auto complex = container_of(constant, struct ComplexIntegerConstant, constant);
        struct QualType *elem = GetElementType(ctx, expr->type);

        struct mps real = type_normalize_integer(ctx, elem->base, complex->real);
        struct mps imag = type_normalize_integer(ctx, elem->base, complex->imag);
        return CreateComplexIntegerConstant(ctx, real, imag);
    }

    case CE_FloatingComplexCast: {
        if (!IsComplexFloatingConstant(constant))
            return CreateInvalidConstant(ctx);

        auto complex = container_of(constant, struct ComplexFloatingConstant, constant);
        struct QualType *elem = GetElementType(ctx, expr->type);
        struct mpf_type semantics = type_float_semantics(ctx, elem->base);

        struct mpf real = mpf_convert(complex->real, semantics);
        struct mpf imag = mpf_convert(complex->imag, semantics);
        return CreateComplexFloatingConstant(ctx, real, imag);
    }

    case CE_IntegralComplexToFloatingComplex: {
        if (!IsComplexIntegerConstant(constant))
            return CreateInvalidConstant(ctx);

        auto complex = container_of(constant, struct ComplexIntegerConstant, constant);
        struct QualType *elem = GetElementType(ctx, expr->type);
        struct mpf_type semantics = type_float_semantics(ctx, elem->base);

        struct mpf real = mps_to_mpf(complex->real, semantics);
        struct mpf imag = mps_to_mpf(complex->imag, semantics);
        return CreateComplexFloatingConstant(ctx, real, imag);
    }

    case CE_FloatingComplexToIntegralComplex: {
        if (!IsComplexFloatingConstant(constant))
            return CreateInvalidConstant(ctx);

        auto complex = container_of(constant, struct ComplexFloatingConstant, constant);
        struct QualType *elem = GetElementType(ctx, expr->type);

        size_t bits = type_bitsof(ctx, elem->base);
        bool is_signed = IsSignedIntegerOrEnumerationType(ctx, elem->base);

        struct mps real = mpf_to_mps(complex->real, bits, is_signed);
        struct mps imag = mpf_to_mps(complex->imag, bits, is_signed);
        return CreateComplexIntegerConstant(ctx, real, imag);
    }

    case CE_IntegralComplexToBoolean:
        if (!IsComplexIntegerConstant(constant))
            return CreateInvalidConstant(ctx);

        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(!IsZeroConstant(constant)));

    case CE_FloatingComplexToBoolean:
        if (!IsComplexFloatingConstant(constant))
            return CreateInvalidConstant(ctx);

        return CreateIntegerConstantAs(ctx, expr->type->base, u64_to_mps(!IsZeroConstant(constant)));

    case CE_VectorSplat: {
        if (IsInvalidConstant(constant))
            return CreateInvalidConstant(ctx);

        struct Type *canon = type_canonical(expr->type->base);
        auto type = container_of(canon, struct VectorType, type);

        struct ExprConstant *result = CreateVectorConstant(ctx, type->count);
        auto vector = container_of(result, struct VectorConstant, constant);

        for (size_t i = 0; i < type->count; i++) {
            vector->elems[i] = constant;
        }

        return result;
    }

    default:
        unreachable();
    }
}

static struct ExprConstant *eval_offsetof_expr(struct ASTContext *ctx, struct OffsetOfExpr *expr)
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

            struct ExprConstant *constant = expr_evaluate(ctx, it->index);
            if (!IsIntegerConstant(constant))
                return CreateLValueConstant(ctx, nullptr, 0);

            auto integral = container_of(constant, struct IntegerConstant, constant);
            offset += mps_to_s64(integral->value) * type_sizeof(ctx, array->elem->base);
            type = array->elem;
            continue;
        }

        return CreateInvalidConstant(ctx);
    }

    return CreateIntegerConstantAs(ctx, GetSizeType(ctx)->base, u64_to_mps(offset));
}

struct ExprConstant *expr_evaluate(struct ASTContext *ctx, struct Expr *expr)
{
    expr = expr_unsugar(expr);
    switch (expr->kind) {
    case NullptrLiteralExpr:
        return CreateIntegerConstantAs(ctx, GetUIntPtrType(ctx)->base, u64_to_mps(0));

    case IntegerLiteral: {
        auto derived = container_of(expr, struct IntegerLiteral, expr);
        return CreateIntegerConstant(ctx, derived->value);
    }

    case BoolLiteralExpr: {
        auto derived = container_of(expr, struct BoolLiteral, expr);
        return CreateIntegerConstantAs(ctx, derived->type->base, u64_to_mps(derived->value));
    }

    case CharacterLiteral: {
        auto derived = container_of(expr, struct CharacterLiteral, expr);
        return CreateIntegerConstantAs(ctx, derived->type->base, u64_to_mps(derived->value));
    }

    case FloatingLiteral: {
        auto derived = container_of(expr, struct FloatingLiteral, expr);
        return CreateFloatingConstant(ctx, derived->value);
    }

    case StringLiteral:
    case PredefinedExpr: {
        auto derived = container_of(expr, struct StringLiteral, expr);

        struct sv str = derived->value;
        struct QualType *element = GetElementType(ctx, derived->type);

        struct ExprConstant *result = CreateArrayConstant(ctx, str.size + 1);
        auto array = container_of(result, struct ArrayConstant, constant);

        for (size_t i = 0; i < str.size; i++) {
            array->elems[i] = CreateIntegerConstantAs(ctx, element->base, u64_to_mps(str.data[i]));
        }

        array->elems[str.size] = CreateIntegerConstantAs(ctx, element->base, u64_to_mps(0));
        return result;
    }

    case ImplicitValueInitExpr:
        return CreateZeroConstant(ctx, expr->type->base);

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
                return expr_evaluate(ctx, first);

            size_t index = 0;
            size_t count = list_count_nodes(&derived->inits);

            struct ExprConstant *new = CreateArrayConstant(ctx, count);
            auto array = container_of(new, struct ArrayConstant, constant);

            struct Expr *it;
            list_for_each_entry (it, &derived->inits, node) {
                array->elems[index++] = expr_evaluate(ctx, it);
            }

            return new;
        }

        if (IsVectorType(canon)) {
            if (!list_empty(&derived->inits)) {
                auto first = list_first_entry(&derived->inits, struct Expr, node);
                struct Type *canon = type_canonical(first->type->base);

                if (IsVectorType(canon))
                    return expr_evaluate(ctx, first);
            }

            struct ExprConstant *constant = CreateZeroConstant(ctx, canon);
            auto vector = container_of(constant, struct VectorConstant, constant);

            size_t index = 0;

            struct Expr *it;
            list_for_each_entry (it, &derived->inits, node) {
                struct ExprConstant *elem = expr_evaluate(ctx, it);
                if (IsInvalidConstant(elem))
                    return elem;

                vector->elems[index++] = elem;
            }

            return constant;
        }

        unreachable();
    }

    case CompoundLiteralExpr: {
        auto derived = container_of(expr, struct CompoundLiteralExpr, expr);
        return expr_evaluate(ctx, &derived->init->expr);
    }

    case ArraySubscriptExpr: {
        auto derived = container_of(expr, struct ArraySubscriptExpr, expr);
        struct Type *canon = type_canonical(derived->LHS->type->base);
        if (!IsVectorType(canon) || !IsGLValueExpr(derived->LHS))
            return CreateInvalidConstant(ctx);

        struct ExprConstant *value = expr_evaluate(ctx, derived->LHS);
        struct ExprConstant *index = expr_evaluate(ctx, derived->RHS);
        if (IsInvalidConstant(value) || IsInvalidConstant(index))
            return CreateInvalidConstant(ctx);

        auto vector = container_of(value, struct VectorConstant, constant);
        auto integer = container_of(index, struct IntegerConstant, constant);
        if (mps_sign(integer->value) < 0 || mps_ge_imm_u(integer->value, vector->count))
            return CreateInvalidConstant(ctx);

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
        return expr_evaluate(ctx, derived->sub);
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
        return CreateInvalidConstant(ctx);
    }
}

bool expr_evaluate_bool(struct ASTContext *ctx, struct Expr *expr, bool *result)
{
    struct ExprConstant *constant = expr_evaluate(ctx, expr);
    if (!IsIntegerConstant(constant) && !IsFloatingConstant(constant) && !IsComplexIntegerConstant(constant) &&
        !IsComplexFloatingConstant(constant))
        return false;

    *result = !IsZeroConstant(constant);
    return true;
}
