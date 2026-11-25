#include "codegen_expr.h"

#include "codegen_decl.h"
#include "codegen_stmt.h"
#include "codegen_type.h"

#include "linux/align.h"
#include "linux/array_size.h"
#include "linux/ilog2.h"
#include "linux/math.h"
#include "linux/minmax.h"

#include <assert.h>
#include <string.h>

static struct HirValue codegen_zero(struct codegen *ctx, struct Type *type)
{
    return hir_emit_zero(ctx->module, codegen_type(ctx, type));
}

static struct HirValue codegen_iconst(struct codegen *ctx, struct Type *type, struct mpi value)
{
    if (IsBoolType(type))
        return hir_emit_bool(ctx->module, mpi_to_u64(value));

    return hir_emit_integer(ctx->module, codegen_type(ctx, type), value);
}

static struct HirValue codegen_fconst(struct codegen *ctx, struct Type *type, struct mpf value)
{
    return hir_emit_float(ctx->module, codegen_type(ctx, type), value);
}

static struct HirValue codegen_add_imm(struct HirBuilder *ctx, struct HirValue lhs, u64 rhs)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue imm = hir_emit_integer(module, lhs.type, u64_to_mpi(rhs));
    return hir_emit_add(ctx, lhs, imm);
}

static struct HirValue codegen_mul_imm(struct HirBuilder *ctx, struct HirValue lhs, u64 rhs)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue imm = hir_emit_integer(module, lhs.type, u64_to_mpi(rhs));
    return hir_emit_mul(ctx, lhs, imm);
}

static struct HirValue codegen_div_imm(struct HirBuilder *ctx, struct HirValue lhs, u64 rhs)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue imm = hir_emit_integer(module, lhs.type, u64_to_mpi(rhs));
    return hir_emit_div(ctx, lhs, imm);
}

static struct HirValue codegen_xor_imm(struct HirBuilder *ctx, struct HirValue lhs, u64 rhs)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue imm = hir_emit_integer(module, lhs.type, u64_to_mpi(rhs));
    return hir_emit_xor(ctx, lhs, imm);
}

static struct HirValue codegen_gep_imm(struct codegen *ctx, struct HirValue ptr, size_t index)
{
    auto ptr_ty = container_of(ptr.type, struct HirPointerType, type);
    if (hir_type_is_array(ptr_ty->pointee)) {
        auto array_ty = container_of(ptr_ty->pointee, struct HirArrayType, type);
        struct HirType *type = hir_type_pointer(ctx->module, array_ty->elem);
        ptr = hir_emit_bitcast(&ctx->builder, ptr, type);
    }

    if (index == 0)
        return ptr;

    struct HirValue idx = codegen_iconst(ctx, GetIntPtrType(ctx->ast)->base, u64_to_mpi(index));
    return hir_emit_ptr_stride(&ctx->builder, ptr, idx);
}

static void codegen_atomic_init(struct codegen *ctx, struct Type *type, struct HirValue addr, struct HirValue value)
{
    u64 size = type_sizeof(ctx->ast, type);
    if (DIV_ROUND_UP(value.type->size, 8) != size) {
        struct HirValue zero = hir_emit_integer(ctx->module, hir_type_i8(), u64_to_mpi(0));
        struct HirValue len = hir_emit_integer(ctx->module, hir_type_i64(), u64_to_mpi(size));
        hir_emit_memset(&ctx->builder, addr, zero, len);
    }

    hir_emit_store(&ctx->builder, addr, value);
}

static void codegen_array_tail(struct codegen *ctx, struct AggValueSlot *dst, struct Type *elem, u64 lo)
{
    auto ptr_ty = container_of(dst->addr.type, struct HirPointerType, type);
    auto array_ty = container_of(ptr_ty->pointee, struct HirArrayType, type);

    u64 hi = array_ty->count;
    if (dst->zeroed || lo >= hi)
        return;

    struct HirValue begin = codegen_gep_imm(ctx, dst->addr, lo);
    struct HirValue end = codegen_gep_imm(ctx, dst->addr, hi);

    struct MirBlock *bb_body = hir_block_new(&ctx->builder);
    struct MirBlock *bb_cont = hir_block_new(&ctx->builder);

    struct MirBlock *init_pred = ctx->builder.builder.current;
    hir_emit_br(&ctx->builder, bb_body);

    hir_builder_append(&ctx->builder, bb_body);
    struct HirValue result = hir_emit_phi(&ctx->builder, begin.type);

    struct Type *canon = type_canonical(elem);
    if (IsAtomicType(canon)) {
        struct HirValue zero = codegen_zero(ctx, canon);
        codegen_atomic_init(ctx, canon, result, zero);
    } else {
        codegen_zero_init(ctx, lvalue_new(result, nullptr));
    }

    struct HirValue next = codegen_gep_imm(ctx, result, 1);
    struct HirValue cond = hir_emit_eq(&ctx->builder, next, end);

    struct MirBlock *body_pred = ctx->builder.builder.current;
    hir_emit_brif(&ctx->builder, cond, bb_cont, bb_body);

    hir_phi_add_incoming(&ctx->builder, result, init_pred, begin);
    hir_phi_add_incoming(&ctx->builder, result, body_pred, next);
    hir_builder_append(&ctx->builder, bb_cont);
}

static void codegen_zero_padding(struct codegen *ctx, struct AggValueSlot *slot, u64 lo, u64 hi)
{
    if (slot->zeroed || lo >= hi)
        return;

    struct HirValue dst = slot->addr;
    if (lo != 0) {
        struct HirValue offset = hir_emit_integer(ctx->module, hir_type_i64(), u64_to_mpi(lo));
        struct HirType *ptr_ty = hir_type_pointer(ctx->module, hir_type_i8());
        dst = hir_emit_bitcast(&ctx->builder, dst, ptr_ty);
        dst = hir_emit_ptr_stride(&ctx->builder, dst, offset);
    }

    struct HirValue value = hir_emit_integer(ctx->module, hir_type_i8(), u64_to_mpi(0));
    struct HirValue len = hir_emit_integer(ctx->module, hir_type_i64(), u64_to_mpi(hi - lo));
    hir_emit_memset(&ctx->builder, dst, value, len);
}

static struct HirValue codegen_cast(struct codegen *ctx, struct HirValue value, struct Type *type);

static void codegen_aggregate_expr(struct codegen *ctx, struct Expr *expr, struct AggValueSlot *dst);

static struct HirValue codegen_scalar_expr(struct codegen *ctx, struct Expr *expr);

static struct HirValue codegen_constant_as(struct codegen *ctx, struct ExprConstant *constant, struct Type *type);

static struct HirValue codegen_complex_add(struct codegen *ctx, struct HirValue lhs, struct HirValue rhs)
{
    if (hir_type_is_complex(lhs.type) == hir_type_is_complex(rhs.type))
        return hir_emit_add(&ctx->builder, lhs, rhs);

    struct HirValue real, imag;
    if (hir_type_is_complex(lhs.type)) {
        real = hir_emit_complex_real(&ctx->builder, lhs);
        if (hir_type_is_floating(real.type))
            real.real = mir_emit_fadd(&ctx->builder.builder, real.real, rhs.real);
        else
            real.real = mir_emit_iadd(&ctx->builder.builder, real.real, rhs.real);
        imag = hir_emit_complex_imag(&ctx->builder, lhs);
    } else {
        struct HirValue c = hir_emit_complex_real(&ctx->builder, rhs);
        real = lhs;
        if (hir_type_is_floating(real.type))
            real.real = mir_emit_fadd(&ctx->builder.builder, real.real, c.real);
        else
            real.real = mir_emit_iadd(&ctx->builder.builder, real.real, c.real);
        imag = hir_emit_complex_imag(&ctx->builder, rhs);
    }

    return hir_emit_complex_create(&ctx->builder, real, imag);
}

static struct HirValue codegen_complex_sub(struct codegen *ctx, struct HirValue lhs, struct HirValue rhs)
{
    if (hir_type_is_complex(lhs.type) == hir_type_is_complex(rhs.type))
        return hir_emit_sub(&ctx->builder, lhs, rhs);

    struct HirValue real, imag;
    if (hir_type_is_complex(lhs.type)) {
        real = hir_emit_complex_real(&ctx->builder, lhs);
        if (hir_type_is_floating(real.type))
            real.real = mir_emit_fsub(&ctx->builder.builder, real.real, rhs.real);
        else
            real.real = mir_emit_isub(&ctx->builder.builder, real.real, rhs.real);
        imag = hir_emit_complex_imag(&ctx->builder, lhs);
    } else {
        struct HirValue c = hir_emit_complex_real(&ctx->builder, rhs);
        real = lhs;
        if (hir_type_is_floating(real.type))
            real.real = mir_emit_fsub(&ctx->builder.builder, real.real, c.real);
        else
            real.real = mir_emit_isub(&ctx->builder.builder, real.real, c.real);
        imag = hir_emit_complex_imag(&ctx->builder, rhs);
        imag = hir_emit_minus(&ctx->builder, imag);
    }

    return hir_emit_complex_create(&ctx->builder, real, imag);
}

static struct HirValue codegen_complex_mul(struct codegen *ctx, struct HirValue lhs, struct HirValue rhs)
{
    if (hir_type_is_complex(lhs.type) == hir_type_is_complex(rhs.type))
        return hir_emit_mul(&ctx->builder, lhs, rhs);

    struct HirValue real, imag;
    if (hir_type_is_complex(lhs.type)) {
        real = hir_emit_mul(&ctx->builder, hir_emit_complex_real(&ctx->builder, lhs), rhs);
        imag = hir_emit_mul(&ctx->builder, hir_emit_complex_imag(&ctx->builder, lhs), rhs);
    } else {
        real = hir_emit_mul(&ctx->builder, lhs, hir_emit_complex_real(&ctx->builder, rhs));
        imag = hir_emit_mul(&ctx->builder, lhs, hir_emit_complex_imag(&ctx->builder, rhs));
    }

    return hir_emit_complex_create(&ctx->builder, real, imag);
}

static struct HirValue codegen_complex_div(struct codegen *ctx, struct HirValue lhs, struct HirValue rhs)
{
    if (hir_type_is_complex(lhs.type) == hir_type_is_complex(rhs.type))
        return hir_emit_div(&ctx->builder, lhs, rhs);

    if (hir_type_is_complex(rhs.type)) {
        lhs = hir_emit_float_to_complex(&ctx->builder, lhs, rhs.type);
        return hir_emit_div(&ctx->builder, lhs, rhs);
    }

    struct HirValue real = hir_emit_div(&ctx->builder, hir_emit_complex_real(&ctx->builder, lhs), rhs);
    struct HirValue imag = hir_emit_div(&ctx->builder, hir_emit_complex_imag(&ctx->builder, lhs), rhs);
    return hir_emit_complex_create(&ctx->builder, real, imag);
}

static struct HirValue codegen_complex_eq(struct codegen *ctx, struct HirValue lhs, struct HirValue rhs)
{
    if (hir_type_is_complex(lhs.type) && !hir_type_is_complex(rhs.type))
        rhs = hir_emit_float_to_complex(&ctx->builder, rhs, lhs.type);

    if (!hir_type_is_complex(lhs.type) && hir_type_is_complex(rhs.type))
        lhs = hir_emit_float_to_complex(&ctx->builder, lhs, rhs.type);

    return hir_emit_eq(&ctx->builder, lhs, rhs);
}

static struct HirValue codegen_complex_ne(struct codegen *ctx, struct HirValue lhs, struct HirValue rhs)
{
    if (hir_type_is_complex(lhs.type) && !hir_type_is_complex(rhs.type))
        rhs = hir_emit_float_to_complex(&ctx->builder, rhs, lhs.type);

    if (!hir_type_is_complex(lhs.type) && hir_type_is_complex(rhs.type))
        lhs = hir_emit_float_to_complex(&ctx->builder, lhs, rhs.type);

    return hir_emit_ne(&ctx->builder, lhs, rhs);
}

static struct HirValue codegen_promoted_expr(struct codegen *ctx, struct Expr *expr, struct Type *promotion)
{
    if (!promotion)
        return codegen_expr(ctx, expr);

    struct Type *canon = type_canonical(expr->type->base);
    if (IsComplexType(promotion) && !IsComplexType(canon)) {
        auto complex = container_of(promotion, struct ComplexType, type);
        promotion = complex->elem->base;
    }

    if (expr->kind == ParenExpr) {
        auto derived = container_of(expr, struct ParenExpr, expr);
        return codegen_promoted_expr(ctx, derived->sub, promotion);
    }

    if (expr->kind == BinaryExpr) {
        auto derived = container_of(expr, struct BinaryExpr, expr);

        switch (derived->opcode) {
        case BE_Add: {
            struct HirValue lhs = codegen_promoted_expr(ctx, derived->LHS, promotion);
            struct HirValue rhs = codegen_promoted_expr(ctx, derived->RHS, promotion);
            return codegen_complex_add(ctx, lhs, rhs);
        }

        case BE_Sub: {
            struct HirValue lhs = codegen_promoted_expr(ctx, derived->LHS, promotion);
            struct HirValue rhs = codegen_promoted_expr(ctx, derived->RHS, promotion);
            return codegen_complex_sub(ctx, lhs, rhs);
        }

        case BE_Mul: {
            struct HirValue lhs = codegen_promoted_expr(ctx, derived->LHS, promotion);
            struct HirValue rhs = codegen_promoted_expr(ctx, derived->RHS, promotion);
            return codegen_complex_mul(ctx, lhs, rhs);
        }

        case BE_Div: {
            struct HirValue lhs = codegen_promoted_expr(ctx, derived->LHS, promotion);
            struct HirValue rhs = codegen_promoted_expr(ctx, derived->RHS, promotion);
            return codegen_complex_div(ctx, lhs, rhs);
        }

        default:
            break;
        }
    }

    if (expr->kind == UnaryExpr) {
        auto derived = container_of(expr, struct UnaryExpr, expr);

        switch (derived->opcode) {
        case UE_Plus:
            return codegen_promoted_expr(ctx, derived->sub, promotion);

        case UE_Minus:
            struct HirValue value = codegen_promoted_expr(ctx, derived->sub, promotion);
            return hir_emit_minus(&ctx->builder, value);

        default:
            break;
        }
    }

    struct HirValue value = codegen_expr(ctx, expr);
    return codegen_cast(ctx, value, promotion);
}

static void codegen_init_store_expr(struct codegen *ctx, struct Expr *expr, struct LValue dst, bool zeroed)
{
    if (zeroed && expr_zero(ctx->ast, expr))
        return;

    struct Type *canon = type_canonical(expr->type->base);
    if (IsAtomicType(canon)) {
        struct HirValue value = codegen_expr(ctx, expr);
        codegen_atomic_init(ctx, canon, dst.addr, value);
        return;
    }

    if (expr->kind == ImplicitValueInitExpr) {
        codegen_zero_init(ctx, dst);
        return;
    }

    if (IsScalarType(canon) || IsVectorType(canon)) {
        struct HirValue value = codegen_expr(ctx, expr);
        lvalue_store(ctx, dst, value);
        return;
    }

    struct AggValueSlot slot;
    value_slot_init(&slot, dst.addr, false);
    slot.zeroed = zeroed;

    assert(IsAggregateType(canon));
    codegen_aggregate_expr(ctx, expr, &slot);
}

static void codegen_init_expr(struct codegen *ctx, struct InitListExpr *expr, struct AggValueSlot *dst)
{
    struct Type *canon = type_canonical(expr->type->base);
    if (IsArrayType(canon)) {
        size_t i = 0;
        struct Expr *it;

        list_for_each_entry (it, &expr->inits, node) {
            struct LValue elem = lvalue_new(codegen_gep_imm(ctx, dst->addr, i++), nullptr);
            codegen_init_store_expr(ctx, it, elem, dst->zeroed);
        }

        if (IsConstantArrayType(canon)) {
            auto array = container_of(canon, struct IncompleteArrayType, type);
            codegen_array_tail(ctx, dst, array->elem->base, i);
        }

        return;
    }

    if (IsRecordType(canon)) {
        auto record_ty = container_of(canon, struct RecordType, type);
        struct RecordDecl *record = type_record_decl(record_ty);

        if (record->is_union) {
            auto init = list_first_entry(&expr->inits, struct Expr, node);
            struct LValue elem = codegen_member(ctx, &expr->field->vdecl, dst->addr);
            codegen_init_store_expr(ctx, init, elem, dst->zeroed);
            return;
        }

        size_t i = 0;
        u64 prev = 0;

        struct Expr *it;
        list_for_each_entry (it, &expr->inits, node) {
            struct FieldDecl *field = record_indexof(record, i++);
            if (it->kind != ImplicitValueInitExpr && dst->zeroed && expr_zero(ctx->ast, it))
                continue;

            u64 offset = record->layout->field_offsets[field->index] / 8;
            codegen_zero_padding(ctx, dst, prev, offset);

            struct LValue elem = codegen_member(ctx, &field->vdecl, dst->addr);
            codegen_init_store_expr(ctx, it, elem, dst->zeroed);

            prev = offset + type_sizeof(ctx->ast, field->type->base);
        }

        u64 size = type_sizeof(ctx->ast, canon);
        codegen_zero_padding(ctx, dst, prev, size);
        return;
    }

    unreachable();
}

static void codegen_try_init(struct codegen *ctx, struct Expr *expr, struct AggValueSlot *dst)
{
    if (dst->zeroed)
        return;

    u64 size = type_sizeof(ctx->ast, expr->type->base);
    if (size <= 16)
        return;

    size_t nonzero = expr_nonzero(ctx->ast, expr);
    if (size < nonzero * 4)
        return;

    codegen_zero_init(ctx, lvalue_new(dst->addr, nullptr));
    dst->zeroed = true;
}

static void codegen_aggregate_store(struct codegen *ctx, struct AggValueSlot *dst, struct HirValue value)
{
    if (hir_value_empty(dst->addr))
        return;

    auto ptr_ty = container_of(dst->addr.type, struct HirPointerType, type);
    struct HirType *type = ptr_ty->pointee;

    u64 size = ALIGN(DIV_ROUND_UP(type->size, 8), type->alignment);
    if (size > 0) {
        struct HirValue len = hir_emit_integer(ctx->module, hir_type_i64(), u64_to_mpi(size));
        hir_emit_memcpy(&ctx->builder, dst->addr, value, len);
    }
}

static void codegen_aggregate_expr(struct codegen *ctx, struct Expr *expr, struct AggValueSlot *dst)
{
    struct Type *canon = type_canonical(expr->type->base);
    assert(IsAggregateType(canon));

    expr = expr_unsugar_cast(expr);
    switch (expr->kind) {
    case CompoundLiteralExpr: {
        auto derived = container_of(expr, struct CompoundLiteralExpr, expr);
        if (dst->potentially_aliased) {
            struct HirValue value = codegen_lvalue(ctx, &derived->expr).addr;
            codegen_aggregate_store(ctx, dst, value);
            return;
        }

        value_slot_ensure(ctx, &derived->expr, dst);
        codegen_aggregate_expr(ctx, &derived->init->expr, dst);
        return;
    }

    case ImplicitValueInitExpr:
        value_slot_ensure(ctx, expr, dst);
        codegen_zero_init(ctx, lvalue_new(dst->addr, nullptr));
        return;

    case InitListExpr: {
        auto derived = container_of(expr, struct InitListExpr, expr);
        value_slot_ensure(ctx, &derived->expr, dst);
        codegen_try_init(ctx, &derived->expr, dst);
        codegen_init_expr(ctx, derived, dst);
        return;
    }

    case ConditionalExpr: {
        auto derived = container_of(expr, struct ConditionalExpr, expr);

        struct MirBlock *bb_then = hir_block_new(&ctx->builder);
        struct MirBlock *bb_else = hir_block_new(&ctx->builder);
        struct MirBlock *bb_next = hir_block_new(&ctx->builder);
        codegen_branch_expr(ctx, derived->Cond, bb_then, bb_else);

        if (!list_empty(&bb_then->preds)) {
            hir_builder_append(&ctx->builder, bb_then);
            codegen_aggregate_expr(ctx, derived->LHS, dst);
            hir_emit_br(&ctx->builder, bb_next);
        }

        if (!list_empty(&bb_else->preds)) {
            hir_builder_append(&ctx->builder, bb_else);
            codegen_aggregate_expr(ctx, derived->RHS, dst);
            hir_emit_br(&ctx->builder, bb_next);
        }

        hir_builder_append(&ctx->builder, bb_next);
        return;
    }

    case CallExpr: {
        auto derived = container_of(expr, struct CallExpr, expr);
        if (hir_value_empty(dst->addr)) {
            struct HirValue value = codegen_call(ctx, derived);
            if (value.real && value.real->type != nullptr) {
                struct HirValue addr = hir_emit_alloca(&ctx->builder, value.type);
                hir_emit_store(&ctx->builder, addr, value);
            }
            return;
        }

        if (!dst->potentially_aliased) {
            struct HirValue value = codegen_call(ctx, derived);
            hir_emit_store(&ctx->builder, dst->addr, value);
            return;
        }

        struct HirType *type = codegen_type(ctx, derived->type->base);
        struct HirValue addr = hir_emit_alloca(&ctx->builder, type);

        struct HirValue value = codegen_call(ctx, derived);
        hir_emit_store(&ctx->builder, addr, value);
        codegen_aggregate_store(ctx, dst, addr);
        return;
    }

    case UnaryExpr: {
        auto derived = container_of(expr, struct UnaryExpr, expr);
        assert(derived->opcode == UE_Deref);

        struct HirValue value = codegen_lvalue(ctx, &derived->expr).addr;
        codegen_aggregate_store(ctx, dst, value);
        return;
    }

    case StringLiteral:
    case PredefinedExpr:
    case DeclRefExpr:
    case MemberExpr:
    case ArraySubscriptExpr: {
        struct HirValue value = codegen_lvalue(ctx, expr).addr;
        codegen_aggregate_store(ctx, dst, value);
        return;
    }

    case BinaryExpr: {
        auto derived = container_of(expr, struct BinaryExpr, expr);

        switch (derived->opcode) {
        case BE_Comma:
            codegen_ignored_expr(ctx, derived->LHS);
            codegen_aggregate_expr(ctx, derived->RHS, dst);
            return;

        case BE_Assign: {
            struct LValue lvalue = codegen_lvalue(ctx, derived->LHS);

            struct AggValueSlot lhs;
            value_slot_init(&lhs, lvalue.addr, true);

            codegen_aggregate_expr(ctx, derived->RHS, &lhs);
            codegen_aggregate_store(ctx, dst, lvalue.addr);
            return;
        }

        default:
            unreachable();
        }
    }

    case StmtExpr: {
        auto derived = container_of(expr, struct StmtExpr, expr);
        struct list_head *stmts = &derived->sub->stmts;

        struct Stmt *it;
        list_for_each_entry (it, stmts, node) {
            if (list_is_last(&it->node, stmts) && it->kind == ExprStmt) {
                auto derived = container_of(it, struct ExprStmt, stmt);
                codegen_aggregate_expr(ctx, derived->expr, dst);
                return;
            }

            codegen_stmt(ctx, it);
        }

        unreachable();
    }

    case VaArgExpr: {
        auto derived = container_of(expr, struct VaArgExpr, expr);
        struct HirValue ptr = codegen_lvalue(ctx, derived->sub).addr;
        struct HirType *type = codegen_type(ctx, derived->type->base);
        struct HirValue value = hir_emit_va_arg(&ctx->builder, ptr, type);
        codegen_aggregate_store(ctx, dst, value);
        return;
    }

    default:
        unreachable();
    }
}

void codegen_store_expr(struct codegen *ctx, struct Expr *expr, struct HirValue dst)
{
    struct Type *canon = type_canonical(expr->type->base);
    if (IsAtomicType(canon)) {
        struct HirValue value = codegen_expr(ctx, expr);
        codegen_atomic_init(ctx, canon, dst, value);
        return;
    }

    if (IsScalarType(canon) || IsVectorType(canon)) {
        struct HirValue value = codegen_expr(ctx, expr);
        lvalue_store(ctx, lvalue_new(dst, nullptr), value);
        return;
    }

    struct AggValueSlot slot;
    value_slot_init(&slot, dst, false);

    assert(IsAggregateType(canon));
    codegen_aggregate_expr(ctx, expr, &slot);
}

static struct HirValue codegen_complex_cast(struct codegen *ctx, struct HirValue value, struct Type *type)
{
    struct Type *canon = type_canonical(type);
    struct HirType *dst = codegen_type(ctx, canon);

    if (hir_type_is_bool(dst)) {
        auto complex = container_of(value.type, struct HirComplexType, type);
        if (hir_type_is_integer(complex->elem))
            return hir_emit_int_complex_to_bool(&ctx->builder, value);
        else
            return hir_emit_float_complex_to_bool(&ctx->builder, value);
    }

    if (hir_type_is_integer(dst) || hir_type_is_floating(dst)) {
        auto complex = container_of(value.type, struct HirComplexType, type);

        struct HirValue real;
        if (hir_type_is_integer(complex->elem))
            real = hir_emit_int_complex_to_real(&ctx->builder, value);
        else
            real = hir_emit_float_complex_to_real(&ctx->builder, value);

        return codegen_cast(ctx, real, canon);
    }

    auto target = container_of(dst, struct HirComplexType, type);
    assert(hir_type_is_complex(&target->type));

    if (hir_type_is_complex(value.type)) {
        auto from = container_of(value.type, struct HirComplexType, type);
        if (hir_type_is_integer(target->elem)) {
            if (hir_type_is_integer(from->elem))
                return hir_emit_int_complex(&ctx->builder, value, dst);
            else
                return hir_emit_float_complex_to_int_complex(&ctx->builder, value, dst);
        }

        if (hir_type_is_integer(from->elem))
            return hir_emit_int_complex_to_float_complex(&ctx->builder, value, dst);
        else
            return hir_emit_float_complex(&ctx->builder, value, dst);
    }

    auto complex = container_of(canon, struct ComplexType, type);
    value = codegen_cast(ctx, value, complex->elem->base);

    if (hir_type_is_integer(target->elem))
        return hir_emit_int_to_complex(&ctx->builder, value, dst);
    else
        return hir_emit_float_to_complex(&ctx->builder, value, dst);
}

static struct HirValue codegen_vector_cast(struct codegen *ctx, struct HirValue value, struct HirType *type)
{
    auto src = container_of(value.type, struct HirVectorType, type);
    auto dst = container_of(type, struct HirVectorType, type);

    if (!hir_type_is_bool(src->elem) && hir_type_is_bool(dst->elem)) {
        struct HirValue zero = hir_emit_zero(ctx->module, value.type);
        return hir_emit_vec_ne(&ctx->builder, value, zero, type);
    }

    if (hir_type_is_bool(src->elem) && !hir_type_is_bool(dst->elem))
        return hir_emit_bool_to_int(&ctx->builder, value, type);

    if (hir_type_is_floating(dst->elem))
        return hir_emit_floating(&ctx->builder, value, type);

    return hir_emit_bitcast(&ctx->builder, value, type);
}

static struct HirValue codegen_vector_bitcast(struct codegen *ctx, struct HirValue value, struct HirType *type)
{
    if (hir_type_is_bool(value.type)) {
        value = hir_emit_bool_to_int(&ctx->builder, value, hir_type_u8());
        return hir_emit_bitcast(&ctx->builder, value, type);
    }

    if (hir_type_is_bool(type)) {
        value = hir_emit_bitcast(&ctx->builder, value, hir_type_u8());
        return hir_emit_int_to_bool(&ctx->builder, value);
    }

    return hir_emit_bitcast(&ctx->builder, value, type);
}

static struct HirValue codegen_cast(struct codegen *ctx, struct HirValue value, struct Type *type)
{
    struct Type *canon = type_canonical(type);

    struct HirType *src = value.type;
    struct HirType *dst = codegen_type(ctx, canon);

    if (hir_type_is_void(dst))
        return (struct HirValue){};

    if (hir_type_is_vector(src) && hir_type_is_vector(dst))
        return codegen_vector_cast(ctx, value, dst);

    if (hir_type_is_vector(src) || hir_type_is_vector(dst))
        return codegen_vector_bitcast(ctx, value, dst);

    if (hir_type_is_complex(src) || hir_type_is_complex(dst))
        return codegen_complex_cast(ctx, value, canon);

    if (hir_type_is_bool(dst)) {
        if (hir_type_is_bool(src))
            return value;

        if (hir_type_is_integer(src))
            return hir_emit_int_to_bool(&ctx->builder, value);

        if (hir_type_is_floating(src))
            return hir_emit_float_to_bool(&ctx->builder, value);

        if (hir_type_is_pointer(src))
            return hir_emit_ptr_to_bool(&ctx->builder, value);
    }

    if (hir_type_is_pointer(dst)) {
        if (hir_type_is_integer(src))
            return hir_emit_int_to_ptr(&ctx->builder, value, dst);

        if (hir_type_is_pointer(src))
            return hir_emit_bitcast(&ctx->builder, value, dst);
    }

    if (hir_type_is_integer(dst)) {
        if (hir_type_is_bool(src))
            return hir_emit_bool_to_int(&ctx->builder, value, dst);

        if (hir_type_is_integer(src))
            return hir_emit_integral(&ctx->builder, value, dst);

        if (hir_type_is_floating(src))
            return hir_emit_float_to_int(&ctx->builder, value, dst);

        if (hir_type_is_pointer(src))
            return hir_emit_ptr_to_int(&ctx->builder, value, dst);
    }

    if (hir_type_is_floating(dst)) {
        if (hir_type_is_bool(src))
            return hir_emit_bool_to_float(&ctx->builder, value, dst);

        if (hir_type_is_integer(src))
            return hir_emit_int_to_float(&ctx->builder, value, dst);

        if (hir_type_is_floating(src))
            return hir_emit_floating(&ctx->builder, value, dst);
    }

    unreachable();
}

static struct HirValue codegen_decl_addr(struct codegen *ctx, struct ValueDecl *decl, s64 offset)
{
    struct HirValue addr = codegen_get_value(ctx, &decl->decl);
    if (addr.real) {
        assert(offset == 0);
        return addr;
    }

    if (decl->kind == VarDecl) {
        auto var = container_of(decl, struct VarDecl, vdecl);
        struct HirGlobal *global = codegen_get_or_create_global(ctx, var);
        return hir_emit_global(ctx->module, global, offset);
    }

    if (decl->kind == FunctionDecl) {
        assert(offset == 0);
        auto func = container_of(decl, struct FunctionDecl, vdecl);
        struct HirFunction *function = codegen_get_or_create_function(ctx, func);
        return hir_emit_function(ctx->module, function);
    }

    unreachable();
}

struct string_entry {
    size_t size;
    struct sv value;
    struct HirGlobal *global;
    struct rb_node node;
};

static int string_entry_cmp(const void *key, const struct rb_node *node)
{
    const struct string_entry *a = key;
    auto b = rb_entry(node, struct string_entry, node);

    if (a->size != b->size)
        return a->size < b->size ? -1 : 1;

    return sv_strcmp(a->value, b->value);
}

static bool string_entry_less(struct rb_node *node, const struct rb_node *parent)
{
    auto entry = rb_entry(node, struct string_entry, node);
    return string_entry_cmp(entry, parent) < 0;
}

static struct string_entry *codegen_string_entry(struct codegen *ctx, struct ArrayConstant *array, struct Type *type)
{
    auto array_ty = container_of(type, struct ConstantArrayType, type);
    size_t size = type_sizeof(ctx->ast, array_ty->elem->base);

    char *bytes = arena_bump(&ctx->arena, array_ty->size * size);
    memset(bytes, 0, array_ty->size * size);

    for (size_t i = 0; i < array->count; i++) {
        if (!IsIntegerConstant(array->elems[i]))
            return nullptr;

        auto integral = container_of(array->elems[i], struct IntegerConstant, constant);
        mpi_memcpy(bytes + i * size, integral->value.mpi);
    }

    struct sv value = sv_new(bytes, array_ty->size * size);
    struct string_entry key = {.size = size, .value = value};

    struct rb_node *node = rb_find(&key, &ctx->strings, string_entry_cmp);
    if (node)
        return rb_entry(node, struct string_entry, node);

    struct string_entry *entry = arena_bump(&ctx->arena, sizeof *entry);
    entry->size = key.size;
    entry->value = key.value;
    entry->global = nullptr;

    rb_add(&entry->node, &ctx->strings, string_entry_less);
    return entry;
}

static struct HirValue codegen_array_address(struct codegen *ctx, struct Expr *expr, size_t offset)
{
    struct ExprConstant *constant = expr_evaluate(ctx->ast, expr);
    auto array = container_of(constant, struct ArrayConstant, constant);

    struct Type *canon = type_canonical(expr->type->base);
    struct string_entry *entry = codegen_string_entry(ctx, array, canon);

    if (entry && entry->global)
        return hir_emit_global(ctx->module, entry->global, offset);

    struct HirValue init = codegen_constant_as(ctx, constant, canon);
    struct HirGlobal *global =
        hir_module_global(ctx->module, ".str", init.type, init, MIR_LINKAGE_LOCAL, true, true, false);

    if (entry) {
        entry->global = global;
    }

    return hir_emit_global(ctx->module, global, offset);
}

struct LValue codegen_lvalue(struct codegen *ctx, struct Expr *expr)
{
    expr = expr_unsugar(expr);
    switch (expr->kind) {
    case CompoundLiteralExpr: {
        auto derived = container_of(expr, struct CompoundLiteralExpr, expr);
        struct HirValue alloca = hir_emit_alloca(&ctx->builder, codegen_type(ctx, derived->type->base));
        codegen_store_expr(ctx, &derived->init->expr, alloca);
        return lvalue_new(alloca, nullptr);
    }

    case ImplicitCastExpr:
    case CStyleCastExpr: {
        auto derived = container_of(expr, struct CastExpr, expr);
        if (derived->opcode == CE_ArrayToPointerDecay)
            return lvalue_new(codegen_expr(ctx, &derived->expr), nullptr);

        return codegen_lvalue(ctx, derived->sub);
    }

    case StringLiteral:
    case PredefinedExpr:
        return lvalue_new(codegen_array_address(ctx, expr, 0), nullptr);

    case DeclRefExpr: {
        auto derived = container_of(expr, struct DeclRefExpr, expr);
        return lvalue_new(codegen_decl_addr(ctx, derived->decl, 0), nullptr);
    }

    case UnaryExpr: {
        auto derived = container_of(expr, struct UnaryExpr, expr);
        assert(derived->opcode == UE_Deref && "not implemented");
        return lvalue_new(codegen_expr(ctx, derived->sub), nullptr);
    }

    case MaterializeTemporaryExpr: {
        auto derived = container_of(expr, struct MaterializeTemporaryExpr, expr);
        return lvalue_new(codegen_expr(ctx, derived->sub), nullptr);
    }

    case MemberExpr: {
        auto derived = container_of(expr, struct MemberExpr, expr);

        struct QualType *type = derived->base->type;
        if (derived->IsArrow) {
            type = GetPointeeType(type->base);
        }

        struct Type *canon = type_canonical(type->base);
        assert(IsRecordType(canon));

        auto record_ty = container_of(canon, struct RecordType, type);
        struct RecordDecl *record = type_record_decl(record_ty);

        struct HirValue addr;
        if (derived->IsArrow) {
            addr = codegen_expr(ctx, derived->base);
        } else {
            addr = codegen_lvalue(ctx, derived->base).addr;
        }

        struct ValueDecl *member = record_lookup(record, derived->member->symbol);
        return codegen_member(ctx, member, addr);
    }

    case ArraySubscriptExpr: {
        auto derived = container_of(expr, struct ArraySubscriptExpr, expr);

        struct Expr *LHS = derived->LHS;
        struct Expr *RHS = derived->RHS;

        if (LHS->kind == ImplicitCastExpr) {
            auto cast = container_of(LHS, struct CastExpr, expr);
            if (cast->opcode == CE_ArrayToPointerDecay) {
                LHS = cast->sub;
            }
        }

        struct Type *LT = type_canonical(LHS->type->base);
        if (IsArrayType(LT)) {
            struct HirValue addr = codegen_lvalue(ctx, LHS).addr;
            struct HirValue index = codegen_expr(ctx, RHS);
            index = codegen_cast(ctx, index, GetIntPtrType(ctx->ast)->base);
            return lvalue_new(hir_emit_get_element(&ctx->builder, addr, index), nullptr);
        }

        if (IsPointerType(LT)) {
            struct HirValue addr = codegen_expr(ctx, LHS);
            struct HirValue index = codegen_expr(ctx, RHS);
            index = codegen_cast(ctx, index, GetIntPtrType(ctx->ast)->base);
            return lvalue_new(hir_emit_ptr_stride(&ctx->builder, addr, index), nullptr);
        }

        if (IsVectorType(LT)) {
            struct HirValue addr = codegen_lvalue(ctx, LHS).addr;
            struct HirValue index = codegen_expr(ctx, RHS);

            auto pointer = container_of(addr.type, struct HirPointerType, type);
            auto vector = container_of(pointer->pointee, struct HirVectorType, type);

            if (hir_type_is_bool(vector->elem)) {
                u32 size = max(vector->count, u32(8));
                struct HirType *memory = hir_type_vector(ctx->module, vector->elem, size);
                struct HirType *memory_ptr = hir_type_pointer(ctx->module, memory);
                addr = hir_emit_bitcast(&ctx->builder, addr, memory_ptr);
            }

            return lvalue_vector_element(addr, index);
        }

        unreachable();
    }

    default:
        unreachable();
    }
}

