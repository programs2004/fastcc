#include "parser_type.h"

#include "parser_decl.h"
#include "parser_expr.h"

#include "linux/ilog2.h"

#include <assert.h>

void declspec_init(struct declspec *spec, struct SrcLoc Loc)
{
    spec->type = nullptr;
    spec->tag_decl = nullptr;
    spec->is_invalid = false;

    spec->Loc = Loc;
    spec->quals = TQ_NONE;
    spec->specs = TS_None;

    INIT_LIST_HEAD(&spec->attrs);
}

static bool declspec_has_type(struct declspec *spec)
{
    return spec->type || (spec->specs != TS_None);
}

bool declspec_empty(struct declspec *spec)
{
    if (spec->is_invalid)
        return false;

    if (spec->quals & TQ_AUTO)
        return false;

    return !declspec_has_type(spec);
}

static struct QualType *declspec_to_type(struct parser *ctx, struct declspec *spec, u32 TS)
{
    if (TS & TS_Complex) {
        TS &= ~TS_Complex;

        if (TS == TS_None) {
            report_warning(ctx->report, spec->Loc,
                           "plain '_Complex' requires a type specifier; assuming '_Complex double'");
            return CreateComplexType(ctx->ast, GetDoubleType(ctx->ast)->base);
        }

        struct QualType *elem = declspec_to_type(ctx, spec, TS);
        if (!elem)
            return nullptr;

        if (IsVoidType(elem->base) || IsBoolType(elem->base)) {
            report_error(ctx->report, spec->Loc, "'_Complex %T' is invalid", elem);
            return elem;
        }

        return CreateComplexType(ctx->ast, elem->base);
    }

    switch (TS) {
    case TS_None:
        return nullptr;

    case TS_Float:
        return GetFloatType(ctx->ast);

    case TS_Double:
        return GetDoubleType(ctx->ast);

    case (TS_Long | TS_Double):
        return GetLongDoubleType(ctx->ast);

    case TS_Float16:
        return GetFloat16Type(ctx->ast);

    case TS_Float128:
        return GetFloat128Type(ctx->ast);

    case TS_Void:
        return GetVoidType(ctx->ast);

    case TS_Bool:
        return GetBoolType(ctx->ast);

    case TS_Char:
        return GetCharType(ctx->ast);

    case TS_Char | TS_Signed:
        return GetSCharType(ctx->ast);

    case TS_Char | TS_Unsigned:
        return GetUCharType(ctx->ast);

    case TS_Short:
    case TS_Short | TS_Signed:
    case TS_Short | TS_Int:
    case TS_Short | TS_Int | TS_Signed:
        return GetShortType(ctx->ast);

    case TS_Short | TS_Unsigned:
    case TS_Short | TS_Int | TS_Unsigned:
        return GetUShortType(ctx->ast);

    case TS_Signed:
    case TS_Int:
    case TS_Int | TS_Signed:
        return GetIntType(ctx->ast);

    case TS_Unsigned:
    case TS_Int | TS_Unsigned:
        return GetUIntType(ctx->ast);

    case TS_Long:
    case TS_Long | TS_Signed:
    case TS_Long | TS_Int:
    case TS_Long | TS_Int | TS_Signed:
        return GetLongType(ctx->ast);

    case TS_Long | TS_Unsigned:
    case TS_Long | TS_Int | TS_Unsigned:
        return GetULongType(ctx->ast);

    case TS_LongLong:
    case TS_LongLong | TS_Signed:
    case TS_LongLong | TS_Int:
    case TS_LongLong | TS_Int | TS_Signed:
        return GetLongLongType(ctx->ast);

    case TS_LongLong | TS_Unsigned:
    case TS_LongLong | TS_Int | TS_Unsigned:
        return GetULongLongType(ctx->ast);

    case TS_Int128:
    case TS_Int128 | TS_Signed:
        return CreateBuiltinType(ctx->ast, Int128);

    case TS_Int128 | TS_Unsigned:
        return CreateBuiltinType(ctx->ast, UInt128);
    }

    report_error(ctx->report, spec->Loc, "invalid combination of type specifiers");
    return nullptr;
}

static struct QualType *complete_vector_type(struct parser *ctx, struct QualType *type, struct VectorSizeAttr *attr)
{
    struct QualType *canon = type_desugar(ctx->ast, type);
    if (IsErrorType(canon->base))
        return type;

    if (!IsIntegerType(canon->base) && !IsBitIntType(canon->base) && !IsFloatingType(canon->base)) {
        report_error(ctx->report, attr->Loc, "invalid vector element type '%T'", type);
        return CreateErrorType(ctx->ast);
    }

    size_t bits = type_bitsof(ctx->ast, canon->base);
    if (IsBitIntType(canon->base) && !is_power_of_2(bits)) {
        report_error(ctx->report, attr->Loc, "'_BitInt' vector element width must be a power of 2");
        return CreateErrorType(ctx->ast);
    }

    struct ExprConstant *constant = expr_evaluate(ctx->ast, attr->size);
    if (!IsIntegerConstant(constant)) {
        report_error(ctx->report, attr->Loc, "vector_size attribute requires an integer constant");
        return CreateErrorType(ctx->ast);
    }

    auto integral = container_of(constant, struct IntegerConstant, constant);
    if (mps_sign(integral->value) < 0) {
        report_error(ctx->report, attr->size->Loc, "vector must have non-negative size");
        return CreateErrorType(ctx->ast);
    }

    if (!mps_sign(integral->value)) {
        report_error(ctx->report, attr->Loc, "zero vector size");
        return CreateErrorType(ctx->ast);
    }

    if (mps_log2(integral->value) >= 64) {
        report_error(ctx->report, attr->Loc, "vector size too large");
        return CreateErrorType(ctx->ast);
    }

    size_t size = mps_to_u64(integral->value);
    size_t elem = type_sizeof(ctx->ast, canon->base);
    if (size % elem) {
        report_error(ctx->report, attr->Loc, "vector size not an integral multiple of component size");
        return CreateErrorType(ctx->ast);
    }

    if (size / elem > 0xffffffff) {
        report_error(ctx->report, attr->Loc, "vector size too large");
        return CreateErrorType(ctx->ast);
    }

    struct QualType *new = CreateGNUVectorType(ctx->ast, canon->base, size / elem);
    return type_copyqual(ctx->ast, new->base, canon);
}

static struct QualType *complete_ext_vector_type(struct parser *ctx, struct QualType *type,
                                                 struct ExtVectorTypeAttr *attr)
{
    struct QualType *canon = type_desugar(ctx->ast, type);
    if (IsErrorType(canon->base))
        return type;

    if (!IsIntegralType(canon->base) && !IsFloatingType(canon->base)) {
        report_error(ctx->report, attr->Loc, "invalid vector element type '%T'", type);
        return CreateErrorType(ctx->ast);
    }

    size_t bits = type_bitsof(ctx->ast, canon->base);
    if (IsBitIntType(canon->base) && !is_power_of_2(bits)) {
        report_error(ctx->report, attr->Loc, "'_BitInt' vector element width must be a power of 2");
        return CreateErrorType(ctx->ast);
    }

    struct ExprConstant *constant = expr_evaluate(ctx->ast, attr->count);
    if (!IsIntegerConstant(constant)) {
        report_error(ctx->report, attr->Loc, "ext_vector_type attribute requires an integer constant");
        return CreateErrorType(ctx->ast);
    }

    auto integral = container_of(constant, struct IntegerConstant, constant);
    if (mps_sign(integral->value) < 0) {
        report_error(ctx->report, attr->count->Loc, "vector must have non-negative size");
        return CreateErrorType(ctx->ast);
    }

