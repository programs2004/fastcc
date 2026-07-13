#include "codegen_expr.h"
#include "codegen_decl.h"
#include "codegen_stmt.h"
#include "codegen_type.h"

#include "align.h"
#include "minmax.h"

#include <assert.h>

static inline struct MirValue *codegen_block_param(struct MirBlock *block)
{
    struct MirParamValue *param = list_first_entry(&block->params, struct MirParamValue, node);
    return &param->value;
}

static inline struct MirValue *codegen_zero(struct codegen *ctx, struct Type *type)
{
    return mir_value_zero(ctx->module, codegen_type(ctx, type));
}

static inline struct MirValue *codegen_iconst(struct codegen *ctx, struct Type *type, struct mpi value)
{
    return mir_value_iconst(ctx->module, codegen_type(ctx, type), value);
}

static inline struct MirValue *codegen_fconst(struct codegen *ctx, struct Type *type, f64 value)
{
    return mir_value_fconst(ctx->module, codegen_type(ctx, type), value);
}

static inline struct MirValue *codegen_iadd_imm(struct MirBuilder *ctx, struct MirValue *lhs, u64 rhs)
{
    struct MirValue *imm = mir_value_iconst(ctx->module, lhs->type, mpi(rhs));
    return mir_emit_iadd(ctx, lhs, imm, false);
}

static inline struct MirValue *codegen_imul_imm(struct MirBuilder *ctx, struct MirValue *lhs, u64 rhs)
{
    struct MirValue *imm = mir_value_iconst(ctx->module, lhs->type, mpi(rhs));
    return mir_emit_imul(ctx, lhs, imm, false);
}

static inline struct MirValue *codegen_sdiv_imm(struct MirBuilder *ctx, struct MirValue *lhs, u64 rhs)
{
    struct MirValue *imm = mir_value_iconst(ctx->module, lhs->type, mpi(rhs));
    return mir_emit_sdiv(ctx, lhs, imm, true);
}

static inline struct MirValue *codegen_bxor_imm(struct MirBuilder *ctx, struct MirValue *lhs, u64 rhs)
{
    struct MirValue *imm = mir_value_iconst(ctx->module, lhs->type, mpi(rhs));
    return mir_emit_bxor(ctx, lhs, imm);
}

static struct FieldDecl *codegen_union_field(struct codegen *ctx, struct RecordDecl *record)
{
    size_t field_size = 0;
    struct FieldDecl *found = nullptr;

    struct ValueDecl *it = nullptr;
    while ((it = record_next(it, record))) {
        if (it->kind != FieldDecl)
            continue;

        auto field = container_of(it, struct FieldDecl, vdecl);
        size_t size = type_sizeof(ctx->ast, field->type->base);
        size_t align = decl_alignof(ctx->ast, it);

        size_t aligned = ALIGN(size, align);
        if (!found || aligned > field_size) {
            found = field;
            field_size = aligned;
        }
    }

    return found;
}

static struct MirValue *codegen_union(struct codegen *ctx, struct RecordType *union_ty, struct FieldDecl *field,
                                      struct MirValue *value)
{
    struct MirValue *values[2] = {value};

    size_t union_size = type_sizeof(ctx->ast, CreateRecordType(ctx->ast, union_ty->decl)->base);
    size_t field_size = type_sizeof(ctx->ast, field->type->base);

    if (union_size > field_size) {
        size_t pad = union_size - field_size;
        struct MirType *ty_i8 = mir_type_i8();
        struct MirValue **elems = arena_bump(&ctx->arena, pad * sizeof(*elems));

        for (size_t i = 0; i < pad; i++) {
            elems[i] = mir_value_iconst(ctx->module, ty_i8, mpi(0));
        }

        struct MirArrayType *array_ty = mir_type_array(ctx->module, mir_type_i8(), pad);
        values[1] = mir_value_array(ctx->module, array_ty, elems);
    }

    struct MirStructType *struct_ty = codegen_union_type(ctx, union_ty, field);
    return mir_value_struct(ctx->module, struct_ty, values);
}

static struct MirValue *codegen_gep_imm(struct codegen *ctx, struct PointerType *type, struct MirValue *ptr,
                                        size_t index)
{
    if (index == 0)
        return ptr;

    struct MirValue *idx = codegen_iconst(ctx, GetIntPtrType(ctx->ast)->base, mpi(index));
    return codegen_gep(ctx, type, ptr, idx, false);
}

static inline void codegen_array_tail(struct codegen *ctx, struct PointerType *type, struct AggValueSlot *dst,
                                      size_t lo, size_t hi)
{
    if (dst->zeroed || lo >= hi)
        return;

    struct MirValue *begin = codegen_gep_imm(ctx, type, dst->addr, lo);
    struct MirValue *end = codegen_gep_imm(ctx, type, dst->addr, hi);

    struct MirType *ty_ptr = mir_type_ptr();
    struct MirBlock *bb_body = mir_block_new(&ctx->builder, &ty_ptr, 1);
    struct MirBlock *bb_next = codegen_block_new(ctx);
    codegen_branch_with(ctx, bb_body, &begin);

    codegen_block(ctx, bb_body);
    struct MirValue *current = codegen_block_param(bb_body);

    struct AggValueSlot slot;
    value_slot_init(&slot, current);
    codegen_zero_init(ctx, type->pointee->base, &slot);

    struct MirValue *next = codegen_gep_imm(ctx, type, current, 1);
    struct MirValue *cond = mir_emit_icmp_eq(&ctx->builder, next, end);
    mir_emit_brif(&ctx->builder, cond, bb_next, bb_body, nullptr, &next);

    codegen_block(ctx, bb_next);
}

static inline size_t offset_alignof(size_t offset, size_t align)
{
    if (offset == 0)
        return align;

    return min(align, offset & -offset);
}

static inline void codegen_zero_padding(struct codegen *ctx, struct Type *type, struct AggValueSlot *slot, size_t lo,
                                        size_t hi)
{
    if (slot->zeroed || lo >= hi)
        return;

    struct MirValue *dst = slot->addr;
    if (lo != 0) {
        struct MirValue *offset = mir_value_iconst(ctx->module, mir_type_i64(), mpi(lo));
        dst = mir_emit_gep(&ctx->builder, mir_type_i8(), dst, offset, false);
    }

    size_t align = offset_alignof(lo, type_alignof(ctx->ast, type));
    struct MirValue *value = mir_value_iconst(ctx->module, mir_type_i8(), mpi(0));
    struct MirValue *len = mir_value_iconst(ctx->module, mir_type_i64(), mpi(hi - lo));
    mir_emit_memset(&ctx->builder, dst, value, len, align);
}

static void codegen_init_expr(struct codegen *ctx, struct InitListExpr *expr, struct AggValueSlot *dst)
{
    struct QualType *canon = type_canonical(ctx->ast, expr->type);
    if (IsArrayType(canon->base)) {
        auto arr_ty = type_container_of(canon, struct IncompleteArrayType);

        struct QualType *decay = type_decay(ctx->ast, canon);
        auto ptr_ty = type_container_of(decay, struct PointerType);

        size_t i = 0;
        struct Expr *it;

        list_for_each_entry (it, &expr->inits, node) {
            struct MirValue *elem = codegen_gep_imm(ctx, ptr_ty, dst->addr, i++);
            codegen_store_expr(ctx, arr_ty->elem->base, it, elem);
        }

        if (IsConstantArrayType(canon->base)) {
            auto arr_ty = type_container_of(canon, struct ConstantArrayType);
            codegen_array_tail(ctx, ptr_ty, dst, i, arr_ty->size);
        }

        return;
    }

    if (IsRecordType(canon->base)) {
        auto record_ty = type_container_of(canon, struct RecordType);
        struct RecordDecl *record = type_record_decl(record_ty);

        if (record->is_union) {
            auto init = list_first_entry(&expr->inits, struct Expr, node);
            struct MirValue *elem = codegen_member(ctx, record_ty, &expr->field->vdecl, dst->addr);
            codegen_store_expr(ctx, expr->field->type->base, init, elem);
            return;
        }

        size_t i = 0;
        size_t prev = 0;

        struct Expr *it;
        list_for_each_entry (it, &expr->inits, node) {
            struct FieldDecl *field = record_indexof(record, i++);
            size_t offset = record->layout->field_offsets[field->index] / 8;
            codegen_zero_padding(ctx, canon->base, dst, prev, offset);

            struct MirValue *elem = codegen_member(ctx, record_ty, &field->vdecl, dst->addr);
            codegen_store_expr(ctx, field->type->base, it, elem);

            prev = offset + type_sizeof(ctx->ast, field->type->base);
        }

        size_t size = type_sizeof(ctx->ast, canon->base);
        codegen_zero_padding(ctx, canon->base, dst, prev, size);
        return;
    }

    unreachable();
}

