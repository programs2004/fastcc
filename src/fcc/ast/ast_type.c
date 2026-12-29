#include "ast_type.h"

#include "ast.h"
#include "ast_expr.h"

#include "linux/align.h"
#include "linux/ilog2.h"
#include "linux/minmax.h"

#include <assert.h>

static void type_init(struct Type *type, enum TypeClass kind)
{
    type->kind = kind;
}

struct QualType *CreateQualType(struct ASTContext *ctx, struct Type *type, enum typequal quals)
{
    struct QualType *new = arena_bump(&ctx->arena, sizeof *new);
    new->base = type;
    new->quals = quals;
    INIT_LIST_HEAD(&new->node);
    return new;
}

bool IsScalarType(struct Type *type)
{
    return IsArithmeticType(type) || IsPointerType(type) || IsNullptrType(type);
}

bool IsIntegerType(struct Type *type)
{
    return IsBuiltinClass(type, Char) || IsBuiltinClass(type, SChar) || IsBuiltinClass(type, Short) ||
           IsBuiltinClass(type, Int) || IsBuiltinClass(type, Long) || IsBuiltinClass(type, LongLong) ||
           IsBuiltinClass(type, Int128) || IsBuiltinClass(type, UChar) || IsBuiltinClass(type, UShort) ||
           IsBuiltinClass(type, UInt) || IsBuiltinClass(type, ULong) || IsBuiltinClass(type, ULongLong) ||
           IsBuiltinClass(type, UInt128);
}

bool IsIntegralType(struct Type *type)
{
    return IsIntegerType(type) || IsBoolType(type) || IsBitIntType(type) || IsEnumType(type);
}

bool IsSignedInteger(struct Type *type)
{
    if (IsBitIntType(type)) {
        auto bitint = container_of(type, struct BitIntType, type);
        return !bitint->is_unsigned;
    }

    return IsBuiltinClass(type, SChar) || IsBuiltinClass(type, Short) || IsBuiltinClass(type, Int) ||
           IsBuiltinClass(type, Long) || IsBuiltinClass(type, LongLong) || IsBuiltinClass(type, Int128);
}

bool IsSignedIntegerOrEnumerationType(struct ASTContext *ctx, struct Type *type)
{
    struct Type *canon = type_canonical(type);
    if (IsSignedInteger(canon))
        return true;

    if (IsBuiltinClass(canon, Char))
        return !ctx->driver->char_unsigned;

    if (IsEnumType(canon)) {
        auto type = container_of(canon, struct EnumType, type);
        struct Redecl *redecl = redecl_definition(&type->decl->redecl);

        auto decl = container_of(redecl, struct EnumDecl, redecl);
        if (!decl->compatible)
            return false;

        return IsSignedIntegerOrEnumerationType(ctx, decl->compatible->base);
    }

    return false;
}

bool IsUnsignedInteger(struct Type *type)
{
    if (IsBitIntType(type)) {
        auto bitint = container_of(type, struct BitIntType, type);
        return bitint->is_unsigned;
    }

    return IsBuiltinClass(type, Bool) || IsBuiltinClass(type, UChar) || IsBuiltinClass(type, UShort) ||
           IsBuiltinClass(type, UInt) || IsBuiltinClass(type, ULong) || IsBuiltinClass(type, ULongLong) ||
           IsBuiltinClass(type, UInt128);
}

bool IsUnsignedIntegerOrEnumerationType(struct ASTContext *ctx, struct Type *type)
{
    struct Type *canon = type_canonical(type);
    if (IsUnsignedInteger(canon))
        return true;

    if (IsBuiltinClass(canon, Char))
        return ctx->driver->char_unsigned;

    if (IsEnumType(canon)) {
        auto type = container_of(canon, struct EnumType, type);
        struct Redecl *redecl = redecl_definition(&type->decl->redecl);

        auto decl = container_of(redecl, struct EnumDecl, redecl);
        if (!decl->compatible)
            return false;

        return IsUnsignedIntegerOrEnumerationType(ctx, decl->compatible->base);
    }

    return false;
}

bool IsFloatingType(struct Type *type)
{
    return IsBuiltinClass(type, Float16) || IsBuiltinClass(type, Float) || IsBuiltinClass(type, Double) ||
           IsBuiltinClass(type, LongDouble) || IsBuiltinClass(type, Float128);
}

bool IsArithmeticType(struct Type *type)
{
    return IsIntegralType(type) || IsFloatingType(type) || IsComplexType(type);
}

bool IsComplexIntegerType(struct Type *type)
{
    if (!IsComplexType(type))
        return false;

    auto complex = container_of(type, struct ComplexType, type);
    return IsIntegerType(complex->elem->base);
}

bool IsComplexFloatingType(struct Type *type)
{
    if (!IsComplexType(type))
        return false;

    auto complex = container_of(type, struct ComplexType, type);
    return IsFloatingType(complex->elem->base);
}

bool IsObjectType(struct ASTContext *ctx, struct Type *type)
{
    struct Type *canon = type_canonical(type);
    return !IsVoidType(canon) && !IsFunctionProtoType(canon);
}

bool IsCompleteType(struct ASTContext *ctx, struct Type *type)
{
    struct Type *canon = type_canonical(type);

    switch (canon->kind) {
    case PointerType:
    case FunctionProto:
        return true;

    case IncompleteArray:
        return false;

    case BuiltinType: {
        auto derived = container_of(canon, struct BuiltinType, type);
        return derived->class != Void;
    }

    case EnumType: {
        auto derived = container_of(canon, struct EnumType, type);
        struct Redecl *redecl = redecl_definition(&derived->decl->redecl);

        auto decl = container_of(redecl, struct EnumDecl, redecl);
        return decl->is_definition;
    }

    case RecordType: {
        auto derived = container_of(canon, struct RecordType, type);
        struct RecordDecl *record = type_record_decl(derived);
        return record->is_definition;
    }

    case ConstantArray:
    case VariableArray: {
        auto derived = container_of(canon, struct IncompleteArrayType, type);
        return IsCompleteType(ctx, derived->elem->base);
    }

    default:
        return true;
    }
}

bool IsPODType(struct ASTContext *ctx, struct Type *type)
{
    struct Type *elem = type_canonical(type);
    while (IsArrayType(elem)) {
        auto array = container_of(elem, struct IncompleteArrayType, type);
        elem = type_canonical(array->elem->base);
    }

    if (!IsCompleteType(ctx, elem))
        return false;

    switch (elem->kind) {
    case BitIntType:
    case BuiltinType:
    case ComplexType:
    case EnumType:
    case ExtVectorType:
    case GNUVectorType:
    case PointerType:
    case RecordType:
        return true;

    default:
        // todo: an atomic scalar can be copied like its value type in C.
        // Clang treats atomic types as non-POD, which rejects atomic variadic arguments and
        // initializes local atomic arrays element by element, so this temporarily follows Clang
        // to keep the diagnostics and the LLVM IR identical.
        return false;
    }
}

bool IsTriviallyRelocatableType(struct ASTContext *ctx, struct Type *type)
{
    struct Type *elem = type_canonical(type);
    while (IsConstantArrayType(elem)) {
        auto array = container_of(elem, struct IncompleteArrayType, type);
        elem = type_canonical(array->elem->base);
    }

    if (!IsCompleteType(ctx, elem))
        return false;

    return IsScalarType(elem) || IsVectorType(elem);
}

bool IsVariablyModifiedType(struct ASTContext *ctx, struct Type *type)
{
    struct Type *canon = type_canonical(type);
    while (true) {
        if (IsVariableArrayType(canon))
            return true;

        if (IsArrayType(canon)) {
            auto type = container_of(canon, struct IncompleteArrayType, type);
            canon = type_canonical(type->elem->base);
            continue;
        }

        if (IsAtomicType(canon)) {
            auto type = container_of(canon, struct AtomicType, type);
            canon = type_canonical(type->value->base);
            continue;
        }

        if (IsPointerType(canon)) {
            auto type = container_of(canon, struct PointerType, type);
            canon = type_canonical(type->pointee->base);
            continue;
        }

        if (IsFunctionProtoType(canon)) {
            auto type = container_of(canon, struct FunctionProtoType, type);
            canon = type_canonical(type->return_ty->base);
            continue;
        }

        return false;
    }
}

