#include "codegen_type.h"

#include <assert.h>

static struct HirType *codegen_builtin_type(struct codegen *ctx, struct BuiltinType *type)
{
    switch (type->class) {
    case Void:
        return hir_type_void();

    case Nullptr:
        return hir_type_pointer(ctx->module, hir_type_void());

    case Bool:
        return hir_type_bool();

    case SChar:
        return hir_type_i8();

    case Char: {
        struct driver *driver = ctx->ast->driver;
        return driver->char_unsigned ? hir_type_u8() : hir_type_i8();
    }

    case UChar:
        return hir_type_u8();

    case Short:
        return hir_type_i16();

    case UShort:
        return hir_type_u16();

    case Int:
        return hir_type_i32();

    case UInt:
        return hir_type_u32();

    case Long:
    case LongLong:
        return hir_type_i64();

    case ULong:
    case ULongLong:
        return hir_type_u64();

    case Int128:
        return hir_type_i128();

    case UInt128:
        return hir_type_u128();

    case Float16:
        return hir_type_f16();

    case Float128:
        return hir_type_f128();

    case Float:
        return hir_type_f32();

    case Double:
        return hir_type_f64();

    case LongDouble:
        if (target_x86_64(ctx->target))
            return hir_type_f80();

        if (target_linux(ctx->target))
            return hir_type_f128();

        return hir_type_f64();
    }
}

static struct HirType *codegen_record_type(struct codegen *ctx, struct RecordType *type)
{
    struct RecordDecl *record = type_record_decl(type);
    struct HirType *found = codegen_get_type(ctx, record);
    if (found)
        return found;

    u64 size = type_sizeof(ctx->ast, &type->type) * 8;
    u64 alignment = type_alignof(ctx->ast, &type->type);

    struct HirType *result =
        record->is_union ? hir_type_union(ctx->module, size, alignment) : hir_type_struct(ctx->module, size, alignment);

    codegen_put_type(ctx, record, result);
    auto record_ty = container_of(result, struct HirRecordType, type);

    struct ValueDecl *it = nullptr;
    while ((it = record_next(it, record))) {
        if (it->kind != FieldDecl)
            continue;

        auto field = container_of(it, struct FieldDecl, vdecl);
        struct HirType *field_ty = codegen_type(ctx, field->type->base);

        bool bitfield = (field->bits != nullptr);
        bool unnamed = bitfield && sv_empty(field->symbol);
        u64 offset = record->layout->field_offsets[field->index];

        u64 size = 0;
        if (bitfield) {
            struct IntegerConstant *integral = expr_evaluate_integer(ctx->ast, field->bits);
            size = mps_to_u64(integral->value);
        }

        struct HirFieldInfo *new = hir_type_field(ctx->module, field_ty, size, offset, bitfield, unnamed);
        list_add_tail(&new->node, &record_ty->fields);
    }

    return result;
}

struct HirFunctionType *codegen_function_type(struct codegen *ctx, struct FunctionProtoType *type)
{
    size_t count = type->num_params;
    struct HirType **params = arena_bump(&ctx->arena, count * sizeof(struct HirType *));

    size_t index = 0;
    struct QualType *it = nullptr;
    while ((it = proto_next(ctx->ast, it, type))) {
        params[index++] = codegen_type(ctx, it->base);
    }

    struct HirType *result = codegen_type(ctx, type->return_ty->base);
    struct HirType *new = hir_type_function(ctx->module, result, params, count, type->is_vararg);
    return container_of(new, struct HirFunctionType, type);
}

struct HirType *codegen_type(struct codegen *ctx, struct Type *type)
{
    struct Type *canon = type_canonical(type);
    switch (canon->kind) {
    case AtomicType: {
        auto derived = container_of(canon, struct AtomicType, type);

        struct Type *value = type_canonical(derived->value->base);
        if (IsComplexType(value) || IsRecordType(value) || IsVectorType(value)) {
            report_fatal_error(ctx->ast->report, "atomic type with non-scalar value type '%T' is not supported",
                               derived->value);
        }

        return codegen_type(ctx, value);
    }

    case BuiltinType: {
        auto derived = container_of(canon, struct BuiltinType, type);
        return codegen_builtin_type(ctx, derived);
    }

    case BitIntType: {
        auto derived = container_of(canon, struct BitIntType, type);
        u64 alignment = type_alignof(ctx->ast, &derived->type);
        return hir_type_integer(ctx->module, derived->bit_width, alignment, true, !derived->is_unsigned);
    }

    case ComplexType: {
        auto derived = container_of(canon, struct ComplexType, type);
        struct HirType *elem = codegen_type(ctx, derived->elem->base);
        return hir_type_complex(ctx->module, elem);
    }

    case ConstantArray: {
        auto derived = container_of(canon, struct ConstantArrayType, type);
        struct HirType *elem = codegen_type(ctx, derived->elem->base);

        return hir_type_array(ctx->module, elem, derived->size);
    }

    case VariableArray:
        report_fatal_error(ctx->ast->report, "variable length array used");

    case IncompleteArray: {
        auto derived = container_of(canon, struct IncompleteArrayType, type);
        struct HirType *elem = codegen_type(ctx, derived->elem->base);
        return hir_type_array(ctx->module, elem, 0);
    }

    case EnumType: {
        auto derived = container_of(canon, struct EnumType, type);
        struct Redecl *redecl = redecl_definition(&derived->decl->redecl);

        auto decl = container_of(redecl, struct EnumDecl, redecl);
        return codegen_type(ctx, decl->compatible->base);
    }

    case FunctionProto: {
        auto derived = container_of(canon, struct FunctionProtoType, type);
        return &codegen_function_type(ctx, derived)->type;
    }

    case PointerType: {
        auto derived = container_of(canon, struct PointerType, type);
        return hir_type_pointer(ctx->module, codegen_type(ctx, derived->pointee->base));
    }

    case RecordType: {
        auto derived = container_of(canon, struct RecordType, type);
        return codegen_record_type(ctx, derived);
    }

    case ExtVectorType:
    case GNUVectorType: {
        auto derived = container_of(canon, struct VectorType, type);
        struct HirType *elem = codegen_type(ctx, derived->elem->base);
        return hir_type_vector(ctx->module, elem, derived->count);
    }

    default:
        unreachable();
    }
}