static void codegen_aggregate_expr(struct codegen *ctx, struct Expr *expr, struct AggValueSlot *dst)
{
    struct Expr *base = expr_unsugar(expr);
    switch (base->kind) {
    case CStyleCastExpr:
    case ImplicitCastExpr: {
        auto expr = container_of(base, struct CastExpr, expr);
        codegen_aggregate_expr(ctx, expr->Sub, dst);
        return;
    }

    case CompoundLiteralExpr: {
        auto expr = container_of(base, struct CompoundLiteralExpr, expr);
        codegen_aggregate_expr(ctx, &expr->init->expr, dst);
        return;
    }

    case ImplicitValueInitExpr:
        codegen_zero_init(ctx, base->type->base, dst);
        return;

    case InitListExpr: {
        auto expr = container_of(base, struct InitListExpr, expr);
        codegen_init_expr(ctx, expr, dst);
        return;
    }

    case ConditionalExpr: {
        auto expr = container_of(base, struct ConditionalExpr, expr);

        struct MirBlock *bb_then = codegen_block_new(ctx);
        struct MirBlock *bb_else = codegen_block_new(ctx);

        codegen_branch_expr(ctx, expr->Cond, bb_then, bb_else, nullptr, nullptr);
        struct MirBlock *bb_next = codegen_block_new(ctx);

        codegen_block(ctx, bb_then);
        codegen_aggregate_expr(ctx, expr->LHS, dst);
        codegen_branch(ctx, bb_next);

        codegen_block(ctx, bb_else);
        codegen_aggregate_expr(ctx, expr->RHS, dst);

        codegen_block(ctx, bb_next);
        return;
    }

    case CallExpr: {
        auto expr = container_of(base, struct CallExpr, expr);
        codegen_call_aggregate(ctx, expr, dst->addr);
        return;
    }

    case BinaryExpr: {
        auto expr = container_of(base, struct BinaryExpr, expr);
        if (expr->opcode == BE_Comma) {
            codegen_expr(ctx, expr->LHS);
            codegen_aggregate_expr(ctx, expr->RHS, dst);
            return;
        }

        break;
    }

    default:
        break;
    }

    struct MirValue *value = codegen_expr(ctx, base);
    codegen_store(ctx, base->type->base, dst->addr, value);
}

void codegen_store_expr(struct codegen *ctx, struct Type *type, struct Expr *expr, struct MirValue *dst)
{
    struct Type *canon = type_desugar(type);
    if (IsAggregateType(canon)) {
        struct AggValueSlot slot;
        value_slot_init(&slot, dst);
        codegen_aggregate_expr(ctx, expr, &slot);
        return;
    }

    struct MirValue *value = codegen_expr(ctx, expr);
    codegen_store(ctx, type, dst, value);
}

static struct MirValue *codegen_cast_int_to_bool(struct codegen *ctx, struct MirValue *value, struct Type *from)
{
    struct MirInst *inst = mir_value_inst(value);
    if (inst && inst->kind == IR_INST_UEXTEND) {
        auto cast = container_of(inst, struct CastInst, inst);
        if (cast->value->type == mir_type_i1()) {
            struct MirValue *result = cast->value;
            if (value->num_uses == 0)
                mir_block_unlink(ctx->builder.current, inst);

            return result;
        }
    }

    struct MirValue *zero = codegen_iconst(ctx, from, mpi(0));
    return mir_emit_icmp_ne(&ctx->builder, value, zero);
}

static struct MirValue *codegen_cast_to_bool(struct codegen *ctx, struct MirValue *value, struct Type *from)
{
    struct Type *canon = type_desugar(from);
    if (IsBoolType(canon))
        return value;

    if (IsIntegerType(canon))
        return codegen_cast_int_to_bool(ctx, value, canon);

    if (IsFloatingType(canon)) {
        struct MirValue *zero = codegen_fconst(ctx, canon, 0);
        return mir_emit_fcmp_une(&ctx->builder, value, zero);
    }

    if (IsPointerType(canon) || IsNullptrType(canon)) {
        struct MirValue *zero = codegen_zero(ctx, canon);
        return mir_emit_icmp_ne(&ctx->builder, value, zero);
    }

    unreachable();
}

static struct MirValue *codegen_int_cast(struct codegen *ctx, struct MirValue *value, struct Type *from,
                                         struct Type *to)
{
    size_t src_bits = type_bitsof(ctx->ast, from);
    size_t dst_bits = type_bitsof(ctx->ast, to);

    if (dst_bits == src_bits)
        return value;

    struct MirType *type = codegen_type(ctx, to);
    if (dst_bits < src_bits)
        return mir_emit_ireduce(&ctx->builder, value, type, false);

    return IsSignedIntegerOrEnumerationType(ctx->ast, from) ? mir_emit_sextend(&ctx->builder, value, type)
                                                            : mir_emit_uextend(&ctx->builder, value, type);
}

static struct MirValue *codegen_cast(struct codegen *ctx, struct MirValue *value, struct Type *from, struct Type *to)
{
    to = type_desugar(to);
    from = type_desugar(from);

    if (IsVoidType(to))
        return nullptr;

    if (IsBoolType(to))
        return codegen_cast_to_bool(ctx, value, from);

    if (IsArrayType(from) && IsPointerType(to)) {
        auto array_ty = container_of(from, struct IncompleteArrayType, type);
        struct MirValue *idx = codegen_iconst(ctx, GetIntPtrType(ctx->ast)->base, mpi(0));
        return codegen_array_gep(ctx, array_ty, value, idx, false);
    }

    if (IsFunctionProtoType(from) && IsPointerType(to))
        return value;

    if (IsIntegerType(from) && IsIntegerType(to))
        return codegen_int_cast(ctx, value, from, to);

    struct MirType *type = codegen_type(ctx, to);
    if (IsFloatingType(from) && IsFloatingType(to)) {
        size_t src_bits = type_bitsof(ctx->ast, from);
        size_t dst_bits = type_bitsof(ctx->ast, to);

        if (dst_bits > src_bits)
            return mir_emit_fpromote(&ctx->builder, value, type);

        if (dst_bits < src_bits)
            return mir_emit_fdemote(&ctx->builder, value, type);

        return value;
    }

    if (IsIntegerType(from) && IsFloatingType(to)) {
        if (IsUnsignedIntegerOrEnumerationType(ctx->ast, from)) {
            return mir_emit_fcvt_from_uint(&ctx->builder, value, type);
        } else {
            return mir_emit_fcvt_from_sint(&ctx->builder, value, type);
        }
    }

    if (IsFloatingType(from) && IsIntegerType(to)) {
        if (IsUnsignedIntegerOrEnumerationType(ctx->ast, to)) {
            return mir_emit_fcvt_to_uint(&ctx->builder, value, type);
        } else {
            return mir_emit_fcvt_to_sint(&ctx->builder, value, type);
        }
    }

    if (IsPointerType(from) && IsIntegerType(to))
        return mir_emit_ptr_to_int(&ctx->builder, value, type);

    if (IsIntegerType(from) && IsPointerType(to))
        return mir_emit_int_to_ptr(&ctx->builder, value);

    return mir_emit_reinterpret(&ctx->builder, value, type);
}

static struct MirValue *codegen_decl_addr(struct codegen *ctx, struct ValueDecl *decl)
{
    struct MirValue *addr = codegen_get_value(ctx, &decl->decl);
    if (addr)
        return addr;

    if (decl->kind == VarDecl) {
        auto var = container_of(decl, struct VarDecl, vdecl);
        struct MirGlobal *global = codegen_get_or_create_global(ctx, var);
        return mir_value_global(ctx->module, global);
    }

    if (decl->kind == FunctionDecl) {
        auto func = container_of(decl, struct FunctionDecl, vdecl);
        struct MirFunction *function = codegen_get_or_create_function(ctx, func);
        return mir_value_function(ctx->module, function);
    }

    unreachable();
}

static struct MirValue *codegen_string_literal(struct codegen *ctx, struct sv val)
{
    static size_t num_strings;
    const char *sym = fcc_aprintf(&ctx->arena, ".str.%zu", num_strings++);

    struct MirValue *init = mir_value_string(ctx->module, val);
    struct MirGlobal *global = mir_module_global(ctx->module, sym, init->type, init, IR_LINKAGE_LOCAL, true, false);
    return mir_value_global(ctx->module, global);
}