struct Type *type_canonicalize(struct Type *type)
{
    while (type != nullptr) {
        switch (type->kind) {
        case ParenType: {
            auto derived = container_of(type, struct ParenType, type);
            type = derived->sub->base;
            continue;
        }

        case AutoType: {
            auto derived = container_of(type, struct AutoType, type);
            type = derived->infer->base;
            continue;
        }

        case TypedefType: {
            auto derived = container_of(type, struct TypedefType, type);
            type = derived->decl->type->base;
            continue;
        }

        case TypeOfType: {
            auto derived = container_of(type, struct TypeOfType, type);
            type = type_canonical(derived->operand->base);

            if (derived->is_unqual && IsAtomicType(type)) {
                auto atomic = container_of(type, struct AtomicType, type);
                type = atomic->value->base;
            }

            continue;
        }

        case TypeOfExprType: {
            auto derived = container_of(type, struct TypeOfExprType, type);
            type = type_canonical(derived->expr->type->base);

            if (derived->is_unqual && IsAtomicType(type)) {
                auto atomic = container_of(type, struct AtomicType, type);
                type = atomic->value->base;
            }

            continue;
        }

        default:
            return type;
        }
    }

    return nullptr;
}

static void type_space(FFILE *ctx, bool empty)
{
    if (!empty) {
        fcc_putc(ctx, ' ');
    }
}

static void type_prefix(FFILE *ctx, struct QualType *type, bool empty)
{
    if (IsPointerType(type->base)) {
        auto derived = type_container_of(type, struct PointerType);
        type_prefix(ctx, derived->pointee, false);

        struct Type *canon = type_canonical(derived->pointee->base);
        if (IsFunctionProtoType(canon) || IsArrayType(derived->pointee->base)) {
            fcc_putc(ctx, '(');
        }

        bool first = true;
        fcc_putc(ctx, '*');

        if (type->quals & TQ_CONST) {
            fcc_puts(ctx, "const");
            first = false;
        }

        if (type->quals & TQ_RESTRICT) {
            fcc_puts(ctx, first ? "restrict" : " restrict");
            first = false;
        }

        if (type->quals & TQ_VOLATILE) {
            fcc_puts(ctx, first ? "volatile" : " volatile");
            first = false;
        }

        if (!first)
            type_space(ctx, empty);

        return;
    }

    if (type->quals & TQ_CONST) {
        fcc_puts(ctx, "const ");
    }

    if (type->quals & TQ_RESTRICT) {
        fcc_puts(ctx, "restrict ");
    }

    if (type->quals & TQ_VOLATILE) {
        fcc_puts(ctx, "volatile ");
    }

    switch (type_kind(type->base)) {
    case ErrorType:
        fcc_puts(ctx, "<error type>");
        return;

    case AtomicType: {
        auto derived = type_container_of(type, struct AtomicType);
        fcc_putf(ctx, "_Atomic(%T)", derived->value);
        type_space(ctx, empty);
        return;
    }

    case AutoType: {
        auto derived = type_container_of(type, struct AutoType);
        type_prefix(ctx, derived->infer, false);
        type_space(ctx, empty);
        return;
    }

    case BuiltinType: {
        auto derived = type_container_of(type, struct BuiltinType);
        switch (derived->class) {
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
        case Float128:
            fcc_puts(ctx, "__float128");
            break;
        case Nullptr:
            fcc_puts(ctx, "nullptr_t");
            break;
        }

        type_space(ctx, empty);
        return;
    }

    case BitIntType: {
        auto derived = type_container_of(type, struct BitIntType);
        if (derived->is_unsigned) {
            fcc_putf(ctx, "unsigned _BitInt(%zu)", derived->bit_width);
        } else {
            fcc_putf(ctx, "_BitInt(%zu)", derived->bit_width);
        }

        type_space(ctx, empty);
        return;
    }

    case GNUVectorType: {
        auto derived = type_container_of(type, struct VectorType);
        fcc_putf(ctx, "__attribute__((__vector_size__(%zu * sizeof(%T)))) ", derived->count, derived->elem);
        type_prefix(ctx, derived->elem, empty);
        return;
    }

    case ExtVectorType: {
        auto derived = type_container_of(type, struct VectorType);
        type_prefix(ctx, derived->elem, empty);
        return;
    }

    case ComplexType: {
        auto derived = type_container_of(type, struct ComplexType);
        fcc_puts(ctx, "_Complex ");
        type_prefix(ctx, derived->elem, empty);
        return;
    }

    case TypeOfType: {
        auto derived = type_container_of(type, struct TypeOfType);
        fcc_putf(ctx, "%s(%T)", derived->is_unqual ? "typeof_unqual" : "typeof", derived->operand);
        type_space(ctx, empty);
        return;
    }

    case TypeOfExprType: {
        auto derived = type_container_of(type, struct TypeOfExprType);
        fcc_putf(ctx, derived->is_unqual ? "typeof_unqual %E" : "typeof %E", derived->expr);
        type_space(ctx, empty);
        return;
    }

    case TypedefType: {
        auto derived = type_container_of(type, struct TypedefType);
        fcc_putf(ctx, "%s", derived->decl->symbol);
        type_space(ctx, empty);
        return;
    }

    case EnumType: {
        auto derived = type_container_of(type, struct EnumType);
        struct Redecl *redecl = redecl_definition(&derived->decl->redecl);

        auto decl = container_of(redecl, struct EnumDecl, redecl);
        const char *symbol = decl->symbol;

        if (symbol) {
            fcc_putf(ctx, "enum %s", symbol);
        } else {
            struct SrcLoc Loc = decl->Loc;
            fcc_putf(ctx, "enum %s::(anonymous at %s:%zu:%zu)", decl->parent->symbol, Loc.path, Loc.line, Loc.column);
        }

        type_space(ctx, empty);
        return;
    }

    case RecordType: {
        auto derived = type_container_of(type, struct RecordType);
        struct RecordDecl *decl = type_record_decl(derived);

        const char *symbol = decl->symbol;
        if (symbol) {
            fcc_putf(ctx, decl->is_union ? "union %s" : "struct %s", symbol);
        } else {
            struct SrcLoc Loc = decl->Loc;
            const char *tag = decl->is_union ? "union" : "struct";
            fcc_putf(ctx, "%s %s::(anonymous at %s:%zu:%zu)", tag, decl->parent->symbol, Loc.path, Loc.line,
                     Loc.column);
        }

        type_space(ctx, empty);
        return;
    }

    case ParenType: {
        auto derived = type_container_of(type, struct ParenType);
        type_prefix(ctx, derived->sub, empty);
        struct Type *canon = type_canonical(derived->sub->base);
        if (!empty && !IsFunctionProtoType(canon)) {
            fcc_putc(ctx, '(');
        }
        return;
    }

    case ConstantArray: {
        auto derived = type_container_of(type, struct ConstantArrayType);
        type_prefix(ctx, derived->elem, empty);
        return;
    }

    case VariableArray: {
        auto derived = type_container_of(type, struct VariableArrayType);
        type_prefix(ctx, derived->elem, empty);
        return;
    }

    case IncompleteArray: {
        auto derived = type_container_of(type, struct IncompleteArrayType);
        type_prefix(ctx, derived->elem, empty);
        return;
    }

    case FunctionProto: {
        auto derived = type_container_of(type, struct FunctionProtoType);
        type_prefix(ctx, derived->return_ty, false);
        return;
    }

    default:
        unreachable();
    }
}

