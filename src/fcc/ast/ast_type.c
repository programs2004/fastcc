#include "ast_type.h"
#include "ast_expr.h"

#include <assert.h>

static inline void type_init(struct Type *type, enum TypeClass kind)
{
    type->kind = kind;
}

struct QualType *CreateQualType(struct ASTContext *ctx, struct Type *base, bool is_const, bool is_restrict,
                                bool is_volatile)
{
    struct QualType *new = arena_bump(&ctx->arena, sizeof *new);
    new->base = base;
    new->is_const = is_const;
    new->is_restrict = is_restrict;
    new->is_volatile = is_volatile;
    INIT_LIST_HEAD(&new->node);
    return new;
}

bool IsScalarType(struct QualType *type)
{
    return IsArithmeticType(type) || IsPointerType(type) || IsNullptrType(type) || IsFunctionProtoType(type);
}

bool IsIntegerType(struct QualType *type)
{
    if (IsEnumType(type))
        return true;

    if (IsBitIntType(type))
        return true;

    return IsBuiltinClass(type, Char) || IsSignedInteger(type) || IsUnsignedInteger(type);
}

bool IsSignedInteger(struct QualType *type)
{
    if (IsBitIntType(type)) {
        auto bitint = type_container_of(type, struct BitIntType);
        return !bitint->is_unsigned;
    }

    return IsBuiltinClass(type, SChar) || IsBuiltinClass(type, Short) || IsBuiltinClass(type, Int) ||
           IsBuiltinClass(type, Long) || IsBuiltinClass(type, LongLong) || IsBuiltinClass(type, Int128);
}

bool IsSignedIntegerOrEnumerationType(struct ASTContext *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx, type);

    if (IsBuiltinClass(canon, Char) || IsSignedInteger(canon))
        return true;

    if (IsEnumType(canon)) {
        auto type = type_container_of(canon, struct EnumType);
        struct Redecl *redecl = redecl_definition(&type->decl->redecl);

        auto decl = container_of(redecl, struct EnumDecl, redecl);
        if (!decl->compatible)
            return false;

        return IsSignedIntegerOrEnumerationType(ctx, decl->compatible);
    }

    return false;
}

bool IsUnsignedInteger(struct QualType *type)
{
    if (IsBitIntType(type)) {
        auto bitint = type_container_of(type, struct BitIntType);
        return bitint->is_unsigned;
    }

    return IsBuiltinClass(type, Bool) || IsBuiltinClass(type, UChar) || IsBuiltinClass(type, UShort) ||
           IsBuiltinClass(type, UInt) || IsBuiltinClass(type, ULong) || IsBuiltinClass(type, ULongLong) ||
           IsBuiltinClass(type, UInt128);
}

bool IsUnsignedIntegerOrEnumerationType(struct ASTContext *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx, type);

    if (IsUnsignedInteger(canon))
        return true;

    if (IsEnumType(canon)) {
        auto type = type_container_of(canon, struct EnumType);
        struct Redecl *redecl = redecl_definition(&type->decl->redecl);

        auto decl = container_of(redecl, struct EnumDecl, redecl);
        if (!decl->compatible)
            return false;

        return IsUnsignedIntegerOrEnumerationType(ctx, decl->compatible);
    }

    return false;
}

bool IsFloatingType(struct QualType *type)
{
    return IsBuiltinClass(type, Float16) || IsBuiltinClass(type, Float) || IsBuiltinClass(type, Double) ||
           IsBuiltinClass(type, LongDouble);
}

bool IsArithmeticType(struct QualType *type)
{
    return IsIntegerType(type) || IsFloatingType(type);
}

bool IsObjectType(struct ASTContext *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx, type);
    return !IsVoidType(canon) && !IsFunctionProtoType(canon);
}

bool IsCompleteType(struct ASTContext *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx, type);

    switch (type_kind(canon)) {
    case PointerType:
    case FunctionProto:
        return true;

    case IncompleteArray:
        return false;

    case BuiltinType: {
        auto type = type_container_of(canon, struct BuiltinType);
        return type->bkind != Void;
    }

    case EnumType: {
        auto type = type_container_of(canon, struct EnumType);
        struct Redecl *redecl = redecl_definition(&type->decl->redecl);

        auto decl = container_of(redecl, struct EnumDecl, redecl);
        return decl->is_definition;
    }

    case RecordType: {
        auto type = type_container_of(canon, struct RecordType);
        struct Redecl *redecl = redecl_definition(&type->decl->redecl);

        auto record = container_of(redecl, struct RecordDecl, redecl);
        return !list_empty(&record->fields);
    }

    case ConstantArray:
    case VariableArray: {
        auto type = type_container_of(canon, struct IncompleteArrayType);
        return IsCompleteType(ctx, type->elem);
    }

    default:
        return true;
    }
}

bool IsVariablyModifiedType(struct ASTContext *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx, type);

    while (true) {
        if (IsVariableArrayType(canon))
            return true;

        if (IsArrayType(canon)) {
            auto type = type_container_of(canon, struct IncompleteArrayType);
            canon = type_canonical(ctx, type->elem);
            continue;
        }

        if (IsPointerType(canon)) {
            auto type = type_container_of(canon, struct PointerType);
            canon = type_canonical(ctx, type->pointee);
            continue;
        }

        return false;
    }
}

bool IsHomogeneousType(struct ASTContext *ctx, struct QualType *type, struct QualType **member, size_t *num_members)
{
    struct QualType *canon = type_canonical(ctx, type);
    if (IsFloatingType(canon)) {
        if (*member == nullptr) {
            *member = canon;
            *num_members = 1;
            return true;
        }

        if (type_unqual_equals(ctx, canon, *member)) {
            *num_members += 1;
            return *num_members <= 4;
        }

        return false;
    }

    if (IsConstantArrayType(canon)) {
        auto arr_ty = type_container_of(canon, struct ConstantArrayType);
        size_t num_elems = arr_ty->size;

        for (size_t i = 0; i < num_elems; i++) {
            if (!IsHomogeneousType(ctx, arr_ty->elem, member, num_members))
                return false;
        }

        return true;
    }

    if (IsRecordType(canon)) {
        auto record_ty = type_container_of(canon, struct RecordType);
        struct Redecl *redecl = redecl_definition(&record_ty->decl->redecl);

        auto record = container_of(redecl, struct RecordDecl, redecl);
        if (record->is_union)
            return false;

        struct ValueDecl *it = nullptr;
        while ((it = record_next(it, record))) {
            if (it->kind != FieldDecl)
                continue;

            auto field = container_of(it, struct FieldDecl, vdecl);
            if (!IsHomogeneousType(ctx, field->type, member, num_members))
                return false;
        }

        return true;
    }

    return false;
}

