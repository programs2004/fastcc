#include "codegen_expr.h"
#include "codegen_decl.h"
#include "codegen_type.h"

#include <assert.h>

static inline struct mpi mpi_iconst64(u64 num)
{
    return mpi_new(0, num, 64);
}

static inline struct ir_value *codegen_nullptr(struct codegen *ctx)
{
    struct ir_value *ivalue = ir_iconst(ctx->builder, ir_type_i64(ctx->module), mpi_iconst64(0));
    return ir_int_to_ptr(ctx->builder, ivalue);
}

static inline struct ir_value *codegen_mps(struct codegen *ctx, struct QualType *type, struct mps value)
{
    return ir_iconst(ctx->builder, codegen_type(ctx, type), value.base);
}

static inline struct ir_value *codegen_iconst(struct codegen *ctx, struct QualType *type, u64 value)
{
    return ir_iconst(ctx->builder, codegen_type(ctx, type), mpi_iconst64(value));
}

static inline struct ir_value *codegen_fconst(struct codegen *ctx, struct QualType *type, f64 num)
{
    return ir_fconst(ctx->builder, codegen_type(ctx, type), num);
}

static inline struct ir_value *codegen_gep(struct codegen *ctx, struct QualType *type, struct ir_value *ptr,
                                           struct ir_value *idx, bool nuw)
{
    return ir_gep(ctx->builder, codegen_memory_type(ctx, type), ptr, idx, nuw);
}

static inline struct ir_value *codegen_pointer_gep(struct codegen *ctx, struct PointerType *ptr_ty,
                                                   struct ir_value *ptr, struct ir_value *idx, bool nuw)
{
    return codegen_gep(ctx, ptr_ty->pointee, ptr, idx, nuw);
}

static inline struct ir_value *codegen_array_gep(struct codegen *ctx, struct IncompleteArrayType *array_ty,
                                                 struct ir_value *ptr, struct ir_value *idx, bool nuw)
{
    struct QualType *type = CreateQualType(ctx->ast, &array_ty->type, false, false, false);
    return ir_array_gep(ctx->builder, codegen_memory_type(ctx, type), codegen_memory_type(ctx, array_ty->elem), ptr,
                        idx, nuw);
}

static inline struct ir_value *codegen_struct_gep(struct codegen *ctx, struct RecordType *record_ty,
                                                  struct FieldDecl *field, struct ir_value *ptr)
{
    size_t offset = record_offset(ctx->ast, record_ty->decl, field);
    struct QualType *type = CreateQualType(ctx->ast, &record_ty->type, false, false, false);
    return ir_struct_gep(ctx->builder, codegen_memory_type(ctx, type), ptr, field->idx_field, offset, true);
}

static inline void codegen_zero_init(struct codegen *ctx, struct QualType *type, struct ir_value *dst)
{
    size_t size = type_sizeof(ctx->ast, type);
    ir_memset(ctx->builder, dst, 0, size, type_alignof(ctx->ast, type));
}

struct ir_value *codegen_zero(struct codegen *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx->ast, type);
    if (IsIntegerType(canon))
        return codegen_iconst(ctx, canon, 0);

    if (IsFloatingType(canon))
        return codegen_fconst(ctx, canon, 0);

    struct ir_value *alloca = codegen_alloca(ctx, canon);
    codegen_zero_init(ctx, type, alloca);

    return alloca;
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
        size_t size = type_sizeof(ctx->ast, field->type);
        size_t align = decl_alignof(ctx->ast, it);
        size_t size_aligned = aligned(size, align);

        if (!found || size_aligned > field_size) {
            found = field;
            field_size = size_aligned;
        }
    }

    return found;
}

static struct ir_const *codegen_union(struct codegen *ctx, struct RecordType *union_ty, struct FieldDecl *field,
                                      struct ir_const *value)
{
    size_t union_size = type_sizeof(ctx->ast, CreateRecordType(ctx->ast, union_ty->decl));
    size_t field_size = type_sizeof(ctx->ast, field->type);

    struct ir_const *values[2] = {value, nullptr};
    size_t num_fields = union_size > field_size ? 2 : 1;

    if (num_fields > 1) {
        size_t pad = union_size - field_size;
        struct ir_type *ty_i8 = ir_type_i8(ctx->module);
        struct ir_const **elems = arena_bump(&ctx->arena, pad * sizeof(*elems));

        for (size_t i = 0; i < pad; i++) {
            elems[i] = ir_module_iconst(ctx->module, ty_i8, mpi_iconst64(0));
        }

        struct ir_type *arr_ty = ir_type_array(ctx->module, pad, ir_type_i8(ctx->module));
        values[1] = ir_module_array(ctx->module, arr_ty, pad, elems);
    }

    struct ir_type *struct_ty = codegen_union_type(ctx, union_ty, field, nullptr);
    return ir_module_struct(ctx->module, struct_ty, num_fields, values);
}

struct ir_const *codegen_global_zero(struct codegen *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx->ast, type);
    if (IsIntegerType(canon)) {
        struct ir_type *type = codegen_memory_type(ctx, canon);
        return ir_module_iconst(ctx->module, type, mpi_iconst64(0));
    }

    if (IsFloatingType(canon))
        return ir_module_fconst(ctx->module, codegen_type(ctx, canon), 0);

    if (IsPointerType(canon) || IsNullptrType(canon))
        return ir_module_pconst(ctx->module, 0);

    if (IsConstantArrayType(canon)) {
        auto arr_ty = type_container_of(canon, struct ConstantArrayType);

        size_t num_elem = arr_ty->size;
        struct ir_const **elems = arena_bump(&ctx->arena, num_elem * sizeof(*elems));

        for (size_t i = 0; i < num_elem; i++) {
            elems[i] = codegen_global_zero(ctx, arr_ty->elem);
        }

        struct ir_type *type = codegen_memory_type(ctx, canon);
        return ir_module_array(ctx->module, type, num_elem, elems);
    }

    if (IsRecordType(canon)) {
        auto record_ty = type_container_of(canon, struct RecordType);
        struct Redecl *redecl = redecl_definition(&record_ty->decl->redecl);

        auto record = container_of(redecl, struct RecordDecl, redecl);
        if (record->is_union) {
            struct FieldDecl *field = codegen_union_field(ctx, record);
            struct ir_const *field_v = codegen_global_zero(ctx, field->type);
            return codegen_union(ctx, record_ty, field, field_v);
        }

        size_t num_fields = record->num_fields;
        struct ir_const **fields = arena_bump(&ctx->arena, num_fields * sizeof(*fields));

        size_t idx = 0;
        struct ValueDecl *it = nullptr;

        while ((it = record_next(it, record))) {
            if (it->kind != FieldDecl)
                continue;

            auto field = container_of(it, struct FieldDecl, vdecl);
            fields[idx++] = codegen_global_zero(ctx, field->type);
        }

        struct ir_type *type = codegen_memory_type(ctx, canon);
        return ir_module_struct(ctx->module, type, idx, fields);
    }

    unreachable();
}

static struct ir_value *codegen_member_path(struct codegen *ctx, struct ir_value *ptr, struct RecordType *record_ty,
                                            struct FieldDecl **paths, size_t num_paths)
{
    for (size_t i = 0; i < num_paths; i++) {
        struct FieldDecl *path = paths[i];
        struct RecordDecl *record = record_ty->decl;

        if (!record->is_union) {
            ptr = codegen_struct_gep(ctx, record_ty, path, ptr);
        }

        if (i + 1 == num_paths)
            return ptr;

        assert(IsRecordType(path->type));
        record_ty = type_container_of(path->type, struct RecordType);
    }

    return ptr;
}

static struct ir_value *codegen_member(struct codegen *ctx, struct ir_value *ptr, struct RecordType *record_ty,
                                       struct Decl *decl)
{
    if (decl->kind == FieldDecl) {
        auto field = container_of(decl, struct FieldDecl, decl);
        return codegen_member_path(ctx, ptr, record_ty, &field, 1);
    } else {
        assert(decl->kind == IndirectFieldDecl);
        auto field = container_of(decl, struct IndirectFieldDecl, decl);
        return codegen_member_path(ctx, ptr, record_ty, field->paths, field->num_paths);
    }
}

static inline bool init_needs_zero(struct InitListExpr *init)
{
    if (list_empty(&init->inits))
        return true;

    if (IsConstantArrayType(init->type)) {
        auto arr_ty = type_container_of(init->type, struct ConstantArrayType);
        return list_count_nodes(&init->inits) < arr_ty->size;
    }

    struct Expr *it;
    list_for_each_entry (it, &init->inits, node) {
        if (it->kind == ImplicitValueInitExpr)
            return true;
    }

    return false;
}

static void codegen_init_expr(struct codegen *ctx, struct QualType *type, struct InitListExpr *init,
                              struct ir_value *dst)
{
    struct QualType *canon = type_canonical(ctx->ast, type);

    if (init_needs_zero(init))
        codegen_zero_init(ctx, canon, dst);

    if (IsRecordType(canon)) {
        auto record_ty = type_container_of(canon, struct RecordType);

        struct Redecl *redecl = redecl_definition(&record_ty->decl->redecl);
        auto record = container_of(redecl, struct RecordDecl, redecl);

        if (record->is_union) {
            if (list_empty(&init->inits))
                return;

            auto expr = list_first_entry(&init->inits, struct Expr, node);
            if (expr->kind != ImplicitValueInitExpr) {
                struct FieldDecl *field = init->field;
                struct ir_value *elem = codegen_member(ctx, dst, record_ty, &field->decl);
                codegen_store_expr(ctx, field->type, expr, elem);
            }
        } else {
            struct Expr *it;
            struct ValueDecl *decl = nullptr;

            list_for_each_entry (it, &init->inits, node) {
                while ((decl = record_next(decl, record))) {
                    if (decl->kind == FieldDecl)
                        break;
                }

                if (!decl)
                    break;

                if (it->kind == ImplicitValueInitExpr)
                    continue;

                auto field = container_of(decl, struct FieldDecl, decl);
                struct ir_value *elem = codegen_member(ctx, dst, record_ty, &field->decl);
                codegen_store_expr(ctx, field->type, it, elem);
            }
        }

        return;
    }

