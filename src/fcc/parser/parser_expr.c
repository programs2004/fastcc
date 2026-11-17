#include "parser_expr.h"

#include "parser_stmt.h"
#include "parser_type.h"
#include "pp_parser_expr.h"

#include <assert.h>
#include <string.h>

static struct Expr *parse_syntactic_initializer(struct parser *ctx);

static bool parse_designators(struct parser *ctx, struct list_head *designators)
{
    /**
     * designation:
     *     designator-list =
     *
     * designator-list:
     *     designator
     *     designator-list designator
     *
     * designator:
     *     [ constant-expression ]
     *     [ constant-expression ... constant-expression ]
     *     . identifier
     */

    while (true) {
        if (lexer_match(ctx->lexer, AssignToken))
            return true;

        struct token tt = ctx->lexer->current;
        if (lexer_match(ctx->lexer, DotToken)) {
            struct token ident = ctx->lexer->current;
            if (!lexer_match(ctx->lexer, IdentToken)) {
                lexer_error(ctx->lexer, "expected identifier");
                return false;
            }

            struct Designator *designator = CreateFieldDesignator(ctx->ast, tt.Loc, ident.lexeme);
            list_add_tail(&designator->node, designators);
            continue;
        }

        if (lexer_match(ctx->lexer, LeftSquareToken)) {
            struct Expr *start = parse_constant_expr(ctx);
            if (expr_invalid(start))
                return false;

            if (lexer_match(ctx->lexer, EllipsisToken)) {
                struct Expr *end = parse_constant_expr(ctx);
                if (expr_invalid(end))
                    return false;

                struct Designator *new = CreateArrayRangeDesignator(ctx->ast, tt.Loc, start, end);
                list_add_tail(&new->node, designators);
            } else {
                struct Designator *new = CreateArrayDesignator(ctx->ast, tt.Loc, start);
                list_add_tail(&new->node, designators);
            }

            if (!lexer_match(ctx->lexer, RightSquareToken)) {
                lexer_error(ctx->lexer, "expected ']'");
                return false;
            }

            continue;
        }

        lexer_error(ctx->lexer, "expected '=' or another designator");
        return false;
    }
}

static struct Expr *parse_designated_initializer(struct parser *ctx)
{
    LIST_HEAD(designators);
    struct token tt = ctx->lexer->current;

    if (!parse_designators(ctx, &designators))
        return nullptr;

    struct Expr *init = parse_syntactic_initializer(ctx);
    if (expr_invalid(init))
        return nullptr;

    return CreateDesignatedInitExpr(ctx->ast, tt.Loc, init, &designators);
}

static struct Expr *parse_syntactic_braced_initializer(struct parser *ctx)
{
    /**
     * initializer-list:
     *     designation[opt] initializer
     *     initializer-list , designation[opt] initializer
     *
     * braced-initializer:
     *     { }
     *     { initializer-list }
     *     { initializer-list , }
     */

    struct token tt = ctx->lexer->current;
    lexer_assert(ctx->lexer, LeftBraceToken);

    LIST_HEAD(inits);

    do {
        if (lexer_is(ctx->lexer, RightBraceToken))
            break;

        struct Expr *expr;
        if (lexer_is(ctx->lexer, DotToken) || lexer_is(ctx->lexer, LeftSquareToken)) {
            expr = parse_designated_initializer(ctx);
        } else {
            expr = parse_syntactic_initializer(ctx);
        }

        if (expr_invalid(expr))
            return nullptr;

        list_add_tail(&expr->node, &inits);
    } while (lexer_match(ctx->lexer, CommaToken));

    if (!lexer_match(ctx->lexer, RightBraceToken)) {
        lexer_error(ctx->lexer, "expected '}'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
    }

    return CreateInitListExpr(ctx->ast, tt.Loc, &inits);
}

static struct Expr *parse_syntactic_initializer(struct parser *ctx)
{
    if (lexer_is(ctx->lexer, LeftBraceToken))
        return parse_syntactic_braced_initializer(ctx);

    return parse_assign_expr(ctx);
}

struct Expr *parse_braced_initializer(struct parser *ctx, struct QualType *type)
{
    struct Expr *expr = parse_syntactic_braced_initializer(ctx);
    if (expr_invalid(expr))
        return nullptr;

    auto init = container_of(expr, struct InitListExpr, expr);
    return CompleteInitListExpr(ctx->ast, init, type);
}

struct Expr *parse_initializer(struct parser *ctx, struct QualType *type)
{
    /**
     * initializer:
     *     assignment-expression
     *     braced-initializer
     */

    if (lexer_is(ctx->lexer, LeftBraceToken))
        return parse_braced_initializer(ctx, type);

    return parse_assign_expr(ctx);
}

static bool token_is_float(struct sv tt)
{
    const char *p = tt.data;
    if (*p == '+' || *p == '-')
        p++;

    bool is_hex = false;
    if ((*p == '0') && (p[1] == 'x' || p[1] == 'X')) {
        p += 2;
        is_hex = true;
    }

    const char *end = tt.data + tt.size;
    for (; p != end; p++) {
        if (*p == '.')
            return true;

        if (*p == 'p' || *p == 'P')
            return true;

        if (!is_hex && (*p == 'e' || *p == 'E'))
            return true;
    }

    return false;
}

enum FloatSuffix {
    FS_None,
    FS_F,
    FS_L,
    FS_F16,
    FS_Q,
};

static bool parse_float_suffix(struct sv suffix, enum FloatSuffix *kind)
{
    if (sv_empty(suffix))
        *kind = FS_None;
    else if (!sv_strcmp(suffix, sv("f")) || !sv_strcmp(suffix, sv("F")))
        *kind = FS_F;
    else if (!sv_strcmp(suffix, sv("l")) || !sv_strcmp(suffix, sv("L")))
        *kind = FS_L;
    else if (!sv_strcmp(suffix, sv("f16")) || !sv_strcmp(suffix, sv("F16")))
        *kind = FS_F16;
    else if (!sv_strcmp(suffix, sv("q")) || !sv_strcmp(suffix, sv("Q")))
        *kind = FS_Q;
    else
        return false;

    return true;
}

static struct QualType *from_float_suffix(struct parser *ctx, struct SrcLoc Loc, enum FloatSuffix kind)
{
    switch (kind) {
    case FS_None:
        return GetDoubleType(ctx->ast);

    case FS_F:
        return GetFloatType(ctx->ast);

    case FS_L:
        return GetLongDoubleType(ctx->ast);

    case FS_F16:
        return GetFloat16Type(ctx->ast);

    case FS_Q:
        return GetFloat128Type(ctx->ast);

    default:
        return CreateErrorType(ctx->ast);
    }
}

static struct Expr *parse_float_number(struct parser *ctx, struct SrcLoc Loc, struct sv number)
{
    struct sv suffix;
    struct mpf value = str_to_mpf(number, &suffix, mpf_f128);

