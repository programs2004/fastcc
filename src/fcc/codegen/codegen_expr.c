#include "codegen_expr.h"
#include "codegen_decl.h"
#include "codegen_type.h"

#include <assert.h>

static inline struct mpi mpi_iconst64(u64 num)
{
    return mpi_new(64, false, 0, num);
}

static inline struct ir_value *codegen_iconst_as(struct codegen *ctx, struct QualType *type, struct mpi value)
{
    struct ir_type *ty = codegen_type(ctx, type);
    return ir_iconst(ctx->builder, ty, value);
}

static inline struct ir_value *codegen_fconst_as(struct codegen *ctx, f64 num, struct QualType *result_ty)
{
    return ir_fconst(ctx->builder, codegen_type(ctx, result_ty), num);
}

static inline struct ir_value *codegen_ptradd_imm(struct codegen *ctx, struct ir_value *addr, u64 offset)
{
    struct mpi value = mpi_iconst64(offset);
    struct ir_value *imm = codegen_iconst_as(ctx, GetLongLongType(ctx->ast), value);
    return ir_ptradd(ctx->builder, addr, imm);
}

static inline void codegen_zero_init(struct codegen *ctx, struct QualType *type, struct ir_value *dst)
{
    size_t ty_size = type_sizeof(ctx->ast, type);
    ir_memset(ctx->builder, dst, 0, ty_size);
}

struct ir_value *codegen_zero(struct codegen *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx->ast, type);
    if (IsIntegerType(canon))
        return codegen_iconst_as(ctx, canon, mpi_iconst64(0));

    if (IsFloatingType(canon))
        return codegen_fconst_as(ctx, 0, canon);

    struct ir_type *ty_load = codegen_type(ctx, canon);
    struct ir_value *alloca = ir_alloca(ctx->builder, ty_load);

    codegen_zero_init(ctx, type, alloca);
    return ir_load(ctx->builder, ty_load, alloca, 0);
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

struct ir_const *codegen_constzero(struct codegen *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx->ast, type);
    if (IsIntegerType(canon)) {
        return ir_module_iconst(ctx->module, codegen_type(ctx, canon), mpi_iconst64(0));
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
            elems[i] = codegen_constzero(ctx, arr_ty->elem);
        }

        struct ir_type *type = codegen_type(ctx, canon);
        return ir_module_array(ctx->module, type, num_elem, elems);
    }

    if (IsRecordType(canon)) {
        auto record_ty = type_container_of(canon, struct RecordType);
        struct Redecl *redecl = redecl_definition(&record_ty->decl->redecl);

        auto record = container_of(redecl, struct RecordDecl, redecl);
        if (record->is_union) {
            struct FieldDecl *field = codegen_union_field(ctx, record);
            struct ir_const *field_v = codegen_constzero(ctx, field->type);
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
            fields[idx++] = codegen_constzero(ctx, field->type);
        }

        return ir_module_struct(ctx->module, codegen_type(ctx, canon), idx, fields);
    }

    unreachable();
}

static struct ir_value *codegen_member_path(struct codegen *ctx, struct ir_value *ptr, struct RecordDecl *record,
                                            struct FieldDecl **paths, size_t num_paths)
{
    for (size_t i = 0; i < num_paths; i++) {
        struct FieldDecl *path = paths[i];
        if (!record->is_union) {
            size_t offset = record_offset(ctx->ast, record, path);
            ptr = codegen_ptradd_imm(ctx, ptr, offset);
        }

        if (i + 1 == num_paths)
            return ptr;

        assert(IsRecordType(path->type));
        auto record_ty = type_container_of(path->type, struct RecordType);
        struct Redecl *redecl = redecl_definition(&record_ty->decl->redecl);
        record = container_of(redecl, struct RecordDecl, redecl);
    }

    return ptr;
}

static struct ir_value *codegen_member(struct codegen *ctx, struct ir_value *ptr, struct RecordDecl *record,
                                       struct Decl *decl)
{
    if (decl->kind == FieldDecl) {
        auto field = container_of(decl, struct FieldDecl, decl);
        return codegen_member_path(ctx, ptr, record, &field, 1);
    } else {
        assert(decl->kind == IndirectFieldDecl);
        auto field = container_of(decl, struct IndirectFieldDecl, decl);
        return codegen_member_path(ctx, ptr, record, field->paths, field->num_paths);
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
                struct ir_value *elem = codegen_member(ctx, dst, record, &field->decl);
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
                struct ir_value *elem = codegen_member(ctx, dst, record, &field->decl);
                codegen_store_expr(ctx, field->type, it, elem);
            }
        }

        return;
    }

    if (IsArrayType(canon)) {
        auto arr_ty = type_container_of(canon, struct IncompleteArrayType);

        size_t i = 0;
        size_t size_elem = type_sizeof(ctx->ast, arr_ty->elem);

        struct Expr *it;
        list_for_each_entry (it, &init->inits, node) {
            size_t offset = size_elem * i++;
            struct ir_value *elem = codegen_ptradd_imm(ctx, dst, offset);

            if (it->kind != ImplicitValueInitExpr)
                codegen_store_expr(ctx, arr_ty->elem, it, elem);
        }

        return;
    }

    unreachable();
}

static bool codegen_builtin_expr(struct codegen *ctx, struct CallExpr *expr);

static size_t codegen_arguments(struct codegen *ctx, struct CallExpr *expr, struct ir_value ***args,
                                struct ir_type ***byval_tys, bool **noundefs);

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

        codegen_branch_expr(ctx, expr->Cond, bb_then, bb_else);
        struct ir_block *bb_next = ir_block_new(ctx->builder, 0, nullptr);

        ir_block_append(ctx->builder, bb_then);
        codegen_aggregate_expr(ctx, type, expr->LHS, dst);
        ir_br(ctx->builder, bb_next, 0, nullptr);

        ir_block_append(ctx->builder, bb_else);
        codegen_aggregate_expr(ctx, type, expr->RHS, dst);
        ir_br(ctx->builder, bb_next, 0, nullptr);

        ir_block_append(ctx->builder, bb_next);
        return;
    }

    case CallExpr: {
        auto expr = container_of(base, struct CallExpr, expr);
        if (codegen_builtin_expr(ctx, expr))
            return;

        struct QualType *canon = type_canonical(ctx->ast, expr->callee->type);
        if (IsPointerType(canon)) {
            struct QualType *pointee = GetPointeeType(ctx->ast, canon);
            canon = type_canonical(ctx->ast, pointee);
        }

        assert(IsFunctionProtoType(canon));
        auto proto_ty = type_container_of(canon, struct FunctionProtoType);

        bool *noundefs = nullptr;
        struct ir_type **byval_tys = nullptr;

        struct ir_value **args = nullptr;
        size_t num_args = codegen_arguments(ctx, expr, &args, &byval_tys, &noundefs);

        if (expr->callee->kind == DeclRefExpr) {
            auto deref = container_of(expr->callee, struct DeclRefExpr, expr);
            if (deref->decl->kind == FunctionDecl) {
                auto fn_decl = container_of(deref->decl, struct FunctionDecl, decl);
                struct ir_function *fn = codegen_get_or_create_function(ctx, fn_decl);
                codegen_call_aggregate(ctx, proto_ty, fn, num_args, args, byval_tys, noundefs, dst);
                return;
            }
        }

        struct ir_value *callee = codegen_expr(ctx, expr->callee);
        codegen_call_indirect_aggregate(ctx, proto_ty, callee, num_args, args, byval_tys, noundefs, dst);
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
        struct ir_type *type = codegen_type(ctx, expr->type);
        struct ir_value *alloca = ir_alloca(ctx->builder, type);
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
        return codegen_member(ctx, addr, record, &member->decl);
    }

    case ArraySubscriptExpr: {
        auto expr = container_of(base, struct ArraySubscriptExpr, expr);
        struct QualType *LT = type_canonical(ctx->ast, expr->LHS->type);

        struct ir_value *addr;
        struct QualType *type;

        if (IsPointerType(LT)) {
            type = GetPointeeType(ctx->ast, LT);
            addr = codegen_expr(ctx, expr->LHS);
        } else if (IsArrayType(LT)) {
            auto arr_ty = type_container_of(LT, struct IncompleteArrayType);
            type = arr_ty->elem;
            addr = codegen_lvalue(ctx, expr->LHS);
        } else {
            unreachable();
        }

        struct ir_value *idx = codegen_expr(ctx, expr->RHS);
        size_t size = type_sizeof(ctx->ast, type);
        struct ir_value *offset = ir_imul_imm(ctx->builder, idx, size);

        return ir_ptradd(ctx->builder, addr, offset);
    }

    default:
        unreachable();
    }
}