    if (IsArrayType(canon)) {
        auto arr_ty = type_container_of(canon, struct IncompleteArrayType);

        size_t i = 0;
        struct Expr *it;

        list_for_each_entry (it, &init->inits, node) {
            if (it->kind != ImplicitValueInitExpr) {
                struct ir_value *elem = dst;
                if (i > 0) {
                    struct ir_value *idx = codegen_iconst(ctx, GetIntPtrType(ctx->ast), i);
                    elem = codegen_gep(ctx, arr_ty->elem, dst, idx, false);
                }

                codegen_store_expr(ctx, arr_ty->elem, it, elem);
            }

            i++;
        }

        return;
    }

    unreachable();
}

static bool codegen_builtin_expr(struct codegen *ctx, struct CallExpr *expr);

static void codegen_aggregate_expr(struct codegen *ctx, struct QualType *type, struct Expr *base, struct ir_value *dst)
{
    switch (base->kind) {
    case ParenExpr: {
        auto expr = container_of(base, struct ParenExpr, expr);
        codegen_aggregate_expr(ctx, type, expr->Sub, dst);
        return;
    }

    case ConstantExpr: {
        auto expr = container_of(base, struct ConstantExpr, expr);
        codegen_aggregate_expr(ctx, type, expr->Sub, dst);
        return;
    }

    case GenericSelectionExpr: {
        auto expr = container_of(base, struct GenericExpr, expr);
        codegen_aggregate_expr(ctx, type, expr->selected, dst);
        return;
    }

    case CStyleCastExpr:
    case ImplicitCastExpr: {
        auto expr = container_of(base, struct CastExpr, expr);
        codegen_aggregate_expr(ctx, type, expr->Sub, dst);
        return;
    }

    case CompoundLiteralExpr: {
        auto expr = container_of(base, struct CompoundLiteralExpr, expr);
        codegen_aggregate_expr(ctx, type, &expr->init->expr, dst);
        return;
    }

    case ImplicitValueInitExpr:
        codegen_zero_init(ctx, type, dst);
        return;

    case InitListExpr: {
        auto expr = container_of(base, struct InitListExpr, expr);
        codegen_init_expr(ctx, type, expr, dst);
        return;
    }

    case ConditionalExpr: {
        auto expr = container_of(base, struct ConditionalExpr, expr);

        struct ir_block *bb_then = ir_block_new(ctx->builder, 0, nullptr);
        struct ir_block *bb_else = ir_block_new(ctx->builder, 0, nullptr);

        codegen_branch_expr(ctx, expr->Cond, bb_then, bb_else, nullptr, nullptr);
        struct ir_block *bb_next = ir_block_new(ctx->builder, 0, nullptr);

        ir_block_append(ctx->builder, bb_then);
        codegen_aggregate_expr(ctx, type, expr->LHS, dst);
        ir_br(ctx->builder, bb_next, nullptr);

        ir_block_append(ctx->builder, bb_else);
        codegen_aggregate_expr(ctx, type, expr->RHS, dst);
        ir_br(ctx->builder, bb_next, nullptr);

        ir_block_append(ctx->builder, bb_next);
        return;
    }

    case CallExpr: {
        auto expr = container_of(base, struct CallExpr, expr);
        if (codegen_builtin_expr(ctx, expr))
            return;

        codegen_call_aggregate(ctx, expr, dst);
        return;
    }

    case BinaryExpr: {
        auto expr = container_of(base, struct BinaryExpr, expr);
        if (expr->opcode == BE_Comma) {
            codegen_expr(ctx, expr->LHS);
            codegen_aggregate_expr(ctx, type, expr->RHS, dst);
            return;
        }

        break;
    }

    default:
        break;
    }

    struct ir_value *value = codegen_expr(ctx, base);
    codegen_store(ctx, type, dst, value);
}

static struct ir_value *codegen_cast_to_bool(struct codegen *ctx, struct ir_value *value, struct QualType *from)
{
    struct QualType *canon = type_canonical(ctx->ast, from);
    if (IsBoolType(canon))
        return value;

    if (IsPointerType(canon) || IsNullptrType(canon)) {
        struct ir_value *null = codegen_nullptr(ctx);
        return ir_icmp_ne(ctx->builder, value, null);
    }

    if (IsIntegerType(canon)) {
        struct ir_value *zero = codegen_iconst(ctx, canon, 0);
        return ir_icmp_ne(ctx->builder, value, zero);
    }

    assert(IsFloatingType(canon));
    struct ir_value *zero = codegen_fconst(ctx, canon, 0);
    return ir_fcmp_une(ctx->builder, value, zero);
}

static struct ir_value *codegen_int_cast(struct codegen *ctx, struct ir_value *value, struct QualType *from,
                                         struct QualType *to)
{
    size_t src_bits = type_bitsof(ctx->ast, from);
    size_t dst_bits = type_bitsof(ctx->ast, to);

    if (dst_bits == src_bits)
        return value;

    struct ir_type *type = codegen_type(ctx, to);
    if (dst_bits < src_bits)
        return ir_ireduce(ctx->builder, value, type, false);

    return IsSignedIntegerOrEnumerationType(ctx->ast, from) ? ir_sextend(ctx->builder, value, type)
                                                            : ir_uextend(ctx->builder, value, type);
}

static struct ir_value *codegen_cast(struct codegen *ctx, struct ir_value *value, struct QualType *from,
                                     struct QualType *to)
{
    to = type_canonical(ctx->ast, to);
    from = type_canonical(ctx->ast, from);

    if (IsVoidType(to))
        return nullptr;

    if (IsBoolType(to))
        return codegen_cast_to_bool(ctx, value, from);

    if (IsArrayType(from) && IsPointerType(to)) {
        auto array_ty = type_container_of(from, struct IncompleteArrayType);
        struct ir_value *idx = codegen_iconst(ctx, GetIntPtrType(ctx->ast), 0);
        return codegen_array_gep(ctx, array_ty, value, idx, false);
    }

    if (IsFunctionProtoType(from) && IsPointerType(to))
        return value;

    if (IsIntegerType(from) && IsIntegerType(to))
        return codegen_int_cast(ctx, value, from, to);

    struct ir_type *type = codegen_type(ctx, to);
    if (IsFloatingType(from) && IsFloatingType(to)) {
        size_t src_bits = type_bitsof(ctx->ast, from);
        size_t dst_bits = type_bitsof(ctx->ast, to);

        if (dst_bits > src_bits)
            return ir_fpromote(ctx->builder, value, type);

        if (dst_bits < src_bits)
            return ir_fdemote(ctx->builder, value, type);

        return value;
    }

    if (IsIntegerType(from) && IsFloatingType(to)) {
        if (IsUnsignedIntegerOrEnumerationType(ctx->ast, from)) {
            return ir_fcvt_from_uint(ctx->builder, value, type);
        } else {
            return ir_fcvt_from_sint(ctx->builder, value, type);
        }
    }

    if (IsFloatingType(from) && IsIntegerType(to)) {
        if (IsUnsignedIntegerOrEnumerationType(ctx->ast, to)) {
            return ir_fcvt_to_uint(ctx->builder, value, type);
        } else {
            return ir_fcvt_to_sint(ctx->builder, value, type);
        }
    }

    if (IsPointerType(from) && IsIntegerType(to))
        return ir_ptr_to_int(ctx->builder, value, type);

    if (IsIntegerType(from) && IsPointerType(to))
        return ir_int_to_ptr(ctx->builder, value);

    return ir_reinterpret(ctx->builder, value, type);
}

void codegen_store_expr(struct codegen *ctx, struct QualType *type, struct Expr *expr, struct ir_value *dst)
{
    struct QualType *canon = type_canonical(ctx->ast, type);
    if (IsAggregateType(canon)) {
        codegen_aggregate_expr(ctx, type, expr, dst);
        return;
    }

    struct ir_value *value = codegen_expr(ctx, expr);
    codegen_store(ctx, type, dst, value);
}