    if (!mps_sign(integral->value)) {
        report_error(ctx->report, attr->Loc, "zero vector size");
        return CreateErrorType(ctx->ast);
    }

    if (mps_log2(integral->value) >= 32) {
        report_error(ctx->report, attr->Loc, "vector size too large");
        return CreateErrorType(ctx->ast);
    }

    struct QualType *new = CreateExtVectorType(ctx->ast, canon->base, mps_to_u64(integral->value));
    return type_copyqual(ctx->ast, new->base, canon);
}

static struct QualType *build_atomic_type(struct parser *ctx, struct SrcLoc Loc, struct QualType *type)
{
    struct QualType *canon = type_desugar(ctx->ast, type);
    if (IsErrorType(canon->base))
        return type;

    if (!IsCompleteType(ctx->ast, canon->base)) {
        report_error(ctx->report, Loc, "_Atomic cannot be applied to incomplete type '%T' ", type);
        return CreateErrorType(ctx->ast);
    }

    if (IsArrayType(canon->base)) {
        report_error(ctx->report, Loc, "_Atomic cannot be applied to array type '%T' ", type);
        return CreateErrorType(ctx->ast);
    }

    if (IsFunctionProtoType(canon->base)) {
        report_error(ctx->report, Loc, "_Atomic cannot be applied to function type '%T' ", type);
        return CreateErrorType(ctx->ast);
    }

    if (IsAtomicType(canon->base)) {
        report_error(ctx->report, Loc, "_Atomic cannot be applied to atomic type '%T' ", type);
        return CreateErrorType(ctx->ast);
    }

    if (canon->quals) {
        report_error(ctx->report, Loc, "_Atomic cannot be applied to qualified type '%T' ", type);
        return CreateErrorType(ctx->ast);
    }

    if (IsBitIntType(canon->base)) {
        report_error(ctx->report, Loc, "_Atomic cannot be applied to integer type '%T' ", type);
        return CreateErrorType(ctx->ast);
    }

    return CreateAtomicType(ctx->ast, type);
}

static struct QualType *build_qualified_type(struct parser *ctx, struct SrcLoc Loc, struct QualType *type,
                                             enum typequal quals)
{
    // 6.7.4.1p6: other qualifiers along with _Atomic qualify the resulting atomic type.
    struct QualType *canon = type_desugar(ctx->ast, type);
    if ((quals & TQ_ATOMIC) && !IsAtomicType(canon->base)) {
        struct QualType *unqual = type_atomic_unqual(ctx->ast, type);
        type = build_atomic_type(ctx, Loc, unqual);
        quals |= canon->quals;
    }

    struct Type *base = type_canonical(type->base);
    if ((quals & TQ_RESTRICT) && !IsPointerType(base) && !IsErrorType(base)) {
        report_error(ctx->report, Loc, "restrict requires a pointer or reference ('%T' is invalid)", type);
        quals &= ~TQ_RESTRICT;
    }

    type->quals = quals & (TQ_CONST | TQ_RESTRICT | TQ_VOLATILE);
    return type;
}

struct QualType *type_from_declspec(struct parser *ctx, struct declspec *spec)
{
    enum typespec TS = spec->specs;

    if (spec->type) {
        if (IsBitIntType(spec->type->base) && (TS & TS_Complex)) {
            report_error(ctx->report, spec->Loc, "'_Complex _BitInt' is invalid");
            return spec->type;
        }

        if (IsBitIntType(spec->type->base) && (TS == TS_None || TS == TS_Signed || TS == TS_Unsigned)) {
            auto bit_ty = type_container_of(spec->type, struct BitIntType);

            bool is_unsigned = bit_ty->is_unsigned;
            if (TS == TS_Unsigned)
                is_unsigned = true;
            else if (TS == TS_Signed)
                is_unsigned = false;

            size_t width = bit_ty->bit_width;
            if (is_unsigned) {
                if (width < 1) {
                    report_error(ctx->report, spec->Loc, "unsigned _BitInt must have a bit size of at least 1");
                    return spec->type;
                }

                if (width > 128) {
                    report_error(ctx->report, spec->Loc,
                                 "unsigned _BitInt of bit sizes greater than 128 not supported");
                    return spec->type;
                }
            } else {
                if (width < 2) {
                    report_error(ctx->report, spec->Loc, "signed _BitInt must have a bit size of at least 2");
                    return spec->type;
                }

                if (width > 128) {
                    report_error(ctx->report, spec->Loc, "signed _BitInt of bit sizes greater than 128 not supported");
                    return spec->type;
                }
            }

            if (is_unsigned != bit_ty->is_unsigned) {
                spec->type = CreateBitintType(ctx->ast, width, is_unsigned);
            }
        } else if (TS != TS_None) {
            report_error(ctx->report, spec->Loc, "invalid combination of type specifiers");
            return spec->type;
        }
    }

    bool is_auto = (spec->quals & TQ_AUTO);
    if (is_auto && !declspec_has_type(spec))
        return CreateAutoType(ctx->ast, nullptr);

    struct QualType *type = spec->type;
    if (!type) {
        type = declspec_to_type(ctx, spec, TS);
    }

    if (type_invalid(type))
        return nullptr;

    type = build_qualified_type(ctx, spec->Loc, type, spec->quals);

    struct Attr *attr;
    list_for_each_entry (attr, &spec->attrs, node) {
        if (attr->kind == VectorSizeAttr) {
            auto vector = container_of(attr, struct VectorSizeAttr, attr);
            type = complete_vector_type(ctx, type, vector);
        }

        if (attr->kind == ExtVectorTypeAttr) {
            auto vector = container_of(attr, struct ExtVectorTypeAttr, attr);
            type = complete_ext_vector_type(ctx, type, vector);
        }
    }

    return type;
}

struct QualType *type_from_declarator(struct parser *ctx, struct declarator *decl)
{
    struct QualType *type = type_from_declspec(ctx, decl->spec);
    if (type_invalid(type))
        return nullptr;

    struct list_head *it = decl->tails.prev;
    while (it != &decl->tails) {
        auto tail = list_entry(it, struct decltail, node);
        it = tail->node.prev;

        switch (tail->kind) {
        case ParenTail:
            type = CreateParenType(ctx->ast, type);
            break;

        case PointerTail: {
            auto ptr_decl = container_of(tail, struct pointer_tail, tail);
            type = CreatePointerType(ctx->ast, type);
            type = build_qualified_type(ctx, decl->Loc, type, ptr_decl->Quals);
            break;
        }

        case FunctionTail: {
            auto fn_decl = container_of(tail, struct function_tail, tail);
            LIST_HEAD(param_tys);

            struct ParmVarDecl *it;
            list_for_each_entry (it, &fn_decl->params, node) {
                struct QualType *new = type_dup(ctx->ast, it->type);
                list_add_tail(&new->node, &param_tys);
            }

            type = CreateFunctionProtoType(ctx->ast, type, &param_tys, fn_decl->is_vararg);
            break;
        }

        case ArrayTail: {
            auto arr_decl = container_of(tail, struct array_tail, tail);
            if (arr_decl->is_invalid)
                break;

            struct Expr *size = arr_decl->size;
            enum typequal qual = arr_decl->qual & (TQ_CONST | TQ_RESTRICT | TQ_VOLATILE);

            if (arr_decl->is_star) {
                report_error(ctx->report, arr_decl->Loc,
                             "variable length arrays are not supported for the current target");
                type = CreateVariableArrayType(ctx->ast, type, nullptr, qual);
                break;
            }

            if (!size) {
                type = CreateIncompleteArrayType(ctx->ast, type, qual);
                break;
            }

            LValueConversion(ctx->ast, &size);

            struct Type *size_ty = type_canonical(size->type->base);
            if (!IsIntegralType(size_ty)) {
                report_error(ctx->report, size->Loc, "size of array has non-integer type '%T'", size->type);
                break;
            }

            struct ExprConstant *constant = expr_evaluate(ctx->ast, size);
            struct Type *elem = type_canonical(type->base);

            // 6.7.7.3p4: an array whose size is not an integer constant expression
            //            or whose element type does not have a known constant size is a variable length array.
            if (!IsIntegerConstant(constant) || IsVariableArrayType(elem)) {
                report_error(ctx->report, arr_decl->Loc,
                             "variable length arrays are not supported for the current target");
                type = CreateVariableArrayType(ctx->ast, type, size, qual);
                break;
            }

            auto integral = container_of(constant, struct IntegerConstant, constant);
            if (!mps_sign(integral->value)) {
                report_warning(ctx->report, size->Loc, "zero size arrays are an extension");
            }

            if (mps_sign(integral->value) < 0) {
                if (!decl->symbol) {
                    report_error(ctx->report, size->Loc, "array size is negative");
                } else {
                    report_error(ctx->report, size->Loc, "'%s' declared as an array with a negative size",
                                 decl->symbol);
                }
                break;
            }

            if (zu(mps_log2(integral->value)) >= sizeof(size_t) * 8) {
                report_error(ctx->report, size->Loc, "array is too large (%U elements)", integral->value.mpi);
                break;
            }

            type = CreateConstantArrayType(ctx->ast, type, mps_to_u64(integral->value), qual);
            break;
        }
        }
    }