static struct ir_value *codegen_cast_to_bool(struct codegen *ctx, struct ir_value *value, struct QualType *from)
{
    struct QualType *canon = type_canonical(ctx->ast, from);
    if (IsBoolType(canon))
        return value;

    if (IsPointerType(canon) || IsNullptrType(canon)) {
        struct ir_value *ptr_int = ir_ptr_to_int(ctx->builder, value, ir_type_i64(ctx->module));
        return ir_icmp_ne_imm(ctx->builder, ptr_int, 0);
    }

    if (IsIntegerType(canon)) {
        struct ir_value *zero = codegen_iconst_as(ctx, canon, mpi_iconst64(0));
        return ir_icmp_ne(ctx->builder, value, zero);
    } else {
        assert(IsFloatingType(canon));
        struct ir_value *zero = codegen_fconst_as(ctx, 0, canon);
        return ir_fcmp_une(ctx->builder, value, zero);
    }
}

static struct ir_value *codegen_cast(struct codegen *ctx, struct ir_value *value, struct QualType *from,
                                     struct QualType *to)
{
    to = type_canonical(ctx->ast, to);
    from = type_canonical(ctx->ast, from);

    if (IsVoidType(to))
        return nullptr;

    struct ir_type *dest_ty = codegen_type(ctx, to);

    if (IsBoolType(to))
        return codegen_cast_to_bool(ctx, value, from);

    if (IsArrayType(from) && IsPointerType(to))
        return value;

    if (IsFunctionProtoType(from) && IsPointerType(to))
        return value;

    if (IsIntegerType(from) && IsIntegerType(to)) {
        size_t src_bits = type_sizeof(ctx->ast, from);
        size_t dst_bits = type_sizeof(ctx->ast, to);

        if (dst_bits > src_bits) {
            if (IsUnsignedInteger(from)) {
                return ir_uextend(ctx->builder, value, dest_ty);
            } else {
                return ir_sextend(ctx->builder, value, dest_ty);
            }
        }

        if (dst_bits < src_bits)
            return ir_ireduce(ctx->builder, value, dest_ty);

        return value;
    }

    if (IsFloatingType(from) && IsFloatingType(to)) {
        size_t src_bits = type_sizeof(ctx->ast, from);
        size_t dst_bits = type_sizeof(ctx->ast, to);

        if (dst_bits > src_bits)
            return ir_fpromote(ctx->builder, value, dest_ty);

        if (dst_bits < src_bits)
            return ir_fdemote(ctx->builder, value, dest_ty);

        return value;
    }

    if (IsIntegerType(from) && IsFloatingType(to)) {
        if (IsUnsignedInteger(from)) {
            return ir_fcvt_from_uint(ctx->builder, value, dest_ty);
        } else {
            return ir_fcvt_from_sint(ctx->builder, value, dest_ty);
        }
    }

    if (IsFloatingType(from) && IsIntegerType(to)) {
        if (IsUnsignedInteger(to)) {
            return ir_fcvt_to_uint(ctx->builder, value, dest_ty);
        } else {
            return ir_fcvt_to_sint(ctx->builder, value, dest_ty);
        }
    }

    if (IsPointerType(from) && IsIntegerType(to))
        return ir_ptr_to_int(ctx->builder, value, dest_ty);

    if (IsIntegerType(from) && IsPointerType(to))
        return ir_int_to_ptr(ctx->builder, value);

    return ir_reinterpret(ctx->builder, value, dest_ty);
}

static struct ir_value *codegen_offsetof_expr(struct codegen *ctx, struct OffsetOfExpr *expr)
{
    struct ir_value *result = codegen_iconst_as(ctx, expr->type, mpi_iconst64(0));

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

            result = ir_iadd_imm(ctx->builder, result, field_offset);
            type = it->field->type;
            continue;
        }

        if (it->index) {
            assert(IsArrayType(canon));
            auto arr_ty = type_container_of(canon, struct IncompleteArrayType);

            size_t elem_size = type_sizeof(ctx->ast, arr_ty->elem);
            struct ir_value *idx = codegen_expr_as(ctx, it->index, expr->type);
            struct ir_value *offset = ir_imul_imm(ctx->builder, idx, elem_size);

            result = ir_iadd(ctx->builder, result, offset);
            type = arr_ty->elem;
            continue;
        }

        unreachable();
    }

    return result;
}

struct ir_value *codegen_expr_as(struct codegen *ctx, struct Expr *expr, struct QualType *result_ty)
{
    struct ir_value *value = codegen_expr(ctx, expr);
    struct QualType *canon = type_canonical(ctx->ast, result_ty);

    if (IsArrayType(canon) || IsRecordType(canon))
        return value;

    return codegen_cast(ctx, value, expr->type, result_ty);
}