static struct MirValue *codegen_lvalue(struct codegen *ctx, struct Expr *base)
{
    switch (base->kind) {
    case ParenExpr: {
        auto expr = container_of(base, struct ParenExpr, expr);
        return codegen_lvalue(ctx, expr->Sub);
    }

    case CompoundLiteralExpr: {
        auto expr = container_of(base, struct CompoundLiteralExpr, expr);
        struct MirValue *alloca = codegen_alloca(ctx, expr->type->base);

        struct AggValueSlot slot;
        value_slot_init(&slot, alloca);
        codegen_aggregate_expr(ctx, base, &slot);
        return alloca;
    }

    case ImplicitCastExpr:
    case CStyleCastExpr: {
        auto expr = container_of(base, struct CastExpr, expr);
        return codegen_lvalue(ctx, expr->Sub);
    }

    case StringLiteral:
    case PredefinedExpr: {
        auto expr = container_of(base, struct StringLiteral, expr);
        return codegen_string_literal(ctx, expr->val);
    }

    case DeclRefExpr: {
        auto expr = container_of(base, struct DeclRefExpr, expr);
        return codegen_decl_addr(ctx, expr->decl);
    }

    case UnaryExpr: {
        auto expr = container_of(base, struct UnaryExpr, expr);
        assert(expr->opcode == UE_Deref && "not implemented");
        return codegen_expr(ctx, expr->Sub);
    }

    case MemberExpr: {
        auto expr = container_of(base, struct MemberExpr, expr);

        struct QualType *type = expr->base->type;
        if (expr->is_arrow) {
            type = GetPointeeType(ctx->ast, type);
        }

        struct QualType *canon = type_canonical(ctx->ast, type);
        assert(IsRecordType(canon->base));

        auto record_ty = type_container_of(canon, struct RecordType);
        struct RecordDecl *record = type_record_decl(record_ty);

        struct MirValue *addr = codegen_expr(ctx, expr->base);
        struct ValueDecl *member = record_lookup(record, expr->member->symbol);

        return codegen_member(ctx, record_ty, member, addr);
    }

    case ArraySubscriptExpr: {
        auto expr = container_of(base, struct ArraySubscriptExpr, expr);

        struct Expr *LHS = expr->LHS;
        struct Expr *RHS = expr->RHS;

        if (LHS->kind == ImplicitCastExpr) {
            auto cast = container_of(LHS, struct CastExpr, expr);
            if (cast->cast_kind == CE_ArrayToPointerDecay) {
                LHS = cast->Sub;
            }
        }

        struct QualType *LT = type_canonical(ctx->ast, LHS->type);
        struct QualType *RT = type_canonical(ctx->ast, RHS->type);

        struct MirValue *addr = codegen_expr(ctx, LHS);
        struct MirValue *idx = codegen_expr(ctx, RHS);
        idx = codegen_int_cast(ctx, idx, RT->base, GetIntPtrType(ctx->ast)->base);

        bool nuw = !IsSignedIntegerOrEnumerationType(ctx->ast, RT->base);
        if (IsPointerType(LT->base)) {
            auto ptr_ty = type_container_of(LT, struct PointerType);
            return codegen_gep(ctx, ptr_ty, addr, idx, nuw);
        } else {
            assert(IsArrayType(LT->base));
            auto arr_ty = type_container_of(LT, struct IncompleteArrayType);
            return codegen_array_gep(ctx, arr_ty, addr, idx, nuw);
        }
    }

    default:
        unreachable();
    }
}

static struct MirValue *codegen_offsetof_expr(struct codegen *ctx, struct OffsetOfExpr *expr)
{
    struct MirValue *result = codegen_iconst(ctx, expr->type->base, mpi(0));

    struct OffsetOfNode *it;
    struct QualType *type = expr->base;

    list_for_each_entry (it, &expr->nodes, node) {
        struct QualType *canon = type_canonical(ctx->ast, type);

        if (it->field) {
            assert(IsRecordType(canon->base));
            auto record_ty = type_container_of(canon, struct RecordType);

            type = it->field->type;
            struct RecordDecl *record = type_record_decl(record_ty);

            size_t field_offset = record->layout->field_offsets[it->field->index] / 8;
            result = codegen_iadd_imm(&ctx->builder, result, field_offset);
            continue;
        }

        if (it->index) {
            assert(IsArrayType(canon->base));
            auto arr_ty = type_container_of(canon, struct IncompleteArrayType);

            type = arr_ty->elem;
            size_t elem_size = type_sizeof(ctx->ast, arr_ty->elem->base);

            struct MirValue *offset = codegen_expr(ctx, it->index);
            offset = codegen_cast(ctx, offset, it->index->type->base, expr->type->base);

            if (elem_size != 1) {
                offset = codegen_imul_imm(&ctx->builder, offset, elem_size);
            }

            result = mir_emit_iadd(&ctx->builder, result, offset, false);
            continue;
        }

        unreachable();
    }

    return result;
}

void codegen_branch_expr(struct codegen *ctx, struct Expr *expr, struct MirBlock *bb_true, struct MirBlock *bb_false,
                         struct MirValue *true_values[], struct MirValue *false_values[])
{
    struct Expr *base = expr_unsugar(expr);

    switch (base->kind) {
    case UnaryExpr: {
        auto expr = container_of(base, struct UnaryExpr, expr);
        if (expr->opcode == UE_LNot) {
            codegen_branch_expr(ctx, expr->Sub, bb_false, bb_true, false_values, true_values);
            return;
        }

        break;
    }

    case BinaryExpr: {
        auto expr = container_of(base, struct BinaryExpr, expr);

        switch (expr->opcode) {
        case BE_Comma:
            codegen_expr(ctx, expr->LHS);
            codegen_branch_expr(ctx, expr->RHS, bb_true, bb_false, true_values, false_values);
            return;

        case BE_LAnd: {
            struct MirBlock *bb_rhs = codegen_block_new(ctx);
            codegen_branch_expr(ctx, expr->LHS, bb_rhs, bb_false, nullptr, false_values);
            codegen_block(ctx, bb_rhs);
            codegen_branch_expr(ctx, expr->RHS, bb_true, bb_false, true_values, false_values);
            return;
        }

        case BE_LOr: {
            struct MirBlock *bb_rhs = codegen_block_new(ctx);
            codegen_branch_expr(ctx, expr->LHS, bb_true, bb_rhs, true_values, nullptr);
            codegen_block(ctx, bb_rhs);
            codegen_branch_expr(ctx, expr->RHS, bb_true, bb_false, true_values, false_values);
            return;
        }

        default:
            break;
        }

        break;
    }

    case ConditionalExpr: {
        auto expr = container_of(base, struct ConditionalExpr, expr);

        struct MirBlock *bb_then = codegen_block_new(ctx);
        struct MirBlock *bb_else = codegen_block_new(ctx);
        codegen_branch_expr(ctx, expr->Cond, bb_then, bb_else, nullptr, nullptr);

        codegen_block(ctx, bb_then);
        codegen_branch_expr(ctx, expr->LHS, bb_true, bb_false, true_values, false_values);

        codegen_block(ctx, bb_else);
        codegen_branch_expr(ctx, expr->RHS, bb_true, bb_false, true_values, false_values);
        return;
    }

    default:
        break;
    }

    struct MirValue *cond = codegen_expr_to_bool(ctx, base);
    mir_emit_brif(&ctx->builder, cond, bb_true, bb_false, true_values, false_values);
}

static struct MirValue *codegen_unary(struct codegen *ctx, struct UnaryExpr *expr)
{
    switch (expr->opcode) {
    case UE_Plus:
        return codegen_expr(ctx, expr->Sub);

    case UE_Minus: {
        struct QualType *canon = type_canonical(ctx->ast, expr->type);
        if (IsIntegerType(canon->base)) {
            struct MirValue *value = codegen_expr(ctx, expr->Sub);
            return mir_emit_ineg(&ctx->builder, value, IsSignedIntegerOrEnumerationType(ctx->ast, canon->base));
        } else {
            struct MirValue *value = codegen_expr(ctx, expr->Sub);
            return mir_emit_fneg(&ctx->builder, value);
        }
    }

    case UE_Not: {
        struct MirValue *value = codegen_expr(ctx, expr->Sub);
        return mir_emit_bnot(&ctx->builder, value);
    }

    case UE_LNot: {
        struct MirValue *value = codegen_expr_to_bool(ctx, expr->Sub);
        struct MirValue *cmp = codegen_bxor_imm(&ctx->builder, value, 1);
        return mir_emit_uextend(&ctx->builder, cmp, codegen_type(ctx, expr->type->base));
    }

    case UE_AddrOf:
        return codegen_lvalue(ctx, expr->Sub);

    case UE_Deref: {
        struct QualType *pointee = GetPointeeType(ctx->ast, expr->Sub->type);
        struct MirValue *addr = codegen_expr(ctx, expr->Sub);
        return codegen_load(ctx, pointee->base, addr);
    }

    case UE_PreInc:
    case UE_PreDec:
    case UE_PostInc:
    case UE_PostDec: {
        bool is_inc = (expr->opcode == UE_PreInc || expr->opcode == UE_PostInc);
        bool is_pre = (expr->opcode == UE_PreInc || expr->opcode == UE_PreDec);

        struct MirValue *addr = codegen_lvalue(ctx, expr->Sub);
        struct QualType *canon = type_canonical(ctx->ast, expr->Sub->type);
        struct MirValue *value = codegen_load(ctx, canon->base, addr);

        struct MirValue *next;
        if (IsFloatingType(canon->base)) {
            struct MirValue *step = codegen_fconst(ctx, canon->base, is_inc ? 1 : -1);
            next = mir_emit_fadd(&ctx->builder, value, step);
        } else if (IsIntegerType(canon->base)) {
            struct MirValue *step = codegen_iconst(ctx, canon->base, mpi(is_inc ? 1 : -1));
            next = mir_emit_iadd(&ctx->builder, value, step, IsSignedIntegerOrEnumerationType(ctx->ast, canon->base));
        } else {
            assert(IsPointerType(canon->base));
            struct MirType *ty_i32 = mir_type_i32();
            struct MirValue *idx = mir_value_iconst(ctx->module, ty_i32, mpi(is_inc ? 1 : -1));

            auto ptr_ty = type_container_of(canon, struct PointerType);
            next = codegen_gep(ctx, ptr_ty, value, idx, is_inc);
        }

        codegen_store(ctx, canon->base, addr, next);
        return is_pre ? next : value;
    }

    default:
        unreachable();
    }
}

