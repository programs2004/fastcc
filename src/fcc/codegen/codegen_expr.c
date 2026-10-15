#include "codegen_expr.h"
#include "codegen_decl.h"
#include "codegen_stmt.h"
#include "codegen_type.h"

#include "align.h"

#include <assert.h>

static inline struct HirValue codegen_zero(struct codegen *ctx, struct Type *type)
{
    return hir_emit_zero(ctx->module, codegen_type(ctx, type));
}

static inline struct HirValue codegen_iconst(struct codegen *ctx, struct Type *type, struct mpi value)
{
    if (IsBoolType(type))
        return hir_emit_bool(ctx->module, mpi_to_u64(value));

    return hir_emit_integer(ctx->module, codegen_type(ctx, type), value);
}

static inline struct HirValue codegen_fconst(struct codegen *ctx, struct Type *type, struct mpf value)
{
    return hir_emit_float(ctx->module, codegen_type(ctx, type), value);
}

static inline struct HirValue codegen_add_imm(struct HirBuilder *ctx, struct HirValue lhs, u64 rhs)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue imm = hir_emit_integer(module, lhs.type, u64_to_mpi(rhs));
    return hir_emit_add(ctx, lhs, imm);
}

static inline struct HirValue codegen_mul_imm(struct HirBuilder *ctx, struct HirValue lhs, u64 rhs)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue imm = hir_emit_integer(module, lhs.type, u64_to_mpi(rhs));
    return hir_emit_mul(ctx, lhs, imm);
}

static inline struct HirValue codegen_div_imm(struct HirBuilder *ctx, struct HirValue lhs, u64 rhs)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue imm = hir_emit_integer(module, lhs.type, u64_to_mpi(rhs));
    return hir_emit_div(ctx, lhs, imm);
}

static inline struct HirValue codegen_xor_imm(struct HirBuilder *ctx, struct HirValue lhs, u64 rhs)
{
    auto module = container_of(ctx->builder.module, struct HirModule, module);
    struct HirValue imm = hir_emit_integer(module, lhs.type, u64_to_mpi(rhs));
    return hir_emit_xor(ctx, lhs, imm);
}

static struct HirValue codegen_gep_imm(struct codegen *ctx, struct HirValue ptr, size_t index)
{
    auto ptr_ty = container_of(ptr.type, struct HirPointerType, type);
    if (type_array(ptr_ty->pointee)) {
        auto array_ty = container_of(ptr_ty->pointee, struct HirArrayType, type);
        struct HirType *type = hir_type_pointer(ctx->module, array_ty->elem);
        ptr = hir_emit_bitcast(&ctx->builder, ptr, type);
    }

    if (index == 0)
        return ptr;

    struct HirValue idx = codegen_iconst(ctx, GetIntPtrType(ctx->ast)->base, u64_to_mpi(index));
    return hir_emit_ptr_stride(&ctx->builder, ptr, idx);
}

static inline void codegen_array_tail(struct codegen *ctx, struct AggValueSlot *dst, u64 lo)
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

    struct AggValueSlot slot;
    value_slot_init(&slot, result, false);
    codegen_zero_init(ctx, &slot);

    struct HirValue next = codegen_gep_imm(ctx, result, 1);
    struct HirValue cond = hir_emit_eq(&ctx->builder, next, end);

    struct MirBlock *body_pred = ctx->builder.builder.current;
    hir_emit_brif(&ctx->builder, cond, bb_cont, bb_body);

    hir_phi_add_incoming(&ctx->builder, result, init_pred, begin);
    hir_phi_add_incoming(&ctx->builder, result, body_pred, next);
    hir_builder_append(&ctx->builder, bb_cont);
}

static inline void codegen_zero_padding(struct codegen *ctx, struct AggValueSlot *slot, u64 lo, u64 hi)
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

static void codegen_aggregate_expr(struct codegen *ctx, struct Expr *expr, struct AggValueSlot *dst);

static struct HirValue codegen_scalar_expr(struct codegen *ctx, struct Expr *expr);

static struct HirValue codegen_constexpr_as(struct codegen *ctx, struct APValue *value, struct QualType *type);

static struct HirValue codegen_unpromoted(struct codegen *ctx, struct HirValue value, struct QualType *type)
{
    return hir_emit_floating(&ctx->builder, value, codegen_type(ctx, type->base));
}

static struct HirValue codegen_promoted(struct codegen *ctx, struct HirValue value, struct QualType *promotion)
{
    struct HirType *type = codegen_type(ctx, promotion->base);
    if (type_bool(value.type))
        return hir_emit_bool_to_float(&ctx->builder, value, type);

    if (type_integer(value.type))
        return hir_emit_int_to_float(&ctx->builder, value, type);

    assert(type_floating(value.type));
    return hir_emit_floating(&ctx->builder, value, type);
}

static struct HirValue codegen_promoted_expr(struct codegen *ctx, struct Expr *expr, struct QualType *promotion)
{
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
            return hir_emit_add(&ctx->builder, lhs, rhs);
        }

        case BE_Sub: {
            struct HirValue lhs = codegen_promoted_expr(ctx, derived->LHS, promotion);
            struct HirValue rhs = codegen_promoted_expr(ctx, derived->RHS, promotion);
            return hir_emit_sub(&ctx->builder, lhs, rhs);
        }

        case BE_Mul: {
            struct HirValue lhs = codegen_promoted_expr(ctx, derived->LHS, promotion);
            struct HirValue rhs = codegen_promoted_expr(ctx, derived->RHS, promotion);
            return hir_emit_mul(&ctx->builder, lhs, rhs);
        }

        case BE_Div: {
            struct HirValue lhs = codegen_promoted_expr(ctx, derived->LHS, promotion);
            struct HirValue rhs = codegen_promoted_expr(ctx, derived->RHS, promotion);
            return hir_emit_div(&ctx->builder, lhs, rhs);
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

    struct HirValue value = codegen_scalar_expr(ctx, expr);
    return codegen_promoted(ctx, value, promotion);
}

static void codegen_init_store_expr(struct codegen *ctx, struct Expr *expr, struct LValue dst, bool zeroed)
{
    if (zeroed && expr_zero(ctx->ast, expr))
        return;

    struct QualType *canon = type_canonical(ctx->ast, expr->type);
    if (IsScalarType(canon->base)) {
        struct HirValue value = codegen_scalar_expr(ctx, expr);
        lvalue_store(ctx, dst, value);
        return;
    }

    struct AggValueSlot slot;
    value_slot_init(&slot, dst.addr, false);
    slot.zeroed = zeroed;

    assert(IsAggregateType(canon->base));
    codegen_aggregate_expr(ctx, expr, &slot);
}

static void codegen_init_expr(struct codegen *ctx, struct InitListExpr *expr, struct AggValueSlot *dst)
{
    struct QualType *canon = type_canonical(ctx->ast, expr->type);
    if (IsArrayType(canon->base)) {
        size_t i = 0;
        struct Expr *it;

        list_for_each_entry (it, &expr->inits, node) {
            struct LValue elem = lvalue_new(codegen_gep_imm(ctx, dst->addr, i++), nullptr);
            codegen_init_store_expr(ctx, it, elem, dst->zeroed);
        }

        if (IsConstantArrayType(canon->base))
            codegen_array_tail(ctx, dst, i);

        return;
    }

    if (IsRecordType(canon->base)) {
        auto record_ty = type_container_of(canon, struct RecordType);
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

        u64 size = type_sizeof(ctx->ast, canon->base);
        codegen_zero_padding(ctx, dst, prev, size);
        return;
    }

    unreachable();
}

static void codegen_try_init(struct codegen *ctx, struct Expr *expr, struct AggValueSlot *dst)
{
    if (dst->zeroed || value_slot_empty(dst))
        return;

    u64 size = type_sizeof(ctx->ast, expr->type->base);
    if (size <= 16)
        return;

    size_t nonzero = expr_nonzero(ctx->ast, expr);
    if (size < nonzero * 4)
        return;

    codegen_zero_init(ctx, dst);
}

static void codegen_aggregate_store(struct codegen *ctx, struct AggValueSlot *dst, struct HirValue value)
{
    if (value_slot_empty(dst))
        return;

    auto ptr_ty = container_of(dst->addr.type, struct HirPointerType, type);
    struct HirType *type = ptr_ty->pointee;

    u64 size = ALIGN((type->size + 7) / 8, type->alignment);
    if (size > 0) {
        struct HirValue len = hir_emit_integer(ctx->module, hir_type_i64(), u64_to_mpi(size));
        hir_emit_memcpy(&ctx->builder, dst->addr, value, len);
    }
}