static struct QualType *type_desugar(struct QualType *base)
{
    while (base != nullptr) {
        switch (type_kind(base)) {
        case ParenType: {
            auto type = type_container_of(base, struct ParenType);
            base = type->sub;
            continue;
        }

        case AutoType: {
            auto type = type_container_of(base, struct AutoType);
            base = type->infer;
            continue;
        }

        case TypedefType: {
            auto type = type_container_of(base, struct TypedefType);
            base = type->decl->type;
            continue;
        }

        case TypeOfType: {
            auto type = type_container_of(base, struct TypeOfType);
            base = type->operand;
            continue;
        }

        case TypeOfExprType: {
            auto type = type_container_of(base, struct TypeOfExprType);
            base = type->expr->type;
            continue;
        }

        default:
            return base;
        }
    }

    return nullptr;
}

static inline void type_space(FFILE *ctx, bool empty)
{
    if (!empty) {
        fcc_putc(ctx, ' ');
    }
}

static void type_prefix(FFILE *ctx, struct QualType *base, bool empty)
{
    if (type_kind(base) == PointerType) {
        auto type = type_container_of(base, struct PointerType);
        type_prefix(ctx, type->pointee, false);

        struct QualType *canon = type_desugar(type->pointee);
        if (type_kind(canon) == FunctionProto) {
            fcc_putc(ctx, '(');
        }

        bool first = true;
        fcc_putc(ctx, '*');

        if (base->is_const) {
            fcc_puts(ctx, "const");
            first = false;
        }

        if (base->is_restrict) {
            fcc_puts(ctx, first ? "restrict" : " restrict");
            first = false;
        }

        if (base->is_volatile) {
            fcc_puts(ctx, first ? "volatile" : " volatile");
        }

        return;
    }

    if (base->is_const) {
        fcc_puts(ctx, "const ");
    }

    if (base->is_restrict) {
        fcc_puts(ctx, "restrict ");
    }

    if (base->is_volatile) {
        fcc_puts(ctx, "volatile ");
    }

    switch (type_kind(base)) {
    case ErrorType:
        fcc_puts(ctx, "<error type>");
        return;

    case AutoType: {
        auto type = type_container_of(base, struct AutoType);
        type_prefix(ctx, type->infer, false);
        type_space(ctx, empty);
        return;
    }

    case BuiltinType: {
        auto type = type_container_of(base, struct BuiltinType);
        switch (type->bkind) {
        case Void:
            fcc_puts(ctx, "void");
            break;
        case Bool:
            fcc_puts(ctx, "bool");
            break;
        case Char:
            fcc_puts(ctx, "char");
            break;
        case SChar:
            fcc_puts(ctx, "signed char");
            break;
        case UChar:
            fcc_puts(ctx, "unsigned char");
            break;
        case Short:
            fcc_puts(ctx, "short");
            break;
        case UShort:
            fcc_puts(ctx, "unsigned short");
            break;
        case Int:
            fcc_puts(ctx, "int");
            break;
        case UInt:
            fcc_puts(ctx, "unsigned int");
            break;
        case Long:
            fcc_puts(ctx, "long");
            break;
        case ULong:
            fcc_puts(ctx, "unsigned long");
            break;
        case LongLong:
            fcc_puts(ctx, "long long");
            break;
        case ULongLong:
            fcc_puts(ctx, "unsigned long long");
            break;
        case Int128:
            fcc_puts(ctx, "__int128");
            break;
        case UInt128:
            fcc_puts(ctx, "unsigned __int128");
            break;
        case Float16:
            fcc_puts(ctx, "_Float16");
            break;
        case Float:
            fcc_puts(ctx, "float");
            break;
        case Double:
            fcc_puts(ctx, "double");
            break;
        case LongDouble:
            fcc_puts(ctx, "long double");
            break;
        case Nullptr:
            fcc_puts(ctx, "nullptr_t");
            break;
        }

        type_space(ctx, empty);
        return;
    }

    case BitIntType: {
        auto type = type_container_of(base, struct BitIntType);
        if (type->is_unsigned) {
            fcc_putf(ctx, "unsigned _BitInt(%zu)", type->bit_width);
        } else {
            fcc_putf(ctx, "_BitInt(%zu)", type->bit_width);
        }

        type_space(ctx, empty);
        return;
    }

    case TypeOfType: {
        auto type = type_container_of(base, struct TypeOfType);
        fcc_putf(ctx, "%s(%T)", type->is_unqual ? "typeof_unqual" : "typeof", type->operand);
        type_space(ctx, empty);
        return;
    }

    case TypeOfExprType: {
        auto type = type_container_of(base, struct TypeOfExprType);
        fcc_putf(ctx, type->is_unqual ? "typeof_unqual %E" : "typeof %E", type->expr);
        type_space(ctx, empty);
        return;
    }

    case TypedefType: {
        auto type = type_container_of(base, struct TypedefType);
        fcc_putf(ctx, "%S", type->decl->symbol);
        type_space(ctx, empty);
        return;
    }

    case EnumType: {
        auto type = type_container_of(base, struct EnumType);
        struct Redecl *redecl = redecl_definition(&type->decl->redecl);

        auto decl = container_of(redecl, struct EnumDecl, redecl);
        struct sv symbol = decl->symbol;

        if (!sv_empty(symbol)) {
            fcc_putf(ctx, "enum %S", symbol);
        } else {
            struct SrcLoc Loc = decl->Loc;
            fcc_putf(ctx, "enum %S::(anonymous at %s:%zu:%zu)", decl->parent->symbol, Loc.path, Loc.line, Loc.column);
        }

        type_space(ctx, empty);
        return;
    }

    case RecordType: {
        auto type = type_container_of(base, struct RecordType);
        struct Redecl *redecl = redecl_definition(&type->decl->redecl);

        auto decl = container_of(redecl, struct RecordDecl, redecl);
        struct sv symbol = decl->symbol;

        if (!sv_empty(symbol)) {
            fcc_putf(ctx, decl->is_union ? "union %S" : "struct %S", symbol);
        } else {
            struct SrcLoc Loc = decl->Loc;
            const char *tag = decl->is_union ? "union" : "struct";
            fcc_putf(ctx, "%s %S::(anonymous at %s:%zu:%zu)", tag, decl->parent->symbol, Loc.path, Loc.line,
                     Loc.column);
        }

        type_space(ctx, empty);
        return;
    }

    case ParenType: {
        auto type = type_container_of(base, struct ParenType);
        type_prefix(ctx, type->sub, empty);
        struct QualType *canon_sub = type_desugar(type->sub);
        if (!empty && type_kind(canon_sub) != FunctionProto) {
            fcc_putc(ctx, '(');
        }
        return;
    }

    case ConstantArray: {
        auto type = type_container_of(base, struct ConstantArrayType);
        type_prefix(ctx, type->elem, empty);
        return;
    }

    case VariableArray: {
        auto type = type_container_of(base, struct VariableArrayType);
        type_prefix(ctx, type->elem, empty);
        return;
    }

    case IncompleteArray: {
        auto type = type_container_of(base, struct IncompleteArrayType);
        type_prefix(ctx, type->elem, empty);
        return;
    }

    case FunctionProto: {
        auto type = type_container_of(base, struct FunctionProtoType);
        type_prefix(ctx, type->return_ty, false);
        return;
    }

    default:
        unreachable();
    }
}