    struct Attr *attr;
    list_for_each_entry (attr, &decl->attrs, node) {
        if (attr->kind == VectorSizeAttr) {
            auto vector = container_of(attr, struct VectorSizeAttr, attr);
            type = complete_vector_type(ctx, type, vector);
        }

        if (attr->kind == ExtVectorTypeAttr) {
            auto vector = container_of(attr, struct ExtVectorTypeAttr, attr);
            type = complete_ext_vector_type(ctx, type, vector);
        }
    }

    return type;
}

void declarator_init(struct declarator *ctx, struct declspec *spec, struct list_head *attrs, bool is_param)
{
    ctx->spec = spec;
    ctx->Loc = spec->Loc;
    ctx->symbol = nullptr;
    ctx->is_param = is_param;

    INIT_LIST_HEAD(&ctx->attrs);
    INIT_LIST_HEAD(&ctx->tails);

    if (attrs) {
        list_cut_before(&ctx->attrs, attrs, attrs);
    }
}

void declarator_set_symbol(struct declarator *ctx, struct SrcLoc Loc, const char *symbol)
{
    ctx->Loc = Loc;
    ctx->symbol = symbol;
}

static void InitDeclTail(struct decltail *decl, enum TailClass kind)
{
    decl->kind = kind;
}

struct decltail *GetPointerTail(struct parser *ctx, enum typequal quals)
{
    struct pointer_tail *new = arena_bump(&ctx->arena, sizeof *new);
    InitDeclTail(&new->tail, PointerTail);
    new->Quals = quals;
    return &new->tail;
}

struct decltail *GetParenTail(struct parser *ctx)
{
    struct paren_tail *new = arena_bump(&ctx->arena, sizeof *new);
    InitDeclTail(&new->tail, ParenTail);
    return &new->tail;
}

struct decltail *GetArrayTail(struct parser *ctx, struct SrcLoc Loc, struct Expr *size_expr, enum typequal qual,
                              bool is_star, bool is_invalid)
{
    struct array_tail *new = arena_bump(&ctx->arena, sizeof *new);
    InitDeclTail(&new->tail, ArrayTail);
    new->Loc = Loc;
    new->qual = qual;
    new->size = size_expr;
    new->is_star = is_star;
    new->is_invalid = is_invalid;
    return &new->tail;
}

struct decltail *GetFunctionTail(struct parser *ctx, struct list_head *params, bool is_vararg)
{
    struct function_tail *new = arena_bump(&ctx->arena, sizeof *new);
    InitDeclTail(&new->tail, FunctionTail);
    new->is_vararg = is_vararg;
    list_cut_before(&new->params, params, params);
    return &new->tail;
}

bool is_type_name(struct parser *ctx)
{
    struct token tt = ctx->lexer->current;
    switch (tt.kind) {
    case AlignasToken:
    case ConstToken:
    case RestrictToken:
    case VolatileToken:
    case AtomicToken:
    case VoidToken:
    case CharToken:
    case ShortToken:
    case IntToken:
    case Int128Token:
    case LongToken:
    case FloatToken:
    case DoubleToken:
    case SignedToken:
    case UnsignedToken:
    case BitintToken:
    case BoolToken:
    case ComplexToken:
    case Decimal32Token:
    case Decimal64Token:
    case Decimal128Token:
    case ImaginaryToken:
    case Float16Token:
    case Float128Token:
    case StructToken:
    case UnionToken:
    case EnumToken:
    case TypeofToken:
    case TypeofUnqualToken:
        return true;

    case IdentToken:
        struct Decl *decl = parser_get(ctx, tt.lexeme.data, NS_IDENT);
        return decl && (decl->kind == TypedefDecl);

    default:
        return false;
    }
}

struct QualType *parse_type_name(struct parser *ctx)
{
    /**
     * type-name:
     *     specifier-qualifier-list abstract-declarator[opt]
     */

    struct declspec spec;
    parse_spec_quals(ctx, &spec);

    struct declarator decl;
    declarator_init(&decl, &spec, nullptr, false);

    parse_declarator(ctx, &decl);
    return type_from_declarator(ctx, &decl);
}

bool is_storage_specifier(struct parser *ctx)
{
    return lexer_is(ctx->lexer, AutoToken) || lexer_is(ctx->lexer, ConstexprToken) ||
           lexer_is(ctx->lexer, ExternToken) || lexer_is(ctx->lexer, RegisterToken) ||
           lexer_is(ctx->lexer, StaticToken) || lexer_is(ctx->lexer, ThreadLocalToken) ||
           lexer_is(ctx->lexer, TypedefToken);
}

static bool is_function_specifier(struct parser *ctx)
{
    return lexer_is(ctx->lexer, InlineToken) || lexer_is(ctx->lexer, NoreturnToken);
}

static bool parse_function_specifier(struct parser *ctx, struct declspec *spec)
{
    /**
     * function-specifier:
     *     inline
     *     _Noreturn
     */

    struct token tt = ctx->lexer->current;
    switch (tt.kind) {
    case InlineToken:
        spec->quals |= TQ_INLINE;
        lexer_advance(ctx->lexer);
        return true;

    case NoreturnToken:
        spec->quals |= TQ_NORETURN;
        lexer_advance(ctx->lexer);
        return true;

    default:
        unreachable();
    }
}

static bool is_type_qualifier(struct parser *ctx)
{
    return lexer_is(ctx->lexer, ConstToken) || lexer_is(ctx->lexer, RestrictToken) ||
           lexer_is(ctx->lexer, VolatileToken) ||
           (lexer_is(ctx->lexer, AtomicToken) && !lexer_next_is(ctx->lexer, LeftParenToken));
}

static bool is_typedef_name(struct parser *ctx)
{
    struct token ident = ctx->lexer->current;
    if (!token_is(&ident, IdentToken))
        return false;

    struct Decl *decl = parser_get(ctx, ident.lexeme.data, NS_IDENT);
    return decl && (decl->kind == TypedefDecl);
}

static bool is_unknown_type_name(struct parser *ctx)
{
    if (!lexer_is(ctx->lexer, IdentToken))
        return false;

    return lexer_next_is(ctx->lexer, IdentToken) || lexer_next_is(ctx->lexer, TypedefToken);
}