static void type_suffix(FFILE *ctx, struct QualType *type, bool empty)
{
    switch (type_kind(type->base)) {
    case PointerType: {
        auto derived = type_container_of(type, struct PointerType);

        struct Type *canon = type_canonical(derived->pointee->base);
        if (IsFunctionProtoType(canon) || IsArrayType(derived->pointee->base)) {
            fcc_putc(ctx, ')');
        }

        type_suffix(ctx, derived->pointee, false);
        return;
    }

    case ParenType: {
        auto derived = type_container_of(type, struct ParenType);
        struct Type *canon = type_canonical(derived->sub->base);
        if (!empty && !IsFunctionProtoType(canon)) {
            fcc_putc(ctx, ')');
        }
        type_suffix(ctx, derived->sub, empty);
        return;
    }

    case ConstantArray: {
        auto derived = type_container_of(type, struct ConstantArrayType);
        fcc_putf(ctx, "[%zu]", derived->size);
        type_suffix(ctx, derived->elem, empty);
        return;
    }

    case VariableArray: {
        auto derived = type_container_of(type, struct VariableArrayType);
        if (derived->size) {
            fcc_putf(ctx, "[%E]", derived->size);
        } else {
            fcc_puts(ctx, "[*]");
        }
        type_suffix(ctx, derived->elem, empty);
        return;
    }

    case IncompleteArray: {
        auto derived = type_container_of(type, struct IncompleteArrayType);
        fcc_puts(ctx, "[]");
        type_suffix(ctx, derived->elem, empty);
        return;
    }

    case ExtVectorType: {
        auto derived = type_container_of(type, struct VectorType);
        type_suffix(ctx, derived->elem, empty);
        fcc_putf(ctx, " __attribute__((ext_vector_type(%zu)))", derived->count);
        return;
    }

    case FunctionProto: {
        auto derived = type_container_of(type, struct FunctionProtoType);

        bool first = true;
        fcc_putc(ctx, '(');

        if (!derived->is_vararg && list_empty(&derived->params)) {
            fcc_puts(ctx, "void");
        } else {
            struct QualType *it;
            list_for_each_entry (it, &derived->params, node) {
                if (!first) {
                    fcc_puts(ctx, ", ");
                }

                first = false;
                type_prefix(ctx, it, true);
                type_suffix(ctx, it, true);
            }

            if (derived->is_vararg) {
                fcc_puts(ctx, first ? "..." : ", ...");
            }
        }

        fcc_putc(ctx, ')');
        type_suffix(ctx, derived->return_ty, false);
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

size_t type_bitsof(struct ASTContext *ctx, struct Type *type)
{
    struct Type *canon = type_canonical(type);
    if (IsBitIntType(canon)) {
        auto derived = container_of(canon, struct BitIntType, type);
        return derived->bit_width;
    }

    if (IsBuiltinType(canon)) {
        auto derived = container_of(canon, struct BuiltinType, type);
        switch (derived->class) {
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

        case Float128:
            return 128;

        case Nullptr:
            return 64;
        }
    }

    return type_sizeof(ctx, canon) * 8;
}

size_t type_sizeof(struct ASTContext *ctx, struct Type *type)
{
    struct Type *canon = type_canonical(type);

    switch (canon->kind) {
    case ErrorType:
        return 0;

    case AtomicType: {
        auto derived = container_of(canon, struct AtomicType, type);
        size_t size = type_sizeof(ctx, derived->value->base);

        if (size == 0)
            return 1;

        if (size <= 16)
            return roundup_pow_of_two(size);

        return size;
    }

    case BitIntType: {
        auto derived = container_of(canon, struct BitIntType, type);
        size_t alignment = type_alignof(ctx, canon);
        return ALIGN(ALIGN(derived->bit_width, 8) / 8, alignment);
    }

    case BuiltinType: {
        auto derived = container_of(canon, struct BuiltinType, type);
        switch (derived->class) {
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

        case Float128:
            return 16;

        case Nullptr:
            return 8;
        }

        unreachable();
    }

    case ComplexType: {
        auto derived = container_of(canon, struct ComplexType, type);
        return type_sizeof(ctx, derived->elem->base) * 2;
    }

    case ConstantArray: {
        auto derived = container_of(canon, struct ConstantArrayType, type);
        return derived->size * type_sizeof(ctx, derived->elem->base);
    }

    case VariableArray:
    case IncompleteArray:
        return 0;

    case EnumType: {
        auto derived = container_of(canon, struct EnumType, type);
        struct Redecl *redecl = redecl_definition(&derived->decl->redecl);

        auto decl = container_of(redecl, struct EnumDecl, redecl);
        return type_sizeof(ctx, decl->compatible->base);
    }

    case FunctionProto:
        return 1;

    case PointerType:
        return 8;

    case RecordType: {
        auto derived = container_of(canon, struct RecordType, type);
        struct RecordDecl *record = type_record_decl(derived);
        return record->layout ? record->layout->size : 0;
    }

    case GNUVectorType:
    case ExtVectorType: {
        auto derived = container_of(canon, struct VectorType, type);
        if (IsBoolType(derived->elem->base))
            return roundup_pow_of_two(max(derived->count, zu(8))) / 8;

        return roundup_pow_of_two(derived->count * type_sizeof(ctx, derived->elem->base));
    }

    default:
        unreachable();
    }
}

size_t type_alignof(struct ASTContext *ctx, struct Type *type)
{
    switch (type->kind) {
    case ErrorType:
        return 1;

    case AtomicType: {
        auto derived = container_of(type, struct AtomicType, type);
        size_t size = type_sizeof(ctx, derived->value->base);

        if (size == 0 || size > 16)
            return type_alignof(ctx, derived->value->base);

        return roundup_pow_of_two(size);
    }

    case ComplexType: {
        auto derived = container_of(type, struct ComplexType, type);
        return type_alignof(ctx, derived->elem->base);
    }

    case ParenType: {
        auto derived = container_of(type, struct ParenType, type);
        return type_alignof(ctx, derived->sub->base);
    }

    case AutoType: {
        auto derived = container_of(type, struct AutoType, type);
        return type_alignof(ctx, derived->infer->base);
    }

    case TypedefType: {
        auto derived = container_of(type, struct TypedefType, type);
        struct AlignedAttr *attr = attrs_max_aligned(&derived->decl->attrs);
        if (attr && attr->align)
            return attr->align;

        return type_alignof(ctx, derived->decl->type->base);
    }

    case TypeOfType: {
        auto derived = container_of(type, struct TypeOfType, type);

        struct QualType *operand = derived->operand;
        if (derived->is_unqual) {
            operand = type_atomic_unqual(ctx, operand);
        }

        return type_alignof(ctx, operand->base);
    }

    case TypeOfExprType: {
        auto derived = container_of(type, struct TypeOfExprType, type);

        struct QualType *operand = derived->expr->type;
        if (derived->is_unqual) {
            operand = type_atomic_unqual(ctx, operand);
        }

        return type_alignof(ctx, operand->base);
    }

    case BuiltinType:
        return type_sizeof(ctx, type);

    case EnumType: {
        auto derived = container_of(type, struct EnumType, type);
        struct Redecl *redecl = redecl_definition(&derived->decl->redecl);

        auto decl = container_of(redecl, struct EnumDecl, redecl);
        return type_alignof(ctx, decl->compatible->base);
    }

    case BitIntType: {
        auto derived = container_of(type, struct BitIntType, type);
        size_t size = ALIGN(derived->bit_width, 8) / 8;
        size_t limit = target_aarch64(ctx->target) ? 16 : 8;
        return min(roundup_pow_of_two(size), limit);
    }

    case PointerType:
    case FunctionProto:
        return 8;

    case ConstantArray:
    case VariableArray:
    case IncompleteArray: {
        auto derived = container_of(type, struct IncompleteArrayType, type);
        return type_alignof(ctx, derived->elem->base);
    }

    case RecordType: {
        auto derived = container_of(type, struct RecordType, type);
        struct RecordDecl *record = type_record_decl(derived);
        return record->layout ? record->layout->alignment : 1;
    }

    case GNUVectorType:
    case ExtVectorType: {
        size_t size = type_sizeof(ctx, type);
        return target_aarch64(ctx->target) || target_darwin(ctx->target) ? min(size, zu(16)) : size;
    }

    default:
        unreachable();
    }
}

struct mpf_type type_float_semantics(struct ASTContext *ctx, struct Type *type)
{
    struct Type *canon = type_canonical(type);
    assert(IsBuiltinType(canon));

    auto derived = container_of(canon, struct BuiltinType, type);
    switch (derived->class) {
    case Float16:
        return mpf_f16;

    case Float:
        return mpf_f32;

    case Double:
        return mpf_f64;

    case LongDouble:
        if (ctx->target->bits_long_double == 80)
            return mpf_f80;

        if (ctx->target->bits_long_double == 128)
            return mpf_f128;

        return mpf_f64;

    case Float128:
        return mpf_f128;

    default:
        unreachable();
    }
}

bool type_equals(struct ASTContext *ctx, struct QualType *a, struct QualType *b)
{
    a = type_desugar(ctx, a);
    b = type_desugar(ctx, b);

    if (type_kind(a->base) != type_kind(b->base))
        return false;

    if (a->quals != b->quals)
        return false;

    switch (type_kind(a->base)) {
    case ErrorType:
        return true;

    case AtomicType:
    case BuiltinType:
    case BitIntType:
    case ComplexType:
    case EnumType:
    case RecordType:
    case GNUVectorType:
    case ExtVectorType:
        return type_unqual_equals(ctx, a->base, b->base);

    case PointerType: {
        auto ta = type_container_of(a, struct PointerType);
        auto tb = type_container_of(b, struct PointerType);
        return type_equals(ctx, ta->pointee, tb->pointee);
    }

    case ConstantArray: {
        auto ta = type_container_of(a, struct ConstantArrayType);
        auto tb = type_container_of(b, struct ConstantArrayType);
        return (ta->size == tb->size && ta->quals == tb->quals) && type_equals(ctx, ta->elem, tb->elem);
    }

    case VariableArray: {
        auto ta = type_container_of(a, struct VariableArrayType);
        auto tb = type_container_of(b, struct VariableArrayType);
        return (ta->size == tb->size && ta->quals == tb->quals) && type_equals(ctx, ta->elem, tb->elem);
    }

    case IncompleteArray: {
        auto ta = type_container_of(a, struct IncompleteArrayType);
        auto tb = type_container_of(b, struct IncompleteArrayType);
        return (ta->quals == tb->quals) && type_equals(ctx, ta->elem, tb->elem);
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

bool type_unqual_equals(struct ASTContext *ctx, struct Type *a, struct Type *b)
{
    a = type_canonical(a);
    b = type_canonical(b);

    if (a->kind != b->kind)
        return false;

    switch (a->kind) {
    case AtomicType: {
        auto ta = container_of(a, struct AtomicType, type);
        auto tb = container_of(b, struct AtomicType, type);
        return type_unqual_equals(ctx, ta->value->base, tb->value->base);
    }

    case ComplexType: {
        auto ta = container_of(a, struct ComplexType, type);
        auto tb = container_of(b, struct ComplexType, type);
        return type_unqual_equals(ctx, ta->elem->base, tb->elem->base);
    }

    case ErrorType:
        return true;

    case BuiltinType: {
        auto ta = container_of(a, struct BuiltinType, type);
        auto tb = container_of(b, struct BuiltinType, type);
        return ta->class == tb->class;
    }

    case BitIntType: {
        auto ta = container_of(a, struct BitIntType, type);
        auto tb = container_of(b, struct BitIntType, type);
        return (ta->is_unsigned == tb->is_unsigned && ta->bit_width == tb->bit_width);
    }

    case PointerType: {
        auto ta = container_of(a, struct PointerType, type);
        auto tb = container_of(b, struct PointerType, type);
        return type_unqual_equals(ctx, ta->pointee->base, tb->pointee->base);
    }

    case ConstantArray: {
        auto ta = container_of(a, struct ConstantArrayType, type);
        auto tb = container_of(b, struct ConstantArrayType, type);

        if (ta->size != tb->size)
            return false;

        return type_unqual_equals(ctx, ta->elem->base, tb->elem->base);
    }

    case VariableArray: {
        auto ta = container_of(a, struct VariableArrayType, type);
        auto tb = container_of(b, struct VariableArrayType, type);
        return ta->size == tb->size && type_unqual_equals(ctx, ta->elem->base, tb->elem->base);
    }

    case IncompleteArray: {
        auto ta = container_of(a, struct IncompleteArrayType, type);
        auto tb = container_of(b, struct IncompleteArrayType, type);
        return type_unqual_equals(ctx, ta->elem->base, tb->elem->base);
    }

    case GNUVectorType:
    case ExtVectorType: {
        auto ta = container_of(a, struct VectorType, type);
        auto tb = container_of(b, struct VectorType, type);
        return ta->count == tb->count && type_unqual_equals(ctx, ta->elem->base, tb->elem->base);
    }

    case EnumType: {
        auto ta = container_of(a, struct EnumType, type);
        auto tb = container_of(b, struct EnumType, type);
        return redecl_definition(&ta->decl->redecl) == redecl_definition(&tb->decl->redecl);
    }

    case RecordType: {
        auto ta = container_of(a, struct RecordType, type);
        auto tb = container_of(b, struct RecordType, type);
        return type_record_decl(ta) == type_record_decl(tb);
    }

    case FunctionProto: {
        auto ta = container_of(a, struct FunctionProtoType, type);
        auto tb = container_of(b, struct FunctionProtoType, type);

        if (ta->is_vararg != tb->is_vararg)
            return false;

        if (ta->num_params != tb->num_params)
            return false;

        if (!type_unqual_equals(ctx, ta->return_ty->base, tb->return_ty->base))
            return false;

        struct QualType *pa = nullptr;
        struct QualType *pb = nullptr;

        for (size_t i = 0; i < ta->num_params; i++) {
            pa = proto_next(ctx, pa, ta);
            pb = proto_next(ctx, pb, tb);

            if (!type_unqual_equals(ctx, pa->base, pb->base))
                return false;
        }

        return true;
    }

    default:
        unreachable();
    }
}

static bool type_array_size(struct ASTContext *ctx, struct QualType *type, u64 *size)
{
    if (IsConstantArrayType(type->base)) {
        *size = type_container_of(type, struct ConstantArrayType)->size;
        return true;
    }

    if (IsVariableArrayType(type->base)) {
        auto array = type_container_of(type, struct VariableArrayType);
        if (!array->size)
            return false;

        struct ExprConstant *constant = expr_evaluate(ctx, array->size);
        if (!IsIntegerConstant(constant))
            return false;

        auto integral = container_of(constant, struct IntegerConstant, constant);
        *size = mps_to_u64(integral->value);
        return true;
    }

    return false;
}

bool type_compatible(struct ASTContext *ctx, struct QualType *a, struct QualType *b)
{
    a = type_desugar(ctx, a);
    b = type_desugar(ctx, b);

    if (a->quals != b->quals)
        return false;

    if (type_equals(ctx, a, b))
        return true;

    if (IsEnumType(a->base) != IsEnumType(b->base)) {
        struct QualType *enumeration = IsEnumType(a->base) ? a : b;
        struct QualType *other = IsEnumType(a->base) ? b : a;

        auto type = type_container_of(enumeration, struct EnumType);
        struct Redecl *redecl = redecl_definition(&type->decl->redecl);

        auto decl = container_of(redecl, struct EnumDecl, redecl);
        return type_unqual_equals(ctx, decl->compatible->base, other->base);
    }

    if (IsVectorType(a->base) && IsVectorType(b->base)) {
        auto ta = type_container_of(a, struct VectorType);
        auto tb = type_container_of(b, struct VectorType);
        return ta->count == tb->count && type_unqual_equals(ctx, ta->elem->base, tb->elem->base);
    }

    if (IsAtomicType(a->base) && IsAtomicType(b->base)) {
        auto ta = type_container_of(a, struct AtomicType);
        auto tb = type_container_of(b, struct AtomicType);
        return type_compatible(ctx, ta->value, tb->value);
    }

    if (IsPointerType(a->base) && IsPointerType(b->base)) {
        auto ta = type_container_of(a, struct PointerType);
        auto tb = type_container_of(b, struct PointerType);
        return type_compatible(ctx, ta->pointee, tb->pointee);
    }

    if (IsArrayType(a->base) && IsArrayType(b->base)) {
        auto ta = type_container_of(a, struct IncompleteArrayType);
        auto tb = type_container_of(b, struct IncompleteArrayType);

        if (ta->quals != tb->quals)
            return false;

        u64 sa, sb;
        if (type_array_size(ctx, a, &sa) && type_array_size(ctx, b, &sb) && sa != sb)
            return false;

        return type_compatible(ctx, ta->elem, tb->elem);
    }

    if (IsFunctionProtoType(a->base) && IsFunctionProtoType(b->base)) {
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

            struct QualType *ua = type_desugar(ctx, pa);
            struct QualType *ub = type_desugar(ctx, pb);

            ua = type_unqual(ctx, ua);
            ub = type_unqual(ctx, ub);

            if (!type_compatible(ctx, ua, ub))
                return false;
        }

        return true;
    }

    return false;
}

struct QualType *type_composite(struct ASTContext *ctx, struct QualType *a, struct QualType *b)
{
    if (type_equals(ctx, a, b))
        return a;

    struct QualType *t1 = type_desugar(ctx, a);
    struct QualType *t2 = type_desugar(ctx, b);

    if (IsEnumType(t1->base) != IsEnumType(t2->base))
        return IsEnumType(t1->base) ? b : a;

    if (IsVectorType(t1->base))
        return a;

    if (IsAtomicType(t1->base)) {
        auto a1 = type_container_of(t1, struct AtomicType);
        auto a2 = type_container_of(t2, struct AtomicType);

        struct QualType *value = type_composite(ctx, a1->value, a2->value);
        if (value == a1->value)
            return a;

        if (value == a2->value)
            return b;

        struct QualType *atomic = CreateAtomicType(ctx, value);
        return CreateQualType(ctx, atomic->base, t1->quals);
    }

    if (IsPointerType(t1->base)) {
        auto p1 = type_container_of(t1, struct PointerType);
        auto p2 = type_container_of(t2, struct PointerType);

        struct QualType *pointee = type_composite(ctx, p1->pointee, p2->pointee);
        if (pointee == p1->pointee)
            return a;

        if (pointee == p2->pointee)
            return b;

        struct QualType *pointer = CreatePointerType(ctx, pointee);
        return CreateQualType(ctx, pointer->base, t1->quals);
    }

    if (IsArrayType(t1->base)) {
        auto a1 = type_container_of(t1, struct IncompleteArrayType);
        auto a2 = type_container_of(t2, struct IncompleteArrayType);

        // 6.2.7p3: the size comes from a constant size, then a variable length, then an unknown size array.
        struct QualType *array = t1;
        if (IsConstantArrayType(t2->base) || IsIncompleteArrayType(t1->base)) {
            array = t2;
        }

        struct QualType *elem = type_composite(ctx, a1->elem, a2->elem);
        if (type_kind(t1->base) == type_kind(array->base) && elem == a1->elem)
            return a;

        if (type_kind(t2->base) == type_kind(array->base) && elem == a2->elem)
            return b;

        struct QualType *type;
        if (IsConstantArrayType(array->base)) {
            size_t size = type_container_of(array, struct ConstantArrayType)->size;
            type = CreateConstantArrayType(ctx, elem, size, a1->quals);
        } else if (IsVariableArrayType(array->base)) {
            struct Expr *size = type_container_of(array, struct VariableArrayType)->size;
            type = CreateVariableArrayType(ctx, elem, size, a1->quals);
        } else {
            type = CreateIncompleteArrayType(ctx, elem, a1->quals);
        }

        return CreateQualType(ctx, type->base, t1->quals);
    }

    if (IsFunctionProtoType(t1->base)) {
        auto f1 = type_container_of(t1, struct FunctionProtoType);
        auto f2 = type_container_of(t2, struct FunctionProtoType);

        struct QualType *result = type_composite(ctx, f1->return_ty, f2->return_ty);
        bool is_a = result == f1->return_ty;
        bool is_b = result == f2->return_ty;

        struct QualType *p1 = nullptr;
        struct QualType *p2 = nullptr;

        LIST_HEAD(params);
        for (size_t i = 0; i < f1->num_params; i++) {
            p1 = proto_next(ctx, p1, f1);
            p2 = proto_next(ctx, p2, f2);

            struct QualType *u1 = type_desugar(ctx, p1);
            struct QualType *u2 = type_desugar(ctx, p2);

            u1 = type_unqual(ctx, u1);
            u2 = type_unqual(ctx, u2);

            struct QualType *param = type_composite(ctx, u1, u2);
            is_a &= param == u1;
            is_b &= param == u2;

            struct QualType *new = type_dup(ctx, param);
            list_add_tail(&new->node, &params);
        }

        if (is_a)
            return a;

        if (is_b)
            return b;

        return CreateFunctionProtoType(ctx, result, &params, f1->is_vararg);
    }

    unreachable();
}

bool type_representable(struct ASTContext *ctx, struct Type *type, struct mps value)
{
    struct Type *canon = type_canonical(type);
    size_t bits = type_bitsof(ctx, canon);

    if (mps_sign(value) < 0) {
        struct mps inverted = mps_not(value);
        struct mpi sign_bits = mpi_clz(inverted.mpi);
        size_t width = value.size - mpi_to_u64(sign_bits) + 1;
        return width <= bits;
    }

    size_t width = zu(mps_log2(value)) + 1;
    if (IsSignedIntegerOrEnumerationType(ctx, canon))
        return width < bits;

    return width <= bits;
}

struct mps type_normalize_integer(struct ASTContext *ctx, struct Type *type, struct mps value)
{
    struct Type *canon = type_canonical(type);
    size_t size = type_bitsof(ctx, canon);

    if (value.size > size)
        value = mps_reduce(value, size);

    if (value.size < size)
        value = mps_extend(value, size);

    return mps_signed(value, IsSignedIntegerOrEnumerationType(ctx, canon));
}

struct QualType *type_dup(struct ASTContext *ctx, struct QualType *type)
{
    struct QualType *new = arena_bump(&ctx->arena, sizeof *new);
    new->base = type->base;
    new->quals = type->quals;
    return new;
}

struct QualType *type_decay(struct ASTContext *ctx, struct QualType *type)
{
    struct QualType *canon = type_desugar(ctx, type);
    if (IsArrayType(canon->base)) {
        auto array = type_container_of(canon, struct IncompleteArrayType);
        struct QualType *elem = GetElementType(ctx, canon);
        struct QualType *pointer = CreatePointerType(ctx, elem);
        return CreateQualType(ctx, pointer->base, array->quals);
    }

    if (IsFunctionProtoType(canon->base)) {
        return CreatePointerType(ctx, canon);
    }

    return type;
}

struct QualType *type_unqual(struct ASTContext *ctx, struct QualType *type)
{
    if (!type->quals)
        return type;

    return CreateQualType(ctx, type->base, TQ_NONE);
}

struct QualType *type_atomic_unqual(struct ASTContext *ctx, struct QualType *type)
{
    struct QualType *canon = type_desugar(ctx, type);
    if (IsAtomicType(canon->base)) {
        auto atomic = type_container_of(canon, struct AtomicType);
        return atomic->value;
    }

    return type_unqual(ctx, canon->quals == type->quals ? type : canon);
}

struct QualType *type_desugar(struct ASTContext *ctx, struct QualType *type)
{
    while (type != nullptr) {
        if (IsParenType(type->base)) {
            auto derived = type_container_of(type, struct ParenType);
            type = type_mergequal(ctx, derived->sub, type);
            continue;
        }

        if (IsAutoType(type->base)) {
            auto derived = type_container_of(type, struct AutoType);
            type = type_mergequal(ctx, derived->infer, type);
            continue;
        }

        if (IsTypedefType(type->base)) {
            auto derived = type_container_of(type, struct TypedefType);
            type = type_mergequal(ctx, derived->decl->type, type);
            continue;
        }

        if (IsTypeOfType(type->base)) {
            auto derived = type_container_of(type, struct TypeOfType);

            struct QualType *operand = derived->operand;
            if (derived->is_unqual) {
                operand = type_atomic_unqual(ctx, operand);
            }

            type = type_mergequal(ctx, operand, type);
            continue;
        }

        if (IsTypeOfExprType(type->base)) {
            auto derived = type_container_of(type, struct TypeOfExprType);

            struct QualType *operand = derived->expr->type;
            if (derived->is_unqual) {
                operand = type_atomic_unqual(ctx, operand);
            }

            type = type_mergequal(ctx, operand, type);
            continue;
        }

        break;
    }

    return type;
}

struct Type *type_promotion(struct ASTContext *ctx, struct Type *type)
{
    struct Type *canon = type_canonical(type);
    if (target_x86_64(ctx->target) && IsBuiltinClass(canon, Float16))
        return GetFloatType(ctx)->base;

    if (target_x86_64(ctx->target) && IsComplexType(canon)) {
        auto complex = container_of(canon, struct ComplexType, type);
        struct Type *canon = type_canonical(complex->elem->base);

        if (IsBuiltinClass(canon, Float16))
            return CreateComplexType(ctx, GetFloatType(ctx)->base)->base;
    }

    if (target_x86_64(ctx->target) && IsVectorType(canon)) {
        auto vector = container_of(canon, struct VectorType, type);
        struct Type *elem = type_canonical(vector->elem->base);

        if (!IsBuiltinClass(elem, Float16))
            return nullptr;

        if (IsExtVectorType(canon))
            return CreateExtVectorType(ctx, GetFloatType(ctx)->base, vector->count)->base;

        return CreateGNUVectorType(ctx, GetFloatType(ctx)->base, vector->count)->base;
    }

    return nullptr;
}

struct QualType *type_copyqual(struct ASTContext *ctx, struct Type *dst, struct QualType *src)
{
    return CreateQualType(ctx, dst, src->quals);
}

struct QualType *type_mergequal(struct ASTContext *ctx, struct QualType *dst, struct QualType *src)
{
    return CreateQualType(ctx, dst->base, dst->quals | src->quals);
}

struct QualType *UsualUnaryConversions(struct ASTContext *ctx, struct QualType *type)
{
    struct QualType *canon = type_desugar(ctx, type);

    if (IsEnumType(canon->base)) {
        auto type = type_container_of(canon, struct EnumType);
        struct Redecl *redecl = redecl_definition(&type->decl->redecl);

        auto decl = container_of(redecl, struct EnumDecl, redecl);
        return UsualUnaryConversions(ctx, decl->compatible);
    }

    if (!IsBuiltinType(canon->base))
        return canon;

    auto builtin = type_container_of(canon, struct BuiltinType);
    switch (builtin->class) {
    case Bool:
    case Char:
    case SChar:
    case Short:
        return GetIntType(ctx);

    case UChar:
    case UShort: {
        struct QualType *IntTy = GetIntType(ctx);
        struct QualType *UIntTy = GetUIntType(ctx);
        return type_sizeof(ctx, canon->base) < type_sizeof(ctx, IntTy->base) ? IntTy : UIntTy;
    }

    default:
        return canon;
    }
}

static int GetRealRank(struct ASTContext *ctx, struct Type *type)
{
    struct Type *canon = type_canonical(type);

    assert(IsBuiltinType(canon));
    auto builtin = container_of(canon, struct BuiltinType, type);

    switch (builtin->class) {
    case Float16:
        return 1;
    case Float:
        return 2;
    case Double:
        return 3;
    case LongDouble:
        return 4;
    case Float128:
        return 5;
    default:
        unreachable();
    }
}

int GetFloatingTypeOrder(struct ASTContext *ctx, struct Type *a, struct Type *b)
{
    int ra = GetRealRank(ctx, a);
    int rb = GetRealRank(ctx, b);
    return ra - rb;
}

static int GetIntegerRank(struct ASTContext *ctx, struct Type *type)
{
    struct Type *canon = type_canonical(type);
    assert(IsBuiltinType(canon));

    auto builtin = container_of(canon, struct BuiltinType, type);
    switch (builtin->class) {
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

static struct Type *GetEnumIntegerType(struct Type *type)
{
    auto enum_ty = container_of(type, struct EnumType, type);
    struct Redecl *redecl = redecl_definition(&enum_ty->decl->redecl);

    auto decl = container_of(redecl, struct EnumDecl, redecl);
    return type_canonical(decl->compatible->base);
}

static int GetIntegerConversionRank(struct ASTContext *ctx, struct Type *type)
{
    int width = type_bitsof(ctx, type) * 8;
    if (IsBitIntType(type))
        return width;

    return width + GetIntegerRank(ctx, type);
}

int GetIntegerTypeOrder(struct ASTContext *ctx, struct Type *a, struct Type *b)
{
    struct Type *canonA = type_canonical(a);
    struct Type *canonB = type_canonical(b);

    if (IsEnumType(canonA))
        canonA = GetEnumIntegerType(canonA);

    if (IsEnumType(canonB))
        canonB = GetEnumIntegerType(canonB);

    if (type_unqual_equals(ctx, canonA, canonB))
        return 0;

    bool unsignedA = IsUnsignedIntegerOrEnumerationType(ctx, canonA);
    bool unsignedB = IsUnsignedIntegerOrEnumerationType(ctx, canonB);

    int ra = GetIntegerConversionRank(ctx, canonA);
    int rb = GetIntegerConversionRank(ctx, canonB);

    if (unsignedA == unsignedB)
        return ra - rb;

    if (unsignedA)
        return ra >= rb ? 1 : -1;

    return rb >= ra ? -1 : 1;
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
    bool signedA = IsSignedIntegerOrEnumerationType(ctx, a->base);
    bool signedB = IsSignedIntegerOrEnumerationType(ctx, b->base);

    if (signedA == signedB)
        return GetIntegerTypeOrder(ctx, a->base, b->base) >= 0 ? a : b;

    struct QualType *st = signedA ? a : b;
    struct QualType *ut = signedA ? b : a;

    if (GetIntegerTypeOrder(ctx, ut->base, st->base) > 0)
        return ut;

    if (type_bitsof(ctx, st->base) > type_bitsof(ctx, ut->base))
        return st;

    int rank = GetIntegerRank(ctx, st->base);
    return UnsignedIntegerForRank(ctx, rank);
}

struct QualType *ArithmeticConversions(struct ASTContext *ctx, struct QualType *a, struct QualType *b)
{
    if (IsErrorType(a->base) || IsErrorType(b->base))
        return IsErrorType(a->base) ? a : b;

    if (type_unqual_equals(ctx, a->base, b->base))
        return a;

    if (IsComplexType(a->base) || IsComplexType(b->base)) {
        struct QualType *ra = IsComplexType(a->base) ? GetElementType(ctx, a) : a;
        struct QualType *rb = IsComplexType(b->base) ? GetElementType(ctx, b) : b;

        struct QualType *elem;
        if (IsFloatingType(ra->base) || IsFloatingType(rb->base)) {
            if (IsFloatingType(ra->base) && IsFloatingType(rb->base))
                elem = GetFloatingTypeOrder(ctx, ra->base, rb->base) >= 0 ? ra : rb;
            else
                elem = IsFloatingType(ra->base) ? ra : rb;
        } else {
            elem = CommonIntegerType(ctx, ra, rb);
        }

        return CreateComplexType(ctx, elem->base);
    }

    if (IsFloatingType(a->base) || IsFloatingType(b->base)) {
        if (IsFloatingType(a->base) && IsFloatingType(b->base))
            return GetFloatingTypeOrder(ctx, a->base, b->base) >= 0 ? a : b;

        return IsFloatingType(a->base) ? a : b;
    }

    return CommonIntegerType(ctx, a, b);
}

struct QualType *UsualArithmeticConversions(struct ASTContext *ctx, struct QualType *a, struct QualType *b)
{
    struct QualType *ConvLT = UsualUnaryConversions(ctx, a);
    struct QualType *ConvRT = UsualUnaryConversions(ctx, b);
    return ArithmeticConversions(ctx, ConvLT, ConvRT);
}

struct QualType *CreateErrorType(struct ASTContext *ctx)
{
    struct ErrorType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, ErrorType);
    return CreateQualType(ctx, &new->type, TQ_NONE);
}

struct QualType *CreateAtomicType(struct ASTContext *ctx, struct QualType *value)
{
    struct AtomicType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, AtomicType);
    new->value = value;
    return CreateQualType(ctx, &new->type, TQ_NONE);
}

struct QualType *CreateParenType(struct ASTContext *ctx, struct QualType *sub)
{
    struct ParenType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, ParenType);
    new->sub = sub;
    return CreateQualType(ctx, &new->type, TQ_NONE);
}

struct QualType *CreateAutoType(struct ASTContext *ctx, struct QualType *infer)
{
    struct AutoType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, AutoType);
    new->infer = infer ? infer : CreateErrorType(ctx);
    return CreateQualType(ctx, &new->type, TQ_NONE);
}

struct QualType *CreateBitintType(struct ASTContext *ctx, size_t bit_width, bool is_unsigned)
{
    struct BitIntType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, BitIntType);
    new->is_unsigned = is_unsigned;
    new->bit_width = bit_width;
    return CreateQualType(ctx, &new->type, TQ_NONE);
}

struct QualType *CreateComplexType(struct ASTContext *ctx, struct Type *elem)
{
    struct Type *canon = type_canonical(elem);
    assert(IsIntegerType(canon) || IsFloatingType(canon));

    struct ComplexType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, ComplexType);
    new->elem = CreateQualType(ctx, canon, TQ_NONE);
    return CreateQualType(ctx, &new->type, TQ_NONE);
}

struct Type *GetScalarType(struct Type *type)
{
    struct Type *canon = type_canonical(type);
    if (!IsVectorType(canon))
        return canon;

    auto vector = container_of(canon, struct VectorType, type);
    return vector->elem->base;
}

struct QualType *CreateExtVectorType(struct ASTContext *ctx, struct Type *elem, size_t count)
{
    struct Type *canon = type_canonical(elem);
    struct VectorType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, ExtVectorType);
    new->elem = CreateQualType(ctx, canon, TQ_NONE);
    new->count = count;
    return CreateQualType(ctx, &new->type, TQ_NONE);
}