static void type_suffix(FFILE *ctx, struct QualType *base, bool empty)
{
    switch (type_kind(base)) {
    case PointerType: {
        auto type = type_container_of(base, struct PointerType);

        struct QualType *canon = type_desugar(type->pointee);
        if (type_kind(canon) == FunctionProto) {
            fcc_putc(ctx, ')');
        }
        type_suffix(ctx, type->pointee, false);
        return;
    }

    case ParenType: {
        auto type = type_container_of(base, struct ParenType);
        struct QualType *canon_sub = type_desugar(type->sub);
        if (!empty && type_kind(canon_sub) != FunctionProto) {
            fcc_putc(ctx, ')');
        }
        type_suffix(ctx, type->sub, empty);
        return;
    }

    case ConstantArray: {
        auto type = type_container_of(base, struct ConstantArrayType);
        fcc_putf(ctx, "[%zu]", type->size);
        type_suffix(ctx, type->elem, empty);
        return;
    }

    case VariableArray: {
        auto type = type_container_of(base, struct VariableArrayType);
        fcc_putf(ctx, "[%E]", type->size);
        type_suffix(ctx, type->elem, empty);
        return;
    }

    case IncompleteArray: {
        auto type = type_container_of(base, struct IncompleteArrayType);
        fcc_puts(ctx, "[]");
        type_suffix(ctx, type->elem, empty);
        return;
    }

    case FunctionProto: {
        auto type = type_container_of(base, struct FunctionProtoType);

        bool first = true;
        fcc_putc(ctx, '(');

        if (!type->is_vararg && list_empty(&type->params)) {
            fcc_puts(ctx, "void");
        } else {
            struct QualType *it;
            list_for_each_entry (it, &type->params, node) {
                if (!first) {
                    fcc_puts(ctx, ", ");
                }

                first = false;
                type_prefix(ctx, it, true);
                type_suffix(ctx, it, true);
            }

            if (type->is_vararg) {
                fcc_puts(ctx, first ? "..." : ", ...");
            }
        }

        fcc_putc(ctx, ')');
        type_suffix(ctx, type->return_ty, false);
        return;
    }

    default:
        return;
    }
}

void type_format(FFILE *ctx, va_list *arg)
{
    auto type = va_arg(*arg, struct QualType *);
    type_prefix(ctx, type, true);
    type_suffix(ctx, type, true);
}

size_t type_bitsof(struct ASTContext *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx, type);
    if (IsBitIntType(canon)) {
        auto type = type_container_of(canon, struct BitIntType);
        return type->bit_width;
    }

    if (IsBuiltinType(canon)) {
        auto type = type_container_of(canon, struct BuiltinType);
        switch (type->bkind) {
        case Void:
            return 0;

        case Bool:
            return 1;

        case Char:
        case SChar:
        case UChar:
            return 8;

        case Short:
        case UShort:
            return 16;

        case Int:
        case UInt:
            return 32;

        case Long:
        case ULong:
        case LongLong:
        case ULongLong:
            return 64;

        case Int128:
        case UInt128:
            return 128;

        case Float16:
            return 16;

        case Float:
            return 32;

        case Double:
            return 64;

        case LongDouble:
            return ctx->target->bits_long_double;

        case Nullptr:
            return 64;
        }
    }

    return type_sizeof(ctx, canon) * 8;
}