static void codegen_aggregate_expr(struct codegen *ctx, struct Expr *expr, struct AggValueSlot *dst)
{
    struct QualType *canon = type_canonical(ctx->ast, expr->type);
    assert(IsAggregateType(canon->base));

    expr = expr_unsugar_cast(expr);
    codegen_try_init(ctx, expr, dst);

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
        codegen_zero_init(ctx, dst);
        return;

    case InitListExpr: {
        auto derived = container_of(expr, struct InitListExpr, expr);
        value_slot_ensure(ctx, &derived->expr, dst);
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
        if (value_slot_empty(dst)) {
            struct HirValue value = codegen_call(ctx, derived);
            if (value.value->type != nullptr) {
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
    struct QualType *canon = type_canonical(ctx->ast, expr->type);
    if (IsScalarType(canon->base)) {
        struct HirValue value = codegen_scalar_expr(ctx, expr);
        hir_emit_store(&ctx->builder, dst, value);
        return;
    }

    struct AggValueSlot slot;
    value_slot_init(&slot, dst, false);

    assert(IsAggregateType(canon->base));
    codegen_aggregate_expr(ctx, expr, &slot);
}

static struct HirValue codegen_cast_to_bool(struct codegen *ctx, struct HirValue value)
{
    if (type_bool(value.type))
        return value;

    if (type_integer(value.type))
        return hir_emit_int_to_bool(&ctx->builder, value);

    if (type_floating(value.type))
        return hir_emit_float_to_bool(&ctx->builder, value);

    if (type_pointer(value.type))
        return hir_emit_ptr_to_bool(&ctx->builder, value);

    unreachable();
}

static struct HirValue codegen_int_cast(struct codegen *ctx, struct HirValue value, struct Type *to)
{
    struct HirType *type = codegen_type(ctx, to);
    return hir_emit_integral(&ctx->builder, value, type);
}

static struct HirValue codegen_cast(struct codegen *ctx, struct HirValue value, struct Type *to)
{
    to = type_desugar(to);

    if (IsVoidType(to))
        return (struct HirValue){};

    if (IsBoolType(to))
        return codegen_cast_to_bool(ctx, value);

    struct HirType *type = codegen_type(ctx, to);
    if (type_bool(value.type)) {
        if (IsIntegerType(to))
            return hir_emit_bool_to_int(&ctx->builder, value, type);

        if (IsFloatingType(to))
            return hir_emit_bool_to_float(&ctx->builder, value, type);
    }

    if (type_integer(value.type)) {
        if (IsIntegerType(to))
            return hir_emit_integral(&ctx->builder, value, type);

        if (IsFloatingType(to))
            return hir_emit_int_to_float(&ctx->builder, value, type);

        if (IsPointerType(to))
            return hir_emit_int_to_ptr(&ctx->builder, value, type);
    }

    if (type_floating(value.type)) {
        if (IsFloatingType(to))
            return hir_emit_floating(&ctx->builder, value, type);

        if (IsIntegerType(to))
            return hir_emit_float_to_int(&ctx->builder, value, type);
    }

    if (type_pointer(value.type) && IsIntegerType(to))
        return hir_emit_ptr_to_int(&ctx->builder, value, type);

    return hir_emit_bitcast(&ctx->builder, value, type);
}

static struct HirValue codegen_decl_addr(struct codegen *ctx, struct ValueDecl *decl, s64 offset)
{
    struct HirValue addr = codegen_get_value(ctx, &decl->decl);
    if (addr.value) {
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
    bool wide;
    struct sv value;
    struct HirGlobal *global;
    struct rb_node node;
};

static int string_entry_cmp(const void *key, const struct rb_node *node)
{
    const struct string_entry *a = key;
    auto b = rb_entry(node, struct string_entry, node);

    if (a->wide != b->wide)
        return a->wide - b->wide;

    return sv_strcmp(a->value, b->value);
}

static bool string_entry_less(struct rb_node *node, const struct rb_node *parent)
{
    auto entry = rb_entry(node, struct string_entry, node);
    return string_entry_cmp(entry, parent) < 0;
}

static struct string_entry *codegen_string_entry(struct codegen *ctx, struct sv value, bool wide)
{
    struct string_entry key = {.value = value, .wide = wide};
    struct rb_node *node = rb_find(&key, &ctx->strings, string_entry_cmp);
    if (node)
        return rb_entry(node, struct string_entry, node);

    struct string_entry *entry = arena_bump(&ctx->arena, sizeof *entry);
    entry->wide = wide;
    entry->value = value;
    entry->global = nullptr;

    rb_add(&entry->node, &ctx->strings, string_entry_less);
    return entry;
}

static struct HirValue codegen_string_literal(struct codegen *ctx, struct sv val, s64 offset)
{
    struct string_entry *entry = codegen_string_entry(ctx, val, false);
    if (!entry->global) {
        struct HirValue init = hir_emit_string(ctx->module, val);
        entry->global = hir_module_global(ctx->module, ".str", init.type, init, MIR_LINKAGE_LOCAL, true, true, false);
    }
    return hir_emit_global(ctx->module, entry->global, offset);
}

static struct HirValue codegen_wide_string_literal(struct codegen *ctx, struct sv val, s64 offset)
{
    struct HirType *type = codegen_type(ctx, GetWCharType(ctx->ast)->base);
    struct string_entry *entry = codegen_string_entry(ctx, val, true);
    if (entry->global)
        return hir_emit_global(ctx->module, entry->global, offset * (type->size / 8));

    struct HirValue *elems = arena_bump(&ctx->arena, val.size * sizeof(*elems));
    for (size_t i = 0; i < val.size; i++) {
        elems[i] = hir_emit_integer(ctx->module, type, u64_to_mpi(val.data[i]));
    }

    struct HirType *array_ty = hir_type_array(ctx->module, type, val.size + 1);
    struct HirValue array = hir_emit_array(ctx->module, array_ty, elems, val.size);

    entry->global = hir_module_global(ctx->module, ".str", array_ty, array, MIR_LINKAGE_LOCAL, true, true, false);
    return hir_emit_global(ctx->module, entry->global, offset * (type->size / 8));
}

struct LValue codegen_lvalue(struct codegen *ctx, struct Expr *expr)
{
    switch (expr->kind) {
    case ParenExpr: {
        auto derived = container_of(expr, struct ParenExpr, expr);
        return codegen_lvalue(ctx, derived->sub);
    }

    case CompoundLiteralExpr: {
        auto derived = container_of(expr, struct CompoundLiteralExpr, expr);
        struct HirValue alloca = hir_emit_alloca(&ctx->builder, codegen_type(ctx, derived->type->base));

        struct AggValueSlot slot;
        value_slot_init(&slot, alloca, false);
        codegen_aggregate_expr(ctx, &derived->expr, &slot);
        return lvalue_new(alloca, nullptr);
    }

    case ImplicitCastExpr:
    case CStyleCastExpr: {
        auto derived = container_of(expr, struct CastExpr, expr);
        if (derived->opcode == CE_ArrayToPointerDecay)
            return lvalue_new(codegen_scalar_expr(ctx, &derived->expr), nullptr);

        return codegen_lvalue(ctx, derived->sub);
    }

    case StringLiteral:
    case PredefinedExpr: {
        auto derived = container_of(expr, struct StringLiteral, expr);
        struct QualType *element = GetElementType(ctx->ast, derived->type);

        struct HirValue addr;
        if (IsCharType(element->base)) {
            addr = codegen_string_literal(ctx, derived->value, 0);
        } else {
            addr = codegen_wide_string_literal(ctx, derived->value, 0);
        }

        return lvalue_new(addr, nullptr);
    }

    case DeclRefExpr: {
        auto derived = container_of(expr, struct DeclRefExpr, expr);
        return lvalue_new(codegen_decl_addr(ctx, derived->decl, 0), nullptr);
    }

    case UnaryExpr: {
        auto derived = container_of(expr, struct UnaryExpr, expr);
        assert(derived->opcode == UE_Deref && "not implemented");
        return lvalue_new(codegen_scalar_expr(ctx, derived->sub), nullptr);
    }

    case MaterializeTemporaryExpr: {
        auto derived = container_of(expr, struct MaterializeTemporaryExpr, expr);
        return lvalue_new(codegen_expr(ctx, derived->sub), nullptr);
    }

    case MemberExpr: {
        auto derived = container_of(expr, struct MemberExpr, expr);

        struct QualType *type = derived->base->type;
        if (derived->IsArrow) {
            type = GetPointeeType(ctx->ast, type);
        }

        struct QualType *canon = type_canonical(ctx->ast, type);
        assert(IsRecordType(canon->base));

        auto record_ty = type_container_of(canon, struct RecordType);
        struct RecordDecl *record = type_record_decl(record_ty);

        struct HirValue addr;
        if (derived->IsArrow) {
            addr = codegen_scalar_expr(ctx, derived->base);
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

        struct QualType *LT = type_canonical(ctx->ast, LHS->type);
        if (IsArrayType(LT->base)) {
            struct HirValue addr = codegen_lvalue(ctx, LHS).addr;
            struct HirValue index = codegen_scalar_expr(ctx, RHS);
            index = codegen_int_cast(ctx, index, GetIntPtrType(ctx->ast)->base);
            return lvalue_new(hir_emit_get_element(&ctx->builder, addr, index), nullptr);
        }

        assert(IsPointerType(LT->base));
        struct HirValue addr = codegen_scalar_expr(ctx, LHS);
        struct HirValue index = codegen_scalar_expr(ctx, RHS);
        index = codegen_int_cast(ctx, index, GetIntPtrType(ctx->ast)->base);
        return lvalue_new(hir_emit_ptr_stride(&ctx->builder, addr, index), nullptr);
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
        struct QualType *canon = type_canonical(ctx->ast, type);

        if (it->field) {
            assert(IsRecordType(canon->base));
            auto record_ty = type_container_of(canon, struct RecordType);

            type = it->field->type;
            struct RecordDecl *record = type_record_decl(record_ty);

            u64 field_offset = record->layout->field_offsets[it->field->index] / 8;
            result = codegen_add_imm(&ctx->builder, result, field_offset);
            continue;
        }

        if (it->index) {
            assert(IsArrayType(canon->base));
            auto arr_ty = type_container_of(canon, struct IncompleteArrayType);

            type = arr_ty->elem;
            u64 elem_size = type_sizeof(ctx->ast, arr_ty->elem->base);

            struct HirValue offset = codegen_scalar_expr(ctx, it->index);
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
            if (eval_bool_expr(ctx->ast, derived->LHS, &LHS) && LHS) {
                codegen_branch_expr(ctx, derived->RHS, bb_true, bb_false);
                return;
            }

            bool RHS;
            if (eval_bool_expr(ctx->ast, derived->RHS, &RHS) && RHS) {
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
            if (eval_bool_expr(ctx->ast, derived->LHS, &LHS) && !LHS) {
                codegen_branch_expr(ctx, derived->RHS, bb_true, bb_false);
                return;
            }

            bool RHS;
            if (eval_bool_expr(ctx->ast, derived->RHS, &RHS) && !RHS) {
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

static struct HirValue codegen_unary(struct codegen *ctx, struct UnaryExpr *expr)
{
    switch (expr->opcode) {
    case UE_Plus: {
        struct QualType *promotion = type_promotion(ctx->ast, expr->sub->type);
        if (promotion) {
            struct HirValue value = codegen_promoted_expr(ctx, expr->sub, promotion);
            return codegen_unpromoted(ctx, value, expr->type);
        }

        return codegen_scalar_expr(ctx, expr->sub);
    }

    case UE_Minus: {
        struct QualType *promotion = type_promotion(ctx->ast, expr->sub->type);
        if (promotion) {
            struct HirValue value = codegen_promoted_expr(ctx, expr->sub, promotion);
            value = hir_emit_minus(&ctx->builder, value);
            return codegen_unpromoted(ctx, value, expr->type);
        }

        struct HirValue value = codegen_scalar_expr(ctx, expr->sub);
        return hir_emit_minus(&ctx->builder, value);
    }

    case UE_Not: {
        struct HirValue value = codegen_scalar_expr(ctx, expr->sub);
        return hir_emit_not(&ctx->builder, value);
    }

    case UE_LNot: {
        struct HirValue value = codegen_expr_to_bool(ctx, expr->sub);
        struct HirValue cmp = codegen_xor_imm(&ctx->builder, value, 1);
        return hir_emit_bool_to_int(&ctx->builder, cmp, codegen_type(ctx, expr->type->base));
    }

    case UE_AddrOf:
        return codegen_lvalue(ctx, expr->sub).addr;

    case UE_Deref: {
        struct HirValue addr = codegen_scalar_expr(ctx, expr->sub);

        struct QualType *canon = type_canonical(ctx->ast, expr->type);
        if (IsFunctionProtoType(canon->base))
            return addr;

        return hir_emit_load(&ctx->builder, addr);
    }

    case UE_PreInc:
    case UE_PreDec:
    case UE_PostInc:
    case UE_PostDec: {
        bool is_inc = (expr->opcode == UE_PreInc || expr->opcode == UE_PostInc);
        bool is_pre = (expr->opcode == UE_PreInc || expr->opcode == UE_PreDec);
        struct QualType *canon = type_canonical(ctx->ast, expr->sub->type);

        struct LValue addr = codegen_lvalue(ctx, expr->sub);
        struct HirValue value = lvalue_load(ctx, addr);

        struct HirValue next;
        if (IsFloatingType(canon->base)) {
            struct mps number = s64_to_mps(is_inc ? 1 : -1);
            struct HirValue step = codegen_fconst(ctx, canon->base, mps_to_mpf(number, mpf_f64));
            next = hir_emit_add(&ctx->builder, value, step);
        } else if (IsIntegerType(canon->base)) {
            struct HirValue step = codegen_iconst(ctx, canon->base, u64_to_mpi(is_inc ? 1 : -1));
            next = hir_emit_add(&ctx->builder, value, step);
        } else {
            assert(IsPointerType(canon->base));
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
    struct QualType *LT = type_canonical(ctx->ast, expr->LHS->type);
    struct QualType *RT = type_canonical(ctx->ast, expr->RHS->type);
    struct QualType *ResultTy = type_canonical(ctx->ast, expr->type);

    switch (expr->opcode) {
    case BE_Add: {
        struct QualType *promotion = type_promotion(ctx->ast, ResultTy);
        if (promotion) {
            struct HirValue LHS = codegen_promoted_expr(ctx, expr->LHS, promotion);
            struct HirValue RHS = codegen_promoted_expr(ctx, expr->RHS, promotion);
            struct HirValue result = hir_emit_add(&ctx->builder, LHS, RHS);
            return codegen_unpromoted(ctx, result, ResultTy);
        }

        struct HirValue LHS = codegen_scalar_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);

        if (IsPointerType(LT->base) && IsIntegerType(RT->base)) {
            RHS = codegen_int_cast(ctx, RHS, GetIntPtrType(ctx->ast)->base);
            return hir_emit_ptr_stride(&ctx->builder, LHS, RHS);
        }

        if (IsIntegerType(LT->base) && IsPointerType(RT->base)) {
            LHS = codegen_int_cast(ctx, LHS, GetIntPtrType(ctx->ast)->base);
            return hir_emit_ptr_stride(&ctx->builder, RHS, LHS);
        }

        return hir_emit_add(&ctx->builder, LHS, RHS);
    }

    case BE_Sub: {
        struct QualType *promotion = type_promotion(ctx->ast, ResultTy);
        if (promotion) {
            struct HirValue LHS = codegen_promoted_expr(ctx, expr->LHS, promotion);
            struct HirValue RHS = codegen_promoted_expr(ctx, expr->RHS, promotion);
            struct HirValue result = hir_emit_sub(&ctx->builder, LHS, RHS);
            return codegen_unpromoted(ctx, result, ResultTy);
        }

        struct HirValue LHS = codegen_scalar_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);

        if (IsPointerType(LT->base) && IsIntegerType(RT->base)) {
            RHS = codegen_int_cast(ctx, RHS, GetIntPtrType(ctx->ast)->base);
            struct HirValue offset = hir_emit_minus(&ctx->builder, RHS);
            return hir_emit_ptr_stride(&ctx->builder, LHS, offset);
        }

        if (IsPointerType(LT->base) && IsPointerType(RT->base)) {
            struct HirType *type = codegen_type(ctx, ResultTy->base);
            LHS = hir_emit_ptr_to_int(&ctx->builder, LHS, type);
            RHS = hir_emit_ptr_to_int(&ctx->builder, RHS, type);

            auto ptr_ty = type_container_of(LT, struct PointerType);
            u64 step = type_sizeof(ctx->ast, ptr_ty->pointee->base);

            struct HirValue offset = hir_emit_sub(&ctx->builder, LHS, RHS);
            if (step != 1) {
                offset = codegen_div_imm(&ctx->builder, offset, step);
            }

            return offset;
        }

        return hir_emit_sub(&ctx->builder, LHS, RHS);
    }

    case BE_Mul: {
        struct QualType *promotion = type_promotion(ctx->ast, ResultTy);
        if (promotion) {
            struct HirValue LHS = codegen_promoted_expr(ctx, expr->LHS, promotion);
            struct HirValue RHS = codegen_promoted_expr(ctx, expr->RHS, promotion);
            struct HirValue result = hir_emit_mul(&ctx->builder, LHS, RHS);
            return codegen_unpromoted(ctx, result, ResultTy);
        }

        struct HirValue LHS = codegen_scalar_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        return hir_emit_mul(&ctx->builder, LHS, RHS);
    }

    case BE_Div: {
        struct QualType *promotion = type_promotion(ctx->ast, ResultTy);
        if (promotion) {
            struct HirValue LHS = codegen_promoted_expr(ctx, expr->LHS, promotion);
            struct HirValue RHS = codegen_promoted_expr(ctx, expr->RHS, promotion);
            struct HirValue result = hir_emit_div(&ctx->builder, LHS, RHS);
            return codegen_unpromoted(ctx, result, ResultTy);
        }

        struct HirValue LHS = codegen_scalar_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        return hir_emit_div(&ctx->builder, LHS, RHS);
    }

    case BE_Rem: {
        struct HirValue LHS = codegen_scalar_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        return hir_emit_rem(&ctx->builder, LHS, RHS);
    }

    case BE_And: {
        struct HirValue LHS = codegen_scalar_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        return hir_emit_and(&ctx->builder, LHS, RHS);
    }

    case BE_Or: {
        struct HirValue LHS = codegen_scalar_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        return hir_emit_or(&ctx->builder, LHS, RHS);
    }

    case BE_Xor: {
        struct HirValue LHS = codegen_scalar_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        return hir_emit_xor(&ctx->builder, LHS, RHS);
    }

    case BE_Shl: {
        struct HirValue LHS = codegen_scalar_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        return hir_emit_shl(&ctx->builder, LHS, RHS);
    }

    case BE_Shr: {
        struct HirValue LHS = codegen_scalar_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        return hir_emit_shr(&ctx->builder, LHS, RHS);
    }

    case BE_EQ: {
        struct HirValue LHS = codegen_scalar_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        struct HirValue cmp = hir_emit_eq(&ctx->builder, LHS, RHS);
        return hir_emit_bool_to_int(&ctx->builder, cmp, codegen_type(ctx, ResultTy->base));
    }

    case BE_NE: {
        struct HirValue LHS = codegen_scalar_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        struct HirValue cmp = hir_emit_ne(&ctx->builder, LHS, RHS);
        return hir_emit_bool_to_int(&ctx->builder, cmp, codegen_type(ctx, ResultTy->base));
    }

    case BE_GT: {
        struct HirValue LHS = codegen_scalar_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        struct HirValue cmp = hir_emit_gt(&ctx->builder, LHS, RHS);
        return hir_emit_bool_to_int(&ctx->builder, cmp, codegen_type(ctx, ResultTy->base));
    }

    case BE_GE: {
        struct HirValue LHS = codegen_scalar_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        struct HirValue cmp = hir_emit_ge(&ctx->builder, LHS, RHS);
        return hir_emit_bool_to_int(&ctx->builder, cmp, codegen_type(ctx, ResultTy->base));
    }

    case BE_LT: {
        struct HirValue LHS = codegen_scalar_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        struct HirValue cmp = hir_emit_lt(&ctx->builder, LHS, RHS);
        return hir_emit_bool_to_int(&ctx->builder, cmp, codegen_type(ctx, ResultTy->base));
    }

    case BE_LE: {
        struct HirValue LHS = codegen_scalar_expr(ctx, expr->LHS);
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        struct HirValue cmp = hir_emit_le(&ctx->builder, LHS, RHS);
        return hir_emit_bool_to_int(&ctx->builder, cmp, codegen_type(ctx, ResultTy->base));
    }

    case BE_LAnd:
    case BE_LOr: {
        bool LHS;
        if (eval_bool_expr(ctx->ast, expr->LHS, &LHS)) {
            if ((expr->opcode == BE_LOr) ? LHS : !LHS) {
                struct HirValue result = hir_emit_bool(ctx->module, expr->opcode == BE_LOr);
                return hir_emit_bool_to_int(&ctx->builder, result, codegen_type(ctx, ResultTy->base));
            }

            struct HirValue result = codegen_expr_to_bool(ctx, expr->RHS);
            return hir_emit_bool_to_int(&ctx->builder, result, codegen_type(ctx, ResultTy->base));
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

        return hir_emit_bool_to_int(&ctx->builder, result, codegen_type(ctx, ResultTy->base));
    }

    case BE_Comma:
        codegen_ignored_expr(ctx, expr->LHS);
        return codegen_scalar_expr(ctx, expr->RHS);

    case BE_Assign: {
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        struct LValue LHS = codegen_lvalue(ctx, expr->LHS);
        return lvalue_store(ctx, LHS, RHS);
    }

    default:
        unreachable();
    }
}

static struct HirValue codegen_compound_assign(struct codegen *ctx, struct CompoundAssignExpr *expr)
{
    struct QualType *LT = type_canonical(ctx->ast, expr->LHS->type);
    struct QualType *ResultTy = type_canonical(ctx->ast, expr->ComputeResultTy);

    switch (expr->opcode) {
    case BE_MulAssign: {
        struct QualType *promotion = type_promotion(ctx->ast, ResultTy);
        if (promotion) {
            struct HirValue RHS = codegen_promoted_expr(ctx, expr->RHS, promotion);
            struct LValue addr = codegen_lvalue(ctx, expr->LHS);

            struct HirValue LHS = lvalue_load(ctx, addr);
            LHS = codegen_promoted(ctx, LHS, promotion);

            struct HirValue result = hir_emit_mul(&ctx->builder, LHS, RHS);
            result = codegen_cast(ctx, result, LT->base);
            return lvalue_store(ctx, addr, result);
        }

        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        struct LValue addr = codegen_lvalue(ctx, expr->LHS);

        struct HirValue LHS = lvalue_load(ctx, addr);
        LHS = codegen_cast(ctx, LHS, ResultTy->base);

        struct HirValue result = hir_emit_mul(&ctx->builder, LHS, RHS);
        result = codegen_cast(ctx, result, LT->base);
        return lvalue_store(ctx, addr, result);
    }

    case BE_DivAssign: {
        struct QualType *promotion = type_promotion(ctx->ast, ResultTy);
        if (promotion) {
            struct HirValue RHS = codegen_promoted_expr(ctx, expr->RHS, promotion);
            struct LValue addr = codegen_lvalue(ctx, expr->LHS);

            struct HirValue LHS = lvalue_load(ctx, addr);
            LHS = codegen_promoted(ctx, LHS, promotion);

            struct HirValue result = hir_emit_div(&ctx->builder, LHS, RHS);
            result = codegen_cast(ctx, result, LT->base);
            return lvalue_store(ctx, addr, result);
        }

        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        struct LValue addr = codegen_lvalue(ctx, expr->LHS);

        struct HirValue LHS = lvalue_load(ctx, addr);
        LHS = codegen_cast(ctx, LHS, ResultTy->base);

        struct HirValue result = hir_emit_div(&ctx->builder, LHS, RHS);
        result = codegen_cast(ctx, result, LT->base);
        return lvalue_store(ctx, addr, result);
    }

    case BE_RemAssign: {
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        struct LValue addr = codegen_lvalue(ctx, expr->LHS);

        struct HirValue LHS = lvalue_load(ctx, addr);
        LHS = codegen_cast(ctx, LHS, ResultTy->base);

        struct HirValue result = hir_emit_rem(&ctx->builder, LHS, RHS);
        result = codegen_cast(ctx, result, LT->base);
        return lvalue_store(ctx, addr, result);
    }

    case BE_AddAssign: {
        if (IsPointerType(ResultTy->base)) {
            struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
            struct LValue addr = codegen_lvalue(ctx, expr->LHS);

            struct HirValue LHS = lvalue_load(ctx, addr);
            LHS = codegen_cast(ctx, LHS, ResultTy->base);

            struct HirValue offset = codegen_int_cast(ctx, RHS, GetIntPtrType(ctx->ast)->base);
            struct HirValue result = hir_emit_ptr_stride(&ctx->builder, LHS, offset);

            result = codegen_cast(ctx, result, LT->base);
            return lvalue_store(ctx, addr, result);
        }

        struct QualType *promotion = type_promotion(ctx->ast, ResultTy);
        if (promotion) {
            struct HirValue RHS = codegen_promoted_expr(ctx, expr->RHS, promotion);
            struct LValue addr = codegen_lvalue(ctx, expr->LHS);

            struct HirValue LHS = lvalue_load(ctx, addr);
            LHS = codegen_promoted(ctx, LHS, promotion);

            struct HirValue result = hir_emit_add(&ctx->builder, LHS, RHS);
            result = codegen_cast(ctx, result, LT->base);
            return lvalue_store(ctx, addr, result);
        }

        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        struct LValue addr = codegen_lvalue(ctx, expr->LHS);

        struct HirValue LHS = lvalue_load(ctx, addr);
        LHS = codegen_cast(ctx, LHS, ResultTy->base);

        struct HirValue result = hir_emit_add(&ctx->builder, LHS, RHS);
        result = codegen_cast(ctx, result, LT->base);
        return lvalue_store(ctx, addr, result);
    }

    case BE_SubAssign: {
        if (IsPointerType(ResultTy->base)) {
            struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
            struct LValue addr = codegen_lvalue(ctx, expr->LHS);

            struct HirValue LHS = lvalue_load(ctx, addr);
            LHS = codegen_cast(ctx, LHS, ResultTy->base);

            struct HirValue offset = codegen_int_cast(ctx, RHS, GetIntPtrType(ctx->ast)->base);
            offset = hir_emit_minus(&ctx->builder, offset);

            struct HirValue result = hir_emit_ptr_stride(&ctx->builder, LHS, offset);
            result = codegen_cast(ctx, result, LT->base);
            return lvalue_store(ctx, addr, result);
        }

        struct QualType *promotion = type_promotion(ctx->ast, ResultTy);
        if (promotion) {
            struct HirValue RHS = codegen_promoted_expr(ctx, expr->RHS, promotion);
            struct LValue addr = codegen_lvalue(ctx, expr->LHS);

            struct HirValue LHS = lvalue_load(ctx, addr);
            LHS = codegen_promoted(ctx, LHS, promotion);

            struct HirValue result = hir_emit_sub(&ctx->builder, LHS, RHS);
            result = codegen_cast(ctx, result, LT->base);
            return lvalue_store(ctx, addr, result);
        }

        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        struct LValue addr = codegen_lvalue(ctx, expr->LHS);

        struct HirValue LHS = lvalue_load(ctx, addr);
        LHS = codegen_cast(ctx, LHS, ResultTy->base);

        struct HirValue result = hir_emit_sub(&ctx->builder, LHS, RHS);
        result = codegen_cast(ctx, result, LT->base);
        return lvalue_store(ctx, addr, result);
    }

    case BE_ShlAssign: {
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        struct LValue addr = codegen_lvalue(ctx, expr->LHS);

        struct HirValue LHS = lvalue_load(ctx, addr);
        LHS = codegen_cast(ctx, LHS, ResultTy->base);

        struct HirValue result = hir_emit_shl(&ctx->builder, LHS, RHS);
        result = codegen_cast(ctx, result, LT->base);
        return lvalue_store(ctx, addr, result);
    }

    case BE_ShrAssign: {
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        struct LValue addr = codegen_lvalue(ctx, expr->LHS);

        struct HirValue LHS = lvalue_load(ctx, addr);
        LHS = codegen_cast(ctx, LHS, ResultTy->base);

        struct HirValue result = hir_emit_shr(&ctx->builder, LHS, RHS);
        result = codegen_cast(ctx, result, LT->base);
        return lvalue_store(ctx, addr, result);
    }

    case BE_AndAssign: {
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        struct LValue addr = codegen_lvalue(ctx, expr->LHS);

        struct HirValue LHS = lvalue_load(ctx, addr);
        LHS = codegen_cast(ctx, LHS, ResultTy->base);

        struct HirValue result = hir_emit_and(&ctx->builder, LHS, RHS);
        result = codegen_cast(ctx, result, LT->base);
        return lvalue_store(ctx, addr, result);
    }

    case BE_XorAssign: {
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        struct LValue addr = codegen_lvalue(ctx, expr->LHS);

        struct HirValue LHS = lvalue_load(ctx, addr);
        LHS = codegen_cast(ctx, LHS, ResultTy->base);

        struct HirValue result = hir_emit_xor(&ctx->builder, LHS, RHS);
        result = codegen_cast(ctx, result, LT->base);
        return lvalue_store(ctx, addr, result);
    }

    case BE_OrAssign: {
        struct HirValue RHS = codegen_scalar_expr(ctx, expr->RHS);
        struct LValue addr = codegen_lvalue(ctx, expr->LHS);

        struct HirValue LHS = lvalue_load(ctx, addr);
        LHS = codegen_cast(ctx, LHS, ResultTy->base);

        struct HirValue result = hir_emit_or(&ctx->builder, LHS, RHS);
        result = codegen_cast(ctx, result, LT->base);
        return lvalue_store(ctx, addr, result);
    }

    default:
        unreachable();
    }
}

static struct HirValue codegen_stmt_expr(struct codegen *ctx, struct StmtExpr *expr)
{
    struct list_head *stmts = &expr->sub->stmts;

    struct Stmt *it;
    list_for_each_entry (it, stmts, node) {
        if (list_is_last(&it->node, stmts) && (it->kind == ExprStmt)) {
            auto stmt = container_of(it, struct ExprStmt, stmt);
            return codegen_scalar_expr(ctx, stmt->expr);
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
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    return hir_emit_acos(&ctx->builder, value);
}

static struct HirValue codegen_builtin_addc(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue a = codegen_scalar_expr(ctx, arg1);
    struct HirValue b = codegen_scalar_expr(ctx, arg2);
    struct HirValue c = codegen_scalar_expr(ctx, arg3);
    struct HirValue carryout = codegen_scalar_expr(ctx, arg4);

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

static struct HirValue codegen_builtin_add_overflow(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue lhs = codegen_scalar_expr(ctx, arg1);
    struct HirValue rhs = codegen_scalar_expr(ctx, arg2);
    struct HirValue result = codegen_scalar_expr(ctx, arg3);

    struct HirValue pair = hir_emit_add_overflow(&ctx->builder, lhs, rhs);
    struct HirValue overflow = hir_emit_extract_member(&ctx->builder, pair, 1);
    struct HirValue value = hir_emit_extract_member(&ctx->builder, pair, 0);

    hir_emit_store(&ctx->builder, result, value);
    return overflow;
}

static struct HirValue codegen_builtin_align_down(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirValue value = codegen_scalar_expr(ctx, arg1);
    struct HirValue alignment = codegen_scalar_expr(ctx, arg2);
    struct HirType *result_ty = value.type;

    struct HirType *type = hir_type_u64();
    if (type_integer(result_ty)) {
        auto integer = container_of(result_ty, struct HirIntegerType, type);
        type = hir_type_integer(ctx->module, result_ty->size, result_ty->alignment, integer->IsBitInt, false);
        value = hir_emit_integral(&ctx->builder, value, type);
    }

    alignment = hir_emit_integral(&ctx->builder, alignment, type);
    struct HirValue one = hir_emit_integer(ctx->module, type, u64_to_mpi(1));
    struct HirValue offset = hir_emit_sub(&ctx->builder, alignment, one);
    struct HirValue mask = hir_emit_not(&ctx->builder, offset);

    if (type_pointer(result_ty))
        return hir_emit_ptrmask(&ctx->builder, value, mask);

    value = hir_emit_and(&ctx->builder, value, mask);
    return hir_emit_integral(&ctx->builder, value, result_ty);
}

static struct HirValue codegen_builtin_align_up(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirValue value = codegen_scalar_expr(ctx, arg1);
    struct HirValue alignment = codegen_scalar_expr(ctx, arg2);
    struct HirType *result_ty = value.type;

    struct HirType *type = hir_type_u64();
    if (type_integer(result_ty)) {
        auto integer = container_of(result_ty, struct HirIntegerType, type);
        type = hir_type_integer(ctx->module, result_ty->size, result_ty->alignment, integer->IsBitInt, false);
        value = hir_emit_integral(&ctx->builder, value, type);
    }

    alignment = hir_emit_integral(&ctx->builder, alignment, type);
    struct HirValue one = hir_emit_integer(ctx->module, type, u64_to_mpi(1));
    struct HirValue offset = hir_emit_sub(&ctx->builder, alignment, one);

    if (type_pointer(result_ty)) {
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

static struct HirValue codegen_builtin_asin(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    return hir_emit_asin(&ctx->builder, value);
}

static struct HirValue codegen_builtin_assume_aligned(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue ptr = codegen_scalar_expr(ctx, arg1);
    struct APInt *alignment = EvalIntegerExpr(ctx->ast, arg2);

    struct HirValue offset = {};
    if (!list_is_head(&arg3->node, &expr->args)) {
        offset = codegen_scalar_expr(ctx, arg3);
    }

    hir_emit_assume_aligned(&ctx->builder, ptr, alignment->value.mpi, offset);
    return ptr;
}

static struct HirValue codegen_builtin_assume_separate_storage(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirValue ptr1 = codegen_scalar_expr(ctx, arg1);
    struct HirValue ptr2 = codegen_scalar_expr(ctx, arg2);
    hir_emit_assume_separate_storage(&ctx->builder, ptr1, ptr2);
    return (struct HirValue){};
}

static struct HirValue codegen_builtin_atan(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    return hir_emit_atan(&ctx->builder, value);
}

static struct HirValue codegen_builtin_atan2(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    struct HirValue lhs = codegen_scalar_expr(ctx, arg1);
    struct HirValue rhs = codegen_scalar_expr(ctx, arg2);
    return hir_emit_atan2(&ctx->builder, lhs, rhs);
}

static struct HirValue codegen_atomic_load(struct codegen *ctx, struct AtomicExpr *expr)
{
    struct HirValue result = hir_emit_alloca(&ctx->builder, codegen_type(ctx, expr->type->base));
    struct HirValue addr = codegen_scalar_expr(ctx, expr->ptr);
    struct HirValue order = codegen_scalar_expr(ctx, expr->order);

    struct MirBlock *bb_default = hir_block_new(&ctx->builder);
    struct MirBlock *bb_acquire = hir_block_new(&ctx->builder);
    struct MirBlock *bb_seq_cst = hir_block_new(&ctx->builder);
    struct MirBlock *bb_next = hir_block_new(&ctx->builder);

    struct MirInst *inst = hir_emit_switch(&ctx->builder, order, bb_default);
    auto sw_inst = container_of(inst, struct SwitchInst, inst);

    hir_switch_add_case(&ctx->builder, sw_inst, u64_to_mpi(1), bb_acquire);
    hir_switch_add_case(&ctx->builder, sw_inst, u64_to_mpi(2), bb_acquire);
    hir_switch_add_case(&ctx->builder, sw_inst, u64_to_mpi(5), bb_seq_cst);

    hir_builder_append(&ctx->builder, bb_default);
    struct HirValue value = hir_emit_load_relaxed(&ctx->builder, addr);
    hir_emit_store(&ctx->builder, result, value);
    hir_emit_br(&ctx->builder, bb_next);

    hir_builder_append(&ctx->builder, bb_acquire);
    value = hir_emit_load_acquire(&ctx->builder, addr);
    hir_emit_store(&ctx->builder, result, value);
    hir_emit_br(&ctx->builder, bb_next);

    hir_builder_append(&ctx->builder, bb_seq_cst);
    value = hir_emit_load_seq_cst(&ctx->builder, addr);
    hir_emit_store(&ctx->builder, result, value);
    hir_emit_br(&ctx->builder, bb_next);

    hir_builder_append(&ctx->builder, bb_next);
    return hir_emit_load(&ctx->builder, result);
}

static void codegen_atomic_store(struct codegen *ctx, struct AtomicExpr *expr)
{
    struct HirValue store = hir_emit_alloca(&ctx->builder, codegen_type(ctx, expr->value->type->base));
    struct HirValue addr = codegen_scalar_expr(ctx, expr->ptr);
    struct HirValue order = codegen_scalar_expr(ctx, expr->order);
    struct HirValue value = codegen_scalar_expr(ctx, expr->value);
    hir_emit_store(&ctx->builder, store, value);

    struct MirBlock *bb_default = hir_block_new(&ctx->builder);
    struct MirBlock *bb_release = hir_block_new(&ctx->builder);
    struct MirBlock *bb_seq_cst = hir_block_new(&ctx->builder);
    struct MirBlock *bb_next = hir_block_new(&ctx->builder);

    struct MirInst *inst = hir_emit_switch(&ctx->builder, order, bb_default);
    auto sw_inst = container_of(inst, struct SwitchInst, inst);

    hir_switch_add_case(&ctx->builder, sw_inst, u64_to_mpi(3), bb_release);
    hir_switch_add_case(&ctx->builder, sw_inst, u64_to_mpi(5), bb_seq_cst);

    hir_builder_append(&ctx->builder, bb_default);
    value = hir_emit_load(&ctx->builder, store);
    hir_emit_store_relaxed(&ctx->builder, addr, value);
    hir_emit_br(&ctx->builder, bb_next);

    hir_builder_append(&ctx->builder, bb_release);
    value = hir_emit_load(&ctx->builder, store);
    hir_emit_store_release(&ctx->builder, addr, value);
    hir_emit_br(&ctx->builder, bb_next);

    hir_builder_append(&ctx->builder, bb_seq_cst);
    value = hir_emit_load(&ctx->builder, store);
    hir_emit_store_seq_cst(&ctx->builder, addr, value);
    hir_emit_br(&ctx->builder, bb_next);

    hir_builder_append(&ctx->builder, bb_next);
}

static struct HirValue codegen_builtin_count_signbit(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    struct HirValue result = hir_emit_clrsb(&ctx->builder, value);
    return codegen_cast(ctx, result, expr->type->base);
}

static struct HirValue codegen_builtin_count_zero(struct codegen *ctx, struct CallExpr *expr, bool leading)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg1);

    if (list_is_singular(&expr->args)) {
        bool is_zero_poison = target_x86_64(ctx->target);
        struct HirValue result = leading ? hir_emit_clz(&ctx->builder, value, is_zero_poison)
                                         : hir_emit_ctz(&ctx->builder, value, is_zero_poison);
        return codegen_cast(ctx, result, expr->type->base);
    }

    auto arg2 = list_next_entry(arg1, node);
    if (mir_value_is_zero(value.value)) {
        struct HirValue fallback = codegen_scalar_expr(ctx, arg2);
        return codegen_cast(ctx, fallback, expr->type->base);
    }

    struct HirValue result =
        leading ? hir_emit_clz(&ctx->builder, value, true) : hir_emit_ctz(&ctx->builder, value, true);
    result = hir_emit_integral(&ctx->builder, result, hir_type_i32());

    struct HirValue zero = codegen_zero(ctx, arg1->type->base);
    struct HirValue is_zero = hir_emit_eq(&ctx->builder, value, zero);
    struct HirValue fallback = codegen_scalar_expr(ctx, arg2);

    result = hir_emit_select(&ctx->builder, is_zero, fallback, result);
    return codegen_cast(ctx, result, expr->type->base);
}

static struct HirValue codegen_builtin_elementwise_abs(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);

    if (type_floating(value.type))
        return hir_emit_fabs(&ctx->builder, value);

    return hir_emit_abs(&ctx->builder, value, false);
}

static struct HirValue codegen_builtin_elementwise_funnel_shift(struct codegen *ctx, struct CallExpr *expr, bool left)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue lhs = codegen_scalar_expr(ctx, arg1);
    struct HirValue rhs = codegen_scalar_expr(ctx, arg2);
    struct HirValue amount = codegen_scalar_expr(ctx, arg3);

    if (left)
        return hir_emit_fshl(&ctx->builder, lhs, rhs, amount);

    return hir_emit_fshr(&ctx->builder, lhs, rhs, amount);
}

static struct HirValue codegen_builtin_elementwise_count_zero(struct codegen *ctx, struct CallExpr *expr, bool leading)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg1);

    if (list_is_singular(&expr->args))
        return leading ? hir_emit_clz(&ctx->builder, value, true) : hir_emit_ctz(&ctx->builder, value, true);

    auto arg2 = list_next_entry(arg1, node);
    if (mir_value_is_zero(value.value))
        return codegen_scalar_expr(ctx, arg2);

    struct HirValue result =
        leading ? hir_emit_clz(&ctx->builder, value, true) : hir_emit_ctz(&ctx->builder, value, true);

    struct HirValue zero = codegen_zero(ctx, arg1->type->base);
    struct HirValue is_zero = hir_emit_eq(&ctx->builder, value, zero);

    struct HirValue fallback = codegen_scalar_expr(ctx, arg2);
    return hir_emit_select(&ctx->builder, is_zero, fallback, result);
}

static struct HirValue codegen_builtin_constant_p(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);

    struct APValue *constant = eval_expr(ctx->ast, arg);
    if (IsAPConst(constant) && !IsAPLValue(constant))
        return codegen_iconst(ctx, expr->type->base, u64_to_mpi(1));

    if (expr_has_side_effects(ctx->ast, arg))
        return codegen_iconst(ctx, expr->type->base, u64_to_mpi(0));

    struct QualType *canon = type_canonical(ctx->ast, arg->type);
    if (!IsArithmeticType(canon->base))
        return codegen_iconst(ctx, expr->type->base, u64_to_mpi(0));

    struct HirValue value = codegen_scalar_expr(ctx, arg);
    struct HirValue result = hir_emit_is_constant(&ctx->builder, value);
    return hir_emit_bool_to_int(&ctx->builder, result, codegen_type(ctx, expr->type->base));
}

static struct HirValue codegen_builtin_cos(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    return hir_emit_cos(&ctx->builder, value);
}

static struct HirValue codegen_builtin_cosh(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    return hir_emit_cosh(&ctx->builder, value);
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

    struct HirValue value = codegen_scalar_expr(ctx, arg6);
    struct HirValue zero = codegen_zero(ctx, arg6->type->base);
    struct HirValue is_zero = hir_emit_eq(&ctx->builder, value, zero);
    struct HirValue zero_result = codegen_scalar_expr(ctx, arg5);
    struct MirBlock *zero_pred = ctx->builder.builder.current;
    hir_emit_brif(&ctx->builder, is_zero, bb_result, bb_nan);

    hir_builder_append(&ctx->builder, bb_nan);
    struct HirValue is_nan = hir_emit_uno(&ctx->builder, value, value);
    struct HirValue nan_result = codegen_scalar_expr(ctx, arg1);
    struct MirBlock *nan_pred = ctx->builder.builder.current;
    hir_emit_brif(&ctx->builder, is_nan, bb_result, bb_inf);

    hir_builder_append(&ctx->builder, bb_inf);
    struct HirValue magnitude = hir_emit_fabs(&ctx->builder, value);
    struct mpf_type semantics = type_float_semantics(ctx->ast, arg6->type->base);
    struct HirValue infinity = codegen_fconst(ctx, arg6->type->base, mpf_inf(false, semantics));
    struct HirValue is_inf = hir_emit_eq(&ctx->builder, magnitude, infinity);
    struct HirValue inf_result = codegen_scalar_expr(ctx, arg2);
    struct MirBlock *inf_pred = ctx->builder.builder.current;
    hir_emit_brif(&ctx->builder, is_inf, bb_result, bb_finite);

    hir_builder_append(&ctx->builder, bb_finite);
    struct HirValue minimum = codegen_fconst(ctx, arg6->type->base, mpf_min_normal(semantics));
    struct HirValue is_normal = hir_emit_uge(&ctx->builder, magnitude, minimum);
    struct HirValue normal_result = codegen_scalar_expr(ctx, arg3);
    struct HirValue subnormal_result = codegen_scalar_expr(ctx, arg4);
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

    struct HirValue value = codegen_scalar_expr(ctx, arg1);
    struct HirValue alignment = codegen_scalar_expr(ctx, arg2);

    struct HirValue mask;
    if (type_pointer(value.type)) {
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

static struct HirValue codegen_builtin_isfinite(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    struct HirValue result = hir_emit_is_fp_class(&ctx->builder, value, MPF_FPCLASS_FINITE);
    return hir_emit_bool_to_int(&ctx->builder, result, codegen_type(ctx, expr->type->base));
}

static struct HirValue codegen_builtin_isfpclass(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    struct APInt *ival = EvalIntegerExpr(ctx->ast, arg2);
    struct HirValue value = codegen_scalar_expr(ctx, arg1);
    struct HirValue result = hir_emit_is_fp_class(&ctx->builder, value, mps_to_s64(ival->value));
    return hir_emit_bool_to_int(&ctx->builder, result, codegen_type(ctx, expr->type->base));
}

static inline enum BuiltinFunctionClass codegen_builtin_function(struct CallExpr *expr)
{
    struct Expr *callee = expr->callee;
    if (callee->kind != DeclRefExpr)
        return BuiltinNone;

    auto ref = container_of(callee, struct DeclRefExpr, expr);
    if (ref->decl->kind != FunctionDecl)
        return BuiltinNone;

    auto decl = container_of(ref->decl, struct FunctionDecl, decl);
    struct Attr *attr = attrs_lookup(&decl->attrs, BuiltinAttr);
    if (!attr)
        return BuiltinNone;

    return container_of(attr, struct BuiltinAttr, attr)->builtin;
}

static struct HirValue codegen_builtin_float_compare(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct HirValue lhs = codegen_scalar_expr(ctx, arg1);
    struct HirValue rhs = codegen_scalar_expr(ctx, arg2);

    struct HirValue cmp;
    switch (codegen_builtin_function(expr)) {
    case BuiltinIsgreater:
        cmp = hir_emit_gt(&ctx->builder, lhs, rhs);
        break;
    case BuiltinIsgreaterequal:
        cmp = hir_emit_ge(&ctx->builder, lhs, rhs);
        break;
    case BuiltinIsless:
        cmp = hir_emit_lt(&ctx->builder, lhs, rhs);
        break;
    case BuiltinIslessequal:
        cmp = hir_emit_le(&ctx->builder, lhs, rhs);
        break;
    case BuiltinIslessgreater:
        cmp = hir_emit_one(&ctx->builder, lhs, rhs);
        break;
    case BuiltinIsunordered:
        cmp = hir_emit_uno(&ctx->builder, lhs, rhs);
        break;
    default:
        unreachable();
    }

    return hir_emit_bool_to_int(&ctx->builder, cmp, codegen_type(ctx, expr->type->base));
}

static struct HirValue codegen_builtin_isinf(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    struct HirValue result = hir_emit_is_fp_class(&ctx->builder, value, MPF_FPCLASS_INF);
    return hir_emit_bool_to_int(&ctx->builder, result, codegen_type(ctx, expr->type->base));
}

static struct HirValue codegen_builtin_isinf_sign(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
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

static struct HirValue codegen_builtin_isnan(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    struct HirValue result = hir_emit_is_fp_class(&ctx->builder, value, MPF_FPCLASS_NAN);
    return hir_emit_bool_to_int(&ctx->builder, result, codegen_type(ctx, expr->type->base));
}

static struct HirValue codegen_builtin_isnormal(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    struct HirValue result = hir_emit_is_fp_class(&ctx->builder, value, MPF_FPCLASS_NORMAL);
    return hir_emit_bool_to_int(&ctx->builder, result, codegen_type(ctx, expr->type->base));
}

static struct HirValue codegen_builtin_issignaling(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    struct HirValue result = hir_emit_is_fp_class(&ctx->builder, value, MPF_FPCLASS_SNAN);
    return hir_emit_bool_to_int(&ctx->builder, result, codegen_type(ctx, expr->type->base));
}

static struct HirValue codegen_builtin_issubnormal(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    struct HirValue result = hir_emit_is_fp_class(&ctx->builder, value, MPF_FPCLASS_SUBNORMAL);
    return hir_emit_bool_to_int(&ctx->builder, result, codegen_type(ctx, expr->type->base));
}

static struct HirValue codegen_builtin_iszero(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    struct HirValue result = hir_emit_is_fp_class(&ctx->builder, value, MPF_FPCLASS_ZERO);
    return hir_emit_bool_to_int(&ctx->builder, result, codegen_type(ctx, expr->type->base));
}

static bool codegen_builtin_chk(struct codegen *ctx, struct Expr *len, struct Expr *size)
{
    struct APValue *len_v = eval_expr(ctx->ast, len);
    if (!IsAPInt(len_v))
        return false;

    struct APValue *size_v = eval_expr(ctx->ast, size);
    if (!IsAPInt(size_v))
        return false;

    auto len_i = container_of(len_v, struct APInt, base);
    auto size_i = container_of(size_v, struct APInt, base);

    u64 len_num = mps_to_u64(len_i->value);
    u64 size_num = mps_to_u64(size_i->value);
    return size_num == u64(-1) || len_num <= size_num;
}

static bool codegen_builtin_memcpy(struct codegen *ctx, struct CallExpr *expr, struct HirValue *result)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue dst = codegen_scalar_expr(ctx, arg1);
    struct HirValue src = codegen_scalar_expr(ctx, arg2);
    struct HirValue len = codegen_scalar_expr(ctx, arg3);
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

static bool codegen_builtin_memmove(struct codegen *ctx, struct CallExpr *expr, struct HirValue *result)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue dst = codegen_scalar_expr(ctx, arg1);
    struct HirValue src = codegen_scalar_expr(ctx, arg2);
    struct HirValue len = codegen_scalar_expr(ctx, arg3);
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

    struct HirValue dst = codegen_scalar_expr(ctx, arg1);
    struct HirValue src = codegen_scalar_expr(ctx, arg2);
    src = codegen_cast(ctx, src, GetUCharType(ctx->ast)->base);

    struct HirValue len = codegen_scalar_expr(ctx, arg3);
    len = codegen_cast(ctx, len, GetSizeType(ctx->ast)->base);

    *result = dst;
    hir_emit_memset(&ctx->builder, dst, src, len);
    return true;
}

static bool codegen_builtin_memset_chk(struct codegen *ctx, struct CallExpr *expr, struct HirValue *result)
{
    auto dest = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(dest, node);
    auto len = list_next_entry(value, node);
    auto os = list_next_entry(len, node);

    if (!codegen_builtin_chk(ctx, len, os))
        return false;

    return codegen_builtin_memset(ctx, expr, result);
}

static struct HirValue codegen_builtin_mul_overflow(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue lhs = codegen_scalar_expr(ctx, arg1);
    struct HirValue rhs = codegen_scalar_expr(ctx, arg2);
    struct HirValue result = codegen_scalar_expr(ctx, arg3);

    struct HirValue pair = hir_emit_mul_overflow(&ctx->builder, lhs, rhs);
    struct HirValue overflow = hir_emit_extract_member(&ctx->builder, pair, 1);
    struct HirValue value = hir_emit_extract_member(&ctx->builder, pair, 0);

    hir_emit_store(&ctx->builder, result, value);
    return overflow;
}

static struct HirValue codegen_builtin_object_size(struct codegen *ctx, struct CallExpr *expr, bool dynamic)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);

    struct APInt *ival = EvalIntegerExpr(ctx->ast, arg2);
    assert(mps_to_s64(ival->value) <= 3);

    u64 size = expr_object_size(ctx->ast, arg1);
    if (size > 0)
        return hir_emit_integer(ctx->module, hir_type_i64(), u64_to_mpi(size));

    if (mps_to_s64(ival->value) == 3)
        return hir_emit_integer(ctx->module, hir_type_i64(), u64_to_mpi(0));

    struct HirValue ptr = codegen_scalar_expr(ctx, arg1);
    return hir_emit_object_size(&ctx->builder, ptr, mps_to_s64(ival->value) & 2, dynamic);
}

static struct HirValue codegen_builtin_parity(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    struct HirValue result = hir_emit_parity(&ctx->builder, value);
    return codegen_cast(ctx, result, expr->type->base);
}

static struct HirValue codegen_builtin_popcount(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    struct HirValue result = hir_emit_popcnt(&ctx->builder, value);
    return codegen_cast(ctx, result, expr->type->base);
}

static struct HirValue codegen_builtin_signbit(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);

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
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    return hir_emit_sin(&ctx->builder, value);
}

static struct HirValue codegen_builtin_sincos(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue value = codegen_scalar_expr(ctx, arg1);
    struct HirValue sinp = codegen_scalar_expr(ctx, arg2);
    struct HirValue cosp = codegen_scalar_expr(ctx, arg3);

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

    struct HirValue value = codegen_scalar_expr(ctx, arg1);
    struct HirValue sinp = codegen_scalar_expr(ctx, arg2);
    struct HirValue cosp = codegen_scalar_expr(ctx, arg3);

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
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    return hir_emit_sinh(&ctx->builder, value);
}

static struct HirValue codegen_builtin_stdc_bit_ceil(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);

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
    struct HirValue value = codegen_scalar_expr(ctx, arg);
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
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    struct HirValue width = hir_emit_integer(ctx->module, value.type, u64_to_mpi(value.type->size));
    value = hir_emit_sub(&ctx->builder, width, hir_emit_clz(&ctx->builder, value, false));
    return codegen_cast(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_stdc_count_zeros(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    struct HirValue width = hir_emit_integer(ctx->module, value.type, u64_to_mpi(value.type->size));
    value = hir_emit_sub(&ctx->builder, width, hir_emit_popcnt(&ctx->builder, value));
    return codegen_cast(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_stdc_first_leading_one(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    struct HirValue count = codegen_add_imm(&ctx->builder, hir_emit_clz(&ctx->builder, value, false), 1);
    struct HirValue zero = hir_emit_zero(ctx->module, value.type);
    value = hir_emit_select(&ctx->builder, hir_emit_eq(&ctx->builder, value, zero), zero, count);
    return codegen_cast(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_stdc_first_leading_zero(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    value = hir_emit_not(&ctx->builder, value);
    struct HirValue count = codegen_add_imm(&ctx->builder, hir_emit_clz(&ctx->builder, value, false), 1);
    struct HirValue zero = hir_emit_zero(ctx->module, value.type);
    value = hir_emit_select(&ctx->builder, hir_emit_eq(&ctx->builder, value, zero), zero, count);
    return codegen_cast(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_stdc_first_trailing_one(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    struct HirValue count = codegen_add_imm(&ctx->builder, hir_emit_ctz(&ctx->builder, value, false), 1);
    struct HirValue zero = hir_emit_zero(ctx->module, value.type);
    value = hir_emit_select(&ctx->builder, hir_emit_eq(&ctx->builder, value, zero), zero, count);
    return codegen_cast(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_stdc_first_trailing_zero(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    value = hir_emit_not(&ctx->builder, value);
    struct HirValue count = codegen_add_imm(&ctx->builder, hir_emit_ctz(&ctx->builder, value, false), 1);
    struct HirValue zero = hir_emit_zero(ctx->module, value.type);
    value = hir_emit_select(&ctx->builder, hir_emit_eq(&ctx->builder, value, zero), zero, count);
    return codegen_cast(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_stdc_has_single_bit(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    struct HirValue one = hir_emit_integer(ctx->module, value.type, u64_to_mpi(1));
    value = hir_emit_eq(&ctx->builder, hir_emit_popcnt(&ctx->builder, value), one);
    return codegen_cast(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_stdc_leading_ones(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    value = hir_emit_not(&ctx->builder, value);
    value = hir_emit_clz(&ctx->builder, value, false);
    return codegen_cast(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_stdc_leading_zeros(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    value = hir_emit_clz(&ctx->builder, value, false);
    return codegen_cast(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_stdc_trailing_ones(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    value = hir_emit_not(&ctx->builder, value);
    value = hir_emit_ctz(&ctx->builder, value, false);
    return codegen_cast(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_stdc_trailing_zeros(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    value = hir_emit_ctz(&ctx->builder, value, false);
    return codegen_cast(ctx, value, expr->type->base);
}

static struct HirValue codegen_builtin_subc(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);
    auto arg4 = list_next_entry(arg3, node);

    struct HirValue a = codegen_scalar_expr(ctx, arg1);
    struct HirValue b = codegen_scalar_expr(ctx, arg2);
    struct HirValue c = codegen_scalar_expr(ctx, arg3);
    struct HirValue borrowout = codegen_scalar_expr(ctx, arg4);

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

static struct HirValue codegen_builtin_sub_overflow(struct codegen *ctx, struct CallExpr *expr)
{
    auto arg1 = list_first_entry(&expr->args, struct Expr, node);
    auto arg2 = list_next_entry(arg1, node);
    auto arg3 = list_next_entry(arg2, node);

    struct HirValue lhs = codegen_scalar_expr(ctx, arg1);
    struct HirValue rhs = codegen_scalar_expr(ctx, arg2);
    struct HirValue result = codegen_scalar_expr(ctx, arg3);

    struct HirValue pair = hir_emit_sub_overflow(&ctx->builder, lhs, rhs);
    struct HirValue overflow = hir_emit_extract_member(&ctx->builder, pair, 1);
    struct HirValue value = hir_emit_extract_member(&ctx->builder, pair, 0);

    hir_emit_store(&ctx->builder, result, value);
    return overflow;
}

static struct HirValue codegen_builtin_tan(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
    return hir_emit_tan(&ctx->builder, value);
}

static struct HirValue codegen_builtin_tanh(struct codegen *ctx, struct CallExpr *expr)
{
    if (ctx->ast->driver->math_errno)
        return codegen_call(ctx, expr);

    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct HirValue value = codegen_scalar_expr(ctx, arg);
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
    struct HirValue size = codegen_scalar_expr(ctx, arg);

    struct HirValue null = hir_emit_zero(ctx->module, hir_type_pointer(ctx->module, hir_type_void()));
    struct HirValue callee = hir_emit_function(ctx->module, codegen_atomic_is_lock_free_function(ctx));

    bool lvalue[] = {false, false};
    struct HirValue args[] = {size, null};

    return hir_emit_call(&ctx->builder, callee, args, lvalue, 2);
}

static bool codegen_builtin_expr(struct codegen *ctx, struct CallExpr *expr, struct HirValue *result)
{
    enum BuiltinFunctionClass builtin = codegen_builtin_function(expr);
    if (builtin == BuiltinNone)
        return false;

    if (builtin != BuiltinConstantP) {
        struct APValue *value = eval_expr(ctx->ast, &expr->expr);
        if (IsAPInt(value) || IsAPFloat(value)) {
            *result = codegen_constexpr_as(ctx, value, expr->type);
            return true;
        }
    }

    switch (builtin) {
    case BuiltinNone:
        unreachable();

    case BuiltinAbs: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_scalar_expr(ctx, arg);
        *result = hir_emit_abs(&ctx->builder, value, true);
        return true;
    }

    case BuiltinAcos:
        *result = codegen_builtin_acos(ctx, expr);
        return true;

    case BuiltinAcosh:
        return false;

    case BuiltinAddc:
        *result = codegen_builtin_addc(ctx, expr);
        return true;

    case BuiltinAddOverflow:
        *result = codegen_builtin_add_overflow(ctx, expr);
        return true;

    case BuiltinAddressof: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        *result = codegen_lvalue(ctx, arg).addr;
        return true;
    }

    case BuiltinAlignDown:
        *result = codegen_builtin_align_down(ctx, expr);
        return true;

    case BuiltinAlignUp:
        *result = codegen_builtin_align_up(ctx, expr);
        return true;

    case BuiltinArithmeticFence: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        *result = codegen_scalar_expr(ctx, arg);
        return true;
    }

    case BuiltinAsin:
        *result = codegen_builtin_asin(ctx, expr);
        return true;

    case BuiltinAsinh:
        return false;

    case BuiltinAssume: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_expr_to_bool(ctx, arg);
        hir_emit_assume(&ctx->builder, value);
        *result = (struct HirValue){};
        return true;
    }

    case BuiltinAssumeAligned:
        *result = codegen_builtin_assume_aligned(ctx, expr);
        return true;

    case BuiltinAssumeSeparateStorage:
        *result = codegen_builtin_assume_separate_storage(ctx, expr);
        return true;

    case BuiltinAtan:
        *result = codegen_builtin_atan(ctx, expr);
        return true;

    case BuiltinAtan2:
        *result = codegen_builtin_atan2(ctx, expr);
        return true;

    case BuiltinAtanh:
        return false;

    case BuiltinAtomicLoad:
        unreachable();

    case BuiltinAtomicStore:
        unreachable();

    case BuiltinBitreverse: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_scalar_expr(ctx, arg);
        *result = hir_emit_bitrev(&ctx->builder, value);
        return true;
    }

    case BuiltinBswap: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_scalar_expr(ctx, arg);
        *result = hir_emit_bswap(&ctx->builder, value);
        return true;
    }

    case BuiltinC11AtomicIsLockFree:
        *result = codegen_builtin_c11_atomic_is_lock_free(ctx, expr);
        return true;

    case BuiltinC23VaStart: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue ptr = codegen_lvalue(ctx, arg).addr;
        hir_emit_va_start(&ctx->builder, ptr);
        *result = (struct HirValue){};
        return true;
    }

    case BuiltinCharMemchr:
        return false;

    case BuiltinCeil: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_scalar_expr(ctx, arg);
        *result = hir_emit_ceil(&ctx->builder, value);
        return true;
    }

    case BuiltinClassifyType: {
        struct APValue *value = eval_expr(ctx->ast, &expr->expr);
        *result = codegen_constexpr_as(ctx, value, expr->type);
        return true;
    }

    case BuiltinClrsb:
        *result = codegen_builtin_count_signbit(ctx, expr);
        return true;

    case BuiltinClz:
        *result = codegen_builtin_count_zero(ctx, expr, true);
        return true;

    case BuiltinConstantP:
        *result = codegen_builtin_constant_p(ctx, expr);
        return true;

    case BuiltinCopysign: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue value = codegen_scalar_expr(ctx, arg1);
        struct HirValue sign = codegen_scalar_expr(ctx, arg2);
        *result = hir_emit_fcopysign(&ctx->builder, value, sign);
        return true;
    }

    case BuiltinCos:
        *result = codegen_builtin_cos(ctx, expr);
        return true;

    case BuiltinCosh:
        *result = codegen_builtin_cosh(ctx, expr);
        return true;

    case BuiltinCtz:
        *result = codegen_builtin_count_zero(ctx, expr, false);
        return true;

    case BuiltinDynamicObjectSize:
        *result = codegen_builtin_object_size(ctx, expr, true);
        return true;

    case BuiltinEhReturnDataRegno: {
        struct APValue *value = eval_expr(ctx->ast, &expr->expr);
        *result = codegen_constexpr_as(ctx, value, expr->type);
        return true;
    }

    case BuiltinElementwiseAbs:
        *result = codegen_builtin_elementwise_abs(ctx, expr);
        return true;

    case BuiltinElementwiseAddSat: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_scalar_expr(ctx, arg1);
        struct HirValue rhs = codegen_scalar_expr(ctx, arg2);
        *result = hir_emit_add_sat(&ctx->builder, lhs, rhs);
        return true;
    }

    case BuiltinElementwiseBitreverse: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_scalar_expr(ctx, arg);
        *result = hir_emit_bitrev(&ctx->builder, value);
        return true;
    }

    case BuiltinElementwiseClmul: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_scalar_expr(ctx, arg1);
        struct HirValue rhs = codegen_scalar_expr(ctx, arg2);
        *result = hir_emit_clmul(&ctx->builder, lhs, rhs);
        return true;
    }

    case BuiltinElementwiseClz:
        *result = codegen_builtin_elementwise_count_zero(ctx, expr, true);
        return true;

    case BuiltinElementwiseCtz:
        *result = codegen_builtin_elementwise_count_zero(ctx, expr, false);
        return true;

    case BuiltinElementwiseFma: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        auto arg3 = list_next_entry(arg2, node);
        struct HirValue value = codegen_scalar_expr(ctx, arg1);
        struct HirValue mul = codegen_scalar_expr(ctx, arg2);
        struct HirValue add = codegen_scalar_expr(ctx, arg3);
        *result = hir_emit_fma(&ctx->builder, value, mul, add);
        return true;
    }

    case BuiltinElementwiseFshl:
        *result = codegen_builtin_elementwise_funnel_shift(ctx, expr, true);
        return true;

    case BuiltinElementwiseFshr:
        *result = codegen_builtin_elementwise_funnel_shift(ctx, expr, false);
        return true;

    case BuiltinElementwiseMax: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_scalar_expr(ctx, arg1);
        struct HirValue rhs = codegen_scalar_expr(ctx, arg2);
        *result = hir_emit_max(&ctx->builder, lhs, rhs);
        return true;
    }

    case BuiltinElementwiseMin: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_scalar_expr(ctx, arg1);
        struct HirValue rhs = codegen_scalar_expr(ctx, arg2);
        *result = hir_emit_min(&ctx->builder, lhs, rhs);
        return true;
    }

    case BuiltinElementwisePdep: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_scalar_expr(ctx, arg1);
        struct HirValue rhs = codegen_scalar_expr(ctx, arg2);
        *result = hir_emit_pdep(&ctx->builder, lhs, rhs);
        return true;
    }

    case BuiltinElementwisePext: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_scalar_expr(ctx, arg1);
        struct HirValue rhs = codegen_scalar_expr(ctx, arg2);
        *result = hir_emit_pext(&ctx->builder, lhs, rhs);
        return true;
    }

    case BuiltinElementwisePopcount: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_scalar_expr(ctx, arg);
        *result = hir_emit_popcnt(&ctx->builder, value);
        return true;
    }

    case BuiltinElementwiseSubSat: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_scalar_expr(ctx, arg1);
        struct HirValue rhs = codegen_scalar_expr(ctx, arg2);
        *result = hir_emit_sub_sat(&ctx->builder, lhs, rhs);
        return true;
    }

    case BuiltinExpect:
    case BuiltinExpectWithProbability: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        *result = codegen_scalar_expr(ctx, arg1);
        codegen_scalar_expr(ctx, arg2);
        return true;
    }

    case BuiltinFabs: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_scalar_expr(ctx, arg);
        *result = hir_emit_fabs(&ctx->builder, value);
        return true;
    }

    case BuiltinFfs: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_scalar_expr(ctx, arg);
        *result = hir_emit_ffs(&ctx->builder, value);
        return true;
    }

    case BuiltinFloor: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue value = codegen_scalar_expr(ctx, arg);
        *result = hir_emit_floor(&ctx->builder, value);
        return true;
    }

    case BuiltinFmax: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_scalar_expr(ctx, arg1);
        struct HirValue rhs = codegen_scalar_expr(ctx, arg2);
        *result = hir_emit_fmaximum(&ctx->builder, lhs, rhs);
        return true;
    }

    case BuiltinFmaximumNum: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_scalar_expr(ctx, arg1);
        struct HirValue rhs = codegen_scalar_expr(ctx, arg2);
        *result = hir_emit_fmaxnum(&ctx->builder, lhs, rhs);
        return true;
    }

    case BuiltinFmin: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_scalar_expr(ctx, arg1);
        struct HirValue rhs = codegen_scalar_expr(ctx, arg2);
        *result = hir_emit_fminimum(&ctx->builder, lhs, rhs);
        return true;
    }

    case BuiltinFminimumNum: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue lhs = codegen_scalar_expr(ctx, arg1);
        struct HirValue rhs = codegen_scalar_expr(ctx, arg2);
        *result = hir_emit_fminnum(&ctx->builder, lhs, rhs);
        return true;
    }

    case BuiltinFpclassify:
        *result = codegen_builtin_fpclassify(ctx, expr);
        return true;

    case BuiltinInf:
        return false;

    case BuiltinInvoke:
        unreachable();

    case BuiltinIsAligned:
        *result = codegen_builtin_is_aligned(ctx, expr);
        return true;

    case BuiltinIsfinite:
        *result = codegen_builtin_isfinite(ctx, expr);
        return true;

    case BuiltinIsfpclass:
        *result = codegen_builtin_isfpclass(ctx, expr);
        return true;

    case BuiltinIsgreater:
    case BuiltinIsgreaterequal:
    case BuiltinIsless:
    case BuiltinIslessequal:
    case BuiltinIslessgreater:
    case BuiltinIsunordered:
        *result = codegen_builtin_float_compare(ctx, expr);
        return true;

    case BuiltinIsinf:
        *result = codegen_builtin_isinf(ctx, expr);
        return true;

    case BuiltinIsinfSign:
        *result = codegen_builtin_isinf_sign(ctx, expr);
        return true;

    case BuiltinIsnan:
        *result = codegen_builtin_isnan(ctx, expr);
        return true;

    case BuiltinIsnormal:
        *result = codegen_builtin_isnormal(ctx, expr);
        return true;

    case BuiltinIssignaling:
        *result = codegen_builtin_issignaling(ctx, expr);
        return true;

    case BuiltinIssubnormal:
        *result = codegen_builtin_issubnormal(ctx, expr);
        return true;

    case BuiltinIszero:
        *result = codegen_builtin_iszero(ctx, expr);
        return true;

    case BuiltinLaunder: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        *result = codegen_scalar_expr(ctx, arg);
        return true;
    }

    case BuiltinAtomicAlwaysLockFree:
    case BuiltinAtomicIsLockFree:
    case BuiltinBcmp:
    case BuiltinMemchr:
    case BuiltinMemcmp:
    case BuiltinStrchr:
    case BuiltinStrcmp:
    case BuiltinStrlen:
    case BuiltinStrncmp:
    case BuiltinWcschr:
    case BuiltinWcscmp:
    case BuiltinWcslen:
    case BuiltinWcsncmp:
    case BuiltinWmemchr:
    case BuiltinWmemcmp: {
        struct APValue *value = eval_expr(ctx->ast, &expr->expr);
        if (!IsAPConst(value))
            return false;

        *result = codegen_constexpr_as(ctx, value, expr->type);
        return true;
    }

    case BuiltinMemcpy:
        return codegen_builtin_memcpy(ctx, expr, result);

    case BuiltinMemcpyChk:
        return codegen_builtin_memcpy_chk(ctx, expr, result);

    case BuiltinMemmove:
        return codegen_builtin_memmove(ctx, expr, result);

    case BuiltinMemmoveChk:
        return codegen_builtin_memmove_chk(ctx, expr, result);

    case BuiltinMemset:
        return codegen_builtin_memset(ctx, expr, result);

    case BuiltinMemsetChk:
        return codegen_builtin_memset_chk(ctx, expr, result);

    case BuiltinMulOverflow:
        *result = codegen_builtin_mul_overflow(ctx, expr);
        return true;

    case BuiltinNan:
        return false;

    case BuiltinNans:
        return false;

    case BuiltinObjectSize:
        *result = codegen_builtin_object_size(ctx, expr, false);
        return true;

    case BuiltinOperatorDelete:
    case BuiltinOperatorNew:
        unreachable();

    case BuiltinParity:
        *result = codegen_builtin_parity(ctx, expr);
        return true;

    case BuiltinPopcount:
        *result = codegen_builtin_popcount(ctx, expr);
        return true;

    case BuiltinRotateLeft: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue value = codegen_scalar_expr(ctx, arg1);
        struct HirValue amount = codegen_scalar_expr(ctx, arg2);
        *result = hir_emit_rotate_left(&ctx->builder, value, amount);
        return true;
    }

    case BuiltinRotateRight: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue value = codegen_scalar_expr(ctx, arg1);
        struct HirValue amount = codegen_scalar_expr(ctx, arg2);
        *result = hir_emit_rotate_right(&ctx->builder, value, amount);
        return true;
    }

    case BuiltinSignbit:
        *result = codegen_builtin_signbit(ctx, expr);
        return true;

    case BuiltinSin:
        *result = codegen_builtin_sin(ctx, expr);
        return true;

    case BuiltinSincos:
        *result = codegen_builtin_sincos(ctx, expr);
        return true;

    case BuiltinSincospi:
        *result = codegen_builtin_sincospi(ctx, expr);
        return true;

    case BuiltinSinh:
        *result = codegen_builtin_sinh(ctx, expr);
        return true;

    case BuiltinStdcBitCeil:
        *result = codegen_builtin_stdc_bit_ceil(ctx, expr);
        return true;

    case BuiltinStdcBitFloor:
        *result = codegen_builtin_stdc_bit_floor(ctx, expr);
        return true;

    case BuiltinStdcBitWidth:
        *result = codegen_builtin_stdc_bit_width(ctx, expr);
        return true;

    case BuiltinStdcCountOnes:
        *result = codegen_builtin_popcount(ctx, expr);
        return true;

    case BuiltinStdcCountZeros:
        *result = codegen_builtin_stdc_count_zeros(ctx, expr);
        return true;

    case BuiltinStdcFirstLeadingOne:
        *result = codegen_builtin_stdc_first_leading_one(ctx, expr);
        return true;

    case BuiltinStdcFirstLeadingZero:
        *result = codegen_builtin_stdc_first_leading_zero(ctx, expr);
        return true;

    case BuiltinStdcFirstTrailingOne:
        *result = codegen_builtin_stdc_first_trailing_one(ctx, expr);
        return true;

    case BuiltinStdcFirstTrailingZero:
        *result = codegen_builtin_stdc_first_trailing_zero(ctx, expr);
        return true;

    case BuiltinStdcHasSingleBit:
        *result = codegen_builtin_stdc_has_single_bit(ctx, expr);
        return true;

    case BuiltinStdcLeadingOnes:
        *result = codegen_builtin_stdc_leading_ones(ctx, expr);
        return true;

    case BuiltinStdcLeadingZeros:
        *result = codegen_builtin_stdc_leading_zeros(ctx, expr);
        return true;

    case BuiltinStdcTrailingOnes:
        *result = codegen_builtin_stdc_trailing_ones(ctx, expr);
        return true;

    case BuiltinStdcTrailingZeros:
        *result = codegen_builtin_stdc_trailing_zeros(ctx, expr);
        return true;

    case BuiltinSubc:
        *result = codegen_builtin_subc(ctx, expr);
        return true;

    case BuiltinSubOverflow:
        *result = codegen_builtin_sub_overflow(ctx, expr);
        return true;

    case BuiltinSyncSynchronize:
        hir_emit_fence(&ctx->builder);
        *result = (struct HirValue){};
        return true;

    case BuiltinTan:
        *result = codegen_builtin_tan(ctx, expr);
        return true;

    case BuiltinTanh:
        *result = codegen_builtin_tanh(ctx, expr);
        return true;

    case BuiltinUnreachable:
        hir_emit_unreachable(&ctx->builder);
        *result = (struct HirValue){};
        return true;

    case BuiltinVaCopy: {
        auto arg1 = list_first_entry(&expr->args, struct Expr, node);
        auto arg2 = list_next_entry(arg1, node);
        struct HirValue dst = codegen_lvalue(ctx, arg1).addr;
        struct HirValue src = codegen_lvalue(ctx, arg2).addr;
        hir_emit_va_copy(&ctx->builder, dst, src);
        *result = (struct HirValue){};
        return true;
    }

    case BuiltinVaEnd: {
        auto arg = list_first_entry(&expr->args, struct Expr, node);
        struct HirValue ptr = codegen_lvalue(ctx, arg).addr;
        hir_emit_va_end(&ctx->builder, ptr);
        *result = (struct HirValue){};
        return true;
    }

    case BuiltinWmemcpy:
    case BuiltinWmemmove:
        return false;
    }
}

