#include "codegen_type.h"

#include "align.h"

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
        size_t size = type_sizeof(ctx->ast, field->type->base);
        size_t align = decl_alignof(ctx->ast, it);

        size_t size_aligned = ALIGN(size, align);
        if (found == nullptr || size_aligned > field_size) {
            found = field;
            field_size = size_aligned;
        }
    }

    return found;
}

static struct MirType *codegen_bitint_type(struct codegen *ctx, size_t width)
{
    switch (width) {
    case 1:
        return mir_type_i1();
    case 8:
        return mir_type_i8();
    case 16:
        return mir_type_i16();
    case 32:
        return mir_type_i32();
    case 64:
        return mir_type_i64();
    case 128:
        return mir_type_i128();
    default:
        report_fatal_error(ctx->ast->report, "_BitInt(%zu) not supported", width);
    }
}

static inline struct MirStructType *mir_struct_type_from(struct MirType *type)
{
    assert(type->kind == IR_TYPE_STRUCT);
    return container_of(type, struct MirStructType, type);
}

struct MirArrayType *codegen_array_type(struct codegen *ctx, struct IncompleteArrayType *type)
{
    switch (type->kind) {
    case ConstantArray: {
        auto arr_ty = container_of(type, struct ConstantArrayType, arr_ty);
        struct MirType *elem_ty = codegen_memory_type(ctx, arr_ty->elem->base);
        return mir_type_array(ctx->module, arr_ty->size, elem_ty);
    }

    case VariableArray:
        report_fatal_error(ctx->ast->report, "variable length array used");

    case IncompleteArray: {
        struct MirType *elem_ty = codegen_memory_type(ctx, type->elem->base);
        return mir_type_array(ctx->module, 0, elem_ty);
    }

    default:
        unreachable();
    }
}

struct MirStructType *codegen_union_type(struct codegen *ctx, struct RecordType *type, struct FieldDecl *field)
{
    size_t field_size = type_sizeof(ctx->ast, field->type->base);
    size_t union_size = type_sizeof(ctx->ast, CreateRecordType(ctx->ast, type->decl)->base);

    size_t num_fields = 1;
    struct MirType *fields[2] = {codegen_memory_type(ctx, field->type->base)};

    if (union_size > field_size) {
        size_t pad = union_size - field_size;
        fields[num_fields++] = &mir_type_array(ctx->module, pad, mir_type_i8())->type;
    }

    return mir_type_struct(ctx->module, "", num_fields, fields);
}

struct MirStructType *codegen_struct_type(struct codegen *ctx, struct RecordType *type)
{
    struct RecordDecl *decl = type_record_decl(type);
    assert(!decl->is_union);

    const char *name;
    if (!sv_empty(decl->symbol)) {
        name = fcc_aprintf(&ctx->arena, "struct.%S", decl->symbol);
    } else {
        static size_t num_struct;
        name = fcc_aprintf(&ctx->arena, "struct.anoy.%zu", num_struct++);
    }

    struct MirType *cached = codegen_get_type(ctx, &decl->decl);
    if (cached)
        return mir_struct_type_from(cached);

    size_t num_fields = decl->num_fields;
    if (num_fields == 0) {
        struct MirStructType *opaque = mir_type_struct(ctx->module, name, 0, nullptr);
        codegen_put_type(ctx, &decl->decl, &opaque->type);
        return opaque;
    }

    size_t i = 0;
    struct MirType **fields = arena_bump(&ctx->arena, num_fields * sizeof(struct MirType *));

    struct ValueDecl *it = nullptr;
    while ((it = record_next(it, decl))) {
        if (it->kind != FieldDecl)
            continue;

        auto field = container_of(it, struct FieldDecl, vdecl);
        fields[i++] = codegen_memory_type(ctx, field->type->base);
    }

    struct MirStructType *new = mir_type_struct(ctx->module, name, num_fields, fields);
    codegen_put_type(ctx, &decl->decl, &new->type);

    return new;
}