    enum FloatSuffix suffix_ty = FS_None;
    if (!parse_float_suffix(suffix, &suffix_ty)) {
        report_error(ctx->report, Loc, "invalid suffix '%S' on floating constant", suffix);
        return nullptr;
    }

    struct QualType *type = from_float_suffix(ctx, Loc, suffix_ty);
    if (type_invalid(type)) {
        report_error(ctx->report, Loc, "invalid suffix '%S' on floating constant", suffix);
        return nullptr;
    }

    return CreateFloatingLiteral(ctx->ast, Loc, type, value);
}

static struct QualType *select_integer_type(struct parser *ctx, struct mps value, size_t count, ...)
{
    va_list ap;
    va_start(ap);

    for (size_t i = 0; i < count; i++) {
        auto type = va_arg(ap, struct QualType *);
        if (type_representable(ctx->ast, type->base, value)) {
            va_end(ap);
            return type;
        }
    }

    unreachable();
}

static struct QualType *from_integer_suffix(struct parser *ctx, enum IntegerSuffix kind, struct mps value)
{
    struct QualType *IntTy = GetIntType(ctx->ast);
    struct QualType *UIntTy = GetUIntType(ctx->ast);
    struct QualType *LongTy = GetLongType(ctx->ast);
    struct QualType *ULongTy = GetULongType(ctx->ast);
    struct QualType *LongLongTy = GetLongLongType(ctx->ast);
    struct QualType *ULongLongTy = GetULongLongType(ctx->ast);

    switch (kind) {
    case IS_None:
        return select_integer_type(ctx, value, 6, IntTy, UIntTy, LongTy, ULongTy, LongLongTy, ULongLongTy);

    case IS_U:
        return select_integer_type(ctx, value, 3, UIntTy, ULongTy, ULongLongTy);

    case IS_L:
        return select_integer_type(ctx, value, 4, LongTy, ULongTy, LongLongTy, ULongLongTy);

    case IS_UL:
        return select_integer_type(ctx, value, 2, ULongTy, ULongLongTy);

    case IS_LL:
        return select_integer_type(ctx, value, 2, LongLongTy, ULongLongTy);

    case IS_ULL:
        return select_integer_type(ctx, value, 1, ULongLongTy);

    case IS_WB:
        return CreateBitintType(ctx->ast, mps_log2(value) + 2, false);

    case IS_UWB:
        return CreateBitintType(ctx->ast, mps_log2(value) + 1, true);

    default:
        return CreateErrorType(ctx->ast);
    }
}

static struct Expr *parse_integer_number(struct parser *ctx, struct SrcLoc Loc, struct sv number)
{
    struct sv suffix;
    struct mps value = str_to_mps(number, &suffix, 0);

    enum IntegerSuffix kind = IS_None;
    if (!parse_integer_suffix(suffix, &kind)) {
        report_error(ctx->report, Loc, "invalid suffix '%S' on integer constant", suffix);
        return nullptr;
    }

    struct QualType *type = from_integer_suffix(ctx, kind, value);
    if (type_invalid(type)) {
        report_error(ctx->report, Loc, "invalid suffix '%S' on integer constant", suffix);
        return nullptr;
    }

    return CreateIntegerLiteral(ctx->ast, Loc, type, value);
}

static struct Expr *parse_number(struct parser *ctx, struct SrcLoc Loc, struct sv lexeme)
{
    if (token_is_float(lexeme))
        return parse_float_number(ctx, Loc, lexeme);

    return parse_integer_number(ctx, Loc, lexeme);
}

struct Assoc *parse_generic_assoc(struct parser *ctx)
{
    /**
     * generic-association:
     *     default : assignment-expression
     *     type-name : assignment-expression
     */

    if (lexer_match(ctx->lexer, DefaultToken)) {
        if (!lexer_match(ctx->lexer, ColonToken)) {
            lexer_error(ctx->lexer, "expected ':'");
            parser_skip(ctx, StopAtSemi | StopAtBrace);
            return nullptr;
        }

        struct Expr *expr = parse_assign_expr(ctx);
        if (expr_invalid(expr))
            return nullptr;

        return CreateDefaultAssoc(ctx->ast, expr);
    }

    struct QualType *type = parse_type_name(ctx);
    if (type_invalid(type))
        return nullptr;