bool is_declspec(struct parser *ctx)
{
    return is_function_specifier(ctx) || is_type_qualifier(ctx) || is_type_name(ctx) || is_storage_specifier(ctx);
}

void parse_declspecs(struct parser *ctx, struct declspec *spec)
{
    /**
     * declaration-specifiers:
     *     declaration-specifier attribute-specifier-sequence[opt]
     *     declaration-specifier declaration-specifiers
     *
     * declaration-specifier:
     *     storage-class-specifier
     *     type-specifier-qualifier
     *     function-specifier
     */

    struct token tt = ctx->lexer->current;
    declspec_init(spec, tt.Loc);

    while (true) {
        if (!declspec_empty(spec) && is_typedef_name(ctx))
            break;

        if (is_storage_specifier(ctx)) {
            parse_storage_specifier(ctx, spec);
        } else if (is_function_specifier(ctx)) {
            parse_function_specifier(ctx, spec);
        } else if (is_type_qualifier(ctx)) {
            parse_type_qualifier(ctx, &spec->quals);
        } else if (is_type_name(ctx)) {
            parse_spec_qual(ctx, spec);
        } else if (is_unknown_type_name(ctx)) {
            struct token ident = ctx->lexer->current;
            report_error(ctx->report, ident.Loc, "unknown type name '%S'", ident.lexeme);

            spec->is_invalid = true;
            lexer_advance(ctx->lexer);
        } else {
            break;
        }

        parse_attribute_specifiers_opt(ctx, &spec->attrs);
    }
}

void parse_storage_specifier(struct parser *ctx, struct declspec *spec)
{
    struct token tt = ctx->lexer->current;
    lexer_advance(ctx->lexer);

    switch (tt.kind) {
    case AutoToken:
        spec->quals |= TQ_AUTO;
        return;

    case ConstexprToken:
        spec->quals |= TQ_CONSTEXPR;
        return;

    case ExternToken:
        spec->quals |= TQ_EXTERN;
        return;

    case RegisterToken:
        spec->quals |= TQ_REGISTER;
        return;

    case StaticToken:
        spec->quals |= TQ_STATIC;
        return;

    case TypedefToken:
        spec->quals |= TQ_TYPEDEF;
        return;

    case ThreadLocalToken:
        report_error(ctx->report, tt.Loc, "thread local storage is not supported");
        return;

    default:
        unreachable();
    }
}

struct QualType *parse_storage_specifiers(struct parser *ctx)
{
    struct token tt = ctx->lexer->current;

    struct declspec spec;
    declspec_init(&spec, tt.Loc);

    do {
        parse_storage_specifier(ctx, &spec);
    } while (is_storage_specifier(ctx));

    return type_from_declspec(ctx, &spec);
}

void parse_spec_quals(struct parser *ctx, struct declspec *spec)
{
    /**
     * specifier-qualifier-list:
     *     type-specifier-qualifier attribute-specifier-sequence[opt]
     *     type-specifier-qualifier specifier-qualifier-list
     *
     * type-specifier-qualifier:
     *     type-specifier
     *     type-qualifier
     *     alignment-specifier
     */

    struct token tt = ctx->lexer->current;
    declspec_init(spec, tt.Loc);

    do {
        if (!declspec_empty(spec) && is_typedef_name(ctx))
            break;

        parse_spec_qual(ctx, spec);
        parse_attribute_specifiers_opt(ctx, &spec->attrs);
    } while (is_type_name(ctx));
}

static struct QualType *parse_atomic_specifier(struct parser *ctx)
{
    /**
     * atomic-type-specifier:
     *     _Atomic ( type-name )
     */

    struct token tt = ctx->lexer->current;
    lexer_assert(ctx->lexer, AtomicToken);
    lexer_assert(ctx->lexer, LeftParenToken);