static struct HirValue codegen_offsetof_expr(struct codegen *ctx, struct OffsetOfExpr *expr)
{
    struct HirValue result = codegen_iconst(ctx, expr->type->base, u64_to_mpi(0));

    struct OffsetOfNode *it;
    struct QualType *type = expr->base;

    list_for_each_entry (it, &expr->nodes, node) {
        struct Type *canon = type_canonical(type->base);

        if (it->field) {
            assert(IsRecordType(canon));
            auto record_ty = container_of(canon, struct RecordType, type);

            type = it->field->type;
            struct RecordDecl *record = type_record_decl(record_ty);

            u64 field_offset = record->layout->field_offsets[it->field->index] / 8;
            result = codegen_add_imm(&ctx->builder, result, field_offset);
            continue;
        }

        if (it->index) {
            assert(IsArrayType(canon));
            auto arr_ty = container_of(canon, struct IncompleteArrayType, type);

            type = arr_ty->elem;
            u64 elem_size = type_sizeof(ctx->ast, arr_ty->elem->base);

            struct HirValue offset = codegen_expr(ctx, it->index);
            offset = codegen_cast(ctx, offset, expr->type->base);

            if (elem_size != 1) {
                offset = codegen_mul_imm(&ctx->builder, offset, elem_size);
            }

            result = hir_emit_add(&ctx->builder, result, offset);
            continue;
        }

        unreachable();
    }

    return result;
}

void codegen_branch_expr(struct codegen *ctx, struct Expr *expr, struct MirBlock *bb_true, struct MirBlock *bb_false)
{
    expr = expr_unsugar(expr);

    switch (expr->kind) {
    case UnaryExpr: {
        auto derived = container_of(expr, struct UnaryExpr, expr);
        if (derived->opcode == UE_LNot) {
            codegen_branch_expr(ctx, derived->sub, bb_false, bb_true);
            return;
        }

        break;
    }

    case BinaryExpr: {
        auto derived = container_of(expr, struct BinaryExpr, expr);

        switch (derived->opcode) {
        case BE_Comma:
            codegen_ignored_expr(ctx, derived->LHS);
            codegen_branch_expr(ctx, derived->RHS, bb_true, bb_false);
            return;

        case BE_LAnd: {
            bool LHS;
            if (expr_evaluate_bool(ctx->ast, derived->LHS, &LHS) && LHS) {
                codegen_branch_expr(ctx, derived->RHS, bb_true, bb_false);
                return;
            }

            bool RHS;
            if (expr_evaluate_bool(ctx->ast, derived->RHS, &RHS) && RHS) {
                codegen_branch_expr(ctx, derived->LHS, bb_true, bb_false);
                return;
            }

            struct MirBlock *bb_rhs = hir_block_new(&ctx->builder);
            codegen_branch_expr(ctx, derived->LHS, bb_rhs, bb_false);
            hir_builder_append(&ctx->builder, bb_rhs);
            codegen_branch_expr(ctx, derived->RHS, bb_true, bb_false);
            return;
        }

        case BE_LOr: {
            bool LHS;
            if (expr_evaluate_bool(ctx->ast, derived->LHS, &LHS) && !LHS) {
                codegen_branch_expr(ctx, derived->RHS, bb_true, bb_false);
                return;
            }

            bool RHS;
            if (expr_evaluate_bool(ctx->ast, derived->RHS, &RHS) && !RHS) {
                codegen_branch_expr(ctx, derived->LHS, bb_true, bb_false);
                return;
            }

            struct MirBlock *bb_rhs = hir_block_new(&ctx->builder);
            codegen_branch_expr(ctx, derived->LHS, bb_true, bb_rhs);
            hir_builder_append(&ctx->builder, bb_rhs);
            codegen_branch_expr(ctx, derived->RHS, bb_true, bb_false);
            return;
        }

        default:
            break;
        }

        break;
    }

    case ConditionalExpr: {
        auto derived = container_of(expr, struct ConditionalExpr, expr);

        struct MirBlock *bb_then = hir_block_new(&ctx->builder);
        struct MirBlock *bb_else = hir_block_new(&ctx->builder);
        codegen_branch_expr(ctx, derived->Cond, bb_then, bb_else);

        if (!list_empty(&bb_then->preds)) {
            hir_builder_append(&ctx->builder, bb_then);
            codegen_branch_expr(ctx, derived->LHS, bb_true, bb_false);
        }

        if (!list_empty(&bb_else->preds)) {
            hir_builder_append(&ctx->builder, bb_else);
            codegen_branch_expr(ctx, derived->RHS, bb_true, bb_false);
        }
        return;
    }

    default:
        break;
    }

    struct HirValue value = codegen_expr_to_bool(ctx, expr);
    hir_emit_brif(&ctx->builder, value, bb_true, bb_false);
}

static struct HirType *codegen_atomic_type(struct codegen *ctx, struct Type *type)
{
    struct HirType *conv = codegen_type(ctx, type);
    if (hir_type_is_bool(conv))
        return hir_type_u8();

    if (hir_type_is_integer(conv) || hir_type_is_pointer(conv))
        return conv;

    if (hir_type_is_floating(conv) && conv != hir_type_f80())
        return conv;

    return hir_type_integer(ctx->module, type_sizeof(ctx->ast, type) * 8, conv->alignment, false, false);
}

static struct HirValue codegen_atomic_libcall(struct codegen *ctx, const char *name, struct HirType *result,
                                              struct HirValue args[], size_t count)
{
    struct HirType *pointer = hir_type_pointer(ctx->module, hir_type_void());

    struct HirType *params[6];
    for (size_t i = 0; i < count; i++) {
        if (hir_type_is_pointer(args[i].type)) {
            args[i] = hir_emit_bitcast(&ctx->builder, args[i], pointer);
        }

        params[i] = args[i].type;
    }

    struct HirFunction *function = codegen_get_function(ctx, name);
    if (!function) {
        struct HirType *type = hir_type_function(ctx->module, result, params, count, false);
        auto prototype = container_of(type, struct HirFunctionType, type);
        function = hir_module_function(ctx->module, prototype, name, MIR_LINKAGE_IMPORT, false, false);
        codegen_put_function(ctx, name, function);
    }

    bool lvalue[6] = {};
    struct HirValue callee = hir_emit_function(ctx->module, function);
    return hir_emit_call(&ctx->builder, callee, args, lvalue, count);
}

static struct HirValue codegen_atomic_cast(struct codegen *ctx, struct HirValue value, struct Type *type)
{
    // todo: 6.5.17.3p4 computes E1 += E2 as E1 = E1 + (E2), so a floating E2 must be added before conversion.
    // Clang converts a floating operand to an atomic integer type first, as if the type were unsigned,
    // so this temporarily follows Clang to keep the LLVM IR identical.

    struct HirType *conv = codegen_type(ctx, type);
    if (!hir_type_is_integer(conv) || !hir_type_is_floating(value.type))
        return codegen_cast(ctx, value, type);

    struct HirType *integer = hir_type_integer(ctx->module, conv->size, conv->alignment, false, false);
    value = hir_emit_float_to_int(&ctx->builder, value, integer);
    return hir_emit_integral(&ctx->builder, value, conv);
}

static struct HirValue codegen_atomic_to_memory(struct codegen *ctx, struct HirValue value)
{
    if (hir_type_is_bool(value.type))
        return hir_emit_bool_to_int(&ctx->builder, value, hir_type_u8());

    return value;
}

static struct HirValue codegen_atomic_temporary(struct codegen *ctx, struct Type *type, struct HirValue value)
{
    struct HirValue alloca = hir_emit_alloca(&ctx->builder, codegen_type(ctx, type));
    codegen_atomic_init(ctx, type, alloca, value);
    return alloca;
}

static struct HirValue codegen_atomic_to_int(struct codegen *ctx, struct Type *type, struct HirValue value,
                                             bool cmpxchg)
{
    if (hir_type_is_bool(value.type) || hir_type_is_integer(value.type) || hir_type_is_pointer(value.type))
        return codegen_atomic_to_memory(ctx, value);

    if (hir_type_is_floating(value.type) && value.type != hir_type_f80()) {
        if (!cmpxchg)
            return value;

        struct HirType *integer = hir_type_integer(ctx->module, value.type->size, value.type->alignment, false, false);
        return hir_emit_bitcast(&ctx->builder, value, integer);
    }

    struct HirValue alloca = codegen_atomic_temporary(ctx, type, value);
    struct HirType *pointer = hir_type_pointer(ctx->module, codegen_atomic_type(ctx, type));
    struct HirValue addr = hir_emit_bitcast(&ctx->builder, alloca, pointer);
    return hir_emit_load(&ctx->builder, addr);
}

static struct HirValue codegen_atomic_from_int(struct codegen *ctx, struct Type *type, struct HirValue value)
{
    struct HirType *conv = codegen_type(ctx, type);
    if (value.type == conv || hir_type_is_integer(conv) || hir_type_is_pointer(conv))
        return value;

    if (hir_type_is_bool(conv))
        return hir_emit_int_to_bool(&ctx->builder, value);

    if (hir_type_is_floating(conv) && conv->size == value.type->size)
        return hir_emit_bitcast(&ctx->builder, value, conv);

    struct HirValue alloca = hir_emit_alloca(&ctx->builder, conv);
    struct HirValue addr = hir_emit_bitcast(&ctx->builder, alloca, hir_type_pointer(ctx->module, value.type));
    hir_emit_store(&ctx->builder, addr, value);
    return hir_emit_load(&ctx->builder, alloca);
}

static bool codegen_atomic_use_libcall(struct codegen *ctx, struct Type *type)
{
    u64 bits = type_sizeof(ctx->ast, type) * 8;
    u64 alignment = type_alignof(ctx->ast, type) * 8;

    if (bits > alignment || bits > target_max_atomic_inline_width(ctx->target))
        return true;

    return bits > 8 && !is_power_of_2(bits / 8);
}

static struct HirValue codegen_atomic_lvalue_load(struct codegen *ctx, struct Type *type, struct HirValue addr)
{
    if (codegen_atomic_use_libcall(ctx, type)) {
        u64 bytes = type_sizeof(ctx->ast, type);
        struct HirValue alloca = hir_emit_alloca(&ctx->builder, codegen_type(ctx, type));
        struct HirValue size = hir_emit_integer(ctx->module, hir_type_u64(), u64_to_mpi(bytes));
        struct HirValue order = hir_emit_integer(ctx->module, hir_type_i32(), u64_to_mpi(5));

        struct HirValue args[] = {size, addr, alloca, order};
        codegen_atomic_libcall(ctx, "__atomic_load", hir_type_void(), args, 4);
        return hir_emit_load(&ctx->builder, alloca);
    }

    struct HirType *pointer = hir_type_pointer(ctx->module, codegen_atomic_type(ctx, type));
    struct HirValue ptr = hir_emit_bitcast(&ctx->builder, addr, pointer);

    struct HirValue value = hir_emit_load(&ctx->builder, ptr);
    hir_set_ordering(hir_value_inst(value), MIR_ATOMIC_SEQ_CST);
    return codegen_atomic_from_int(ctx, type, value);
}

static void codegen_atomic_lvalue_store(struct codegen *ctx, struct Type *type, struct HirValue addr,
                                        struct HirValue value)
{
    if (codegen_atomic_use_libcall(ctx, type)) {
        u64 bytes = type_sizeof(ctx->ast, type);
        struct HirValue src = codegen_atomic_temporary(ctx, type, value);
        struct HirValue size = hir_emit_integer(ctx->module, hir_type_u64(), u64_to_mpi(bytes));
        struct HirValue order = hir_emit_integer(ctx->module, hir_type_i32(), u64_to_mpi(5));

        struct HirValue args[] = {size, addr, src, order};
        codegen_atomic_libcall(ctx, "__atomic_store", hir_type_void(), args, 4);
        return;
    }

    value = codegen_atomic_to_int(ctx, type, value, false);
    struct HirValue ptr = hir_emit_bitcast(&ctx->builder, addr, hir_type_pointer(ctx->module, value.type));

    struct MirInst *inst = hir_emit_store(&ctx->builder, ptr, value);
    hir_set_ordering(inst, MIR_ATOMIC_SEQ_CST);
}

static struct HirValue codegen_atomic_lvalue_cmpxchg(struct codegen *ctx, struct Type *type, struct HirValue addr,
                                                     struct HirValue expected, struct HirValue desired,
                                                     struct HirValue *success)
{
    if (codegen_atomic_use_libcall(ctx, type)) {
        u64 bytes = type_sizeof(ctx->ast, type);
        struct HirValue expected_addr = codegen_atomic_temporary(ctx, type, expected);
        struct HirValue desired_addr = codegen_atomic_temporary(ctx, type, desired);
        struct HirValue size = hir_emit_integer(ctx->module, hir_type_u64(), u64_to_mpi(bytes));
        struct HirValue order = hir_emit_integer(ctx->module, hir_type_i32(), u64_to_mpi(5));

        struct HirValue args[] = {size, addr, expected_addr, desired_addr, order, order};
        *success = codegen_atomic_libcall(ctx, "__atomic_compare_exchange", hir_type_bool(), args, 6);
        return hir_emit_load(&ctx->builder, expected_addr);
    }

    expected = codegen_atomic_to_int(ctx, type, expected, true);
    desired = codegen_atomic_to_int(ctx, type, desired, true);

    struct HirValue ptr = hir_emit_bitcast(&ctx->builder, addr, hir_type_pointer(ctx->module, expected.type));
    struct HirValue old =
        hir_emit_atomic_cmpxchg(&ctx->builder, ptr, expected, desired, MIR_ATOMIC_SEQ_CST, MIR_ATOMIC_SEQ_CST, success);
    return codegen_atomic_from_int(ctx, type, old);
}

static struct HirValue codegen_atomic_loop_begin(struct codegen *ctx, struct HirValue value, struct MirBlock *loop)
{
    struct MirBlock *begin = ctx->builder.builder.current;
    hir_emit_br(&ctx->builder, loop);
    hir_builder_append(&ctx->builder, loop);

    struct HirValue phi = hir_emit_phi(&ctx->builder, value.type);
    hir_phi_add_incoming(&ctx->builder, phi, begin, value);
    return phi;
}

static void codegen_atomic_loop_end(struct codegen *ctx, struct Type *type, struct HirValue addr, struct HirValue phi,
                                    struct HirValue value, struct MirBlock *loop)
{
    struct HirValue success;
    struct HirValue old = codegen_atomic_lvalue_cmpxchg(ctx, type, addr, phi, value, &success);
    old = codegen_atomic_to_memory(ctx, old);

    struct MirBlock *cont = hir_block_new(&ctx->builder);
    struct MirBlock *current = ctx->builder.builder.current;
    hir_emit_brif(&ctx->builder, success, cont, loop);

    hir_builder_append(&ctx->builder, cont);
    hir_phi_add_incoming(&ctx->builder, phi, current, old);
}

static struct HirValue codegen_atomic_inc_dec(struct codegen *ctx, struct Expr *sub, bool is_inc, bool is_pre)
{
    struct Type *type = type_canonical(sub->type->base);
    auto atomic = container_of(type, struct AtomicType, type);

    struct Type *canon = type_canonical(atomic->value->base);
    struct HirType *conv = codegen_type(ctx, type);
    struct HirValue addr = codegen_lvalue(ctx, sub).addr;

    if (is_inc && IsBoolType(canon)) {
        struct HirValue one = hir_emit_integer(ctx->module, hir_type_u8(), u64_to_mpi(1));
        struct HirValue ptr = hir_emit_bitcast(&ctx->builder, addr, hir_type_pointer(ctx->module, hir_type_u8()));

        if (is_pre) {
            struct MirInst *inst = hir_emit_store(&ctx->builder, ptr, one);
            hir_set_ordering(inst, MIR_ATOMIC_SEQ_CST);
            return hir_emit_bool(ctx->module, true);
        }

        struct HirValue old = hir_emit_atomic_xchg(&ctx->builder, ptr, one, MIR_ATOMIC_SEQ_CST);
        return hir_emit_int_to_bool(&ctx->builder, old);
    }

    struct HirValue one = {};
    if (IsIntegralType(canon) && !IsBoolType(canon)) {
        one = hir_emit_integer(ctx->module, conv, u64_to_mpi(1));
    } else if (IsFloatingType(canon) && is_power_of_2(conv->size)) {
        struct mps number = s64_to_mps(1);
        one = codegen_fconst(ctx, canon, mps_to_mpf(number, mpf_f64));
    }

    if (!hir_value_empty(one)) {
        if (is_inc && is_pre)
            return hir_emit_atomic_add_fetch(&ctx->builder, addr, one, MIR_ATOMIC_SEQ_CST);

        if (is_inc)
            return hir_emit_atomic_fetch_add(&ctx->builder, addr, one, MIR_ATOMIC_SEQ_CST);

        if (is_pre)
            return hir_emit_atomic_sub_fetch(&ctx->builder, addr, one, MIR_ATOMIC_SEQ_CST);

        return hir_emit_atomic_fetch_sub(&ctx->builder, addr, one, MIR_ATOMIC_SEQ_CST);
    }

    struct HirValue input = codegen_atomic_lvalue_load(ctx, type, addr);
    struct HirValue value = codegen_atomic_to_memory(ctx, input);

    struct MirBlock *loop = hir_block_new(&ctx->builder);
    struct HirValue phi = codegen_atomic_loop_begin(ctx, value, loop);

    struct HirValue next;
    if (IsFloatingType(canon)) {
        struct mps number = s64_to_mps(is_inc ? 1 : -1);
        struct HirValue step = codegen_fconst(ctx, canon, mps_to_mpf(number, mpf_f64));
        next = hir_emit_add(&ctx->builder, phi, step);
    } else if (IsIntegralType(canon)) {
        // todo: decrementing a false atomic bool must store true (1).
        // Clang adds -1 to the i8 memory representation of an atomic bool and stores 0xFF,
        // so this temporarily follows Clang to keep the LLVM IR identical.

        struct HirValue step = hir_emit_integer(ctx->module, phi.type, u64_to_mpi(is_inc ? 1 : -1));
        next = hir_emit_add(&ctx->builder, phi, step);
    } else {
        struct HirValue index = hir_emit_integer(ctx->module, hir_type_i32(), u64_to_mpi(is_inc ? 1 : -1));
        next = hir_emit_ptr_stride(&ctx->builder, phi, index);
    }

    codegen_atomic_loop_end(ctx, type, addr, phi, next, loop);
    return is_pre ? codegen_atomic_from_int(ctx, type, next) : input;
}

static struct HirValue codegen_expr_load(struct codegen *ctx, struct Expr *expr)
{
    struct LValue addr = codegen_lvalue(ctx, expr);
    struct Type *canon = type_canonical(expr->type->base);

    if (IsAtomicType(canon))
        return codegen_atomic_lvalue_load(ctx, canon, addr.addr);

    return lvalue_load(ctx, addr);
}

static struct HirValue codegen_unary(struct codegen *ctx, struct UnaryExpr *expr)
{
    switch (expr->opcode) {
    case UE_Plus: {
        struct Type *promotion = type_promotion(ctx->ast, expr->sub->type->base);
        struct HirValue value = codegen_promoted_expr(ctx, expr->sub, promotion);
        return codegen_cast(ctx, value, expr->type->base);
    }

    case UE_Minus: {
        struct Type *promotion = type_promotion(ctx->ast, expr->sub->type->base);
        struct HirValue value = codegen_promoted_expr(ctx, expr->sub, promotion);
        value = hir_emit_minus(&ctx->builder, value);
        return codegen_cast(ctx, value, expr->type->base);
    }

    case UE_Not: {
        struct HirValue value = codegen_expr(ctx, expr->sub);
        return hir_emit_not(&ctx->builder, value);
    }

    case UE_LNot: {
        struct Type *canon = type_canonical(expr->type->base);
        if (IsVectorType(canon)) {
            struct HirValue value = codegen_expr(ctx, expr->sub);
            struct HirValue zero = hir_emit_zero(ctx->module, value.type);
            struct HirType *type = codegen_type(ctx, canon);
            return hir_emit_vec_eq(&ctx->builder, value, zero, type);
        }

        struct HirValue value = codegen_expr_to_bool(ctx, expr->sub);
        struct HirValue cmp = codegen_xor_imm(&ctx->builder, value, 1);
        return hir_emit_bool_to_int(&ctx->builder, cmp, codegen_type(ctx, expr->type->base));
    }

    case UE_AddrOf:
        return codegen_lvalue(ctx, expr->sub).addr;

    case UE_Deref:
        return codegen_expr_load(ctx, &expr->expr);

    case UE_PreInc:
    case UE_PreDec:
    case UE_PostInc:
    case UE_PostDec: {
        bool is_inc = (expr->opcode == UE_PreInc || expr->opcode == UE_PostInc);
        bool is_pre = (expr->opcode == UE_PreInc || expr->opcode == UE_PreDec);

        struct Type *canon = type_canonical(expr->sub->type->base);
        if (IsAtomicType(canon))
            return codegen_atomic_inc_dec(ctx, expr->sub, is_inc, is_pre);

        if (IsComplexType(canon)) {
            struct QualType *elem = GetElementType(ctx->ast, expr->sub->type);
            canon = type_canonical(elem->base);
        }

        struct LValue addr = codegen_lvalue(ctx, expr->sub);
        struct HirValue value = lvalue_load(ctx, addr);

        struct HirValue next;
        if (IsFloatingType(canon)) {
            struct mps number = s64_to_mps(is_inc ? 1 : -1);
            struct HirValue step = codegen_fconst(ctx, canon, mps_to_mpf(number, mpf_f64));
            next = codegen_complex_add(ctx, value, step);
        } else if (IsIntegralType(canon)) {
            struct HirValue step = codegen_iconst(ctx, canon, u64_to_mpi(is_inc ? 1 : -1));
            next = codegen_complex_add(ctx, value, step);
        } else {
            assert(IsPointerType(canon));
            struct HirType *ty_i32 = hir_type_i32();
            struct HirValue idx = hir_emit_integer(ctx->module, ty_i32, u64_to_mpi(is_inc ? 1 : -1));

            next = hir_emit_ptr_stride(&ctx->builder, value, idx);
        }

        next = lvalue_store(ctx, addr, next);
        return is_pre ? next : value;
    }

    default:
        unreachable();
    }
}

static struct HirValue codegen_binary(struct codegen *ctx, struct BinaryExpr *expr)
{
    struct Type *LT = type_canonical(expr->LHS->type->base);
    struct Type *RT = type_canonical(expr->RHS->type->base);
    struct Type *ResultTy = type_canonical(expr->type->base);

    switch (expr->opcode) {
    case BE_Add: {
        struct Type *promotion = type_promotion(ctx->ast, expr->type->base);
        struct HirValue LHS = codegen_promoted_expr(ctx, expr->LHS, promotion);
        struct HirValue RHS = codegen_promoted_expr(ctx, expr->RHS, promotion);

        if (IsPointerType(LT) && IsIntegralType(RT)) {
            RHS = codegen_cast(ctx, RHS, GetIntPtrType(ctx->ast)->base);
            return hir_emit_ptr_stride(&ctx->builder, LHS, RHS);
        }

        if (IsIntegralType(LT) && IsPointerType(RT)) {
            LHS = codegen_cast(ctx, LHS, GetIntPtrType(ctx->ast)->base);
            return hir_emit_ptr_stride(&ctx->builder, RHS, LHS);
        }

        struct HirValue result = codegen_complex_add(ctx, LHS, RHS);
        return codegen_cast(ctx, result, ResultTy);
    }

    case BE_Sub: {
        struct Type *promotion = type_promotion(ctx->ast, expr->type->base);
        struct HirValue LHS = codegen_promoted_expr(ctx, expr->LHS, promotion);
        struct HirValue RHS = codegen_promoted_expr(ctx, expr->RHS, promotion);

        if (IsPointerType(LT) && IsIntegralType(RT)) {
            RHS = codegen_cast(ctx, RHS, GetIntPtrType(ctx->ast)->base);
            struct HirValue offset = hir_emit_minus(&ctx->builder, RHS);
            return hir_emit_ptr_stride(&ctx->builder, LHS, offset);
        }

        if (IsPointerType(LT) && IsPointerType(RT)) {
            struct HirType *type = codegen_type(ctx, ResultTy);
            LHS = hir_emit_ptr_to_int(&ctx->builder, LHS, type);
            RHS = hir_emit_ptr_to_int(&ctx->builder, RHS, type);

            auto ptr_ty = container_of(LT, struct PointerType, type);
            u64 step = type_sizeof(ctx->ast, ptr_ty->pointee->base);

            struct HirValue offset = hir_emit_sub(&ctx->builder, LHS, RHS);
            if (step != 1) {
                offset = codegen_div_imm(&ctx->builder, offset, step);
            }

            return offset;
        }

        struct HirValue result = codegen_complex_sub(ctx, LHS, RHS);
        return codegen_cast(ctx, result, ResultTy);
    }

    case BE_Mul: {
        struct Type *promotion = type_promotion(ctx->ast, expr->type->base);
        struct HirValue LHS = codegen_promoted_expr(ctx, expr->LHS, promotion);
        struct HirValue RHS = codegen_promoted_expr(ctx, expr->RHS, promotion);
        struct HirValue result = codegen_complex_mul(ctx, LHS, RHS);
        return codegen_cast(ctx, result, ResultTy);
    }

    case BE_Div: {
        struct Type *promotion = type_promotion(ctx->ast, expr->type->base);
        struct HirValue LHS = codegen_promoted_expr(ctx, expr->LHS, promotion);
        struct HirValue RHS = codegen_promoted_expr(ctx, expr->RHS, promotion);
        struct HirValue result = codegen_complex_div(ctx, LHS, RHS);
        return codegen_cast(ctx, result, ResultTy);
    }

    case BE_Rem: {
        struct HirValue LHS = codegen_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_expr(ctx, expr->RHS);
        return hir_emit_rem(&ctx->builder, LHS, RHS);
    }

    case BE_And: {
        struct HirValue LHS = codegen_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_expr(ctx, expr->RHS);
        return hir_emit_and(&ctx->builder, LHS, RHS);
    }

    case BE_Or: {
        struct HirValue LHS = codegen_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_expr(ctx, expr->RHS);
        return hir_emit_or(&ctx->builder, LHS, RHS);
    }

    case BE_Xor: {
        struct HirValue LHS = codegen_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_expr(ctx, expr->RHS);
        return hir_emit_xor(&ctx->builder, LHS, RHS);
    }

    case BE_Shl: {
        struct HirValue LHS = codegen_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_expr(ctx, expr->RHS);
        return hir_emit_shl(&ctx->builder, LHS, RHS);
    }

    case BE_Shr: {
        struct HirValue LHS = codegen_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_expr(ctx, expr->RHS);
        return hir_emit_shr(&ctx->builder, LHS, RHS);
    }

    case BE_EQ: {
        struct HirValue LHS = codegen_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_expr(ctx, expr->RHS);

        if (IsVectorType(ResultTy)) {
            struct HirType *type = codegen_type(ctx, ResultTy);
            return hir_emit_vec_eq(&ctx->builder, LHS, RHS, type);
        }

        struct HirValue cmp = codegen_complex_eq(ctx, LHS, RHS);
        return codegen_cast(ctx, cmp, ResultTy);
    }

    case BE_NE: {
        struct HirValue LHS = codegen_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_expr(ctx, expr->RHS);

        if (IsVectorType(ResultTy)) {
            struct HirType *type = codegen_type(ctx, ResultTy);
            return hir_emit_vec_ne(&ctx->builder, LHS, RHS, type);
        }

        struct HirValue cmp = codegen_complex_ne(ctx, LHS, RHS);
        return codegen_cast(ctx, cmp, ResultTy);
    }

    case BE_GT: {
        struct HirValue LHS = codegen_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_expr(ctx, expr->RHS);

        if (IsVectorType(ResultTy)) {
            struct HirType *type = codegen_type(ctx, ResultTy);
            return hir_emit_vec_gt(&ctx->builder, LHS, RHS, type);
        }

        struct HirValue cmp = hir_emit_gt(&ctx->builder, LHS, RHS);
        return codegen_cast(ctx, cmp, ResultTy);
    }

    case BE_GE: {
        struct HirValue LHS = codegen_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_expr(ctx, expr->RHS);

        if (IsVectorType(ResultTy)) {
            struct HirType *type = codegen_type(ctx, ResultTy);
            return hir_emit_vec_ge(&ctx->builder, LHS, RHS, type);
        }

        struct HirValue cmp = hir_emit_ge(&ctx->builder, LHS, RHS);
        return codegen_cast(ctx, cmp, ResultTy);
    }

    case BE_LT: {
        struct HirValue LHS = codegen_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_expr(ctx, expr->RHS);

        if (IsVectorType(ResultTy)) {
            struct HirType *type = codegen_type(ctx, ResultTy);
            return hir_emit_vec_lt(&ctx->builder, LHS, RHS, type);
        }

        struct HirValue cmp = hir_emit_lt(&ctx->builder, LHS, RHS);
        return codegen_cast(ctx, cmp, ResultTy);
    }

    case BE_LE: {
        struct HirValue LHS = codegen_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_expr(ctx, expr->RHS);

        if (IsVectorType(ResultTy)) {
            struct HirType *type = codegen_type(ctx, ResultTy);
            return hir_emit_vec_le(&ctx->builder, LHS, RHS, type);
        }

        struct HirValue cmp = hir_emit_le(&ctx->builder, LHS, RHS);
        return codegen_cast(ctx, cmp, ResultTy);
    }

    case BE_LAnd:
    case BE_LOr: {
        if (IsVectorType(ResultTy)) {
            struct HirValue LHS = codegen_expr(ctx, expr->LHS);
            struct HirValue RHS = codegen_expr(ctx, expr->RHS);
            struct HirValue zero = hir_emit_zero(ctx->module, LHS.type);

            struct HirType *type = codegen_type(ctx, ResultTy);
            LHS = hir_emit_vec_ne(&ctx->builder, LHS, zero, type);
            RHS = hir_emit_vec_ne(&ctx->builder, RHS, zero, type);

            if (expr->opcode == BE_LAnd)
                return hir_emit_and(&ctx->builder, LHS, RHS);
            else
                return hir_emit_or(&ctx->builder, LHS, RHS);
        }

        bool LHS;
        if (expr_evaluate_bool(ctx->ast, expr->LHS, &LHS)) {
            if ((expr->opcode == BE_LOr) ? LHS : !LHS) {
                struct HirValue result = hir_emit_bool(ctx->module, expr->opcode == BE_LOr);
                return hir_emit_bool_to_int(&ctx->builder, result, codegen_type(ctx, ResultTy));
            }

            struct HirValue result = codegen_expr_to_bool(ctx, expr->RHS);
            return hir_emit_bool_to_int(&ctx->builder, result, codegen_type(ctx, ResultTy));
        }

        struct MirBlock *bb_next = hir_block_new(&ctx->builder);
        struct MirBlock *bb_cont = hir_block_new(&ctx->builder);

        if (expr->opcode == BE_LOr)
            codegen_branch_expr(ctx, expr->LHS, bb_cont, bb_next);
        else
            codegen_branch_expr(ctx, expr->LHS, bb_next, bb_cont);

        hir_builder_append(&ctx->builder, bb_next);
        struct HirValue rhs = codegen_expr_to_bool(ctx, expr->RHS);

        struct MirBlock *pred = ctx->builder.builder.current;
        hir_emit_br(&ctx->builder, bb_cont);

        hir_builder_append(&ctx->builder, bb_cont);
        struct HirValue result = hir_emit_phi(&ctx->builder, hir_type_bool());
        struct HirValue lhs = hir_emit_bool(ctx->module, expr->opcode == BE_LOr);

        struct MirBlockPred *it;
        list_for_each_entry (it, &bb_cont->preds, node) {
            struct HirValue value = (it->block == pred ? rhs : lhs);
            hir_phi_add_incoming(&ctx->builder, result, it->block, value);
        }

        return hir_emit_bool_to_int(&ctx->builder, result, codegen_type(ctx, ResultTy));
    }

    case BE_Comma:
        codegen_ignored_expr(ctx, expr->LHS);
        return codegen_expr(ctx, expr->RHS);

    case BE_Assign: {
        struct HirValue RHS = codegen_expr(ctx, expr->RHS);
        struct LValue LHS = codegen_lvalue(ctx, expr->LHS);

        if (IsAtomicType(LT)) {
            codegen_atomic_lvalue_store(ctx, LT, LHS.addr, RHS);
            return RHS;
        }

        return lvalue_store(ctx, LHS, RHS);
    }

    default:
        unreachable();
    }
}

static struct HirValue codegen_compound_scalar(struct codegen *ctx, struct CompoundAssignExpr *expr,
                                               struct HirValue LHS, struct HirValue RHS)
{
    struct Type *LT = type_canonical(expr->LHS->type->base);
    struct Type *ResultTy = type_canonical(expr->ComputeResultTy->base);

    struct Type *promotion = type_promotion(ctx->ast, expr->ComputeResultTy->base);
    struct Type *ComputeLT = type_canonical(promotion ? promotion : expr->ComputeLHSTy->base);

    if (!IsComplexType(LT) && IsComplexFloatingType(ComputeLT)) {
        auto complex = container_of(ComputeLT, struct ComplexType, type);
        ComputeLT = complex->elem->base;
    }

    LHS = codegen_cast(ctx, LHS, ComputeLT);

    struct HirValue result;
    switch (expr->opcode) {
    case BE_MulAssign:
        result = codegen_complex_mul(ctx, LHS, RHS);
        break;
    case BE_DivAssign:
        result = codegen_complex_div(ctx, LHS, RHS);
        break;
    case BE_RemAssign:
        result = hir_emit_rem(&ctx->builder, LHS, RHS);
        break;
    case BE_AddAssign:
        if (IsPointerType(ComputeLT)) {
            struct HirValue offset = codegen_cast(ctx, RHS, GetIntPtrType(ctx->ast)->base);
            result = hir_emit_ptr_stride(&ctx->builder, LHS, offset);
        } else if (IsPointerType(ResultTy)) {
            struct HirValue offset = codegen_cast(ctx, LHS, GetUIntType(ctx->ast)->base);
            offset = codegen_cast(ctx, offset, GetIntPtrType(ctx->ast)->base);
            result = hir_emit_ptr_stride(&ctx->builder, RHS, offset);
        } else {
            result = codegen_complex_add(ctx, LHS, RHS);
        }
        break;
    case BE_SubAssign:
        if (IsPointerType(ResultTy)) {
            struct HirValue offset = codegen_cast(ctx, RHS, GetIntPtrType(ctx->ast)->base);
            offset = hir_emit_minus(&ctx->builder, offset);
            result = hir_emit_ptr_stride(&ctx->builder, LHS, offset);
        } else {
            result = codegen_complex_sub(ctx, LHS, RHS);
        }
        break;
    case BE_ShlAssign:
        result = hir_emit_shl(&ctx->builder, LHS, RHS);
        break;
    case BE_ShrAssign:
        result = hir_emit_shr(&ctx->builder, LHS, RHS);
        break;
    case BE_AndAssign:
        result = hir_emit_and(&ctx->builder, LHS, RHS);
        break;
    case BE_XorAssign:
        result = hir_emit_xor(&ctx->builder, LHS, RHS);
        break;
    case BE_OrAssign:
        result = hir_emit_or(&ctx->builder, LHS, RHS);
        break;
    default:
        unreachable();
    }