void codegen_branch_expr(struct codegen *ctx, struct Expr *base, struct ir_block *bb_true, struct ir_block *bb_false)
{
    switch (base->kind) {
    case ParenExpr: {
        auto expr = container_of(base, struct ParenExpr, expr);
        codegen_branch_expr(ctx, expr->Sub, bb_true, bb_false);
        return;
    }

    case ConstantExpr: {
        auto expr = container_of(base, struct ConstantExpr, expr);
        codegen_branch_expr(ctx, expr->Sub, bb_true, bb_false);
        return;
    }

    case GenericSelectionExpr: {
        auto expr = container_of(base, struct GenericExpr, expr);
        codegen_branch_expr(ctx, expr->selected, bb_true, bb_false);
        return;
    }

    case UnaryExpr: {
        auto expr = container_of(base, struct UnaryExpr, expr);
        if (expr->opcode == UE_LNot) {
            codegen_branch_expr(ctx, expr->Sub, bb_false, bb_true);
            return;
        }

        break;
    }

    case BinaryExpr: {
        auto expr = container_of(base, struct BinaryExpr, expr);

        struct Expr *LHS = expr->LHS;
        struct Expr *RHS = expr->RHS;
        struct QualType *LT = type_canonical(ctx->ast, LHS->type);

        switch (expr->opcode) {
        case BE_Comma:
            codegen_expr(ctx, expr->LHS);
            codegen_branch_expr(ctx, expr->RHS, bb_true, bb_false);
            return;

        case BE_LAnd: {
            struct ir_block *bb_rhs = ir_block_new(ctx->builder, 0, nullptr);
            codegen_branch_expr(ctx, expr->LHS, bb_rhs, bb_false);
            ir_block_append(ctx->builder, bb_rhs);
            codegen_branch_expr(ctx, expr->RHS, bb_true, bb_false);
            return;
        }

        case BE_LOr: {
            struct ir_block *bb_rhs = ir_block_new(ctx->builder, 0, nullptr);
            codegen_branch_expr(ctx, expr->LHS, bb_true, bb_rhs);
            ir_block_append(ctx->builder, bb_rhs);
            codegen_branch_expr(ctx, expr->RHS, bb_true, bb_false);
            return;
        }

        case BE_EQ: {
            struct ir_value *v_LHS = codegen_expr(ctx, LHS);
            struct ir_value *v_RHS = codegen_expr(ctx, RHS);

            struct ir_value *cmp;
            if (IsFloatingType(LT)) {
                cmp = ir_fcmp_eq(ctx->builder, v_LHS, v_RHS);
            } else {
                cmp = ir_icmp_eq(ctx->builder, v_LHS, v_RHS);
            }

            ir_brif(ctx->builder, cmp, bb_true, bb_false, 0, nullptr, 0, nullptr);
            return;
        }

        case BE_NE: {
            struct ir_value *v_LHS = codegen_expr(ctx, LHS);
            struct ir_value *v_RHS = codegen_expr(ctx, RHS);

            struct ir_value *cmp;
            if (IsFloatingType(LT)) {
                cmp = ir_fcmp_une(ctx->builder, v_LHS, v_RHS);
            } else {
                cmp = ir_icmp_ne(ctx->builder, v_LHS, v_RHS);
            }

            ir_brif(ctx->builder, cmp, bb_true, bb_false, 0, nullptr, 0, nullptr);
            return;
        }

        case BE_GT: {
            struct ir_value *v_LHS = codegen_expr(ctx, LHS);
            struct ir_value *v_RHS = codegen_expr(ctx, RHS);

            struct ir_value *cmp;
            if (IsFloatingType(LT)) {
                cmp = ir_fcmp_gt(ctx->builder, v_LHS, v_RHS);
            } else if (IsSignedInteger(LT)) {
                cmp = ir_icmp_sgt(ctx->builder, v_LHS, v_RHS);
            } else {
                cmp = ir_icmp_ugt(ctx->builder, v_LHS, v_RHS);
            }

            ir_brif(ctx->builder, cmp, bb_true, bb_false, 0, nullptr, 0, nullptr);
            return;
        }

        case BE_GE: {
            struct ir_value *v_LHS = codegen_expr(ctx, LHS);
            struct ir_value *v_RHS = codegen_expr(ctx, RHS);

            struct ir_value *cmp;
            if (IsFloatingType(LT)) {
                cmp = ir_fcmp_ge(ctx->builder, v_LHS, v_RHS);
            } else if (IsSignedInteger(LT)) {
                cmp = ir_icmp_sge(ctx->builder, v_LHS, v_RHS);
            } else {
                cmp = ir_icmp_uge(ctx->builder, v_LHS, v_RHS);
            }

            ir_brif(ctx->builder, cmp, bb_true, bb_false, 0, nullptr, 0, nullptr);
            return;
        }

        case BE_LT: {
            struct ir_value *v_LHS = codegen_expr(ctx, LHS);
            struct ir_value *v_RHS = codegen_expr(ctx, RHS);

            struct ir_value *cmp;
            if (IsFloatingType(LT)) {
                cmp = ir_fcmp_lt(ctx->builder, v_LHS, v_RHS);
            } else if (IsSignedInteger(LT)) {
                cmp = ir_icmp_slt(ctx->builder, v_LHS, v_RHS);
            } else {
                cmp = ir_icmp_ult(ctx->builder, v_LHS, v_RHS);
            }

            ir_brif(ctx->builder, cmp, bb_true, bb_false, 0, nullptr, 0, nullptr);
            return;
        }

        case BE_LE: {
            struct ir_value *v_LHS = codegen_expr(ctx, LHS);
            struct ir_value *v_RHS = codegen_expr(ctx, RHS);

            struct ir_value *cmp;
            if (IsFloatingType(LT)) {
                cmp = ir_fcmp_le(ctx->builder, v_LHS, v_RHS);
            } else if (IsSignedInteger(LT)) {
                cmp = ir_icmp_sle(ctx->builder, v_LHS, v_RHS);
            } else {
                cmp = ir_icmp_ule(ctx->builder, v_LHS, v_RHS);
            }

            ir_brif(ctx->builder, cmp, bb_true, bb_false, 0, nullptr, 0, nullptr);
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
        codegen_branch_expr(ctx, expr->Cond, bb_then, bb_else);

        ir_block_append(ctx->builder, bb_then);
        codegen_branch_expr(ctx, expr->LHS, bb_true, bb_false);

        ir_block_append(ctx->builder, bb_else);
        codegen_branch_expr(ctx, expr->RHS, bb_true, bb_false);
        return;
    }

    default:
        break;
    }

    struct ir_value *value = codegen_expr(ctx, base);
    struct ir_value *cond = codegen_cast_to_bool(ctx, value, base->type);
    ir_brif(ctx->builder, cond, bb_true, bb_false, 0, nullptr, 0, nullptr);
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
            return ir_ineg(ctx->builder, value);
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
        struct ir_value *value = codegen_expr(ctx, expr->Sub);
        struct ir_value *b_value = codegen_cast_to_bool(ctx, value, expr->Sub->type);
        struct ir_value *cmp = ir_icmp_eq_imm(ctx->builder, b_value, 0);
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
        struct ir_value *addr = codegen_lvalue(ctx, expr->Sub);

        if (IsPointerExpr(ctx->ast, expr->Sub)) {
            struct ir_type *pty = ir_type_ptr(ctx->module);
            struct ir_value *cur = ir_load(ctx->builder, pty, addr, 0);
            size_t size = type_sizeof(ctx->ast, GetPointeeType(ctx->ast, expr->Sub->type));
            struct mpi mpi_offset = mpi_iconst64(is_inc ? size : -size);
            struct ir_value *offset = codegen_iconst_as(ctx, GetLongLongType(ctx->ast), mpi_offset);
            struct ir_value *next = ir_ptradd(ctx->builder, cur, offset);
            ir_store(ctx->builder, pty, addr, next, 0);
            return (expr->opcode == UE_PostInc || expr->opcode == UE_PostDec) ? cur : next;
        } else {
            struct ir_type *type = codegen_type(ctx, expr->Sub->type);
            struct ir_value *cur = ir_load(ctx->builder, type, addr, 0);
            struct ir_value *next = is_inc ? ir_iadd_imm(ctx->builder, cur, 1) : ir_isub_imm(ctx->builder, cur, 1);
            ir_store(ctx->builder, type, addr, next, 0);
            return (expr->opcode == UE_PostInc || expr->opcode == UE_PostDec) ? cur : next;
        }
    }

    default:
        unreachable();
    }
}