    struct QualType *type = parse_type_name(ctx);
    if (!lexer_match(ctx->lexer, RightParenToken)) {
        lexer_error(ctx->lexer, "expected ')'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    if (type_invalid(type))
        return nullptr;

    return build_atomic_type(ctx, tt.Loc, type);
}

void parse_spec_qual(struct parser *ctx, struct declspec *spec)
{
    /*
     * type-specifier:
     *     void
     *     char
     *     short
     *     int
     *     long
     *     float
     *     double
     *     signed
     *     unsigned
     *     _BitInt ( constant-expression )
     *     bool
     *     _Complex
     *     _Decimal32
     *     _Decimal64
     *     _Decimal128
     *     atomic-type-specifier
     *     struct-or-union-specifier
     *     enum-specifier
     *     typedef-name
     *     typeof-specifier
     *
     * alignment-specifier:
     *     alignas ( type-name )
     *     alignas ( constant-expression )
     *
     * typeof-specifier:
     *     typeof ( typeof-specifier-argument )
     *     typeof_unqual ( typeof-specifier-argument )
     *
     * typeof-specifier-argument:
     *     expression
     *     type-name
     */

    struct token tt = ctx->lexer->current;
    switch (tt.kind) {
    case AlignasToken:
        parse_alignment_specifier(ctx, &spec->attrs);
        return;

    case ConstToken:
    case RestrictToken:
    case VolatileToken:
        parse_type_qualifier(ctx, &spec->quals);
        return;

    case AtomicToken:
        if (lexer_next_is(ctx->lexer, LeftParenToken)) {
            spec->type = parse_atomic_specifier(ctx);
        } else {
            parse_type_qualifier(ctx, &spec->quals);
        }
        return;

    case EnumToken:
        spec->type = parse_enum_specifier(ctx, spec);
        return;

    case StructToken:
    case UnionToken:
        spec->type = parse_record_specifier(ctx, spec);
        return;

    case BitintToken:
    case BoolToken:
    case CharToken:
    case ComplexToken:
    case Decimal32Token:
    case Decimal64Token:
    case Decimal128Token:
    case ImaginaryToken:
    case Float16Token:
    case Float128Token:
    case FloatToken:
    case DoubleToken:
    case IdentToken:
    case Int128Token:
    case IntToken:
    case LongToken:
    case ShortToken:
    case SignedToken:
    case UnsignedToken:
    case VoidToken:
        parse_primary_specifier(ctx, spec);
        return;

    case TypeofToken:
    case TypeofUnqualToken:
        spec->type = parse_typeof_specifier(ctx);
        return;

    default:
        report_error(ctx->report, tt.Loc, "expected a type");
        return;
    }
}

void parse_type_qualifiers_opt(struct parser *ctx, enum typequal *TQ)
{
    /**
     * type-qualifier-list:
     *     type-qualifier
     *     type-qualifier-list type-qualifier
     */

    while (is_type_qualifier(ctx)) {
        parse_type_qualifier(ctx, TQ);
    }
}

void parse_type_qualifier(struct parser *ctx, enum typequal *TQ)
{
    /**
     * type-qualifier:
     *     const
     *     restrict
     *     volatile
     *     _Atomic
     */

    struct token tt = ctx->lexer->current;
    switch (tt.kind) {
    case ConstToken:
        lexer_advance(ctx->lexer);
        *TQ |= TQ_CONST;
        return;

    case RestrictToken:
        lexer_advance(ctx->lexer);
        *TQ |= TQ_RESTRICT;
        return;

    case VolatileToken:
        lexer_advance(ctx->lexer);
        *TQ |= TQ_VOLATILE;
        return;

    case AtomicToken:
        lexer_advance(ctx->lexer);
        *TQ |= TQ_ATOMIC;
        return;

    default:
        unreachable();
    }
}

void parse_alignment_specifier(struct parser *ctx, struct list_head *attrs)
{
    /*
     * alignment-specifier:
     *     alignas ( type-name )
     *     alignas ( constant-expression )
     */

    struct token tt = ctx->lexer->current;
    lexer_assert(ctx->lexer, AlignasToken);

    if (!lexer_match(ctx->lexer, LeftParenToken)) {
        lexer_error(ctx->lexer, "expected '('");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return;
    }

    struct Attr *attr = nullptr;
    if (is_type_name(ctx)) {
        struct QualType *type = parse_type_name(ctx);
        if (type_invalid(type))
            return;

        attr = CreateAlignedTypeAttr(ctx->ast, tt.Loc, type);
    } else {
        struct Expr *expr = parse_constant_expr(ctx);
        if (expr_invalid(expr))
            return;

        attr = CreateAlignedExprAttr(ctx->ast, tt.Loc, expr, false);
    }

    if (!lexer_match(ctx->lexer, RightParenToken)) {
        lexer_error(ctx->lexer, "expected ')'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return;
    }

    list_add_tail(&attr->node, attrs);
}

static bool parse_enum_body(struct parser *ctx, struct QualType *underlying, struct list_head *decls)
{
    /**
     * enumerator-list:
     *     enumerator
     *     enumerator-list , enumerator
     *
     * enumerator:
     *     enumeration-constant attribute-specifier-sequence[opt]
     *     enumeration-constant attribute-specifier-sequence[opt] = constant-expression
     */

    parser_push(ctx);

    bool has_error = false;
    struct EnumConstantDecl *prev = nullptr;

    while (true) {
        if (lexer_is(ctx->lexer, RightBraceToken))
            break;

        struct token ident = ctx->lexer->current;
        if (!lexer_match(ctx->lexer, IdentToken)) {
            report_error(ctx->report, ident.Loc, "expected identifier");
            goto panic;
        }

        LIST_HEAD(attrs);
        parse_attribute_specifiers_opt(ctx, &attrs);

        struct Expr *expr = nullptr;
        if (lexer_match(ctx->lexer, AssignToken)) {
            expr = parse_conditional_expr(ctx);
            if (expr_invalid(expr))
                goto panic;
        }

        struct Decl *item =
            CreateEnumConstantDecl(ctx->ast, ident.Loc, ident.lexeme.data, underlying, expr, prev, &attrs);
        prev = container_of(item, struct EnumConstantDecl, decl);
        list_add_tail(&item->node, decls);

        if (!parser_put(ctx, item->symbol, item, NS_IDENT)) {
            has_error = true;
        }

        struct token tt = ctx->lexer->current;
        if (lexer_match(ctx->lexer, CommaToken))
            continue;

        if (lexer_is(ctx->lexer, IdentToken)) {
            report_error(ctx->report, tt.Loc, "missing ',' between enumerators");
            goto panic;
        }

        if (!lexer_is(ctx->lexer, RightBraceToken)) {
            if (expr != nullptr) {
                report_error(ctx->report, tt.Loc, "expected '}' or ','");
                goto panic;
            } else {
                report_error(ctx->report, tt.Loc, "expected '= constant-expression' or end of enumerator definition");
                goto panic;
            }
        }
    }

    parser_pop(ctx);
    return has_error;

panic:
    parser_skip(ctx, StopAtSemi | StopAtComma | StopAtBrace);
    parser_pop(ctx);
    return true;
}

static void push_enum_constants(struct parser *ctx, struct list_head *enums)
{
    struct Decl *it;
    list_for_each_entry (it, enums, node) {
        assert(it->kind == EnumConstantDecl);
        parser_put(ctx, it->symbol, it, NS_IDENT);
    }
}

struct QualType *parse_enum_specifier(struct parser *ctx, struct declspec *spec)
{
    /**
     * enum-specifier:
     *     enum attribute-specifier-sequence[opt] identifier[opt] enum-type-specifier[opt]
     *         { enumerator-list }
     *     enum attribute-specifier-sequence[opt] identifier[opt] enum-type-specifier[opt]
     *         { enumerator-list , }
     *     enum identifier enum-type-specifier[opt]
     *
     * enum-type-specifier:
     *     : specifier-qualifier-list
     */

    struct token tt = ctx->lexer->current;
    lexer_assert(ctx->lexer, EnumToken);

    LIST_HEAD(attrs);
    parse_attribute_specifiers_opt(ctx, &attrs);

    struct token ident = ctx->lexer->current;
    bool has_ident = lexer_match(ctx->lexer, IdentToken);

    if (!has_ident && !lexer_is(ctx->lexer, LeftBraceToken) && !lexer_is(ctx->lexer, ColonToken)) {
        lexer_error(ctx->lexer, "expected identifier or '{'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    struct QualType *underlying = nullptr;
    if (lexer_match(ctx->lexer, ColonToken)) {
        struct declspec spec;
        parse_spec_quals(ctx, &spec);
        underlying = type_from_declspec(ctx, &spec);

        if (!has_ident && !lexer_is(ctx->lexer, LeftBraceToken)) {
            lexer_error(ctx->lexer, "unnamed enumeration must be a definition");
            parser_skip(ctx, StopAtSemi | StopAtBrace);
            return nullptr;
        }

        if (type_invalid(underlying)) {
            underlying = GetIntType(ctx->ast);
        } else {
            underlying = enum_underlying_type(ctx->ast, spec.Loc, underlying);
        }
    }

    LIST_HEAD(enums);
    bool has_body = false;
    bool has_error = false;

    if (lexer_match(ctx->lexer, LeftBraceToken)) {
        has_error = parse_enum_body(ctx, underlying, &enums);

        if (!lexer_match(ctx->lexer, RightBraceToken)) {
            lexer_error(ctx->lexer, "expected '}'");
            parser_skip(ctx, StopAtSemi | StopAtBrace);
            return nullptr;
        }

        has_body = true;
        if (!has_error && list_empty(&enums)) {
            report_error(ctx->report, tt.Loc, "use of empty enum");
        }
    }

    if (!has_ident) {
        if (!has_error)
            push_enum_constants(ctx, &enums);

        struct Decl *new = CreateEnumDecl(ctx->ast, tt.Loc, nullptr, underlying, &enums, &attrs, true);
        spec->tag_decl = new;

        auto enum_decl = container_of(new, struct EnumDecl, decl);
        return CreateEnumType(ctx->ast, enum_decl);
    }

    struct Decl *tag = parser_get(ctx, ident.lexeme.data, NS_TAG);
    if (!tag) {
        if (!has_error)
            push_enum_constants(ctx, &enums);

        tag = CreateEnumDecl(ctx->ast, tt.Loc, ident.lexeme.data, underlying, &enums, &attrs, has_body);
        spec->tag_decl = tag;
        parser_put(ctx, ident.lexeme.data, tag, NS_TAG);

        auto enum_decl = container_of(tag, struct EnumDecl, decl);
        return CreateEnumType(ctx->ast, enum_decl);
    }

    auto enum_decl = container_of(tag, struct EnumDecl, decl);
    if (enum_decl->kind != EnumDecl) {
        report_error(ctx->report, ident.Loc, "use of '%S' with tag type that does not match previous declaration",
                     ident.lexeme);
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    if (has_body) {
        struct Redecl *redecl = redecl_definition(&enum_decl->redecl);
        auto def = container_of(redecl, struct EnumDecl, redecl);

        if (def->is_definition) {
            if (!underlying && def->underlying) {
                report_error(ctx->report, ident.Loc, "enumeration previously declared with fixed underlying type");
                parser_skip(ctx, StopAtSemi | StopAtBrace);
                return nullptr;
            }

            if (underlying && !def->underlying) {
                report_error(ctx->report, ident.Loc, "enumeration previously declared with nonfixed underlying type");
                parser_skip(ctx, StopAtSemi | StopAtBrace);
                return nullptr;
            }

            if ((underlying && def->underlying) &&
                !type_unqual_equals(ctx->ast, underlying->base, def->underlying->base)) {
                report_error(ctx->report, ident.Loc,
                             "enumeration redeclared with different underlying type '%T' (was '%T')", underlying,
                             def->underlying);
                parser_skip(ctx, StopAtSemi | StopAtBrace);
                return nullptr;
            }

            if (!enum_compatible(ctx->ast, def, &enums)) {
                report_error(ctx->report, ident.Loc, "type 'enum %S' has incompatible definitions", ident.lexeme);
                parser_skip(ctx, StopAtSemi | StopAtBrace);
                return nullptr;
            }

            return CreateEnumType(ctx->ast, def);
        }

        if (!has_error) {
            push_enum_constants(ctx, &enums);
        }

        tag = CreateEnumDecl(ctx->ast, tt.Loc, ident.lexeme.data, underlying, &enums, &attrs, true);
        enum_decl = container_of(tag, struct EnumDecl, decl);

        spec->tag_decl = tag;
        parser_put(ctx, ident.lexeme.data, tag, NS_TAG);
    }

    return CreateEnumType(ctx->ast, enum_decl);
}

struct QualType *parse_record_specifier(struct parser *ctx, struct declspec *spec)
{
    /**
     * struct-or-union-specifier:
     *     struct-or-union attribute-specifier-sequence[opt] identifier[opt] { member-declaration-list }
     *     struct-or-union attribute-specifier-sequence[opt] identifier
     *
     * struct-or-union:
     *     struct
     *     union
     */

    bool is_union = lexer_is(ctx->lexer, UnionToken);

    struct token tt = ctx->lexer->current;
    lexer_advance(ctx->lexer);

    LIST_HEAD(attrs);
    parse_attribute_specifiers_opt(ctx, &attrs);

    struct token ident = ctx->lexer->current;
    bool has_ident = lexer_match(ctx->lexer, IdentToken);

    LIST_HEAD(fields);
    struct Decl *tag = nullptr;

    bool has_body = false;
    if (lexer_is(ctx->lexer, LeftBraceToken)) {
        size_t alignment = pp_parser_alignment(&ctx->lexer->pp_parser);
        if (alignment > 0) {
            struct Attr *new = CreateMaxFieldAlignmentAttr(ctx->ast, BuiltinLoc, alignment * 8);
            list_add_tail(&new->node, &attrs);
        }

        lexer_advance(ctx->lexer);

        if (has_ident) {
            tag = parser_get(ctx, ident.lexeme.data, NS_TAG);
            if (!tag) {
                LIST_HEAD(tag_attrs);
                LIST_HEAD(tag_fields);

                tag = CreateRecordDecl(ctx->ast, tt.Loc, ident.lexeme.data, &tag_fields, &tag_attrs, is_union, false);
                parser_put(ctx, ident.lexeme.data, tag, NS_TAG);
            }
        }

        if (!lexer_is(ctx->lexer, RightBraceToken)) {
            parse_member_decls(ctx, &fields, is_union);
        } else {
            report_warning(ctx->report, tt.Loc, "empty %s is a GNU extension", is_union ? "union" : "struct");
        }

        if (!lexer_match(ctx->lexer, RightBraceToken)) {
            lexer_error(ctx->lexer, "expected '}'");
            parser_skip(ctx, ConsumeAtBrace);
            return nullptr;
        }

        has_body = true;
        parse_attribute_specifiers_opt(ctx, &attrs);
    }

    if (!has_ident) {
        if (!has_body) {
            report_error(ctx->report, tt.Loc, "declaration of anonymous %s must be a definition",
                         is_union ? "union" : "struct");
            return CreateErrorType(ctx->ast);
        }

        struct Decl *new = CreateRecordDecl(ctx->ast, tt.Loc, nullptr, &fields, &attrs, is_union, true);
        spec->tag_decl = new;

        auto record = container_of(new, struct RecordDecl, decl);
        return CreateRecordType(ctx->ast, record);
    }

    if (!has_body && !list_empty(&attrs) && !lexer_is(ctx->lexer, SemicolonToken)) {
        lexer_error(ctx->lexer, "an attribute list cannot appear here");
    }

    if (!tag) {
        tag = parser_get(ctx, ident.lexeme.data, NS_TAG);
    }

    if (!tag) {
        tag = CreateRecordDecl(ctx->ast, tt.Loc, ident.lexeme.data, &fields, &attrs, is_union, has_body);

        spec->tag_decl = tag;
        parser_put(ctx, ident.lexeme.data, tag, NS_TAG);

        auto record = container_of(tag, struct RecordDecl, decl);
        return CreateRecordType(ctx->ast, record);
    }

    auto record = container_of(tag, struct RecordDecl, decl);
    if (record->kind != RecordDecl) {
        lexer_error(ctx->lexer, "use of '%S' with tag type that does not match previous declaration", ident.lexeme);
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    if (record->is_union != is_union) {
        lexer_error(ctx->lexer, "use of '%S' with tag type that does not match previous declaration", ident.lexeme);
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    if (has_body) {
        if (!record_compatible(ctx->ast, &fields, &record->fields)) {
            lexer_error(ctx->lexer, "type '%S' has incompatible definitions", ident.lexeme);
            parser_skip(ctx, StopAtSemi | StopAtBrace);
            return nullptr;
        }

        tag = CreateRecordDecl(ctx->ast, tt.Loc, ident.lexeme.data, &fields, &attrs, is_union, true);
        record = container_of(tag, struct RecordDecl, decl);

        spec->tag_decl = tag;
        parser_put(ctx, ident.lexeme.data, tag, NS_TAG);

        return CreateRecordType(ctx->ast, record);
    }

    if (lexer_is(ctx->lexer, SemicolonToken)) {
        tag = CreateRecordDecl(ctx->ast, tt.Loc, ident.lexeme.data, &fields, &attrs, is_union, false);
        record = container_of(tag, struct RecordDecl, decl);

        spec->tag_decl = tag;
        parser_put(ctx, ident.lexeme.data, tag, NS_TAG);
    }

    return CreateRecordType(ctx->ast, record);
}

struct QualType *parse_bitint_specifier(struct parser *ctx, struct SrcLoc Loc)
{
    if (!lexer_match(ctx->lexer, LeftParenToken)) {
        lexer_error(ctx->lexer, "expected '('");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    struct Expr *bits = parse_constant_expr(ctx);
    if (expr_invalid(bits))
        return nullptr;

    if (!lexer_match(ctx->lexer, RightParenToken)) {
        lexer_error(ctx->lexer, "expected ')'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    struct IntegerConstant *integral = expr_evaluate_integer(ctx->ast, bits);
    if (!integral)
        return nullptr;

    return CreateBitintType(ctx->ast, mps_to_u64(integral->value), false);
}

struct QualType *parse_typeof_specifier(struct parser *ctx)
{
    struct token tt = ctx->lexer->current;
    lexer_advance(ctx->lexer);

    if (!lexer_match(ctx->lexer, LeftParenToken)) {
        lexer_error(ctx->lexer, "expected '(' after '%S'", tt.lexeme);
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    struct QualType *type = nullptr;
    bool is_unqual = token_is(&tt, TypeofUnqualToken);

    if (is_type_name(ctx)) {
        struct QualType *operand = parse_type_name(ctx);
        type = CreateTypeOfType(ctx->ast, operand, is_unqual);
    } else {
        struct Expr *expr = parse_expr(ctx);
        if (expr_invalid(expr))
            return nullptr;

        expr = CreateParenExpr(ctx->ast, expr->Loc, expr);
        type = CreateTypeOfExprType(ctx->ast, expr, is_unqual);
    }

    if (!lexer_match(ctx->lexer, RightParenToken)) {
        lexer_error(ctx->lexer, "expected ')'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    return type;
}

static void add_spec(struct parser *ctx, struct declspec *spec, enum typespec new, struct SrcLoc Loc)
{
    if (spec->specs & new) {
        report_error(ctx->report, Loc, "cannot combine with previous declaration specifier");
        return;
    }

    spec->specs |= new;
}

void parse_primary_specifier(struct parser *ctx, struct declspec *spec)
{
    struct token tt = ctx->lexer->current;
    lexer_advance(ctx->lexer);

    switch (tt.kind) {
    case VoidToken:
        add_spec(ctx, spec, TS_Void, tt.Loc);
        return;

    case BoolToken:
        add_spec(ctx, spec, TS_Bool, tt.Loc);
        return;

    case CharToken:
        add_spec(ctx, spec, TS_Char, tt.Loc);
        return;

    case SignedToken:
        add_spec(ctx, spec, TS_Signed, tt.Loc);
        return;

    case UnsignedToken:
        add_spec(ctx, spec, TS_Unsigned, tt.Loc);
        return;

    case ShortToken:
        add_spec(ctx, spec, TS_Short, tt.Loc);
        return;

    case IntToken:
        add_spec(ctx, spec, TS_Int, tt.Loc);
        return;

    case LongToken:
        if (spec->specs & TS_LongLong) {
            report_error(ctx->report, tt.Loc, "cannot combine with previous declaration specifier");
            return;
        }

        if (spec->specs & TS_Long) {
            spec->specs &= ~TS_Long;
            spec->specs |= TS_LongLong;
            return;
        }

        spec->specs |= TS_Long;
        return;

    case Int128Token:
        add_spec(ctx, spec, TS_Int128, tt.Loc);
        return;

    case FloatToken:
        add_spec(ctx, spec, TS_Float, tt.Loc);
        return;

    case DoubleToken:
        add_spec(ctx, spec, TS_Double, tt.Loc);
        return;

    case Float16Token:
        add_spec(ctx, spec, TS_Float16, tt.Loc);
        return;

    case Float128Token:
        if (!target_x86_64(ctx->ast->target) || !target_linux(ctx->ast->target))
            report_error(ctx->report, tt.Loc, "__float128 is not supported on this target");

        add_spec(ctx, spec, TS_Float128, tt.Loc);
        return;

    case Decimal32Token:
    case Decimal64Token:
    case Decimal128Token:
        report_error(ctx->report, tt.Loc, "GNU decimal type extension not supported");
        return;

    case ComplexToken:
        add_spec(ctx, spec, TS_Complex, tt.Loc);
        return;

    case ImaginaryToken:
        report_error(ctx->report, tt.Loc, "imaginary types are not supported");
        return;

    case BitintToken:
        if (spec->type) {
            lexer_error(ctx->lexer, "cannot combine with previous declaration specifier");
            return;
        }

        spec->type = parse_bitint_specifier(ctx, tt.Loc);
        return;

    case IdentToken: {
        if (spec->type) {
            lexer_error(ctx->lexer, "cannot combine with previous declaration specifier");
            return;
        }

        struct Decl *decl = parser_get(ctx, tt.lexeme.data, NS_IDENT);
        assert(decl && decl->kind == TypedefDecl);

        auto typedef_decl = container_of(decl, struct TypedefDecl, decl);
        spec->type = CreateTypedefType(ctx->ast, typedef_decl);
        return;
    }

    default:
        unreachable();
    }
}

bool is_attribute_specifier(struct parser *ctx)
{
    if (lexer_is(ctx->lexer, AttributeToken))
        return true;

    return lexer_is(ctx->lexer, LeftSquareToken) && lexer_next_is(ctx->lexer, LeftSquareToken);
}

void parse_attribute_specifiers_opt(struct parser *ctx, struct list_head *attrs)
{
    /**
     * attribute-specifier-sequence:
     *     attribute-specifier-sequence[opt] attribute-specifier
     */

    while (is_attribute_specifier(ctx)) {
        if (lexer_is(ctx->lexer, AttributeToken)) {
            parse_gnu_attribute_specifier(ctx, attrs);
        } else {
            parse_attribute_specifier(ctx, attrs);
        }
    }
}

static void parse_balanced_tokens_opt(struct parser *ctx)
{
    if (lexer_is(ctx->lexer, LeftParenToken))
        parse_balanced_tokens(ctx);
}

static void parse_attribute(struct parser *ctx, struct token tt, struct list_head *attrs)
{
    if (!sv_strcmp(tt.lexeme, sv("deprecated")) || !sv_strcmp(tt.lexeme, sv("__deprecated__"))) {
        struct Attr *new = CreateAttr(ctx->ast, DeprecatedAttr, tt.Loc);
        list_add_tail(&new->node, attrs);
        parse_balanced_tokens_opt(ctx);
        return;
    }

    if (!sv_strcmp(tt.lexeme, sv("fallthrough")) || !sv_strcmp(tt.lexeme, sv("__fallthrough__"))) {
        struct Attr *new = CreateAttr(ctx->ast, FallthroughAttr, tt.Loc);
        list_add_tail(&new->node, attrs);
        parse_balanced_tokens_opt(ctx);
        return;
    }

    if (!sv_strcmp(tt.lexeme, sv("maybe_unused")) || !sv_strcmp(tt.lexeme, sv("__maybe_unused__"))) {
        struct Attr *new = CreateAttr(ctx->ast, MaybeUnusedAttr, tt.Loc);
        list_add_tail(&new->node, attrs);
        parse_balanced_tokens_opt(ctx);
        return;
    }

    if (!sv_strcmp(tt.lexeme, sv("nodiscard")) || !sv_strcmp(tt.lexeme, sv("__nodiscard__"))) {
        struct Attr *new = CreateAttr(ctx->ast, NodiscardAttr, tt.Loc);
        list_add_tail(&new->node, attrs);
        parse_balanced_tokens_opt(ctx);
        return;
    }

    if (!sv_strcmp(tt.lexeme, sv("noreturn")) || !sv_strcmp(tt.lexeme, sv("_Noreturn")) ||
        !sv_strcmp(tt.lexeme, sv("__noreturn__")) || !sv_strcmp(tt.lexeme, sv("___Noreturn__"))) {
        struct Attr *new = CreateAttr(ctx->ast, NoreturnAttr, tt.Loc);
        list_add_tail(&new->node, attrs);
        parse_balanced_tokens_opt(ctx);
        return;
    }

    if (!sv_strcmp(tt.lexeme, sv("unsequenced")) || !sv_strcmp(tt.lexeme, sv("__unsequenced__"))) {
        struct Attr *new = CreateAttr(ctx->ast, UnsequencedAttr, tt.Loc);
        list_add_tail(&new->node, attrs);
        parse_balanced_tokens_opt(ctx);
        return;
    }

    if (!sv_strcmp(tt.lexeme, sv("reproducible")) || !sv_strcmp(tt.lexeme, sv("__reproducible__"))) {
        struct Attr *new = CreateAttr(ctx->ast, ReproducibleAttr, tt.Loc);
        list_add_tail(&new->node, attrs);
        parse_balanced_tokens_opt(ctx);
        return;
    }

    parse_balanced_tokens_opt(ctx);
}

static bool parse_attribute_arguments(struct parser *ctx, struct list_head *args)
{
    if (!lexer_match(ctx->lexer, LeftParenToken))
        return true;

    while (!lexer_is(ctx->lexer, RightParenToken)) {
        struct Expr *arg = parse_assign_expr(ctx);
        if (expr_invalid(arg)) {
            parser_skip(ctx, StopAtSemi | StopAtBrace);
            return false;
        }

        list_add_tail(&arg->node, args);

        if (!lexer_match(ctx->lexer, CommaToken))
            break;
    }

    if (!lexer_match(ctx->lexer, RightParenToken)) {
        lexer_error(ctx->lexer, "expected ')'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return false;
    }

    return true;
}

static bool parse_attribute_gnu(struct parser *ctx, struct token tt, struct list_head *attrs)
{
    if (!sv_strcmp(tt.lexeme, sv("always_inline")) || !sv_strcmp(tt.lexeme, sv("__always_inline__"))) {
        struct Attr *new = CreateAttr(ctx->ast, AlwaysInlineAttr, tt.Loc);
        list_add_tail(&new->node, attrs);
        parse_balanced_tokens_opt(ctx);
        return true;
    }

    if (!sv_strcmp(tt.lexeme, sv("aligned"))) {
        if (!lexer_match(ctx->lexer, LeftParenToken)) {
            lexer_error(ctx->lexer, "expected '('");
            return true;
        }

        struct Expr *expr = parse_constant_expr(ctx);
        if (expr_invalid(expr))
            return true;

        if (!lexer_match(ctx->lexer, RightParenToken)) {
            lexer_error(ctx->lexer, "expected ')'");
            parser_skip(ctx, StopAtSemi | StopAtParen);
            return true;
        }

        struct Attr *new = CreateAlignedExprAttr(ctx->ast, tt.Loc, expr, true);
        list_add_tail(&new->node, attrs);
        return true;
    }

    if (!sv_strcmp(tt.lexeme, sv("vector_size")) || !sv_strcmp(tt.lexeme, sv("__vector_size__"))) {
        LIST_HEAD(args);
        if (!parse_attribute_arguments(ctx, &args))
            return false;

        if (!list_is_singular(&args)) {
            report_error(ctx->report, tt.Loc, "'%S' attribute takes one argument", tt.lexeme);
            return true;
        }

        auto size = list_first_entry(&args, struct Expr, node);
        list_del_init(&size->node);

        struct Attr *new = CreateVectorSizeAttr(ctx->ast, tt.Loc, size);
        list_add_tail(&new->node, attrs);
        return true;
    }

    if (!sv_strcmp(tt.lexeme, sv("ext_vector_type")) || !sv_strcmp(tt.lexeme, sv("__ext_vector_type__"))) {
        LIST_HEAD(args);
        if (!parse_attribute_arguments(ctx, &args))
            return false;

        if (!list_is_singular(&args)) {
            report_error(ctx->report, tt.Loc, "'%S' attribute takes one argument", tt.lexeme);
            report_error(ctx->report, tt.Loc, "'%S' attribute takes one argument", tt.lexeme);
            return true;
        }

        auto count = list_first_entry(&args, struct Expr, node);
        list_del_init(&count->node);

        struct Attr *new = CreateExtVectorTypeAttr(ctx->ast, tt.Loc, count);
        list_add_tail(&new->node, attrs);
        return true;
    }

    parse_attribute(ctx, tt, attrs);
    return true;
}

void parse_attribute_specifier(struct parser *ctx, struct list_head *attrs)
{
    /**
     * attribute-specifier:
     *     [ [ attribute-list ] ]
     *
     * attribute-list:
     *     attribute[opt]
     *     attribute-list , attribute[opt]
     */

    if (!lexer_match(ctx->lexer, LeftSquareToken)) {
        lexer_error(ctx->lexer, "expected '['");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return;
    }

    if (!lexer_match(ctx->lexer, LeftSquareToken)) {
        lexer_error(ctx->lexer, "expected '['");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return;
    }

    do {
        if (lexer_is(ctx->lexer, RightSquareToken))
            break;

        struct token tt = ctx->lexer->current;
        if (!lexer_match(ctx->lexer, IdentToken)) {
            report_error(ctx->report, tt.Loc, "expected identifier");
            parser_skip(ctx, StopAtSemi | StopAtBrace);
            return;
        }

        if (lexer_match(ctx->lexer, ColonColonToken)) {
            tt = ctx->lexer->current;
            if (!lexer_match(ctx->lexer, IdentToken)) {
                report_error(ctx->report, tt.Loc, "expected identifier");
                parser_skip(ctx, StopAtSemi | StopAtBrace);
                return;
            }
        }

        parse_attribute(ctx, tt, attrs);
    } while (lexer_match(ctx->lexer, CommaToken));

    if (!lexer_match(ctx->lexer, RightSquareToken)) {
        lexer_error(ctx->lexer, "expected ']'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return;
    }

    if (!lexer_match(ctx->lexer, RightSquareToken)) {
        lexer_error(ctx->lexer, "expected ']'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return;
    }
}

void parse_gnu_attribute_specifier(struct parser *ctx, struct list_head *attrs)
{
    lexer_advance(ctx->lexer);

    if (!lexer_match(ctx->lexer, LeftParenToken)) {
        lexer_error(ctx->lexer, "expected '('");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return;
    }

    if (!lexer_match(ctx->lexer, LeftParenToken)) {
        lexer_error(ctx->lexer, "expected '('");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return;
    }

    while (!lexer_is(ctx->lexer, RightParenToken)) {
        struct token tt = ctx->lexer->current;
        lexer_advance(ctx->lexer);

        if (!parse_attribute_gnu(ctx, tt, attrs))
            return;

        if (!lexer_match(ctx->lexer, CommaToken))
            break;
    }

    if (!lexer_match(ctx->lexer, RightParenToken)) {
        lexer_error(ctx->lexer, "expected ')'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return;
    }

    if (!lexer_match(ctx->lexer, RightParenToken)) {
        lexer_error(ctx->lexer, "expected ')'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return;
    }
}

void parse_balanced_token(struct parser *ctx)
{
    /**
     * balanced-token:
     *     ( balanced-token-sequence[opt] )
     *     [ balanced-token-sequence[opt] ]
     *     { balanced-token-sequence[opt] }
     *     any token other than a parenthesis, a bracket, or a brace
     */

    if (lexer_match(ctx->lexer, LeftParenToken)) {
        parse_balanced_tokens(ctx);

        if (!lexer_match(ctx->lexer, RightParenToken)) {
            lexer_error(ctx->lexer, "expected ')'");
            parser_skip(ctx, StopAtSemi | StopAtBrace);
            return;
        }
    } else if (lexer_match(ctx->lexer, LeftBraceToken)) {
        parse_balanced_tokens(ctx);

        if (!lexer_match(ctx->lexer, RightBraceToken)) {
            lexer_error(ctx->lexer, "expected '}'");
            parser_skip(ctx, StopAtSemi | StopAtBrace);
            return;
        }
    } else if (lexer_match(ctx->lexer, LeftSquareToken)) {
        parse_balanced_tokens(ctx);

        if (!lexer_match(ctx->lexer, RightSquareToken)) {
            lexer_error(ctx->lexer, "expected ']'");
            parser_skip(ctx, StopAtSemi | StopAtBrace);
            return;
        }
    } else {
        lexer_advance(ctx->lexer);
    }
}

void parse_balanced_tokens(struct parser *ctx)
{
    /**
     * balanced-token-sequence:
     *     balanced-token
     *     balanced-token-sequence balanced-token
     */

    while (!lexer_is(ctx->lexer, EOFToken)) {
        if (lexer_is(ctx->lexer, RightParenToken))
            break;

        if (lexer_is(ctx->lexer, RightBraceToken))
            break;

        if (lexer_is(ctx->lexer, RightSquareToken))
            break;

        parse_balanced_token(ctx);
    }
}