size_t type_sizeof(struct ASTContext *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx, type);

    switch (type_kind(canon)) {
    case BuiltinType: {
        auto type = type_container_of(canon, struct BuiltinType);
        switch (type->bkind) {
        case Void:
            return 1;

        case Bool:
            return 1;

        case Char:
        case SChar:
        case UChar:
            return 1;

        case Short:
        case UShort:
            return 2;

        case Int:
        case UInt:
            return 4;

        case Long:
        case ULong:
        case LongLong:
        case ULongLong:
            return 8;

        case Int128:
        case UInt128:
            return 16;

        case Float16:
            return 2;

        case Float:
            return 4;

        case Double:
            return 8;

        case LongDouble:
            return ctx->target->size_long_double;

        case Nullptr:
            return 8;
        }

        unreachable();
    }

    case EnumType: {
        auto type = type_container_of(canon, struct EnumType);
        struct Redecl *redecl = redecl_definition(&type->decl->redecl);

        auto decl = container_of(redecl, struct EnumDecl, redecl);
        return type_sizeof(ctx, decl->compatible);
    }

    case BitIntType: {
        auto type = type_container_of(canon, struct BitIntType);
        return aligned(type->bit_width, 8) / 8;
    }

    case PointerType:
        return 8;

    case FunctionProto:
        return 1;

    case ConstantArray: {
        auto type = type_container_of(canon, struct ConstantArrayType);
        return type->size * type_sizeof(ctx, type->elem);
    }

    case IncompleteArray:
        return 0;

    case RecordType: {
        auto type = type_container_of(canon, struct RecordType);
        struct Redecl *redecl = redecl_definition(&type->decl->redecl);

        auto record = container_of(redecl, struct RecordDecl, redecl);
        if (record->is_union) {
            size_t max_size = 0;
            struct ValueDecl *it = nullptr;

            while ((it = record_next(it, record))) {
                if (it->kind != FieldDecl)
                    continue;

                auto field = container_of(it, struct FieldDecl, vdecl);
                size_t size = type_sizeof(ctx, field->type);
                max_size = size > max_size ? size : max_size;
            }

            size_t align = type_alignof(ctx, canon);
            return aligned(max_size, align);
        } else {
            size_t offset = 0;
            struct ValueDecl *it = nullptr;

            while ((it = record_next(it, record))) {
                if (it->kind != FieldDecl)
                    continue;

                auto field = container_of(it, struct FieldDecl, vdecl);
                offset = aligned(offset, decl_alignof(ctx, it));
                offset += type_sizeof(ctx, field->type);
            }

            size_t align = type_alignof(ctx, canon);
            return aligned(offset, align);
        }
    }

    case ErrorType:
        return 0;

    default:
        unreachable();
    }
}

size_t type_alignof(struct ASTContext *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx, type);

    switch (type_kind(canon)) {
    case BuiltinType:
        return type_sizeof(ctx, type);

    case EnumType: {
        auto type = type_container_of(canon, struct EnumType);
        struct Redecl *redecl = redecl_definition(&type->decl->redecl);

        auto decl = container_of(redecl, struct EnumDecl, redecl);
        return type_alignof(ctx, decl->compatible);
    }

    case BitIntType:
        return 8;

    case PointerType:
    case FunctionProto:
        return 8;

    case ConstantArray:
    case VariableArray:
    case IncompleteArray: {
        auto type = type_container_of(canon, struct IncompleteArrayType);
        return type_alignof(ctx, type->elem);
    }

    case RecordType: {
        auto type = type_container_of(canon, struct RecordType);
        struct Redecl *redecl = redecl_definition(&type->decl->redecl);

        size_t max = 1;
        struct ValueDecl *it = nullptr;

        auto record = container_of(redecl, struct RecordDecl, redecl);
        while ((it = record_next(it, record))) {
            if (it->kind != FieldDecl)
                continue;

            size_t align = decl_alignof(ctx, it);
            max = align > max ? align : max;
        }

        struct AlignedAttr *attr = attrs_max_aligned(&record->attrs);
        if (attr && !attr->is_invalid) {
            size_t align = attr->align;
            max = max > align ? max : align;
        }

        return max;
    }

    case ErrorType:
        return 1;

    default:
        unreachable();
    }
}

bool type_equals(struct ASTContext *ctx, struct QualType *a, struct QualType *b)
{
    a = type_canonical(ctx, a);
    b = type_canonical(ctx, b);

    if (type_kind(a) != type_kind(b))
        return false;

    if (a->is_const != b->is_const || a->is_restrict != b->is_restrict || a->is_volatile != b->is_volatile)
        return false;

    switch (type_kind(a)) {
    case ErrorType:
        return true;

    case BuiltinType:
    case BitIntType:
    case EnumType:
    case RecordType:
        return type_unqual_equals(ctx, a, b);

    case PointerType: {
        auto ta = type_container_of(a, struct PointerType);
        auto tb = type_container_of(b, struct PointerType);
        return type_equals(ctx, ta->pointee, tb->pointee);
    }

    case ConstantArray: {
        auto ta = type_container_of(a, struct ConstantArrayType);
        auto tb = type_container_of(b, struct ConstantArrayType);
        return ta->size == tb->size && ta->has_const == tb->has_const && ta->has_restrict == tb->has_restrict &&
               ta->has_volatile == tb->has_volatile && type_equals(ctx, ta->elem, tb->elem);
    }

    case VariableArray: {
        auto ta = type_container_of(a, struct VariableArrayType);
        auto tb = type_container_of(b, struct VariableArrayType);
        return ta->has_const == tb->has_const && ta->has_restrict == tb->has_restrict &&
               ta->has_volatile == tb->has_volatile && type_equals(ctx, ta->elem, tb->elem);
    }

    case IncompleteArray: {
        auto ta = type_container_of(a, struct IncompleteArrayType);
        auto tb = type_container_of(b, struct IncompleteArrayType);
        return ta->has_const == tb->has_const && ta->has_restrict == tb->has_restrict &&
               ta->has_volatile == tb->has_volatile && type_equals(ctx, ta->elem, tb->elem);
    }

    case FunctionProto: {
        auto ta = type_container_of(a, struct FunctionProtoType);
        auto tb = type_container_of(b, struct FunctionProtoType);

        if (ta->is_vararg != tb->is_vararg)
            return false;

        if (ta->num_params != tb->num_params)
            return false;

        if (!type_equals(ctx, ta->return_ty, tb->return_ty))
            return false;

        struct QualType *pa = nullptr;
        struct QualType *pb = nullptr;

        for (size_t i = 0; i < ta->num_params; i++) {
            pa = proto_next(ctx, pa, ta);
            pb = proto_next(ctx, pb, tb);

            if (!type_equals(ctx, pa, pb))
                return false;
        }

        return true;
    }

    default:
        unreachable();
    }
}