static struct ir_value *codegen_lvalue(struct codegen *ctx, struct Expr *base)
{
    switch (base->kind) {
    case ParenExpr: {
        auto expr = container_of(base, struct ParenExpr, expr);
        return codegen_lvalue(ctx, expr->Sub);
    }

    case CompoundLiteralExpr: {
        auto expr = container_of(base, struct CompoundLiteralExpr, expr);
        struct InitListExpr *init = expr->init;
        return codegen_lvalue(ctx, &init->expr);
    }

    case InitListExpr: {
        auto expr = container_of(base, struct InitListExpr, expr);
        struct ir_value *alloca = codegen_alloca(ctx, expr->type);
        codegen_init_expr(ctx, expr->type, expr, alloca);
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

        static size_t num_strings;
        const char *sym = fcc_aprintf(&ctx->arena, ".str.%zu", num_strings++);

        struct sv str = expr->val;
        const char *bytes = sv_strdup(&ctx->arena, str);

        struct ir_const *init = ir_module_string(ctx->module, str.size, bytes);
        struct ir_type *arr_ty = ir_type_array(ctx->module, str.size + 1, ir_type_i8(ctx->module));

        struct ir_global *global = ir_module_global(ctx->module, sym, arr_ty, init, IR_LINKAGE_LOCAL, true);
        return ir_global_addr(ctx->builder, global);
    }

    case DeclRefExpr: {
        auto expr = container_of(base, struct DeclRefExpr, expr);
        struct ValueDecl *decl = expr->decl;

        struct ir_value *addr = codegen_get_value(ctx, &decl->decl);
        if (addr)
            return addr;

        if (decl->kind == VarDecl) {
            auto var_decl = container_of(decl, struct VarDecl, vdecl);
            struct ir_global *global = codegen_get_or_create_global(ctx, var_decl);
            return ir_global_addr(ctx->builder, global);
        }

        if (decl->kind == FunctionDecl) {
            auto fn_decl = container_of(decl, struct FunctionDecl, decl);
            struct ir_function *fn = codegen_get_or_create_function(ctx, fn_decl);
            return ir_function_addr(ctx->builder, fn);
        }

        unreachable();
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
        assert(IsRecordType(canon));

        auto record_ty = type_container_of(canon, struct RecordType);
        struct Redecl *redecl = redecl_definition(&record_ty->decl->redecl);

        auto record = container_of(redecl, struct RecordDecl, redecl);
        struct ValueDecl *member = record_lookup(record, expr->member->symbol);

        struct ir_value *addr = codegen_expr(ctx, expr->base);
        return codegen_member(ctx, addr, record_ty, &member->decl);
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

        struct ir_value *addr = codegen_expr(ctx, LHS);
        struct ir_value *idx = codegen_expr(ctx, RHS);
        idx = codegen_int_cast(ctx, idx, RT, GetIntPtrType(ctx->ast));

        bool nuw = !IsSignedIntegerOrEnumerationType(ctx->ast, RT);
        if (IsPointerType(LT)) {
            auto ptr_ty = type_container_of(LT, struct PointerType);
            return codegen_pointer_gep(ctx, ptr_ty, addr, idx, nuw);
        } else {
            assert(IsArrayType(LT));
            auto arr_ty = type_container_of(LT, struct IncompleteArrayType);
            return codegen_array_gep(ctx, arr_ty, addr, idx, nuw);
        }
    }

    default:
        unreachable();
    }
}

static struct ir_value *codegen_offsetof_expr(struct codegen *ctx, struct OffsetOfExpr *expr)
{
    struct ir_value *result = codegen_iconst(ctx, expr->type, 0);

    struct OffsetOfNode *it;
    struct QualType *type = expr->base;

    list_for_each_entry (it, &expr->nodes, node) {
        struct QualType *canon = type_canonical(ctx->ast, type);

        if (it->field) {
            assert(IsRecordType(canon));
            auto record_ty = type_container_of(canon, struct RecordType);
            struct Redecl *redecl = redecl_definition(&record_ty->decl->redecl);

            auto record = container_of(redecl, struct RecordDecl, redecl);
            size_t field_offset = record_offset(ctx->ast, record, it->field);

            result = ir_iadd_imm(ctx->builder, result, field_offset, false);
            type = it->field->type;
            continue;
        }

        if (it->index) {
            assert(IsArrayType(canon));
            auto arr_ty = type_container_of(canon, struct IncompleteArrayType);

            size_t elem_size = type_sizeof(ctx->ast, arr_ty->elem);
            struct ir_value *offset = codegen_expr_as(ctx, it->index, expr->type);

            if (elem_size != 1) {
                offset = ir_imul_imm(ctx->builder, offset, elem_size, false);
            }

            result = ir_iadd(ctx->builder, result, offset, false);
            type = arr_ty->elem;
            continue;
        }

        unreachable();
    }

    return result;
}

static struct ir_value *codegen_logical_to_bool(struct codegen *ctx, struct BinaryExpr *expr)
{
    assert(expr->opcode == BE_LAnd || expr->opcode == BE_LOr);

    struct ir_type *ty_bool = ir_type_i1(ctx->module);
    struct ir_block *bb_next = ir_block_new(ctx->builder, 0, nullptr);
    struct ir_block *bb_cont = ir_block_new(ctx->builder, 1, &ty_bool);

    if (expr->opcode == BE_LOr) {
        struct ir_value *v_true = ir_iconst(ctx->builder, ty_bool, mpi_iconst64(1));
        codegen_branch_expr(ctx, expr->LHS, bb_cont, bb_next, &v_true, nullptr);
    } else {
        struct ir_value *v_false = ir_iconst(ctx->builder, ty_bool, mpi_iconst64(0));
        codegen_branch_expr(ctx, expr->LHS, bb_next, bb_cont, nullptr, &v_false);
    }

    ir_block_append(ctx->builder, bb_next);
    struct ir_value *rhs = codegen_expr_to_bool(ctx, expr->RHS);
    ir_br(ctx->builder, bb_cont, &rhs);

    ir_block_append(ctx->builder, bb_cont);
    return ir_block_param(ctx->builder, bb_cont, 0);
}

static struct ir_value *codegen_compare_to_bool(struct codegen *ctx, struct BinaryExpr *expr)
{
    struct ir_value *LHS = codegen_expr(ctx, expr->LHS);
    struct ir_value *RHS = codegen_expr(ctx, expr->RHS);
    struct QualType *LT = type_canonical(ctx->ast, expr->LHS->type);

    switch (expr->opcode) {
    case BE_EQ:
        if (IsFloatingType(LT))
            return ir_fcmp_eq(ctx->builder, LHS, RHS);
        else
            return ir_icmp_eq(ctx->builder, LHS, RHS);

    case BE_NE:
        if (IsFloatingType(LT))
            return ir_fcmp_une(ctx->builder, LHS, RHS);
        else
            return ir_icmp_ne(ctx->builder, LHS, RHS);

    case BE_GT:
        if (IsFloatingType(LT))
            return ir_fcmp_gt(ctx->builder, LHS, RHS);
        else if (IsSignedIntegerOrEnumerationType(ctx->ast, LT))
            return ir_icmp_sgt(ctx->builder, LHS, RHS);
        else
            return ir_icmp_ugt(ctx->builder, LHS, RHS);

    case BE_GE:
        if (IsFloatingType(LT))
            return ir_fcmp_ge(ctx->builder, LHS, RHS);
        else if (IsSignedIntegerOrEnumerationType(ctx->ast, LT))
            return ir_icmp_sge(ctx->builder, LHS, RHS);
        else
            return ir_icmp_uge(ctx->builder, LHS, RHS);

    case BE_LT:
        if (IsFloatingType(LT))
            return ir_fcmp_lt(ctx->builder, LHS, RHS);
        else if (IsSignedIntegerOrEnumerationType(ctx->ast, LT))
            return ir_icmp_slt(ctx->builder, LHS, RHS);
        else
            return ir_icmp_ult(ctx->builder, LHS, RHS);

    case BE_LE:
        if (IsFloatingType(LT))
            return ir_fcmp_le(ctx->builder, LHS, RHS);
        else if (IsSignedIntegerOrEnumerationType(ctx->ast, LT))
            return ir_icmp_sle(ctx->builder, LHS, RHS);
        else
            return ir_icmp_ule(ctx->builder, LHS, RHS);

    default:
        unreachable();
    }
}

struct ir_value *codegen_expr_to_bool(struct codegen *ctx, struct Expr *expr)
{
    struct Expr *base = expr_unsugar(expr);

    switch (base->kind) {
    case CStyleCastExpr:
    case ImplicitCastExpr: {
        auto expr = container_of(base, struct CastExpr, expr);

        struct QualType *type = type_canonical(ctx->ast, expr->type);
        if (IsBoolType(type))
            return codegen_expr_to_bool(ctx, expr->Sub);

        struct QualType *sub_type = type_canonical(ctx->ast, expr->Sub->type);
        if (IsBoolType(sub_type))
            return codegen_expr_to_bool(ctx, expr->Sub);

        break;
    }

    case UnaryExpr: {
        auto expr = container_of(base, struct UnaryExpr, expr);
        if (expr->opcode == UE_LNot) {
            struct ir_value *value = codegen_expr_to_bool(ctx, expr->Sub);
            return ir_bxor_imm(ctx->builder, value, 1);
        }

        break;
    }

    case BinaryExpr: {
        auto expr = container_of(base, struct BinaryExpr, expr);

        switch (expr->opcode) {
        case BE_Comma:
            codegen_expr(ctx, expr->LHS);
            return codegen_expr_to_bool(ctx, expr->RHS);

        case BE_LAnd:
        case BE_LOr:
            return codegen_logical_to_bool(ctx, expr);

        case BE_EQ:
        case BE_NE:
        case BE_GT:
        case BE_GE:
        case BE_LT:
        case BE_LE:
            return codegen_compare_to_bool(ctx, expr);

        default:
            break;
        }

        break;
    }

    case ConditionalExpr: {
        auto expr = container_of(base, struct ConditionalExpr, expr);

        struct ir_block *bb_then = ir_block_new(ctx->builder, 0, nullptr);
        struct ir_block *bb_else = ir_block_new(ctx->builder, 0, nullptr);
        struct ir_type *ty_bool = ir_type_i1(ctx->module);
        struct ir_block *bb_next = ir_block_new(ctx->builder, 1, &ty_bool);

        codegen_branch_expr(ctx, expr->Cond, bb_then, bb_else, nullptr, nullptr);

        ir_block_append(ctx->builder, bb_then);
        struct ir_value *lhs = codegen_expr_to_bool(ctx, expr->LHS);
        ir_br(ctx->builder, bb_next, &lhs);

        ir_block_append(ctx->builder, bb_else);
        struct ir_value *rhs = codegen_expr_to_bool(ctx, expr->RHS);
        ir_br(ctx->builder, bb_next, &rhs);

        ir_block_append(ctx->builder, bb_next);
        return ir_block_param(ctx->builder, bb_next, 0);
    }

    default:
        break;
    }

