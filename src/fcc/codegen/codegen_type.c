#include "codegen_type.h"

#include <assert.h>

static struct FieldDecl *codegen_union_field(struct codegen *ctx, struct RecordDecl *decl)
{
    size_t field_size = 0;
    struct FieldDecl *found = nullptr;

    struct ValueDecl *it = nullptr;
    while ((it = record_next(it, decl))) {
        if (it->kind != FieldDecl)
            continue;

        auto field = container_of(it, struct FieldDecl, vdecl);
        size_t size = type_sizeof(ctx->ast, field->type);
        size_t align = decl_alignof(ctx->ast, it);

        size_t size_aligned = aligned(size, align);
        if (found == nullptr || size_aligned > field_size) {
            found = field;
            field_size = size_aligned;
        }
    }

    return found;
}

static struct ir_type *codegen_bitint_type(struct codegen *ctx, size_t width)
{
    switch (width) {
    case 1:
        return ir_type_i1(ctx->module);
    case 8:
        return ir_type_i8(ctx->module);
    case 16:
        return ir_type_i16(ctx->module);
    case 32:
        return ir_type_i32(ctx->module);
    case 64:
        return ir_type_i64(ctx->module);
    case 128:
        return ir_type_i128(ctx->module);
    default:
        report_fatal_error(ctx->ast->report, "_BitInt(%zu) not supported", width);
    }
}

struct ir_type *codegen_union_type(struct codegen *ctx, struct RecordType *union_ty, struct FieldDecl *field,
                                   const char *name)
{
    struct Redecl *redecl = redecl_definition(&union_ty->decl->redecl);
    auto record = container_of(redecl, struct RecordDecl, redecl);
    assert(record->is_union);

    size_t union_size = type_sizeof(ctx->ast, CreateRecordType(ctx->ast, union_ty->decl));
    if (field == nullptr) {
        field = codegen_union_field(ctx, record);
    }

    size_t field_size = type_sizeof(ctx->ast, field->type);
    struct ir_type *fields[2] = {codegen_memory_type(ctx, field->type)};

    size_t num_fields = 1;
    if (union_size > field_size) {
        size_t pad = union_size - field_size;
        fields[num_fields++] = ir_type_array(ctx->module, pad, ir_type_i8(ctx->module));
    }

    return ir_type_struct(ctx->module, name, num_fields, fields);
}

static struct ir_type *codegen_record_union_type(struct codegen *ctx, struct RecordType *union_ty,
                                                 struct RecordDecl *decl)
{
    const char *name;
    if (!sv_empty(decl->symbol)) {
        name = fcc_aprintf(&ctx->arena, "union.%S", decl->symbol);
    } else {
        static size_t num_union;
        name = fcc_aprintf(&ctx->arena, "union.anoy.%zu", num_union++);
    }

    struct ir_type *cached = codegen_get_type(ctx, &decl->decl);
    if (cached)
        return cached;

    struct ir_type *new = codegen_union_type(ctx, union_ty, nullptr, name);
    codegen_put_type(ctx, &decl->decl, new);

    return new;
}

struct ir_type *codegen_struct_type(struct codegen *ctx, struct RecordDecl *decl)
{
    const char *name;
    if (!sv_empty(decl->symbol)) {
        name = fcc_aprintf(&ctx->arena, "struct.%S", decl->symbol);
    } else {
        static size_t num_struct;
        name = fcc_aprintf(&ctx->arena, "struct.anoy.%zu", num_struct++);
    }

    struct ir_type *cached = codegen_get_type(ctx, &decl->decl);
    if (cached)
        return cached;

    size_t num_fields = decl->num_fields;
    if (num_fields == 0) {
        struct ir_type *opaque = ir_type_struct(ctx->module, name, 0, nullptr);
        codegen_put_type(ctx, &decl->decl, opaque);
        return opaque;
    }

    size_t i = 0;
    struct ir_type **fields = arena_bump(&ctx->arena, num_fields * sizeof(struct ir_type *));