static struct ir_value *codegen_binary(struct codegen *ctx, struct BinaryExpr *expr)
{
    struct Expr *LHS = expr->LHS;
    struct Expr *RHS = expr->RHS;

    struct QualType *LT = type_canonical(ctx->ast, LHS->type);
    struct QualType *RT = type_canonical(ctx->ast, RHS->type);
    struct QualType *result_ty = type_canonical(ctx->ast, expr->type);

    if (expr->opcode == BE_Assign) {
        if (IsAggregateType(LT)) {
            struct ir_value *addr = codegen_lvalue(ctx, LHS);
            codegen_aggregate_expr(ctx, LHS->type, RHS, addr);
            return addr;
        } else {
            struct ir_value *v_RHS = codegen_expr(ctx, RHS);
            struct ir_value *addr = codegen_lvalue(ctx, LHS);
            codegen_store(ctx, LHS->type, addr, v_RHS);
            return v_RHS;
        }
    }

    if (expr->opcode == BE_Comma) {
        codegen_expr(ctx, LHS);
        return codegen_expr(ctx, RHS);
    }

    if (expr->opcode == BE_LAnd || expr->opcode == BE_LOr) {
        assert(!IsVoidType(result_ty));

        struct ir_block *bb_true = ir_block_new(ctx->builder, 0, nullptr);
        struct ir_block *bb_false = ir_block_new(ctx->builder, 0, nullptr);
        codegen_branch_expr(ctx, &expr->expr, bb_true, bb_false);

        struct ir_type *ty_bool = ir_type_i1(ctx->module);
        struct ir_block *bb_next = ir_block_new(ctx->builder, 1, &ty_bool);

        ir_block_append(ctx->builder, bb_true);
        struct ir_value *v_true = ir_iconst(ctx->builder, ty_bool, mpi_iconst64(1));
        ir_br(ctx->builder, bb_next, 1, &v_true);

        ir_block_append(ctx->builder, bb_false);
        struct ir_value *v_false = ir_iconst(ctx->builder, ty_bool, mpi_iconst64(0));
        ir_br(ctx->builder, bb_next, 1, &v_false);

        ir_block_append(ctx->builder, bb_next);
        struct ir_value *result = ir_block_param(ctx->builder, bb_next, 0);
        return ir_uextend(ctx->builder, result, codegen_type(ctx, result_ty));
    }