    struct ir_value *value = codegen_expr(ctx, base);
    return codegen_cast_to_bool(ctx, value, base->type);
}

struct ir_value *codegen_expr_as(struct codegen *ctx, struct Expr *expr, struct QualType *result_ty)
{
    struct QualType *canon = type_canonical(ctx->ast, result_ty);
    if (IsBoolType(canon))
        return codegen_expr_to_bool(ctx, expr);

    struct ir_value *value = codegen_expr(ctx, expr);
    if (IsArrayType(canon) || IsRecordType(canon))
        return value;

    return codegen_cast(ctx, value, expr->type, result_ty);
}

void codegen_branch_expr(struct codegen *ctx, struct Expr *expr, struct ir_block *bb_true, struct ir_block *bb_false,
                         struct ir_value *true_values[], struct ir_value *false_values[])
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
            struct ir_block *bb_rhs = ir_block_new(ctx->builder, 0, nullptr);
            codegen_branch_expr(ctx, expr->LHS, bb_rhs, bb_false, nullptr, false_values);
            ir_block_append(ctx->builder, bb_rhs);
            codegen_branch_expr(ctx, expr->RHS, bb_true, bb_false, true_values, false_values);
            return;
        }

        case BE_LOr: {
            struct ir_block *bb_rhs = ir_block_new(ctx->builder, 0, nullptr);
            codegen_branch_expr(ctx, expr->LHS, bb_true, bb_rhs, true_values, nullptr);
            ir_block_append(ctx->builder, bb_rhs);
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

        struct ir_block *bb_then = ir_block_new(ctx->builder, 0, nullptr);
        struct ir_block *bb_else = ir_block_new(ctx->builder, 0, nullptr);
        codegen_branch_expr(ctx, expr->Cond, bb_then, bb_else, nullptr, nullptr);

        ir_block_append(ctx->builder, bb_then);
        codegen_branch_expr(ctx, expr->LHS, bb_true, bb_false, true_values, false_values);

        ir_block_append(ctx->builder, bb_else);
        codegen_branch_expr(ctx, expr->RHS, bb_true, bb_false, true_values, false_values);
        return;
    }

    default:
        break;
    }

    struct ir_value *cond = codegen_expr_to_bool(ctx, base);
    ir_brif(ctx->builder, cond, bb_true, bb_false, true_values, false_values);
}

static struct ir_value *codegen_unary(struct codegen *ctx, struct UnaryExpr *expr)
{
    switch (expr->opcode) {
    case UE_Plus:
        return codegen_expr(ctx, expr->Sub);

    case UE_Minus: {
        struct QualType *canon = type_canonical(ctx->ast, expr->type);
        if (IsIntegerType(canon)) {
            struct ir_value *value = codegen_expr(ctx, expr->Sub);
            return ir_ineg(ctx->builder, value, IsSignedIntegerOrEnumerationType(ctx->ast, canon));
        } else {
            struct ir_value *value = codegen_expr(ctx, expr->Sub);
            return ir_fneg(ctx->builder, value);
        }
    }

    case UE_Not: {
        struct ir_value *value = codegen_expr(ctx, expr->Sub);
        return ir_bnot(ctx->builder, value);
    }

    case UE_LNot: {
        struct ir_value *value = codegen_expr_to_bool(ctx, expr->Sub);
        struct ir_value *cmp = ir_bxor_imm(ctx->builder, value, 1);
        return ir_uextend(ctx->builder, cmp, codegen_type(ctx, expr->type));
    }

    case UE_AddrOf:
        return codegen_lvalue(ctx, expr->Sub);

    case UE_Deref: {
        struct QualType *pointee = GetPointeeType(ctx->ast, expr->Sub->type);
        struct ir_value *addr = codegen_expr(ctx, expr->Sub);
        return codegen_load(ctx, pointee, addr);
    }

    case UE_PreInc:
    case UE_PreDec:
    case UE_PostInc:
    case UE_PostDec: {
        bool is_inc = (expr->opcode == UE_PreInc || expr->opcode == UE_PostInc);
        bool is_pre = (expr->opcode == UE_PreInc || expr->opcode == UE_PreDec);

        struct ir_value *addr = codegen_lvalue(ctx, expr->Sub);
        struct QualType *canon = type_canonical(ctx->ast, expr->Sub->type);
        struct ir_value *value = codegen_load(ctx, canon, addr);

        struct ir_value *next;
        if (IsFloatingType(canon)) {
            struct ir_value *step = codegen_fconst(ctx, canon, is_inc ? 1 : -1);
            next = ir_fadd(ctx->builder, value, step);
        } else if (IsIntegerType(canon)) {
            struct ir_value *step = codegen_iconst(ctx, canon, is_inc ? 1 : -1);
            next = ir_iadd(ctx->builder, value, step, IsSignedIntegerOrEnumerationType(ctx->ast, canon));
        } else {
            assert(IsPointerType(canon));
            struct ir_type *ty_i32 = ir_type_i32(ctx->module);
            struct ir_value *idx = ir_iconst(ctx->builder, ty_i32, mpi_iconst64(is_inc ? 1 : -1));

            auto ptr_ty = type_container_of(canon, struct PointerType);
            next = codegen_pointer_gep(ctx, ptr_ty, value, idx, is_inc);
        }

        codegen_store(ctx, canon, addr, next);
        return is_pre ? next : value;
    }

    default:
        unreachable();
    }
}

static inline struct BinaryExpr *codegen_mul_expr(struct codegen *ctx, struct Expr *expr, struct QualType *type)
{
    expr = expr_unsugar(expr);
    if (expr->kind != BinaryExpr)
        return nullptr;

    auto mul = container_of(expr, struct BinaryExpr, expr);
    if (mul->opcode != BE_Mul)
        return nullptr;

    if (!type_unqual_equals(ctx->ast, mul->type, type))
        return nullptr;

    return mul;
}

static inline struct ir_value *codegen_try_fmuladd(struct codegen *ctx, struct BinaryExpr *expr)
{
    if (expr->opcode != BE_Add && expr->opcode != BE_Sub)
        return nullptr;

    struct QualType *canon = type_canonical(ctx->ast, expr->type);
    if (!IsFloatingType(canon))
        return nullptr;

    struct BinaryExpr *LHS = codegen_mul_expr(ctx, expr->LHS, canon);
    if (LHS) {
        struct ir_value *val = codegen_expr(ctx, LHS->LHS);
        struct ir_value *mul = codegen_expr(ctx, LHS->RHS);
        struct ir_value *add = codegen_expr(ctx, expr->RHS);

        if (expr->opcode == BE_Sub) {
            add = ir_fneg(ctx->builder, add);
        }

        return ir_fmuladd(ctx->builder, val, mul, add);
    }

    struct BinaryExpr *RHS = codegen_mul_expr(ctx, expr->RHS, canon);
    if (RHS) {
        struct ir_value *add = codegen_expr(ctx, expr->LHS);
        struct ir_value *val = codegen_expr(ctx, RHS->LHS);
        struct ir_value *mul = codegen_expr(ctx, RHS->RHS);

        if (expr->opcode == BE_Sub) {
            val = ir_fneg(ctx->builder, val);
        }

        return ir_fmuladd(ctx->builder, val, mul, add);
    }

    return nullptr;
}

static struct ir_value *codegen_shift_cast(struct codegen *ctx, struct ir_value *value, struct QualType *from,
                                           struct QualType *to)
{
    size_t src_bits = type_bitsof(ctx->ast, from);
    size_t dst_bits = type_bitsof(ctx->ast, to);

    struct ir_type *type = codegen_type(ctx, to);
    if (dst_bits > src_bits)
        return ir_uextend(ctx->builder, value, type);

    if (dst_bits < src_bits)
        return ir_ireduce(ctx->builder, value, type, false);

    return value;
}

static struct ir_value *codegen_binary(struct codegen *ctx, struct BinaryExpr *expr)
{
    struct ir_value *result = codegen_try_fmuladd(ctx, expr);
    if (result)
        return result;

    struct QualType *LT = type_canonical(ctx->ast, expr->LHS->type);
    struct QualType *RT = type_canonical(ctx->ast, expr->RHS->type);
    struct QualType *ResultTy = type_canonical(ctx->ast, expr->type);