static inline struct BinaryExpr *codegen_mul_expr(struct codegen *ctx, struct Expr *expr, struct Type *type)
{
    expr = expr_unsugar(expr);
    if (expr->kind != BinaryExpr)
        return nullptr;

    auto mul = container_of(expr, struct BinaryExpr, expr);
    if (mul->opcode != BE_Mul)
        return nullptr;

    if (!type_unqual_equals(ctx->ast, mul->type->base, type))
        return nullptr;

    return mul;
}

static inline struct MirValue *codegen_try_fmuladd(struct codegen *ctx, struct BinaryExpr *expr)
{
    if (expr->opcode != BE_Add && expr->opcode != BE_Sub)
        return nullptr;

    struct QualType *canon = type_canonical(ctx->ast, expr->type);
    if (!IsFloatingType(canon->base))
        return nullptr;

    struct BinaryExpr *LHS = codegen_mul_expr(ctx, expr->LHS, canon->base);
    if (LHS) {
        struct MirValue *val = codegen_expr(ctx, LHS->LHS);
        struct MirValue *mul = codegen_expr(ctx, LHS->RHS);
        struct MirValue *add = codegen_expr(ctx, expr->RHS);

        if (expr->opcode == BE_Sub) {
            add = mir_emit_fneg(&ctx->builder, add);
        }

        return mir_emit_fmuladd(&ctx->builder, val, mul, add);
    }

    struct BinaryExpr *RHS = codegen_mul_expr(ctx, expr->RHS, canon->base);
    if (RHS) {
        struct MirValue *add = codegen_expr(ctx, expr->LHS);
        struct MirValue *val = codegen_expr(ctx, RHS->LHS);
        struct MirValue *mul = codegen_expr(ctx, RHS->RHS);

        if (expr->opcode == BE_Sub) {
            val = mir_emit_fneg(&ctx->builder, val);
        }

        return mir_emit_fmuladd(&ctx->builder, val, mul, add);
    }

    return nullptr;
}

static struct MirValue *codegen_shift_cast(struct codegen *ctx, struct MirValue *value, struct Type *from,
                                           struct Type *to)
{
    size_t src_bits = type_bitsof(ctx->ast, from);
    size_t dst_bits = type_bitsof(ctx->ast, to);

    struct MirType *type = codegen_type(ctx, to);
    if (dst_bits > src_bits)
        return mir_emit_uextend(&ctx->builder, value, type);

    if (dst_bits < src_bits)
        return mir_emit_ireduce(&ctx->builder, value, type, false);

    return value;
}

static struct MirValue *codegen_binary(struct codegen *ctx, struct BinaryExpr *expr)
{
    struct MirValue *result = codegen_try_fmuladd(ctx, expr);
    if (result)
        return result;

    struct QualType *LT = type_canonical(ctx->ast, expr->LHS->type);
    struct QualType *RT = type_canonical(ctx->ast, expr->RHS->type);
    struct QualType *ResultTy = type_canonical(ctx->ast, expr->type);