    struct ValueDecl *it = nullptr;
    while ((it = record_next(it, decl))) {
        if (it->kind != FieldDecl)
            continue;

        auto field = container_of(it, struct FieldDecl, vdecl);
        fields[i++] = codegen_memory_type(ctx, field->type);
    }

    struct ir_type *new = ir_type_struct(ctx->module, name, num_fields, fields);
    codegen_put_type(ctx, &decl->decl, new);

    return new;
}

struct ir_type *codegen_type(struct codegen *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx->ast, type);
    switch (type_kind(canon)) {
    case BuiltinType: {
        auto builtin = type_container_of(canon, struct BuiltinType);
        switch (builtin->bkind) {
        case Void:
            return nullptr;

        case Nullptr:
            return ir_type_ptr(ctx->module);

        case Bool:
            return ir_type_i1(ctx->module);

        case Char:
        case SChar:
        case UChar:
            return ir_type_i8(ctx->module);

        case Short:
        case UShort:
            return ir_type_i16(ctx->module);

        case Int:
        case UInt:
            return ir_type_i32(ctx->module);

        case Long:
        case ULong:
        case LongLong:
        case ULongLong:
            return ir_type_i64(ctx->module);

        case Int128:
        case UInt128:
            return ir_type_i128(ctx->module);

        case Float:
            return ir_type_f32(ctx->module);

        case Double:
            return ir_type_f64(ctx->module);

        case LongDouble:
            if (target_is_x86_64(ctx->target)) {
                return ir_type_f80(ctx->module);
            } else if (target_is_linux(ctx->target)) {
                return ir_type_f128(ctx->module);
            } else {
                return ir_type_f64(ctx->module);
            }

        case Float16:
            report_fatal_error(ctx->ast->report, "_Float16 not supported");

        default:
            unreachable();
        }
    }

    case BitIntType: {
        auto bit_ty = type_container_of(canon, struct BitIntType);
        return codegen_bitint_type(ctx, bit_ty->bit_width);
    }

    case ConstantArray: {
        auto arr_ty = type_container_of(canon, struct ConstantArrayType);
        struct ir_type *elem_ty = codegen_memory_type(ctx, arr_ty->elem);
        return ir_type_array(ctx->module, arr_ty->size, elem_ty);
    }

    case VariableArray:
        report_fatal_error(ctx->ast->report, "variable length array used");

    case IncompleteArray: {
        auto arr_ty = type_container_of(canon, struct IncompleteArrayType);
        struct ir_type *elem_ty = codegen_memory_type(ctx, arr_ty->elem);
        return ir_type_array(ctx->module, 0, elem_ty);
    }

    case EnumType: {
        auto type = type_container_of(canon, struct EnumType);
        struct Redecl *redecl = redecl_definition(&type->decl->redecl);

        auto decl = container_of(redecl, struct EnumDecl, redecl);
        return codegen_type(ctx, decl->compatible);
    }

    case PointerType:
        return ir_type_ptr(ctx->module);

    case RecordType: {
        auto record_ty = type_container_of(canon, struct RecordType);
        struct Redecl *redecl = redecl_definition(&record_ty->decl->redecl);

        auto decl = container_of(redecl, struct RecordDecl, redecl);
        if (decl->is_union) {
            return codegen_record_union_type(ctx, record_ty, decl);
        } else {
            return codegen_struct_type(ctx, decl);
        }
    }

    default:
        unreachable();
    }
}

struct ir_type *codegen_memory_type(struct codegen *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx->ast, type);
    if (IsBoolType(canon))
        return ir_type_i8(ctx->module);

    if (IsEnumType(canon)) {
        auto type = type_container_of(canon, struct EnumType);
        struct Redecl *redecl = redecl_definition(&type->decl->redecl);

        auto decl = container_of(redecl, struct EnumDecl, redecl);
        return codegen_memory_type(ctx, decl->compatible);
    }

    return codegen_type(ctx, canon);
}