    return result;
}

static struct HirValue codegen_compound_atomic(struct codegen *ctx, struct CompoundAssignExpr *expr)
{
    struct Type *LT = type_canonical(expr->LHS->type->base);
    struct Type *promotion = type_promotion(ctx->ast, expr->ComputeResultTy->base);

    struct HirValue RHS = codegen_promoted_expr(ctx, expr->RHS, promotion);
    struct HirValue addr = codegen_lvalue(ctx, expr->LHS).addr;

    auto atomic = container_of(LT, struct AtomicType, type);
    struct Type *canon = type_canonical(atomic->value->base);

    if (!IsBoolType(canon) && IsIntegralType(canon)) {
        switch (expr->opcode) {
        case BE_AddAssign: {
            struct HirValue amount = codegen_atomic_cast(ctx, RHS, LT);
            return hir_emit_atomic_add_fetch(&ctx->builder, addr, amount, MIR_ATOMIC_SEQ_CST);
        }

        case BE_SubAssign: {
            struct HirValue amount = codegen_atomic_cast(ctx, RHS, LT);
            return hir_emit_atomic_sub_fetch(&ctx->builder, addr, amount, MIR_ATOMIC_SEQ_CST);
        }

        case BE_AndAssign: {
            struct HirValue amount = codegen_atomic_cast(ctx, RHS, LT);
            return hir_emit_atomic_and_fetch(&ctx->builder, addr, amount, MIR_ATOMIC_SEQ_CST);
        }

        case BE_XorAssign: {
            struct HirValue amount = codegen_atomic_cast(ctx, RHS, LT);
            return hir_emit_atomic_xor_fetch(&ctx->builder, addr, amount, MIR_ATOMIC_SEQ_CST);
        }

        case BE_OrAssign: {
            struct HirValue amount = codegen_atomic_cast(ctx, RHS, LT);
            return hir_emit_atomic_or_fetch(&ctx->builder, addr, amount, MIR_ATOMIC_SEQ_CST);
        }

        default:
            break;
        }
    }

    struct HirValue value = codegen_atomic_lvalue_load(ctx, LT, addr);
    value = codegen_atomic_to_memory(ctx, value);

    struct MirBlock *loop = hir_block_new(&ctx->builder);
    struct HirValue phi = codegen_atomic_loop_begin(ctx, value, loop);

    struct HirValue LHS = phi;
    if (hir_type_is_integer(phi.type)) {
        // todo: a signed atomic integer must be converted to the computation type with its own signedness.
        // Clang converts from an atomic integer type as if it were unsigned,
        // so this temporarily follows Clang to keep the LLVM IR identical.

        struct HirType *type = hir_type_integer(ctx->module, phi.type->size, phi.type->alignment, false, false);
        LHS = hir_emit_integral(&ctx->builder, phi, type);
    }

    struct HirValue result = codegen_compound_scalar(ctx, expr, LHS, RHS);
    result = codegen_atomic_cast(ctx, result, LT);

    codegen_atomic_loop_end(ctx, LT, addr, phi, result, loop);
    return result;
}

static struct HirValue codegen_compound_assign(struct codegen *ctx, struct CompoundAssignExpr *expr)
{
    struct Type *LT = type_canonical(expr->LHS->type->base);
    if (IsAtomicType(LT))
        return codegen_compound_atomic(ctx, expr);

    struct Type *promotion = type_promotion(ctx->ast, expr->ComputeResultTy->base);
    struct HirValue RHS = codegen_promoted_expr(ctx, expr->RHS, promotion);

    struct LValue addr = codegen_lvalue(ctx, expr->LHS);
    struct HirValue LHS = lvalue_load(ctx, addr);

    struct HirValue result = codegen_compound_scalar(ctx, expr, LHS, RHS);
    result = codegen_cast(ctx, result, LT);

    return lvalue_store(ctx, addr, result);
}

static struct HirValue codegen_stmt_expr(struct codegen *ctx, struct StmtExpr *expr)
{
    struct list_head *stmts = &expr->sub->stmts;

    struct Stmt *it;
    list_for_each_entry (it, stmts, node) {
        if (list_is_last(&it->node, stmts) && (it->kind == ExprStmt)) {
            auto stmt = container_of(it, struct ExprStmt, stmt);
            return codegen_expr(ctx, stmt->expr);
        }

        codegen_stmt(ctx, it);
    }

    return (struct HirValue){};
}

static struct HirValue codegen_builtin_acos(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    return hir_emit_acos(&ctx->builder, value);
}

static struct HirValue codegen_builtin_addc(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue a = codegen_expr(ctx, arg1);
    struct HirValue b = codegen_expr(ctx, arg2);
    struct HirValue c = codegen_expr(ctx, arg3);
    struct HirValue carryout = codegen_expr(ctx, arg4);

    struct HirValue value1 = hir_emit_add_overflow(&ctx->builder, a, b);
    struct HirValue overflow1 = hir_emit_extract_member(&ctx->builder, value1, 1);
    struct HirValue result1 = hir_emit_extract_member(&ctx->builder, value1, 0);

    struct HirValue value2 = hir_emit_add_overflow(&ctx->builder, result1, c);
    struct HirValue overflow2 = hir_emit_extract_member(&ctx->builder, value2, 1);
    struct HirValue result2 = hir_emit_extract_member(&ctx->builder, value2, 0);

    struct HirValue overflow = hir_emit_or(&ctx->builder, overflow1, overflow2);
    overflow = hir_emit_bool_to_int(&ctx->builder, overflow, result1.type);

    hir_emit_store(&ctx->builder, carryout, overflow);
    return result2;
}

static struct HirValue codegen_builtin_overflow(struct codegen *ctx, struct CallExpr *expr,
                                                enum BuiltinFunctionClass builtin)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue lhs = codegen_expr(ctx, arg1);
    struct HirValue rhs = codegen_expr(ctx, arg2);
    struct HirValue result = codegen_expr(ctx, arg3);

    struct HirValue pair;
    switch (builtin) {
    case BI__builtin_add_overflow:
    case BI__builtin_sadd_overflow:
    case BI__builtin_saddl_overflow:
    case BI__builtin_saddll_overflow:
    case BI__builtin_uadd_overflow:
    case BI__builtin_uaddl_overflow:
    case BI__builtin_uaddll_overflow:
        pair = hir_emit_add_overflow(&ctx->builder, lhs, rhs);
        break;
    case BI__builtin_mul_overflow:
    case BI__builtin_smul_overflow:
    case BI__builtin_smull_overflow:
    case BI__builtin_smulll_overflow:
    case BI__builtin_umul_overflow:
    case BI__builtin_umull_overflow:
    case BI__builtin_umulll_overflow:
        pair = hir_emit_mul_overflow(&ctx->builder, lhs, rhs);
        break;
    case BI__builtin_ssub_overflow:
    case BI__builtin_ssubl_overflow:
    case BI__builtin_ssubll_overflow:
    case BI__builtin_sub_overflow:
    case BI__builtin_usub_overflow:
    case BI__builtin_usubl_overflow:
    case BI__builtin_usubll_overflow:
        pair = hir_emit_sub_overflow(&ctx->builder, lhs, rhs);
        break;
    default:
        unreachable();
    }

    struct HirValue overflow = hir_emit_extract_member(&ctx->builder, pair, 1);
    struct HirValue value = hir_emit_extract_member(&ctx->builder, pair, 0);
    hir_emit_store(&ctx->builder, result, value);
    return overflow;
}

static struct HirValue codegen_builtin_align_down(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirValue value = codegen_expr(ctx, arg1);
    struct HirValue alignment = codegen_expr(ctx, arg2);
    struct HirType *result_ty = value.type;

    struct HirType *type = hir_type_u64();
    if (hir_type_is_integer(result_ty)) {
        auto integer = container_of(result_ty, struct HirIntegerType, type);
        type = hir_type_integer(ctx->module, result_ty->size, result_ty->alignment, integer->IsBitInt, false);
        value = hir_emit_integral(&ctx->builder, value, type);
    }

    alignment = hir_emit_integral(&ctx->builder, alignment, type);
    struct HirValue one = hir_emit_integer(ctx->module, type, u64_to_mpi(1));
    struct HirValue offset = hir_emit_sub(&ctx->builder, alignment, one);
    struct HirValue mask = hir_emit_not(&ctx->builder, offset);

    if (hir_type_is_pointer(result_ty))
        return hir_emit_ptrmask(&ctx->builder, value, mask);

    value = hir_emit_and(&ctx->builder, value, mask);
    return hir_emit_integral(&ctx->builder, value, result_ty);
}

static struct HirValue codegen_builtin_align_up(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirValue value = codegen_expr(ctx, arg1);
    struct HirValue alignment = codegen_expr(ctx, arg2);
    struct HirType *result_ty = value.type;

    struct HirType *type = hir_type_u64();
    if (hir_type_is_integer(result_ty)) {
        auto integer = container_of(result_ty, struct HirIntegerType, type);
        type = hir_type_integer(ctx->module, result_ty->size, result_ty->alignment, integer->IsBitInt, false);
        value = hir_emit_integral(&ctx->builder, value, type);
    }

    alignment = hir_emit_integral(&ctx->builder, alignment, type);
    struct HirValue one = hir_emit_integer(ctx->module, type, u64_to_mpi(1));
    struct HirValue offset = hir_emit_sub(&ctx->builder, alignment, one);

    if (hir_type_is_pointer(result_ty)) {
        value = hir_emit_bitcast(&ctx->builder, value, hir_type_pointer(ctx->module, hir_type_i8()));
        value = hir_emit_ptr_stride(&ctx->builder, value, offset);
        struct HirValue mask = hir_emit_not(&ctx->builder, offset);
        value = hir_emit_ptrmask(&ctx->builder, value, mask);
        return hir_emit_bitcast(&ctx->builder, value, result_ty);
    }

    value = hir_emit_add(&ctx->builder, value, offset);
    struct HirValue mask = hir_emit_not(&ctx->builder, offset);
    value = hir_emit_and(&ctx->builder, value, mask);
    return hir_emit_integral(&ctx->builder, value, result_ty);
}

static struct HirValue codegen_builtin_alloca(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue size = codegen_expr(ctx, arg);
    struct HirValue addr = hir_emit_alloca_dynamic(&ctx->builder, hir_type_u8(), size, ctx->target->max_alignment);
    return hir_emit_bitcast(&ctx->builder, addr, codegen_type(ctx, expr->type->base));
}

static struct HirValue codegen_builtin_alloca_with_align(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct ExprConstant *constant = expr_evaluate(ctx->ast, arg2);
    auto alignment = container_of(constant, struct IntegerConstant, constant);

    u64 bytes = mps_to_u64(alignment->value) / 8;
    struct HirValue size = codegen_expr(ctx, arg1);
    struct HirValue addr = hir_emit_alloca_dynamic(&ctx->builder, hir_type_u8(), size, bytes);
    return hir_emit_bitcast(&ctx->builder, addr, codegen_type(ctx, expr->type->base));
}

static struct HirValue codegen_builtin_asin(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    return hir_emit_asin(&ctx->builder, value);
}

static struct HirValue codegen_builtin_assume_aligned(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct IntegerConstant *alignment = expr_evaluate_integer(ctx->ast, arg2);

    struct HirValue offset = {};
    if (!list_is_head(&arg3->node, &expr->args)) {
        offset = codegen_expr(ctx, arg3);
    }

    hir_emit_assume_aligned(&ctx->builder, ptr, alignment->value.mpi, offset);
    return ptr;
}

static struct HirValue codegen_builtin_assume_separate_storage(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirValue ptr1 = codegen_expr(ctx, arg1);
    struct HirValue ptr2 = codegen_expr(ctx, arg2);
    hir_emit_assume_separate_storage(&ctx->builder, ptr1, ptr2);
    return (struct HirValue){};
}

static struct HirValue codegen_builtin_atan(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    return hir_emit_atan(&ctx->builder, value);
}

static struct HirValue codegen_builtin_atan2(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    struct HirValue lhs = codegen_expr(ctx, arg1);
    struct HirValue rhs = codegen_expr(ctx, arg2);
    return hir_emit_atan2(&ctx->builder, lhs, rhs);
}

static struct HirValue codegen_builtin_bcopy(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue src = codegen_expr(ctx, arg1);
    struct HirValue dst = codegen_expr(ctx, arg2);
    struct HirValue len = codegen_expr(ctx, arg3);

    hir_emit_memmove(&ctx->builder, dst, src, len);
    return (struct HirValue){};
}

static struct HirValue codegen_builtin_bzero(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirValue dst = codegen_expr(ctx, arg1);
    struct HirValue len = codegen_expr(ctx, arg2);
    struct HirValue zero = hir_emit_integer(ctx->module, hir_type_u8(), u64_to_mpi(0));

    hir_emit_memset(&ctx->builder, dst, zero, len);
    return (struct HirValue){};
}

static bool codegen_constant_integer(struct HirValue value, u64 *result)
{
    if (value.real->kind != MIR_VALUE_INTEGER)
        return false;

    auto integral = container_of(value.real, struct MirIntegerValue, value);
    *result = mpi_to_u64(integral->number);
    return true;
}

struct atomic_switch {
    struct MirBlock *block;
    struct SwitchInst *inst;
};

static struct MirBlock *codegen_atomic_switch_block(struct codegen *ctx, struct atomic_switch *sw,
                                                    struct HirValue value)
{
    struct MirBlock *block = hir_block_new(&ctx->builder);
    if (sw->inst) {
        hir_emit_br(&ctx->builder, sw->block);
    } else {
        sw->block = hir_block_new(&ctx->builder);
        struct MirInst *inst = hir_emit_switch(&ctx->builder, value, block);
        sw->inst = container_of(inst, struct SwitchInst, inst);
    }

    return block;
}

static void codegen_atomic_switch_end(struct codegen *ctx, struct atomic_switch *sw)
{
    if (!sw->inst)
        return;

    hir_emit_br(&ctx->builder, sw->block);
    hir_builder_append(&ctx->builder, sw->block);
}

static bool codegen_atomic_order_next(struct codegen *ctx, struct atomic_switch *orders, struct HirValue order,
                                      enum MirAtomicOrdering ordering)
{
    constexpr enum MirAtomicOrdering orderings[] = {
        MIR_ATOMIC_RELAXED, MIR_ATOMIC_ACQUIRE, MIR_ATOMIC_ACQUIRE,
        MIR_ATOMIC_RELEASE, MIR_ATOMIC_ACQ_REL, MIR_ATOMIC_SEQ_CST,
    };

    u64 value;
    if (codegen_constant_integer(order, &value)) {
        if (value >= ARRAY_SIZE(orderings))
            return false;

        if (orderings[value] != ordering)
            return false;

        return true;
    }

    struct MirBlock *block = codegen_atomic_switch_block(ctx, orders, order);
    for (size_t i = 1; i < ARRAY_SIZE(orderings); i++) {
        if (orderings[i] != ordering)
            continue;

        hir_switch_add_case(&ctx->builder, orders->inst, u64_to_mpi(i), block);
    }

    hir_builder_append(&ctx->builder, block);
    return true;
}

struct atomic_scope {
    size_t index;
    struct atomic_switch sw;
};

struct atomic_scope_model {
    const unsigned *values;
    size_t count;
};

static const unsigned atomic_scopes[] = {
    0, // __MEMORY_SCOPE_SYSTEM
    1, // __MEMORY_SCOPE_DEVICE
    2, // __MEMORY_SCOPE_WRKGRP
    5, // __MEMORY_SCOPE_CLUSTR
    3, // __MEMORY_SCOPE_WVFRNT
    4, // __MEMORY_SCOPE_SINGLE
};

static struct atomic_scope_model atomic_scope = {atomic_scopes, ARRAY_SIZE(atomic_scopes)};

static const unsigned atomic_hip_scopes[] = {
    5, // __HIP_MEMORY_SCOPE_SYSTEM
    1, // __HIP_MEMORY_SCOPE_SINGLETHREAD
    2, // __HIP_MEMORY_SCOPE_WAVEFRONT
    3, // __HIP_MEMORY_SCOPE_WORKGROUP
    6, // __HIP_MEMORY_SCOPE_CLUSTER
    4, // __HIP_MEMORY_SCOPE_AGENT
};

static struct atomic_scope_model atomic_hip_scope = {atomic_hip_scopes, ARRAY_SIZE(atomic_hip_scopes)};

static const unsigned atomic_opencl_scopes[] = {
    3, // __OPENCL_MEMORY_SCOPE_ALL_SVM_DEVICES
    1, // __OPENCL_MEMORY_SCOPE_WORK_GROUP
    2, // __OPENCL_MEMORY_SCOPE_DEVICE
    4, // __OPENCL_MEMORY_SCOPE_SUB_GROUP
};

static struct atomic_scope_model atomic_opencl_scope = {atomic_opencl_scopes, ARRAY_SIZE(atomic_opencl_scopes)};

static bool codegen_atomic_scope_next(struct codegen *ctx, struct atomic_scope *scopes, struct HirValue scope,
                                      struct atomic_scope_model *model)
{
    u64 value;
    bool dispatch = !hir_value_empty(scope) && !codegen_constant_integer(scope, &value);

    size_t count = dispatch ? model->count : 1;
    if (scopes->index == count) {
        codegen_atomic_switch_end(ctx, &scopes->sw);
        return false;
    }

    if (dispatch) {
        struct MirBlock *block = codegen_atomic_switch_block(ctx, &scopes->sw, scope);
        if (scopes->index > 0) {
            struct mpi label = u64_to_mpi(model->values[scopes->index]);
            hir_switch_add_case(&ctx->builder, scopes->sw.inst, label, block);
        }

        hir_builder_append(&ctx->builder, block);
    }

    scopes->index++;
    return true;
}

static struct HirValue codegen_atomic_alloca(struct codegen *ctx, struct Expr *expr)
{
    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue alloca = hir_emit_alloca(&ctx->builder, type);
    struct HirValue value = codegen_expr(ctx, expr);
    hir_emit_store(&ctx->builder, alloca, value);
    return alloca;
}

static struct HirValue codegen_atomic_offset(struct codegen *ctx, struct Type *type, struct Expr *expr)
{
    struct Type *value = type_canonical(type);
    if (!IsPointerType(value))
        return codegen_atomic_alloca(ctx, expr);

    struct Type *size_type = GetSizeType(ctx->ast)->base;
    struct HirValue offset = codegen_expr(ctx, expr);
    offset = codegen_cast(ctx, offset, size_type);

    struct QualType *object = GetPointeeType(value);
    u64 size = type_sizeof(ctx->ast, object->base);

    struct HirValue scale = codegen_iconst(ctx, size_type, u64_to_mpi(size));
    offset = hir_emit_mul(&ctx->builder, offset, scale);

    struct HirValue alloca = hir_emit_alloca(&ctx->builder, offset.type);
    hir_emit_store(&ctx->builder, alloca, offset);
    return alloca;
}

static void codegen_atomic_load(struct codegen *ctx, struct Type *type, struct HirValue ptr, struct HirValue dst,
                                struct HirValue order, struct HirValue scope, struct atomic_scope_model *model)
{
    u64 size = type_sizeof(ctx->ast, type);
    if (!is_power_of_2(size) || size > 16) {
        struct HirValue length = hir_emit_integer(ctx->module, hir_type_u64(), u64_to_mpi(size));
        struct HirValue args[] = {length, ptr, dst, order};
        codegen_atomic_libcall(ctx, "__atomic_load", hir_type_void(), args, 4);
        return;
    }

    struct HirType *pointer = hir_type_pointer(ctx->module, codegen_atomic_type(ctx, type));
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    dst = hir_emit_bitcast(&ctx->builder, dst, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, ptr);
            hir_set_ordering(hir_value_inst(value), MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, ptr);
            hir_set_ordering(hir_value_inst(value), MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, ptr);
            hir_set_ordering(hir_value_inst(value), MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
}

static struct HirValue codegen_builtin_atomic_load_n(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg2);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct QualType *pointee = GetPointeeType(arg1->type->base);
    codegen_atomic_load(ctx, pointee->base, ptr, result, order, (struct HirValue){}, nullptr);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_scoped_atomic_load_n(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg2);
    struct HirValue scope = codegen_expr(ctx, arg3);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct QualType *pointee = GetPointeeType(arg1->type->base);
    codegen_atomic_load(ctx, pointee->base, ptr, result, order, scope, &atomic_scope);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_load(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue dst = codegen_expr(ctx, arg2);

    struct QualType *pointee = GetPointeeType(arg1->type->base);
    codegen_atomic_load(ctx, pointee->base, ptr, dst, order, (struct HirValue){}, nullptr);
    return (struct HirValue){};
}

static struct HirValue codegen_builtin_scoped_atomic_load(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue dst = codegen_expr(ctx, arg2);

    struct QualType *pointee = GetPointeeType(arg1->type->base);
    codegen_atomic_load(ctx, pointee->base, ptr, dst, order, scope, &atomic_scope);
    return (struct HirValue){};
}

static void codegen_atomic_store(struct codegen *ctx, struct Type *type, struct HirValue ptr, struct HirValue src,
                                 struct HirValue order, struct HirValue scope, struct atomic_scope_model *model)
{
    u64 size = type_sizeof(ctx->ast, type);
    if (!is_power_of_2(size) || size > 16) {
        struct HirValue length = hir_emit_integer(ctx->module, hir_type_u64(), u64_to_mpi(size));
        struct HirValue args[] = {length, ptr, src, order};
        codegen_atomic_libcall(ctx, "__atomic_store", hir_type_void(), args, 4);
        return;
    }

    struct HirType *pointer = hir_type_pointer(ctx->module, codegen_atomic_type(ctx, type));
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            struct MirInst *inst = hir_emit_store(&ctx->builder, ptr, value);
            hir_set_ordering(inst, MIR_ATOMIC_RELAXED);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            struct MirInst *inst = hir_emit_store(&ctx->builder, ptr, value);
            hir_set_ordering(inst, MIR_ATOMIC_RELEASE);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            struct MirInst *inst = hir_emit_store(&ctx->builder, ptr, value);
            hir_set_ordering(inst, MIR_ATOMIC_SEQ_CST);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
}

static struct HirValue codegen_builtin_atomic_store_n(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    struct QualType *pointee = GetPointeeType(arg1->type->base);
    codegen_atomic_store(ctx, pointee->base, ptr, src, order, (struct HirValue){}, nullptr);
    return (struct HirValue){};
}

static struct HirValue codegen_builtin_scoped_atomic_store_n(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    struct QualType *pointee = GetPointeeType(arg1->type->base);
    codegen_atomic_store(ctx, pointee->base, ptr, src, order, scope, &atomic_scope);
    return (struct HirValue){};
}

static struct HirValue codegen_builtin_atomic_store(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_expr(ctx, arg2);

    struct QualType *pointee = GetPointeeType(arg1->type->base);
    codegen_atomic_store(ctx, pointee->base, ptr, src, order, (struct HirValue){}, nullptr);
    return (struct HirValue){};
}

static struct HirValue codegen_builtin_scoped_atomic_store(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_expr(ctx, arg2);

    struct QualType *pointee = GetPointeeType(arg1->type->base);
    codegen_atomic_store(ctx, pointee->base, ptr, src, order, scope, &atomic_scope);
    return (struct HirValue){};
}

static void codegen_atomic_exchange(struct codegen *ctx, struct Type *type, struct HirValue ptr, struct HirValue src,
                                    struct HirValue dst, struct HirValue order, struct HirValue scope,
                                    struct atomic_scope_model *model)
{
    u64 size = type_sizeof(ctx->ast, type);
    if (!is_power_of_2(size) || size > 16) {
        struct HirValue length = hir_emit_integer(ctx->module, hir_type_u64(), u64_to_mpi(size));
        struct HirValue args[] = {length, ptr, src, dst, order};
        codegen_atomic_libcall(ctx, "__atomic_exchange", hir_type_void(), args, 5);
        return;
    }