    switch (expr->opcode) {
    case BE_Add: {
        struct MirValue *LHS = codegen_expr(ctx, expr->LHS);
        struct MirValue *RHS = codegen_expr(ctx, expr->RHS);

        if (IsPointerType(LT->base) && IsIntegerType(RT->base)) {
            RHS = codegen_int_cast(ctx, RHS, RT->base, GetIntPtrType(ctx->ast)->base);
            auto ptr_ty = type_container_of(LT, struct PointerType);
            return codegen_gep(ctx, ptr_ty, LHS, RHS, !IsSignedIntegerOrEnumerationType(ctx->ast, RT->base));
        }

        if (IsIntegerType(LT->base) && IsPointerType(RT->base)) {
            LHS = codegen_int_cast(ctx, LHS, LT->base, GetIntPtrType(ctx->ast)->base);
            auto ptr_ty = type_container_of(RT, struct PointerType);
            return codegen_gep(ctx, ptr_ty, RHS, LHS, !IsSignedIntegerOrEnumerationType(ctx->ast, LT->base));
        }

        if (IsIntegerType(ResultTy->base)) {
            return mir_emit_iadd(&ctx->builder, LHS, RHS, IsSignedInteger(ResultTy->base));
        } else {
            return mir_emit_fadd(&ctx->builder, LHS, RHS);
        }
    }

    case BE_Sub: {
        struct MirValue *LHS = codegen_expr(ctx, expr->LHS);
        struct MirValue *RHS = codegen_expr(ctx, expr->RHS);

        if (IsPointerType(LT->base) && IsIntegerType(RT->base)) {
            RHS = codegen_int_cast(ctx, RHS, RT->base, GetIntPtrType(ctx->ast)->base);
            struct MirValue *offset = mir_emit_ineg(&ctx->builder, RHS, false);

            auto ptr_ty = type_container_of(LT, struct PointerType);
            return codegen_gep(ctx, ptr_ty, LHS, offset, false);
        }

        if (IsPointerType(LT->base) && IsPointerType(RT->base)) {
            struct MirType *type = codegen_type(ctx, ResultTy->base);
            LHS = mir_emit_ptr_to_int(&ctx->builder, LHS, type);
            RHS = mir_emit_ptr_to_int(&ctx->builder, RHS, type);

            auto ptr_ty = type_container_of(LT, struct PointerType);
            size_t step = type_sizeof(ctx->ast, ptr_ty->pointee->base);

            struct MirValue *offset = mir_emit_isub(&ctx->builder, LHS, RHS, false);
            if (step != 1) {
                offset = codegen_sdiv_imm(&ctx->builder, offset, step);
            }

            return offset;
        }

        if (IsIntegerType(ResultTy->base)) {
            return mir_emit_isub(&ctx->builder, LHS, RHS, IsSignedInteger(ResultTy->base));
        } else {
            return mir_emit_fsub(&ctx->builder, LHS, RHS);
        }
    }

    case BE_Mul: {
        struct MirValue *LHS = codegen_expr(ctx, expr->LHS);
        struct MirValue *RHS = codegen_expr(ctx, expr->RHS);

        if (IsIntegerType(ResultTy->base)) {
            return mir_emit_imul(&ctx->builder, LHS, RHS, IsSignedInteger(ResultTy->base));
        } else {
            return mir_emit_fmul(&ctx->builder, LHS, RHS);
        }
    }

    case BE_Div: {
        struct MirValue *LHS = codegen_expr(ctx, expr->LHS);
        struct MirValue *RHS = codegen_expr(ctx, expr->RHS);

        if (IsFloatingType(ResultTy->base)) {
            return mir_emit_fdiv(&ctx->builder, LHS, RHS);
        } else if (IsSignedInteger(ResultTy->base)) {
            return mir_emit_sdiv(&ctx->builder, LHS, RHS, false);
        } else {
            return mir_emit_udiv(&ctx->builder, LHS, RHS, false);
        }
    }

    case BE_Rem: {
        struct MirValue *LHS = codegen_expr(ctx, expr->LHS);
        struct MirValue *RHS = codegen_expr(ctx, expr->RHS);

        if (IsSignedInteger(ResultTy->base)) {
            return mir_emit_srem(&ctx->builder, LHS, RHS);
        } else {
            return mir_emit_urem(&ctx->builder, LHS, RHS);
        }
    }

    case BE_And: {
        struct MirValue *LHS = codegen_expr(ctx, expr->LHS);
        struct MirValue *RHS = codegen_expr(ctx, expr->RHS);
        return mir_emit_band(&ctx->builder, LHS, RHS);
    }

    case BE_Or: {
        struct MirValue *LHS = codegen_expr(ctx, expr->LHS);
        struct MirValue *RHS = codegen_expr(ctx, expr->RHS);
        return mir_emit_bor(&ctx->builder, LHS, RHS, false);
    }

    case BE_Xor: {
        struct MirValue *LHS = codegen_expr(ctx, expr->LHS);
        struct MirValue *RHS = codegen_expr(ctx, expr->RHS);
        return mir_emit_bxor(&ctx->builder, LHS, RHS);
    }

    case BE_Shl: {
        struct MirValue *LHS = codegen_expr(ctx, expr->LHS);
        struct MirValue *RHS = codegen_expr(ctx, expr->RHS);

        RHS = codegen_shift_cast(ctx, RHS, RT->base, ResultTy->base);
        return mir_emit_ishl(&ctx->builder, LHS, RHS, false);
    }

    case BE_Shr: {
        struct MirValue *LHS = codegen_expr(ctx, expr->LHS);
        struct MirValue *RHS = codegen_expr(ctx, expr->RHS);
        RHS = codegen_shift_cast(ctx, RHS, RT->base, ResultTy->base);

        if (IsSignedInteger(ResultTy->base)) {
            return mir_emit_sshr(&ctx->builder, LHS, RHS, false);
        } else {
            return mir_emit_ushr(&ctx->builder, LHS, RHS, false);
        }
    }

    case BE_EQ: {
        struct MirValue *LHS = codegen_expr(ctx, expr->LHS);
        struct MirValue *RHS = codegen_expr(ctx, expr->RHS);

        struct MirValue *cmp;
        if (IsFloatingType(LT->base))
            cmp = mir_emit_fcmp_eq(&ctx->builder, LHS, RHS);
        else
            cmp = mir_emit_icmp_eq(&ctx->builder, LHS, RHS);

        return mir_emit_uextend(&ctx->builder, cmp, codegen_type(ctx, ResultTy->base));
    }

    case BE_NE: {
        struct MirValue *LHS = codegen_expr(ctx, expr->LHS);
        struct MirValue *RHS = codegen_expr(ctx, expr->RHS);

        struct MirValue *cmp;
        if (IsFloatingType(LT->base))
            cmp = mir_emit_fcmp_une(&ctx->builder, LHS, RHS);
        else
            cmp = mir_emit_icmp_ne(&ctx->builder, LHS, RHS);

        return mir_emit_uextend(&ctx->builder, cmp, codegen_type(ctx, ResultTy->base));
    }

    case BE_GT: {
        struct MirValue *LHS = codegen_expr(ctx, expr->LHS);
        struct MirValue *RHS = codegen_expr(ctx, expr->RHS);

        struct MirValue *cmp;
        if (IsFloatingType(LT->base))
            cmp = mir_emit_fcmp_gt(&ctx->builder, LHS, RHS);
        else if (IsSignedIntegerOrEnumerationType(ctx->ast, LT->base))
            cmp = mir_emit_icmp_sgt(&ctx->builder, LHS, RHS);
        else
            cmp = mir_emit_icmp_ugt(&ctx->builder, LHS, RHS);

        return mir_emit_uextend(&ctx->builder, cmp, codegen_type(ctx, ResultTy->base));
    }

    case BE_GE: {
        struct MirValue *LHS = codegen_expr(ctx, expr->LHS);
        struct MirValue *RHS = codegen_expr(ctx, expr->RHS);

        struct MirValue *cmp;
        if (IsFloatingType(LT->base))
            cmp = mir_emit_fcmp_ge(&ctx->builder, LHS, RHS);
        else if (IsSignedIntegerOrEnumerationType(ctx->ast, LT->base))
            cmp = mir_emit_icmp_sge(&ctx->builder, LHS, RHS);
        else
            cmp = mir_emit_icmp_uge(&ctx->builder, LHS, RHS);

        return mir_emit_uextend(&ctx->builder, cmp, codegen_type(ctx, ResultTy->base));
    }

    case BE_LT: {
        struct MirValue *LHS = codegen_expr(ctx, expr->LHS);
        struct MirValue *RHS = codegen_expr(ctx, expr->RHS);

        struct MirValue *cmp;
        if (IsFloatingType(LT->base))
            cmp = mir_emit_fcmp_lt(&ctx->builder, LHS, RHS);
        else if (IsSignedIntegerOrEnumerationType(ctx->ast, LT->base))
            cmp = mir_emit_icmp_slt(&ctx->builder, LHS, RHS);
        else
            cmp = mir_emit_icmp_ult(&ctx->builder, LHS, RHS);

        return mir_emit_uextend(&ctx->builder, cmp, codegen_type(ctx, ResultTy->base));
    }

    case BE_LE: {
        struct MirValue *LHS = codegen_expr(ctx, expr->LHS);
        struct MirValue *RHS = codegen_expr(ctx, expr->RHS);

        struct MirValue *cmp;
        if (IsFloatingType(LT->base))
            cmp = mir_emit_fcmp_le(&ctx->builder, LHS, RHS);
        else if (IsSignedIntegerOrEnumerationType(ctx->ast, LT->base))
            cmp = mir_emit_icmp_sle(&ctx->builder, LHS, RHS);
        else
            cmp = mir_emit_icmp_ule(&ctx->builder, LHS, RHS);

        return mir_emit_uextend(&ctx->builder, cmp, codegen_type(ctx, ResultTy->base));
    }

    case BE_LAnd:
    case BE_LOr: {
        struct MirType *ty_bool = mir_type_i1();
        struct MirBlock *bb_next = codegen_block_new(ctx);
        struct MirBlock *bb_cont = mir_block_new(&ctx->builder, &ty_bool, 1);

        if (expr->opcode == BE_LOr) {
            struct MirValue *v_true = mir_value_iconst(ctx->module, ty_bool, mpi(1));
            codegen_branch_expr(ctx, expr->LHS, bb_cont, bb_next, &v_true, nullptr);
        } else {
            struct MirValue *v_false = mir_value_iconst(ctx->module, ty_bool, mpi(0));
            codegen_branch_expr(ctx, expr->LHS, bb_next, bb_cont, nullptr, &v_false);
        }

        codegen_block(ctx, bb_next);
        struct MirValue *rhs = codegen_expr_to_bool(ctx, expr->RHS);
        codegen_branch_with(ctx, bb_cont, &rhs);

        codegen_block(ctx, bb_cont);
        struct MirValue *result = codegen_block_param(bb_cont);
        return mir_emit_uextend(&ctx->builder, result, codegen_type(ctx, ResultTy->base));
    }

    case BE_Comma:
        codegen_expr(ctx, expr->LHS);
        return codegen_expr(ctx, expr->RHS);

    case BE_Assign:
        if (IsAggregateType(LT->base)) {
            struct MirValue *LHS = codegen_lvalue(ctx, expr->LHS);
            struct MirValue *RHS = codegen_expr(ctx, expr->RHS);
            codegen_store(ctx, LT->base, LHS, RHS);
            return RHS;
        } else {
            struct MirValue *RHS = codegen_expr(ctx, expr->RHS);
            struct MirValue *LHS = codegen_lvalue(ctx, expr->LHS);
            codegen_store(ctx, LT->base, LHS, RHS);
            return RHS;
        }

    default:
        unreachable();
    }
}

static struct MirValue *codegen_compound_assign(struct codegen *ctx, struct CompoundAssignExpr *expr)
{
    struct QualType *LT = type_canonical(ctx->ast, expr->LHS->type);
    struct QualType *RT = type_canonical(ctx->ast, expr->RHS->type);
    struct QualType *result_ty = type_canonical(ctx->ast, expr->ComputeResultTy);

    struct MirValue *RHS = codegen_expr(ctx, expr->RHS);
    struct MirValue *addr = codegen_lvalue(ctx, expr->LHS);

    struct MirValue *LHS = codegen_load(ctx, LT->base, addr);
    LHS = codegen_cast(ctx, LHS, LT->base, expr->ComputeLHSTy->base);

    if (IsPointerType(result_ty->base)) {
        assert(expr->opcode == BE_AddAssign || expr->opcode == BE_SubAssign);

        if (expr->opcode == BE_SubAssign) {
            RHS = mir_emit_ineg(&ctx->builder, RHS, false);
        }

        auto ptr_ty = type_container_of(result_ty, struct PointerType);
        struct MirValue *offset = codegen_int_cast(ctx, RHS, RT->base, GetIntPtrType(ctx->ast)->base);
        struct MirValue *value =
            codegen_gep(ctx, ptr_ty, LHS, offset, !IsSignedIntegerOrEnumerationType(ctx->ast, RT->base));

        struct MirValue *stored = codegen_cast(ctx, value, expr->ComputeLHSTy->base, LT->base);
        codegen_store(ctx, LT->base, addr, stored);
        return stored;
    }