    switch (expr->opcode) {
    case BE_Add:
        if (IsPointerExpr(ctx->ast, LHS) && IsIntegerExpr(ctx->ast, RHS)) {
            struct ir_value *base = codegen_expr(ctx, LHS);
            struct ir_value *idx = codegen_expr(ctx, RHS);

            size_t size = type_sizeof(ctx->ast, GetPointeeType(ctx->ast, LT));
            struct ir_value *offset = ir_imul_imm(ctx->builder, idx, size);
            return ir_ptradd(ctx->builder, base, offset);
        } else if (IsIntegerExpr(ctx->ast, LHS) && IsPointerExpr(ctx->ast, RHS)) {
            struct ir_value *base = codegen_expr(ctx, RHS);
            struct ir_value *idx = codegen_expr(ctx, LHS);

            size_t size = type_sizeof(ctx->ast, GetPointeeType(ctx->ast, RT));
            struct ir_value *offset = ir_imul_imm(ctx->builder, idx, size);
            return ir_ptradd(ctx->builder, base, offset);
        } else {
            struct ir_value *v_LHS = codegen_expr(ctx, LHS);
            struct ir_value *v_RHS = codegen_expr(ctx, RHS);

            if (IsIntegerType(result_ty))
                return ir_iadd(ctx->builder, v_LHS, v_RHS);
            else
                return ir_fadd(ctx->builder, v_LHS, v_RHS);
        }

    case BE_Sub:
        if (IsPointerExpr(ctx->ast, LHS) && IsIntegerExpr(ctx->ast, RHS)) {
            size_t size = type_sizeof(ctx->ast, GetPointeeType(ctx->ast, LT));
            struct ir_value *rhs = codegen_expr(ctx, RHS);
            struct ir_value *base = codegen_expr(ctx, LHS);
            struct ir_value *idx = ir_ineg(ctx->builder, rhs);
            struct ir_value *offset = ir_imul_imm(ctx->builder, idx, size);
            return ir_ptradd(ctx->builder, base, offset);
        } else if (IsPointerExpr(ctx->ast, LHS) && IsPointerExpr(ctx->ast, RHS)) {
            struct ir_value *v_LHS = codegen_expr_as(ctx, LHS, result_ty);
            struct ir_value *v_RHS = codegen_expr_as(ctx, RHS, result_ty);
            struct ir_value *diff = ir_isub(ctx->builder, v_LHS, v_RHS);

            struct QualType *pointee = GetPointeeType(ctx->ast, LT);
            assert(type_unqual_equals(ctx->ast, LT, RT) && "pointer types must be compatible");

            size_t elem_size = type_sizeof(ctx->ast, pointee);
            assert(elem_size && "arithmetic on a pointer to an incomplete type");

            if (elem_size != 1) {
                diff = ir_sdiv_imm(ctx->builder, diff, elem_size);
            }

            return diff;
        } else {
            struct ir_value *v_LHS = codegen_expr(ctx, LHS);
            struct ir_value *v_RHS = codegen_expr(ctx, RHS);

            if (IsIntegerType(result_ty))
                return ir_isub(ctx->builder, v_LHS, v_RHS);
            else
                return ir_fsub(ctx->builder, v_LHS, v_RHS);
        }

    case BE_Mul: {
        struct ir_value *v_LHS = codegen_expr(ctx, LHS);
        struct ir_value *v_RHS = codegen_expr(ctx, RHS);

        if (IsIntegerType(result_ty))
            return ir_imul(ctx->builder, v_LHS, v_RHS);
        else
            return ir_fmul(ctx->builder, v_LHS, v_RHS);
    }

    case BE_Div: {
        struct ir_value *v_LHS = codegen_expr(ctx, LHS);
        struct ir_value *v_RHS = codegen_expr(ctx, RHS);

        if (IsFloatingType(result_ty)) {
            return ir_fdiv(ctx->builder, v_LHS, v_RHS);
        } else if (IsSignedInteger(result_ty)) {
            return ir_sdiv(ctx->builder, v_LHS, v_RHS);
        } else {
            return ir_udiv(ctx->builder, v_LHS, v_RHS);
        }
    }

    case BE_Rem: {
        struct ir_value *v_LHS = codegen_expr(ctx, LHS);
        struct ir_value *v_RHS = codegen_expr(ctx, RHS);

        if (IsSignedInteger(result_ty)) {
            return ir_srem(ctx->builder, v_LHS, v_RHS);
        } else {
            return ir_urem(ctx->builder, v_LHS, v_RHS);
        }
    }

    case BE_And: {
        struct ir_value *v_LHS = codegen_expr(ctx, LHS);
        struct ir_value *v_RHS = codegen_expr(ctx, RHS);
        return ir_band(ctx->builder, v_LHS, v_RHS);
    }

    case BE_Or: {
        struct ir_value *v_LHS = codegen_expr(ctx, LHS);
        struct ir_value *v_RHS = codegen_expr(ctx, RHS);
        return ir_bor(ctx->builder, v_LHS, v_RHS);
    }

    case BE_Xor: {
        struct ir_value *v_LHS = codegen_expr(ctx, LHS);
        struct ir_value *v_RHS = codegen_expr(ctx, RHS);
        return ir_bxor(ctx->builder, v_LHS, v_RHS);
    }

    case BE_Shl: {
        struct ir_value *v_LHS = codegen_expr(ctx, LHS);
        struct ir_value *v_RHS = codegen_expr_as(ctx, RHS, result_ty);
        return ir_ishl(ctx->builder, v_LHS, v_RHS);
    }

    case BE_Shr: {
        struct ir_value *v_LHS = codegen_expr(ctx, LHS);
        struct ir_value *v_RHS = codegen_expr_as(ctx, RHS, result_ty);

        if (IsSignedInteger(result_ty)) {
            return ir_sshr(ctx->builder, v_LHS, v_RHS);
        } else {
            return ir_ushr(ctx->builder, v_LHS, v_RHS);
        }
    }

    case BE_EQ: {
        struct ir_value *v_LHS = codegen_expr(ctx, LHS);
        struct ir_value *v_RHS = codegen_expr(ctx, RHS);

        struct ir_value *cmp;
        if (IsFloatingType(LT)) {
            cmp = ir_fcmp_eq(ctx->builder, v_LHS, v_RHS);
        } else {
            cmp = ir_icmp_eq(ctx->builder, v_LHS, v_RHS);
        }

        return ir_uextend(ctx->builder, cmp, codegen_type(ctx, result_ty));
    }

    case BE_NE: {
        struct ir_value *v_LHS = codegen_expr(ctx, LHS);
        struct ir_value *v_RHS = codegen_expr(ctx, RHS);

        struct ir_value *cmp;
        if (IsFloatingType(LT)) {
            cmp = ir_fcmp_une(ctx->builder, v_LHS, v_RHS);
        } else {
            cmp = ir_icmp_ne(ctx->builder, v_LHS, v_RHS);
        }

        return ir_uextend(ctx->builder, cmp, codegen_type(ctx, result_ty));
    }

    case BE_GT: {
        struct ir_value *v_LHS = codegen_expr(ctx, LHS);
        struct ir_value *v_RHS = codegen_expr(ctx, RHS);

        struct ir_value *cmp;
        if (IsFloatingType(LT)) {
            cmp = ir_fcmp_gt(ctx->builder, v_LHS, v_RHS);
        } else if (IsSignedInteger(LT)) {
            cmp = ir_icmp_sgt(ctx->builder, v_LHS, v_RHS);
        } else {
            cmp = ir_icmp_ugt(ctx->builder, v_LHS, v_RHS);
        }

        return ir_uextend(ctx->builder, cmp, codegen_type(ctx, result_ty));
    }

    case BE_GE: {
        struct ir_value *v_LHS = codegen_expr(ctx, LHS);
        struct ir_value *v_RHS = codegen_expr(ctx, RHS);

        struct ir_value *cmp;
        if (IsFloatingType(LT)) {
            cmp = ir_fcmp_ge(ctx->builder, v_LHS, v_RHS);
        } else if (IsSignedInteger(LT)) {
            cmp = ir_icmp_sge(ctx->builder, v_LHS, v_RHS);
        } else {
            cmp = ir_icmp_uge(ctx->builder, v_LHS, v_RHS);
        }

        return ir_uextend(ctx->builder, cmp, codegen_type(ctx, result_ty));
    }

    case BE_LT: {
        struct ir_value *v_LHS = codegen_expr(ctx, LHS);
        struct ir_value *v_RHS = codegen_expr(ctx, RHS);

        struct ir_value *cmp;
        if (IsFloatingType(LT)) {
            cmp = ir_fcmp_lt(ctx->builder, v_LHS, v_RHS);
        } else if (IsSignedInteger(LT)) {
            cmp = ir_icmp_slt(ctx->builder, v_LHS, v_RHS);
        } else {
            cmp = ir_icmp_ult(ctx->builder, v_LHS, v_RHS);
        }

        return ir_uextend(ctx->builder, cmp, codegen_type(ctx, result_ty));
    }

    case BE_LE: {
        struct ir_value *v_LHS = codegen_expr(ctx, LHS);
        struct ir_value *v_RHS = codegen_expr(ctx, RHS);

        struct ir_value *cmp;
        if (IsFloatingType(LT)) {
            cmp = ir_fcmp_le(ctx->builder, v_LHS, v_RHS);
        } else if (IsSignedInteger(LT)) {
            cmp = ir_icmp_sle(ctx->builder, v_LHS, v_RHS);
        } else {
            cmp = ir_icmp_ule(ctx->builder, v_LHS, v_RHS);
        }

        return ir_uextend(ctx->builder, cmp, codegen_type(ctx, result_ty));
    }

    default:
        unreachable();
    }
}

static struct ir_value *codegen_compound_assign(struct codegen *ctx, struct CompoundAssignExpr *expr)
{
    struct Expr *LHS = expr->LHS;
    struct Expr *RHS = expr->RHS;
    struct QualType *result_ty = type_canonical(ctx->ast, expr->ComputeResultTy);

    struct ir_value *addr = codegen_lvalue(ctx, LHS);
    struct ir_type *orig_emit_ty = codegen_type(ctx, LHS->type);
    struct ir_value *cur = ir_load(ctx->builder, orig_emit_ty, addr, 0);

    if (IsPointerType(result_ty)) {
        assert((expr->opcode == BE_AddAssign || expr->opcode == BE_SubAssign) && "invalid pointer compound assignment");

        struct ir_value *base_ptr = codegen_cast(ctx, cur, LHS->type, expr->ComputeLHSTy);
        struct QualType *pointee = GetPointeeType(ctx->ast, result_ty);

        struct ir_value *offset = codegen_expr(ctx, RHS);
        if (expr->opcode == BE_SubAssign) {
            offset = ir_ineg(ctx->builder, offset);
        }

        size_t size = type_sizeof(ctx->ast, pointee);
        struct ir_value *byte_offset = ir_imul_imm(ctx->builder, offset, size);

        struct ir_value *next = ir_ptradd(ctx->builder, base_ptr, byte_offset);
        struct ir_value *stored = codegen_cast(ctx, next, expr->ComputeLHSTy, LHS->type);
        ir_store(ctx->builder, orig_emit_ty, addr, stored, 0);
        return stored;
    }

    struct ir_value *lhs_compute = codegen_cast(ctx, cur, LHS->type, expr->ComputeLHSTy);
    struct ir_value *lhs_value = codegen_cast(ctx, lhs_compute, expr->ComputeLHSTy, result_ty);

    struct ir_value *rhs_value = codegen_expr(ctx, RHS);
    rhs_value = codegen_cast(ctx, rhs_value, RHS->type, result_ty);