static inline struct HirValue codegen_expr_load(struct codegen *ctx, struct Expr *expr)
{
    struct LValue addr = codegen_lvalue(ctx, expr);
    return lvalue_load(ctx, addr);
}

static struct HirValue codegen_scalar_expr(struct codegen *ctx, struct Expr *expr)
{
    struct QualType *canon = type_canonical(ctx->ast, expr->type);
    assert(IsVoidType(canon->base) || IsScalarType(canon->base));

    expr = expr_unsugar(expr);

    switch (expr->kind) {
    case StmtExpr: {
        auto derived = container_of(expr, struct StmtExpr, expr);
        struct QualType *canon = type_canonical(ctx->ast, derived->type);
        if (IsVoidType(canon->base)) {
            codegen_stmt_expr(ctx, derived);
            return (struct HirValue){};
        }

        struct HirValue result = codegen_stmt_expr(ctx, derived);
        struct HirValue alloca = hir_emit_alloca(&ctx->builder, codegen_type(ctx, derived->type->base));
        hir_emit_store(&ctx->builder, alloca, result);
        return hir_emit_load(&ctx->builder, alloca);
    }

    case CompoundLiteralExpr:
        return codegen_expr_load(ctx, expr);

    case ImplicitValueInitExpr:
        return codegen_zero(ctx, expr->type->base);

    case InitListExpr: {
        auto derived = container_of(expr, struct InitListExpr, expr);
        if (list_is_singular(&derived->inits)) {
            auto init = list_first_entry(&derived->inits, struct Expr, node);
            return codegen_scalar_expr(ctx, init);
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
        struct QualType *canon = type_canonical(ctx->ast, derived->type);
        if (IsVoidType(canon->base)) {
            codegen_ignored_expr(ctx, derived->sub);
            return (struct HirValue){};
        }

        if (derived->opcode == CE_ArrayToPointerDecay) {
            struct HirValue value = codegen_lvalue(ctx, derived->sub).addr;
            struct HirValue idx = codegen_iconst(ctx, GetIntPtrType(ctx->ast)->base, u64_to_mpi(0));
            return hir_emit_get_element(&ctx->builder, value, idx);
        }

        struct HirValue value = codegen_scalar_expr(ctx, derived->sub);
        return codegen_cast(ctx, value, derived->type->base);
    }

    case GenericSelectionExpr: {
        auto derived = container_of(expr, struct GenericExpr, expr);
        return codegen_scalar_expr(ctx, derived->selected);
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
        struct APValue *value = eval_expr(ctx->ast, expr);
        if (IsAPConst(value))
            return codegen_constexpr_as(ctx, value, expr->type);

        return codegen_expr_load(ctx, expr);
    }

    case StringLiteral:
    case PredefinedExpr:
        return codegen_lvalue(ctx, expr).addr;

    case IntegerLiteral: {
        auto derived = container_of(expr, struct IntegerLiteral, expr);
        return codegen_iconst(ctx, derived->type->base, derived->value.mpi);
    }

    case ConditionalExpr: {
        auto derived = container_of(expr, struct ConditionalExpr, expr);

        bool cond;
        if (eval_bool_expr(ctx->ast, derived->Cond, &cond))
            return codegen_scalar_expr(ctx, cond ? derived->LHS : derived->RHS);

        struct APValue *LHS = eval_expr(ctx->ast, derived->LHS);
        struct APValue *RHS = eval_expr(ctx->ast, derived->RHS);

        if (IsAPConst(LHS) && IsAPConst(RHS)) {
            struct HirValue cond = codegen_expr_to_bool(ctx, derived->Cond);
            (void)hir_emit_bool_to_int(&ctx->builder, cond, hir_type_i64());

            struct HirValue lhs = codegen_scalar_expr(ctx, derived->LHS);
            struct HirValue rhs = codegen_scalar_expr(ctx, derived->RHS);
            return hir_emit_select(&ctx->builder, cond, lhs, rhs);
        }

        struct MirBlock *bb_then = hir_block_new(&ctx->builder);
        struct MirBlock *bb_else = hir_block_new(&ctx->builder);
        struct MirBlock *bb_cont = hir_block_new(&ctx->builder);
        codegen_branch_expr(ctx, derived->Cond, bb_then, bb_else);

        struct HirValue lhs = {};
        struct MirBlock *lhs_pred = nullptr;

        if (!list_empty(&bb_then->preds)) {
            hir_builder_append(&ctx->builder, bb_then);
            lhs = codegen_scalar_expr(ctx, derived->LHS);
            lhs_pred = ctx->builder.builder.current;
            hir_emit_br(&ctx->builder, bb_cont);
        }

        struct HirValue rhs = {};
        struct MirBlock *rhs_pred = nullptr;

        if (!list_empty(&bb_else->preds)) {
            hir_builder_append(&ctx->builder, bb_else);
            rhs = codegen_scalar_expr(ctx, derived->RHS);
            rhs_pred = ctx->builder.builder.current;
            hir_emit_br(&ctx->builder, bb_cont);
        }

        hir_builder_append(&ctx->builder, bb_cont);

        if (lhs_pred == nullptr)
            return rhs;

        if (rhs_pred == nullptr)
            return lhs;

        struct HirValue result = {};
        if (!IsVoidType(canon->base)) {
            struct HirType *type = codegen_type(ctx, canon->base);
            result = hir_emit_phi(&ctx->builder, type);
            hir_phi_add_incoming(&ctx->builder, result, lhs_pred, lhs);
            hir_phi_add_incoming(&ctx->builder, result, rhs_pred, rhs);
        }

        return result;
    }

    case BinaryConditionalExpr: {
        auto derived = container_of(expr, struct ConditionalExpr, expr);

        struct APValue *LHS = eval_expr(ctx->ast, derived->LHS);
        if (IsAPConst(LHS)) {
            if (!IsAPZero(LHS))
                return codegen_scalar_expr(ctx, derived->LHS);
            else
                return codegen_scalar_expr(ctx, derived->RHS);
        }

        struct HirValue cond = codegen_scalar_expr(ctx, derived->Cond);
        struct HirValue cast = codegen_cast_to_bool(ctx, cond);

        struct MirBlock *bb_then = hir_block_new(&ctx->builder);
        struct MirBlock *bb_else = hir_block_new(&ctx->builder);
        struct MirBlock *bb_cont = hir_block_new(&ctx->builder);
        hir_emit_brif(&ctx->builder, cast, bb_then, bb_else);

        hir_builder_append(&ctx->builder, bb_then);
        struct HirValue lhs = codegen_cast(ctx, cond, derived->type->base);
        struct MirBlock *lhs_pred = ctx->builder.builder.current;
        hir_emit_br(&ctx->builder, bb_cont);

        hir_builder_append(&ctx->builder, bb_else);
        struct HirValue rhs = codegen_scalar_expr(ctx, derived->RHS);
        struct MirBlock *rhs_pred = ctx->builder.builder.current;
        hir_emit_br(&ctx->builder, bb_cont);

        hir_builder_append(&ctx->builder, bb_cont);

        struct HirValue result = {};
        if (!IsVoidType(canon->base)) {
            struct HirType *type = codegen_type(ctx, canon->base);
            result = hir_emit_phi(&ctx->builder, type);
            hir_phi_add_incoming(&ctx->builder, result, lhs_pred, lhs);
            hir_phi_add_incoming(&ctx->builder, result, rhs_pred, rhs);
        }

        return result;
    }

    case DeclRefExpr: {
        auto derived = container_of(expr, struct DeclRefExpr, expr);

        struct ValueDecl *decl = derived->decl;
        if (decl->kind == VarDecl) {
            auto derived = container_of(decl, struct VarDecl, vdecl);
            if (derived->is_constexpr)
                return codegen_constexpr_as(ctx, derived->value, derived->type);

            struct QualType *type = type_canonical(ctx->ast, derived->type);
            if ((type->quals & TQ_CONST) && derived->expr) {
                struct APValue *value = eval_expr(ctx->ast, derived->expr);
                if (IsAPConst(value))
                    return codegen_constexpr_as(ctx, value, derived->type);
            }

            struct HirValue addr = codegen_decl_addr(ctx, decl, 0);
            return hir_emit_load(&ctx->builder, addr);
        }

        if (decl->kind == ParmVarDecl) {
            struct HirValue addr = codegen_decl_addr(ctx, decl, 0);
            return hir_emit_load(&ctx->builder, addr);
        }

        if (decl->kind == FunctionDecl)
            return codegen_decl_addr(ctx, decl, 0);

        if (decl->kind == EnumConstantDecl) {
            auto derived = container_of(decl, struct EnumConstantDecl, decl);
            struct APInt *ival = derived->value;
            return codegen_iconst(ctx, derived->type->base, ival->value.mpi);
        }

        unreachable();
    }

    case ArraySubscriptExpr:
        return codegen_expr_load(ctx, expr);

    case AtomicExpr: {
        auto derived = container_of(expr, struct AtomicExpr, expr);

        struct APValue *value = eval_expr(ctx->ast, derived->order);
        if (!IsAPInt(value)) {
            if (derived->opcode == AtomicLoad)
                return codegen_atomic_load(ctx, derived);

            if (derived->opcode == AtomicStore) {
                codegen_atomic_store(ctx, derived);
                return (struct HirValue){};
            }

            unreachable();
        }

        auto ival = container_of(value, struct APInt, base);
        s64 order = mps_to_s64(ival->value);

        if (derived->opcode == AtomicLoad) {
            struct HirValue result = hir_emit_alloca(&ctx->builder, codegen_type(ctx, derived->type->base));
            struct HirValue addr = codegen_scalar_expr(ctx, derived->ptr);

            struct HirValue value;
            switch (order) {
            case 0:
                value = hir_emit_load_relaxed(&ctx->builder, addr);
                break;
            case 1:
                value = hir_emit_load_consume(&ctx->builder, addr);
                break;
            case 2:
                value = hir_emit_load_acquire(&ctx->builder, addr);
                break;
            case 5:
                value = hir_emit_load_seq_cst(&ctx->builder, addr);
                break;
            default:
                unreachable();
            }

            hir_emit_store(&ctx->builder, result, value);
            return hir_emit_load(&ctx->builder, result);
        }

        if (derived->opcode == AtomicStore) {
            struct HirValue store = hir_emit_alloca(&ctx->builder, codegen_type(ctx, derived->value->type->base));
            struct HirValue addr = codegen_scalar_expr(ctx, derived->ptr);
            struct HirValue value = codegen_scalar_expr(ctx, derived->value);
            hir_emit_store(&ctx->builder, store, value);

            value = hir_emit_load(&ctx->builder, store);
            switch (order) {
            case 0:
                hir_emit_store_relaxed(&ctx->builder, addr, value);
                break;
            case 3:
                hir_emit_store_release(&ctx->builder, addr, value);
                break;
            case 5:
                hir_emit_store_seq_cst(&ctx->builder, addr, value);
                break;
            default:
                unreachable();
            }

            return (struct HirValue){};
        }

        unreachable();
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
    struct QualType *canon = type_canonical(ctx->ast, expr->type);
    if (IsVoidType(canon->base) || IsScalarType(canon->base))
        return codegen_scalar_expr(ctx, expr);

    assert(IsAggregateType(canon->base));
    struct HirValue addr = hir_emit_alloca(&ctx->builder, codegen_type(ctx, expr->type->base));

    struct AggValueSlot slot;
    value_slot_init(&slot, addr, false);

    codegen_aggregate_expr(ctx, expr, &slot);
    return addr;
}

void codegen_ignored_expr(struct codegen *ctx, struct Expr *expr)
{
    if (IsLValueExpr(expr)) {
        codegen_lvalue(ctx, expr);
        return;
    }

    struct QualType *canon = type_canonical(ctx->ast, expr->type);
    if (IsAggregateType(canon->base)) {
        struct AggValueSlot slot;
        value_slot_ignore(&slot);
        codegen_aggregate_expr(ctx, expr, &slot);
        return;
    }

    assert(IsVoidType(canon->base) || IsScalarType(canon->base));
    codegen_scalar_expr(ctx, expr);
}

static struct HirValue codegen_constexpr_as(struct codegen *ctx, struct APValue *value, struct QualType *type)
{
    switch (value->kind) {
    case APV_Invalid:
        unreachable();

    case APV_Int: {
        auto derived = container_of(value, struct APInt, base);

        if (!mps_sign(derived->value))
            return codegen_zero(ctx, type->base);

        struct mps ival = derived->value;
        return codegen_iconst(ctx, type->base, ival.mpi);
    }

    case APV_Float: {
        auto derived = container_of(value, struct APFloat, base);
        return codegen_fconst(ctx, type->base, derived->value);
    }

    case APV_ComplexInt: {
        auto derived = container_of(value, struct APComplexInt, base);
        struct QualType *elem = GetElementType(ctx->ast, type);
        struct HirValue real = codegen_iconst(ctx, elem->base, derived->real.mpi);
        struct HirValue imag = codegen_iconst(ctx, elem->base, derived->imag.mpi);
        return hir_emit_complex(ctx->module, codegen_type(ctx, type->base), real, imag);
    }

    case APV_ComplexFloat: {
        auto derived = container_of(value, struct APComplexFloat, base);
        struct QualType *elem = GetElementType(ctx->ast, type);
        struct HirValue real = codegen_fconst(ctx, elem->base, derived->real);
        struct HirValue imag = codegen_fconst(ctx, elem->base, derived->imag);
        return hir_emit_complex(ctx->module, codegen_type(ctx, type->base), real, imag);
    }

    case APV_String: {
        auto derived = container_of(value, struct APString, base);
        return codegen_string_literal(ctx, derived->value, derived->offset);
    }

    case APV_WideString: {
        auto derived = container_of(value, struct APWideString, base);
        return codegen_wide_string_literal(ctx, derived->value, derived->offset);
    }

    case APV_Array: {
        auto derived = container_of(value, struct APArray, base);

        size_t num_elems = derived->count;
        struct QualType *elem = GetElementType(ctx->ast, type);
        struct QualType *canon = type_canonical(ctx->ast, type);

        size_t count = num_elems;
        if (IsConstantArrayType(canon->base)) {
            auto arr_ty = type_container_of(canon, struct ConstantArrayType);
            count = arr_ty->size;
        }

        struct HirValue *elems = arena_bump(&ctx->arena, num_elems * sizeof(struct HirValue));
        for (size_t i = 0; i < num_elems; i++) {
            elems[i] = codegen_constexpr_as(ctx, derived->elems[i], elem);
        }

        struct HirType *elem_ty = codegen_type(ctx, elem->base);
        struct HirType *array_ty = hir_type_array(ctx->module, elem_ty, count);
        struct HirValue new = hir_emit_array(ctx->module, array_ty, elems, num_elems);

        if (IsPointerType(canon->base)) {
            static int num_array;
            const char *sym = fcc_aprintf(&ctx->arena, ".const.arr.%d", num_array++);

            struct HirGlobal *global =
                hir_module_global(ctx->module, sym, new.type, new, MIR_LINKAGE_LOCAL, true, false, false);
            return hir_emit_global(ctx->module, global, 0);
        }

        return new;
    }

    case APV_Union: {
        auto derived = container_of(value, struct APUnion, base);

        struct QualType *canon = type_canonical(ctx->ast, type);
        assert(IsRecordType(canon->base));

        struct FieldDecl *decl = derived->field;
        if (!decl)
            return codegen_zero(ctx, canon->base);

        struct HirValue field = codegen_constexpr_as(ctx, derived->value, decl->type);
        return hir_emit_union(ctx->module, codegen_type(ctx, canon->base), field);
    }

    case APV_Struct: {
        auto derived = container_of(value, struct APStruct, base);
        struct QualType *canon = type_canonical(ctx->ast, type);

        auto record_ty = type_container_of(canon, struct RecordType);
        struct RecordDecl *record = type_record_decl(record_ty);

        struct HirValue *fields = arena_bump(&ctx->arena, record->num_fields * sizeof(struct HirValue));

        struct ValueDecl *it = nullptr;
        while ((it = record_next(it, record))) {
            if (it->kind == FieldDecl) {
                auto field = container_of(it, struct FieldDecl, vdecl);
                fields[field->index] = codegen_constexpr_as(ctx, derived->fields[field->index], field->type);
            }
        }

        struct HirType *hir_type = codegen_type(ctx, type->base);
        return hir_emit_struct(ctx->module, hir_type, fields);
    }

    case APV_LValue: {
        auto derived = container_of(value, struct APLValue, base);
        return codegen_decl_addr(ctx, derived->symbol, derived->offset);
    }
    }
}

struct HirValue codegen_constexpr(struct codegen *ctx, struct Expr *expr)
{
    struct APValue *val = eval_expr(ctx->ast, expr);
    return codegen_constexpr_as(ctx, val, expr->type);
}

struct HirValue codegen_expr_to_bool(struct codegen *ctx, struct Expr *expr)
{
    struct HirValue value = codegen_scalar_expr(ctx, expr);
    return codegen_cast_to_bool(ctx, value);
}