    struct MirValue *result;
    LHS = codegen_cast(ctx, LHS, expr->ComputeLHSTy->base, result_ty->base);

    switch (expr->opcode) {
    case BE_MulAssign:
        RHS = codegen_cast(ctx, RHS, RT->base, result_ty->base);

        if (IsFloatingType(result_ty->base)) {
            result = mir_emit_fmul(&ctx->builder, LHS, RHS);
        } else {
            result = mir_emit_imul(&ctx->builder, LHS, RHS, IsSignedInteger(result_ty->base));
        }
        break;

    case BE_DivAssign:
        RHS = codegen_cast(ctx, RHS, RT->base, result_ty->base);

        if (IsFloatingType(result_ty->base)) {
            result = mir_emit_fdiv(&ctx->builder, LHS, RHS);
        } else if (IsSignedInteger(result_ty->base)) {
            result = mir_emit_sdiv(&ctx->builder, LHS, RHS, false);
        } else {
            result = mir_emit_udiv(&ctx->builder, LHS, RHS, false);
        }
        break;

    case BE_RemAssign:
        RHS = codegen_cast(ctx, RHS, RT->base, result_ty->base);

        if (IsSignedInteger(result_ty->base)) {
            result = mir_emit_srem(&ctx->builder, LHS, RHS);
        } else {
            result = mir_emit_urem(&ctx->builder, LHS, RHS);
        }
        break;

    case BE_AddAssign:
        RHS = codegen_cast(ctx, RHS, RT->base, result_ty->base);

        if (IsFloatingType(result_ty->base)) {
            result = mir_emit_fadd(&ctx->builder, LHS, RHS);
        } else {
            result = mir_emit_iadd(&ctx->builder, LHS, RHS, IsSignedInteger(result_ty->base));
        }
        break;

    case BE_SubAssign:
        RHS = codegen_cast(ctx, RHS, RT->base, result_ty->base);

        if (IsFloatingType(result_ty->base)) {
            result = mir_emit_fsub(&ctx->builder, LHS, RHS);
        } else {
            result = mir_emit_isub(&ctx->builder, LHS, RHS, IsSignedInteger(result_ty->base));
        }
        break;

    case BE_ShlAssign:
        RHS = codegen_shift_cast(ctx, RHS, RT->base, result_ty->base);
        result = mir_emit_ishl(&ctx->builder, LHS, RHS, false);
        break;

    case BE_ShrAssign:
        RHS = codegen_shift_cast(ctx, RHS, RT->base, result_ty->base);
        if (IsSignedInteger(result_ty->base)) {
            result = mir_emit_sshr(&ctx->builder, LHS, RHS, false);
        } else {
            result = mir_emit_ushr(&ctx->builder, LHS, RHS, false);
        }
        break;

    case BE_AndAssign:
        RHS = codegen_cast(ctx, RHS, RT->base, result_ty->base);
        result = mir_emit_band(&ctx->builder, LHS, RHS);
        break;

    case BE_XorAssign:
        RHS = codegen_cast(ctx, RHS, RT->base, result_ty->base);
        result = mir_emit_bxor(&ctx->builder, LHS, RHS);
        break;

    case BE_OrAssign:
        RHS = codegen_cast(ctx, RHS, RT->base, result_ty->base);
        result = mir_emit_bor(&ctx->builder, LHS, RHS, false);
        break;

    default:
        unreachable();
    }

    result = codegen_cast(ctx, result, result_ty->base, LT->base);
    codegen_store(ctx, LT->base, addr, result);

    return result;
}

static struct MirValue *codegen_stmt_expr(struct codegen *ctx, struct StmtExpr *expr)
{
    struct list_head *stmts = &expr->Sub->stmts;

    struct Stmt *it;
    list_for_each_entry (it, stmts, node) {
        if (list_is_last(&it->node, stmts) && (it->kind == ExprStmt)) {
            auto stmt = container_of(it, struct ExprStmt, stmt);
            return codegen_expr(ctx, stmt->expr);
        }

        codegen_stmt(ctx, it);
    }

    return nullptr;
}

static bool codegen_builtin_name(struct CallExpr *expr, struct sv *name)
{
    struct Expr *callee = expr->callee;
    if (callee->kind != DeclRefExpr)
        return false;

    auto deref = container_of(callee, struct DeclRefExpr, expr);
    if (deref->decl->kind != FunctionDecl)
        return false;

    *name = deref->decl->symbol;
    return true;
}

static bool codegen_builtin_chk(struct codegen *ctx, struct Expr *len, struct Expr *size)
{
    struct APValue *len_v = EvalExpr(ctx->ast, len);
    if (!IsAPInt(len_v))
        return false;

    struct APValue *size_v = EvalExpr(ctx->ast, size);
    if (!IsAPInt(size_v))
        return false;

    auto len_i = container_of(len_v, struct APInt, base);
    auto size_i = container_of(size_v, struct APInt, base);

    u64 len_num = mps_u64(len_i->value);
    u64 size_num = mps_u64(size_i->value);
    return size_num == u64(-1) || len_num <= size_num;
}

static bool codegen_builtin_memcpy_chk(struct codegen *ctx, struct CallExpr *expr, struct MirValue **result)
{
    auto dst = list_first_entry(&expr->args, struct Expr, node);
    auto src = list_next_entry(dst, node);
    auto len = list_next_entry(src, node);
    auto os = list_next_entry(len, node);

    if (!codegen_builtin_chk(ctx, len, os))
        return false;

    *result = codegen_expr(ctx, dst);
    struct MirValue *src_v = codegen_expr(ctx, src);
    struct MirValue *size = codegen_expr(ctx, len);
    size = codegen_cast(ctx, size, len->type->base, GetSizeType(ctx->ast)->base);

    mir_emit_memcpy(&ctx->builder, *result, src_v, size, 1);
    return true;
}

static bool codegen_builtin_memset_chk(struct codegen *ctx, struct CallExpr *expr, struct MirValue **result)
{
    auto dest = list_first_entry(&expr->args, struct Expr, node);
    auto value = list_next_entry(dest, node);
    auto len = list_next_entry(value, node);
    auto os = list_next_entry(len, node);

    if (!codegen_builtin_chk(ctx, len, os))
        return false;

    *result = codegen_expr(ctx, dest);
    struct MirValue *byte = codegen_expr(ctx, value);
    byte = codegen_cast(ctx, byte, value->type->base, GetUCharType(ctx->ast)->base);
    struct MirValue *size = codegen_expr(ctx, len);
    size = codegen_cast(ctx, size, len->type->base, GetSizeType(ctx->ast)->base);

    mir_emit_memset(&ctx->builder, *result, byte, size, 1);
    return true;
}

static struct MirValue *codegen_builtin_count_zero(struct codegen *ctx, struct CallExpr *expr, bool clz)
{
    auto arg = list_first_entry(&expr->args, struct Expr, node);
    struct APValue *val = EvalExpr(ctx->ast, arg);

    if (IsAPInt(val)) {
        struct mps ival = container_of(val, struct APInt, base)->value;
        int count = clz ? mpi_clz(ival.base) : mpi_ctz(ival.base);
        return codegen_iconst(ctx, expr->type->base, mpi(count));
    }

    struct MirValue *value = codegen_expr(ctx, arg);
    struct MirValue *count = clz ? mir_emit_ctlz(&ctx->builder, value) : mir_emit_cttz(&ctx->builder, value);
    return codegen_cast(ctx, count, arg->type->base, expr->type->base);
}