    switch (expr->opcode) {
    case BE_Add: {
        struct ir_value *LHS = codegen_expr(ctx, expr->LHS);
        struct ir_value *RHS = codegen_expr(ctx, expr->RHS);

        if (IsPointerType(LT) && IsIntegerType(RT)) {
            RHS = codegen_int_cast(ctx, RHS, RT, GetIntPtrType(ctx->ast));
            auto ptr_ty = type_container_of(LT, struct PointerType);
            return codegen_pointer_gep(ctx, ptr_ty, LHS, RHS, !IsSignedIntegerOrEnumerationType(ctx->ast, RT));
        }

        if (IsIntegerType(LT) && IsPointerType(RT)) {
            LHS = codegen_int_cast(ctx, LHS, LT, GetIntPtrType(ctx->ast));
            auto ptr_ty = type_container_of(RT, struct PointerType);
            return codegen_pointer_gep(ctx, ptr_ty, RHS, LHS, !IsSignedIntegerOrEnumerationType(ctx->ast, LT));
        }

        if (IsIntegerType(ResultTy)) {
            return ir_iadd(ctx->builder, LHS, RHS, IsSignedInteger(ResultTy));
        } else {
            return ir_fadd(ctx->builder, LHS, RHS);
        }
    }

    case BE_Sub: {
        struct ir_value *LHS = codegen_expr(ctx, expr->LHS);
        struct ir_value *RHS = codegen_expr(ctx, expr->RHS);

        if (IsPointerType(LT) && IsIntegerType(RT)) {
            struct ir_value *offset = ir_ineg(ctx->builder, RHS, false);
            auto ptr_ty = type_container_of(LT, struct PointerType);
            return codegen_pointer_gep(ctx, ptr_ty, LHS, offset, false);
        }

        if (IsPointerType(LT) && IsPointerType(RT)) {
            struct ir_type *type = codegen_type(ctx, ResultTy);
            LHS = ir_ptr_to_int(ctx->builder, LHS, type);
            RHS = ir_ptr_to_int(ctx->builder, RHS, type);

            auto ptr_ty = type_container_of(LT, struct PointerType);
            size_t step = type_sizeof(ctx->ast, ptr_ty->pointee);

            struct ir_value *offset = ir_isub(ctx->builder, LHS, RHS, false);
            if (step != 1) {
                offset = ir_sdiv_imm(ctx->builder, offset, step, true);
            }

            return offset;
        }

        if (IsIntegerType(ResultTy)) {
            return ir_isub(ctx->builder, LHS, RHS, IsSignedInteger(ResultTy));
        } else {
            return ir_fsub(ctx->builder, LHS, RHS);
        }
    }

    case BE_Mul: {
        struct ir_value *LHS = codegen_expr(ctx, expr->LHS);
        struct ir_value *RHS = codegen_expr(ctx, expr->RHS);

        if (IsIntegerType(ResultTy)) {
            return ir_imul(ctx->builder, LHS, RHS, IsSignedInteger(ResultTy));
        } else {
            return ir_fmul(ctx->builder, LHS, RHS);
        }
    }

    case BE_Div: {
        struct ir_value *LHS = codegen_expr(ctx, expr->LHS);
        struct ir_value *RHS = codegen_expr(ctx, expr->RHS);

        if (IsFloatingType(ResultTy)) {
            return ir_fdiv(ctx->builder, LHS, RHS);
        } else if (IsSignedInteger(ResultTy)) {
            return ir_sdiv(ctx->builder, LHS, RHS, false);
        } else {
            return ir_udiv(ctx->builder, LHS, RHS, false);
        }
    }

    case BE_Rem: {
        struct ir_value *LHS = codegen_expr(ctx, expr->LHS);
        struct ir_value *RHS = codegen_expr(ctx, expr->RHS);

        if (IsSignedInteger(ResultTy)) {
            return ir_srem(ctx->builder, LHS, RHS);
        } else {
            return ir_urem(ctx->builder, LHS, RHS);
        }
    }

    case BE_And: {
        struct ir_value *LHS = codegen_expr(ctx, expr->LHS);
        struct ir_value *RHS = codegen_expr(ctx, expr->RHS);
        return ir_band(ctx->builder, LHS, RHS);
    }

    case BE_Or: {
        struct ir_value *LHS = codegen_expr(ctx, expr->LHS);
        struct ir_value *RHS = codegen_expr(ctx, expr->RHS);
        return ir_bor(ctx->builder, LHS, RHS, false);
    }

    case BE_Xor: {
        struct ir_value *LHS = codegen_expr(ctx, expr->LHS);
        struct ir_value *RHS = codegen_expr(ctx, expr->RHS);
        return ir_bxor(ctx->builder, LHS, RHS);
    }

    case BE_Shl: {
        struct ir_value *LHS = codegen_expr(ctx, expr->LHS);
        struct ir_value *RHS = codegen_expr(ctx, expr->RHS);

        RHS = codegen_shift_cast(ctx, RHS, RT, ResultTy);
        return ir_ishl(ctx->builder, LHS, RHS, false);
    }

    case BE_Shr: {
        struct ir_value *LHS = codegen_expr(ctx, expr->LHS);
        struct ir_value *RHS = codegen_expr(ctx, expr->RHS);
        RHS = codegen_shift_cast(ctx, RHS, RT, ResultTy);

        if (IsSignedInteger(ResultTy)) {
            return ir_sshr(ctx->builder, LHS, RHS, false);
        } else {
            return ir_ushr(ctx->builder, LHS, RHS, false);
        }
    }

    case BE_LAnd:
    case BE_LOr: {
        struct ir_value *result = codegen_logical_to_bool(ctx, expr);
        return ir_uextend(ctx->builder, result, codegen_type(ctx, ResultTy));
    }

    case BE_Comma:
        codegen_expr(ctx, expr->LHS);
        return codegen_expr(ctx, expr->RHS);

    case BE_Assign:
        if (IsAggregateType(LT)) {
            struct ir_value *LHS = codegen_lvalue(ctx, expr->LHS);
            struct ir_value *RHS = codegen_expr(ctx, expr->RHS);
            codegen_store(ctx, LT, LHS, RHS);
            return RHS;
        } else {
            struct ir_value *RHS = codegen_expr(ctx, expr->RHS);
            struct ir_value *LHS = codegen_lvalue(ctx, expr->LHS);
            codegen_store(ctx, LT, LHS, RHS);
            return RHS;
        }

    default: {
        struct ir_value *cmp = codegen_compare_to_bool(ctx, expr);
        return ir_uextend(ctx->builder, cmp, codegen_type(ctx, ResultTy));
    }
    }
}

static struct ir_value *codegen_compound_assign(struct codegen *ctx, struct CompoundAssignExpr *expr)
{
    struct QualType *LT = type_canonical(ctx->ast, expr->LHS->type);
    struct QualType *RT = type_canonical(ctx->ast, expr->RHS->type);
    struct QualType *result_ty = type_canonical(ctx->ast, expr->ComputeResultTy);

    struct ir_value *RHS = codegen_expr(ctx, expr->RHS);
    struct ir_value *addr = codegen_lvalue(ctx, expr->LHS);

    struct ir_value *LHS = codegen_load(ctx, LT, addr);
    LHS = codegen_cast(ctx, LHS, LT, expr->ComputeLHSTy);

    if (IsPointerType(result_ty)) {
        assert(expr->opcode == BE_AddAssign || expr->opcode == BE_SubAssign);

        if (expr->opcode == BE_SubAssign) {
            RHS = ir_ineg(ctx->builder, RHS, false);
        }

        auto ptr_ty = type_container_of(result_ty, struct PointerType);
        struct ir_value *offset = codegen_int_cast(ctx, RHS, RT, GetIntPtrType(ctx->ast));
        struct ir_value *value =
            codegen_pointer_gep(ctx, ptr_ty, LHS, offset, !IsSignedIntegerOrEnumerationType(ctx->ast, RT));

        struct ir_value *stored = codegen_cast(ctx, value, expr->ComputeLHSTy, LT);
        codegen_store(ctx, LT, addr, stored);
        return stored;
    }

    struct ir_value *result;
    LHS = codegen_cast(ctx, LHS, expr->ComputeLHSTy, result_ty);

    switch (expr->opcode) {
    case BE_MulAssign:
        RHS = codegen_cast(ctx, RHS, RT, result_ty);

        if (IsFloatingType(result_ty)) {
            result = ir_fmul(ctx->builder, LHS, RHS);
        } else {
            result = ir_imul(ctx->builder, LHS, RHS, IsSignedInteger(result_ty));
        }
        break;

    case BE_DivAssign:
        RHS = codegen_cast(ctx, RHS, RT, result_ty);

        if (IsFloatingType(result_ty)) {
            result = ir_fdiv(ctx->builder, LHS, RHS);
        } else if (IsSignedInteger(result_ty)) {
            result = ir_sdiv(ctx->builder, LHS, RHS, false);
        } else {
            result = ir_udiv(ctx->builder, LHS, RHS, false);
        }
        break;

    case BE_RemAssign:
        RHS = codegen_cast(ctx, RHS, RT, result_ty);

        if (IsSignedInteger(result_ty)) {
            result = ir_srem(ctx->builder, LHS, RHS);
        } else {
            result = ir_urem(ctx->builder, LHS, RHS);
        }
        break;

    case BE_AddAssign:
        RHS = codegen_cast(ctx, RHS, RT, result_ty);

        if (IsFloatingType(result_ty)) {
            result = ir_fadd(ctx->builder, LHS, RHS);
        } else {
            result = ir_iadd(ctx->builder, LHS, RHS, IsSignedInteger(result_ty));
        }
        break;

    case BE_SubAssign:
        RHS = codegen_cast(ctx, RHS, RT, result_ty);

        if (IsFloatingType(result_ty)) {
            result = ir_fsub(ctx->builder, LHS, RHS);
        } else {
            result = ir_isub(ctx->builder, LHS, RHS, IsSignedInteger(result_ty));
        }
        break;

    case BE_ShlAssign:
        RHS = codegen_shift_cast(ctx, RHS, RT, result_ty);
        result = ir_ishl(ctx->builder, LHS, RHS, false);
        break;

    case BE_ShrAssign:
        RHS = codegen_shift_cast(ctx, RHS, RT, result_ty);
        if (IsSignedInteger(result_ty)) {
            result = ir_sshr(ctx->builder, LHS, RHS, false);
        } else {
            result = ir_ushr(ctx->builder, LHS, RHS, false);
        }
        break;

    case BE_AndAssign:
        RHS = codegen_cast(ctx, RHS, RT, result_ty);
        result = ir_band(ctx->builder, LHS, RHS);
        break;

    case BE_XorAssign:
        RHS = codegen_cast(ctx, RHS, RT, result_ty);
        result = ir_bxor(ctx->builder, LHS, RHS);
        break;

    case BE_OrAssign:
        RHS = codegen_cast(ctx, RHS, RT, result_ty);
        result = ir_bor(ctx->builder, LHS, RHS, false);
        break;

    default:
        unreachable();
    }