bool type_unqual_equals(struct ASTContext *ctx, struct QualType *a, struct QualType *b)
{
    a = type_unqual(ctx, type_canonical(ctx, a));
    b = type_unqual(ctx, type_canonical(ctx, b));

    if (type_kind(a) != type_kind(b))
        return false;

    switch (type_kind(a)) {
    case ErrorType:
        return true;

    case BuiltinType: {
        auto ta = type_container_of(a, struct BuiltinType);
        auto tb = type_container_of(b, struct BuiltinType);
        return ta->bkind == tb->bkind;
    }

    case BitIntType: {
        auto ta = type_container_of(a, struct BitIntType);
        auto tb = type_container_of(b, struct BitIntType);
        return (ta->is_unsigned == tb->is_unsigned && ta->bit_width == tb->bit_width);
    }

    case PointerType: {
        auto ta = type_container_of(a, struct PointerType);
        auto tb = type_container_of(b, struct PointerType);
        return type_unqual_equals(ctx, ta->pointee, tb->pointee);
    }

    case ConstantArray: {
        auto ta = type_container_of(a, struct ConstantArrayType);
        auto tb = type_container_of(b, struct ConstantArrayType);

        if (ta->size != tb->size)
            return false;

        return type_unqual_equals(ctx, ta->elem, tb->elem);
    }

    case VariableArray:
    case IncompleteArray: {
        auto ta = type_container_of(a, struct IncompleteArrayType);
        auto tb = type_container_of(b, struct IncompleteArrayType);
        return type_unqual_equals(ctx, ta->elem, tb->elem);
    }

    case EnumType: {
        auto ta = type_container_of(a, struct EnumType);
        auto tb = type_container_of(b, struct EnumType);
        return redecl_definition(&ta->decl->redecl) == redecl_definition(&tb->decl->redecl);
    }

    case RecordType: {
        auto ta = type_container_of(a, struct RecordType);
        auto tb = type_container_of(b, struct RecordType);
        return redecl_definition(&ta->decl->redecl) == redecl_definition(&tb->decl->redecl);
    }

    case FunctionProto: {
        auto ta = type_container_of(a, struct FunctionProtoType);
        auto tb = type_container_of(b, struct FunctionProtoType);

        if (ta->is_vararg != tb->is_vararg)
            return false;

        if (ta->num_params != tb->num_params)
            return false;

        if (!type_unqual_equals(ctx, ta->return_ty, tb->return_ty))
            return false;

        struct QualType *pa = nullptr;
        struct QualType *pb = nullptr;

        for (size_t i = 0; i < ta->num_params; i++) {
            pa = proto_next(ctx, pa, ta);
            pb = proto_next(ctx, pb, tb);

            if (!type_unqual_equals(ctx, pa, pb))
                return false;
        }

        return true;
    }

    default:
        unreachable();
    }
}

bool type_compatible(struct ASTContext *ctx, struct QualType *a, struct QualType *b)
{
    a = type_canonical(ctx, a);
    b = type_canonical(ctx, b);

    if (type_kind(a) != type_kind(b))
        return false;

    if (a->is_const != b->is_const || a->is_restrict != b->is_restrict || a->is_volatile != b->is_volatile)
        return false;

    if (type_equals(ctx, a, b))
        return true;

    switch (type_kind(a)) {
    case PointerType: {
        auto ta = type_container_of(a, struct PointerType);
        auto tb = type_container_of(b, struct PointerType);
        return type_compatible(ctx, ta->pointee, tb->pointee);
    }

    case ConstantArray: {
        auto ta = type_container_of(a, struct ConstantArrayType);
        auto tb = type_container_of(b, struct ConstantArrayType);

        if (ta->size != tb->size)
            return false;

        if (ta->has_const != tb->has_const || ta->has_restrict != tb->has_restrict ||
            ta->has_volatile != tb->has_volatile)
            return false;

        return type_compatible(ctx, ta->elem, tb->elem);
    }

    case VariableArray:
    case IncompleteArray: {
        auto ta = type_container_of(a, struct IncompleteArrayType);
        auto tb = type_container_of(b, struct IncompleteArrayType);

        if (ta->has_const != tb->has_const || ta->has_restrict != tb->has_restrict ||
            ta->has_volatile != tb->has_volatile)
            return false;

        return type_compatible(ctx, ta->elem, tb->elem);
    }

    case FunctionProto: {
        auto ta = type_container_of(a, struct FunctionProtoType);
        auto tb = type_container_of(b, struct FunctionProtoType);

        if (ta->is_vararg != tb->is_vararg)
            return false;

        if (ta->num_params != tb->num_params)
            return false;

        if (!type_compatible(ctx, ta->return_ty, tb->return_ty))
            return false;

        struct QualType *pa = nullptr;
        struct QualType *pb = nullptr;

        for (size_t i = 0; i < ta->num_params; i++) {
            pa = proto_next(ctx, pa, ta);
            pb = proto_next(ctx, pb, tb);

            if (!type_compatible(ctx, type_unqual(ctx, pa), type_unqual(ctx, pb)))
                return false;
        }

        return true;
    }

    default:
        return false;
    }
}

bool type_representable(struct ASTContext *ctx, struct QualType *type, struct mps value)
{
    struct QualType *canon = type_canonical(ctx, type);
    int bits = type_bitsof(ctx, canon);

    if (IsSignedInteger(canon))
        return mps_bits(value) < bits;

    return mps_bits(value) <= bits;
}

struct QualType *type_dup(struct ASTContext *ctx, struct QualType *type)
{
    struct QualType *new = arena_bump(&ctx->arena, sizeof *new);
    new->base = type->base;
    new->is_const = type->is_const;
    new->is_restrict = type->is_restrict;
    new->is_volatile = type->is_volatile;
    return new;
}

struct QualType *type_decay(struct ASTContext *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx, type);
    if (IsArrayType(canon)) {
        auto arr_ty = type_container_of(canon, struct IncompleteArrayType);
        struct QualType *elem_ty = GetElementType(ctx, canon);
        struct QualType *ptr_ty = CreatePointerType(ctx, elem_ty);
        return CreateQualType(ctx, ptr_ty->base, arr_ty->has_const, arr_ty->has_restrict, arr_ty->has_volatile);
    }

    if (IsFunctionProtoType(canon)) {
        return CreatePointerType(ctx, canon);
    }

    return type;
}

struct QualType *type_unqual(struct ASTContext *ctx, struct QualType *type)
{
    if (type->is_const || type->is_restrict || type->is_volatile) {
        type = CreateQualType(ctx, type->base, false, false, false);
    }

    return type;
}