static bool codegen_builtin_expr(struct codegen *ctx, struct CallExpr *expr, struct MirValue **result)
{
    struct sv name;
    if (!codegen_builtin_name(expr, &name))
        return false;

    if (!sv_strcmp(name, sv("__builtin_c23_va_start"))) {
        auto ap = list_first_entry(&expr->args, struct Expr, node);
        struct MirValue *ptr_ap = codegen_lvalue(ctx, ap);
        mir_emit_va_start(&ctx->builder, ptr_ap);
        *result = nullptr;
        return true;
    }

    if (!sv_strcmp(name, sv("__builtin_unreachable"))) {
        mir_emit_unreachable(&ctx->builder);
        *result = nullptr;
        return true;
    }

    if (!sv_strcmp(name, sv("__builtin_va_copy"))) {
        auto dst = list_first_entry(&expr->args, struct Expr, node);
        auto src = list_next_entry(dst, node);

        struct MirValue *dst_v = codegen_lvalue(ctx, dst);
        struct MirValue *src_v = codegen_lvalue(ctx, src);
        mir_emit_va_copy(&ctx->builder, dst_v, src_v);
        *result = nullptr;
        return true;
    }

    if (!sv_strcmp(name, sv("__builtin_va_end"))) {
        auto ap = list_first_entry(&expr->args, struct Expr, node);
        struct MirValue *ptr_ap = codegen_lvalue(ctx, ap);
        mir_emit_va_end(&ctx->builder, ptr_ap);
        *result = nullptr;
        return true;
    }

    if (!sv_strcmp(name, sv("__builtin_clz")) || !sv_strcmp(name, sv("__builtin_clzl")) ||
        !sv_strcmp(name, sv("__builtin_clzll")) || !sv_strcmp(name, sv("__builtin_clzs"))) {
        *result = codegen_builtin_count_zero(ctx, expr, true);
        return true;
    }

    if (!sv_strcmp(name, sv("__builtin_ctz")) || !sv_strcmp(name, sv("__builtin_ctzl")) ||
        !sv_strcmp(name, sv("__builtin_ctzll")) || !sv_strcmp(name, sv("__builtin_ctzs"))) {
        *result = codegen_builtin_count_zero(ctx, expr, false);
        return true;
    }

    if (!sv_strcmp(name, sv("__builtin_object_size"))) {
        auto ptr = list_first_entry(&expr->args, struct Expr, node);
        auto type = list_next_entry(ptr, node);

        struct APInt *ival = EvalIntegerExpr(ctx->ast, type);
        assert(mps_u64(ival->value) <= 3);

        if (mps_u64(ival->value) == 3) {
            *result = mir_value_iconst(ctx->module, mir_type_i64(), mpi(0));
            return true;
        }

        size_t size = expr_object_size(ctx->ast, ptr);
        if (size > 0) {
            *result = mir_value_iconst(ctx->module, mir_type_i64(), mpi(size));
            return true;
        }

        struct MirValue *addr = codegen_expr(ctx, ptr);
        *result = mir_emit_object_size(&ctx->builder, addr, mps_u64(ival->value) & 2, true, false);
        return true;
    }

    if (!sv_strcmp(name, sv("__builtin___memcpy_chk")))
        return codegen_builtin_memcpy_chk(ctx, expr, result);

    if (!sv_strcmp(name, sv("__builtin___memset_chk")))
        return codegen_builtin_memset_chk(ctx, expr, result);

    return false;
}

static struct MirValue *codegen_constexpr_as(struct codegen *ctx, struct APValue *base, struct QualType *type);

struct MirValue *codegen_expr(struct codegen *ctx, struct Expr *expr)
{
    struct Expr *base = expr_unsugar(expr);
    switch (base->kind) {
    case ConstantExpr: {
        auto expr = container_of(base, struct ConstantExpr, expr);
        return codegen_constexpr_as(ctx, expr->value, expr->type);
    }

    case StmtExpr: {
        auto expr = container_of(base, struct StmtExpr, expr);
        struct QualType *canon = type_canonical(ctx->ast, expr->type);
        if (IsVoidType(canon->base)) {
            codegen_stmt_expr(ctx, expr);
            return nullptr;
        }

        struct MirValue *result = codegen_stmt_expr(ctx, expr);
        if (IsAggregateType(expr->type->base))
            return result;

        struct MirValue *alloca = codegen_alloca(ctx, expr->type->base);
        codegen_store(ctx, expr->type->base, alloca, result);
        return codegen_load(ctx, expr->type->base, alloca);
    }

    case CompoundLiteralExpr: {
        struct MirValue *addr = codegen_lvalue(ctx, base);
        return codegen_load(ctx, base->type->base, addr);
    }

    case ImplicitValueInitExpr:
        return codegen_zero(ctx, base->type->base);

    case InitListExpr: {
        auto expr = container_of(base, struct InitListExpr, expr);
        if (list_is_singular(&expr->inits)) {
            auto init = list_first_entry(&expr->inits, struct Expr, node);
            return codegen_expr(ctx, init);
        }

        assert(list_empty(&expr->inits));
        return codegen_zero(ctx, base->type->base);
    }

    case OffsetOfExpr: {
        auto expr = container_of(base, struct OffsetOfExpr, expr);
        return codegen_offsetof_expr(ctx, expr);
    }

    case UnaryExprOrTypeTraitExpr: {
        auto expr = container_of(base, struct UnaryExprOrTypeTraitExpr, expr);
        struct QualType *type = expr->SubType ? expr->SubType : expr->SubExpr->type;
        size_t value = expr->is_sizeof ? type_sizeof(ctx->ast, type->base) : type_alignof(ctx->ast, type->base);
        return codegen_iconst(ctx, expr->type->base, mpi(value));
    }

    case CStyleCastExpr:
    case ImplicitCastExpr: {
        auto expr = container_of(base, struct CastExpr, expr);
        struct QualType *canon = type_canonical(ctx->ast, expr->type);
        if (IsVoidType(canon->base)) {
            codegen_expr(ctx, expr->Sub);
            return nullptr;
        }

        struct MirValue *value = codegen_expr(ctx, expr->Sub);
        if (IsAggregateType(canon->base))
            return value;

        return codegen_cast(ctx, value, expr->Sub->type->base, expr->type->base);
    }

    case GenericSelectionExpr: {
        auto expr = container_of(base, struct GenericExpr, expr);
        return codegen_expr(ctx, expr->selected);
    }

    case BoolLiteralExpr: {
        auto expr = container_of(base, struct BoolLiteral, expr);
        return codegen_iconst(ctx, expr->type->base, mpi(expr->val));
    }

    case CharacterLiteral: {
        auto expr = container_of(base, struct CharacterLiteral, expr);
        return codegen_iconst(ctx, expr->type->base, mpi(expr->val));
    }

    case FloatingLiteral: {
        auto expr = container_of(base, struct FloatingLiteral, expr);
        return codegen_fconst(ctx, expr->type->base, expr->val);
    }

    case NullptrLiteralExpr:
        return mir_value_zero(ctx->module, mir_type_ptr());

    case CompoundAssignExpr: {
        auto expr = container_of(base, struct CompoundAssignExpr, expr);
        return codegen_compound_assign(ctx, expr);
    }

    case MemberExpr: {
        auto expr = container_of(base, struct MemberExpr, expr);
        struct MirValue *addr = codegen_lvalue(ctx, base);
        return codegen_load(ctx, expr->type->base, addr);
    }

    case StringLiteral:
    case PredefinedExpr:
        return codegen_lvalue(ctx, base);

    case IntegerLiteral: {
        auto expr = container_of(base, struct IntegerLiteral, expr);
        return codegen_iconst(ctx, expr->type->base, expr->val.base);
    }

    case ConditionalExpr: {
        auto expr = container_of(base, struct ConditionalExpr, expr);

        struct APValue *LHS = EvalExpr(ctx->ast, expr->LHS);
        struct APValue *RHS = EvalExpr(ctx->ast, expr->RHS);

        if (!IsAPInvalid(LHS) && !IsAPInvalid(RHS)) {
            struct MirValue *cond = codegen_expr_to_bool(ctx, expr->Cond);
            (void)mir_emit_uextend(&ctx->builder, cond, mir_type_i64());

            struct MirValue *lhs = codegen_expr(ctx, expr->LHS);
            struct MirValue *rhs = codegen_expr(ctx, expr->RHS);
            return mir_emit_select(&ctx->builder, cond, lhs, rhs);
        }

        struct MirBlock *bb_then = codegen_block_new(ctx);
        struct MirBlock *bb_else = codegen_block_new(ctx);

        struct QualType *canon = type_canonical(ctx->ast, expr->type);
        bool is_void = IsVoidType(canon->base);

        struct MirType *phi_ty;
        if (IsArrayType(canon->base) || IsRecordType(canon->base)) {
            phi_ty = mir_type_ptr();
        } else {
            phi_ty = codegen_type(ctx, canon->base);
        }

        struct MirBlock *bb_next = mir_block_new(&ctx->builder, !is_void ? &phi_ty : nullptr, !is_void ? 1 : 0);
        struct MirValue *result = !is_void ? codegen_block_param(bb_next) : nullptr;
        codegen_branch_expr(ctx, expr->Cond, bb_then, bb_else, nullptr, nullptr);

        codegen_block(ctx, bb_then);
        struct MirValue *lhs = codegen_expr(ctx, expr->LHS);
        codegen_branch_with(ctx, bb_next, !is_void ? &lhs : nullptr);

        codegen_block(ctx, bb_else);
        struct MirValue *rhs = codegen_expr(ctx, expr->RHS);
        codegen_branch_with(ctx, bb_next, !is_void ? &rhs : nullptr);

        codegen_block(ctx, bb_next);
        return result;
    }

    case BinaryConditionalExpr: {
        auto expr = container_of(base, struct ConditionalExpr, expr);

        struct APValue *LHS = EvalExpr(ctx->ast, expr->LHS);
        if (!IsAPInvalid(LHS)) {
            if (!IsAPZero(LHS))
                return codegen_expr(ctx, expr->LHS);
            else
                return codegen_expr(ctx, expr->RHS);
        }

        struct MirValue *cond = codegen_expr(ctx, expr->Cond);
        struct MirValue *cast = codegen_cast_to_bool(ctx, cond, expr->Cond->type->base);

        struct MirBlock *bb_then = codegen_block_new(ctx);
        struct MirBlock *bb_else = codegen_block_new(ctx);

        struct QualType *canon = type_canonical(ctx->ast, expr->type);
        bool is_void = IsVoidType(canon->base);

        struct MirType *phi_ty;
        if (IsArrayType(canon->base) || IsRecordType(canon->base)) {
            phi_ty = mir_type_ptr();
        } else {
            phi_ty = codegen_type(ctx, canon->base);
        }

        struct MirBlock *bb_next = mir_block_new(&ctx->builder, !is_void ? &phi_ty : nullptr, !is_void ? 1 : 0);
        struct MirValue *result = !is_void ? codegen_block_param(bb_next) : nullptr;
        mir_emit_brif(&ctx->builder, cast, bb_then, bb_else, nullptr, nullptr);

        codegen_block(ctx, bb_then);
        struct MirValue *lhs = codegen_cast(ctx, cond, expr->Cond->type->base, expr->type->base);
        codegen_branch_with(ctx, bb_next, !is_void ? &lhs : nullptr);

        codegen_block(ctx, bb_else);
        struct MirValue *rhs = codegen_expr(ctx, expr->RHS);
        codegen_branch_with(ctx, bb_next, !is_void ? &rhs : nullptr);

        codegen_block(ctx, bb_next);
        return result;
    }

    case DeclRefExpr: {
        auto expr = container_of(base, struct DeclRefExpr, expr);

        struct ValueDecl *decl = expr->decl;
        if (decl->kind == VarDecl) {
            auto var = container_of(decl, struct VarDecl, vdecl);
            if (var->is_constexpr)
                return codegen_constexpr_as(ctx, var->value, var->type);

            return codegen_load(ctx, decl->type->base, codegen_decl_addr(ctx, decl));
        }

        if (decl->kind == ParmVarDecl)
            return codegen_load(ctx, decl->type->base, codegen_decl_addr(ctx, decl));

        if (decl->kind == FunctionDecl)
            return codegen_decl_addr(ctx, decl);

        if (decl->kind == EnumConstantDecl) {
            auto enum_const = container_of(decl, struct EnumConstantDecl, decl);
            struct APInt *ival = enum_const->value;
            return codegen_iconst(ctx, enum_const->type->base, ival->value.base);
        }

        unreachable();
    }

    case ArraySubscriptExpr: {
        struct MirValue *addr = codegen_lvalue(ctx, base);
        return codegen_load(ctx, base->type->base, addr);
    }

    case UnaryExpr: {
        auto expr = container_of(base, struct UnaryExpr, expr);
        return codegen_unary(ctx, expr);
    }

    case VaArgExpr: {
        auto expr = container_of(base, struct VaArgExpr, expr);
        struct MirValue *ptr = codegen_lvalue(ctx, expr->ap);
        struct MirType *type = codegen_memory_type(ctx, expr->type->base);
        return mir_emit_va_arg(&ctx->builder, ptr, type);
    }

    case BinaryExpr: {
        auto expr = container_of(base, struct BinaryExpr, expr);
        return codegen_binary(ctx, expr);
    }

    case CallExpr: {
        auto expr = container_of(base, struct CallExpr, expr);

        struct MirValue *result;
        if (codegen_builtin_expr(ctx, expr, &result))
            return result;

        return codegen_call(ctx, expr);
    }

    default:
        unreachable();
    }
}