struct QualType *CreateGNUVectorType(struct ASTContext *ctx, struct Type *elem, size_t count)
{
    struct Type *canon = type_canonical(elem);
    struct VectorType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, GNUVectorType);
    new->elem = CreateQualType(ctx, canon, TQ_NONE);
    new->count = count;
    return CreateQualType(ctx, &new->type, TQ_NONE);
}

struct QualType *GetSizeType(struct ASTContext *ctx)
{
    LIST_HEAD(empty);

    struct QualType *ULongTy = GetULongType(ctx);
    const char *symbol = intern_sv(&ctx->driver->intern, sv("__size_t"));
    struct Decl *decl = CreateTypedefDecl(ctx, BuiltinLoc, symbol, ULongTy, &empty);

    auto typedef_decl = container_of(decl, struct TypedefDecl, decl);
    return CreateTypedefType(ctx, typedef_decl);
}

struct QualType *GetWCharType(struct ASTContext *ctx)
{
    return target_aarch64(ctx->target) ? GetUIntType(ctx) : GetIntType(ctx);
}

static struct QualType *GetVaListTagTypeSysvAmd64(struct ASTContext *ctx)
{
    LIST_HEAD(attrs);
    LIST_HEAD(fields);

    struct QualType *uint_ty = GetUIntType(ctx);
    struct QualType *vptr_ty = CreatePointerType(ctx, GetVoidType(ctx));