struct QualType *type_canonical(struct ASTContext *ctx, struct QualType *base)
{
    while (base != nullptr) {
        if (IsParenType(base)) {
            auto type = type_container_of(base, struct ParenType);
            base = type_mergequal(ctx, type->sub, base);
            continue;
        }

        if (IsAutoType(base)) {
            auto type = type_container_of(base, struct AutoType);
            base = type_mergequal(ctx, type->infer, base);
            continue;
        }

        if (IsTypedefType(base)) {
            auto type = type_container_of(base, struct TypedefType);
            base = type_mergequal(ctx, type->decl->type, base);
            continue;
        }

        if (IsTypeOfType(base)) {
            auto type = type_container_of(base, struct TypeOfType);
            struct QualType *operand = type->operand;
            if (type->is_unqual) {
                operand = type_unqual(ctx, operand);
            }
            base = type_mergequal(ctx, operand, base);
            continue;
        }

        if (IsTypeOfExprType(base)) {
            auto type = type_container_of(base, struct TypeOfExprType);
            struct QualType *expr_ty = type->expr->type;
            if (type->is_unqual) {
                expr_ty = type_unqual(ctx, expr_ty);
            }
            base = type_mergequal(ctx, expr_ty, base);
            continue;
        }

        break;
    }

    return base;
}

struct QualType *type_copyqual(struct ASTContext *ctx, struct QualType *dst, struct QualType *src)
{
    return CreateQualType(ctx, dst->base, src->is_const, src->is_restrict, src->is_volatile);
}

struct QualType *type_mergequal(struct ASTContext *ctx, struct QualType *dst, struct QualType *src)
{
    return CreateQualType(ctx, dst->base, dst->is_const || src->is_const, dst->is_restrict || src->is_restrict,
                          dst->is_volatile || src->is_volatile);
}

struct QualType *UsualUnaryConversions(struct ASTContext *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx, type);

    if (IsEnumType(canon)) {
        auto type = type_container_of(canon, struct EnumType);
        struct Redecl *redecl = redecl_definition(&type->decl->redecl);

        auto decl = container_of(redecl, struct EnumDecl, redecl);
        return UsualUnaryConversions(ctx, decl->compatible);
    }

    if (!IsBuiltinType(canon))
        return canon;

    auto builtin = type_container_of(canon, struct BuiltinType);
    switch (builtin->bkind) {
    case Bool:
    case Char:
    case SChar:
    case Short:
        return GetIntType(ctx);

    case UChar:
    case UShort: {
        struct QualType *IntTy = GetIntType(ctx);
        struct QualType *UIntTy = GetUIntType(ctx);
        return type_sizeof(ctx, canon) < type_sizeof(ctx, IntTy) ? IntTy : UIntTy;
    }

    default:
        return canon;
    }
}

static int GetRealRank(struct ASTContext *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx, type);

    assert(IsBuiltinType(canon));
    auto builtin = type_container_of(canon, struct BuiltinType);

    switch (builtin->bkind) {
    case Float16:
        return 1;
    case Float:
        return 2;
    case Double:
        return 3;
    case LongDouble:
        return 4;
    default:
        unreachable();
    }
}

static struct QualType *CommonRealType(struct ASTContext *ctx, struct QualType *a, struct QualType *b)
{
    if (IsErrorType(a) || IsErrorType(b))
        return IsErrorType(a) ? a : b;

    int ra = GetRealRank(ctx, a);
    int rb = GetRealRank(ctx, b);
    return ra > rb ? a : b;
}

static int GetIntegerRank(struct ASTContext *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx, type);
    assert(IsBuiltinType(canon));

    auto builtin = type_container_of(canon, struct BuiltinType);
    switch (builtin->bkind) {
    case Bool:
        return 1;

    case Char:
    case SChar:
    case UChar:
        return 2;

    case Short:
    case UShort:
        return 3;

    case Int:
    case UInt:
        return 4;

    case Long:
    case ULong:
        return 5;

    case LongLong:
    case ULongLong:
        return 6;

    case Int128:
    case UInt128:
        return 7;

    default:
        unreachable();
    }
}

static struct QualType *UnsignedIntegerForRank(struct ASTContext *ctx, int rank)
{
    switch (rank) {
    case 1:
        return GetBoolType(ctx);
    case 2:
        return GetUCharType(ctx);
    case 3:
        return GetUShortType(ctx);
    case 4:
        return GetUIntType(ctx);
    case 5:
        return GetULongType(ctx);
    case 6:
        return GetULongLongType(ctx);
    case 7:
        return CreateBuiltinType(ctx, UInt128);
    }

    unreachable();
}

static struct QualType *CommonIntegerType(struct ASTContext *ctx, struct QualType *a, struct QualType *b)
{
    a = type_canonical(ctx, a);
    b = type_canonical(ctx, b);

    if (IsErrorType(a) || IsErrorType(b))
        return IsErrorType(a) ? a : b;

    if (IsBitIntType(a) || IsBitIntType(b)) {
        size_t a_width = type_bitsof(ctx, a);
        size_t b_width = type_bitsof(ctx, b);

        if (a_width != b_width) {
            return a_width > b_width ? a : b;
        } else {
            return !IsBitIntType(a) ? a : b;
        }
    }

    int ra = GetIntegerRank(ctx, a);
    int rb = GetIntegerRank(ctx, b);

    if (a == b)
        return a;

    if (IsSignedInteger(a) && IsSignedInteger(b))
        return ra > rb ? a : b;

    if (IsUnsignedInteger(a) && IsUnsignedInteger(b))
        return ra > rb ? a : b;

    struct QualType *st, *ut;
    if (IsSignedInteger(a)) {
        st = a;
        ut = b;
    } else {
        st = b;
        ut = a;
    }

    int rs = GetIntegerRank(ctx, st);
    int ru = GetIntegerRank(ctx, ut);

    if (ru >= rs)
        return ut;

    if (type_sizeof(ctx, st) > type_sizeof(ctx, ut))
        return st;

    return UnsignedIntegerForRank(ctx, rs);
}

struct QualType *UsualArithmeticConversions(struct ASTContext *ctx, struct QualType *a, struct QualType *b)
{
    a = UsualUnaryConversions(ctx, a);
    b = UsualUnaryConversions(ctx, b);