static struct MirValue *codegen_constexpr_as(struct codegen *ctx, struct APValue *base, struct QualType *type)
{
    switch (base->kind) {
    case APV_Invalid:
        unreachable();

    case APV_Int: {
        auto value = container_of(base, struct APInt, base);

        if (!mps_sign(value->value))
            return codegen_zero(ctx, type->base);

        struct mps ival = value->value;
        return codegen_iconst(ctx, type->base, ival.base);
    }

    case APV_Float: {
        auto value = container_of(base, struct APFloat, base);
        return codegen_fconst(ctx, type->base, value->val);
    }

    case APV_String: {
        auto value = container_of(base, struct APString, base);
        return codegen_string_literal(ctx, value->val);
    }

    case APV_Array: {
        auto value = container_of(base, struct APArray, base);

        size_t num_elem = list_count_nodes(&value->elems);
        struct QualType *elem = GetElementType(ctx->ast, type);

        struct QualType *canon = type_canonical(ctx->ast, type);
        if (IsConstantArrayType(canon->base)) {
            auto arr_ty = type_container_of(canon, struct ConstantArrayType);
            num_elem = arr_ty->size;
        }

        size_t i = 0;
        struct MirValue **elems = arena_bump(&ctx->arena, num_elem * sizeof(struct MirValue *));

        struct APValue *it;
        list_for_each_entry (it, &value->elems, node) {
            elems[i++] = codegen_constexpr_as(ctx, it, elem);
        }

        while (i < num_elem) {
            elems[i++] = codegen_zero(ctx, elem->base);
        }

        struct MirArrayType *array_ty = mir_type_array(ctx->module, codegen_type(ctx, elem->base), num_elem);
        struct MirValue *new = mir_value_array(ctx->module, array_ty, elems);

        if (IsPointerType(canon->base)) {
            static int num_array;
            const char *sym = fcc_aprintf(&ctx->arena, ".const.arr.%d", num_array++);

            struct MirGlobal *global =
                mir_module_global(ctx->module, sym, new->type, new, IR_LINKAGE_LOCAL, true, false);
            return mir_value_global(ctx->module, global);
        }

        return new;
    }

    case APV_Union: {
        auto value = container_of(base, struct APUnion, base);
        struct QualType *canon = type_canonical(ctx->ast, type);

        assert(IsRecordType(canon->base));
        auto record_ty = type_container_of(canon, struct RecordType);

        struct RecordDecl *record = type_record_decl(record_ty);
        assert(record->is_union);

        struct FieldDecl *field = value->field;
        if (!field)
            return codegen_zero(ctx, canon->base);

        struct MirValue *field_value = codegen_constexpr_as(ctx, value->value, field->type);
        if (field == codegen_union_field(ctx, record)) {
            struct MirType *mir_type = codegen_type(ctx, canon->base);
            auto struct_ty = container_of(mir_type, struct MirStructType, type);
            return mir_value_struct(ctx->module, struct_ty, &field_value);
        }

        return codegen_union(ctx, record_ty, field, field_value);
    }

    case APV_Struct: {
        auto value = container_of(base, struct APStruct, base);
        struct QualType *canon = type_canonical(ctx->ast, type);

        auto record_ty = type_container_of(canon, struct RecordType);
        struct RecordDecl *record = type_record_decl(record_ty);

        size_t i = 0;
        struct MirValue **fields = arena_bump(&ctx->arena, record->num_fields * sizeof(struct MirValue *));

        struct ValueDecl *it = nullptr;
        auto field = list_first_entry(&value->fields, struct APValue, node);

        while ((it = record_next(it, record))) {
            if (it->kind == FieldDecl) {
                auto decl = container_of(it, struct FieldDecl, vdecl);
                fields[i++] = codegen_constexpr_as(ctx, field, decl->type);
                field = list_next_entry(field, node);
            }
        }

        struct MirType *mir_type = codegen_type(ctx, type->base);
        auto struct_ty = container_of(mir_type, struct MirStructType, type);

        return mir_value_struct(ctx->module, struct_ty, fields);
    }

    case APV_LValue: {
        auto value = container_of(base, struct APLValue, base);
        return codegen_decl_addr(ctx, value->symbol);
    }
    }
}

struct MirValue *codegen_constexpr(struct codegen *ctx, struct Expr *expr)
{
    struct APValue *val = EvalExpr(ctx->ast, expr);
    return codegen_constexpr_as(ctx, val, expr->type);
}

struct MirValue *codegen_expr_to_bool(struct codegen *ctx, struct Expr *expr)
{
    struct MirValue *value = codegen_expr(ctx, expr);
    return codegen_cast_to_bool(ctx, value, expr->type->base);
}