    const char *gp_offset_symbol = intern_sv(&ctx->driver->intern, sv("gp_offset"));
    struct Decl *gp_offset = CreateFieldDecl(ctx, BuiltinLoc, gp_offset_symbol, uint_ty, &attrs, nullptr);
    list_add_tail(&gp_offset->node, &fields);

    const char *fp_offset_symbol = intern_sv(&ctx->driver->intern, sv("fp_offset"));
    struct Decl *fp_offset = CreateFieldDecl(ctx, BuiltinLoc, fp_offset_symbol, uint_ty, &attrs, nullptr);
    list_add_tail(&fp_offset->node, &fields);

    const char *overflow_area_symbol = intern_sv(&ctx->driver->intern, sv("overflow_arg_area"));
    struct Decl *overflow_area = CreateFieldDecl(ctx, BuiltinLoc, overflow_area_symbol, vptr_ty, &attrs, nullptr);
    list_add_tail(&overflow_area->node, &fields);

    const char *register_area_symbol = intern_sv(&ctx->driver->intern, sv("reg_save_area"));
    struct Decl *register_area = CreateFieldDecl(ctx, BuiltinLoc, register_area_symbol, vptr_ty, &attrs, nullptr);
    list_add_tail(&register_area->node, &fields);

    const char *record_symbol = intern_sv(&ctx->driver->intern, sv("__va_list_tag"));
    struct Decl *record = CreateRecordDecl(ctx, BuiltinLoc, record_symbol, &fields, &attrs, false, true);
    auto record_ty = container_of(record, struct RecordDecl, decl);