    result = codegen_cast(ctx, result, result_ty, LT);
    codegen_store(ctx, LT, addr, result);

    return result;
}

static inline struct ir_value *codegen_ptradd_imm(struct codegen *ctx, struct ir_value *addr, u64 offset)
{
    struct ir_value *imm = codegen_iconst(ctx, GetIntPtrType(ctx->ast), offset);
    return ir_ptradd(ctx->builder, addr, imm);
}

static inline struct ir_value *va_arg_sysv_from_memory(struct codegen *ctx, struct ir_value *ap, struct QualType *canon,
                                                       size_t ty_size)
{
    struct ir_builder *builder = ctx->builder;
    struct ir_type *ty_ptr = ir_type_ptr(ctx->module);

    struct ir_value *overflow_arg_area_ptr = codegen_ptradd_imm(ctx, ap, 8);
    struct ir_value *overflow_arg_area = ir_load(builder, ty_ptr, overflow_arg_area_ptr, 0, 8);

    size_t align = type_alignof(ctx->ast, canon);
    if (align > 8) {
        overflow_arg_area = codegen_ptradd_imm(ctx, overflow_arg_area, align - 1);
        struct ir_value *mask = codegen_iconst(ctx, GetIntPtrType(ctx->ast), -align);
        overflow_arg_area = ir_ptrmask(ctx->builder, overflow_arg_area, mask);
    }

    struct ir_value *next_overflow_arg_area = codegen_ptradd_imm(ctx, overflow_arg_area, ty_size);
    ir_store(builder, ty_ptr, overflow_arg_area_ptr, next_overflow_arg_area, 0, 8);
    return overflow_arg_area;
}

static struct ir_value *va_arg_sysv(struct codegen *ctx, struct ir_value *ap, struct QualType *result_ty)
{
    size_t ty_size = type_sizeof(ctx->ast, result_ty);

    struct ir_builder *builder = ctx->builder;
    struct ir_type *ty_i32 = ir_type_i32(ctx->module);
    struct ir_type *ty_i64 = ir_type_i64(ctx->module);
    struct ir_type *ty_f64 = ir_type_f64(ctx->module);
    struct ir_type *ty_ptr = ir_type_ptr(ctx->module);

    struct abi_registers abi;
    codegen_classify_registers(ctx, result_ty, &abi);

    unsigned needed_int = abi.num_gp;
    unsigned needed_sse = abi.num_fp;

    if (!needed_int && !needed_sse) {
        struct ir_value *addr = va_arg_sysv_from_memory(ctx, ap, result_ty, ty_size);
        return codegen_load(ctx, result_ty, addr);
    }

    struct ir_value *b_inregs = nullptr;
    struct ir_value *gp_offset = nullptr, *gp_offset_p = nullptr;
    struct ir_value *fp_offset = nullptr, *fp_offset_p = nullptr;

    if (needed_int) {
        gp_offset_p = codegen_ptradd_imm(ctx, ap, 0);
        gp_offset = ir_load(builder, ty_i32, gp_offset_p, 0, 4);
        b_inregs = ir_icmp_ule_imm(builder, gp_offset, 48 - needed_int * 8);
    }

    if (needed_sse) {
        fp_offset_p = codegen_ptradd_imm(ctx, ap, 4);
        fp_offset = ir_load(builder, ty_i32, fp_offset_p, 0, 4);
        struct ir_value *b_infp = ir_icmp_ule_imm(builder, fp_offset, 176 - needed_sse * 16);
        b_inregs = b_inregs ? ir_band(builder, b_inregs, b_infp) : b_infp;
    }

    struct ir_block *bb_inreg = ir_block_new(builder, 0, nullptr);
    struct ir_block *bb_inmem = ir_block_new(builder, 0, nullptr);
    struct ir_block *bb_next = ir_block_new(builder, 1, &ty_ptr);
    ir_brif(builder, b_inregs, bb_inreg, bb_inmem, nullptr, nullptr);

    ir_block_append(builder, bb_inreg);
    struct ir_value *reg_save_area = ir_load(builder, ty_ptr, ap, 16, 8);
    struct ir_value *reg_addr = nullptr;

    if (needed_int && needed_sse) {
        reg_addr = codegen_alloca(ctx, result_ty);

        struct ir_value *gp_addr = ir_ptradd(builder, reg_save_area, gp_offset);
        struct ir_value *fp_addr = ir_ptradd(builder, reg_save_area, fp_offset);

        bool gp_first = abi.gp_first;
        struct ir_type *src1_ty = gp_first ? ty_i64 : ty_f64;
        struct ir_type *src2_ty = gp_first ? ty_f64 : ty_i64;

        struct ir_value *src1_ptr = gp_first ? gp_addr : fp_addr;
        struct ir_value *src2_ptr = gp_first ? fp_addr : gp_addr;

        struct ir_value *src1 = ir_load(builder, src1_ty, src1_ptr, 0, 8);
        struct ir_value *dst1 = codegen_ptradd_imm(ctx, reg_addr, 0);
        ir_store(builder, src1_ty, dst1, src1, 0, 8);

        struct ir_value *src2 = ir_load(builder, src2_ty, src2_ptr, 0, 8);
        struct ir_value *dst2 = codegen_ptradd_imm(ctx, reg_addr, 8);
        ir_store(builder, src2_ty, dst2, src2, 0, 8);
    } else if (needed_sse == 2) {
        reg_addr = codegen_alloca(ctx, result_ty);

        struct ir_value *src1_ptr = ir_ptradd(builder, reg_save_area, fp_offset);
        struct ir_value *src2_ptr = codegen_ptradd_imm(ctx, src1_ptr, 16);

        struct ir_value *src1 = ir_load(builder, ty_f64, src1_ptr, 0, 8);
        struct ir_value *dst1 = codegen_ptradd_imm(ctx, reg_addr, 0);
        ir_store(builder, ty_f64, dst1, src1, 0, 8);

        struct ir_value *src2 = ir_load(builder, ty_f64, src2_ptr, 0, 8);
        struct ir_value *dst2 = codegen_ptradd_imm(ctx, reg_addr, 8);
        ir_store(builder, ty_f64, dst2, src2, 0, 8);
    } else if (needed_int) {
        reg_addr = ir_ptradd(builder, reg_save_area, gp_offset);
    } else {
        assert(needed_sse == 1);
        reg_addr = ir_ptradd(builder, reg_save_area, fp_offset);
    }

    if (needed_int) {
        struct ir_value *next_gp = ir_iadd_imm(builder, gp_offset, needed_int * 8, false);
        ir_store(builder, ty_i32, gp_offset_p, next_gp, 0, 4);
    }

    if (needed_sse) {
        struct ir_value *next_fp = ir_iadd_imm(builder, fp_offset, needed_sse * 16, false);
        ir_store(builder, ty_i32, fp_offset_p, next_fp, 0, 4);
    }
    ir_br(builder, bb_next, &reg_addr);

    ir_block_append(builder, bb_inmem);
    struct ir_value *overflow_arg_area = va_arg_sysv_from_memory(ctx, ap, result_ty, ty_size);
    ir_br(builder, bb_next, &overflow_arg_area);

    ir_block_append(builder, bb_next);
    struct ir_value *addr = ir_block_param(builder, bb_next, 0);
    return codegen_load(ctx, result_ty, addr);
}

static struct ir_value *va_arg_aapcs64(struct codegen *ctx, struct ir_value *ap, struct QualType *result_ty)
{
    size_t ty_size = type_sizeof(ctx->ast, result_ty);

    struct abi_type abi;
    codegen_classify_argument(ctx, result_ty, &abi);

    size_t num_member = 0;
    struct QualType *member = nullptr;

    bool is_fpr = IsHomogeneousType(ctx->ast, result_ty, &member, &num_member);
    bool is_hfa = is_fpr && IsAggregateType(result_ty);

    struct ir_builder *builder = ctx->builder;
    struct ir_type *ty_i32 = ir_type_i32(ctx->module);
    struct ir_type *ty_ptr = ir_type_ptr(ctx->module);

    size_t reg_step;
    size_t reg_top_offset;
    size_t reg_offs_offset;

    if (!is_fpr) {
        reg_step = aligned(ty_size, 8);
        reg_top_offset = 8;
        reg_offs_offset = 24;
    } else {
        reg_step = is_hfa ? num_member * 16 : 16;
        reg_top_offset = 16;
        reg_offs_offset = 28;
    }

    struct ir_block *bb_reg_step = ir_block_new(builder, 0, nullptr);
    struct ir_block *bb_register = ir_block_new(builder, 0, nullptr);
    struct ir_block *bb_overflow = ir_block_new(builder, 0, nullptr);
    struct ir_block *bb_next = ir_block_new(builder, 1, &ty_ptr);

    struct ir_value *reg_offs_ptr = codegen_ptradd_imm(ctx, ap, reg_offs_offset);
    struct ir_value *reg_offs = ir_load(builder, ty_i32, reg_offs_ptr, 0, 4);
    struct ir_value *b_overflow = ir_icmp_sge_imm(builder, reg_offs, 0);
    ir_brif(builder, b_overflow, bb_overflow, bb_reg_step, nullptr, nullptr);