    if (!lexer_match(ctx->lexer, ColonToken)) {
        lexer_error(ctx->lexer, "expected ':'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    struct Expr *expr = parse_assign_expr(ctx);
    if (expr_invalid(expr))
        return nullptr;

    return CreateAssoc(ctx->ast, type, expr);
}

bool parse_generic_assocs(struct parser *ctx, struct list_head *assocs)
{
    /**
     * generic-association-list:
     *     generic-association
     *     generic-association-list , generic-association
     */

    do {
        struct Assoc *item = parse_generic_assoc(ctx);
        if (!item)
            return false;

        list_add_tail(&item->node, assocs);
    } while (lexer_match(ctx->lexer, CommaToken));

    return true;
}

struct Expr *parse_generic_expr(struct parser *ctx)
{
    /**
     * generic-selection:
     *     _Generic ( assignment-expression , generic-association-list )
     */

    struct token tt = ctx->lexer->current;
    lexer_assert(ctx->lexer, GenericToken);

    if (!lexer_match(ctx->lexer, LeftParenToken)) {
        lexer_error(ctx->lexer, "expected '('");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    struct Expr *cond = parse_assign_expr(ctx);
    if (expr_invalid(cond))
        return nullptr;

    if (!lexer_match(ctx->lexer, CommaToken)) {
        lexer_error(ctx->lexer, "expected ','");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    LIST_HEAD(assocs);
    if (!parse_generic_assocs(ctx, &assocs)) {
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    if (!lexer_match(ctx->lexer, RightParenToken)) {
        lexer_error(ctx->lexer, "expected ')'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    return CreateGenericExpr(ctx->ast, tt.Loc, cond, &assocs);
}

struct OffsetOfBuilder {
    struct ASTContext *ast;
    struct QualType *type;
    struct list_head nodes;
};

static void offsetof_builder_init(struct OffsetOfBuilder *builder, struct ASTContext *ast, struct QualType *type)
{
    builder->ast = ast;
    builder->type = type;
    INIT_LIST_HEAD(&builder->nodes);
}

static bool offsetof_builder_field(struct parser *ctx, struct OffsetOfBuilder *builder, struct SrcLoc Loc,
                                   struct sv field_name)
{
    struct Type *type = type_canonical(builder->type->base);
    if (!IsRecordType(type)) {
        report_error(builder->ast->report, Loc, "offsetof requires struct, union, or class type, '%T' invalid",
                     builder->type);
        return false;
    }

    auto record_ty = container_of(type, struct RecordType, type);
    struct RecordDecl *record = type_record_decl(record_ty);

    struct ValueDecl *member = record_lookup(record, field_name);
    if (!member) {
        report_error(builder->ast->report, Loc, "no member named '%S' in '%S'", field_name, record->symbol);
        return false;
    }

    struct FieldDecl *field = field_canonical(member);
    if (field->bits) {
        report_error(builder->ast->report, Loc, "cannot compute offset of bit-field '%S'", field->symbol);
        return false;
    }

    builder->type = field->type;

    if (member->kind == FieldDecl) {
        struct OffsetOfNode *node = CreateOffsetOfNode(builder->ast, nullptr, field);
        list_add_tail(&node->node, &builder->nodes);
        return true;
    }

    if (member->kind == IndirectFieldDecl) {
        auto indirect = container_of(member, struct IndirectFieldDecl, decl);
        for (size_t i = 0; i < indirect->num_paths; i++) {
            struct OffsetOfNode *node = CreateOffsetOfNode(builder->ast, nullptr, indirect->paths[i]);
            list_add_tail(&node->node, &builder->nodes);
        }

        return true;
    }

    unreachable();
}

static bool offsetof_builder_index(struct parser *ctx, struct OffsetOfBuilder *builder, struct Expr *index)
{
    LValueConversion(builder->ast, &index);

    struct Type *canon = type_canonical(builder->type->base);
    if (!IsArrayType(canon)) {
        report_error(builder->ast->report, index->Loc, "subscripted value is not an array");
        return false;
    }

    builder->type = GetElementType(builder->ast, builder->type);

    struct OffsetOfNode *node = CreateOffsetOfNode(builder->ast, index, nullptr);
    list_add_tail(&node->node, &builder->nodes);
    return true;
}

struct Expr *parse_builtin_offsetof(struct parser *ctx)
{
    /**
     * primary:
     *     __builtin_offsetof ( typename , offsetof_member_designator )
     *
     * offsetof_member_designator:
     *     identifier
     *     offsetof_member_designator . identifier
     *     offsetof_member_designator [ expr ]
     */

    struct token tt = ctx->lexer->current;
    lexer_assert(ctx->lexer, OffsetofToken);

    if (!lexer_match(ctx->lexer, LeftParenToken)) {
        lexer_error(ctx->lexer, "expected '(' after '__builtin_offsetof'");
        parser_skip(ctx, StopAtSemi | ConsumeAtParen);
        return nullptr;
    }

    struct QualType *type = parse_type_name(ctx);
    if (type_invalid(type))
        return nullptr;

    if (!lexer_match(ctx->lexer, CommaToken)) {
        lexer_error(ctx->lexer, "expected ','");
        parser_skip(ctx, StopAtSemi | ConsumeAtParen);
        return nullptr;
    }

    struct OffsetOfBuilder builder;
    offsetof_builder_init(&builder, ctx->ast, type);

    struct token ident = ctx->lexer->current;
    if (!lexer_match(ctx->lexer, IdentToken)) {
        lexer_error(ctx->lexer, "expected identifier");
        parser_skip(ctx, StopAtSemi | ConsumeAtParen);
        return nullptr;
    }

    if (!offsetof_builder_field(ctx, &builder, ident.Loc, ident.lexeme)) {
        parser_skip(ctx, StopAtSemi | ConsumeAtParen);
        return nullptr;
    }

    while (true) {
        if (lexer_is(ctx->lexer, RightParenToken))
            break;

        if (lexer_match(ctx->lexer, DotToken)) {
            struct token ident = ctx->lexer->current;
            if (!lexer_match(ctx->lexer, IdentToken)) {
                lexer_error(ctx->lexer, "expected identifier");
                parser_skip(ctx, StopAtSemi | ConsumeAtParen);
                return nullptr;
            }

            if (!offsetof_builder_field(ctx, &builder, ident.Loc, ident.lexeme)) {
                parser_skip(ctx, StopAtSemi | ConsumeAtParen);
                return nullptr;
            }

            continue;
        }

        if (lexer_match(ctx->lexer, LeftSquareToken)) {
            struct Expr *index = parse_expr(ctx);
            if (expr_invalid(index))
                return nullptr;

            if (!lexer_match(ctx->lexer, RightSquareToken)) {
                lexer_error(ctx->lexer, "expected ']' ");
                parser_skip(ctx, StopAtSemi | ConsumeAtParen);
                return nullptr;
            }

            if (!offsetof_builder_index(ctx, &builder, index)) {
                parser_skip(ctx, StopAtSemi | ConsumeAtParen);
                return nullptr;
            }

            continue;
        }

        break;
    }

    if (!lexer_match(ctx->lexer, RightParenToken)) {
        lexer_error(ctx->lexer, "expected ')'");
        parser_skip(ctx, StopAtSemi | ConsumeAtParen);
        return nullptr;
    }

    return CreateOffsetOfExpr(ctx->ast, tt.Loc, type, &builder.nodes);
}

static struct Expr *parse_atomic_expr(struct parser *ctx, struct SrcLoc Loc, enum AtomicOpcode opcode)
{
    if (!lexer_match(ctx->lexer, LeftParenToken)) {
        lexer_error(ctx->lexer, "expected '('");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    LIST_HEAD(args);
    if (!lexer_is(ctx->lexer, RightParenToken) && !parse_argument_exprs(ctx, &args)) {
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    if (!lexer_match(ctx->lexer, RightParenToken)) {
        lexer_error(ctx->lexer, "expected ')'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    return CreateAtomicExpr(ctx->ast, Loc, opcode, &args);
}

static struct Expr *parse_va_arg_expr(struct parser *ctx, struct SrcLoc Loc)
{
    if (!lexer_match(ctx->lexer, LeftParenToken)) {
        lexer_error(ctx->lexer, "expected '('");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    struct Expr *ap = parse_assign_expr(ctx);
    if (expr_invalid(ap))
        return nullptr;

    if (!lexer_match(ctx->lexer, CommaToken)) {
        lexer_error(ctx->lexer, "expected ','");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    struct QualType *type = parse_type_name(ctx);
    if (type_invalid(type))
        return nullptr;

    if (!lexer_match(ctx->lexer, RightParenToken)) {
        lexer_error(ctx->lexer, "expected ')'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    return CreateVaArgExpr(ctx->ast, Loc, ap, type);
}

static struct Expr *parse_convert_vector_expr(struct parser *ctx, struct SrcLoc Loc)
{
    if (!lexer_match(ctx->lexer, LeftParenToken)) {
        lexer_error(ctx->lexer, "expected '('");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    struct Expr *sub = parse_assign_expr(ctx);
    if (expr_invalid(sub))
        return nullptr;

    if (!lexer_match(ctx->lexer, CommaToken)) {
        lexer_error(ctx->lexer, "expected ','");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    struct QualType *type = parse_type_name(ctx);
    if (type_invalid(type))
        return nullptr;

    if (!lexer_match(ctx->lexer, RightParenToken)) {
        lexer_error(ctx->lexer, "expected ')'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    return CreateConvertVectorExpr(ctx->ast, Loc, sub, type);
}

static struct Expr *parse_shuffle_vector_expr(struct parser *ctx, struct SrcLoc Loc)
{
    if (!lexer_match(ctx->lexer, LeftParenToken)) {
        lexer_error(ctx->lexer, "expected '('");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    LIST_HEAD(args);
    if (!lexer_is(ctx->lexer, RightParenToken) && !parse_argument_exprs(ctx, &args)) {
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    if (!lexer_match(ctx->lexer, RightParenToken)) {
        lexer_error(ctx->lexer, "expected ')'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    size_t num_args = list_count_nodes(&args);
    if (num_args < 2) {
        report_error(ctx->report, Loc, "too few arguments to function call, expected at least 2, have %zu", num_args);
        return nullptr;
    }

    auto LHS = list_first_entry(&args, struct Expr, node);
    list_del_init(&LHS->node);

    auto RHS = list_first_entry(&args, struct Expr, node);
    list_del_init(&RHS->node);

    return CreateShuffleVectorExpr(ctx->ast, Loc, LHS, RHS, &args);
}

struct Expr *parse_primary_expr(struct parser *ctx)
{
    /**
     * primary-expression:
     *     identifier
     *     constant
     *     string-literal
     *     ( expression )
     *     generic-expression
     */

    assert(!lexer_is(ctx->lexer, LeftParenToken) && "unexpected '('");

    if (lexer_is(ctx->lexer, GenericToken))
        return parse_generic_expr(ctx);

    if (lexer_is(ctx->lexer, OffsetofToken))
        return parse_builtin_offsetof(ctx);

    struct token tt = ctx->lexer->current;
    switch (tt.kind) {
    case TrueToken:
        lexer_advance(ctx->lexer);
        return CreateBoolLiteral(ctx->ast, tt.Loc, true);

    case FalseToken:
        lexer_advance(ctx->lexer);
        return CreateBoolLiteral(ctx->ast, tt.Loc, false);

    case NullptrToken:
        lexer_advance(ctx->lexer);
        return CreateNullptrLiteral(ctx->ast, tt.Loc);

    case CharacterToken: {
        lexer_advance(ctx->lexer);
        return CreateCharacterLiteral(ctx->ast, tt.Loc, sv_strtoc(tt.lexeme));
    }

    case NumberToken:
        lexer_advance(ctx->lexer);
        return parse_number(ctx, tt.Loc, tt.lexeme);

    case StringToken: {
        lexer_advance(ctx->lexer);

        struct sv value = sv_string_literal(tt.lexeme);
        if (tt.lexeme.data[0] == 'L')
            return CreateWideStringLiteral(ctx->ast, tt.Loc, value);

        return CreateStringLiteral(ctx->ast, tt.Loc, value);
    }

    case IdentToken: {
        lexer_advance(ctx->lexer);

        if (!sv_strcmp(tt.lexeme, sv("__atomic_load_n")))
            return parse_atomic_expr(ctx, tt.Loc, AtomicLoad);

        if (!sv_strcmp(tt.lexeme, sv("__atomic_store_n")))
            return parse_atomic_expr(ctx, tt.Loc, AtomicStore);

        if (!sv_strcmp(tt.lexeme, sv("__builtin_va_arg")))
            return parse_va_arg_expr(ctx, tt.Loc);

        if (!sv_strcmp(tt.lexeme, sv("__builtin_convertvector")))
            return parse_convert_vector_expr(ctx, tt.Loc);

        if (!sv_strcmp(tt.lexeme, sv("__builtin_shufflevector")))
            return parse_shuffle_vector_expr(ctx, tt.Loc);

        struct Decl *decl = parser_get(ctx, tt.lexeme, NS_IDENT);
        if (!decl) {
            struct FunctionDecl *fn_decl = ctx->fn_scope.fn_decl;
            if (fn_decl && !sv_strcmp(tt.lexeme, sv("__func__")))
                return CreatePredefinedExpr(ctx->ast, tt.Loc, fn_decl->symbol);

            if (fn_decl && !sv_strcmp(tt.lexeme, sv("__FUNCTION__")))
                return CreatePredefinedExpr(ctx->ast, tt.Loc, fn_decl->symbol);

            report_error(ctx->report, tt.Loc, "use of undeclared identifier '%S'", tt.lexeme);
            parser_skip(ctx, StopAtSemi | StopAtBrace);
            return nullptr;
        }

        auto vdecl = container_of(decl, struct ValueDecl, decl);
        return CreateDeclRefExpr(ctx->ast, tt.Loc, ctx->fn_scope.fn_decl, vdecl);
    }

    default:
        report_error(ctx->report, tt.Loc, "expected expression");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }
}

struct Expr *parse_postfix_expr(struct parser *ctx, struct Expr *LHS)
{
    /**
     * postfix-expression:
     *     primary-expression
     *     postfix-expression [ expression ]
     *     postfix-expression ( argument-expression-list[opt] )
     *     postfix-expression . identifier
     *     postfix-expression -> identifier
     *     postfix-expression ++
     *     postfix-expression --
     */

    assert(!expr_invalid(LHS) && "LHS must not be null");

    while (!lexer_eof(ctx->lexer)) {
        struct token tt = ctx->lexer->current;
        switch (tt.kind) {
        case LeftSquareToken: {
            lexer_advance(ctx->lexer);

            struct Expr *RHS = parse_expr(ctx);
            if (expr_invalid(RHS))
                return nullptr;

            if (!lexer_match(ctx->lexer, RightSquareToken)) {
                lexer_error(ctx->lexer, "expected ']'");
                parser_skip(ctx, StopAtSemi | StopAtBrace);
                return nullptr;
            }

            LHS = CreateArraySubscriptExpr(ctx->ast, tt.Loc, LHS, RHS);
            break;
        }

        case LeftParenToken: {
            lexer_advance(ctx->lexer);

            LIST_HEAD(args);
            if (!lexer_is(ctx->lexer, RightParenToken) && !parse_argument_exprs(ctx, &args)) {
                parser_skip(ctx, StopAtSemi | StopAtBrace);
                return nullptr;
            }

            if (!lexer_match(ctx->lexer, RightParenToken)) {
                lexer_error(ctx->lexer, "expected ')'");
                parser_skip(ctx, StopAtSemi | StopAtBrace);
                return nullptr;
            }

            LHS = CreateCallExpr(ctx->ast, tt.Loc, LHS, &args);
            break;
        }

        case DotToken: {
            lexer_advance(ctx->lexer);

            struct token ident = ctx->lexer->current;
            if (!lexer_match(ctx->lexer, IdentToken)) {
                lexer_error(ctx->lexer, "expected identifier");
                parser_skip(ctx, StopAtSemi | StopAtBrace);
                return nullptr;
            }
            LHS = CreateMemberExpr(ctx->ast, tt.Loc, false, LHS, ident.lexeme);
            break;
        }

        case ArrowToken: {
            lexer_advance(ctx->lexer);

            struct token ident = ctx->lexer->current;
            if (!lexer_match(ctx->lexer, IdentToken)) {
                lexer_error(ctx->lexer, "expected identifier");
                parser_skip(ctx, StopAtSemi | StopAtBrace);
                return nullptr;
            }

            LHS = CreateMemberExpr(ctx->ast, tt.Loc, true, LHS, ident.lexeme);
            break;
        }

        case IncrementToken: {
            lexer_advance(ctx->lexer);
            LHS = CreateUnaryExpr(ctx->ast, tt.Loc, UE_PostInc, LHS);
            break;
        }

        case DecrementToken: {
            lexer_advance(ctx->lexer);
            LHS = CreateUnaryExpr(ctx->ast, tt.Loc, UE_PostDec, LHS);
            break;
        }

        default:
            return LHS;
        }
    }

    return LHS;
}

bool parse_argument_exprs(struct parser *ctx, struct list_head *exprs)
{
    /**
     * argument-expression-list:
     *     assignment-expression
     *     argument-expression-list , assignment-expression
     */

    do {
        struct Expr *item = parse_assign_expr(ctx);
        if (expr_invalid(item))
            return false;

        list_add_tail(&item->node, exprs);
    } while (lexer_match(ctx->lexer, CommaToken));

    return true;
}

static struct Expr *parse_stmt_expr(struct parser *ctx, struct SrcLoc Loc)
{
    struct Stmt *stmt = parse_compound_stmt(ctx);
    if (stmt_invalid(stmt))
        return nullptr;

    if (!lexer_match(ctx->lexer, RightParenToken)) {
        lexer_error(ctx->lexer, "expected ')'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    auto compound = container_of(stmt, struct CompoundStmt, stmt);
    struct Expr *expr = CreateStmtExpr(ctx->ast, Loc, compound);
    return parse_postfix_expr(ctx, expr);
}

static struct Expr *parse_sizeof_expr(struct parser *ctx)
{
    if (lexer_is(ctx->lexer, LeftParenToken)) {
        struct token lparen = ctx->lexer->current;
        lexer_advance(ctx->lexer);

        if (is_type_name(ctx)) {
            struct QualType *type = parse_type_name(ctx);
            if (type_invalid(type))
                return nullptr;

            if (!lexer_match(ctx->lexer, RightParenToken)) {
                lexer_error(ctx->lexer, "expected ')'");
                parser_skip(ctx, StopAtSemi | StopAtBrace);
                return nullptr;
            }

            return CreateUnaryExprOrTypeTraitExpr(ctx->ast, lparen.Loc, nullptr, type, true);
        } else {
            struct Expr *expr = parse_expr(ctx);
            if (expr_invalid(expr))
                return nullptr;

            if (!lexer_match(ctx->lexer, RightParenToken)) {
                lexer_error(ctx->lexer, "expected ')'");
                parser_skip(ctx, StopAtSemi | StopAtBrace);
                return nullptr;
            }

            expr = CreateParenExpr(ctx->ast, expr->Loc, expr);
            return CreateUnaryExprOrTypeTraitExpr(ctx->ast, lparen.Loc, expr, nullptr, true);
        }
    } else {
        struct token tt = ctx->lexer->current;
        struct Expr *expr = parse_unary_expr(ctx);
        if (expr_invalid(expr))
            return nullptr;

        return CreateUnaryExprOrTypeTraitExpr(ctx->ast, tt.Loc, expr, nullptr, true);
    }
}

static struct Expr *parse_alignof_expr(struct parser *ctx)
{
    struct token lparen = ctx->lexer->current;
    if (!lexer_match(ctx->lexer, LeftParenToken)) {
        lexer_error(ctx->lexer, "expected expression");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    if (is_type_name(ctx)) {
        struct QualType *type = parse_type_name(ctx);
        if (type_invalid(type))
            return nullptr;

        if (!lexer_match(ctx->lexer, RightParenToken)) {
            lexer_error(ctx->lexer, "expected ')'");
            parser_skip(ctx, StopAtSemi | StopAtBrace);
            return nullptr;
        }

        return CreateUnaryExprOrTypeTraitExpr(ctx->ast, lparen.Loc, nullptr, type, false);
    } else {
        struct Expr *expr = parse_expr(ctx);
        if (expr_invalid(expr))
            return nullptr;

        if (!lexer_match(ctx->lexer, RightParenToken)) {
            lexer_error(ctx->lexer, "expected ')'");
            parser_skip(ctx, StopAtSemi | StopAtBrace);
            return nullptr;
        }

        expr = CreateParenExpr(ctx->ast, expr->Loc, expr);
        return CreateUnaryExprOrTypeTraitExpr(ctx->ast, lparen.Loc, expr, nullptr, false);
    }
}

struct Expr *parse_unary_expr(struct parser *ctx)
{
    /**
     * unary-expression:
     *     postfix-expression
     *     ++ unary-expression
     *     -- unary-expression
     *     unary-operator cast-expression
     *     sizeof unary-expression
     *     sizeof ( type-name )
     *     alignof ( type-name )
     *
     * unary-operator: one of
     *     & * + - ~ !
     */

    struct Expr *expr;
    struct token op = ctx->lexer->current;

    switch (op.kind) {
    case AmpersandToken:
        lexer_advance(ctx->lexer);

        expr = parse_cast_expr(ctx);
        if (expr_invalid(expr))
            return nullptr;

        return CreateUnaryExpr(ctx->ast, op.Loc, UE_AddrOf, expr);

    case AsteriskToken:
        lexer_advance(ctx->lexer);

        expr = parse_cast_expr(ctx);
        if (expr_invalid(expr))
            return nullptr;

        return CreateUnaryExpr(ctx->ast, op.Loc, UE_Deref, expr);

    case PlusToken:
        lexer_advance(ctx->lexer);

        expr = parse_cast_expr(ctx);
        if (expr_invalid(expr))
            return nullptr;

        return CreateUnaryExpr(ctx->ast, op.Loc, UE_Plus, expr);

    case MinusToken:
        lexer_advance(ctx->lexer);

        expr = parse_cast_expr(ctx);
        if (expr_invalid(expr))
            return nullptr;

        return CreateUnaryExpr(ctx->ast, op.Loc, UE_Minus, expr);

    case TildeToken:
        lexer_advance(ctx->lexer);

        expr = parse_cast_expr(ctx);
        if (expr_invalid(expr))
            return nullptr;

        return CreateUnaryExpr(ctx->ast, op.Loc, UE_Not, expr);

    case ExclamationToken:
        lexer_advance(ctx->lexer);

        expr = parse_cast_expr(ctx);
        if (expr_invalid(expr))
            return nullptr;

        return CreateUnaryExpr(ctx->ast, op.Loc, UE_LNot, expr);

    case IncrementToken:
        lexer_advance(ctx->lexer);

        expr = parse_cast_expr(ctx);
        if (expr_invalid(expr))
            return nullptr;

        return CreateUnaryExpr(ctx->ast, op.Loc, UE_PreInc, expr);

    case DecrementToken:
        lexer_advance(ctx->lexer);

        expr = parse_cast_expr(ctx);
        if (expr_invalid(expr))
            return nullptr;

        return CreateUnaryExpr(ctx->ast, op.Loc, UE_PreDec, expr);

    case SizeofToken:
        lexer_advance(ctx->lexer);
        return parse_sizeof_expr(ctx);

    case AlignofToken:
        lexer_advance(ctx->lexer);
        return parse_alignof_expr(ctx);

    default:
        expr = parse_primary_expr(ctx);
        if (expr_invalid(expr))
            return expr;

        return parse_postfix_expr(ctx, expr);
    }
}

struct Expr *parse_cast_expr(struct parser *ctx)
{
    /**
     * primary-expression:
     *     ( expression )
     *
     * compound-literal:
     *     ( storage-specifiers type-name ) braced-initializer
     *
     * cast-expression:
     *     unary-expression
     *     ( type-name ) cast-expression
     */

    if (!lexer_is(ctx->lexer, LeftParenToken))
        return parse_unary_expr(ctx);

    struct token lparen = ctx->lexer->current;
    lexer_assert(ctx->lexer, LeftParenToken);

    if (lexer_is(ctx->lexer, LeftBraceToken)) {
        return parse_stmt_expr(ctx, lparen.Loc);
    } else if (is_type_name(ctx)) {
        struct QualType *type = parse_type_name(ctx);
        if (type_invalid(type))
            return nullptr;

        if (!lexer_match(ctx->lexer, RightParenToken)) {
            lexer_error(ctx->lexer, "expected ')'");
            parser_skip(ctx, StopAtSemi | StopAtBrace);
            return nullptr;
        }

        if (lexer_is(ctx->lexer, LeftBraceToken)) {
            struct Expr *init = parse_braced_initializer(ctx, type);
            if (expr_invalid(init))
                return nullptr;

            struct Expr *expr = CreateCompoundLiteralExpr(ctx->ast, lparen.Loc, type, init);
            if (expr_invalid(expr))
                return nullptr;

            return parse_postfix_expr(ctx, expr);
        }

        struct Expr *Sub = parse_cast_expr(ctx);
        if (expr_invalid(Sub))
            return nullptr;

        return CreateCastExpr(ctx->ast, lparen.Loc, type, Sub);
    } else if (is_storage_specifier(ctx)) {
        parse_storage_specifiers(ctx);

        struct QualType *type = parse_type_name(ctx);
        if (type_invalid(type))
            return nullptr;

        if (!lexer_match(ctx->lexer, RightParenToken)) {
            lexer_error(ctx->lexer, "expected ')'");
            parser_skip(ctx, StopAtSemi | StopAtBrace);
            return nullptr;
        }

        struct Expr *init = parse_braced_initializer(ctx, type);
        if (expr_invalid(init))
            return nullptr;

        struct Expr *expr = CreateCompoundLiteralExpr(ctx->ast, lparen.Loc, type, init);
        if (expr_invalid(expr))
            return nullptr;

        return parse_postfix_expr(ctx, expr);
    } else {
        struct Expr *expr = parse_expr(ctx);
        if (expr_invalid(expr))
            return nullptr;

        if (!lexer_match(ctx->lexer, RightParenToken)) {
            lexer_error(ctx->lexer, "expected ')'");
            parser_skip(ctx, StopAtSemi | StopAtBrace);
            return nullptr;
        }

        struct Expr *paren = CreateParenExpr(ctx->ast, lparen.Loc, expr);
        return parse_postfix_expr(ctx, paren);
    }
}

static struct Expr *parse_mul_expr(struct parser *ctx)
{
    /**
     * multiplicative-expression:
     *     cast-expression
     *     multiplicative-expression * cast-expression
     *     multiplicative-expression / cast-expression
     *     multiplicative-expression % cast-expression
     */

    struct Expr *LHS = parse_cast_expr(ctx);
    if (expr_invalid(LHS))
        return nullptr;

    while (!lexer_eof(ctx->lexer)) {
        struct Expr *RHS;
        struct token op = ctx->lexer->current;

        switch (op.kind) {
        case AsteriskToken:
            lexer_advance(ctx->lexer);

            RHS = parse_cast_expr(ctx);
            if (expr_invalid(RHS))
                return nullptr;

            LHS = CreateBinaryExpr(ctx->ast, op.Loc, BE_Mul, LHS, RHS);
            break;

        case SlashToken:
            lexer_advance(ctx->lexer);

            RHS = parse_cast_expr(ctx);
            if (expr_invalid(RHS))
                return nullptr;

            LHS = CreateBinaryExpr(ctx->ast, op.Loc, BE_Div, LHS, RHS);
            break;

        case PercentToken:
            lexer_advance(ctx->lexer);

            RHS = parse_cast_expr(ctx);
            if (expr_invalid(RHS))
                return nullptr;

            LHS = CreateBinaryExpr(ctx->ast, op.Loc, BE_Rem, LHS, RHS);
            break;

        default:
            return LHS;
        }
    }

    return LHS;
}

static struct Expr *parse_add_expr(struct parser *ctx)
{
    /**
     * additive-expression:
     *     multiplicative-expression
     *     additive-expression + multiplicative-expression
     *     additive-expression - multiplicative-expression
     */

    struct Expr *LHS = parse_mul_expr(ctx);
    if (expr_invalid(LHS))
        return nullptr;

    while (!lexer_eof(ctx->lexer)) {
        struct Expr *RHS;
        struct token op = ctx->lexer->current;

        switch (op.kind) {
        case PlusToken:
            lexer_advance(ctx->lexer);

            RHS = parse_mul_expr(ctx);
            if (expr_invalid(RHS))
                return nullptr;

            LHS = CreateBinaryExpr(ctx->ast, op.Loc, BE_Add, LHS, RHS);
            break;

        case MinusToken:
            lexer_advance(ctx->lexer);

            RHS = parse_mul_expr(ctx);
            if (expr_invalid(RHS))
                return nullptr;

            LHS = CreateBinaryExpr(ctx->ast, op.Loc, BE_Sub, LHS, RHS);
            break;

        default:
            return LHS;
        }
    }

    return LHS;
}

static struct Expr *parse_shift_expr(struct parser *ctx)
{
    /**
     * shift-expression:
     *     additive-expression
     *     shift-expression << additive-expression
     *     shift-expression >> additive-expression
     */

    struct Expr *LHS = parse_add_expr(ctx);
    if (expr_invalid(LHS))
        return nullptr;

    while (!lexer_eof(ctx->lexer)) {
        struct Expr *RHS;
        struct token op = ctx->lexer->current;

        switch (op.kind) {
        case LeftShiftToken:
            lexer_advance(ctx->lexer);

            RHS = parse_add_expr(ctx);
            if (expr_invalid(RHS))
                return nullptr;

            LHS = CreateBinaryExpr(ctx->ast, op.Loc, BE_Shl, LHS, RHS);
            break;

        case RightShiftToken:
            lexer_advance(ctx->lexer);

            RHS = parse_add_expr(ctx);
            if (expr_invalid(RHS))
                return nullptr;

            LHS = CreateBinaryExpr(ctx->ast, op.Loc, BE_Shr, LHS, RHS);
            break;

        default:
            return LHS;
        }
    }

    return LHS;
}

static struct Expr *parse_compare_expr(struct parser *ctx)
{
    /**
     * relational-expression:
     *     shift-expression
     *     relational-expression < shift-expression
     *     relational-expression > shift-expression
     *     relational-expression <= shift-expression
     *     relational-expression >= shift-expression
     */

    struct Expr *LHS = parse_shift_expr(ctx);
    if (expr_invalid(LHS))
        return nullptr;

    while (!lexer_eof(ctx->lexer)) {
        struct Expr *RHS;
        struct token op = ctx->lexer->current;

        switch (op.kind) {
        case LessThanToken:
            lexer_advance(ctx->lexer);

            RHS = parse_shift_expr(ctx);
            if (expr_invalid(RHS))
                return nullptr;

            LHS = CreateBinaryExpr(ctx->ast, op.Loc, BE_LT, LHS, RHS);
            break;

        case GreaterThanToken:
            lexer_advance(ctx->lexer);

            RHS = parse_shift_expr(ctx);
            if (expr_invalid(RHS))
                return nullptr;

            LHS = CreateBinaryExpr(ctx->ast, op.Loc, BE_GT, LHS, RHS);
            break;

        case LessThanEqualsToken:
            lexer_advance(ctx->lexer);

            RHS = parse_shift_expr(ctx);
            if (expr_invalid(RHS))
                return nullptr;

            LHS = CreateBinaryExpr(ctx->ast, op.Loc, BE_LE, LHS, RHS);
            break;

        case GreaterThanEqualsToken:
            lexer_advance(ctx->lexer);

            RHS = parse_shift_expr(ctx);
            if (expr_invalid(RHS))
                return nullptr;

            LHS = CreateBinaryExpr(ctx->ast, op.Loc, BE_GE, LHS, RHS);
            break;

        default:
            return LHS;
        }
    }

    return LHS;
}

static struct Expr *parse_equal_expr(struct parser *ctx)
{
    /**
     * equality-expression:
     *     relational-expression
     *     equality-expression == relational-expression
     *     equality-expression != relational-expression
     */

    struct Expr *LHS = parse_compare_expr(ctx);
    if (expr_invalid(LHS))
        return nullptr;

    while (!lexer_eof(ctx->lexer)) {
        struct Expr *RHS;
        struct token op = ctx->lexer->current;

        switch (op.kind) {
        case EqualsEqualsToken:
            lexer_advance(ctx->lexer);

            RHS = parse_compare_expr(ctx);
            if (expr_invalid(RHS))
                return nullptr;

            LHS = CreateBinaryExpr(ctx->ast, op.Loc, BE_EQ, LHS, RHS);
            break;

        case NotEqualsToken:
            lexer_advance(ctx->lexer);

            RHS = parse_compare_expr(ctx);
            if (expr_invalid(RHS))
                return nullptr;

            LHS = CreateBinaryExpr(ctx->ast, op.Loc, BE_NE, LHS, RHS);
            break;

        default:
            return LHS;
        }
    }

    return LHS;
}

static struct Expr *parse_band_expr(struct parser *ctx)
{
    /**
     * AND-expression:
     *     equality-expression
     *     AND-expression & equality-expression
     */

    struct Expr *LHS = parse_equal_expr(ctx);
    if (expr_invalid(LHS))
        return nullptr;

    while (lexer_is(ctx->lexer, AmpersandToken)) {
        struct token op = ctx->lexer->current;
        lexer_advance(ctx->lexer);

        struct Expr *RHS = parse_equal_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        LHS = CreateBinaryExpr(ctx->ast, op.Loc, BE_And, LHS, RHS);
    }

    return LHS;
}

static struct Expr *parse_xor_expr(struct parser *ctx)
{
    /**
     * exclusive-OR-expression:
     *     AND-expression
     *     exclusive-OR-expression ^ AND-expression
     */

    struct Expr *LHS = parse_band_expr(ctx);
    if (expr_invalid(LHS))
        return nullptr;

    while (lexer_is(ctx->lexer, XorToken)) {
        struct token op = ctx->lexer->current;
        lexer_advance(ctx->lexer);

        struct Expr *RHS = parse_band_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        LHS = CreateBinaryExpr(ctx->ast, op.Loc, BE_Xor, LHS, RHS);
    }

    return LHS;
}

static struct Expr *parse_bor_expr(struct parser *ctx)
{
    /**
     * inclusive-OR-expression:
     *     exclusive-OR-expression
     *     inclusive-OR-expression | exclusive-OR-expression
     */

    struct Expr *LHS = parse_xor_expr(ctx);
    if (expr_invalid(LHS))
        return nullptr;

    while (lexer_is(ctx->lexer, OrToken)) {
        struct token op = ctx->lexer->current;
        lexer_advance(ctx->lexer);

        struct Expr *RHS = parse_xor_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        LHS = CreateBinaryExpr(ctx->ast, op.Loc, BE_Or, LHS, RHS);
    }

    return LHS;
}

static struct Expr *parse_land_expr(struct parser *ctx)
{
    /**
     * logical-AND-expression:
     *     inclusive-OR-expression
     *     logical-AND-expression && inclusive-OR-expression
     */

    struct Expr *LHS = parse_bor_expr(ctx);
    if (expr_invalid(LHS))
        return nullptr;

    while (lexer_is(ctx->lexer, LogicalAndToken)) {
        struct token op = ctx->lexer->current;
        lexer_advance(ctx->lexer);

        struct Expr *RHS = parse_bor_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        LHS = CreateBinaryExpr(ctx->ast, op.Loc, BE_LAnd, LHS, RHS);
    }

    return LHS;
}

static struct Expr *parse_lor_expr(struct parser *ctx)
{
    /**
     * logical-OR-expression:
     *     logical-AND-expression
     *     logical-OR-expression || logical-AND-expression
     */

    struct Expr *LHS = parse_land_expr(ctx);
    if (expr_invalid(LHS))
        return nullptr;

    while (lexer_is(ctx->lexer, LogicalOrToken)) {
        struct token op = ctx->lexer->current;
        lexer_advance(ctx->lexer);

        struct Expr *RHS = parse_land_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        LHS = CreateBinaryExpr(ctx->ast, op.Loc, BE_LOr, LHS, RHS);
    }

    return LHS;
}

struct Expr *parse_conditional_expr(struct parser *ctx)
{
    /**
     * conditional-expression:
     *     logical-OR-expression
     *     logical-OR-expression ? expression : conditional-expression
     */

    struct token tt = ctx->lexer->current;

    struct Expr *cond = parse_lor_expr(ctx);
    if (expr_invalid(cond))
        return nullptr;

    if (!lexer_match(ctx->lexer, QuestionToken))
        return cond;

    if (lexer_match(ctx->lexer, ColonToken)) {
        struct Expr *RHS = parse_conditional_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        return CreateBinaryConditionalExpr(ctx->ast, tt.Loc, cond, RHS);
    }

    struct Expr *LHS = parse_expr(ctx);
    if (expr_invalid(LHS))
        return nullptr;

    if (!lexer_match(ctx->lexer, ColonToken)) {
        lexer_error(ctx->lexer, "expected ':'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return nullptr;
    }

    struct Expr *RHS = parse_conditional_expr(ctx);
    if (expr_invalid(RHS))
        return nullptr;

    return CreateConditionalExpr(ctx->ast, tt.Loc, cond, LHS, RHS);
}

struct Expr *parse_assign_expr(struct parser *ctx)
{
    /**
     * assignment-expression:
     *     conditional-expression
     *     unary-expression assignment-operator assignment-expression
     *
     * assignment-operator: one of
     *     = *= /= %= += -= <<= >>= &= ^= |=
     */

    struct Expr *LHS = parse_conditional_expr(ctx);
    if (expr_invalid(LHS))
        return nullptr;

    // todo: if assign op exists, LHS must be unary expression

    struct Expr *RHS;
    struct token op = ctx->lexer->current;

    switch (op.kind) {
    case AssignToken:
        lexer_advance(ctx->lexer);

        RHS = parse_assign_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        return CreateBinaryExpr(ctx->ast, op.Loc, BE_Assign, LHS, RHS);

    case MulAssignToken:
        lexer_advance(ctx->lexer);

        RHS = parse_assign_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        return CreateCompoundAssignExpr(ctx->ast, op.Loc, BE_MulAssign, LHS, RHS);

    case DivAssignToken:
        lexer_advance(ctx->lexer);

        RHS = parse_assign_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        return CreateCompoundAssignExpr(ctx->ast, op.Loc, BE_DivAssign, LHS, RHS);

    case RemAssignToken:
        lexer_advance(ctx->lexer);

        RHS = parse_assign_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        return CreateCompoundAssignExpr(ctx->ast, op.Loc, BE_RemAssign, LHS, RHS);

    case AddAssignToken:
        lexer_advance(ctx->lexer);

        RHS = parse_assign_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        return CreateCompoundAssignExpr(ctx->ast, op.Loc, BE_AddAssign, LHS, RHS);

    case SubAssignToken:
        lexer_advance(ctx->lexer);

        RHS = parse_assign_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        return CreateCompoundAssignExpr(ctx->ast, op.Loc, BE_SubAssign, LHS, RHS);

    case ShlAssignToken:
        lexer_advance(ctx->lexer);

        RHS = parse_assign_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        return CreateCompoundAssignExpr(ctx->ast, op.Loc, BE_ShlAssign, LHS, RHS);

    case ShrAssignToken:
        lexer_advance(ctx->lexer);

        RHS = parse_assign_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        return CreateCompoundAssignExpr(ctx->ast, op.Loc, BE_ShrAssign, LHS, RHS);

    case AndAssignToken:
        lexer_advance(ctx->lexer);

        RHS = parse_assign_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        return CreateCompoundAssignExpr(ctx->ast, op.Loc, BE_AndAssign, LHS, RHS);

    case XorAssignToken:
        lexer_advance(ctx->lexer);

        RHS = parse_assign_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        return CreateCompoundAssignExpr(ctx->ast, op.Loc, BE_XorAssign, LHS, RHS);

    case OrAssignToken:
        lexer_advance(ctx->lexer);

        RHS = parse_assign_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        return CreateCompoundAssignExpr(ctx->ast, op.Loc, BE_OrAssign, LHS, RHS);

    default:
        return LHS;
    }
}

struct Expr *parse_expr(struct parser *ctx)
{
    /**
     * expression:
     *     assignment-expression
     *     expression , assignment-expression
     */

    struct Expr *LHS = parse_assign_expr(ctx);
    if (expr_invalid(LHS))
        return nullptr;

    while (lexer_is(ctx->lexer, CommaToken)) {
        struct token op = ctx->lexer->current;
        lexer_advance(ctx->lexer);

        struct Expr *RHS = parse_assign_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        LHS = CreateBinaryExpr(ctx->ast, op.Loc, BE_Comma, LHS, RHS);
    }

    return LHS;
}

struct Expr *parse_constant_expr(struct parser *ctx)
{
    /**
     * constant-expression:
     *     conditional-expression
     */

    struct Expr *expr = parse_conditional_expr(ctx);
    if (expr_invalid(expr))
        return expr;

    return CreateConstantExpr(ctx->ast, expr);
}
