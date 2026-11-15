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

struct mps apint_cast(struct ASTContext *ctx, struct mps value, struct Type *type)
{
    struct Type *canon = type_canonical(type);
    size_t size = type_bitsof(ctx, canon);

    if (value.size > size)
        value = mps_reduce(value, size);

    if (value.size < size)
        value = mps_extend(value, size);

    return mps_signed(value, IsSignedIntegerOrEnumerationType(ctx, canon));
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