    ir_block_append(builder, bb_reg_step);
    struct ir_value *next_reg_offs = ir_iadd_imm(builder, reg_offs, reg_step, false);
    ir_store(builder, ty_i32, reg_offs_ptr, next_reg_offs, 0, 4);
    struct ir_value *b_register = ir_icmp_sle_imm(builder, next_reg_offs, 0);
    ir_brif(builder, b_register, bb_register, bb_overflow, nullptr, nullptr);

    ir_block_append(builder, bb_register);
    struct ir_value *reg_top = ir_load(builder, ty_ptr, ap, reg_top_offset, 8);
    struct ir_value *register_addr = ir_ptradd(builder, reg_top, reg_offs);

    if (is_hfa && num_member > 1) {
        size_t member_size = type_sizeof(ctx->ast, member);
        struct ir_type *member_ty = codegen_type(ctx, member);
        struct ir_type *arr_ty = ir_type_array(ctx->module, num_member, member_ty);
        struct ir_value *result = ir_alloca(builder, arr_ty, type_alignof(ctx->ast, result_ty));

        for (size_t i = 0; i < num_member; i++) {
            struct ir_value *src = codegen_ptradd_imm(ctx, register_addr, i * 16);
            struct ir_value *dst = codegen_ptradd_imm(ctx, result, i * member_size);
            struct ir_value *value = ir_load(builder, member_ty, src, 0, type_alignof(ctx->ast, member));
            ir_store(builder, member_ty, dst, value, 0, type_alignof(ctx->ast, member));
        }

        ir_br(builder, bb_next, &result);
    } else {
        ir_br(builder, bb_next, &register_addr);
    }

    ir_block_append(builder, bb_overflow);
    struct ir_value *stack_ptr = codegen_ptradd_imm(ctx, ap, 0);
    struct ir_value *stack = ir_load(builder, ty_ptr, stack_ptr, 0, 8);
    struct ir_value *next_stack = codegen_ptradd_imm(ctx, stack, aligned(ty_size, 8));
    ir_store(builder, ty_ptr, stack_ptr, next_stack, 0, 8);
    ir_br(builder, bb_next, &stack);

    ir_block_append(builder, bb_next);
    struct ir_value *addr = ir_block_param(builder, bb_next, 0);

    if (abi.kind == ABI_TYPE_INDIRECT) {
        addr = ir_load(builder, ty_ptr, addr, 0, 8);
    }

    return codegen_load(ctx, result_ty, addr);
}

static struct ir_value *va_arg_aapcs64_darwin(struct codegen *ctx, struct ir_value *ap, struct QualType *result_ty)
{
    struct ir_builder *builder = ctx->builder;
    struct ir_type *ty_ptr = ir_type_ptr(ctx->module);

    struct ir_value *ap_next;
    struct ir_value *stack = ir_load(builder, ty_ptr, ap, 0, 8);

    size_t ty_size = type_sizeof(ctx->ast, result_ty);
    if (ty_size > 16) {
        ap_next = codegen_ptradd_imm(ctx, stack, 8);
    } else {
        size_t ty_aligned = aligned(ty_size, 8);
        ap_next = codegen_ptradd_imm(ctx, stack, ty_aligned);
    }

    ir_store(builder, ty_ptr, ap, ap_next, 0, 8);

    struct abi_type abi;
    codegen_classify_argument(ctx, result_ty, &abi);

    if (abi.kind == ABI_TYPE_INDIRECT) {
        struct ir_value *addr = ir_load(builder, ty_ptr, stack, 0, 8);
        return codegen_load(ctx, result_ty, addr);
    } else {
        return codegen_load(ctx, result_ty, stack);
    }
}

static struct ir_value *codegen_va_arg(struct codegen *ctx, struct VaArgExpr *expr)
{
    struct ir_value *ap = codegen_lvalue(ctx, expr->ap);
    struct QualType *result_ty = type_canonical(ctx->ast, expr->type);

    struct ir_builder *builder = ctx->builder;
    if (!ir_block_current(builder))
        return nullptr;

    struct target *target = ctx->target;
    if (target_is_x86_64(target)) {
        return va_arg_sysv(ctx, ap, result_ty);
    }

    if (target_is_aarch64(target)) {
        if (target_is_linux(target)) {
            return va_arg_aapcs64(ctx, ap, result_ty);
        } else {
            return va_arg_aapcs64_darwin(ctx, ap, result_ty);
        }
    }

    unreachable();
}

static void codegen_va_copy(struct codegen *ctx, struct Expr *dst, struct Expr *src)
{
    struct ir_builder *builder = ctx->builder;
    if (!ir_block_current(builder))
        return;

    struct ir_value *dst_v = codegen_lvalue(ctx, dst);
    struct ir_value *src_v = codegen_lvalue(ctx, src);

    size_t size_valist = ctx->target->size_valist;
    ir_memcpy(builder, dst_v, src_v, size_valist, 8);
}

static bool codegen_builtin_expr(struct codegen *ctx, struct CallExpr *expr)
{
    struct Expr *callee = expr->callee;
    if (callee->kind != DeclRefExpr)
        return false;

    auto deref = container_of(callee, struct DeclRefExpr, expr);
    if (deref->decl->kind != FunctionDecl)
        return false;

    struct sv name = deref->decl->symbol;
    if (!sv_strcmp(name, sv("__builtin_c23_va_start"))) {
        auto ap = list_first_entry(&expr->args, struct Expr, node);
        struct ir_value *ptr_ap = codegen_lvalue(ctx, ap);
        ir_va_start(ctx->builder, ptr_ap);
        return true;
    }

    if (!sv_strcmp(name, sv("__builtin_unreachable"))) {
        ir_unreachable(ctx->builder);
        return true;
    }

    if (!sv_strcmp(name, sv("__builtin_va_copy"))) {
        auto dst = list_first_entry(&expr->args, struct Expr, node);
        auto src = list_next_entry(dst, node);
        codegen_va_copy(ctx, dst, src);
        return true;
    }

    if (!sv_strcmp(name, sv("__builtin_va_end"))) {
        auto ap = list_first_entry(&expr->args, struct Expr, node);
        struct ir_value *ptr_ap = codegen_lvalue(ctx, ap);
        ir_va_end(ctx->builder, ptr_ap);
        return true;
    }

    return false;
}