    struct ir_value *result = nullptr;
    bool is_float = IsFloatingType(result_ty);

    switch (expr->opcode) {
    case BE_MulAssign:
        result = is_float ? ir_fmul(ctx->builder, lhs_value, rhs_value) : ir_imul(ctx->builder, lhs_value, rhs_value);
        break;

    case BE_DivAssign:
        if (is_float) {
            result = ir_fdiv(ctx->builder, lhs_value, rhs_value);
        } else if (IsSignedInteger(result_ty)) {
            result = ir_sdiv(ctx->builder, lhs_value, rhs_value);
        } else {
            result = ir_udiv(ctx->builder, lhs_value, rhs_value);
        }
        break;

    case BE_RemAssign:
        if (IsSignedInteger(result_ty)) {
            result = ir_srem(ctx->builder, lhs_value, rhs_value);
        } else {
            result = ir_urem(ctx->builder, lhs_value, rhs_value);
        }
        break;

    case BE_AddAssign:
        result = is_float ? ir_fadd(ctx->builder, lhs_value, rhs_value) : ir_iadd(ctx->builder, lhs_value, rhs_value);
        break;

    case BE_SubAssign:
        result = is_float ? ir_fsub(ctx->builder, lhs_value, rhs_value) : ir_isub(ctx->builder, lhs_value, rhs_value);
        break;

    case BE_ShlAssign:
        result = ir_ishl(ctx->builder, lhs_value, rhs_value);
        break;

    case BE_ShrAssign:
        if (IsSignedInteger(result_ty)) {
            result = ir_sshr(ctx->builder, lhs_value, rhs_value);
        } else {
            result = ir_ushr(ctx->builder, lhs_value, rhs_value);
        }
        break;

    case BE_AndAssign:
        result = ir_band(ctx->builder, lhs_value, rhs_value);
        break;

    case BE_XorAssign:
        result = ir_bxor(ctx->builder, lhs_value, rhs_value);
        break;

    case BE_OrAssign:
        result = ir_bor(ctx->builder, lhs_value, rhs_value);
        break;

    default:
        unreachable();
    }

    result = codegen_cast(ctx, result, result_ty, LHS->type);
    ir_store(ctx->builder, orig_emit_ty, addr, result, 0);

    return result;
}

static inline struct ir_value *va_arg_sysv_from_memory(struct codegen *ctx, struct ir_value *ap, struct QualType *canon,
                                                       size_t ty_size)
{
    struct ir_builder *builder = ctx->builder;
    struct ir_type *ty_ptr = ir_type_ptr(ctx->module);

    struct ir_value *overflow_arg_area_ptr = codegen_ptradd_imm(ctx, ap, 8);
    struct ir_value *overflow_arg_area = ir_load(builder, ty_ptr, overflow_arg_area_ptr, 0);

    size_t align = type_alignof(ctx->ast, canon);
    if (align > 8) {
        overflow_arg_area = codegen_ptradd_imm(ctx, overflow_arg_area, align - 1);
        struct ir_value *mask = codegen_iconst_as(ctx, GetLongLongType(ctx->ast), mpi_iconst64(-align));
        overflow_arg_area = ir_ptrmask(ctx->builder, overflow_arg_area, mask);
    }

    struct ir_value *next_overflow_arg_area = codegen_ptradd_imm(ctx, overflow_arg_area, ty_size);
    ir_store(builder, ty_ptr, overflow_arg_area_ptr, next_overflow_arg_area, 0);
    return overflow_arg_area;
}

static struct ir_value *va_arg_sysv(struct codegen *ctx, struct ir_value *ap, struct QualType *result_ty)
{
    result_ty = type_canonical(ctx->ast, result_ty);
    size_t ty_size = type_sizeof(ctx->ast, result_ty);

    struct abi_argument abi;
    codegen_classify_argument(ctx, result_ty, &abi);

    struct ir_builder *builder = ctx->builder;
    struct ir_type *ty_i32 = ir_type_i32(ctx->module);
    struct ir_type *ty_f64 = ir_type_f64(ctx->module);
    struct ir_type *ty_ptr = ir_type_ptr(ctx->module);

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
        gp_offset = ir_load(builder, ty_i32, gp_offset_p, 0);
        b_inregs = ir_icmp_ule_imm(builder, gp_offset, 48 - needed_int * 8);
    }

    if (needed_sse) {
        fp_offset_p = codegen_ptradd_imm(ctx, ap, 4);
        fp_offset = ir_load(builder, ty_i32, fp_offset_p, 0);
        struct ir_value *b_infp = ir_icmp_ule_imm(builder, fp_offset, 176 - needed_sse * 16);
        b_inregs = b_inregs ? ir_band(builder, b_inregs, b_infp) : b_infp;
    }

    struct ir_block *bb_inreg = ir_block_new(builder, 0, nullptr);
    struct ir_block *bb_inmem = ir_block_new(builder, 0, nullptr);
    struct ir_block *bb_next = ir_block_new(builder, 1, &ty_ptr);
    ir_brif(builder, b_inregs, bb_inreg, bb_inmem, 0, nullptr, 0, nullptr);

    ir_block_append(builder, bb_inreg);
    struct ir_value *reg_save_area = ir_load(builder, ty_ptr, ap, 16);
    struct ir_value *reg_addr = nullptr;

    if (needed_int && needed_sse) {
        struct ir_type *alloca_ty = codegen_type(ctx, result_ty);
        reg_addr = ir_alloca(builder, alloca_ty);

        struct ir_value *gp_addr = ir_ptradd(builder, reg_save_area, gp_offset);
        struct ir_value *fp_addr = ir_ptradd(builder, reg_save_area, fp_offset);

        bool gp_first = abi.gp_first;
        struct ir_value *src1_ptr = gp_first ? gp_addr : fp_addr;
        struct ir_value *src2_ptr = gp_first ? fp_addr : gp_addr;

        struct ir_value *src1 = ir_load(builder, abi.types[0], src1_ptr, 0);
        struct ir_value *dst1 = codegen_ptradd_imm(ctx, reg_addr, abi.offsets[0]);
        ir_store(builder, abi.types[0], dst1, src1, 0);

        struct ir_value *src2 = ir_load(builder, abi.types[1], src2_ptr, 0);
        struct ir_value *dst2 = codegen_ptradd_imm(ctx, reg_addr, abi.offsets[1]);
        ir_store(builder, abi.types[1], dst2, src2, 0);
    } else if (needed_sse == 2) {
        struct ir_type *alloca_ty = codegen_type(ctx, result_ty);
        reg_addr = ir_alloca(builder, alloca_ty);

        struct ir_value *src1_ptr = ir_ptradd(builder, reg_save_area, fp_offset);
        struct ir_value *src2_ptr = codegen_ptradd_imm(ctx, src1_ptr, 16);

        struct ir_value *src1 = ir_load(builder, ty_f64, src1_ptr, 0);
        struct ir_value *dst1 = codegen_ptradd_imm(ctx, reg_addr, 0);
        ir_store(builder, ty_f64, dst1, src1, 0);

        struct ir_value *src2 = ir_load(builder, ty_f64, src2_ptr, 0);
        struct ir_value *dst2 = codegen_ptradd_imm(ctx, reg_addr, 8);
        ir_store(builder, ty_f64, dst2, src2, 0);
    } else if (needed_int) {
        reg_addr = ir_ptradd(builder, reg_save_area, gp_offset);
    } else {
        assert(needed_sse == 1);
        reg_addr = ir_ptradd(builder, reg_save_area, fp_offset);
    }

    if (needed_int) {
        struct ir_value *next_gp = ir_iadd_imm(builder, gp_offset, needed_int * 8);
        ir_store(builder, ty_i32, gp_offset_p, next_gp, 0);
    }

    if (needed_sse) {
        struct ir_value *next_fp = ir_iadd_imm(builder, fp_offset, needed_sse * 16);
        ir_store(builder, ty_i32, fp_offset_p, next_fp, 0);
    }
    ir_br(builder, bb_next, 1, &reg_addr);

    ir_block_append(builder, bb_inmem);
    struct ir_value *overflow_arg_area = va_arg_sysv_from_memory(ctx, ap, result_ty, ty_size);
    ir_br(builder, bb_next, 1, &overflow_arg_area);

    ir_block_append(builder, bb_next);
    struct ir_value *addr = ir_block_param(builder, bb_next, 0);
    return codegen_load(ctx, result_ty, addr);
}