    return CreateRecordType(ctx, record_ty);
}

static struct QualType *GetVaListTagTypeAapcs64(struct ASTContext *ctx)
{
    LIST_HEAD(attrs);
    LIST_HEAD(fields);

    struct QualType *int_ty = GetIntType(ctx);
    struct QualType *vptr_ty = CreatePointerType(ctx, GetVoidType(ctx));

    const char *stack_symbol = intern_sv(&ctx->driver->intern, sv("__stack"));
    struct Decl *stack = CreateFieldDecl(ctx, BuiltinLoc, stack_symbol, vptr_ty, &attrs, nullptr);
    list_add_tail(&stack->node, &fields);

    const char *gr_top_symbol = intern_sv(&ctx->driver->intern, sv("__gr_top"));
    struct Decl *gr_top = CreateFieldDecl(ctx, BuiltinLoc, gr_top_symbol, vptr_ty, &attrs, nullptr);
    list_add_tail(&gr_top->node, &fields);

    const char *vr_top_symbol = intern_sv(&ctx->driver->intern, sv("__vr_top"));
    struct Decl *vr_top = CreateFieldDecl(ctx, BuiltinLoc, vr_top_symbol, vptr_ty, &attrs, nullptr);
    list_add_tail(&vr_top->node, &fields);