    if (IsErrorType(a) || IsErrorType(b))
        return IsErrorType(a) ? a : b;

    if (type_unqual_equals(ctx, a, b))
        return a;

    if (IsFloatingType(a) || IsFloatingType(b)) {
        if (IsFloatingType(a) && IsFloatingType(b))
            return CommonRealType(ctx, a, b);

        return IsFloatingType(a) ? a : b;
    }

    return CommonIntegerType(ctx, a, b);
}

struct QualType *CreateErrorType(struct ASTContext *ctx)
{
    struct ErrorType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, ErrorType);
    return CreateQualType(ctx, &new->type, false, false, false);
}

struct QualType *CreateParenType(struct ASTContext *ctx, struct QualType *sub)
{
    struct ParenType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, ParenType);
    new->sub = sub;
    return CreateQualType(ctx, &new->type, false, false, false);
}

struct QualType *CreateAutoType(struct ASTContext *ctx, struct QualType *infer)
{
    struct AutoType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, AutoType);
    new->infer = infer ? infer : CreateErrorType(ctx);
    return CreateQualType(ctx, &new->type, false, false, false);
}

struct QualType *CreateBitintType(struct ASTContext *ctx, size_t bit_width, bool is_unsigned)
{
    struct BitIntType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, BitIntType);
    new->is_unsigned = is_unsigned;
    new->bit_width = bit_width;
    return CreateQualType(ctx, &new->type, false, false, false);
}

struct QualType *GetSizeType(struct ASTContext *ctx)
{
    LIST_HEAD(empty);

    struct QualType *ULongTy = GetULongType(ctx);
    struct Decl *decl = CreateTypedefDecl(ctx, BuiltinLoc, sv("__size_t"), ULongTy, &empty);

    auto typedef_decl = container_of(decl, struct TypedefDecl, decl);
    return CreateTypedefType(ctx, typedef_decl);
}

static inline struct QualType *GetVaListTagTypeSysvAmd64(struct ASTContext *ctx)
{
    LIST_HEAD(attrs);
    LIST_HEAD(fields);

    struct QualType *uint_ty = GetUIntType(ctx);
    struct QualType *vptr_ty = CreatePointerType(ctx, GetVoidType(ctx));

    struct Decl *gp_offset = CreateFieldDecl(ctx, BuiltinLoc, sv("gp_offset"), uint_ty, &attrs, nullptr);
    list_add_tail(&gp_offset->node, &fields);

    struct Decl *fp_offset = CreateFieldDecl(ctx, BuiltinLoc, sv("fp_offset"), uint_ty, &attrs, nullptr);
    list_add_tail(&fp_offset->node, &fields);

    struct Decl *overflow_area = CreateFieldDecl(ctx, BuiltinLoc, sv("overflow_arg_area"), vptr_ty, &attrs, nullptr);
    list_add_tail(&overflow_area->node, &fields);

    struct Decl *register_area = CreateFieldDecl(ctx, BuiltinLoc, sv("reg_save_area"), vptr_ty, &attrs, nullptr);
    list_add_tail(&register_area->node, &fields);

    struct Decl *record = CreateRecordDecl(ctx, BuiltinLoc, sv("__va_list_tag"), &fields, &attrs, false, true);
    auto record_ty = container_of(record, struct RecordDecl, decl);

    return CreateRecordType(ctx, record_ty);
}

static inline struct QualType *GetVaListTagTypeAapcs64(struct ASTContext *ctx)
{
    LIST_HEAD(attrs);
    LIST_HEAD(fields);

    struct QualType *int_ty = GetIntType(ctx);
    struct QualType *vptr_ty = CreatePointerType(ctx, GetVoidType(ctx));

    struct Decl *stack = CreateFieldDecl(ctx, BuiltinLoc, sv("__stack"), vptr_ty, &attrs, nullptr);
    list_add_tail(&stack->node, &fields);

    struct Decl *gr_top = CreateFieldDecl(ctx, BuiltinLoc, sv("__gr_top"), vptr_ty, &attrs, nullptr);
    list_add_tail(&gr_top->node, &fields);

    struct Decl *vr_top = CreateFieldDecl(ctx, BuiltinLoc, sv("__vr_top"), vptr_ty, &attrs, nullptr);
    list_add_tail(&vr_top->node, &fields);

    struct Decl *gr_offs = CreateFieldDecl(ctx, BuiltinLoc, sv("__gr_offs"), int_ty, &attrs, nullptr);
    list_add_tail(&gr_offs->node, &fields);

    struct Decl *vr_offs = CreateFieldDecl(ctx, BuiltinLoc, sv("__vr_offs"), int_ty, &attrs, nullptr);
    list_add_tail(&vr_offs->node, &fields);

    struct Decl *record = CreateRecordDecl(ctx, BuiltinLoc, sv("__va_list"), &fields, &attrs, false, true);
    auto record_ty = container_of(record, struct RecordDecl, decl);

    return CreateRecordType(ctx, record_ty);
}

struct QualType *GetVaListType(struct ASTContext *ctx)
{
    if (target_is_x86_64(ctx->target)) {
        struct QualType *va_list_tag = GetVaListTagTypeSysvAmd64(ctx);
        return CreateConstantArrayType(ctx, va_list_tag, 1, false, false, false);
    }

    if (target_is_linux(ctx->target)) {
        struct QualType *va_list_tag = GetVaListTagTypeAapcs64(ctx);
        return CreateConstantArrayType(ctx, va_list_tag, 1, false, false, false);
    }

    if (target_is_darwin(ctx->target))
        return CreatePointerType(ctx, GetVoidType(ctx));

    unreachable();
}

struct QualType *GetIntPtrType(struct ASTContext *ctx)
{
    LIST_HEAD(empty);

    struct QualType *LongTy = GetLongType(ctx);
    struct Decl *decl = CreateTypedefDecl(ctx, BuiltinLoc, sv("intptr_t"), LongTy, &empty);

    auto typedef_decl = container_of(decl, struct TypedefDecl, decl);
    return CreateTypedefType(ctx, typedef_decl);
}

struct QualType *GetUIntPtrType(struct ASTContext *ctx)
{
    LIST_HEAD(empty);