static struct ir_value *va_arg_aapcs64(struct codegen *ctx, struct ir_value *ap, struct QualType *result_ty)
{
    result_ty = type_canonical(ctx->ast, result_ty);
    size_t ty_size = type_sizeof(ctx->ast, result_ty);

    struct abi_argument abi;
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
    struct ir_value *reg_offs = ir_load(builder, ty_i32, reg_offs_ptr, 0);
    struct ir_value *b_overflow = ir_icmp_sge_imm(builder, reg_offs, 0);
    ir_brif(builder, b_overflow, bb_overflow, bb_reg_step, 0, nullptr, 0, nullptr);

    ir_block_append(builder, bb_reg_step);
    struct ir_value *next_reg_offs = ir_iadd_imm(builder, reg_offs, reg_step);
    ir_store(builder, ty_i32, reg_offs_ptr, next_reg_offs, 0);
    struct ir_value *b_register = ir_icmp_sle_imm(builder, next_reg_offs, 0);
    ir_brif(builder, b_register, bb_register, bb_overflow, 0, nullptr, 0, nullptr);

    ir_block_append(builder, bb_register);
    struct ir_value *reg_top = ir_load(builder, ty_ptr, ap, reg_top_offset);
    struct ir_value *register_addr = ir_ptradd(builder, reg_top, reg_offs);

    if (is_hfa && num_member > 1) {
        size_t member_size = type_sizeof(ctx->ast, member);
        struct ir_type *member_ty = codegen_type(ctx, member);
        struct ir_type *arr_ty = ir_type_array(ctx->module, num_member, member_ty);
        struct ir_value *result = ir_alloca(builder, arr_ty);

        for (size_t i = 0; i < num_member; i++) {
            struct ir_value *src = codegen_ptradd_imm(ctx, register_addr, i * 16);
            struct ir_value *dst = codegen_ptradd_imm(ctx, result, i * member_size);
            struct ir_value *value = ir_load(builder, member_ty, src, 0);
            ir_store(builder, member_ty, dst, value, 0);
        }

        ir_br(builder, bb_next, 1, &result);
    } else {
        ir_br(builder, bb_next, 1, &register_addr);
    }

    ir_block_append(builder, bb_overflow);
    struct ir_value *stack_ptr = codegen_ptradd_imm(ctx, ap, 0);
    struct ir_value *stack = ir_load(builder, ty_ptr, stack_ptr, 0);
    struct ir_value *next_stack = codegen_ptradd_imm(ctx, stack, aligned(ty_size, 8));
    ir_store(builder, ty_ptr, stack_ptr, next_stack, 0);
    ir_br(builder, bb_next, 1, &stack);

    ir_block_append(builder, bb_next);
    struct ir_value *addr = ir_block_param(builder, bb_next, 0);

    if (abi.kind == ABI_ARGUMENT_INDIRECT) {
        addr = ir_load(builder, ty_ptr, addr, 0);
    }

    return codegen_load(ctx, result_ty, addr);
}

static struct ir_value *va_arg_aapcs64_darwin(struct codegen *ctx, struct ir_value *ap, struct QualType *result_ty)
{
    struct ir_builder *builder = ctx->builder;
    struct ir_type *ty_ptr = ir_type_ptr(ctx->module);

    struct ir_value *ap_next;
    struct ir_value *stack = ir_load(builder, ty_ptr, ap, 0);

    size_t ty_size = type_sizeof(ctx->ast, result_ty);
    if (ty_size > 16) {
        ap_next = codegen_ptradd_imm(ctx, stack, 8);
    } else {
        size_t ty_aligned = aligned(ty_size, 8);
        ap_next = codegen_ptradd_imm(ctx, stack, ty_aligned);
    }

    ir_store(builder, ty_ptr, ap, ap_next, 0);

    struct abi_argument abi;
    codegen_classify_argument(ctx, result_ty, &abi);

    if (abi.kind == ABI_ARGUMENT_INDIRECT) {
        struct ir_value *addr = ir_load(builder, ty_ptr, stack, 0);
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
    ir_memcpy(builder, dst_v, src_v, size_valist);
}

static size_t codegen_arguments(struct codegen *ctx, struct CallExpr *expr, struct ir_value ***args,
                                struct ir_type ***byvals, bool **noundefs)
{
    size_t num_args = 0;
    size_t capacity = list_count_nodes(&expr->args) * 4;

    *args = arena_bump(&ctx->arena, capacity * sizeof(**args));
    *byvals = arena_bump(&ctx->arena, capacity * sizeof(**byvals));
    *noundefs = arena_bump(&ctx->arena, capacity * sizeof(**noundefs));

    struct Expr *it;
    list_for_each_entry (it, &expr->args, node) {
        codegen_argument_load(ctx, it, *args, *byvals, *noundefs, &num_args);
    }

    return num_args;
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
        return codegen_expr(ctx, expr->Sub);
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
        return codegen_iconst_as(ctx, expr->type, mpi_iconst64(value));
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
        return codegen_iconst_as(ctx, expr->type, mpi_iconst64(expr->val));
    }

    case CharacterLiteral: {
        auto expr = container_of(base, struct CharacterLiteral, expr);
        return codegen_iconst_as(ctx, expr->type, mpi_iconst64(expr->val));
    }

    case FloatingLiteral: {
        auto expr = container_of(base, struct FloatingLiteral, expr);
        return codegen_fconst_as(ctx, expr->val, expr->type);
    }