    const char *gr_offs_symbol = intern_sv(&ctx->driver->intern, sv("__gr_offs"));
    struct Decl *gr_offs = CreateFieldDecl(ctx, BuiltinLoc, gr_offs_symbol, int_ty, &attrs, nullptr);
    list_add_tail(&gr_offs->node, &fields);

    const char *vr_offs_symbol = intern_sv(&ctx->driver->intern, sv("__vr_offs"));
    struct Decl *vr_offs = CreateFieldDecl(ctx, BuiltinLoc, vr_offs_symbol, int_ty, &attrs, nullptr);
    list_add_tail(&vr_offs->node, &fields);

    const char *record_symbol = intern_sv(&ctx->driver->intern, sv("__va_list"));
    struct Decl *record = CreateRecordDecl(ctx, BuiltinLoc, record_symbol, &fields, &attrs, false, true);
    auto record_ty = container_of(record, struct RecordDecl, decl);

    return CreateRecordType(ctx, record_ty);
}

struct QualType *GetVaListType(struct ASTContext *ctx)
{
    if (ctx->va_list)
        return ctx->va_list;

    if (target_x86_64(ctx->target)) {
        struct QualType *va_list_tag = GetVaListTagTypeSysvAmd64(ctx);
        ctx->va_list = CreateConstantArrayType(ctx, va_list_tag, 1, TQ_NONE);
        return ctx->va_list;
    }