    struct HirType *pointer = hir_type_pointer(ctx->module, codegen_atomic_type(ctx, type));
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    dst = hir_emit_bitcast(&ctx->builder, dst, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_xchg(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_xchg(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_xchg(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_xchg(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_xchg(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
}

static struct HirValue codegen_builtin_atomic_exchange_n(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct QualType *pointee = GetPointeeType(arg1->type->base);
    codegen_atomic_exchange(ctx, pointee->base, ptr, src, result, order, (struct HirValue){}, nullptr);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_scoped_atomic_exchange_n(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct QualType *pointee = GetPointeeType(arg1->type->base);
    codegen_atomic_exchange(ctx, pointee->base, ptr, src, result, order, scope, &atomic_scope);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_exchange(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_expr(ctx, arg2);
    struct HirValue dst = codegen_expr(ctx, arg3);

    struct QualType *pointee = GetPointeeType(arg1->type->base);
    codegen_atomic_exchange(ctx, pointee->base, ptr, src, dst, order, (struct HirValue){}, nullptr);
    return (struct HirValue){};
}

static struct HirValue codegen_builtin_scoped_atomic_exchange(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);
    auto arg5 = list_next_entry(arg4, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg4);
    struct HirValue scope = codegen_expr(ctx, arg5);
    struct HirValue src = codegen_expr(ctx, arg2);
    struct HirValue dst = codegen_expr(ctx, arg3);

    struct QualType *pointee = GetPointeeType(arg1->type->base);
    codegen_atomic_exchange(ctx, pointee->base, ptr, src, dst, order, scope, &atomic_scope);
    return (struct HirValue){};
}

static void codegen_atomic_cmpxchg(struct codegen *ctx, struct HirValue ptr, struct HirValue expected,
                                   struct HirValue desired, struct HirValue result, bool weak,
                                   enum MirAtomicOrdering success, enum MirAtomicOrdering failure)
{
    struct HirValue value = hir_emit_load(&ctx->builder, expected);
    struct HirValue replacement = hir_emit_load(&ctx->builder, desired);

    struct HirValue ok, old;
    if (weak) {
        old = hir_emit_atomic_cmpxchg_weak(&ctx->builder, ptr, value, replacement, success, failure, &ok);
    } else {
        old = hir_emit_atomic_cmpxchg(&ctx->builder, ptr, value, replacement, success, failure, &ok);
    }

    struct MirBlock *bb_store = hir_block_new(&ctx->builder);
    struct MirBlock *bb_next = hir_block_new(&ctx->builder);
    hir_emit_brif(&ctx->builder, ok, bb_next, bb_store);

    hir_builder_append(&ctx->builder, bb_store);
    hir_emit_store(&ctx->builder, expected, old);
    hir_emit_br(&ctx->builder, bb_next);

    hir_builder_append(&ctx->builder, bb_next);
    hir_emit_store(&ctx->builder, result, ok);
}

static void codegen_atomic_cmpxchg_failure(struct codegen *ctx, struct HirValue ptr, struct HirValue expected,
                                           struct HirValue desired, struct HirValue result, struct HirValue order,
                                           bool weak, enum MirAtomicOrdering success)
{
    u64 value;
    if (codegen_constant_integer(order, &value)) {
        if (value == 1 || value == 2) {
            codegen_atomic_cmpxchg(ctx, ptr, expected, desired, result, weak, success, MIR_ATOMIC_ACQUIRE);
        } else if (value == 5) {
            codegen_atomic_cmpxchg(ctx, ptr, expected, desired, result, weak, success, MIR_ATOMIC_SEQ_CST);
        } else {
            codegen_atomic_cmpxchg(ctx, ptr, expected, desired, result, weak, success, MIR_ATOMIC_RELAXED);
        }

        return;
    }

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        codegen_atomic_cmpxchg(ctx, ptr, expected, desired, result, weak, success, MIR_ATOMIC_RELAXED);
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        codegen_atomic_cmpxchg(ctx, ptr, expected, desired, result, weak, success, MIR_ATOMIC_ACQUIRE);
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        codegen_atomic_cmpxchg(ctx, ptr, expected, desired, result, weak, success, MIR_ATOMIC_SEQ_CST);
    }

    codegen_atomic_switch_end(ctx, &orders);
}

static void codegen_atomic_cmpxchg_weak(struct codegen *ctx, struct HirValue ptr, struct HirValue expected,
                                        struct HirValue desired, struct HirValue result, struct HirValue weak,
                                        struct HirValue order, enum MirAtomicOrdering success)
{
    u64 value;
    if (codegen_constant_integer(weak, &value)) {
        codegen_atomic_cmpxchg_failure(ctx, ptr, expected, desired, result, order, value, success);
        return;
    }

    struct MirBlock *bb_strong = hir_block_new(&ctx->builder);
    struct MirBlock *bb_weak = hir_block_new(&ctx->builder);
    struct MirBlock *bb_next = hir_block_new(&ctx->builder);

    struct MirInst *inst = hir_emit_switch(&ctx->builder, weak, bb_weak);
    auto new = container_of(inst, struct SwitchInst, inst);
    hir_switch_add_case(&ctx->builder, new, u64_to_mpi(0), bb_strong);

    hir_builder_append(&ctx->builder, bb_strong);
    codegen_atomic_cmpxchg_failure(ctx, ptr, expected, desired, result, order, false, success);
    hir_emit_br(&ctx->builder, bb_next);

    hir_builder_append(&ctx->builder, bb_weak);
    codegen_atomic_cmpxchg_failure(ctx, ptr, expected, desired, result, order, true, success);
    hir_emit_br(&ctx->builder, bb_next);

    hir_builder_append(&ctx->builder, bb_next);
}

static struct HirValue codegen_atomic_compare_exchange(struct codegen *ctx, struct Type *type, struct HirValue ptr,
                                                       struct HirValue expected, struct HirValue desired,
                                                       struct HirValue weak, struct HirValue order,
                                                       struct HirValue scope, struct atomic_scope_model *model,
                                                       struct HirValue failure)
{
    struct HirValue result = hir_emit_alloca(&ctx->builder, hir_type_bool());

    u64 size = type_sizeof(ctx->ast, type);
    if (!is_power_of_2(size) || size > 16) {
        struct HirValue length = hir_emit_integer(ctx->module, hir_type_u64(), u64_to_mpi(size));
        struct HirValue args[] = {length, ptr, expected, desired, order, failure};
        return codegen_atomic_libcall(ctx, "__atomic_compare_exchange", hir_type_bool(), args, 6);
    }

    // note: cmpxchg does not accept floating-point values, so they are compared as integers.
    struct HirType *atomic = codegen_atomic_type(ctx, type);
    if (hir_type_is_floating(atomic)) {
        atomic = hir_type_integer(ctx->module, atomic->size, atomic->alignment, false, false);
    }

    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    expected = hir_emit_bitcast(&ctx->builder, expected, pointer);
    desired = hir_emit_bitcast(&ctx->builder, desired, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            codegen_atomic_cmpxchg_weak(ctx, ptr, expected, desired, result, weak, failure, MIR_ATOMIC_RELAXED);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            codegen_atomic_cmpxchg_weak(ctx, ptr, expected, desired, result, weak, failure, MIR_ATOMIC_ACQUIRE);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            codegen_atomic_cmpxchg_weak(ctx, ptr, expected, desired, result, weak, failure, MIR_ATOMIC_RELEASE);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            codegen_atomic_cmpxchg_weak(ctx, ptr, expected, desired, result, weak, failure, MIR_ATOMIC_ACQ_REL);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            codegen_atomic_cmpxchg_weak(ctx, ptr, expected, desired, result, weak, failure, MIR_ATOMIC_SEQ_CST);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_compare_exchange_n(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);
    auto arg5 = list_next_entry(arg4, node);
    auto arg6 = list_next_entry(arg5, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg5);
    struct HirValue expected = codegen_expr(ctx, arg2);
    struct HirValue desired = codegen_atomic_alloca(ctx, arg3);
    struct HirValue failure = codegen_expr(ctx, arg6);
    struct HirValue weak = codegen_expr(ctx, arg4);

    struct QualType *pointee = GetPointeeType(arg1->type->base);
    return codegen_atomic_compare_exchange(ctx, pointee->base, ptr, expected, desired, weak, order, (struct HirValue){},
                                           nullptr, failure);
}

static struct HirValue codegen_builtin_scoped_atomic_compare_exchange_n(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);
    auto arg5 = list_next_entry(arg4, node);
    auto arg6 = list_next_entry(arg5, node);
    auto arg7 = list_next_entry(arg6, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg5);
    struct HirValue scope = codegen_expr(ctx, arg7);
    struct HirValue expected = codegen_expr(ctx, arg2);
    struct HirValue desired = codegen_atomic_alloca(ctx, arg3);
    struct HirValue failure = codegen_expr(ctx, arg6);
    struct HirValue weak = codegen_expr(ctx, arg4);

    struct QualType *pointee = GetPointeeType(arg1->type->base);
    return codegen_atomic_compare_exchange(ctx, pointee->base, ptr, expected, desired, weak, order, scope,
                                           &atomic_scope, failure);
}

static struct HirValue codegen_builtin_atomic_compare_exchange(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);
    auto arg5 = list_next_entry(arg4, node);
    auto arg6 = list_next_entry(arg5, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg5);
    struct HirValue expected = codegen_expr(ctx, arg2);
    struct HirValue desired = codegen_expr(ctx, arg3);
    struct HirValue failure = codegen_expr(ctx, arg6);
    struct HirValue weak = codegen_expr(ctx, arg4);

    struct QualType *pointee = GetPointeeType(arg1->type->base);
    return codegen_atomic_compare_exchange(ctx, pointee->base, ptr, expected, desired, weak, order, (struct HirValue){},
                                           nullptr, failure);
}

static struct HirValue codegen_builtin_scoped_atomic_compare_exchange(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);
    auto arg5 = list_next_entry(arg4, node);
    auto arg6 = list_next_entry(arg5, node);
    auto arg7 = list_next_entry(arg6, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg5);
    struct HirValue scope = codegen_expr(ctx, arg7);
    struct HirValue expected = codegen_expr(ctx, arg2);
    struct HirValue desired = codegen_expr(ctx, arg3);
    struct HirValue failure = codegen_expr(ctx, arg6);
    struct HirValue weak = codegen_expr(ctx, arg4);

    struct QualType *pointee = GetPointeeType(arg1->type->base);
    return codegen_atomic_compare_exchange(ctx, pointee->base, ptr, expected, desired, weak, order, scope,
                                           &atomic_scope, failure);
}

static struct HirValue codegen_atomic_add_fetch(struct codegen *ctx, struct CallExpr *expr, struct HirValue ptr,
                                                struct HirValue src, struct HirValue order, struct HirValue scope,
                                                struct atomic_scope_model *model)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct HirType *atomic = codegen_atomic_type(ctx, arg2->type->base);
    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    struct HirValue dst = hir_emit_bitcast(&ctx->builder, result, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_add_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_add_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_add_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_add_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_add_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_add_fetch(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_add_fetch(ctx, expr, ptr, src, order, (struct HirValue){}, nullptr);
}

static struct HirValue codegen_builtin_scoped_atomic_add_fetch(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_add_fetch(ctx, expr, ptr, src, order, scope, &atomic_scope);
}

static struct HirValue codegen_atomic_and_fetch(struct codegen *ctx, struct CallExpr *expr, struct HirValue ptr,
                                                struct HirValue src, struct HirValue order, struct HirValue scope,
                                                struct atomic_scope_model *model)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct HirType *atomic = codegen_atomic_type(ctx, arg2->type->base);
    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    struct HirValue dst = hir_emit_bitcast(&ctx->builder, result, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_and_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_and_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_and_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_and_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_and_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_and_fetch(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_and_fetch(ctx, expr, ptr, src, order, (struct HirValue){}, nullptr);
}

static struct HirValue codegen_builtin_scoped_atomic_and_fetch(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_and_fetch(ctx, expr, ptr, src, order, scope, &atomic_scope);
}

static struct HirValue codegen_atomic_fetch_add(struct codegen *ctx, struct CallExpr *expr, struct HirValue ptr,
                                                struct HirValue src, struct HirValue order, struct HirValue scope,
                                                struct atomic_scope_model *model)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct HirType *atomic = codegen_atomic_type(ctx, arg2->type->base);
    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    struct HirValue dst = hir_emit_bitcast(&ctx->builder, result, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_add(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_add(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_add(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_add(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_add(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_fetch_add(struct codegen *ctx, struct CallExpr *expr, bool is_c11)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);

    struct HirValue src;
    if (is_c11) {
        src = codegen_atomic_offset(ctx, expr->type->base, arg2);
    } else {
        src = codegen_atomic_alloca(ctx, arg2);
    }

    return codegen_atomic_fetch_add(ctx, expr, ptr, src, order, (struct HirValue){}, nullptr);
}

static struct HirValue codegen_builtin_scoped_atomic_fetch_add(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_add(ctx, expr, ptr, src, order, scope, &atomic_scope);
}

static struct HirValue codegen_atomic_fetch_and(struct codegen *ctx, struct CallExpr *expr, struct HirValue ptr,
                                                struct HirValue src, struct HirValue order, struct HirValue scope,
                                                struct atomic_scope_model *model)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct HirType *atomic = codegen_atomic_type(ctx, arg2->type->base);
    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    struct HirValue dst = hir_emit_bitcast(&ctx->builder, result, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_and(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_and(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_and(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_and(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_and(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_fetch_and(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_and(ctx, expr, ptr, src, order, (struct HirValue){}, nullptr);
}

static struct HirValue codegen_builtin_scoped_atomic_fetch_and(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_and(ctx, expr, ptr, src, order, scope, &atomic_scope);
}

static struct HirValue codegen_atomic_fetch_fmaximum(struct codegen *ctx, struct CallExpr *expr, struct HirValue ptr,
                                                     struct HirValue src, struct HirValue order, struct HirValue scope,
                                                     struct atomic_scope_model *model)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct HirType *atomic = codegen_atomic_type(ctx, arg2->type->base);
    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    struct HirValue dst = hir_emit_bitcast(&ctx->builder, result, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_fmaximum(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_fmaximum(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_fmaximum(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_fmaximum(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_fmaximum(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_fetch_fmaximum(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_fmaximum(ctx, expr, ptr, src, order, (struct HirValue){}, nullptr);
}

static struct HirValue codegen_builtin_scoped_atomic_fetch_fmaximum(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_fmaximum(ctx, expr, ptr, src, order, scope, &atomic_scope);
}

static struct HirValue codegen_atomic_fetch_fmaximum_num(struct codegen *ctx, struct CallExpr *expr,
                                                         struct HirValue ptr, struct HirValue src,
                                                         struct HirValue order, struct HirValue scope,
                                                         struct atomic_scope_model *model)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct HirType *atomic = codegen_atomic_type(ctx, arg2->type->base);
    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    struct HirValue dst = hir_emit_bitcast(&ctx->builder, result, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_fmaximum_num(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_fmaximum_num(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_fmaximum_num(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_fmaximum_num(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_fmaximum_num(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_fetch_fmaximum_num(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_fmaximum_num(ctx, expr, ptr, src, order, (struct HirValue){}, nullptr);
}

static struct HirValue codegen_builtin_scoped_atomic_fetch_fmaximum_num(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_fmaximum_num(ctx, expr, ptr, src, order, scope, &atomic_scope);
}

static struct HirValue codegen_atomic_fetch_fminimum(struct codegen *ctx, struct CallExpr *expr, struct HirValue ptr,
                                                     struct HirValue src, struct HirValue order, struct HirValue scope,
                                                     struct atomic_scope_model *model)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct HirType *atomic = codegen_atomic_type(ctx, arg2->type->base);
    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    struct HirValue dst = hir_emit_bitcast(&ctx->builder, result, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_fminimum(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_fminimum(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_fminimum(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_fminimum(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_fminimum(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_fetch_fminimum(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_fminimum(ctx, expr, ptr, src, order, (struct HirValue){}, nullptr);
}

static struct HirValue codegen_builtin_scoped_atomic_fetch_fminimum(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_fminimum(ctx, expr, ptr, src, order, scope, &atomic_scope);
}

static struct HirValue codegen_atomic_fetch_fminimum_num(struct codegen *ctx, struct CallExpr *expr,
                                                         struct HirValue ptr, struct HirValue src,
                                                         struct HirValue order, struct HirValue scope,
                                                         struct atomic_scope_model *model)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct HirType *atomic = codegen_atomic_type(ctx, arg2->type->base);
    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    struct HirValue dst = hir_emit_bitcast(&ctx->builder, result, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_fminimum_num(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_fminimum_num(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_fminimum_num(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_fminimum_num(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_fminimum_num(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_fetch_fminimum_num(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_fminimum_num(ctx, expr, ptr, src, order, (struct HirValue){}, nullptr);
}

static struct HirValue codegen_builtin_scoped_atomic_fetch_fminimum_num(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_fminimum_num(ctx, expr, ptr, src, order, scope, &atomic_scope);
}

static struct HirValue codegen_atomic_fetch_max(struct codegen *ctx, struct CallExpr *expr, struct HirValue ptr,
                                                struct HirValue src, struct HirValue order, struct HirValue scope,
                                                struct atomic_scope_model *model)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct HirType *atomic = codegen_atomic_type(ctx, arg2->type->base);
    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    struct HirValue dst = hir_emit_bitcast(&ctx->builder, result, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_max(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_max(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_max(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_max(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_max(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_fetch_max(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_max(ctx, expr, ptr, src, order, (struct HirValue){}, nullptr);
}

static struct HirValue codegen_builtin_scoped_atomic_fetch_max(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_max(ctx, expr, ptr, src, order, scope, &atomic_scope);
}

static struct HirValue codegen_atomic_fetch_min(struct codegen *ctx, struct CallExpr *expr, struct HirValue ptr,
                                                struct HirValue src, struct HirValue order, struct HirValue scope,
                                                struct atomic_scope_model *model)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct HirType *atomic = codegen_atomic_type(ctx, arg2->type->base);
    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    struct HirValue dst = hir_emit_bitcast(&ctx->builder, result, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_min(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_min(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_min(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_min(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_min(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_fetch_min(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_min(ctx, expr, ptr, src, order, (struct HirValue){}, nullptr);
}

static struct HirValue codegen_builtin_scoped_atomic_fetch_min(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_min(ctx, expr, ptr, src, order, scope, &atomic_scope);
}

static struct HirValue codegen_atomic_fetch_nand(struct codegen *ctx, struct CallExpr *expr, struct HirValue ptr,
                                                 struct HirValue src, struct HirValue order, struct HirValue scope,
                                                 struct atomic_scope_model *model)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct HirType *atomic = codegen_atomic_type(ctx, arg2->type->base);
    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    struct HirValue dst = hir_emit_bitcast(&ctx->builder, result, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_nand(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_nand(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_nand(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_nand(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_nand(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_fetch_nand(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_nand(ctx, expr, ptr, src, order, (struct HirValue){}, nullptr);
}

static struct HirValue codegen_builtin_scoped_atomic_fetch_nand(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_nand(ctx, expr, ptr, src, order, scope, &atomic_scope);
}

static struct HirValue codegen_atomic_fetch_or(struct codegen *ctx, struct CallExpr *expr, struct HirValue ptr,
                                               struct HirValue src, struct HirValue order, struct HirValue scope,
                                               struct atomic_scope_model *model)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct HirType *atomic = codegen_atomic_type(ctx, arg2->type->base);
    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    struct HirValue dst = hir_emit_bitcast(&ctx->builder, result, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_or(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_or(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_or(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_or(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_or(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_fetch_or(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_or(ctx, expr, ptr, src, order, (struct HirValue){}, nullptr);
}

static struct HirValue codegen_builtin_scoped_atomic_fetch_or(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_or(ctx, expr, ptr, src, order, scope, &atomic_scope);
}

static struct HirValue codegen_atomic_fetch_sub(struct codegen *ctx, struct CallExpr *expr, struct HirValue ptr,
                                                struct HirValue src, struct HirValue order, struct HirValue scope,
                                                struct atomic_scope_model *model)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct HirType *atomic = codegen_atomic_type(ctx, arg2->type->base);
    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    struct HirValue dst = hir_emit_bitcast(&ctx->builder, result, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_sub(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_sub(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_sub(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_sub(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_sub(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_fetch_sub(struct codegen *ctx, struct CallExpr *expr, bool is_c11)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);

    struct HirValue src;
    if (is_c11) {
        src = codegen_atomic_offset(ctx, expr->type->base, arg2);
    } else {
        src = codegen_atomic_alloca(ctx, arg2);
    }

    return codegen_atomic_fetch_sub(ctx, expr, ptr, src, order, (struct HirValue){}, nullptr);
}

static struct HirValue codegen_builtin_scoped_atomic_fetch_sub(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_sub(ctx, expr, ptr, src, order, scope, &atomic_scope);
}

static struct HirValue codegen_atomic_fetch_udec(struct codegen *ctx, struct CallExpr *expr, struct HirValue ptr,
                                                 struct HirValue src, struct HirValue order, struct HirValue scope,
                                                 struct atomic_scope_model *model)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct HirType *atomic = codegen_atomic_type(ctx, arg2->type->base);
    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    struct HirValue dst = hir_emit_bitcast(&ctx->builder, result, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_udec(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_udec(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_udec(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_udec(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_udec(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_fetch_udec(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_udec(ctx, expr, ptr, src, order, (struct HirValue){}, nullptr);
}

static struct HirValue codegen_builtin_scoped_atomic_fetch_udec(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_udec(ctx, expr, ptr, src, order, scope, &atomic_scope);
}

static struct HirValue codegen_atomic_fetch_uinc(struct codegen *ctx, struct CallExpr *expr, struct HirValue ptr,
                                                 struct HirValue src, struct HirValue order, struct HirValue scope,
                                                 struct atomic_scope_model *model)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct HirType *atomic = codegen_atomic_type(ctx, arg2->type->base);
    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    struct HirValue dst = hir_emit_bitcast(&ctx->builder, result, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_uinc(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_uinc(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_uinc(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_uinc(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_uinc(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_fetch_uinc(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_uinc(ctx, expr, ptr, src, order, (struct HirValue){}, nullptr);
}

static struct HirValue codegen_builtin_scoped_atomic_fetch_uinc(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_uinc(ctx, expr, ptr, src, order, scope, &atomic_scope);
}

static struct HirValue codegen_atomic_fetch_xor(struct codegen *ctx, struct CallExpr *expr, struct HirValue ptr,
                                                struct HirValue src, struct HirValue order, struct HirValue scope,
                                                struct atomic_scope_model *model)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct HirType *atomic = codegen_atomic_type(ctx, arg2->type->base);
    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    struct HirValue dst = hir_emit_bitcast(&ctx->builder, result, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_xor(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_xor(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_xor(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_xor(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_fetch_xor(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_fetch_xor(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_xor(ctx, expr, ptr, src, order, (struct HirValue){}, nullptr);
}

static struct HirValue codegen_builtin_scoped_atomic_fetch_xor(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_xor(ctx, expr, ptr, src, order, scope, &atomic_scope);
}

static struct HirValue codegen_atomic_max_fetch(struct codegen *ctx, struct CallExpr *expr, struct HirValue ptr,
                                                struct HirValue src, struct HirValue order, struct HirValue scope,
                                                struct atomic_scope_model *model)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct HirType *atomic = codegen_atomic_type(ctx, arg2->type->base);
    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    struct HirValue dst = hir_emit_bitcast(&ctx->builder, result, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_max_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_max_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_max_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_max_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_max_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_max_fetch(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_max_fetch(ctx, expr, ptr, src, order, (struct HirValue){}, nullptr);
}

static struct HirValue codegen_builtin_scoped_atomic_max_fetch(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_max_fetch(ctx, expr, ptr, src, order, scope, &atomic_scope);
}

static struct HirValue codegen_atomic_min_fetch(struct codegen *ctx, struct CallExpr *expr, struct HirValue ptr,
                                                struct HirValue src, struct HirValue order, struct HirValue scope,
                                                struct atomic_scope_model *model)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct HirType *atomic = codegen_atomic_type(ctx, arg2->type->base);
    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    struct HirValue dst = hir_emit_bitcast(&ctx->builder, result, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_min_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_min_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_min_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_min_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_min_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_min_fetch(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_min_fetch(ctx, expr, ptr, src, order, (struct HirValue){}, nullptr);
}

static struct HirValue codegen_builtin_scoped_atomic_min_fetch(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_min_fetch(ctx, expr, ptr, src, order, scope, &atomic_scope);
}

static struct HirValue codegen_atomic_nand_fetch(struct codegen *ctx, struct CallExpr *expr, struct HirValue ptr,
                                                 struct HirValue src, struct HirValue order, struct HirValue scope,
                                                 struct atomic_scope_model *model)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct HirType *atomic = codegen_atomic_type(ctx, arg2->type->base);
    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    struct HirValue dst = hir_emit_bitcast(&ctx->builder, result, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_nand_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_nand_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_nand_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_nand_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_nand_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_nand_fetch(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_nand_fetch(ctx, expr, ptr, src, order, (struct HirValue){}, nullptr);
}

static struct HirValue codegen_builtin_scoped_atomic_nand_fetch(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_nand_fetch(ctx, expr, ptr, src, order, scope, &atomic_scope);
}

static struct HirValue codegen_atomic_or_fetch(struct codegen *ctx, struct CallExpr *expr, struct HirValue ptr,
                                               struct HirValue src, struct HirValue order, struct HirValue scope,
                                               struct atomic_scope_model *model)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct HirType *atomic = codegen_atomic_type(ctx, arg2->type->base);
    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    struct HirValue dst = hir_emit_bitcast(&ctx->builder, result, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_or_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_or_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_or_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_or_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_or_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_or_fetch(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_or_fetch(ctx, expr, ptr, src, order, (struct HirValue){}, nullptr);
}

static struct HirValue codegen_builtin_scoped_atomic_or_fetch(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_or_fetch(ctx, expr, ptr, src, order, scope, &atomic_scope);
}

static struct HirValue codegen_atomic_sub_fetch(struct codegen *ctx, struct CallExpr *expr, struct HirValue ptr,
                                                struct HirValue src, struct HirValue order, struct HirValue scope,
                                                struct atomic_scope_model *model)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct HirType *atomic = codegen_atomic_type(ctx, arg2->type->base);
    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    struct HirValue dst = hir_emit_bitcast(&ctx->builder, result, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_sub_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_sub_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_sub_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_sub_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_sub_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_sub_fetch(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_sub_fetch(ctx, expr, ptr, src, order, (struct HirValue){}, nullptr);
}

static struct HirValue codegen_builtin_scoped_atomic_sub_fetch(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_sub_fetch(ctx, expr, ptr, src, order, scope, &atomic_scope);
}

static struct HirValue codegen_atomic_xor_fetch(struct codegen *ctx, struct CallExpr *expr, struct HirValue ptr,
                                                struct HirValue src, struct HirValue order, struct HirValue scope,
                                                struct atomic_scope_model *model)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct HirType *atomic = codegen_atomic_type(ctx, arg2->type->base);
    struct HirType *pointer = hir_type_pointer(ctx->module, atomic);
    ptr = hir_emit_bitcast(&ctx->builder, ptr, pointer);
    src = hir_emit_bitcast(&ctx->builder, src, pointer);
    struct HirValue dst = hir_emit_bitcast(&ctx->builder, result, pointer);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_xor_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_RELAXED);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_xor_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_ACQUIRE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_xor_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_RELEASE);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_xor_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_ACQ_REL);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct atomic_scope scopes = {};
        while (codegen_atomic_scope_next(ctx, &scopes, scope, model)) {
            struct HirValue value = hir_emit_load(&ctx->builder, src);
            value = hir_emit_atomic_xor_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
            hir_emit_store(&ctx->builder, dst, value);
        }
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_xor_fetch(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_xor_fetch(ctx, expr, ptr, src, order, (struct HirValue){}, nullptr);
}

static struct HirValue codegen_builtin_scoped_atomic_xor_fetch(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_xor_fetch(ctx, expr, ptr, src, order, scope, &atomic_scope);
}

static struct HirValue codegen_builtin_atomic_test_and_set(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg2);
    struct HirValue result = hir_emit_alloca(&ctx->builder, hir_type_bool());

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        struct HirValue value = hir_emit_atomic_test_and_set(&ctx->builder, ptr, MIR_ATOMIC_RELAXED);
        hir_emit_store(&ctx->builder, result, value);
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQUIRE)) {
        struct HirValue value = hir_emit_atomic_test_and_set(&ctx->builder, ptr, MIR_ATOMIC_ACQUIRE);
        hir_emit_store(&ctx->builder, result, value);
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        struct HirValue value = hir_emit_atomic_test_and_set(&ctx->builder, ptr, MIR_ATOMIC_RELEASE);
        hir_emit_store(&ctx->builder, result, value);
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_ACQ_REL)) {
        struct HirValue value = hir_emit_atomic_test_and_set(&ctx->builder, ptr, MIR_ATOMIC_ACQ_REL);
        hir_emit_store(&ctx->builder, result, value);
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        struct HirValue value = hir_emit_atomic_test_and_set(&ctx->builder, ptr, MIR_ATOMIC_SEQ_CST);
        hir_emit_store(&ctx->builder, result, value);
    }

    codegen_atomic_switch_end(ctx, &orders);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_atomic_clear(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg2);

    struct atomic_switch orders = {};
    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELAXED)) {
        hir_emit_atomic_clear(&ctx->builder, ptr, MIR_ATOMIC_RELAXED);
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_RELEASE)) {
        hir_emit_atomic_clear(&ctx->builder, ptr, MIR_ATOMIC_RELEASE);
    }

    if (codegen_atomic_order_next(ctx, &orders, order, MIR_ATOMIC_SEQ_CST)) {
        hir_emit_atomic_clear(&ctx->builder, ptr, MIR_ATOMIC_SEQ_CST);
    }

    codegen_atomic_switch_end(ctx, &orders);
    return (struct HirValue){};
}

static void codegen_atomic_fence(struct codegen *ctx, enum BuiltinFunctionClass builtin,
                                 enum MirAtomicOrdering ordering)
{
    if (builtin == BI__atomic_signal_fence || builtin == BI__c11_atomic_signal_fence) {
        hir_emit_fence_singlethread(&ctx->builder, ordering);
    } else {
        hir_emit_fence(&ctx->builder, ordering);
    }
}

static struct HirValue codegen_builtin_atomic_fence(struct codegen *ctx, struct CallExpr *expr)
{
    enum BuiltinFunctionClass builtin = expr_builtin_function(expr->callee);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue order = codegen_expr(ctx, arg);

    u64 value;
    if (codegen_constant_integer(order, &value)) {
        switch (value) {
        case 1:
        case 2:
            codegen_atomic_fence(ctx, builtin, MIR_ATOMIC_ACQUIRE);
            break;
        case 3:
            codegen_atomic_fence(ctx, builtin, MIR_ATOMIC_RELEASE);
            break;
        case 4:
            codegen_atomic_fence(ctx, builtin, MIR_ATOMIC_ACQ_REL);
            break;
        case 5:
            codegen_atomic_fence(ctx, builtin, MIR_ATOMIC_SEQ_CST);
            break;
        default:
            break;
        }

        return (struct HirValue){};
    }

    struct MirBlock *bb_acquire = hir_block_new(&ctx->builder);
    struct MirBlock *bb_release = hir_block_new(&ctx->builder);
    struct MirBlock *bb_acq_rel = hir_block_new(&ctx->builder);
    struct MirBlock *bb_seq_cst = hir_block_new(&ctx->builder);
    struct MirBlock *bb_next = hir_block_new(&ctx->builder);

    struct MirInst *inst = hir_emit_switch(&ctx->builder, order, bb_next);
    auto sw_inst = container_of(inst, struct SwitchInst, inst);

    hir_switch_add_case(&ctx->builder, sw_inst, u64_to_mpi(1), bb_acquire);
    hir_switch_add_case(&ctx->builder, sw_inst, u64_to_mpi(2), bb_acquire);
    hir_switch_add_case(&ctx->builder, sw_inst, u64_to_mpi(3), bb_release);
    hir_switch_add_case(&ctx->builder, sw_inst, u64_to_mpi(4), bb_acq_rel);
    hir_switch_add_case(&ctx->builder, sw_inst, u64_to_mpi(5), bb_seq_cst);

    hir_builder_append(&ctx->builder, bb_acquire);
    codegen_atomic_fence(ctx, builtin, MIR_ATOMIC_ACQUIRE);
    hir_emit_br(&ctx->builder, bb_next);

    hir_builder_append(&ctx->builder, bb_release);
    codegen_atomic_fence(ctx, builtin, MIR_ATOMIC_RELEASE);
    hir_emit_br(&ctx->builder, bb_next);

    hir_builder_append(&ctx->builder, bb_acq_rel);
    codegen_atomic_fence(ctx, builtin, MIR_ATOMIC_ACQ_REL);
    hir_emit_br(&ctx->builder, bb_next);

    hir_builder_append(&ctx->builder, bb_seq_cst);
    codegen_atomic_fence(ctx, builtin, MIR_ATOMIC_SEQ_CST);
    hir_emit_br(&ctx->builder, bb_next);

    hir_builder_append(&ctx->builder, bb_next);
    return (struct HirValue){};
}

static struct HirValue codegen_builtin_hip_atomic_load(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    // todo: aggregate values need to be copied through memory, which the atomic codegen does not support yet.
    struct QualType *pointee = GetPointeeType(arg1->type->base);
    if (IsAggregateType(type_canonical(pointee->base)))
        report_fatal_error(ctx->ast->report, "atomic operation on non-scalar type '%T' is not supported", pointee);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg2);
    struct HirValue scope = codegen_expr(ctx, arg3);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    codegen_atomic_load(ctx, pointee->base, ptr, result, order, scope, &atomic_hip_scope);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_hip_atomic_store(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    // todo: aggregate values need to be copied through memory, which the atomic codegen does not support yet.
    struct QualType *pointee = GetPointeeType(arg1->type->base);
    if (IsAggregateType(type_canonical(pointee->base)))
        report_fatal_error(ctx->ast->report, "atomic operation on non-scalar type '%T' is not supported", pointee);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    codegen_atomic_store(ctx, pointee->base, ptr, src, order, scope, &atomic_hip_scope);
    return (struct HirValue){};
}

static struct HirValue codegen_builtin_hip_atomic_exchange(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    // todo: aggregate values need to be copied through memory, which the atomic codegen does not support yet.
    struct QualType *pointee = GetPointeeType(arg1->type->base);
    if (IsAggregateType(type_canonical(pointee->base)))
        report_fatal_error(ctx->ast->report, "atomic operation on non-scalar type '%T' is not supported", pointee);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    codegen_atomic_exchange(ctx, pointee->base, ptr, src, result, order, scope, &atomic_hip_scope);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_hip_atomic_compare_exchange(struct codegen *ctx, struct CallExpr *expr,
                                                                   bool is_weak)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);
    auto arg5 = list_next_entry(arg4, node);
    auto arg6 = list_next_entry(arg5, node);

    // todo: aggregate values need to be copied through memory, which the atomic codegen does not support yet.
    struct QualType *pointee = GetPointeeType(arg1->type->base);
    if (IsAggregateType(type_canonical(pointee->base)))
        report_fatal_error(ctx->ast->report, "atomic operation on non-scalar type '%T' is not supported", pointee);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg4);
    struct HirValue scope = codegen_expr(ctx, arg6);
    struct HirValue expected = codegen_expr(ctx, arg2);
    struct HirValue desired = codegen_atomic_alloca(ctx, arg3);
    struct HirValue failure = codegen_expr(ctx, arg5);
    struct HirValue weak = hir_emit_bool(ctx->module, is_weak);

    return codegen_atomic_compare_exchange(ctx, pointee->base, ptr, expected, desired, weak, order, scope,
                                           &atomic_hip_scope, failure);
}

static struct HirValue codegen_builtin_hip_atomic_fetch_add(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_offset(ctx, expr->type->base, arg2);

    return codegen_atomic_fetch_add(ctx, expr, ptr, src, order, scope, &atomic_hip_scope);
}

static struct HirValue codegen_builtin_hip_atomic_fetch_and(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_and(ctx, expr, ptr, src, order, scope, &atomic_hip_scope);
}

static struct HirValue codegen_builtin_hip_atomic_fetch_max(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_max(ctx, expr, ptr, src, order, scope, &atomic_hip_scope);
}

static struct HirValue codegen_builtin_hip_atomic_fetch_min(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_min(ctx, expr, ptr, src, order, scope, &atomic_hip_scope);
}

static struct HirValue codegen_builtin_hip_atomic_fetch_or(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_or(ctx, expr, ptr, src, order, scope, &atomic_hip_scope);
}

static struct HirValue codegen_builtin_hip_atomic_fetch_sub(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_offset(ctx, expr->type->base, arg2);

    return codegen_atomic_fetch_sub(ctx, expr, ptr, src, order, scope, &atomic_hip_scope);
}

static struct HirValue codegen_builtin_hip_atomic_fetch_xor(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_xor(ctx, expr, ptr, src, order, scope, &atomic_hip_scope);
}

static struct HirValue codegen_builtin_opencl_atomic_load(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg2);
    struct HirValue scope = codegen_expr(ctx, arg3);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct QualType *pointee = GetPointeeType(arg1->type->base);
    codegen_atomic_load(ctx, pointee->base, ptr, result, order, scope, &atomic_opencl_scope);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_opencl_atomic_store(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    struct QualType *pointee = GetPointeeType(arg1->type->base);
    codegen_atomic_store(ctx, pointee->base, ptr, src, order, scope, &atomic_opencl_scope);
    return (struct HirValue){};
}

static struct HirValue codegen_builtin_opencl_atomic_exchange(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    struct HirType *type = codegen_type(ctx, expr->type->base);
    struct HirValue result = hir_emit_alloca(&ctx->builder, type);

    struct QualType *pointee = GetPointeeType(arg1->type->base);
    codegen_atomic_exchange(ctx, pointee->base, ptr, src, result, order, scope, &atomic_opencl_scope);
    return hir_emit_load(&ctx->builder, result);
}

static struct HirValue codegen_builtin_opencl_atomic_compare_exchange(struct codegen *ctx, struct CallExpr *expr,
                                                                      bool is_weak)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);
    auto arg5 = list_next_entry(arg4, node);
    auto arg6 = list_next_entry(arg5, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg4);
    struct HirValue scope = codegen_expr(ctx, arg6);
    struct HirValue expected = codegen_expr(ctx, arg2);
    struct HirValue desired = codegen_atomic_alloca(ctx, arg3);
    struct HirValue failure = codegen_expr(ctx, arg5);
    struct HirValue weak = hir_emit_bool(ctx->module, is_weak);

    struct QualType *pointee = GetPointeeType(arg1->type->base);
    return codegen_atomic_compare_exchange(ctx, pointee->base, ptr, expected, desired, weak, order, scope,
                                           &atomic_opencl_scope, failure);
}

static struct HirValue codegen_builtin_opencl_atomic_fetch_add(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_offset(ctx, expr->type->base, arg2);

    return codegen_atomic_fetch_add(ctx, expr, ptr, src, order, scope, &atomic_opencl_scope);
}

static struct HirValue codegen_builtin_opencl_atomic_fetch_and(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_and(ctx, expr, ptr, src, order, scope, &atomic_opencl_scope);
}

static struct HirValue codegen_builtin_opencl_atomic_fetch_max(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_max(ctx, expr, ptr, src, order, scope, &atomic_opencl_scope);
}

static struct HirValue codegen_builtin_opencl_atomic_fetch_min(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_min(ctx, expr, ptr, src, order, scope, &atomic_opencl_scope);
}

static struct HirValue codegen_builtin_opencl_atomic_fetch_or(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_or(ctx, expr, ptr, src, order, scope, &atomic_opencl_scope);
}

static struct HirValue codegen_builtin_opencl_atomic_fetch_sub(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_offset(ctx, expr->type->base, arg2);

    return codegen_atomic_fetch_sub(ctx, expr, ptr, src, order, scope, &atomic_opencl_scope);
}

static struct HirValue codegen_builtin_opencl_atomic_fetch_xor(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg3);
    struct HirValue scope = codegen_expr(ctx, arg4);
    struct HirValue src = codegen_atomic_alloca(ctx, arg2);

    return codegen_atomic_fetch_xor(ctx, expr, ptr, src, order, scope, &atomic_opencl_scope);
}

static struct HirType *codegen_sync_type(struct codegen *ctx, struct Type *type)
{
    struct HirType *conv = codegen_type(ctx, type);
    u64 size = type_sizeof(ctx->ast, type) * 8;

    if (hir_type_is_integer(conv) && conv->size == size)
        return conv;

    return hir_type_integer(ctx->module, size, conv->alignment, false, false);
}

static struct HirValue codegen_sync_pointer(struct codegen *ctx, struct Expr *expr, struct HirType *integer)
{
    struct HirValue ptr = codegen_expr(ctx, expr);
    struct HirType *pointer = hir_type_pointer(ctx->module, integer);
    return hir_emit_bitcast(&ctx->builder, ptr, pointer);
}

static struct HirValue codegen_sync_value(struct codegen *ctx, struct Expr *expr, struct HirType *integer)
{
    struct HirValue value = codegen_expr(ctx, expr);
    if (hir_type_is_bool(value.type))
        return hir_emit_bool_to_int(&ctx->builder, value, integer);

    if (hir_type_is_pointer(value.type))
        return hir_emit_ptr_to_int(&ctx->builder, value, integer);

    return hir_emit_integral(&ctx->builder, value, integer);
}

static struct HirValue codegen_sync_result(struct codegen *ctx, struct HirValue value, struct Type *type)
{
    struct HirType *conv = codegen_type(ctx, type);
    if (hir_type_is_bool(conv))
        return hir_emit_int_to_bool(&ctx->builder, value);

    if (hir_type_is_pointer(conv))
        return hir_emit_int_to_ptr(&ctx->builder, value, conv);

    return hir_emit_integral(&ctx->builder, value, conv);
}

static struct HirValue codegen_builtin_sync_add_and_fetch(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *integer = codegen_sync_type(ctx, expr->type->base);
    struct HirValue ptr = codegen_sync_pointer(ctx, arg1, integer);
    struct HirValue value = codegen_sync_value(ctx, arg2, integer);

    value = hir_emit_atomic_add_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
    return codegen_sync_result(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_sync_and_and_fetch(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *integer = codegen_sync_type(ctx, expr->type->base);
    struct HirValue ptr = codegen_sync_pointer(ctx, arg1, integer);
    struct HirValue value = codegen_sync_value(ctx, arg2, integer);

    value = hir_emit_atomic_and_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
    return codegen_sync_result(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_sync_bool_compare_and_swap(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirType *integer = codegen_sync_type(ctx, arg2->type->base);
    struct HirValue ptr = codegen_sync_pointer(ctx, arg1, integer);
    struct HirValue expected = codegen_sync_value(ctx, arg2, integer);
    struct HirValue desired = codegen_sync_value(ctx, arg3, integer);

    struct HirValue success;
    hir_emit_atomic_cmpxchg(&ctx->builder, ptr, expected, desired, MIR_ATOMIC_SEQ_CST, MIR_ATOMIC_SEQ_CST, &success);

    return success;
}

static struct HirValue codegen_builtin_sync_fetch_and_add(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *integer = codegen_sync_type(ctx, expr->type->base);
    struct HirValue ptr = codegen_sync_pointer(ctx, arg1, integer);
    struct HirValue value = codegen_sync_value(ctx, arg2, integer);

    value = hir_emit_atomic_fetch_add(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
    return codegen_sync_result(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_sync_fetch_and_and(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *integer = codegen_sync_type(ctx, expr->type->base);
    struct HirValue ptr = codegen_sync_pointer(ctx, arg1, integer);
    struct HirValue value = codegen_sync_value(ctx, arg2, integer);

    value = hir_emit_atomic_fetch_and(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
    return codegen_sync_result(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_sync_fetch_and_max(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *integer = codegen_sync_type(ctx, expr->type->base);
    struct HirValue ptr = codegen_sync_pointer(ctx, arg1, integer);
    struct HirValue value = codegen_sync_value(ctx, arg2, integer);

    value = hir_emit_atomic_fetch_max(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
    return codegen_sync_result(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_sync_fetch_and_min(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *integer = codegen_sync_type(ctx, expr->type->base);
    struct HirValue ptr = codegen_sync_pointer(ctx, arg1, integer);
    struct HirValue value = codegen_sync_value(ctx, arg2, integer);

    value = hir_emit_atomic_fetch_min(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
    return codegen_sync_result(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_sync_fetch_and_nand(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *integer = codegen_sync_type(ctx, expr->type->base);
    struct HirValue ptr = codegen_sync_pointer(ctx, arg1, integer);
    struct HirValue value = codegen_sync_value(ctx, arg2, integer);

    value = hir_emit_atomic_fetch_nand(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
    return codegen_sync_result(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_sync_fetch_and_or(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *integer = codegen_sync_type(ctx, expr->type->base);
    struct HirValue ptr = codegen_sync_pointer(ctx, arg1, integer);
    struct HirValue value = codegen_sync_value(ctx, arg2, integer);

    value = hir_emit_atomic_fetch_or(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
    return codegen_sync_result(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_sync_fetch_and_sub(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *integer = codegen_sync_type(ctx, expr->type->base);
    struct HirValue ptr = codegen_sync_pointer(ctx, arg1, integer);
    struct HirValue value = codegen_sync_value(ctx, arg2, integer);

    value = hir_emit_atomic_fetch_sub(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
    return codegen_sync_result(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_sync_fetch_and_xor(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *integer = codegen_sync_type(ctx, expr->type->base);
    struct HirValue ptr = codegen_sync_pointer(ctx, arg1, integer);
    struct HirValue value = codegen_sync_value(ctx, arg2, integer);

    value = hir_emit_atomic_fetch_xor(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
    return codegen_sync_result(ctx, value, expr->type->base);
}

static void codegen_builtin_sync_lock_release(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    struct QualType *pointee = GetPointeeType(arg1->type->base);

    struct HirType *integer = codegen_sync_type(ctx, pointee->base);
    struct HirValue ptr = codegen_sync_pointer(ctx, arg1, integer);
    struct HirValue zero = hir_emit_zero(ctx->module, integer);

    struct MirInst *inst = hir_emit_store(&ctx->builder, ptr, zero);
    hir_set_ordering(inst, MIR_ATOMIC_RELEASE);
}

static struct HirValue codegen_builtin_sync_lock_test_and_set(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *integer = codegen_sync_type(ctx, expr->type->base);
    struct HirValue ptr = codegen_sync_pointer(ctx, arg1, integer);
    struct HirValue value = codegen_sync_value(ctx, arg2, integer);

    value = hir_emit_atomic_xchg(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
    return codegen_sync_result(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_sync_nand_and_fetch(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *integer = codegen_sync_type(ctx, expr->type->base);
    struct HirValue ptr = codegen_sync_pointer(ctx, arg1, integer);
    struct HirValue value = codegen_sync_value(ctx, arg2, integer);

    value = hir_emit_atomic_nand_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
    return codegen_sync_result(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_sync_or_and_fetch(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *integer = codegen_sync_type(ctx, expr->type->base);
    struct HirValue ptr = codegen_sync_pointer(ctx, arg1, integer);
    struct HirValue value = codegen_sync_value(ctx, arg2, integer);

    value = hir_emit_atomic_or_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
    return codegen_sync_result(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_sync_sub_and_fetch(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *integer = codegen_sync_type(ctx, expr->type->base);
    struct HirValue ptr = codegen_sync_pointer(ctx, arg1, integer);
    struct HirValue value = codegen_sync_value(ctx, arg2, integer);

    value = hir_emit_atomic_sub_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
    return codegen_sync_result(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_sync_val_compare_and_swap(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirType *integer = codegen_sync_type(ctx, expr->type->base);
    struct HirValue ptr = codegen_sync_pointer(ctx, arg1, integer);
    struct HirValue expected = codegen_sync_value(ctx, arg2, integer);
    struct HirValue desired = codegen_sync_value(ctx, arg3, integer);

    struct HirValue success;
    struct HirValue old = hir_emit_atomic_cmpxchg(&ctx->builder, ptr, expected, desired, MIR_ATOMIC_SEQ_CST,
                                                  MIR_ATOMIC_SEQ_CST, &success);

    return codegen_sync_result(ctx, old, expr->type->base);
}

static struct HirValue codegen_builtin_sync_xor_and_fetch(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirType *integer = codegen_sync_type(ctx, expr->type->base);
    struct HirValue ptr = codegen_sync_pointer(ctx, arg1, integer);
    struct HirValue value = codegen_sync_value(ctx, arg2, integer);

    value = hir_emit_atomic_xor_fetch(&ctx->builder, ptr, value, MIR_ATOMIC_SEQ_CST);
    return codegen_sync_result(ctx, value, expr->type->base);
}

static void codegen_scoped_atomic_fence(struct codegen *ctx, struct HirValue scope, enum MirAtomicOrdering ordering,
                                        struct MirBlock *next)
{
    constexpr unsigned scopes[] = {
        0, // __MEMORY_SCOPE_SYSTEM
        1, // __MEMORY_SCOPE_DEVICE
        2, // __MEMORY_SCOPE_WRKGRP
        5, // __MEMORY_SCOPE_CLUSTR
        3, // __MEMORY_SCOPE_WVFRNT
        4, // __MEMORY_SCOPE_SINGLE
    };

    u64 value;
    if (codegen_constant_integer(scope, &value)) {
        hir_emit_fence(&ctx->builder, ordering);
        hir_emit_br(&ctx->builder, next);
        return;
    }

    struct MirInst *inst = hir_emit_switch(&ctx->builder, scope, next);
    auto sw_inst = container_of(inst, struct SwitchInst, inst);

    for (size_t i = 0; i < ARRAY_SIZE(scopes); i++) {
        struct MirBlock *block = hir_block_new(&ctx->builder);
        hir_switch_add_case(&ctx->builder, sw_inst, u64_to_mpi(scopes[i]), block);

        hir_builder_append(&ctx->builder, block);
        hir_emit_fence(&ctx->builder, ordering);
        hir_emit_br(&ctx->builder, next);
    }
}

static struct HirValue codegen_builtin_scoped_atomic_thread_fence(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirValue order = codegen_expr(ctx, arg1);
    struct HirValue scope = codegen_expr(ctx, arg2);

    u64 value;
    if (codegen_constant_integer(order, &value)) {
        constexpr enum MirAtomicOrdering orderings[] = {
            MIR_ATOMIC_RELAXED, MIR_ATOMIC_ACQUIRE, MIR_ATOMIC_ACQUIRE,
            MIR_ATOMIC_RELEASE, MIR_ATOMIC_ACQ_REL, MIR_ATOMIC_SEQ_CST,
        };

        if (value >= ARRAY_SIZE(orderings))
            return (struct HirValue){};

        if (orderings[value] == MIR_ATOMIC_RELAXED)
            return (struct HirValue){};

        enum MirAtomicOrdering ordering = orderings[value];
        if (codegen_constant_integer(scope, &value)) {
            hir_emit_fence(&ctx->builder, ordering);
            return (struct HirValue){};
        }

        struct MirBlock *bb_next = hir_block_new(&ctx->builder);
        codegen_scoped_atomic_fence(ctx, scope, ordering, bb_next);
        hir_builder_append(&ctx->builder, bb_next);
        return (struct HirValue){};
    }

    struct MirBlock *bb_acquire = hir_block_new(&ctx->builder);
    struct MirBlock *bb_release = hir_block_new(&ctx->builder);
    struct MirBlock *bb_acq_rel = hir_block_new(&ctx->builder);
    struct MirBlock *bb_seq_cst = hir_block_new(&ctx->builder);
    struct MirBlock *bb_cont = hir_block_new(&ctx->builder);

    struct MirInst *inst = hir_emit_switch(&ctx->builder, order, bb_cont);
    auto sw_inst = container_of(inst, struct SwitchInst, inst);

    hir_switch_add_case(&ctx->builder, sw_inst, u64_to_mpi(1), bb_acquire);
    hir_switch_add_case(&ctx->builder, sw_inst, u64_to_mpi(2), bb_acquire);
    hir_switch_add_case(&ctx->builder, sw_inst, u64_to_mpi(3), bb_release);
    hir_switch_add_case(&ctx->builder, sw_inst, u64_to_mpi(4), bb_acq_rel);
    hir_switch_add_case(&ctx->builder, sw_inst, u64_to_mpi(5), bb_seq_cst);

    hir_builder_append(&ctx->builder, bb_acquire);
    codegen_scoped_atomic_fence(ctx, scope, MIR_ATOMIC_ACQUIRE, bb_cont);

    hir_builder_append(&ctx->builder, bb_release);
    codegen_scoped_atomic_fence(ctx, scope, MIR_ATOMIC_RELEASE, bb_cont);

    hir_builder_append(&ctx->builder, bb_acq_rel);
    codegen_scoped_atomic_fence(ctx, scope, MIR_ATOMIC_ACQ_REL, bb_cont);

    hir_builder_append(&ctx->builder, bb_seq_cst);
    codegen_scoped_atomic_fence(ctx, scope, MIR_ATOMIC_SEQ_CST, bb_cont);

    hir_builder_append(&ctx->builder, bb_cont);
    return (struct HirValue){};
}

static struct HirValue codegen_builtin_count_signbit(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    struct HirValue result = hir_emit_clrsb(&ctx->builder, value);
    return codegen_cast(ctx, result, expr->type->base);
}

static struct HirValue codegen_builtin_count_zero(struct codegen *ctx, struct CallExpr *expr, bool leading)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg1);

    if (list_is_singular(&expr->args)) {
        bool is_zero_poison = target_x86_64(ctx->target);
        struct HirValue result = leading ? hir_emit_clz(&ctx->builder, value, is_zero_poison)
                                         : hir_emit_ctz(&ctx->builder, value, is_zero_poison);
        return codegen_cast(ctx, result, expr->type->base);
    }

    auto arg2 = list_next_entry(arg1, node);
    if (mir_value_is_zero(value.real)) {
        struct HirValue fallback = codegen_expr(ctx, arg2);
        return codegen_cast(ctx, fallback, expr->type->base);
    }

    struct HirValue result =
        leading ? hir_emit_clz(&ctx->builder, value, true) : hir_emit_ctz(&ctx->builder, value, true);
    result = hir_emit_integral(&ctx->builder, result, hir_type_i32());

    struct HirValue zero = codegen_zero(ctx, arg1->type->base);
    struct HirValue is_zero = hir_emit_eq(&ctx->builder, value, zero);
    struct HirValue fallback = codegen_expr(ctx, arg2);

    result = hir_emit_select(&ctx->builder, is_zero, fallback, result);
    return codegen_cast(ctx, result, expr->type->base);
}

static struct HirValue codegen_builtin_elementwise_abs(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);

    struct Type *scalar = GetScalarType(arg->type->base);
    if (IsFloatingType(scalar))
        return hir_emit_fabs(&ctx->builder, value);

    return hir_emit_abs(&ctx->builder, value, false);
}

static struct HirValue codegen_builtin_elementwise_funnel_shift(struct codegen *ctx, struct CallExpr *expr, bool left)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue lhs = codegen_expr(ctx, arg1);
    struct HirValue rhs = codegen_expr(ctx, arg2);
    struct HirValue amount = codegen_expr(ctx, arg3);

    if (left)
        return hir_emit_fshl(&ctx->builder, lhs, rhs, amount);

    return hir_emit_fshr(&ctx->builder, lhs, rhs, amount);
}

static struct HirValue codegen_builtin_elementwise_count_zero(struct codegen *ctx, struct CallExpr *expr, bool leading)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg1);

    if (list_is_singular(&expr->args))
        return leading ? hir_emit_clz(&ctx->builder, value, true) : hir_emit_ctz(&ctx->builder, value, true);

    auto arg2 = list_next_entry(arg1, node);
    if (mir_value_is_zero(value.real))
        return codegen_expr(ctx, arg2);

    struct HirValue result =
        leading ? hir_emit_clz(&ctx->builder, value, true) : hir_emit_ctz(&ctx->builder, value, true);

    struct Type *canon = type_canonical(arg1->type->base);
    if (IsVectorType(canon)) {
        auto vector = container_of(canon, struct VectorType, type);
        struct HirType *type = hir_type_vector(ctx->module, hir_type_bool(), vector->count);

        struct HirValue zero = codegen_zero(ctx, arg1->type->base);
        struct HirValue is_zero = hir_emit_vec_eq(&ctx->builder, value, zero, type);

        struct HirValue fallback = codegen_expr(ctx, arg2);
        return hir_emit_vec_ternary(&ctx->builder, is_zero, fallback, result);
    }

    struct HirValue zero = codegen_zero(ctx, arg1->type->base);
    struct HirValue is_zero = hir_emit_eq(&ctx->builder, value, zero);

    struct HirValue fallback = codegen_expr(ctx, arg2);
    return hir_emit_select(&ctx->builder, is_zero, fallback, result);
}

static struct HirValue codegen_builtin_constant_p(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct ExprConstant *constant = expr_evaluate(ctx->ast, &expr->expr);
    if (!IsZeroConstant(constant))
        return codegen_iconst(ctx, expr->type->base, u64_to_mpi(1));

    if (expr_has_side_effects(ctx->ast, arg))
        return codegen_iconst(ctx, expr->type->base, u64_to_mpi(0));

    struct Type *canon = type_canonical(arg->type->base);
    if (!IsArithmeticType(canon) || IsComplexIntegerType(canon))
        return codegen_iconst(ctx, expr->type->base, u64_to_mpi(0));

    struct HirValue value = codegen_expr(ctx, arg);
    struct HirValue result = hir_emit_is_constant(&ctx->builder, value);
    return hir_emit_bool_to_int(&ctx->builder, result, codegen_type(ctx, expr->type->base));
}

static struct HirValue codegen_builtin_cos(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    return hir_emit_cos(&ctx->builder, value);
}

static struct HirValue codegen_builtin_cosh(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    return hir_emit_cosh(&ctx->builder, value);
}

static struct HirValue codegen_builtin_exp(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    return hir_emit_exp(&ctx->builder, value);
}

static struct HirValue codegen_builtin_exp10(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    return hir_emit_exp10(&ctx->builder, value);
}

static struct HirValue codegen_builtin_exp2(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    return hir_emit_exp2(&ctx->builder, value);
}

static struct HirValue codegen_builtin_fma(struct codegen *ctx, struct CallExpr *expr, bool always_const)
{
    if (ctx->ast->driver->math_errno && !always_const)
        return codegen_call(ctx, expr);

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue val = codegen_expr(ctx, arg1);
    struct HirValue mul = codegen_expr(ctx, arg2);
    struct HirValue add = codegen_expr(ctx, arg3);

    return hir_emit_fma(&ctx->builder, val, mul, add);
}

static struct HirValue codegen_builtin_fmod(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    struct HirValue lhs = codegen_expr(ctx, arg1);
    struct HirValue rhs = codegen_expr(ctx, arg2);
    return hir_emit_fmod(&ctx->builder, lhs, rhs);
}

static struct HirValue codegen_builtin_fpclassify(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);
    auto arg5 = list_next_entry(arg4, node);
    auto arg6 = list_next_entry(arg5, node);

    struct MirBlock *bb_result = hir_block_new(&ctx->builder);
    struct MirBlock *bb_nan = hir_block_new(&ctx->builder);
    struct MirBlock *bb_inf = hir_block_new(&ctx->builder);
    struct MirBlock *bb_finite = hir_block_new(&ctx->builder);

    struct HirValue value = codegen_expr(ctx, arg6);
    struct HirValue zero = codegen_zero(ctx, arg6->type->base);
    struct HirValue is_zero = hir_emit_eq(&ctx->builder, value, zero);
    struct HirValue zero_result = codegen_expr(ctx, arg5);
    struct MirBlock *zero_pred = ctx->builder.builder.current;
    hir_emit_brif(&ctx->builder, is_zero, bb_result, bb_nan);

    hir_builder_append(&ctx->builder, bb_nan);
    struct HirValue is_nan = hir_emit_uno(&ctx->builder, value, value);
    struct HirValue nan_result = codegen_expr(ctx, arg1);
    struct MirBlock *nan_pred = ctx->builder.builder.current;
    hir_emit_brif(&ctx->builder, is_nan, bb_result, bb_inf);

    hir_builder_append(&ctx->builder, bb_inf);
    struct HirValue magnitude = hir_emit_fabs(&ctx->builder, value);
    struct mpf_type semantics = type_float_semantics(ctx->ast, arg6->type->base);
    struct HirValue infinity = codegen_fconst(ctx, arg6->type->base, mpf_inf(false, semantics));
    struct HirValue is_inf = hir_emit_eq(&ctx->builder, magnitude, infinity);
    struct HirValue inf_result = codegen_expr(ctx, arg2);
    struct MirBlock *inf_pred = ctx->builder.builder.current;
    hir_emit_brif(&ctx->builder, is_inf, bb_result, bb_finite);

    hir_builder_append(&ctx->builder, bb_finite);
    struct HirValue minimum = codegen_fconst(ctx, arg6->type->base, mpf_min_normal(semantics));
    struct HirValue is_normal = hir_emit_uge(&ctx->builder, magnitude, minimum);
    struct HirValue normal_result = codegen_expr(ctx, arg3);
    struct HirValue subnormal_result = codegen_expr(ctx, arg4);
    struct HirValue finite_result = hir_emit_select(&ctx->builder, is_normal, normal_result, subnormal_result);
    struct MirBlock *finite_pred = ctx->builder.builder.current;
    hir_emit_br(&ctx->builder, bb_result);

    hir_builder_append(&ctx->builder, bb_result);
    struct HirValue result = hir_emit_phi(&ctx->builder, codegen_type(ctx, expr->type->base));
    hir_phi_add_incoming(&ctx->builder, result, zero_pred, zero_result);
    hir_phi_add_incoming(&ctx->builder, result, nan_pred, nan_result);
    hir_phi_add_incoming(&ctx->builder, result, inf_pred, inf_result);
    hir_phi_add_incoming(&ctx->builder, result, finite_pred, finite_result);

    return result;
}

static struct HirValue codegen_builtin_is_aligned(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirValue value = codegen_expr(ctx, arg1);
    struct HirValue alignment = codegen_expr(ctx, arg2);

    struct HirValue mask;
    if (hir_type_is_pointer(value.type)) {
        alignment = hir_emit_integral(&ctx->builder, alignment, hir_type_u64());
        mask = hir_emit_sub(&ctx->builder, alignment, hir_emit_integer(ctx->module, hir_type_u64(), u64_to_mpi(1)));
        value = hir_emit_ptr_to_int(&ctx->builder, value, hir_type_u64());
    } else {
        auto integer = container_of(value.type, struct HirIntegerType, type);
        struct HirType *type =
            hir_type_integer(ctx->module, value.type->size, value.type->alignment, integer->IsBitInt, false);

        alignment = hir_emit_integral(&ctx->builder, alignment, type);
        mask = hir_emit_sub(&ctx->builder, alignment, hir_emit_integer(ctx->module, type, u64_to_mpi(1)));
        value = hir_emit_integral(&ctx->builder, value, type);
    }

    struct HirValue result = hir_emit_and(&ctx->builder, value, mask);
    return hir_emit_eq(&ctx->builder, result, hir_emit_zero(ctx->module, result.type));
}

static struct HirValue codegen_builtin_isfpclass(struct codegen *ctx, struct CallExpr *expr, u32 mask)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    struct HirValue result = hir_emit_is_fp_class(&ctx->builder, value, mask);
    return hir_emit_bool_to_int(&ctx->builder, result, codegen_type(ctx, expr->type->base));
}

static enum BuiltinFunctionClass codegen_builtin_function(struct CallExpr *expr)
{
    struct Expr *callee = expr->callee;
    if (callee->kind != DeclRefExpr)
        return BI_NONE;

    auto ref = container_of(callee, struct DeclRefExpr, expr);
    if (ref->decl->kind != FunctionDecl)
        return BI_NONE;

    auto decl = container_of(ref->decl, struct FunctionDecl, decl);
    struct Attr *attr = attrs_lookup(&decl->attrs, BuiltinAttr);
    if (!attr)
        return BI_NONE;

    return container_of(attr, struct BuiltinAttr, attr)->builtin;
}

static struct HirValue codegen_builtin_float_compare(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirValue lhs = codegen_expr(ctx, arg1);
    struct HirValue rhs = codegen_expr(ctx, arg2);

    struct HirValue cmp;
    switch (codegen_builtin_function(expr)) {
    case BI__builtin_isgreater:
        cmp = hir_emit_gt(&ctx->builder, lhs, rhs);
        break;
    case BI__builtin_isgreaterequal:
        cmp = hir_emit_ge(&ctx->builder, lhs, rhs);
        break;
    case BI__builtin_isless:
        cmp = hir_emit_lt(&ctx->builder, lhs, rhs);
        break;
    case BI__builtin_islessequal:
        cmp = hir_emit_le(&ctx->builder, lhs, rhs);
        break;
    case BI__builtin_islessgreater:
        cmp = hir_emit_one(&ctx->builder, lhs, rhs);
        break;
    case BI__builtin_isunordered:
        cmp = hir_emit_uno(&ctx->builder, lhs, rhs);
        break;
    default:
        unreachable();
    }

    return hir_emit_bool_to_int(&ctx->builder, cmp, codegen_type(ctx, expr->type->base));
}

static struct HirValue codegen_builtin_isinf_sign(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    struct HirValue magnitude = hir_emit_fabs(&ctx->builder, value);
    struct mpf_type semantics = type_float_semantics(ctx->ast, arg->type->base);
    struct HirValue infinity = codegen_fconst(ctx, arg->type->base, mpf_inf(false, semantics));
    struct HirValue is_infinity = hir_emit_eq(&ctx->builder, magnitude, infinity);

    struct HirType *type = hir_type_integer(ctx->module, value.type->size, value.type->alignment, false, true);
    struct HirValue cast = hir_emit_bitcast(&ctx->builder, value, type);
    struct HirValue is_negative = hir_emit_lt(&ctx->builder, cast, hir_emit_zero(ctx->module, type));

    struct HirValue zero = codegen_zero(ctx, expr->type->base);
    struct HirValue negative_one = codegen_iconst(ctx, expr->type->base, u64_to_mpi(-1));
    struct HirValue positive_one = codegen_iconst(ctx, expr->type->base, u64_to_mpi(1));
    struct HirValue sign = hir_emit_select(&ctx->builder, is_negative, negative_one, positive_one);
    return hir_emit_select(&ctx->builder, is_infinity, sign, zero);
}

static struct HirValue codegen_builtin_ldexp(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    struct HirValue value = codegen_expr(ctx, arg1);
    struct HirValue exp = codegen_expr(ctx, arg2);
    return hir_emit_ldexp(&ctx->builder, value, exp);
}

static struct HirValue codegen_builtin_llrint(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    return hir_emit_llrint(&ctx->builder, value, codegen_type(ctx, expr->type->base));
}

static struct HirValue codegen_builtin_llround(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    return hir_emit_llround(&ctx->builder, value, codegen_type(ctx, expr->type->base));
}

static struct HirValue codegen_builtin_log(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    return hir_emit_log(&ctx->builder, value);
}

static struct HirValue codegen_builtin_log10(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    return hir_emit_log10(&ctx->builder, value);
}

static struct HirValue codegen_builtin_log2(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    return hir_emit_log2(&ctx->builder, value);
}

static struct HirValue codegen_builtin_lrint(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    return hir_emit_lrint(&ctx->builder, value, codegen_type(ctx, expr->type->base));
}

static struct HirValue codegen_builtin_lround(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    return hir_emit_lround(&ctx->builder, value, codegen_type(ctx, expr->type->base));
}

static bool codegen_builtin_chk(struct codegen *ctx, struct Expr *len, struct Expr *size)
{
    struct ExprConstant *len_value = expr_evaluate(ctx->ast, len);
    if (!IsIntegerConstant(len_value))
        return false;

    struct ExprConstant *size_value = expr_evaluate(ctx->ast, size);
    if (!IsIntegerConstant(size_value))
        return false;

    auto len_ivalue = container_of(len_value, struct IntegerConstant, constant);
    auto size_ivalue = container_of(size_value, struct IntegerConstant, constant);

    u64 len_num = mps_to_u64(len_ivalue->value);
    u64 size_num = mps_to_u64(size_ivalue->value);
    return size_num == u64(-1) || len_num <= size_num;
}

static bool codegen_builtin_memcpy(struct codegen *ctx, struct CallExpr *expr, struct HirValue *result)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue dst = codegen_expr(ctx, arg1);
    struct HirValue src = codegen_expr(ctx, arg2);
    struct HirValue len = codegen_expr(ctx, arg3);
    len = codegen_cast(ctx, len, GetSizeType(ctx->ast)->base);

    *result = dst;
    hir_emit_memcpy(&ctx->builder, dst, src, len);
    return true;
}

static bool codegen_builtin_memcpy_chk(struct codegen *ctx, struct CallExpr *expr, struct HirValue *result)
{
    auto dst = list_first_entry(&expr->args, struct Expr, node);
    auto src = list_next_entry(dst, node);
    auto len = list_next_entry(src, node);
    auto os = list_next_entry(len, node);

    if (!codegen_builtin_chk(ctx, len, os))
        return false;

    return codegen_builtin_memcpy(ctx, expr, result);
}

static struct HirValue codegen_builtin_memcpy_inline(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue dst = codegen_expr(ctx, arg1);
    struct HirValue src = codegen_expr(ctx, arg2);

    struct ExprConstant *constant = expr_evaluate(ctx->ast, arg3);
    auto len = container_of(constant, struct IntegerConstant, constant);

    u64 size = mps_to_u64(len->value);
    hir_emit_memcpy_inline(&ctx->builder, dst, src, size);

    return (struct HirValue){};
}

static struct HirValue codegen_builtin_mempcpy(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue dst = codegen_expr(ctx, arg1);
    struct HirValue src = codegen_expr(ctx, arg2);
    struct HirValue len = codegen_expr(ctx, arg3);
    hir_emit_memcpy(&ctx->builder, dst, src, len);

    struct HirValue addr = hir_emit_bitcast(&ctx->builder, dst, hir_type_pointer(ctx->module, hir_type_u8()));
    struct HirValue end = hir_emit_ptr_stride(&ctx->builder, addr, len);
    return hir_emit_bitcast(&ctx->builder, end, codegen_type(ctx, expr->type->base));
}

static bool codegen_builtin_memmove(struct codegen *ctx, struct CallExpr *expr, struct HirValue *result)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue dst = codegen_expr(ctx, arg1);
    struct HirValue src = codegen_expr(ctx, arg2);
    struct HirValue len = codegen_expr(ctx, arg3);
    len = codegen_cast(ctx, len, GetSizeType(ctx->ast)->base);

    *result = dst;
    hir_emit_memmove(&ctx->builder, dst, src, len);
    return true;
}

static bool codegen_builtin_memmove_chk(struct codegen *ctx, struct CallExpr *expr, struct HirValue *result)
{
    auto dst = list_first_entry(&expr->args, struct Expr, node);
    auto src = list_next_entry(dst, node);
    auto len = list_next_entry(src, node);
    auto os = list_next_entry(len, node);

    if (!codegen_builtin_chk(ctx, len, os))
        return false;

    return codegen_builtin_memmove(ctx, expr, result);
}

static bool codegen_builtin_memset(struct codegen *ctx, struct CallExpr *expr, struct HirValue *result)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue dst = codegen_expr(ctx, arg1);
    struct HirValue src = codegen_expr(ctx, arg2);
    src = codegen_cast(ctx, src, GetUCharType(ctx->ast)->base);

    struct HirValue len = codegen_expr(ctx, arg3);
    len = codegen_cast(ctx, len, GetSizeType(ctx->ast)->base);

    *result = dst;
    hir_emit_memset(&ctx->builder, dst, src, len);
    return true;
}

static bool codegen_builtin_memset_chk(struct codegen *ctx, struct CallExpr *expr, struct HirValue *result)
{
    auto dst = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(dst, node);
    auto len = list_next_entry(value, node);
    auto os = list_next_entry(len, node);

    if (!codegen_builtin_chk(ctx, len, os))
        return false;

    return codegen_builtin_memset(ctx, expr, result);
}

static struct HirValue codegen_builtin_memset_inline(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue dst = codegen_expr(ctx, arg1);
    struct HirValue val = codegen_expr(ctx, arg2);
    val = codegen_cast(ctx, val, GetUCharType(ctx->ast)->base);

    struct ExprConstant *constant = expr_evaluate(ctx->ast, arg3);
    auto len = container_of(constant, struct IntegerConstant, constant);

    u64 size = mps_to_u64(len->value);
    hir_emit_memset_inline(&ctx->builder, dst, val, size);

    return (struct HirValue){};
}

static struct HirValue codegen_builtin_object_size(struct codegen *ctx, struct CallExpr *expr, bool dynamic)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct IntegerConstant *integral = expr_evaluate_integer(ctx->ast, arg2);
    assert(mps_to_s64(integral->value) <= 3);

    u64 size = expr_object_size(ctx->ast, arg1);
    if (size > 0)
        return hir_emit_integer(ctx->module, hir_type_i64(), u64_to_mpi(size));

    if (mps_to_s64(integral->value) == 3)
        return hir_emit_integer(ctx->module, hir_type_i64(), u64_to_mpi(0));

    struct HirValue ptr = codegen_expr(ctx, arg1);
    return hir_emit_object_size(&ctx->builder, ptr, mps_to_s64(integral->value) & 2, dynamic);
}

static struct HirValue codegen_builtin_parity(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    struct HirValue result = hir_emit_parity(&ctx->builder, value);
    return codegen_cast(ctx, result, expr->type->base);
}

static struct HirValue codegen_builtin_popcount(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    struct HirValue result = hir_emit_popcnt(&ctx->builder, value);
    return codegen_cast(ctx, result, expr->type->base);
}

static struct HirValue codegen_builtin_pow(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    struct HirValue lhs = codegen_expr(ctx, arg1);
    struct HirValue rhs = codegen_expr(ctx, arg2);
    return hir_emit_pow(&ctx->builder, lhs, rhs);
}

static struct HirValue codegen_builtin_reduce_assoc_fadd(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);

    struct HirValue value = codegen_expr(ctx, arg1);
    struct HirType *type = codegen_type(ctx, expr->type->base);

    struct HirValue start;
    if (list_is_singular(&expr->args)) {
        struct mpf zero = f64_to_mpf(-0.0, mpf_f64);
        start = hir_emit_float(ctx->module, type, zero);
    } else {
        auto arg2 = list_next_entry(arg1, node);
        start = codegen_expr(ctx, arg2);
    }

    return hir_emit_reduce_fadd_reassoc(&ctx->builder, start, value);
}

static struct HirValue codegen_builtin_signbit(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);

    struct HirType *type = hir_type_integer(ctx->module, value.type->size, value.type->alignment, false, true);
    struct HirValue cast = hir_emit_bitcast(&ctx->builder, value, type);

    struct HirValue zero = hir_emit_zero(ctx->module, type);
    struct HirValue sign = hir_emit_lt(&ctx->builder, cast, zero);
    return hir_emit_bool_to_int(&ctx->builder, sign, codegen_type(ctx, expr->type->base));
}

static struct HirValue codegen_builtin_sin(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    return hir_emit_sin(&ctx->builder, value);
}

static struct HirValue codegen_builtin_sincos(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue value = codegen_expr(ctx, arg1);
    struct HirValue sinp = codegen_expr(ctx, arg2);
    struct HirValue cosp = codegen_expr(ctx, arg3);

    struct HirValue cos;
    struct HirValue sin = hir_emit_sincos(&ctx->builder, value, &cos);

    hir_emit_store(&ctx->builder, sinp, sin);
    hir_emit_store(&ctx->builder, cosp, cos);
    return (struct HirValue){};
}

static struct HirValue codegen_builtin_sincospi(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue value = codegen_expr(ctx, arg1);
    struct HirValue sinp = codegen_expr(ctx, arg2);
    struct HirValue cosp = codegen_expr(ctx, arg3);

    struct HirValue cos;
    struct HirValue sin = hir_emit_sincospi(&ctx->builder, value, &cos);

    hir_emit_store(&ctx->builder, sinp, sin);
    hir_emit_store(&ctx->builder, cosp, cos);
    return (struct HirValue){};
}

static struct HirValue codegen_builtin_sinh(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    return hir_emit_sinh(&ctx->builder, value);
}

static struct HirValue codegen_builtin_sqrt(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    return hir_emit_sqrt(&ctx->builder, value);
}

static struct HirValue codegen_builtin_stdc_bit_ceil(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);

    struct MirBlock *bb_small = ctx->builder.builder.current;
    struct MirBlock *bb_large = hir_block_new(&ctx->builder);
    struct MirBlock *bb_next = hir_block_new(&ctx->builder);

    struct HirValue one = hir_emit_integer(ctx->module, value.type, u64_to_mpi(1));
    hir_emit_brif(&ctx->builder, hir_emit_le(&ctx->builder, value, one), bb_next, bb_large);

    hir_builder_append(&ctx->builder, bb_large);
    struct HirValue count = hir_emit_clz(&ctx->builder, hir_emit_sub(&ctx->builder, value, one), false);
    struct HirValue width = hir_emit_integer(ctx->module, value.type, u64_to_mpi(value.type->size - 1));
    struct HirValue shift = hir_emit_sub(&ctx->builder, width, count);
    struct HirValue two = hir_emit_integer(ctx->module, value.type, u64_to_mpi(2));
    value = hir_emit_shl(&ctx->builder, two, shift);
    hir_emit_br(&ctx->builder, bb_next);

    hir_builder_append(&ctx->builder, bb_next);
    struct HirValue result = hir_emit_phi(&ctx->builder, value.type);
    hir_phi_add_incoming(&ctx->builder, result, bb_small, one);
    hir_phi_add_incoming(&ctx->builder, result, bb_large, value);
    return result;
}

static struct HirValue codegen_builtin_stdc_bit_floor(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    struct HirValue zero = hir_emit_zero(ctx->module, value.type);
    struct HirValue one = hir_emit_integer(ctx->module, value.type, u64_to_mpi(1));
    struct HirValue count = hir_emit_clz(&ctx->builder, value, true);
    struct HirValue width = hir_emit_integer(ctx->module, value.type, u64_to_mpi(value.type->size - 1));
    struct HirValue shift = hir_emit_sub(&ctx->builder, width, count);
    struct HirValue floor = hir_emit_shl(&ctx->builder, one, shift);
    return hir_emit_select(&ctx->builder, hir_emit_eq(&ctx->builder, value, zero), zero, floor);
}

static struct HirValue codegen_builtin_stdc_bit_width(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    struct HirValue width = hir_emit_integer(ctx->module, value.type, u64_to_mpi(value.type->size));
    value = hir_emit_sub(&ctx->builder, width, hir_emit_clz(&ctx->builder, value, false));
    return codegen_cast(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_stdc_count_zeros(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    struct HirValue width = hir_emit_integer(ctx->module, value.type, u64_to_mpi(value.type->size));
    value = hir_emit_sub(&ctx->builder, width, hir_emit_popcnt(&ctx->builder, value));
    return codegen_cast(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_stdc_first_leading_one(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    struct HirValue count = codegen_add_imm(&ctx->builder, hir_emit_clz(&ctx->builder, value, false), 1);
    struct HirValue zero = hir_emit_zero(ctx->module, value.type);
    value = hir_emit_select(&ctx->builder, hir_emit_eq(&ctx->builder, value, zero), zero, count);
    return codegen_cast(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_stdc_first_leading_zero(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    value = hir_emit_not(&ctx->builder, value);
    struct HirValue count = codegen_add_imm(&ctx->builder, hir_emit_clz(&ctx->builder, value, false), 1);
    struct HirValue zero = hir_emit_zero(ctx->module, value.type);
    value = hir_emit_select(&ctx->builder, hir_emit_eq(&ctx->builder, value, zero), zero, count);
    return codegen_cast(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_stdc_first_trailing_one(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    struct HirValue count = codegen_add_imm(&ctx->builder, hir_emit_ctz(&ctx->builder, value, false), 1);
    struct HirValue zero = hir_emit_zero(ctx->module, value.type);
    value = hir_emit_select(&ctx->builder, hir_emit_eq(&ctx->builder, value, zero), zero, count);
    return codegen_cast(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_stdc_first_trailing_zero(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    value = hir_emit_not(&ctx->builder, value);
    struct HirValue count = codegen_add_imm(&ctx->builder, hir_emit_ctz(&ctx->builder, value, false), 1);
    struct HirValue zero = hir_emit_zero(ctx->module, value.type);
    value = hir_emit_select(&ctx->builder, hir_emit_eq(&ctx->builder, value, zero), zero, count);
    return codegen_cast(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_stdc_has_single_bit(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    struct HirValue one = hir_emit_integer(ctx->module, value.type, u64_to_mpi(1));
    value = hir_emit_eq(&ctx->builder, hir_emit_popcnt(&ctx->builder, value), one);
    return codegen_cast(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_stdc_leading_ones(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    value = hir_emit_not(&ctx->builder, value);
    value = hir_emit_clz(&ctx->builder, value, false);
    return codegen_cast(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_stdc_leading_zeros(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    value = hir_emit_clz(&ctx->builder, value, false);
    return codegen_cast(ctx, value, expr->type->base);
}

static bool codegen_builtin_stdc_memreverse8(struct codegen *ctx, struct CallExpr *expr, struct HirValue *result)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct ExprConstant *constant = expr_evaluate(ctx->ast, arg1);
    if (!IsIntegerConstant(constant))
        return false;

    auto integral = container_of(constant, struct IntegerConstant, constant);
    u64 size = mps_to_u64(integral->value);

    if (size <= 1) {
        codegen_ignored_expr(ctx, arg2);
        *result = (struct HirValue){};
        return true;
    }

    if (size != 2 && size != 4 && size != 8)
        return false;

    struct HirValue ptr = codegen_expr(ctx, arg2);
    auto pointer = container_of(ptr.type, struct HirPointerType, type);

    struct HirType *type = hir_type_integer(ctx->module, size * 8, pointer->pointee->alignment, false, false);
    struct HirValue addr = hir_emit_bitcast(&ctx->builder, ptr, hir_type_pointer(ctx->module, type));

    struct HirValue value = hir_emit_load(&ctx->builder, addr);
    value = hir_emit_bswap(&ctx->builder, value);
    hir_emit_store(&ctx->builder, addr, value);

    *result = (struct HirValue){};
    return true;
}

static struct HirValue codegen_builtin_stdc_trailing_ones(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    value = hir_emit_not(&ctx->builder, value);
    value = hir_emit_ctz(&ctx->builder, value, false);
    return codegen_cast(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_stdc_trailing_zeros(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    value = hir_emit_ctz(&ctx->builder, value, false);
    return codegen_cast(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_subc(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue a = codegen_expr(ctx, arg1);
    struct HirValue b = codegen_expr(ctx, arg2);
    struct HirValue c = codegen_expr(ctx, arg3);
    struct HirValue borrowout = codegen_expr(ctx, arg4);

    struct HirValue pair1 = hir_emit_sub_overflow(&ctx->builder, a, b);
    struct HirValue overflow1 = hir_emit_extract_member(&ctx->builder, pair1, 1);
    struct HirValue result1 = hir_emit_extract_member(&ctx->builder, pair1, 0);
    struct HirValue pair2 = hir_emit_sub_overflow(&ctx->builder, result1, c);
    struct HirValue overflow2 = hir_emit_extract_member(&ctx->builder, pair2, 1);
    struct HirValue result2 = hir_emit_extract_member(&ctx->builder, pair2, 0);

    struct HirValue overflow = hir_emit_or(&ctx->builder, overflow1, overflow2);
    overflow = hir_emit_bool_to_int(&ctx->builder, overflow, result1.type);

    hir_emit_store(&ctx->builder, borrowout, overflow);
    return result2;
}

static struct HirValue codegen_builtin_trivially_relocate(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue dst = codegen_expr(ctx, arg1);
    struct HirValue src = codegen_expr(ctx, arg2);
    struct HirValue count = codegen_expr(ctx, arg3);

    struct QualType *pointee = GetPointeeType(expr->type->base);
    u64 size = type_sizeof(ctx->ast, pointee->base);

    struct HirValue stride = hir_emit_integer(ctx->module, count.type, u64_to_mpi(size));
    struct HirValue len = hir_emit_mul(&ctx->builder, count, stride);
    hir_emit_memmove(&ctx->builder, dst, src, len);
    return dst;
}

static struct HirValue codegen_builtin_tan(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    return hir_emit_tan(&ctx->builder, value);
}

static struct HirValue codegen_builtin_tanh(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_expr(ctx, arg);
    return hir_emit_tanh(&ctx->builder, value);
}

static struct HirFunction *codegen_atomic_is_lock_free_function(struct codegen *ctx)
{
    const char *name = "__atomic_is_lock_free";

    struct HirFunction *function = codegen_get_function(ctx, name);
    if (function)
        return function;

    struct HirType *params[] = {
        codegen_type(ctx, GetSizeType(ctx->ast)->base),
        hir_type_pointer(ctx->module, hir_type_void()),
    };

    struct HirType *type = hir_type_function(ctx->module, hir_type_bool(), params, 2, false);
    auto derived = container_of(type, struct HirFunctionType, type);

    function = hir_module_function(ctx->module, derived, name, MIR_LINKAGE_IMPORT, false, false);
    codegen_put_function(ctx, name, function);

    return function;
}

static struct HirValue codegen_builtin_c11_atomic_is_lock_free(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue size = codegen_expr(ctx, arg);

    struct HirValue null = hir_emit_zero(ctx->module, hir_type_pointer(ctx->module, hir_type_void()));
    struct HirValue callee = hir_emit_function(ctx->module, codegen_atomic_is_lock_free_function(ctx));

    bool lvalue[] = {false, false};
    struct HirValue args[] = {size, null};

    return hir_emit_call(&ctx->builder, callee, args, lvalue, 2);
}

static struct HirValue codegen_builtin_c11_atomic_compare_exchange(struct codegen *ctx, struct CallExpr *expr,
                                                                   bool is_weak)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);
    auto arg5 = list_next_entry(arg4, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue order = codegen_expr(ctx, arg4);
    struct HirValue expected = codegen_expr(ctx, arg2);
    struct HirValue desired = codegen_atomic_alloca(ctx, arg3);
    struct HirValue failure = codegen_expr(ctx, arg5);
    struct HirValue weak = hir_emit_bool(ctx->module, is_weak);

    struct QualType *pointee = GetPointeeType(arg1->type->base);
    return codegen_atomic_compare_exchange(ctx, pointee->base, ptr, expected, desired, weak, order, (struct HirValue){},
                                           nullptr, failure);
}

static struct HirValue codegen_builtin_c11_atomic_init(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirValue ptr = codegen_expr(ctx, arg1);
    struct HirValue value = codegen_expr(ctx, arg2);

    struct QualType *pointee = GetPointeeType(arg1->type->base);
    codegen_atomic_init(ctx, pointee->base, ptr, value);
    return (struct HirValue){};
}

static bool codegen_builtin_expr(struct codegen *ctx, struct CallExpr *expr, struct HirValue *result)
{
    enum BuiltinFunctionClass builtin = codegen_builtin_function(expr);
    if (builtin == BI_NONE)
        return false;

    if (builtin != BI__builtin_constant_p) {
        struct ExprConstant *constant = expr_evaluate(ctx->ast, &expr->expr);
        if (IsIntegerConstant(constant) || IsFloatingConstant(constant)) {
            *result = codegen_constant_as(ctx, constant, expr->type->base);
            return true;
        }
    }

    switch (builtin) {
    case BI_NONE:
    case BI__builtin_convertvector:
    case BI__builtin_offsetof:
    case BI__builtin_shufflevector:
    case BI__builtin_va_arg:
    case BIva_copy:
    case BIva_end:
    case BIva_start:
        unreachable();

    case BI__builtin_abs:
    case BI__builtin_labs:
    case BI__builtin_llabs:
    case BIabs:
    case BIlabs:
    case BIllabs: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_abs(&ctx->builder, value, true);
        return true;
    }

    case BI__builtin_acosf:
    case BI__builtin_acos:
    case BI__builtin_acosl:
    case BI__builtin_acosf16:
    case BI__builtin_acosf128:
    case BIacosf:
    case BIacos:
    case BIacosl:
        *result = codegen_builtin_acos(ctx, expr);
        return true;

    case BI__builtin_acoshf:
    case BI__builtin_acosh:
    case BI__builtin_acoshl:
    case BI__builtin_acoshf128:
    case BIacoshf:
    case BIacosh:
    case BIacoshl:
        return false;

    case BI__builtin_addcb:
    case BI__builtin_addcs:
    case BI__builtin_addc:
    case BI__builtin_addcl:
    case BI__builtin_addcll:
        *result = codegen_builtin_addc(ctx, expr);
        return true;

    case BI__builtin_add_overflow:
    case BI__builtin_sadd_overflow:
    case BI__builtin_saddl_overflow:
    case BI__builtin_saddll_overflow:
    case BI__builtin_uadd_overflow:
    case BI__builtin_uaddl_overflow:
    case BI__builtin_uaddll_overflow:
    case BI__builtin_mul_overflow:
    case BI__builtin_smul_overflow:
    case BI__builtin_smull_overflow:
    case BI__builtin_smulll_overflow:
    case BI__builtin_umul_overflow:
    case BI__builtin_umull_overflow:
    case BI__builtin_umulll_overflow:
    case BI__builtin_ssub_overflow:
    case BI__builtin_ssubl_overflow:
    case BI__builtin_ssubll_overflow:
    case BI__builtin_sub_overflow:
    case BI__builtin_usub_overflow:
    case BI__builtin_usubl_overflow:
    case BI__builtin_usubll_overflow:
        *result = codegen_builtin_overflow(ctx, expr, builtin);
        return true;

    case BI__builtin_addressof: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        *result = codegen_lvalue(ctx, arg).addr;
        return true;
    }

    case BI__builtin_align_down:
        *result = codegen_builtin_align_down(ctx, expr);
        return true;

    case BI__builtin_align_up:
        *result = codegen_builtin_align_up(ctx, expr);
        return true;

    case BI__builtin_alloca:
    case BI__builtin_alloca_uninitialized:
        *result = codegen_builtin_alloca(ctx, expr);
        return true;

    case BI__builtin_alloca_with_align:
    case BI__builtin_alloca_with_align_uninitialized:
        *result = codegen_builtin_alloca_with_align(ctx, expr);
        return true;

    case BI__arithmetic_fence:
    case BI__builtin_launder: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        *result = codegen_expr(ctx, arg);
        return true;
    }

    case BI__builtin_asinf:
    case BI__builtin_asin:
    case BI__builtin_asinl:
    case BI__builtin_asinf16:
    case BI__builtin_asinf128:
    case BIasinf:
    case BIasin:
    case BIasinl:
        *result = codegen_builtin_asin(ctx, expr);
        return true;

    case BI__builtin_asinhf:
    case BI__builtin_asinh:
    case BI__builtin_asinhl:
    case BI__builtin_asinhf128:
    case BIasinhf:
    case BIasinh:
    case BIasinhl:
        return false;

    case BI__builtin_assume: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr_to_bool(ctx, arg);
        hir_emit_assume(&ctx->builder, value);
        *result = (struct HirValue){};
        return true;
    }

    case BI__builtin_assume_aligned:
        *result = codegen_builtin_assume_aligned(ctx, expr);
        return true;

    case BI__builtin_assume_separate_storage:
        *result = codegen_builtin_assume_separate_storage(ctx, expr);
        return true;

    case BI__builtin_atanf:
    case BI__builtin_atan:
    case BI__builtin_atanl:
    case BI__builtin_atanf16:
    case BI__builtin_atanf128:
    case BIatanf:
    case BIatan:
    case BIatanl:
        *result = codegen_builtin_atan(ctx, expr);
        return true;

    case BI__builtin_atan2f:
    case BI__builtin_atan2:
    case BI__builtin_atan2l:
    case BI__builtin_atan2f16:
    case BI__builtin_atan2f128:
    case BIatan2f:
    case BIatan2:
    case BIatan2l:
        *result = codegen_builtin_atan2(ctx, expr);
        return true;

    case BI__builtin_atanhf:
    case BI__builtin_atanh:
    case BI__builtin_atanhl:
    case BI__builtin_atanhf128:
    case BIatanhf:
    case BIatanh:
    case BIatanhl:
        return false;

    case BI__atomic_add_fetch:
        *result = codegen_builtin_atomic_add_fetch(ctx, expr);
        return true;

    case BI__scoped_atomic_add_fetch:
        *result = codegen_builtin_scoped_atomic_add_fetch(ctx, expr);
        return true;

    case BI__atomic_and_fetch:
        *result = codegen_builtin_atomic_and_fetch(ctx, expr);
        return true;

    case BI__scoped_atomic_and_fetch:
        *result = codegen_builtin_scoped_atomic_and_fetch(ctx, expr);
        return true;

    case BI__atomic_clear:
        *result = codegen_builtin_atomic_clear(ctx, expr);
        return true;

    case BI__atomic_compare_exchange:
        *result = codegen_builtin_atomic_compare_exchange(ctx, expr);
        return true;

    case BI__scoped_atomic_compare_exchange:
        *result = codegen_builtin_scoped_atomic_compare_exchange(ctx, expr);
        return true;

    case BI__atomic_compare_exchange_n:
        *result = codegen_builtin_atomic_compare_exchange_n(ctx, expr);
        return true;

    case BI__scoped_atomic_compare_exchange_n:
        *result = codegen_builtin_scoped_atomic_compare_exchange_n(ctx, expr);
        return true;

    case BI__atomic_exchange:
        *result = codegen_builtin_atomic_exchange(ctx, expr);
        return true;

    case BI__scoped_atomic_exchange:
        *result = codegen_builtin_scoped_atomic_exchange(ctx, expr);
        return true;

    case BI__atomic_exchange_n:
    case BI__c11_atomic_exchange:
        *result = codegen_builtin_atomic_exchange_n(ctx, expr);
        return true;

    case BI__scoped_atomic_exchange_n:
        *result = codegen_builtin_scoped_atomic_exchange_n(ctx, expr);
        return true;

    case BI__atomic_fetch_add:
        *result = codegen_builtin_atomic_fetch_add(ctx, expr, false);
        return true;

    case BI__scoped_atomic_fetch_add:
        *result = codegen_builtin_scoped_atomic_fetch_add(ctx, expr);
        return true;

    case BI__atomic_fetch_and:
    case BI__c11_atomic_fetch_and:
        *result = codegen_builtin_atomic_fetch_and(ctx, expr);
        return true;

    case BI__scoped_atomic_fetch_and:
        *result = codegen_builtin_scoped_atomic_fetch_and(ctx, expr);
        return true;

    case BI__atomic_fetch_fmaximum:
        *result = codegen_builtin_atomic_fetch_fmaximum(ctx, expr);
        return true;

    case BI__scoped_atomic_fetch_fmaximum:
        *result = codegen_builtin_scoped_atomic_fetch_fmaximum(ctx, expr);
        return true;

    case BI__atomic_fetch_fmaximum_num:
        *result = codegen_builtin_atomic_fetch_fmaximum_num(ctx, expr);
        return true;

    case BI__scoped_atomic_fetch_fmaximum_num:
        *result = codegen_builtin_scoped_atomic_fetch_fmaximum_num(ctx, expr);
        return true;

    case BI__atomic_fetch_fminimum:
        *result = codegen_builtin_atomic_fetch_fminimum(ctx, expr);
        return true;

    case BI__scoped_atomic_fetch_fminimum:
        *result = codegen_builtin_scoped_atomic_fetch_fminimum(ctx, expr);
        return true;

    case BI__atomic_fetch_fminimum_num:
        *result = codegen_builtin_atomic_fetch_fminimum_num(ctx, expr);
        return true;

    case BI__scoped_atomic_fetch_fminimum_num:
        *result = codegen_builtin_scoped_atomic_fetch_fminimum_num(ctx, expr);
        return true;

    case BI__atomic_fetch_max:
    case BI__c11_atomic_fetch_max:
        *result = codegen_builtin_atomic_fetch_max(ctx, expr);
        return true;

    case BI__scoped_atomic_fetch_max:
        *result = codegen_builtin_scoped_atomic_fetch_max(ctx, expr);
        return true;

    case BI__atomic_fetch_min:
    case BI__c11_atomic_fetch_min:
        *result = codegen_builtin_atomic_fetch_min(ctx, expr);
        return true;

    case BI__scoped_atomic_fetch_min:
        *result = codegen_builtin_scoped_atomic_fetch_min(ctx, expr);
        return true;

    case BI__atomic_fetch_nand:
    case BI__c11_atomic_fetch_nand:
        *result = codegen_builtin_atomic_fetch_nand(ctx, expr);
        return true;

    case BI__scoped_atomic_fetch_nand:
        *result = codegen_builtin_scoped_atomic_fetch_nand(ctx, expr);
        return true;

    case BI__atomic_fetch_or:
    case BI__c11_atomic_fetch_or:
        *result = codegen_builtin_atomic_fetch_or(ctx, expr);
        return true;

    case BI__scoped_atomic_fetch_or:
        *result = codegen_builtin_scoped_atomic_fetch_or(ctx, expr);
        return true;

    case BI__atomic_fetch_sub:
        *result = codegen_builtin_atomic_fetch_sub(ctx, expr, false);
        return true;

    case BI__scoped_atomic_fetch_sub:
        *result = codegen_builtin_scoped_atomic_fetch_sub(ctx, expr);
        return true;

    case BI__atomic_fetch_udec:
        *result = codegen_builtin_atomic_fetch_udec(ctx, expr);
        return true;

    case BI__scoped_atomic_fetch_udec:
        *result = codegen_builtin_scoped_atomic_fetch_udec(ctx, expr);
        return true;

    case BI__atomic_fetch_uinc:
        *result = codegen_builtin_atomic_fetch_uinc(ctx, expr);
        return true;

    case BI__scoped_atomic_fetch_uinc:
        *result = codegen_builtin_scoped_atomic_fetch_uinc(ctx, expr);
        return true;

    case BI__atomic_fetch_xor:
    case BI__c11_atomic_fetch_xor:
        *result = codegen_builtin_atomic_fetch_xor(ctx, expr);
        return true;

    case BI__scoped_atomic_fetch_xor:
        *result = codegen_builtin_scoped_atomic_fetch_xor(ctx, expr);
        return true;

    case BI__atomic_load:
        *result = codegen_builtin_atomic_load(ctx, expr);
        return true;

    case BI__scoped_atomic_load:
        *result = codegen_builtin_scoped_atomic_load(ctx, expr);
        return true;

    case BI__atomic_load_n:
    case BI__c11_atomic_load:
        *result = codegen_builtin_atomic_load_n(ctx, expr);
        return true;

    case BI__scoped_atomic_load_n:
        *result = codegen_builtin_scoped_atomic_load_n(ctx, expr);
        return true;

    case BI__atomic_max_fetch:
        *result = codegen_builtin_atomic_max_fetch(ctx, expr);
        return true;

    case BI__scoped_atomic_max_fetch:
        *result = codegen_builtin_scoped_atomic_max_fetch(ctx, expr);
        return true;

    case BI__atomic_min_fetch:
        *result = codegen_builtin_atomic_min_fetch(ctx, expr);
        return true;

    case BI__scoped_atomic_min_fetch:
        *result = codegen_builtin_scoped_atomic_min_fetch(ctx, expr);
        return true;

    case BI__atomic_nand_fetch:
        *result = codegen_builtin_atomic_nand_fetch(ctx, expr);
        return true;

    case BI__scoped_atomic_nand_fetch:
        *result = codegen_builtin_scoped_atomic_nand_fetch(ctx, expr);
        return true;

    case BI__atomic_or_fetch:
        *result = codegen_builtin_atomic_or_fetch(ctx, expr);
        return true;

    case BI__scoped_atomic_or_fetch:
        *result = codegen_builtin_scoped_atomic_or_fetch(ctx, expr);
        return true;

    case BI__atomic_store:
        *result = codegen_builtin_atomic_store(ctx, expr);
        return true;

    case BI__scoped_atomic_store:
        *result = codegen_builtin_scoped_atomic_store(ctx, expr);
        return true;

    case BI__atomic_store_n:
    case BI__c11_atomic_store:
        *result = codegen_builtin_atomic_store_n(ctx, expr);
        return true;

    case BI__scoped_atomic_store_n:
        *result = codegen_builtin_scoped_atomic_store_n(ctx, expr);
        return true;

    case BI__atomic_sub_fetch:
        *result = codegen_builtin_atomic_sub_fetch(ctx, expr);
        return true;

    case BI__scoped_atomic_sub_fetch:
        *result = codegen_builtin_scoped_atomic_sub_fetch(ctx, expr);
        return true;

    case BI__atomic_test_and_set:
        *result = codegen_builtin_atomic_test_and_set(ctx, expr);
        return true;

    case BI__atomic_xor_fetch:
        *result = codegen_builtin_atomic_xor_fetch(ctx, expr);
        return true;

    case BI__scoped_atomic_xor_fetch:
        *result = codegen_builtin_scoped_atomic_xor_fetch(ctx, expr);
        return true;

    case BI__atomic_signal_fence:
    case BI__atomic_thread_fence:
    case BI__c11_atomic_signal_fence:
    case BI__c11_atomic_thread_fence:
        *result = codegen_builtin_atomic_fence(ctx, expr);
        return true;

    case BI__hip_atomic_compare_exchange_strong:
        *result = codegen_builtin_hip_atomic_compare_exchange(ctx, expr, false);
        return true;

    case BI__hip_atomic_compare_exchange_weak:
        *result = codegen_builtin_hip_atomic_compare_exchange(ctx, expr, true);
        return true;

    case BI__hip_atomic_exchange:
        *result = codegen_builtin_hip_atomic_exchange(ctx, expr);
        return true;

    case BI__hip_atomic_fetch_add:
        *result = codegen_builtin_hip_atomic_fetch_add(ctx, expr);
        return true;

    case BI__hip_atomic_fetch_and:
        *result = codegen_builtin_hip_atomic_fetch_and(ctx, expr);
        return true;

    case BI__hip_atomic_fetch_max:
        *result = codegen_builtin_hip_atomic_fetch_max(ctx, expr);
        return true;

    case BI__hip_atomic_fetch_min:
        *result = codegen_builtin_hip_atomic_fetch_min(ctx, expr);
        return true;

    case BI__hip_atomic_fetch_or:
        *result = codegen_builtin_hip_atomic_fetch_or(ctx, expr);
        return true;

    case BI__hip_atomic_fetch_sub:
        *result = codegen_builtin_hip_atomic_fetch_sub(ctx, expr);
        return true;

    case BI__hip_atomic_fetch_xor:
        *result = codegen_builtin_hip_atomic_fetch_xor(ctx, expr);
        return true;

    case BI__hip_atomic_load:
        *result = codegen_builtin_hip_atomic_load(ctx, expr);
        return true;

    case BI__hip_atomic_store:
        *result = codegen_builtin_hip_atomic_store(ctx, expr);
        return true;

    case BI__opencl_atomic_compare_exchange_strong:
        *result = codegen_builtin_opencl_atomic_compare_exchange(ctx, expr, false);
        return true;

    case BI__opencl_atomic_compare_exchange_weak:
        *result = codegen_builtin_opencl_atomic_compare_exchange(ctx, expr, true);
        return true;

    case BI__opencl_atomic_exchange:
        *result = codegen_builtin_opencl_atomic_exchange(ctx, expr);
        return true;

    case BI__opencl_atomic_fetch_add:
        *result = codegen_builtin_opencl_atomic_fetch_add(ctx, expr);
        return true;

    case BI__opencl_atomic_fetch_and:
        *result = codegen_builtin_opencl_atomic_fetch_and(ctx, expr);
        return true;

    case BI__opencl_atomic_fetch_max:
        *result = codegen_builtin_opencl_atomic_fetch_max(ctx, expr);
        return true;

    case BI__opencl_atomic_fetch_min:
        *result = codegen_builtin_opencl_atomic_fetch_min(ctx, expr);
        return true;

    case BI__opencl_atomic_fetch_or:
        *result = codegen_builtin_opencl_atomic_fetch_or(ctx, expr);
        return true;

    case BI__opencl_atomic_fetch_sub:
        *result = codegen_builtin_opencl_atomic_fetch_sub(ctx, expr);
        return true;

    case BI__opencl_atomic_fetch_xor:
        *result = codegen_builtin_opencl_atomic_fetch_xor(ctx, expr);
        return true;

    case BI__opencl_atomic_load:
        *result = codegen_builtin_opencl_atomic_load(ctx, expr);
        return true;

    case BI__opencl_atomic_store:
        *result = codegen_builtin_opencl_atomic_store(ctx, expr);
        return true;

    case BI__builtin_bcopy:
        *result = codegen_builtin_bcopy(ctx, expr);
        return true;

    case BI__builtin_bitreverse8:
    case BI__builtin_bitreverse16:
    case BI__builtin_bitreverse32:
    case BI__builtin_bitreverse64:
    case BI__builtin_bitreverseg:
    case BI__builtin_elementwise_bitreverse: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_bitrev(&ctx->builder, value);
        return true;
    }

    case BI__builtin_bswap16:
    case BI__builtin_bswap32:
    case BI__builtin_bswap64:
    case BI__builtin_bswapg: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_bswap(&ctx->builder, value);
        return true;
    }

    case BI__builtin_bzero:
        *result = codegen_builtin_bzero(ctx, expr);
        return true;

    case BI__c11_atomic_compare_exchange_strong:
        *result = codegen_builtin_c11_atomic_compare_exchange(ctx, expr, false);
        return true;

    case BI__c11_atomic_compare_exchange_weak:
        *result = codegen_builtin_c11_atomic_compare_exchange(ctx, expr, true);
        return true;

    case BI__c11_atomic_fetch_add:
        *result = codegen_builtin_atomic_fetch_add(ctx, expr, true);
        return true;

    case BI__c11_atomic_fetch_sub:
        *result = codegen_builtin_atomic_fetch_sub(ctx, expr, true);
        return true;

    case BI__c11_atomic_init:
    case BI__opencl_atomic_init:
        *result = codegen_builtin_c11_atomic_init(ctx, expr);
        return true;

    case BI__c11_atomic_is_lock_free:
        *result = codegen_builtin_c11_atomic_is_lock_free(ctx, expr);
        return true;

    case BI__builtin_c23_va_start:
    case BI__builtin_stdarg_start:
    case BI__builtin_va_start: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue ptr = codegen_lvalue(ctx, arg).addr;
        hir_emit_va_start(&ctx->builder, ptr);
        *result = (struct HirValue){};
        return true;
    }

    case BI__builtin_cabsf:
    case BI__builtin_cabs:
    case BI__builtin_cabsl:
    case BIcabsf:
    case BIcabs:
    case BIcabsl:
        return false;

    case BI__builtin_canonicalizef:
    case BI__builtin_canonicalize:
    case BI__builtin_canonicalizel:
    case BI__builtin_canonicalizef16: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_canonicalize(&ctx->builder, value);
        return true;
    }

    case BI__builtin_cacosf:
    case BI__builtin_cacos:
    case BI__builtin_cacosl:
    case BIcacosf:
    case BIcacos:
    case BIcacosl:
        return false;

    case BI__builtin_cacoshf:
    case BI__builtin_cacosh:
    case BI__builtin_cacoshl:
    case BIcacoshf:
    case BIcacosh:
    case BIcacoshl:
        return false;

    case BI__builtin_cargf:
    case BI__builtin_carg:
    case BI__builtin_cargl:
    case BIcargf:
    case BIcarg:
    case BIcargl:
        return false;

    case BI__builtin_casinf:
    case BI__builtin_casin:
    case BI__builtin_casinl:
    case BIcasinf:
    case BIcasin:
    case BIcasinl:
        return false;

    case BI__builtin_casinhf:
    case BI__builtin_casinh:
    case BI__builtin_casinhl:
    case BIcasinhf:
    case BIcasinh:
    case BIcasinhl:
        return false;

    case BI__builtin_catanf:
    case BI__builtin_catan:
    case BI__builtin_catanl:
    case BIcatanf:
    case BIcatan:
    case BIcatanl:
        return false;

    case BI__builtin_catanhf:
    case BI__builtin_catanh:
    case BI__builtin_catanhl:
    case BIcatanhf:
    case BIcatanh:
    case BIcatanhl:
        return false;

    case BI__builtin_cbrtf:
    case BI__builtin_cbrt:
    case BI__builtin_cbrtl:
    case BI__builtin_cbrtf128:
    case BIcbrtf:
    case BIcbrt:
    case BIcbrtl:
        return false;

    case BI__builtin_ccosf:
    case BI__builtin_ccos:
    case BI__builtin_ccosl:
    case BIccosf:
    case BIccos:
    case BIccosl:
        return false;

    case BI__builtin_ccoshf:
    case BI__builtin_ccosh:
    case BI__builtin_ccoshl:
    case BIccoshf:
    case BIccosh:
    case BIccoshl:
        return false;

    case BI__builtin_char_memchr:
        return false;

    case BI__builtin_ceilf:
    case BI__builtin_ceil:
    case BI__builtin_ceill:
    case BI__builtin_ceilf16:
    case BI__builtin_ceilf128:
    case BIceilf:
    case BIceil:
    case BIceill: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_ceil(&ctx->builder, value);
        return true;
    }

    case BI__builtin_cexpf:
    case BI__builtin_cexp:
    case BI__builtin_cexpl:
    case BIcexpf:
    case BIcexp:
    case BIcexpl:
        return false;

    case BI__builtin_cimagf:
    case BI__builtin_cimag:
    case BI__builtin_cimagl:
    case BIcimagf:
    case BIcimag:
    case BIcimagl: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_complex_imag(&ctx->builder, value);
        return true;
    }

    case BI__builtin_classify_type: {
        struct ExprConstant *constant = expr_evaluate(ctx->ast, &expr->expr);
        *result = codegen_constant_as(ctx, constant, expr->type->base);
        return true;
    }

    case BI__builtin_clogf:
    case BI__builtin_clog:
    case BI__builtin_clogl:
    case BIclogf:
    case BIclog:
    case BIclogl:
        return false;

    case BI__builtin_clrsb:
    case BI__builtin_clrsbl:
    case BI__builtin_clrsbll:
        *result = codegen_builtin_count_signbit(ctx, expr);
        return true;

    case BI__builtin_clzs:
    case BI__builtin_clz:
    case BI__builtin_clzl:
    case BI__builtin_clzll:
    case BI__builtin_clzg:
        *result = codegen_builtin_count_zero(ctx, expr, true);
        return true;

    case BI__builtin_complex: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue real = codegen_expr(ctx, arg1);
        struct HirValue imag = codegen_expr(ctx, arg2);
        *result = hir_emit_complex_create(&ctx->builder, real, imag);
        return true;
    }

    case BI__builtin_conjf:
    case BI__builtin_conj:
    case BI__builtin_conjl:
    case BIconjf:
    case BIconj:
    case BIconjl: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        struct HirValue real = hir_emit_complex_real(&ctx->builder, value);
        struct HirValue imag = hir_emit_complex_imag(&ctx->builder, value);
        imag = hir_emit_minus(&ctx->builder, imag);
        *result = hir_emit_complex_create(&ctx->builder, real, imag);
        return true;
    }

    case BI__builtin_constant_p:
        *result = codegen_builtin_constant_p(ctx, expr);
        return true;

    case BI__builtin_copysignf:
    case BI__builtin_copysign:
    case BI__builtin_copysignl:
    case BI__builtin_copysignf16:
    case BI__builtin_copysignf128:
    case BIcopysignf:
    case BIcopysign:
    case BIcopysignl: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue value = codegen_expr(ctx, arg1);
        struct HirValue sign = codegen_expr(ctx, arg2);
        *result = hir_emit_fcopysign(&ctx->builder, value, sign);
        return true;
    }

    case BI__builtin_cosf:
    case BI__builtin_cos:
    case BI__builtin_cosl:
    case BI__builtin_cosf16:
    case BI__builtin_cosf128:
    case BIcosf:
    case BIcos:
    case BIcosl:
        *result = codegen_builtin_cos(ctx, expr);
        return true;

    case BI__builtin_coshf:
    case BI__builtin_cosh:
    case BI__builtin_coshl:
    case BI__builtin_coshf16:
    case BI__builtin_coshf128:
    case BIcoshf:
    case BIcosh:
    case BIcoshl:
        *result = codegen_builtin_cosh(ctx, expr);
        return true;

    case BI__cospif:
    case BI__cospi:
        return false;

    case BI__builtin_cpowf:
    case BI__builtin_cpow:
    case BI__builtin_cpowl:
    case BIcpowf:
    case BIcpow:
    case BIcpowl:
        return false;

    case BI__builtin_cprojf:
    case BI__builtin_cproj:
    case BI__builtin_cprojl:
    case BIcprojf:
    case BIcproj:
    case BIcprojl:
        return false;

    case BI__builtin_crealf:
    case BI__builtin_creal:
    case BI__builtin_creall:
    case BIcrealf:
    case BIcreal:
    case BIcreall: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_complex_real(&ctx->builder, value);
        return true;
    }

    case BI__builtin_csinf:
    case BI__builtin_csin:
    case BI__builtin_csinl:
    case BIcsinf:
    case BIcsin:
    case BIcsinl:
        return false;

    case BI__builtin_csinhf:
    case BI__builtin_csinh:
    case BI__builtin_csinhl:
    case BIcsinhf:
    case BIcsinh:
    case BIcsinhl:
        return false;

    case BI__builtin_csqrtf:
    case BI__builtin_csqrt:
    case BI__builtin_csqrtl:
    case BIcsqrtf:
    case BIcsqrt:
    case BIcsqrtl:
        return false;

    case BI__builtin_ctanf:
    case BI__builtin_ctan:
    case BI__builtin_ctanl:
    case BIctanf:
    case BIctan:
    case BIctanl:
        return false;

    case BI__builtin_ctanhf:
    case BI__builtin_ctanh:
    case BI__builtin_ctanhl:
    case BIctanhf:
    case BIctanh:
    case BIctanhl:
        return false;

    case BI__builtin_ctzs:
    case BI__builtin_ctz:
    case BI__builtin_ctzl:
    case BI__builtin_ctzll:
    case BI__builtin_ctzg:
        *result = codegen_builtin_count_zero(ctx, expr, false);
        return true;

    case BI__builtin_dynamic_object_size:
        *result = codegen_builtin_object_size(ctx, expr, true);
        return true;

    case BI__builtin_eh_return_data_regno: {
        struct ExprConstant *constant = expr_evaluate(ctx->ast, &expr->expr);
        *result = codegen_constant_as(ctx, constant, expr->type->base);
        return true;
    }

    case BI__builtin_elementwise_abs:
        *result = codegen_builtin_elementwise_abs(ctx, expr);
        return true;

    case BI__builtin_elementwise_acos: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_acos(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_add_sat: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_expr(ctx, arg1);
        struct HirValue rhs = codegen_expr(ctx, arg2);
        *result = hir_emit_add_sat(&ctx->builder, lhs, rhs);
        return true;
    }

    case BI__builtin_elementwise_asin: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_asin(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_atan: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_atan(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_atan2: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_expr(ctx, arg1);
        struct HirValue rhs = codegen_expr(ctx, arg2);
        *result = hir_emit_atan2(&ctx->builder, lhs, rhs);
        return true;
    }

    case BI__builtin_elementwise_canonicalize: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_canonicalize(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_ceil: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_ceil(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_clmul: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_expr(ctx, arg1);
        struct HirValue rhs = codegen_expr(ctx, arg2);
        *result = hir_emit_clmul(&ctx->builder, lhs, rhs);
        return true;
    }

    case BI__builtin_elementwise_clzg:
        *result = codegen_builtin_elementwise_count_zero(ctx, expr, true);
        return true;

    case BI__builtin_elementwise_copysign: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_expr(ctx, arg1);
        struct HirValue rhs = codegen_expr(ctx, arg2);
        *result = hir_emit_fcopysign(&ctx->builder, lhs, rhs);
        return true;
    }

    case BI__builtin_elementwise_cos: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_cos(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_cosh: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_cosh(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_ctzg:
        *result = codegen_builtin_elementwise_count_zero(ctx, expr, false);
        return true;

    case BI__builtin_elementwise_exp: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_exp(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_exp10: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_exp10(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_exp2: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_exp2(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_floor: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_floor(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_fma: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        auto arg3 = list_next_entry(arg2, node);
        struct HirValue value = codegen_expr(ctx, arg1);
        struct HirValue mul = codegen_expr(ctx, arg2);
        struct HirValue add = codegen_expr(ctx, arg3);
        *result = hir_emit_fma(&ctx->builder, value, mul, add);
        return true;
    }

    case BI__builtin_elementwise_fmod: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_expr(ctx, arg1);
        struct HirValue rhs = codegen_expr(ctx, arg2);
        *result = hir_emit_fmod(&ctx->builder, lhs, rhs);
        return true;
    }

    case BI__builtin_elementwise_fshl:
        *result = codegen_builtin_elementwise_funnel_shift(ctx, expr, true);
        return true;

    case BI__builtin_elementwise_fshr:
        *result = codegen_builtin_elementwise_funnel_shift(ctx, expr, false);
        return true;

    case BI__builtin_elementwise_ldexp: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_expr(ctx, arg1);
        struct HirValue rhs = codegen_expr(ctx, arg2);
        *result = hir_emit_ldexp(&ctx->builder, lhs, rhs);
        return true;
    }

    case BI__builtin_elementwise_log: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_log(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_log10: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_log10(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_log2: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_log2(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_max: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_expr(ctx, arg1);
        struct HirValue rhs = codegen_expr(ctx, arg2);
        *result = hir_emit_max(&ctx->builder, lhs, rhs);
        return true;
    }

    case BI__builtin_elementwise_maximum: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_expr(ctx, arg1);
        struct HirValue rhs = codegen_expr(ctx, arg2);
        *result = hir_emit_fmaximum(&ctx->builder, lhs, rhs);
        return true;
    }

    case BI__builtin_elementwise_maximumnum: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_expr(ctx, arg1);
        struct HirValue rhs = codegen_expr(ctx, arg2);
        *result = hir_emit_fmaximumnum(&ctx->builder, lhs, rhs);
        return true;
    }

    case BI__builtin_elementwise_maxnum: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_expr(ctx, arg1);
        struct HirValue rhs = codegen_expr(ctx, arg2);
        *result = hir_emit_fmaxnum(&ctx->builder, lhs, rhs);
        return true;
    }

    case BI__builtin_elementwise_min: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_expr(ctx, arg1);
        struct HirValue rhs = codegen_expr(ctx, arg2);
        *result = hir_emit_min(&ctx->builder, lhs, rhs);
        return true;
    }

    case BI__builtin_elementwise_minimum: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_expr(ctx, arg1);
        struct HirValue rhs = codegen_expr(ctx, arg2);
        *result = hir_emit_fminimum(&ctx->builder, lhs, rhs);
        return true;
    }

    case BI__builtin_elementwise_minimumnum: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_expr(ctx, arg1);
        struct HirValue rhs = codegen_expr(ctx, arg2);
        *result = hir_emit_fminimumnum(&ctx->builder, lhs, rhs);
        return true;
    }

    case BI__builtin_elementwise_minnum: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_expr(ctx, arg1);
        struct HirValue rhs = codegen_expr(ctx, arg2);
        *result = hir_emit_fminnum(&ctx->builder, lhs, rhs);
        return true;
    }

    case BI__builtin_elementwise_nearbyint: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_nearbyint(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_pdep: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_expr(ctx, arg1);
        struct HirValue rhs = codegen_expr(ctx, arg2);
        *result = hir_emit_pdep(&ctx->builder, lhs, rhs);
        return true;
    }

    case BI__builtin_elementwise_pext: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_expr(ctx, arg1);
        struct HirValue rhs = codegen_expr(ctx, arg2);
        *result = hir_emit_pext(&ctx->builder, lhs, rhs);
        return true;
    }

    case BI__builtin_elementwise_popcount: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_popcnt(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_pow: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_expr(ctx, arg1);
        struct HirValue rhs = codegen_expr(ctx, arg2);
        *result = hir_emit_pow(&ctx->builder, lhs, rhs);
        return true;
    }

    case BI__builtin_elementwise_rint: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_rint(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_round: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_round(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_roundeven: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_roundeven(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_sin: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_sin(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_sinh: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_sinh(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_sqrt: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_sqrt(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_sub_sat: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_expr(ctx, arg1);
        struct HirValue rhs = codegen_expr(ctx, arg2);
        *result = hir_emit_sub_sat(&ctx->builder, lhs, rhs);
        return true;
    }

    case BI__builtin_elementwise_tan: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_tan(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_tanh: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_tanh(&ctx->builder, value);
        return true;
    }

    case BI__builtin_elementwise_trunc: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_trunc(&ctx->builder, value);
        return true;
    }

    case BI__builtin_erff:
    case BI__builtin_erf:
    case BI__builtin_erfl:
    case BI__builtin_erff128:
    case BIerff:
    case BIerf:
    case BIerfl:
        return false;

    case BI__builtin_erfcf:
    case BI__builtin_erfc:
    case BI__builtin_erfcl:
    case BI__builtin_erfcf128:
    case BIerfcf:
    case BIerfc:
    case BIerfcl:
        return false;

    case BI__builtin_expf:
    case BI__builtin_exp:
    case BI__builtin_expl:
    case BI__builtin_expf16:
    case BI__builtin_expf128:
    case BIexpf:
    case BIexp:
    case BIexpl:
        *result = codegen_builtin_exp(ctx, expr);
        return true;

    case BI__builtin_exp10f:
    case BI__builtin_exp10:
    case BI__builtin_exp10l:
    case BI__builtin_exp10f16:
    case BI__builtin_exp10f128:
        *result = codegen_builtin_exp10(ctx, expr);
        return true;

    case BI__exp10f:
    case BI__exp10:
        return false;

    case BI__builtin_exp2f:
    case BI__builtin_exp2:
    case BI__builtin_exp2l:
    case BI__builtin_exp2f16:
    case BI__builtin_exp2f128:
    case BIexp2f:
    case BIexp2:
    case BIexp2l:
        *result = codegen_builtin_exp2(ctx, expr);
        return true;

    case BI__builtin_expect:
    case BI__builtin_expect_with_probability: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        *result = codegen_expr(ctx, arg1);
        codegen_expr(ctx, arg2);
        return true;
    }

    case BI__builtin_expm1f:
    case BI__builtin_expm1:
    case BI__builtin_expm1l:
    case BI__builtin_expm1f128:
    case BIexpm1f:
    case BIexpm1:
    case BIexpm1l:
        return false;

    case BI__builtin_fabsf:
    case BI__builtin_fabs:
    case BI__builtin_fabsl:
    case BI__builtin_fabsf16:
    case BI__builtin_fabsf128:
    case BIfabsf:
    case BIfabs:
    case BIfabsl: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_fabs(&ctx->builder, value);
        return true;
    }

    case BI__builtin_fdimf:
    case BI__builtin_fdim:
    case BI__builtin_fdiml:
    case BI__builtin_fdimf128:
    case BIfdimf:
    case BIfdim:
    case BIfdiml:
        return false;

    case BI__builtin_ffs:
    case BI__builtin_ffsl:
    case BI__builtin_ffsll: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_ffs(&ctx->builder, value);
        return true;
    }

    case BI__finitef:
    case BI__finite:
    case BI__finitel:
        *result = codegen_builtin_isfpclass(ctx, expr, MPF_FPCLASS_FINITE);
        return true;

    case BI__builtin_floorf:
    case BI__builtin_floor:
    case BI__builtin_floorl:
    case BI__builtin_floorf16:
    case BI__builtin_floorf128:
    case BIfloorf:
    case BIfloor:
    case BIfloorl: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_floor(&ctx->builder, value);
        return true;
    }

    case BI__builtin_fmaf:
    case BI__builtin_fma:
    case BI__builtin_fmal:
    case BI__builtin_fmaf16:
    case BIfmaf:
    case BIfma:
    case BIfmal:
        *result = codegen_builtin_fma(ctx, expr, target_linux(&ctx->ast->driver->target));
        return true;

    case BI__builtin_fmaf128:
        *result = codegen_builtin_fma(ctx, expr, false);
        return true;

    case BI__builtin_fmaxf:
    case BI__builtin_fmax:
    case BI__builtin_fmaxl:
    case BI__builtin_fmaxf16:
    case BI__builtin_fmaxf128:
    case BIfmaxf:
    case BIfmax:
    case BIfmaxl: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_expr(ctx, arg1);
        struct HirValue rhs = codegen_expr(ctx, arg2);
        *result = hir_emit_fmaxnum(&ctx->builder, lhs, rhs);
        return true;
    }

    case BI__builtin_fmaximum_numf:
    case BI__builtin_fmaximum_num:
    case BI__builtin_fmaximum_numl:
    case BI__builtin_fmaximum_numf16:
    case BI__builtin_fmaximum_numf128:
    case BIfmaximum_numf:
    case BIfmaximum_num:
    case BIfmaximum_numl: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_expr(ctx, arg1);
        struct HirValue rhs = codegen_expr(ctx, arg2);
        *result = hir_emit_fmaximumnum(&ctx->builder, lhs, rhs);
        return true;
    }

    case BI__builtin_fminf:
    case BI__builtin_fmin:
    case BI__builtin_fminl:
    case BI__builtin_fminf16:
    case BI__builtin_fminf128:
    case BIfminf:
    case BIfmin:
    case BIfminl: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_expr(ctx, arg1);
        struct HirValue rhs = codegen_expr(ctx, arg2);
        *result = hir_emit_fminnum(&ctx->builder, lhs, rhs);
        return true;
    }

    case BI__builtin_fminimum_numf:
    case BI__builtin_fminimum_num:
    case BI__builtin_fminimum_numl:
    case BI__builtin_fminimum_numf16:
    case BI__builtin_fminimum_numf128:
    case BIfminimum_numf:
    case BIfminimum_num:
    case BIfminimum_numl: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_expr(ctx, arg1);
        struct HirValue rhs = codegen_expr(ctx, arg2);
        *result = hir_emit_fminimumnum(&ctx->builder, lhs, rhs);
        return true;
    }

    case BI__builtin_fmodf:
    case BI__builtin_fmod:
    case BI__builtin_fmodl:
    case BI__builtin_fmodf16:
    case BI__builtin_fmodf128:
    case BIfmodf:
    case BIfmod:
    case BIfmodl:
        *result = codegen_builtin_fmod(ctx, expr);
        return true;

    case BI__builtin_fpclassify:
        *result = codegen_builtin_fpclassify(ctx, expr);
        return true;

    case BI__builtin_frexpf:
    case BI__builtin_frexp:
    case BI__builtin_frexpl:
    case BI__builtin_frexpf16:
    case BI__builtin_frexpf128: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue value = codegen_expr(ctx, arg1);
        struct HirValue ptr = codegen_expr(ctx, arg2);
        *result = hir_emit_frexp(&ctx->builder, value, ptr);
        return true;
    }

    case BIfrexpf:
    case BIfrexp:
    case BIfrexpl:
        return false;

    case BI__builtin_huge_valf:
    case BI__builtin_huge_val:
    case BI__builtin_huge_vall:
    case BI__builtin_huge_valf16:
    case BI__builtin_huge_valf128:
    case BI__builtin_inff:
    case BI__builtin_inf:
    case BI__builtin_infl:
    case BI__builtin_inff16:
    case BI__builtin_inff128:
        return false;

    case BI__builtin_hypotf:
    case BI__builtin_hypot:
    case BI__builtin_hypotl:
    case BI__builtin_hypotf128:
    case BIhypotf:
    case BIhypot:
    case BIhypotl:
        return false;

    case BI__builtin_ilogbf:
    case BI__builtin_ilogb:
    case BI__builtin_ilogbl:
    case BI__builtin_ilogbf128:
    case BIilogbf:
    case BIilogb:
    case BIilogbl:
        return false;

    case BI__builtin_invoke:
        unreachable();

    case BI__builtin_is_aligned:
        *result = codegen_builtin_is_aligned(ctx, expr);
        return true;

    case BI__builtin_isfinite:
        *result = codegen_builtin_isfpclass(ctx, expr, MPF_FPCLASS_FINITE);
        return true;

    case BI__builtin_isfpclass: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct IntegerConstant *mask = expr_evaluate_integer(ctx->ast, arg2);
        *result = codegen_builtin_isfpclass(ctx, expr, mps_to_s64(mask->value));
        return true;
    }

    case BI__builtin_isgreater:
    case BI__builtin_isgreaterequal:
    case BI__builtin_isless:
    case BI__builtin_islessequal:
    case BI__builtin_islessgreater:
    case BI__builtin_isunordered:
        *result = codegen_builtin_float_compare(ctx, expr);
        return true;

    case BI__builtin_isinf:
        *result = codegen_builtin_isfpclass(ctx, expr, MPF_FPCLASS_INF);
        return true;

    case BI__builtin_isinf_sign:
        *result = codegen_builtin_isinf_sign(ctx, expr);
        return true;

    case BI__builtin_isnan:
        *result = codegen_builtin_isfpclass(ctx, expr, MPF_FPCLASS_NAN);
        return true;

    case BI__builtin_isnormal:
        *result = codegen_builtin_isfpclass(ctx, expr, MPF_FPCLASS_NORMAL);
        return true;

    case BI__builtin_issignaling:
        *result = codegen_builtin_isfpclass(ctx, expr, MPF_FPCLASS_SNAN);
        return true;

    case BI__builtin_issubnormal:
        *result = codegen_builtin_isfpclass(ctx, expr, MPF_FPCLASS_SUBNORMAL);
        return true;

    case BI__builtin_iszero:
        *result = codegen_builtin_isfpclass(ctx, expr, MPF_FPCLASS_ZERO);
        return true;

    case BI__builtin_ldexpf:
    case BI__builtin_ldexp:
    case BI__builtin_ldexpl:
    case BI__builtin_ldexpf16:
    case BI__builtin_ldexpf128:
        *result = codegen_builtin_ldexp(ctx, expr);
        return true;

    case BIldexpf:
    case BIldexp:
    case BIldexpl:
        return false;

    case BI__builtin_lgammaf:
    case BI__builtin_lgamma:
    case BI__builtin_lgammal:
    case BI__builtin_lgammaf128:
    case BIlgammaf:
    case BIlgamma:
    case BIlgammal:
        return false;

    case BI__builtin_llrintf:
    case BI__builtin_llrint:
    case BI__builtin_llrintl:
    case BI__builtin_llrintf128:
    case BIllrintf:
    case BIllrint:
    case BIllrintl:
        *result = codegen_builtin_llrint(ctx, expr);
        return true;

    case BI__builtin_llroundf:
    case BI__builtin_llround:
    case BI__builtin_llroundl:
    case BI__builtin_llroundf128:
    case BIllroundf:
    case BIllround:
    case BIllroundl:
        *result = codegen_builtin_llround(ctx, expr);
        return true;

    case BI__builtin_logf:
    case BI__builtin_log:
    case BI__builtin_logl:
    case BI__builtin_logf16:
    case BI__builtin_logf128:
    case BIlogf:
    case BIlog:
    case BIlogl:
        *result = codegen_builtin_log(ctx, expr);
        return true;

    case BI__builtin_log10f:
    case BI__builtin_log10:
    case BI__builtin_log10l:
    case BI__builtin_log10f16:
    case BI__builtin_log10f128:
    case BIlog10f:
    case BIlog10:
    case BIlog10l:
        *result = codegen_builtin_log10(ctx, expr);
        return true;

    case BI__builtin_log1pf:
    case BI__builtin_log1p:
    case BI__builtin_log1pl:
    case BI__builtin_log1pf128:
    case BIlog1pf:
    case BIlog1p:
    case BIlog1pl:
        return false;

    case BI__builtin_log2f:
    case BI__builtin_log2:
    case BI__builtin_log2l:
    case BI__builtin_log2f16:
    case BI__builtin_log2f128:
    case BIlog2f:
    case BIlog2:
    case BIlog2l:
        *result = codegen_builtin_log2(ctx, expr);
        return true;

    case BI__builtin_logbf:
    case BI__builtin_logb:
    case BI__builtin_logbl:
    case BI__builtin_logbf128:
    case BIlogbf:
    case BIlogb:
    case BIlogbl:
        return false;

    case BI__builtin_lrintf:
    case BI__builtin_lrint:
    case BI__builtin_lrintl:
    case BI__builtin_lrintf128:
    case BIlrintf:
    case BIlrint:
    case BIlrintl:
        *result = codegen_builtin_lrint(ctx, expr);
        return true;

    case BI__builtin_lroundf:
    case BI__builtin_lround:
    case BI__builtin_lroundl:
    case BI__builtin_lroundf128:
    case BIlroundf:
    case BIlround:
    case BIlroundl:
        *result = codegen_builtin_lround(ctx, expr);
        return true;

    case BI__atomic_always_lock_free:
    case BI__atomic_is_lock_free:
    case BI__builtin_bcmp:
    case BI__builtin_memchr:
    case BImemchr:
    case BI__builtin_memcmp:
    case BImemcmp:
    case BI__builtin_strchr:
    case BIstrchr:
    case BI__builtin_strcmp:
    case BIstrcmp:
    case BI__builtin_strlen:
    case BIstrlen:
    case BI__builtin_strncmp:
    case BIstrncmp:
    case BI__builtin_wcschr:
    case BIwcschr:
    case BI__builtin_wcscmp:
    case BIwcscmp:
    case BI__builtin_wcslen:
    case BIwcslen:
    case BI__builtin_wcsncmp:
    case BIwcsncmp:
    case BI__builtin_wmemchr:
    case BIwmemchr:
    case BI__builtin_wmemcmp:
    case BIwmemcmp: {
        struct ExprConstant *constant = expr_evaluate(ctx->ast, &expr->expr);
        if (!IsCompileTimeConstant(constant))
            return false;

        *result = codegen_constant_as(ctx, constant, expr->type->base);
        return true;
    }

    case BI__builtin_memcpy:
    case BImemcpy:
        return codegen_builtin_memcpy(ctx, expr, result);

    case BI__builtin___memcpy_chk:
        return codegen_builtin_memcpy_chk(ctx, expr, result);

    case BI__builtin_memcpy_inline:
        *result = codegen_builtin_memcpy_inline(ctx, expr);
        return true;

    case BI__builtin_memmove:
    case BImemmove:
        return codegen_builtin_memmove(ctx, expr, result);

    case BI__builtin___memmove_chk:
        return codegen_builtin_memmove_chk(ctx, expr, result);

    case BI__builtin_mempcpy:
        *result = codegen_builtin_mempcpy(ctx, expr);
        return true;

    case BI__builtin_memset:
    case BImemset:
        return codegen_builtin_memset(ctx, expr, result);

    case BI__builtin___memset_chk:
        return codegen_builtin_memset_chk(ctx, expr, result);

    case BI__builtin_memset_inline:
        *result = codegen_builtin_memset_inline(ctx, expr);
        return true;

    case BI__builtin_modff:
    case BI__builtin_modf:
    case BI__builtin_modfl:
    case BImodff:
    case BImodf:
    case BImodfl: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue value = codegen_expr(ctx, arg1);
        struct HirValue ptr = codegen_expr(ctx, arg2);
        *result = hir_emit_modf(&ctx->builder, value, ptr);
        return true;
    }

    case BI__builtin_modff128:
        return false;

    case BI__builtin_nanf:
    case BI__builtin_nan:
    case BI__builtin_nanl:
    case BI__builtin_nanf16:
    case BI__builtin_nanf128:
    case BInanf:
    case BInan:
    case BInanl:
        return false;

    case BI__builtin_nansf:
    case BI__builtin_nans:
    case BI__builtin_nansl:
    case BI__builtin_nansf16:
    case BI__builtin_nansf128:
        return false;

    case BI__builtin_nearbyintf:
    case BI__builtin_nearbyint:
    case BI__builtin_nearbyintl:
    case BI__builtin_nearbyintf128:
    case BInearbyintf:
    case BInearbyint:
    case BInearbyintl: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_nearbyint(&ctx->builder, value);
        return true;
    }

    case BI__builtin_nextafterf:
    case BI__builtin_nextafter:
    case BI__builtin_nextafterl:
    case BI__builtin_nextafterf128:
    case BInextafterf:
    case BInextafter:
    case BInextafterl:
        return false;

    case BI__builtin_nexttowardf:
    case BI__builtin_nexttoward:
    case BI__builtin_nexttowardl:
    case BI__builtin_nexttowardf128:
    case BInexttowardf:
    case BInexttoward:
    case BInexttowardl:
        return false;

    case BI__builtin_object_size:
        *result = codegen_builtin_object_size(ctx, expr, false);
        return true;

    case BI__builtin_operator_delete:
    case BI__builtin_operator_new:
        unreachable();

    case BI__builtin_parity:
    case BI__builtin_parityl:
    case BI__builtin_parityll:
        *result = codegen_builtin_parity(ctx, expr);
        return true;

    case BI__builtin_popcount:
    case BI__builtin_popcountl:
    case BI__builtin_popcountll:
    case BI__builtin_popcountg:
    case BI__builtin_stdc_count_ones:
    case BIstdc_count_ones_uc:
    case BIstdc_count_ones_us:
    case BIstdc_count_ones_ui:
    case BIstdc_count_ones_ul:
    case BIstdc_count_ones_ull:
        *result = codegen_builtin_popcount(ctx, expr);
        return true;

    case BI__builtin_powf:
    case BI__builtin_pow:
    case BI__builtin_powl:
    case BI__builtin_powf16:
    case BI__builtin_powf128:
    case BIpowf:
    case BIpow:
    case BIpowl:
        *result = codegen_builtin_pow(ctx, expr);
        return true;

    case BI__builtin_powif:
    case BI__builtin_powi:
    case BI__builtin_powil: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue num = codegen_expr(ctx, arg1);
        struct HirValue exp = codegen_expr(ctx, arg2);
        *result = hir_emit_powi(&ctx->builder, num, exp);
        return true;
    }

    case BI__builtin_reduce_add: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_reduce_add(&ctx->builder, value);
        return true;
    }

    case BI__builtin_reduce_and: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_reduce_and(&ctx->builder, value);
        return true;
    }

    case BI__builtin_reduce_assoc_fadd:
        *result = codegen_builtin_reduce_assoc_fadd(ctx, expr);
        return true;

    case BI__builtin_reduce_in_order_fadd: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue value = codegen_expr(ctx, arg1);
        struct HirValue start = codegen_expr(ctx, arg2);
        *result = hir_emit_reduce_fadd(&ctx->builder, start, value);
        return true;
    }

    case BI__builtin_reduce_max: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_reduce_max(&ctx->builder, value);
        return true;
    }

    case BI__builtin_reduce_maximum: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_reduce_fmaximum(&ctx->builder, value);
        return true;
    }

    case BI__builtin_reduce_min: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_reduce_min(&ctx->builder, value);
        return true;
    }

    case BI__builtin_reduce_minimum: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_reduce_fminimum(&ctx->builder, value);
        return true;
    }

    case BI__builtin_reduce_mul: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_reduce_mul(&ctx->builder, value);
        return true;
    }

    case BI__builtin_reduce_or: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_reduce_or(&ctx->builder, value);
        return true;
    }

    case BI__builtin_reduce_xor: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_reduce_xor(&ctx->builder, value);
        return true;
    }

    case BI__builtin_remainderf:
    case BI__builtin_remainder:
    case BI__builtin_remainderl:
    case BI__builtin_remainderf128:
    case BIremainderf:
    case BIremainder:
    case BIremainderl:
        return false;

    case BI__builtin_remquof:
    case BI__builtin_remquo:
    case BI__builtin_remquol:
    case BI__builtin_remquof128:
    case BIremquof:
    case BIremquo:
    case BIremquol:
        return false;

    case BI__builtin_rintf:
    case BI__builtin_rint:
    case BI__builtin_rintl:
    case BI__builtin_rintf16:
    case BI__builtin_rintf128:
    case BIrintf:
    case BIrint:
    case BIrintl: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_rint(&ctx->builder, value);
        return true;
    }

    case BI__builtin_rotateleft8:
    case BI__builtin_rotateleft16:
    case BI__builtin_rotateleft32:
    case BI__builtin_rotateleft64:
    case BI__builtin_stdc_rotate_left: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue value = codegen_expr(ctx, arg1);
        struct HirValue amount = codegen_expr(ctx, arg2);
        *result = hir_emit_rotate_left(&ctx->builder, value, amount);
        return true;
    }

    case BI__builtin_rotateright8:
    case BI__builtin_rotateright16:
    case BI__builtin_rotateright32:
    case BI__builtin_rotateright64:
    case BI__builtin_stdc_rotate_right: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue value = codegen_expr(ctx, arg1);
        struct HirValue amount = codegen_expr(ctx, arg2);
        *result = hir_emit_rotate_right(&ctx->builder, value, amount);
        return true;
    }

    case BI__builtin_roundf:
    case BI__builtin_round:
    case BI__builtin_roundl:
    case BI__builtin_roundf16:
    case BI__builtin_roundf128:
    case BIroundf:
    case BIround:
    case BIroundl: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_round(&ctx->builder, value);
        return true;
    }

    case BI__builtin_roundevenf:
    case BI__builtin_roundeven:
    case BI__builtin_roundevenl:
    case BI__builtin_roundevenf16:
    case BI__builtin_roundevenf128:
    case BIroundevenf:
    case BIroundeven:
    case BIroundevenl: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_roundeven(&ctx->builder, value);
        return true;
    }

    case BI__builtin_scalblnf:
    case BI__builtin_scalbln:
    case BI__builtin_scalblnl:
    case BI__builtin_scalblnf128:
    case BIscalblnf:
    case BIscalbln:
    case BIscalblnl:
        return false;

    case BI__builtin_scalbnf:
    case BI__builtin_scalbn:
    case BI__builtin_scalbnl:
    case BI__builtin_scalbnf128:
    case BIscalbnf:
    case BIscalbn:
    case BIscalbnl:
        return false;

    case BI__scoped_atomic_thread_fence:
        *result = codegen_builtin_scoped_atomic_thread_fence(ctx, expr);
        return true;

    case BI__builtin_signbitf:
    case BI__builtin_signbit:
    case BI__builtin_signbitl:
        *result = codegen_builtin_signbit(ctx, expr);
        return true;

    case BI__builtin_sinf:
    case BI__builtin_sin:
    case BI__builtin_sinl:
    case BI__builtin_sinf16:
    case BI__builtin_sinf128:
    case BIsinf:
    case BIsin:
    case BIsinl:
        *result = codegen_builtin_sin(ctx, expr);
        return true;

    case BI__builtin_sincosf:
    case BI__builtin_sincos:
    case BI__builtin_sincosl:
    case BI__builtin_sincosf16:
    case BI__builtin_sincosf128:
        *result = codegen_builtin_sincos(ctx, expr);
        return true;

    case BI__builtin_sincospif:
    case BI__builtin_sincospi:
    case BI__builtin_sincospil:
        *result = codegen_builtin_sincospi(ctx, expr);
        return true;

    case BI__builtin_sinhf:
    case BI__builtin_sinh:
    case BI__builtin_sinhl:
    case BI__builtin_sinhf16:
    case BI__builtin_sinhf128:
    case BIsinhf:
    case BIsinh:
    case BIsinhl:
        *result = codegen_builtin_sinh(ctx, expr);
        return true;

    case BI__sinpif:
    case BI__sinpi:
        return false;

    case BI__builtin_sqrtf:
    case BI__builtin_sqrt:
    case BI__builtin_sqrtl:
    case BI__builtin_sqrtf16:
    case BI__builtin_sqrtf128:
    case BIsqrtf:
    case BIsqrt:
    case BIsqrtl:
        *result = codegen_builtin_sqrt(ctx, expr);
        return true;

    case BI__builtin_stdc_bit_ceil:
    case BIstdc_bit_ceil_uc:
    case BIstdc_bit_ceil_us:
    case BIstdc_bit_ceil_ui:
    case BIstdc_bit_ceil_ul:
    case BIstdc_bit_ceil_ull:
        *result = codegen_builtin_stdc_bit_ceil(ctx, expr);
        return true;

    case BI__builtin_stdc_bit_floor:
    case BIstdc_bit_floor_uc:
    case BIstdc_bit_floor_us:
    case BIstdc_bit_floor_ui:
    case BIstdc_bit_floor_ul:
    case BIstdc_bit_floor_ull:
        *result = codegen_builtin_stdc_bit_floor(ctx, expr);
        return true;

    case BI__builtin_stdc_bit_width:
    case BIstdc_bit_width_uc:
    case BIstdc_bit_width_us:
    case BIstdc_bit_width_ui:
    case BIstdc_bit_width_ul:
    case BIstdc_bit_width_ull:
        *result = codegen_builtin_stdc_bit_width(ctx, expr);
        return true;

    case BI__builtin_stdc_count_zeros:
    case BIstdc_count_zeros_uc:
    case BIstdc_count_zeros_us:
    case BIstdc_count_zeros_ui:
    case BIstdc_count_zeros_ul:
    case BIstdc_count_zeros_ull:
        *result = codegen_builtin_stdc_count_zeros(ctx, expr);
        return true;

    case BI__builtin_stdc_first_leading_one:
    case BIstdc_first_leading_one_uc:
    case BIstdc_first_leading_one_us:
    case BIstdc_first_leading_one_ui:
    case BIstdc_first_leading_one_ul:
    case BIstdc_first_leading_one_ull:
        *result = codegen_builtin_stdc_first_leading_one(ctx, expr);
        return true;

    case BI__builtin_stdc_first_leading_zero:
    case BIstdc_first_leading_zero_uc:
    case BIstdc_first_leading_zero_us:
    case BIstdc_first_leading_zero_ui:
    case BIstdc_first_leading_zero_ul:
    case BIstdc_first_leading_zero_ull:
        *result = codegen_builtin_stdc_first_leading_zero(ctx, expr);
        return true;

    case BI__builtin_stdc_first_trailing_one:
    case BIstdc_first_trailing_one_uc:
    case BIstdc_first_trailing_one_us:
    case BIstdc_first_trailing_one_ui:
    case BIstdc_first_trailing_one_ul:
    case BIstdc_first_trailing_one_ull:
        *result = codegen_builtin_stdc_first_trailing_one(ctx, expr);
        return true;

    case BI__builtin_stdc_first_trailing_zero:
    case BIstdc_first_trailing_zero_uc:
    case BIstdc_first_trailing_zero_us:
    case BIstdc_first_trailing_zero_ui:
    case BIstdc_first_trailing_zero_ul:
    case BIstdc_first_trailing_zero_ull:
        *result = codegen_builtin_stdc_first_trailing_zero(ctx, expr);
        return true;

    case BI__builtin_stdc_has_single_bit:
    case BIstdc_has_single_bit_uc:
    case BIstdc_has_single_bit_us:
    case BIstdc_has_single_bit_ui:
    case BIstdc_has_single_bit_ul:
    case BIstdc_has_single_bit_ull:
        *result = codegen_builtin_stdc_has_single_bit(ctx, expr);
        return true;

    case BI__builtin_stdc_leading_ones:
    case BIstdc_leading_ones_uc:
    case BIstdc_leading_ones_us:
    case BIstdc_leading_ones_ui:
    case BIstdc_leading_ones_ul:
    case BIstdc_leading_ones_ull:
        *result = codegen_builtin_stdc_leading_ones(ctx, expr);
        return true;

    case BI__builtin_stdc_leading_zeros:
    case BIstdc_leading_zeros_uc:
    case BIstdc_leading_zeros_us:
    case BIstdc_leading_zeros_ui:
    case BIstdc_leading_zeros_ul:
    case BIstdc_leading_zeros_ull:
        *result = codegen_builtin_stdc_leading_zeros(ctx, expr);
        return true;

    case BI__builtin_stdc_memreverse8:
        return codegen_builtin_stdc_memreverse8(ctx, expr, result);

    case BI__builtin_stdc_trailing_ones:
    case BIstdc_trailing_ones_uc:
    case BIstdc_trailing_ones_us:
    case BIstdc_trailing_ones_ui:
    case BIstdc_trailing_ones_ul:
    case BIstdc_trailing_ones_ull:
        *result = codegen_builtin_stdc_trailing_ones(ctx, expr);
        return true;

    case BI__builtin_stdc_trailing_zeros:
    case BIstdc_trailing_zeros_uc:
    case BIstdc_trailing_zeros_us:
    case BIstdc_trailing_zeros_ui:
    case BIstdc_trailing_zeros_ul:
    case BIstdc_trailing_zeros_ull:
        *result = codegen_builtin_stdc_trailing_zeros(ctx, expr);
        return true;

    case BI__builtin_subcb:
    case BI__builtin_subcs:
    case BI__builtin_subc:
    case BI__builtin_subcl:
    case BI__builtin_subcll:
        *result = codegen_builtin_subc(ctx, expr);
        return true;

    case BI__sync_add_and_fetch:
    case BI__sync_add_and_fetch_1:
    case BI__sync_add_and_fetch_2:
    case BI__sync_add_and_fetch_4:
    case BI__sync_add_and_fetch_8:
    case BI__sync_add_and_fetch_16:
        *result = codegen_builtin_sync_add_and_fetch(ctx, expr);
        return true;

    case BI__sync_and_and_fetch:
    case BI__sync_and_and_fetch_1:
    case BI__sync_and_and_fetch_2:
    case BI__sync_and_and_fetch_4:
    case BI__sync_and_and_fetch_8:
    case BI__sync_and_and_fetch_16:
        *result = codegen_builtin_sync_and_and_fetch(ctx, expr);
        return true;

    case BI__sync_bool_compare_and_swap:
    case BI__sync_bool_compare_and_swap_1:
    case BI__sync_bool_compare_and_swap_2:
    case BI__sync_bool_compare_and_swap_4:
    case BI__sync_bool_compare_and_swap_8:
    case BI__sync_bool_compare_and_swap_16:
        *result = codegen_builtin_sync_bool_compare_and_swap(ctx, expr);
        return true;

    case BI__sync_fetch_and_add:
    case BI__sync_fetch_and_add_1:
    case BI__sync_fetch_and_add_2:
    case BI__sync_fetch_and_add_4:
    case BI__sync_fetch_and_add_8:
    case BI__sync_fetch_and_add_16:
        *result = codegen_builtin_sync_fetch_and_add(ctx, expr);
        return true;

    case BI__sync_fetch_and_and:
    case BI__sync_fetch_and_and_1:
    case BI__sync_fetch_and_and_2:
    case BI__sync_fetch_and_and_4:
    case BI__sync_fetch_and_and_8:
    case BI__sync_fetch_and_and_16:
        *result = codegen_builtin_sync_fetch_and_and(ctx, expr);
        return true;

    case BI__sync_fetch_and_max:
    case BI__sync_fetch_and_umax:
        *result = codegen_builtin_sync_fetch_and_max(ctx, expr);
        return true;

    case BI__sync_fetch_and_min:
    case BI__sync_fetch_and_umin:
        *result = codegen_builtin_sync_fetch_and_min(ctx, expr);
        return true;

    case BI__sync_fetch_and_nand:
    case BI__sync_fetch_and_nand_1:
    case BI__sync_fetch_and_nand_2:
    case BI__sync_fetch_and_nand_4:
    case BI__sync_fetch_and_nand_8:
    case BI__sync_fetch_and_nand_16:
        *result = codegen_builtin_sync_fetch_and_nand(ctx, expr);
        return true;

    case BI__sync_fetch_and_or:
    case BI__sync_fetch_and_or_1:
    case BI__sync_fetch_and_or_2:
    case BI__sync_fetch_and_or_4:
    case BI__sync_fetch_and_or_8:
    case BI__sync_fetch_and_or_16:
        *result = codegen_builtin_sync_fetch_and_or(ctx, expr);
        return true;

    case BI__sync_fetch_and_sub:
    case BI__sync_fetch_and_sub_1:
    case BI__sync_fetch_and_sub_2:
    case BI__sync_fetch_and_sub_4:
    case BI__sync_fetch_and_sub_8:
    case BI__sync_fetch_and_sub_16:
        *result = codegen_builtin_sync_fetch_and_sub(ctx, expr);
        return true;

    case BI__sync_fetch_and_xor:
    case BI__sync_fetch_and_xor_1:
    case BI__sync_fetch_and_xor_2:
    case BI__sync_fetch_and_xor_4:
    case BI__sync_fetch_and_xor_8:
    case BI__sync_fetch_and_xor_16:
        *result = codegen_builtin_sync_fetch_and_xor(ctx, expr);
        return true;

    case BI__sync_lock_release:
    case BI__sync_lock_release_1:
    case BI__sync_lock_release_2:
    case BI__sync_lock_release_4:
    case BI__sync_lock_release_8:
    case BI__sync_lock_release_16:
        codegen_builtin_sync_lock_release(ctx, expr);
        *result = (struct HirValue){};
        return true;

    case BI__sync_lock_test_and_set:
    case BI__sync_lock_test_and_set_1:
    case BI__sync_lock_test_and_set_2:
    case BI__sync_lock_test_and_set_4:
    case BI__sync_lock_test_and_set_8:
    case BI__sync_lock_test_and_set_16:
    case BI__sync_swap:
    case BI__sync_swap_1:
    case BI__sync_swap_2:
    case BI__sync_swap_4:
    case BI__sync_swap_8:
    case BI__sync_swap_16:
        *result = codegen_builtin_sync_lock_test_and_set(ctx, expr);
        return true;

    case BI__sync_nand_and_fetch:
    case BI__sync_nand_and_fetch_1:
    case BI__sync_nand_and_fetch_2:
    case BI__sync_nand_and_fetch_4:
    case BI__sync_nand_and_fetch_8:
    case BI__sync_nand_and_fetch_16:
        *result = codegen_builtin_sync_nand_and_fetch(ctx, expr);
        return true;

    case BI__sync_or_and_fetch:
    case BI__sync_or_and_fetch_1:
    case BI__sync_or_and_fetch_2:
    case BI__sync_or_and_fetch_4:
    case BI__sync_or_and_fetch_8:
    case BI__sync_or_and_fetch_16:
        *result = codegen_builtin_sync_or_and_fetch(ctx, expr);
        return true;

    case BI__sync_sub_and_fetch:
    case BI__sync_sub_and_fetch_1:
    case BI__sync_sub_and_fetch_2:
    case BI__sync_sub_and_fetch_4:
    case BI__sync_sub_and_fetch_8:
    case BI__sync_sub_and_fetch_16:
        *result = codegen_builtin_sync_sub_and_fetch(ctx, expr);
        return true;

    case BI__sync_synchronize:
        hir_emit_fence(&ctx->builder, MIR_ATOMIC_SEQ_CST);
        *result = (struct HirValue){};
        return true;

    case BI__sync_val_compare_and_swap:
    case BI__sync_val_compare_and_swap_1:
    case BI__sync_val_compare_and_swap_2:
    case BI__sync_val_compare_and_swap_4:
    case BI__sync_val_compare_and_swap_8:
    case BI__sync_val_compare_and_swap_16:
        *result = codegen_builtin_sync_val_compare_and_swap(ctx, expr);
        return true;

    case BI__sync_xor_and_fetch:
    case BI__sync_xor_and_fetch_1:
    case BI__sync_xor_and_fetch_2:
    case BI__sync_xor_and_fetch_4:
    case BI__sync_xor_and_fetch_8:
    case BI__sync_xor_and_fetch_16:
        *result = codegen_builtin_sync_xor_and_fetch(ctx, expr);
        return true;

    case BI__builtin_tanf:
    case BI__builtin_tan:
    case BI__builtin_tanl:
    case BI__builtin_tanf16:
    case BI__builtin_tanf128:
    case BItanf:
    case BItan:
    case BItanl:
        *result = codegen_builtin_tan(ctx, expr);
        return true;

    case BI__builtin_tanhf:
    case BI__builtin_tanh:
    case BI__builtin_tanhl:
    case BI__builtin_tanhf16:
    case BI__builtin_tanhf128:
    case BItanhf:
    case BItanh:
    case BItanhl:
        *result = codegen_builtin_tanh(ctx, expr);
        return true;

    case BI__tanpif:
    case BI__tanpi:
        return false;

    case BI__builtin_tgammaf:
    case BI__builtin_tgamma:
    case BI__builtin_tgammal:
    case BI__builtin_tgammaf128:
    case BItgammaf:
    case BItgamma:
    case BItgammal:
        return false;

    case BI__builtin_trivially_relocate:
        *result = codegen_builtin_trivially_relocate(ctx, expr);
        return true;

    case BI__builtin_truncf:
    case BI__builtin_trunc:
    case BI__builtin_truncl:
    case BI__builtin_truncf16:
    case BI__builtin_truncf128:
    case BItruncf:
    case BItrunc:
    case BItruncl: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr(ctx, arg);
        *result = hir_emit_trunc(&ctx->builder, value);
        return true;
    }

    case BI__builtin_unreachable:
        hir_emit_unreachable(&ctx->builder);
        *result = (struct HirValue){};
        return true;

    case BI__builtin_va_copy: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue dst = codegen_lvalue(ctx, arg1).addr;
        struct HirValue src = codegen_lvalue(ctx, arg2).addr;
        hir_emit_va_copy(&ctx->builder, dst, src);
        *result = (struct HirValue){};
        return true;
    }

    case BI__builtin_va_end: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue ptr = codegen_lvalue(ctx, arg).addr;
        hir_emit_va_end(&ctx->builder, ptr);
        *result = (struct HirValue){};
        return true;
    }

    case BI__builtin___fprintf_chk:
    case BI__builtin___memccpy_chk:
    case BI__builtin___mempcpy_chk:
    case BI__builtin___printf_chk:
    case BI__builtin___snprintf_chk:
    case BI__builtin___sprintf_chk:
    case BI__builtin___stpcpy_chk:
    case BI__builtin___stpncpy_chk:
    case BI__builtin___strcat_chk:
    case BI__builtin___strcpy_chk:
    case BI__builtin___strlcat_chk:
    case BI__builtin___strlcpy_chk:
    case BI__builtin___strncat_chk:
    case BI__builtin___strncpy_chk:
    case BI__builtin___vfprintf_chk:
    case BI__builtin___vprintf_chk:
    case BI__builtin___vsnprintf_chk:
    case BI__builtin___vsprintf_chk:
    case BI__builtin_wmemcpy:
    case BIwmemcpy:
    case BI__builtin_wmemmove:
    case BIwmemmove:
    case BI__builtin_abort:
    case BIabort:
    case BIaligned_alloc:
    case BI__builtin_calloc:
    case BIcalloc:
    case BIexit:
    case BI_Exit:
    case BI__builtin_free:
    case BIfopen:
    case BI__builtin_fprintf:
    case BIfprintf:
    case BIfread:
    case BIfree:
    case BI__builtin_fscanf:
    case BIfscanf:
    case BIfwrite:
    case BIgetcontext:
    case BI__builtin_index:
    case BIisalnum:
    case BIisalpha:
    case BIisblank:
    case BIiscntrl:
    case BIisdigit:
    case BIisgraph:
    case BIislower:
    case BIisprint:
    case BIispunct:
    case BIisspace:
    case BIisupper:
    case BIisxdigit:
    case BIlongjmp:
    case BI__builtin_malloc:
    case BImalloc:
    case BI__builtin_printf:
    case BIprintf:
    case BI__builtin_realloc:
    case BIrealloc:
    case BI__builtin_rindex:
    case BIsavectx:
    case BI__builtin_scanf:
    case BIscanf:
    case BIsetjmp:
    case BI_setjmp:
    case BIsigsetjmp:
    case BI__sigsetjmp:
    case BI__builtin_snprintf:
    case BIsnprintf:
    case BI__builtin_sprintf:
    case BIsprintf:
    case BI__builtin_sscanf:
    case BIsscanf:
    case BI__builtin_stpcpy:
    case BI__builtin_stpncpy:
    case BI__builtin_strcasecmp:
    case BI__builtin_strcat:
    case BIstrcat:
    case BI__builtin_strcpy:
    case BIstrcpy:
    case BI__builtin_strcspn:
    case BIstrcspn:
    case BI__builtin_strdup:
    case BIstrerror:
    case BI__builtin_strncasecmp:
    case BI__builtin_strncat:
    case BIstrncat:
    case BI__builtin_strncpy:
    case BIstrncpy:
    case BI__builtin_strndup:
    case BI__builtin_strpbrk:
    case BIstrpbrk:
    case BI__builtin_strrchr:
    case BIstrrchr:
    case BI__builtin_strspn:
    case BIstrspn:
    case BI__builtin_strstr:
    case BIstrstr:
    case BIstrtod:
    case BIstrtof:
    case BIstrtok:
    case BIstrtol:
    case BIstrtold:
    case BIstrtoll:
    case BIstrtoul:
    case BIstrtoull:
    case BIstrxfrm:
    case BItolower:
    case BItoupper:
    case BIumask:
    case BI__builtin_vfprintf:
    case BIvfprintf:
    case BIvfork:
    case BI__builtin_vfscanf:
    case BIvfscanf:
    case BI__builtin_vprintf:
    case BIvprintf:
    case BI__builtin_vscanf:
    case BIvscanf:
    case BI__builtin_vsnprintf:
    case BIvsnprintf:
    case BI__builtin_vsprintf:
    case BIvsprintf:
    case BI__builtin_vsscanf:
    case BIvsscanf:
        return false;
    }
}

static struct HirValue codegen_shuffle_vector(struct codegen *ctx, struct ShuffleVectorExpr *expr)
{
    struct HirValue lhs = codegen_expr(ctx, expr->LHS);
    struct HirValue rhs = codegen_expr(ctx, expr->RHS);

    if (expr->count == 0)
        return hir_emit_vec_shuffle_dynamic(&ctx->builder, lhs, rhs);

    return hir_emit_vec_shuffle(&ctx->builder, lhs, rhs, expr->indices, expr->count);
}

static struct HirValue codegen_convert_vector(struct codegen *ctx, struct ConvertVectorExpr *expr)
{
    struct HirValue value = codegen_expr(ctx, expr->sub);
    struct HirType *type = codegen_type(ctx, expr->type->base);

    struct Type *src = GetScalarType(expr->sub->type->base);
    struct Type *dst = GetScalarType(expr->type->base);

    if (IsBoolType(dst)) {
        if (IsBoolType(src))
            return value;

        struct HirValue zero = hir_emit_zero(ctx->module, value.type);
        return hir_emit_vec_ne(&ctx->builder, value, zero, type);
    }

    if (IsBoolType(src))
        return IsFloatingType(dst) ? hir_emit_bool_to_float(&ctx->builder, value, type)
                                   : hir_emit_bool_to_int(&ctx->builder, value, type);

    if (IsFloatingType(src))
        return IsFloatingType(dst) ? hir_emit_floating(&ctx->builder, value, type)
                                   : hir_emit_float_to_int(&ctx->builder, value, type);

    return IsFloatingType(dst) ? hir_emit_int_to_float(&ctx->builder, value, type)
                               : hir_emit_integral(&ctx->builder, value, type);
}

static struct HirValue codegen_conditional_expr(struct codegen *ctx, struct Expr *expr)
{
    struct Type *canon = type_canonical(expr->type->base);
    switch (expr->kind) {
    case ConditionalExpr: {
        auto derived = container_of(expr, struct ConditionalExpr, expr);

        struct Type *CondTy = type_canonical(derived->Cond->type->base);
        if (IsVectorType(CondTy)) {
            struct HirValue cond = codegen_expr(ctx, derived->Cond);
            struct HirValue lhs = codegen_expr(ctx, derived->LHS);
            struct HirValue rhs = codegen_expr(ctx, derived->RHS);
            return hir_emit_vec_ternary(&ctx->builder, cond, lhs, rhs);
        }

        bool cond;
        if (expr_evaluate_bool(ctx->ast, derived->Cond, &cond))
            return codegen_expr(ctx, cond ? derived->LHS : derived->RHS);

        struct ExprConstant *LHS = expr_evaluate(ctx->ast, derived->LHS);
        struct ExprConstant *RHS = expr_evaluate(ctx->ast, derived->RHS);

        if (!IsComplexType(canon) && IsCompileTimeConstant(LHS) && IsCompileTimeConstant(RHS)) {
            struct HirValue cond = codegen_expr_to_bool(ctx, derived->Cond);
            (void)hir_emit_bool_to_int(&ctx->builder, cond, hir_type_i64());

            struct HirValue lhs = codegen_expr(ctx, derived->LHS);
            struct HirValue rhs = codegen_expr(ctx, derived->RHS);
            return hir_emit_select(&ctx->builder, cond, lhs, rhs);
        }

        struct MirBlock *bb_then = hir_block_new(&ctx->builder);
        struct MirBlock *bb_else = hir_block_new(&ctx->builder);
        struct MirBlock *bb_cont = hir_block_new(&ctx->builder);
        codegen_branch_expr(ctx, derived->Cond, bb_then, bb_else);

        struct HirValue lhs = {};
        struct MirBlock *lhs_from = nullptr;

        if (!list_empty(&bb_then->preds)) {
            hir_builder_append(&ctx->builder, bb_then);
            lhs = codegen_expr(ctx, derived->LHS);
            lhs_from = ctx->builder.builder.current;
            hir_emit_br(&ctx->builder, bb_cont);
        }

        struct HirValue rhs = {};
        struct MirBlock *rhs_from = nullptr;

        if (!list_empty(&bb_else->preds)) {
            hir_builder_append(&ctx->builder, bb_else);
            rhs = codegen_expr(ctx, derived->RHS);
            rhs_from = ctx->builder.builder.current;
            hir_emit_br(&ctx->builder, bb_cont);
        }

        hir_builder_append(&ctx->builder, bb_cont);

        if (lhs_from == nullptr)
            return rhs;

        if (rhs_from == nullptr)
            return lhs;

        struct HirValue result = {};
        if (!IsVoidType(canon)) {
            struct HirType *type = codegen_type(ctx, canon);
            result = hir_emit_phi(&ctx->builder, type);
            hir_phi_add_incoming(&ctx->builder, result, lhs_from, lhs);
            hir_phi_add_incoming(&ctx->builder, result, rhs_from, rhs);
        }

        return result;
    }

    case BinaryConditionalExpr: {
        auto derived = container_of(expr, struct ConditionalExpr, expr);

        struct ExprConstant *LHS = expr_evaluate(ctx->ast, derived->LHS);
        if (IsCompileTimeConstant(LHS)) {
            struct Expr *result = !IsZeroConstant(LHS) ? derived->LHS : derived->RHS;
            return codegen_expr(ctx, result);
        }

        struct HirValue cond = codegen_expr(ctx, derived->Cond);
        struct HirValue cast = codegen_cast(ctx, cond, GetBoolType(ctx->ast)->base);

        struct MirBlock *bb_then = hir_block_new(&ctx->builder);
        struct MirBlock *bb_else = hir_block_new(&ctx->builder);
        struct MirBlock *bb_cont = hir_block_new(&ctx->builder);
        hir_emit_brif(&ctx->builder, cast, bb_then, bb_else);

        hir_builder_append(&ctx->builder, bb_then);
        struct HirValue lhs = codegen_cast(ctx, cond, derived->type->base);
        struct MirBlock *lhs_pred = ctx->builder.builder.current;
        hir_emit_br(&ctx->builder, bb_cont);

        hir_builder_append(&ctx->builder, bb_else);
        struct HirValue rhs = codegen_expr(ctx, derived->RHS);
        struct MirBlock *rhs_pred = ctx->builder.builder.current;
        hir_emit_br(&ctx->builder, bb_cont);

        hir_builder_append(&ctx->builder, bb_cont);

        struct HirValue result = {};
        if (!IsVoidType(canon)) {
            struct HirType *type = codegen_type(ctx, canon);
            result = hir_emit_phi(&ctx->builder, type);
            hir_phi_add_incoming(&ctx->builder, result, lhs_pred, lhs);
            hir_phi_add_incoming(&ctx->builder, result, rhs_pred, rhs);
        }

        return result;
    }

    default:
        unreachable();
    }
}

static struct HirValue complex_load(struct codegen *ctx, struct HirValue addr, bool ignore_real, bool ignore_imag)
{
    auto pointer = container_of(addr.type, struct HirPointerType, type);
    auto complex = container_of(pointer->pointee, struct HirComplexType, type);

    struct HirValue real = hir_emit_zero(ctx->module, complex->elem);
    struct HirValue imag = hir_emit_zero(ctx->module, complex->elem);

    if (!ignore_real) {
        struct HirValue part = hir_emit_complex_real_ptr(&ctx->builder, addr);
        real = hir_emit_load(&ctx->builder, part);
    }

    if (!ignore_imag) {
        struct HirValue part = hir_emit_complex_imag_ptr(&ctx->builder, addr);
        imag = hir_emit_load(&ctx->builder, part);
    }

    return hir_emit_complex_create(&ctx->builder, real, imag);
}

static struct HirValue codegen_complex_expr(struct codegen *ctx, struct Expr *expr, bool ignore_real, bool ignore_imag)
{
    struct QualType *canon = type_desugar(ctx->ast, expr->type);
    assert(IsComplexType(canon->base));

    expr = expr_unsugar(expr);
    switch (expr->kind) {
    case DeclRefExpr: {
        auto derived = container_of(expr, struct DeclRefExpr, expr);
        if (derived->decl->kind == VarDecl) {
            auto var = container_of(derived->decl, struct VarDecl, vdecl);
            if (var->is_constexpr)
                return codegen_constant_as(ctx, var->constant, var->type->base);

            struct QualType *type = type_desugar(ctx->ast, var->type);
            if ((type->quals & (TQ_CONST | TQ_VOLATILE)) == TQ_CONST && var->expr) {
                struct ExprConstant *constant = expr_evaluate(ctx->ast, var->expr);
                if (IsCompileTimeConstant(constant))
                    return codegen_constant_as(ctx, constant, var->type->base);
            }
        }
        break;
    }

    case MemberExpr: {
        struct ExprConstant *constant = expr_evaluate(ctx->ast, expr);
        if (IsCompileTimeConstant(constant))
            return codegen_constant_as(ctx, constant, expr->type->base);

        break;
    }

    case ArraySubscriptExpr:
    case CompoundLiteralExpr:
        break;

    case ImplicitValueInitExpr:
        return hir_emit_zero(ctx->module, codegen_type(ctx, canon->base));

    case InitListExpr: {
        auto derived = container_of(expr, struct InitListExpr, expr);
        if (list_is_singular(&derived->inits)) {
            auto init = list_first_entry(&derived->inits, struct Expr, node);
            return codegen_complex_expr(ctx, init, false, false);
        }

        if (list_empty(&derived->inits))
            return hir_emit_zero(ctx->module, codegen_type(ctx, canon->base));

        auto first = list_first_entry(&derived->inits, struct Expr, node);
        auto second = list_next_entry(first, node);
        struct HirValue real = codegen_expr(ctx, first);
        struct HirValue imag = codegen_expr(ctx, second);
        return hir_emit_complex_create(&ctx->builder, real, imag);
    }

    case CStyleCastExpr:
    case ImplicitCastExpr: {
        auto derived = container_of(expr, struct CastExpr, expr);

        struct Type *src = type_canonical(derived->sub->type->base);
        if (IsComplexType(src)) {
            struct HirValue value = codegen_complex_expr(ctx, derived->sub, ignore_real, ignore_imag);
            return codegen_complex_cast(ctx, value, canon->base);
        }

        struct HirValue value = codegen_expr(ctx, derived->sub);
        return codegen_cast(ctx, value, canon->base);
    }

    case UnaryExpr: {
        auto derived = container_of(expr, struct UnaryExpr, expr);
        if (derived->opcode == UE_Deref) {
            struct HirValue addr = codegen_expr(ctx, derived->sub);
            if (canon->quals & TQ_VOLATILE) {
                ignore_real = false;
                ignore_imag = false;
            }
            return complex_load(ctx, addr, ignore_real, ignore_imag);
        }
        return codegen_unary(ctx, derived);
    }

    case BinaryExpr: {
        auto derived = container_of(expr, struct BinaryExpr, expr);
        if (derived->opcode == BE_Comma) {
            codegen_ignored_expr(ctx, derived->LHS);
            return codegen_complex_expr(ctx, derived->RHS, ignore_real, ignore_imag);
        }

        return codegen_binary(ctx, derived);
    }

    case CompoundAssignExpr: {
        auto derived = container_of(expr, struct CompoundAssignExpr, expr);
        return codegen_compound_assign(ctx, derived);
    }

    case ConditionalExpr:
    case BinaryConditionalExpr:
        return codegen_conditional_expr(ctx, expr);

    case StmtExpr: {
        auto derived = container_of(expr, struct StmtExpr, expr);
        struct HirValue value = codegen_stmt_expr(ctx, derived);
        struct HirValue addr = hir_emit_alloca(&ctx->builder, codegen_type(ctx, derived->type->base));
        lvalue_store(ctx, lvalue_new(addr, nullptr), value);
        return complex_load(ctx, addr, ignore_real, ignore_imag);
    }

    case CallExpr: {
        auto derived = container_of(expr, struct CallExpr, expr);
        struct HirValue result;
        if (codegen_builtin_expr(ctx, derived, &result))
            return result;

        return codegen_call(ctx, derived);
    }

    case VaArgExpr: {
        auto derived = container_of(expr, struct VaArgExpr, expr);
        struct HirValue addr = codegen_lvalue(ctx, derived->sub).addr;
        struct HirType *type = codegen_type(ctx, derived->type->base);
        return hir_emit_va_arg(&ctx->builder, addr, type);
    }

    default:
        unreachable();
    }

    struct HirValue addr = codegen_lvalue(ctx, expr).addr;
    if (canon->quals & TQ_VOLATILE) {
        ignore_real = false;
        ignore_imag = false;
    }

    return complex_load(ctx, addr, ignore_real, ignore_imag);
}

static struct HirValue codegen_vector_init(struct codegen *ctx, struct InitListExpr *expr)
{
    struct HirType *type = codegen_type(ctx, expr->type->base);
    auto vector = container_of(type, struct HirVectorType, type);

    u32 index = 0;
    struct HirValue result = hir_emit_poison(ctx->module, type);

    struct Expr *it;
    list_for_each_entry (it, &expr->inits, node) {
        struct HirValue value = codegen_expr(ctx, it);
        if (hir_type_is_vector(value.type)) {
            s32 *mask = arena_bump(&ctx->arena, vector->count * sizeof(s32));
            for (u32 i = 0; i < vector->count; i++)
                mask[i] = i;

            // note: only the {v} form reaches here, so result is still poison.
            value = hir_emit_vec_shuffle(&ctx->builder, value, result, mask, vector->count);
            return hir_emit_vec_shuffle(&ctx->builder, value, result, mask, vector->count);
        }

        struct HirValue lane = hir_emit_integer(ctx->module, hir_type_i32(), u64_to_mpi(index++));
        result = hir_emit_vec_insert(&ctx->builder, result, value, lane);
    }

    while (index < vector->count) {
        struct HirValue lane = hir_emit_integer(ctx->module, hir_type_i32(), u64_to_mpi(index++));
        result = hir_emit_vec_insert(&ctx->builder, result, hir_emit_zero(ctx->module, vector->elem), lane);
    }

    return result;
}

static struct HirValue codegen_scalar_expr(struct codegen *ctx, struct Expr *expr)
{
    struct Type *canon = type_canonical(expr->type->base);
    assert(!IsAggregateType(canon) && !IsComplexType(canon));

    expr = expr_unsugar(expr);

    switch (expr->kind) {
    case StmtExpr: {
        auto derived = container_of(expr, struct StmtExpr, expr);
        if (IsVoidType(derived->type->base)) {
            codegen_stmt_expr(ctx, derived);
            return (struct HirValue){};
        }

        struct HirValue result = codegen_stmt_expr(ctx, derived);
        struct HirValue alloca = hir_emit_alloca(&ctx->builder, codegen_type(ctx, derived->type->base));
        lvalue_store(ctx, lvalue_new(alloca, nullptr), result);
        return lvalue_load(ctx, lvalue_new(alloca, nullptr));
    }

    case CompoundLiteralExpr:
        return codegen_expr_load(ctx, expr);

    case ImplicitValueInitExpr:
        return codegen_zero(ctx, expr->type->base);

    case InitListExpr: {
        auto derived = container_of(expr, struct InitListExpr, expr);
        if (IsVectorType(canon))
            return codegen_vector_init(ctx, derived);

        if (list_is_singular(&derived->inits)) {
            auto init = list_first_entry(&derived->inits, struct Expr, node);
            return codegen_expr(ctx, init);
        }

        assert(list_empty(&derived->inits));
        return codegen_zero(ctx, derived->type->base);
    }

    case OffsetOfExpr: {
        auto derived = container_of(expr, struct OffsetOfExpr, expr);
        return codegen_offsetof_expr(ctx, derived);
    }

    case UnaryExprOrTypeTraitExpr: {
        auto derived = container_of(expr, struct UnaryExprOrTypeTraitExpr, expr);
        struct QualType *type = derived->SubType ? derived->SubType : derived->SubExpr->type;
        size_t value = derived->IsSizeof ? type_sizeof(ctx->ast, type->base) : type_alignof(ctx->ast, type->base);
        return codegen_iconst(ctx, derived->type->base, u64_to_mpi(value));
    }

    case CStyleCastExpr:
    case ImplicitCastExpr: {
        auto derived = container_of(expr, struct CastExpr, expr);

        if (IsVoidType(derived->type->base)) {
            codegen_ignored_expr(ctx, derived->sub);
            return (struct HirValue){};
        }

        if (derived->opcode == CE_ArrayToPointerDecay) {
            struct HirValue value = codegen_lvalue(ctx, derived->sub).addr;
            struct HirValue index = codegen_iconst(ctx, GetIntPtrType(ctx->ast)->base, u64_to_mpi(0));
            return hir_emit_get_element(&ctx->builder, value, index);
        }

        if (derived->opcode == CE_FunctionToPointerDecay)
            return codegen_lvalue(ctx, derived->sub).addr;

        if (derived->opcode == CE_IntegralComplexToReal || derived->opcode == CE_FloatingComplexToReal) {
            struct HirValue value = codegen_complex_expr(ctx, derived->sub, false, true);
            return codegen_cast(ctx, value, derived->type->base);
        }

        struct HirValue value = codegen_expr(ctx, derived->sub);
        if (derived->opcode == CE_VectorSplat) {
            struct HirType *type = codegen_type(ctx, canon);
            return hir_emit_vec_splat(&ctx->builder, value, type);
        }

        struct Type *src = type_canonical(derived->sub->type->base);
        if (derived->opcode == CE_BitCast && IsVectorType(src) && IsVectorType(canon)) {
            struct HirType *type = codegen_type(ctx, canon);
            return hir_emit_bitcast(&ctx->builder, value, type);
        }

        return codegen_cast(ctx, value, derived->type->base);
    }

    case BoolLiteralExpr: {
        auto derived = container_of(expr, struct BoolLiteral, expr);
        return hir_emit_bool(ctx->module, derived->value);
    }

    case CharacterLiteral: {
        auto derived = container_of(expr, struct CharacterLiteral, expr);
        return codegen_iconst(ctx, derived->type->base, u64_to_mpi(derived->value));
    }

    case FloatingLiteral: {
        auto derived = container_of(expr, struct FloatingLiteral, expr);
        return codegen_fconst(ctx, derived->type->base, derived->value);
    }

    case NullptrLiteralExpr:
        return hir_emit_zero(ctx->module, codegen_type(ctx, expr->type->base));

    case CompoundAssignExpr: {
        auto derived = container_of(expr, struct CompoundAssignExpr, expr);
        return codegen_compound_assign(ctx, derived);
    }

    case MemberExpr: {
        struct ExprConstant *constant = expr_evaluate(ctx->ast, expr);
        if (IsCompileTimeConstant(constant))
            return codegen_constant_as(ctx, constant, expr->type->base);

        return codegen_expr_load(ctx, expr);
    }

    case StringLiteral:
    case PredefinedExpr:
        return codegen_lvalue(ctx, expr).addr;

    case IntegerLiteral: {
        auto derived = container_of(expr, struct IntegerLiteral, expr);
        return codegen_iconst(ctx, derived->type->base, derived->value.mpi);
    }

    case ConditionalExpr:
    case BinaryConditionalExpr:
        return codegen_conditional_expr(ctx, expr);

    case DeclRefExpr: {
        auto derived = container_of(expr, struct DeclRefExpr, expr);

        struct ValueDecl *decl = derived->decl;
        if (decl->kind == VarDecl) {
            auto var = container_of(decl, struct VarDecl, vdecl);
            if (var->is_constexpr)
                return codegen_constant_as(ctx, var->constant, var->type->base);

            struct QualType *type = type_desugar(ctx->ast, var->type);
            if ((type->quals & (TQ_CONST | TQ_VOLATILE)) == TQ_CONST && var->expr) {
                struct ExprConstant *constant = expr_evaluate(ctx->ast, var->expr);
                if (IsCompileTimeConstant(constant))
                    return codegen_constant_as(ctx, constant, var->type->base);
            }

            return codegen_expr_load(ctx, expr);
        }

        if (decl->kind == ParmVarDecl)
            return codegen_expr_load(ctx, expr);

        if (decl->kind == EnumConstantDecl) {
            auto derived = container_of(decl, struct EnumConstantDecl, decl);
            struct IntegerConstant *integral = derived->constant;
            return codegen_iconst(ctx, derived->type->base, integral->value.mpi);
        }

        unreachable();
    }

    case ArraySubscriptExpr: {
        auto derived = container_of(expr, struct ArraySubscriptExpr, expr);

        struct Type *LT = type_canonical(derived->LHS->type->base);
        if (IsVectorType(LT)) {
            struct HirValue value = codegen_expr(ctx, derived->LHS);
            struct HirValue index = codegen_expr(ctx, derived->RHS);
            return hir_emit_vec_extract(&ctx->builder, value, index);
        }

        return codegen_expr_load(ctx, expr);
    }

    case UnaryExpr: {
        auto derived = container_of(expr, struct UnaryExpr, expr);
        return codegen_unary(ctx, derived);
    }

    case VaArgExpr: {
        auto derived = container_of(expr, struct VaArgExpr, expr);
        struct HirValue addr = codegen_lvalue(ctx, derived->sub).addr;
        struct HirType *type = codegen_type(ctx, derived->type->base);
        return hir_emit_va_arg(&ctx->builder, addr, type);
    }

    case ConvertVectorExpr: {
        auto derived = container_of(expr, struct ConvertVectorExpr, expr);
        return codegen_convert_vector(ctx, derived);
    }

    case ShuffleVectorExpr: {
        auto derived = container_of(expr, struct ShuffleVectorExpr, expr);
        return codegen_shuffle_vector(ctx, derived);
    }

    case BinaryExpr: {
        auto derived = container_of(expr, struct BinaryExpr, expr);
        return codegen_binary(ctx, derived);
    }

    case CallExpr: {
        auto derived = container_of(expr, struct CallExpr, expr);

        struct HirValue result;
        if (codegen_builtin_expr(ctx, derived, &result))
            return result;

        return codegen_call(ctx, derived);
    }

    default:
        unreachable();
    }
}

struct HirValue codegen_expr(struct codegen *ctx, struct Expr *expr)
{
    struct Type *canon = type_canonical(expr->type->base);
    if (IsAtomicType(canon)) {
        auto atomic = container_of(canon, struct AtomicType, type);
        canon = type_canonical(atomic->value->base);
    }

    if (IsComplexType(canon))
        return codegen_complex_expr(ctx, expr, false, false);

    if (IsAggregateType(canon)) {
        struct HirType *type = codegen_type(ctx, expr->type->base);
        struct HirValue addr = hir_emit_alloca(&ctx->builder, type);

        struct AggValueSlot slot;
        value_slot_init(&slot, addr, false);

        codegen_aggregate_expr(ctx, expr, &slot);
        return addr;
    }

    assert(IsVoidType(canon) || IsScalarType(canon) || IsVectorType(canon));
    return codegen_scalar_expr(ctx, expr);
}

void codegen_ignored_expr(struct codegen *ctx, struct Expr *expr)
{
    if (IsLValueExpr(expr)) {
        codegen_lvalue(ctx, expr);
        return;
    }

    struct Type *canon = type_canonical(expr->type->base);
    if (IsAtomicType(canon)) {
        auto atomic = container_of(canon, struct AtomicType, type);
        canon = type_canonical(atomic->value->base);
    }

    if (IsComplexType(canon)) {
        codegen_complex_expr(ctx, expr, true, true);
        return;
    }

    if (IsAggregateType(canon)) {
        struct AggValueSlot slot;
        value_slot_ignore(&slot);
        codegen_aggregate_expr(ctx, expr, &slot);
        return;
    }

    assert(IsVoidType(canon) || IsScalarType(canon) || IsVectorType(canon));
    codegen_scalar_expr(ctx, expr);
}

static struct HirValue codegen_constant_as(struct codegen *ctx, struct ExprConstant *constant, struct Type *type)
{
    struct Type *canon = type_canonical(type);
    if (IsAtomicType(canon)) {
        auto atomic = container_of(canon, struct AtomicType, type);
        return codegen_constant_as(ctx, constant, atomic->value->base);
    }

    switch (constant->kind) {
    case InvalidConstant:
        unreachable();

    case VectorConstant: {
        auto derived = container_of(constant, struct VectorConstant, constant);

        auto vector = container_of(canon, struct VectorType, type);
        struct HirValue *elems = arena_bump(&ctx->arena, derived->count * sizeof(struct HirValue));

        for (size_t i = 0; i < derived->count; i++)
            elems[i] = codegen_constant_as(ctx, derived->elems[i], vector->elem->base);

        return hir_emit_vector(ctx->module, codegen_type(ctx, canon), elems);
    }

    case IntegerConstant: {
        auto derived = container_of(constant, struct IntegerConstant, constant);

        if (!mps_sign(derived->value))
            return codegen_zero(ctx, canon);

        struct mps ivalue = derived->value;
        return codegen_iconst(ctx, canon, ivalue.mpi);
    }

    case FloatingConstant: {
        auto derived = container_of(constant, struct FloatingConstant, constant);
        return codegen_fconst(ctx, canon, derived->value);
    }

    case ComplexIntegerConstant: {
        auto derived = container_of(constant, struct ComplexIntegerConstant, constant);
        auto complex = container_of(canon, struct ComplexType, type);
        struct Type *elem = complex->elem->base;
        struct HirValue real = codegen_iconst(ctx, elem, derived->real.mpi);
        struct HirValue imag = codegen_iconst(ctx, elem, derived->imag.mpi);
        return hir_emit_complex(ctx->module, real, imag);
    }

    case ComplexFloatingConstant: {
        auto derived = container_of(constant, struct ComplexFloatingConstant, constant);
        auto complex = container_of(canon, struct ComplexType, type);
        struct Type *elem = complex->elem->base;
        struct HirValue real = codegen_fconst(ctx, elem, derived->real);
        struct HirValue imag = codegen_fconst(ctx, elem, derived->imag);
        return hir_emit_complex(ctx->module, real, imag);
    }

    case ArrayConstant: {
        auto derived = container_of(constant, struct ArrayConstant, constant);
        auto array = container_of(canon, struct IncompleteArrayType, type);

        size_t num_elems = derived->count;
        struct Type *elem = array->elem->base;

        size_t count = num_elems;
        if (IsConstantArrayType(canon)) {
            auto arr_ty = container_of(canon, struct ConstantArrayType, type);
            count = arr_ty->size;
        }

        struct HirValue *elems = arena_bump(&ctx->arena, num_elems * sizeof(struct HirValue));
        for (size_t i = 0; i < num_elems; i++) {
            elems[i] = codegen_constant_as(ctx, derived->elems[i], elem);
        }

        struct HirType *elem_ty = codegen_type(ctx, elem);
        struct HirType *array_ty = hir_type_array(ctx->module, elem_ty, count);
        return hir_emit_array(ctx->module, array_ty, elems, num_elems);
    }

    case UnionConstant: {
        auto derived = container_of(constant, struct UnionConstant, constant);
        assert(IsRecordType(canon));

        struct FieldDecl *decl = derived->field;
        if (!decl)
            return codegen_zero(ctx, canon);

        struct HirValue field = codegen_constant_as(ctx, derived->member, decl->type->base);
        return hir_emit_union(ctx->module, codegen_type(ctx, canon), field);
    }

    case StructConstant: {
        auto derived = container_of(constant, struct StructConstant, constant);

        auto record_ty = container_of(canon, struct RecordType, type);
        struct RecordDecl *record = type_record_decl(record_ty);

        struct HirValue *fields = arena_bump(&ctx->arena, record->num_fields * sizeof(struct HirValue));

        struct ValueDecl *it = nullptr;
        while ((it = record_next(it, record))) {
            if (it->kind == FieldDecl) {
                auto field = container_of(it, struct FieldDecl, vdecl);
                fields[field->index] = codegen_constant_as(ctx, derived->fields[field->index], field->type->base);
            }
        }

        struct HirType *hir_type = codegen_type(ctx, canon);
        return hir_emit_struct(ctx->module, hir_type, fields);
    }

    case LValueConstant: {
        auto derived = container_of(constant, struct LValueConstant, constant);
        if (derived->decl)
            return codegen_decl_addr(ctx, derived->decl, derived->offset);

        if (derived->expr)
            return codegen_array_address(ctx, derived->expr, derived->offset);

        unreachable();
    }
    }
}

struct HirValue codegen_constexpr(struct codegen *ctx, struct Expr *expr)
{
    struct ExprConstant *constant = expr_evaluate(ctx->ast, expr);
    return codegen_constant_as(ctx, constant, expr->type->base);
}

struct HirValue codegen_expr_to_bool(struct codegen *ctx, struct Expr *expr)
{
    struct HirValue value = codegen_expr(ctx, expr);
    return codegen_cast(ctx, value, GetBoolType(ctx->ast)->base);
}