struct ir_value *codegen_expr(struct codegen *ctx, struct Expr *base)
{
    switch (base->kind) {
    case ConstantExpr: {
        auto expr = container_of(base, struct ConstantExpr, expr);
        return codegen_constexpr_as(ctx, expr->value, expr->type);
    }

    case ParenExpr: {
        auto expr = container_of(base, struct ParenExpr, expr);
        return codegen_expr(ctx, expr->Sub);
    }

    case CompoundLiteralExpr: {
        struct ir_value *addr = codegen_lvalue(ctx, base);
        return codegen_load(ctx, base->type, addr);
    }

    case ImplicitValueInitExpr:
        return codegen_zero(ctx, base->type);

    case InitListExpr: {
        auto expr = container_of(base, struct InitListExpr, expr);
        if (list_is_singular(&expr->inits)) {
            auto init = list_first_entry(&expr->inits, struct Expr, node);
            return codegen_expr(ctx, init);
        }

        assert(list_empty(&expr->inits));
        return codegen_zero(ctx, base->type);
    }

    case OffsetOfExpr: {
        auto expr = container_of(base, struct OffsetOfExpr, expr);
        return codegen_offsetof_expr(ctx, expr);
    }

    case UnaryExprOrTypeTraitExpr: {
        auto expr = container_of(base, struct UnaryExprOrTypeTraitExpr, expr);
        struct QualType *type = expr->SubType ? expr->SubType : expr->SubExpr->type;
        size_t value = expr->is_sizeof ? type_sizeof(ctx->ast, type) : type_alignof(ctx->ast, type);
        return codegen_iconst(ctx, expr->type, value);
    }

    case CStyleCastExpr:
    case ImplicitCastExpr: {
        auto expr = container_of(base, struct CastExpr, expr);
        struct QualType *canon = type_canonical(ctx->ast, expr->type);
        if (IsVoidType(canon)) {
            codegen_expr(ctx, expr->Sub);
            return nullptr;
        }

        return codegen_expr_as(ctx, expr->Sub, expr->type);
    }

    case GenericSelectionExpr: {
        auto expr = container_of(base, struct GenericExpr, expr);
        return codegen_expr(ctx, expr->selected);
    }

    case BoolLiteralExpr: {
        auto expr = container_of(base, struct BoolLiteral, expr);
        return codegen_iconst(ctx, expr->type, expr->val);
    }

    case CharacterLiteral: {
        auto expr = container_of(base, struct CharacterLiteral, expr);
        return codegen_iconst(ctx, expr->type, expr->val);
    }

    case FloatingLiteral: {
        auto expr = container_of(base, struct FloatingLiteral, expr);
        return codegen_fconst(ctx, expr->type, expr->val);
    }

    case NullptrLiteralExpr:
        return codegen_nullptr(ctx);

    case CompoundAssignExpr: {
        auto expr = container_of(base, struct CompoundAssignExpr, expr);
        return codegen_compound_assign(ctx, expr);
    }

    case MemberExpr: {
        auto expr = container_of(base, struct MemberExpr, expr);
        struct ir_value *addr = codegen_lvalue(ctx, base);
        return codegen_load(ctx, expr->type, addr);
    }

    case StringLiteral:
    case PredefinedExpr:
        return codegen_lvalue(ctx, base);

    case IntegerLiteral: {
        auto expr = container_of(base, struct IntegerLiteral, expr);
        return codegen_mps(ctx, expr->type, expr->val);
    }

    case ConditionalExpr: {
        auto expr = container_of(base, struct ConditionalExpr, expr);

        struct APValue *LHS = expr_evaluate(ctx->ast, expr->LHS);
        struct APValue *RHS = expr_evaluate(ctx->ast, expr->RHS);

        if (!IsAPInvalid(LHS) && !IsAPInvalid(RHS)) {
            struct ir_value *cond = codegen_expr_to_bool(ctx, expr->Cond);
            (void)ir_uextend(ctx->builder, cond, ir_type_i64(ctx->module));

            struct ir_value *lhs = codegen_expr_as(ctx, expr->LHS, expr->type);
            struct ir_value *rhs = codegen_expr_as(ctx, expr->RHS, expr->type);
            return ir_select(ctx->builder, cond, lhs, rhs);
        }

        struct ir_block *bb_then = ir_block_new(ctx->builder, 0, nullptr);
        struct ir_block *bb_else = ir_block_new(ctx->builder, 0, nullptr);

        struct QualType *canon = type_canonical(ctx->ast, expr->type);
        bool is_void = IsVoidType(canon);

        struct ir_type *phi_ty;
        if (IsArrayType(canon) || IsRecordType(canon)) {
            phi_ty = ir_type_ptr(ctx->module);
        } else {
            phi_ty = codegen_type(ctx, canon);
        }

        struct ir_block *bb_next = ir_block_new(ctx->builder, !is_void, &phi_ty);
        codegen_branch_expr(ctx, expr->Cond, bb_then, bb_else, nullptr, nullptr);

        ir_block_append(ctx->builder, bb_then);
        struct ir_value *lhs = codegen_expr_as(ctx, expr->LHS, expr->type);
        ir_br(ctx->builder, bb_next, !is_void ? &lhs : nullptr);

        ir_block_append(ctx->builder, bb_else);
        struct ir_value *rhs = codegen_expr_as(ctx, expr->RHS, expr->type);
        ir_br(ctx->builder, bb_next, !is_void ? &rhs : nullptr);

        ir_block_append(ctx->builder, bb_next);
        return !is_void ? ir_block_param(ctx->builder, bb_next, 0) : nullptr;
    }

    case DeclRefExpr: {
        auto expr = container_of(base, struct DeclRefExpr, expr);

        struct ValueDecl *decl = expr->decl;
        if (decl->kind == VarDecl) {
            auto var = container_of(decl, struct VarDecl, vdecl);
            if (var->is_constexpr)
                return codegen_constexpr_as(ctx, var->value, var->type);

            struct ir_value *addr = codegen_get_value(ctx, &decl->decl);
            if (!addr) {
                struct ir_global *global = codegen_get_or_create_global(ctx, var);
                addr = ir_global_addr(ctx->builder, global);
            }

            return codegen_load(ctx, decl->type, addr);
        }

        if (decl->kind == ParmVarDecl) {
            struct ir_value *addr = codegen_get_value(ctx, &decl->decl);
            return codegen_load(ctx, decl->type, addr);
        }

        if (decl->kind == FunctionDecl) {
            auto fn_decl = container_of(decl, struct FunctionDecl, decl);
            struct ir_function *fn = codegen_get_or_create_function(ctx, fn_decl);
            return ir_function_addr(ctx->builder, fn);
        }

        if (decl->kind == EnumConstantDecl) {
            auto enum_const = container_of(decl, struct EnumConstantDecl, decl);
            struct APInt *ival = enum_const->value;
            return codegen_mps(ctx, enum_const->type, ival->value);
        }

        unreachable();
    }

    case ArraySubscriptExpr: {
        struct ir_value *addr = codegen_lvalue(ctx, base);
        return codegen_load(ctx, base->type, addr);
    }

    case UnaryExpr: {
        auto expr = container_of(base, struct UnaryExpr, expr);
        return codegen_unary(ctx, expr);
    }

    case VaArgExpr: {
        auto expr = container_of(base, struct VaArgExpr, expr);
        return codegen_va_arg(ctx, expr);
    }

    case BinaryExpr: {
        auto expr = container_of(base, struct BinaryExpr, expr);
        return codegen_binary(ctx, expr);
    }

    case CallExpr: {
        auto expr = container_of(base, struct CallExpr, expr);

        if (codegen_builtin_expr(ctx, expr))
            return nullptr;

        return codegen_call(ctx, expr);
    }

    default:
        unreachable();
    }
}

struct ir_value *codegen_constexpr_as(struct codegen *ctx, struct APValue *val, struct QualType *type)
{
    switch (val->kind) {
    case APV_Int: {
        auto ival = container_of(val, struct APInt, base);
        return codegen_mps(ctx, type, ival->value);
    }

    case APV_Float: {
        auto fval = container_of(val, struct APFloat, base);
        return codegen_fconst(ctx, type, fval->val);
    }

    default:
        unreachable();
    }
}

static struct ir_const *codegen_global_expr_as(struct codegen *ctx, struct APValue *val, struct QualType *type)
{
    switch (val->kind) {
    case APV_Invalid:
        unreachable();

    case APV_Int: {
        auto ival = container_of(val, struct APInt, base);
        if (!mps_sign(ival->value)) {
            return codegen_global_zero(ctx, type);
        } else {
            struct mps value = ival->value;
            return ir_module_iconst(ctx->module, codegen_type(ctx, type), value.base);
        }
    }

    case APV_Float: {
        auto fval = container_of(val, struct APFloat, base);
        return ir_module_fconst(ctx->module, codegen_type(ctx, type), fval->val);
    }

    case APV_Array: {
        auto array_v = container_of(val, struct APArray, base);
        struct QualType *elem_ty = GetElementType(ctx->ast, type);

        size_t num_elem = list_count_nodes(&array_v->elems);
        struct ir_const **elems = arena_bump(&ctx->arena, num_elem * sizeof(struct ir_const *));

        size_t i = 0;
        struct APValue *it;

        list_for_each_entry (it, &array_v->elems, node) {
            elems[i++] = codegen_global_expr_as(ctx, it, elem_ty);
        }

        struct ir_type *store_ty = codegen_memory_type(ctx, elem_ty);
        struct ir_type *array_ty = ir_type_array(ctx->module, num_elem, store_ty);
        struct ir_const *arr = ir_module_array(ctx->module, array_ty, num_elem, elems);

        struct QualType *canon = type_canonical(ctx->ast, type);
        if (IsPointerType(canon)) {
            static int num_array;
            const char *sym = fcc_aprintf(&ctx->arena, ".const.arr.%d", num_array++);

            struct ir_global *global = ir_module_global(ctx->module, sym, array_ty, arr, IR_LINKAGE_LOCAL, true);
            return ir_module_global_addr(ctx->module, global);
        }

        return arr;
    }

    case APV_Union: {
        auto union_v = container_of(val, struct APUnion, base);

        struct QualType *canon = type_canonical(ctx->ast, type);
        assert(IsRecordType(canon));

        auto record_ty = type_container_of(canon, struct RecordType);
        struct Redecl *redecl = redecl_definition(&record_ty->decl->redecl);

        auto record = container_of(redecl, struct RecordDecl, redecl);
        assert(record->is_union);

        struct FieldDecl *field = union_v->field;
        if (!field) {
            field = codegen_union_field(ctx, record);
            struct ir_const *field_v = codegen_global_zero(ctx, field->type);
            return codegen_union(ctx, record_ty, field, field_v);
        } else {
            struct ir_const *field_v = codegen_global_expr_as(ctx, union_v->value, field->type);
            return codegen_union(ctx, record_ty, field, field_v);
        }
    }

    case APV_Struct: {
        auto struct_v = container_of(val, struct APStruct, base);

        struct QualType *canon = type_canonical(ctx->ast, type);
        auto record_ty = type_container_of(canon, struct RecordType);

        struct Redecl *redecl = redecl_definition(&record_ty->decl->redecl);
        auto record = container_of(redecl, struct RecordDecl, redecl);

        size_t i = 0;
        struct ir_const **fields = arena_bump(&ctx->arena, record->num_fields * sizeof(struct ir_const *));

        struct ValueDecl *it = nullptr;
        auto field = list_first_entry(&struct_v->fields, struct APValue, node);

        while ((it = record_next(it, record))) {
            if (it->kind == FieldDecl) {
                auto decl = container_of(it, struct FieldDecl, vdecl);
                fields[i++] = codegen_global_expr_as(ctx, field, decl->type);
                field = list_next_entry(field, node);
            }
        }

        struct ir_type *store_ty = codegen_memory_type(ctx, type);
        return ir_module_struct(ctx->module, store_ty, i, fields);
    }

    case APV_LValue: {
        auto lvalue = container_of(val, struct APLValue, base);

        struct ValueDecl *decl = lvalue->symbol;
        if (decl->kind == VarDecl) {
            auto var = container_of(decl, struct VarDecl, vdecl);
            return ir_module_global_addr(ctx->module, codegen_get_or_create_global(ctx, var));
        }

        if (decl->kind == FunctionDecl) {
            auto fn = container_of(decl, struct FunctionDecl, vdecl);
            return ir_module_function_addr(ctx->module, codegen_get_or_create_function(ctx, fn));
        }

        unreachable();
    }

    default:
        unreachable();
    }
}

struct ir_const *codegen_global_expr(struct codegen *ctx, struct Expr *expr)
{
    struct APValue *val = expr_evaluate(ctx->ast, expr);
    return codegen_global_expr_as(ctx, val, expr->type);
}