    if (target_linux(ctx->target)) {
        ctx->va_list = GetVaListTagTypeAapcs64(ctx);
        return ctx->va_list;
    }

    if (target_darwin(ctx->target)) {
        ctx->va_list = CreatePointerType(ctx, GetVoidType(ctx));
        return ctx->va_list;
    }

    unreachable();
}

struct QualType *GetIntPtrType(struct ASTContext *ctx)
{
    LIST_HEAD(empty);

    struct QualType *LongTy = GetLongType(ctx);
    const char *symbol = intern_sv(&ctx->driver->intern, sv("intptr_t"));
    struct Decl *decl = CreateTypedefDecl(ctx, BuiltinLoc, symbol, LongTy, &empty);

    auto typedef_decl = container_of(decl, struct TypedefDecl, decl);
    return CreateTypedefType(ctx, typedef_decl);
}

struct QualType *GetUIntPtrType(struct ASTContext *ctx)
{
    LIST_HEAD(empty);

    struct QualType *ULongTy = GetULongType(ctx);
    const char *symbol = intern_sv(&ctx->driver->intern, sv("uintptr_t"));
    struct Decl *decl = CreateTypedefDecl(ctx, BuiltinLoc, symbol, ULongTy, &empty);

    auto typedef_decl = container_of(decl, struct TypedefDecl, decl);
    return CreateTypedefType(ctx, typedef_decl);
}

struct QualType *GetPtrdiffType(struct ASTContext *ctx)
{
    LIST_HEAD(empty);

    struct QualType *LongTy = GetLongType(ctx);
    const char *symbol = intern_sv(&ctx->driver->intern, sv("ptrdiff_t"));
    struct Decl *decl = CreateTypedefDecl(ctx, BuiltinLoc, symbol, LongTy, &empty);

    auto typedef_decl = container_of(decl, struct TypedefDecl, decl);
    return CreateTypedefType(ctx, typedef_decl);
}

struct QualType *CreateBuiltinType(struct ASTContext *ctx, enum BuiltinClass class)
{
    struct BuiltinType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, BuiltinType);
    new->class = class;
    return CreateQualType(ctx, &new->type, TQ_NONE);
}

struct QualType *GetPointeeType(struct Type *type)
{
    struct Type *canon = type_canonical(type);
    return container_of(canon, struct PointerType, type)->pointee;
}

struct QualType *CreatePointerType(struct ASTContext *ctx, struct QualType *PointeeTy)
{
    struct PointerType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, PointerType);
    new->pointee = PointeeTy;
    return CreateQualType(ctx, &new->type, TQ_NONE);
}

struct QualType *CreateEnumType(struct ASTContext *ctx, struct EnumDecl *Decl)
{
    struct EnumType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, EnumType);
    new->decl = Decl;
    return CreateQualType(ctx, &new->type, TQ_NONE);
}

struct RecordDecl *type_record_decl(struct RecordType *type)
{
    struct Redecl *redecl = redecl_definition(&type->decl->redecl);
    return container_of(redecl, struct RecordDecl, redecl);
}

struct QualType *CreateRecordType(struct ASTContext *ctx, struct RecordDecl *Decl)
{
    struct RecordType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, RecordType);
    new->decl = Decl;
    return CreateQualType(ctx, &new->type, TQ_NONE);
}

struct QualType *CreateTypedefType(struct ASTContext *ctx, struct TypedefDecl *decl)
{
    struct TypedefType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, TypedefType);
    new->decl = decl;
    return CreateQualType(ctx, &new->type, TQ_NONE);
}

struct QualType *CreateTypeOfType(struct ASTContext *ctx, struct QualType *operand, bool is_unqual)
{
    struct TypeOfType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, TypeOfType);
    new->operand = operand;
    new->is_unqual = is_unqual;
    return CreateQualType(ctx, &new->type, TQ_NONE);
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

    return CreateQualType(ctx, &new->type, TQ_NONE);
}

struct QualType *proto_next(struct ASTContext *ctx, struct QualType *param, struct FunctionProtoType *proto_ty)
{
    struct QualType *it = list_prepare_entry(param, &proto_ty->params, node);
    list_for_each_entry_continue (it, &proto_ty->params, node) {
        if (!IsVoidType(it->base))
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
    list_cut_before(&new->params, params, params);

    struct QualType *it, *next;
    list_for_each_entry_safe (it, next, &new->params, node) {
        struct QualType *decay = type_decay(ctx, it);
        if (decay != it) {
            list_replace(&it->node, &decay->node);
        }

        if (!IsVoidType(decay->base)) {
            new->num_params++;
        }
    }

    return CreateQualType(ctx, &new->type, TQ_NONE);
}

struct QualType *GetElementType(struct ASTContext *ctx, struct QualType *type)
{
    struct QualType *canon = type_desugar(ctx, type);
    if (IsErrorType(canon->base))
        return canon;

    if (IsComplexType(canon->base)) {
        auto complex = type_container_of(canon, struct ComplexType);
        return complex->elem;
    }

    if (IsArrayType(canon->base)) {
        auto array = type_container_of(canon, struct IncompleteArrayType);
        return type_mergequal(ctx, array->elem, canon);
    }

    if (IsPointerType(canon->base)) {
        auto pointer = type_container_of(canon, struct PointerType);
        return pointer->pointee;
    }

    if (IsVectorType(canon->base)) {
        auto vector = type_container_of(canon, struct VectorType);
        return type_mergequal(ctx, vector->elem, canon);
    }

    unreachable();
}

struct QualType *CreateIncompleteArrayType(struct ASTContext *ctx, struct QualType *elem, enum typequal quals)
{
    struct IncompleteArrayType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, IncompleteArray);
    new->elem = elem;
    new->quals = quals;
    return CreateQualType(ctx, &new->type, TQ_NONE);
}

struct QualType *CreateConstantArrayType(struct ASTContext *ctx, struct QualType *elem, size_t size,
                                         enum typequal quals)
{
    struct ConstantArrayType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, ConstantArray);
    new->elem = elem;
    new->size = size;
    new->quals = quals;
    return CreateQualType(ctx, &new->type, TQ_NONE);
}

struct QualType *CreateVariableArrayType(struct ASTContext *ctx, struct QualType *elem, struct Expr *size,
                                         enum typequal quals)
{
    struct VariableArrayType *new = arena_bump(&ctx->arena, sizeof *new);
    type_init(&new->type, VariableArray);
    new->elem = elem;
    new->size = size;
    new->quals = quals;
    return CreateQualType(ctx, &new->type, TQ_NONE);
}