    struct QualType *ULongTy = GetULongType(ctx);
    struct Decl *decl = CreateTypedefDecl(ctx, BuiltinLoc, sv("uintptr_t"), ULongTy, &empty);

    auto typedef_decl = container_of(decl, struct TypedefDecl, decl);
    return CreateTypedefType(ctx, typedef_decl);
}

struct QualType *GetPtrdiffType(struct ASTContext *ctx)
{
    LIST_HEAD(empty);

    struct QualType *LongTy = GetLongType(ctx);
    struct Decl *decl = CreateTypedefDecl(ctx, BuiltinLoc, sv("ptrdiff_t"), LongTy, &empty);

    auto typedef_decl = container_of(decl, struct TypedefDecl, decl);
    return CreateTypedefType(ctx, typedef_decl);
}

struct QualType *CreateBuiltinType(struct ASTContext *ctx, enum BuiltinClass bkind)
{
    struct BuiltinType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, BuiltinType);
    new->bkind = bkind;
    return CreateQualType(ctx, &new->type, false, false, false);
}

struct QualType *GetPointeeType(struct ASTContext *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx, type);
    if (IsPointerType(canon)) {
        auto ptr_ty = type_container_of(canon, struct PointerType);
        return ptr_ty->pointee;
    }

    return type;
}

struct QualType *CreatePointerType(struct ASTContext *ctx, struct QualType *PointeeTy)
{
    struct PointerType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, PointerType);
    new->pointee = PointeeTy;
    return CreateQualType(ctx, &new->type, false, false, false);
}

struct QualType *CreateEnumType(struct ASTContext *ctx, struct EnumDecl *Decl)
{
    struct EnumType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, EnumType);
    new->decl = Decl;
    return CreateQualType(ctx, &new->type, false, false, false);
}

struct QualType *CreateRecordType(struct ASTContext *ctx, struct RecordDecl *Decl)
{
    struct RecordType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, RecordType);
    new->decl = Decl;
    return CreateQualType(ctx, &new->type, false, false, false);
}

struct QualType *CreateTypedefType(struct ASTContext *ctx, struct TypedefDecl *decl)
{
    struct TypedefType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, TypedefType);
    new->decl = decl;
    return CreateQualType(ctx, &new->type, false, false, false);
}

struct QualType *CreateTypeOfType(struct ASTContext *ctx, struct QualType *operand, bool is_unqual)
{
    struct TypeOfType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, TypeOfType);
    new->operand = operand;
    new->is_unqual = is_unqual;
    return CreateQualType(ctx, &new->type, false, false, false);
}

struct QualType *CreateTypeOfExprType(struct ASTContext *ctx, struct Expr *expr, bool is_unqual)
{
    if (IsBitfieldExpr(expr)) {
        report_error(ctx->report, expr->Loc, "invalid application of '%s' to bit-field",
                     is_unqual ? "typeof_unqual" : "typeof");
    }

    struct TypeOfExprType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, TypeOfExprType);
    new->expr = expr;
    new->is_unqual = is_unqual;

    return CreateQualType(ctx, &new->type, false, false, false);
}

struct QualType *proto_next(struct ASTContext *ctx, struct QualType *param, struct FunctionProtoType *proto_ty)
{
    struct QualType *it = list_prepare_entry(param, &proto_ty->params, node);
    list_for_each_entry_continue (it, &proto_ty->params, node) {
        struct QualType *canon = type_canonical(ctx, it);
        if (!IsVoidType(canon))
            return it;
    }

    return nullptr;
}

struct QualType *CreateFunctionProtoType(struct ASTContext *ctx, struct QualType *return_ty, struct list_head *params,
                                         bool is_vararg)
{
    struct FunctionProtoType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, FunctionProto);

    new->num_params = 0;
    new->is_vararg = is_vararg;
    new->return_ty = return_ty;
    list_replace_init(params, &new->params);

    struct QualType *it, *next;
    list_for_each_entry_safe (it, next, &new->params, node) {
        struct QualType *decay = type_decay(ctx, it);
        if (decay != it) {
            list_replace(&it->node, &decay->node);
        }

        struct QualType *param_ty = type_canonical(ctx, decay);
        if (!IsVoidType(param_ty)) {
            new->num_params++;
        }
    }

    return CreateQualType(ctx, &new->type, false, false, false);
}

struct QualType *GetElementType(struct ASTContext *ctx, struct QualType *type)
{
    struct QualType *canon = type_canonical(ctx, type);
    if (IsErrorType(canon))
        return canon;

    if (IsArrayType(canon)) {
        auto arr_ty = type_container_of(canon, struct IncompleteArrayType);
        return type_mergequal(ctx, arr_ty->elem, canon);
    }

    if (IsPointerType(canon)) {
        auto ptr_ty = type_container_of(canon, struct PointerType);
        return ptr_ty->pointee;
    }

    unreachable();
}

struct QualType *CreateIncompleteArrayType(struct ASTContext *ctx, struct QualType *elem, bool has_const,
                                           bool has_restrict, bool has_volatile)
{
    struct IncompleteArrayType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, IncompleteArray);
    new->elem = elem;
    new->has_const = has_const;
    new->has_restrict = has_restrict;
    new->has_volatile = has_volatile;
    return CreateQualType(ctx, &new->type, false, false, false);
}

struct QualType *CreateConstantArrayType(struct ASTContext *ctx, struct QualType *elem, size_t size, bool has_const,
                                         bool has_restrict, bool has_volatile)
{
    struct ConstantArrayType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, ConstantArray);
    new->elem = elem;
    new->size = size;
    new->has_const = has_const;
    new->has_restrict = has_restrict;
    new->has_volatile = has_volatile;
    return CreateQualType(ctx, &new->type, false, false, false);
}

struct QualType *CreateVariableArrayType(struct ASTContext *ctx, struct QualType *elem, struct Expr *size_expr,
                                         bool has_const, bool has_restrict, bool has_volatile)
{
    struct VariableArrayType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, VariableArray);
    new->elem = elem;
    new->size = size_expr;
    new->has_const = has_const;
    new->has_restrict = has_restrict;
    new->has_volatile = has_volatile;
    return CreateQualType(ctx, &new->type, false, false, false);
}