static inline struct MirStructType *codegen_record_type(struct codegen *ctx, struct RecordType *type)
{
    struct RecordDecl *record = type_record_decl(type);

    if (!record->is_union)
        return codegen_struct_type(ctx, type);

    const char *name;
    if (!sv_empty(record->symbol)) {
        name = fcc_aprintf(&ctx->arena, "union.%S", record->symbol);
    } else {
        static size_t num_union;
        name = fcc_aprintf(&ctx->arena, "union.anoy.%zu", num_union++);
    }

    struct MirType *cached = codegen_get_type(ctx, &record->decl);
    if (cached)
        return mir_struct_type_from(cached);

    struct FieldDecl *field = codegen_union_field(ctx, record);

    size_t field_size = type_sizeof(ctx->ast, field->type->base);
    size_t union_size = type_sizeof(ctx->ast, CreateRecordType(ctx->ast, type->decl)->base);

    size_t num_fields = 1;
    struct MirType *fields[2] = {codegen_memory_type(ctx, field->type->base)};

    if (union_size > field_size) {
        size_t pad_size = union_size - field_size;
        struct MirArrayType *pad = mir_type_array(ctx->module, pad_size, mir_type_i8());
        fields[num_fields++] = &pad->type;
    }

    struct MirStructType *new = mir_type_struct(ctx->module, name, num_fields, fields);
    codegen_put_type(ctx, &record->decl, &new->type);

    return new;
}

struct MirType *codegen_type(struct codegen *ctx, struct Type *type)
{
    struct Type *canon = type_desugar(type);
    switch (canon->kind) {
    case BuiltinType: {
        auto builtin = container_of(canon, struct BuiltinType, type);
        switch (builtin->bkind) {
        case Void:
            return nullptr;

        case Nullptr:
            return mir_type_ptr();

        case Bool:
            return mir_type_i1();

        case Char:
        case SChar:
        case UChar:
            return mir_type_i8();

        case Short:
        case UShort:
            return mir_type_i16();

        case Int:
        case UInt:
            return mir_type_i32();

        case Long:
        case ULong:
        case LongLong:
        case ULongLong:
            return mir_type_i64();

        case Int128:
        case UInt128:
            return mir_type_i128();

        case Float:
            return mir_type_f32();

        case Double:
            return mir_type_f64();

        case LongDouble:
            if (target_x86_64(ctx->target)) {
                return mir_type_f80();
            } else if (target_linux(ctx->target)) {
                return mir_type_f128();
            } else {
                return mir_type_f64();
            }

        case Float16:
            report_fatal_error(ctx->ast->report, "_Float16 not supported");

        default:
            unreachable();
        }
    }

    case BitIntType: {
        auto bit_ty = container_of(canon, struct BitIntType, type);
        return codegen_bitint_type(ctx, bit_ty->bit_width);
    }

    case ConstantArray:
    case VariableArray:
    case IncompleteArray: {
        auto arr_ty = container_of(canon, struct IncompleteArrayType, type);
        return &codegen_array_type(ctx, arr_ty)->type;
    }

    case EnumType: {
        auto type = container_of(canon, struct EnumType, type);
        struct Redecl *redecl = redecl_definition(&type->decl->redecl);

        auto decl = container_of(redecl, struct EnumDecl, redecl);
        return codegen_type(ctx, decl->compatible->base);
    }

    case PointerType:
        return mir_type_ptr();

    case RecordType: {
        auto record_ty = container_of(canon, struct RecordType, type);
        return &codegen_record_type(ctx, record_ty)->type;
    }

    default:
        unreachable();
    }
}

struct MirType *codegen_memory_type(struct codegen *ctx, struct Type *type)
{
    struct Type *canon = type_desugar(type);
    if (IsBoolType(canon))
        return mir_type_i8();

    if (IsEnumType(canon)) {
        auto type = container_of(canon, struct EnumType, type);
        struct Redecl *redecl = redecl_definition(&type->decl->redecl);

        auto decl = container_of(redecl, struct EnumDecl, redecl);
        return codegen_memory_type(ctx, decl->compatible->base);
    }

    return codegen_type(ctx, canon);
}