    case NullptrLiteralExpr: {
        struct mpi mpi_zero = mpi_iconst64(0);
        struct ir_value *zero = ir_iconst(ctx->builder, ir_type_i64(ctx->module), mpi_zero);
        return ir_int_to_ptr(ctx->builder, zero);
    }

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
        return codegen_iconst_as(ctx, expr->type, expr->val);
    }

    case ConditionalExpr: {
        auto expr = container_of(base, struct ConditionalExpr, expr);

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

        codegen_branch_expr(ctx, expr->Cond, bb_then, bb_else);

        ir_block_append(ctx->builder, bb_then);
        struct ir_value *lhs = codegen_expr_as(ctx, expr->LHS, expr->type);
        ir_br(ctx->builder, bb_next, !is_void, !is_void ? &lhs : nullptr);

        ir_block_append(ctx->builder, bb_else);
        struct ir_value *rhs = codegen_expr_as(ctx, expr->RHS, expr->type);
        ir_br(ctx->builder, bb_next, !is_void, !is_void ? &rhs : nullptr);

        ir_block_append(ctx->builder, bb_next);
        return !is_void ? ir_block_param(ctx->builder, bb_next, 0) : nullptr;
    }

    case DeclRefExpr: {
        auto expr = container_of(base, struct DeclRefExpr, expr);

        struct ValueDecl *decl = expr->decl;
        if (decl->kind == VarDecl) {
            auto var_decl = container_of(decl, struct VarDecl, vdecl);

            struct ir_value *addr = codegen_get_value(ctx, &decl->decl);
            if (!addr) {
                struct ir_global *global = codegen_get_or_create_global(ctx, var_decl);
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
            return codegen_iconst_as(ctx, enum_const->type, ival->value);
        }

        unreachable();
    }

    case ArraySubscriptExpr: {
        auto expr = container_of(base, struct ArraySubscriptExpr, expr);
        struct QualType *LT = type_canonical(ctx->ast, expr->LHS->type);

        struct ir_value *idx = codegen_expr(ctx, expr->RHS);
        if (IsPointerType(LT)) {
            struct QualType *pointee = GetPointeeType(ctx->ast, LT);

            size_t size = type_sizeof(ctx->ast, pointee);
            struct ir_value *offset = ir_imul_imm(ctx->builder, idx, size);

            struct ir_value *base = codegen_expr(ctx, expr->LHS);
            struct ir_value *addr = ir_ptradd(ctx->builder, base, offset);

            return codegen_load(ctx, pointee, addr);
        } else {
            assert(IsConstantArrayType(LT));
            auto arr_ty = type_container_of(LT, struct ConstantArrayType);

            size_t size = type_sizeof(ctx->ast, arr_ty->elem);
            struct ir_value *offset = ir_imul_imm(ctx->builder, idx, size);

            struct ir_value *base = codegen_lvalue(ctx, expr->LHS);
            struct ir_value *addr = ir_ptradd(ctx->builder, base, offset);

            return codegen_load(ctx, arr_ty->elem, addr);
        }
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

        struct QualType *canon = type_canonical(ctx->ast, expr->callee->type);
        if (IsPointerType(canon)) {
            struct QualType *pointee = GetPointeeType(ctx->ast, canon);
            canon = type_canonical(ctx->ast, pointee);
        }

        assert(IsFunctionProtoType(canon));
        auto proto_ty = type_container_of(canon, struct FunctionProtoType);

        bool *noundefs = nullptr;
        struct ir_type **byval_tys = nullptr;

        struct ir_value **args = nullptr;
        size_t num_args = codegen_arguments(ctx, expr, &args, &byval_tys, &noundefs);

        if (expr->callee->kind == DeclRefExpr) {
            auto deref = container_of(expr->callee, struct DeclRefExpr, expr);
            if (deref->decl->kind == FunctionDecl) {
                auto fn_decl = container_of(deref->decl, struct FunctionDecl, decl);
                struct ir_function *fn = codegen_get_or_create_function(ctx, fn_decl);
                return codegen_call(ctx, proto_ty, fn, num_args, args, byval_tys, noundefs);
            }
        }

        struct ir_value *callee = codegen_expr(ctx, expr->callee);
        return codegen_call_indirect(ctx, proto_ty, callee, num_args, args, byval_tys, noundefs);
    }

    default:
        unreachable();
    }
}

static struct ir_const *codegen_constexpr_as(struct codegen *ctx, struct APValue *val, struct QualType *dest_ty)
{
    switch (val->kind) {
    case APV_Invalid:
        unreachable();

    case APV_Int: {
        auto ival = container_of(val, struct APInt, base);
        if (!mpi_sign(ival->value)) {
            return codegen_constzero(ctx, dest_ty);
        } else {
            return ir_module_iconst(ctx->module, codegen_type(ctx, dest_ty), ival->value);
        }
    }

    case APV_Float: {
        auto fval = container_of(val, struct APFloat, base);
        return ir_module_fconst(ctx->module, codegen_type(ctx, dest_ty), fval->val);
    }

    case APV_Array: {
        auto array_v = container_of(val, struct APArray, base);
        struct QualType *elem_ty = GetElementType(ctx->ast, dest_ty);

        size_t num_elem = list_count_nodes(&array_v->elems);
        struct ir_const **elems = arena_bump(&ctx->arena, num_elem * sizeof(struct ir_const *));

        size_t i = 0;
        struct APValue *it;

        list_for_each_entry (it, &array_v->elems, node) {
            elems[i++] = codegen_constexpr_as(ctx, it, elem_ty);
        }

        struct ir_type *arr_ty = ir_type_array(ctx->module, num_elem, codegen_type(ctx, elem_ty));
        struct ir_const *arr = ir_module_array(ctx->module, arr_ty, num_elem, elems);

        struct QualType *canon = type_canonical(ctx->ast, dest_ty);
        if (IsPointerType(canon)) {
            static int num_array;
            const char *sym = fcc_aprintf(&ctx->arena, ".const.arr.%d", num_array++);

            struct ir_global *global = ir_module_global(ctx->module, sym, arr_ty, arr, IR_LINKAGE_LOCAL, true);
            return ir_module_global_addr(ctx->module, global);
        }

        return arr;
    }

    case APV_Union: {
        auto union_v = container_of(val, struct APUnion, base);

        struct QualType *canon = type_canonical(ctx->ast, dest_ty);
        assert(IsRecordType(canon));

        auto record_ty = type_container_of(canon, struct RecordType);
        struct Redecl *redecl = redecl_definition(&record_ty->decl->redecl);
        auto record = container_of(redecl, struct RecordDecl, redecl);
        assert(record->is_union);

        struct FieldDecl *field = union_v->field;
        if (!field) {
            field = codegen_union_field(ctx, record);
            struct ir_const *field_v = codegen_constzero(ctx, field->type);
            return codegen_union(ctx, record_ty, field, field_v);
        } else {
            struct ir_const *field_v = codegen_constexpr_as(ctx, union_v->value, field->type);
            return codegen_union(ctx, record_ty, field, field_v);
        }
    }

    case APV_Struct: {
        auto struct_v = container_of(val, struct APStruct, base);

        struct QualType *canon = type_canonical(ctx->ast, dest_ty);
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
                fields[i++] = codegen_constexpr_as(ctx, field, decl->type);
                field = list_next_entry(field, node);
            }
        }

        return ir_module_struct(ctx->module, codegen_type(ctx, dest_ty), i, fields);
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

struct ir_const *codegen_constexpr(struct codegen *ctx, struct Expr *expr)
{
    struct APValue *val = expr_evaluate(ctx->ast, expr);
    return codegen_constexpr_as(ctx, val, expr->type);
}
