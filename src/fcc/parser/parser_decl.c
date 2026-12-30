#include "parser_decl.h"

#include "parser_expr.h"
#include "parser_stmt.h"

#include <assert.h>

static void merge_decl_attrs(struct parser *ctx, struct list_head *dst, struct declspec *spec, struct list_head *attrs)
{
    struct Attr *it;
    list_for_each_entry (it, &spec->attrs, node) {
        struct Attr *new = CloneAttr(ctx->ast, it);
        list_add_tail(&new->node, dst);
    }

    list_splice_tail_init(attrs, dst);
}

struct Decl *decl_from_declarator(struct parser *ctx, struct declarator *decl)
{
    if (!decl->symbol)
        return nullptr;

    struct QualType *type = type_from_declarator(ctx, decl);

    struct declspec *spec = decl->spec;
    bool is_static = spec->quals & TQ_STATIC;
    bool is_extern = spec->quals & TQ_EXTERN;
    bool is_inline = spec->quals & TQ_INLINE;
    bool is_typedef = spec->quals & TQ_TYPEDEF;
    bool is_register = spec->quals & TQ_REGISTER;
    bool is_noreturn = spec->quals & TQ_NORETURN;
    bool is_constexpr = spec->quals & TQ_CONSTEXPR;

    LIST_HEAD(attrs);
    merge_decl_attrs(ctx, &attrs, spec, &decl->attrs);
    bool has_noreturn_attr = attrs_lookup(&attrs, NoreturnAttr);
    bool has_always_inline_attr = attrs_lookup(&attrs, AlwaysInlineAttr);

    if (is_typedef && declspec_empty(spec)) {
        report_error(ctx->report, spec->Loc, "a type specifier is required for all declarations");
    }

    if (type_invalid(type))
        return nullptr;

    struct Type *canon = type_canonical(type->base);
    struct AlignedAttr *aligned = attrs_max_aligned(&attrs);

    if (!is_typedef && IsFunctionProtoType(canon)) {
        struct function_tail *fn = nullptr;

        struct decltail *it;
        list_for_each_entry (it, &decl->tails, node) {
            if (it->kind == FunctionTail) {
                fn = list_entry(it, struct function_tail, tail);
                break;
            }
        }

        if (is_register || is_constexpr) {
            report_error(ctx->report, spec->Loc, "illegal storage class on function");
        }

        if (aligned) {
            report_error(ctx->report, aligned->Loc,
                         "'%s' attribute only applies to variables, data members and tag types",
                         aligned->gnu ? "aligned" : "alignas");
        }

        struct Decl *new = CreateFunctionDecl(ctx->ast, decl->Loc, decl->symbol, type, &fn->params, &attrs, is_static,
                                              is_extern, is_inline, is_noreturn || has_noreturn_attr);

        auto function = container_of(new, struct FunctionDecl, decl);
        if (!function->is_invalid)
            parser_put(ctx, new, NS_IDENT);

        return new;
    }

    if (is_inline) {
        report_error(ctx->report, spec->Loc, "'inline' can only appear on functions");
    }

    if (is_noreturn) {
        report_error(ctx->report, spec->Loc, "'_Noreturn' can only appear on functions");
    }

    if (has_always_inline_attr) {
        report_error(ctx->report, decl->Loc, "'always_inline' attribute only applies to functions");
    }

    if (is_typedef) {
        if (has_noreturn_attr) {
            report_error(ctx->report, decl->Loc, "'noreturn' only applies to function types; type here is '%T'", type);
        }

        if (aligned && !aligned->gnu) {
            report_error(ctx->report, aligned->Loc,
                         "'alignas' attribute only applies to variables, data members and tag types");
        }

        // 6.7.9p2: a typedef name with a variably modified type shall have block scope.
        bool is_file_scope = !ctx->fn_scope.fn_decl;
        if (is_file_scope && IsVariableArrayType(canon)) {
            report_error(ctx->report, decl->Loc, "variable length array declaration not allowed at file scope");
        } else if (is_file_scope && IsVariablyModifiedType(canon)) {
            report_error(ctx->report, decl->Loc, "variably modified type declaration not allowed at file scope");
        }

        struct Decl *new = CreateTypedefDecl(ctx->ast, decl->Loc, decl->symbol, type, &attrs);
        parser_put(ctx, new, NS_IDENT);

        if (is_file_scope && !strcmp(decl->symbol, "FILE")) {
            auto typedef_decl = container_of(new, struct TypedefDecl, decl);
            struct QualType *File = CreateTypedefType(ctx->ast, typedef_decl);
            parser_declare_file_builtins(ctx, File);
        }

        return new;
    }

    if (has_noreturn_attr) {
        report_error(ctx->report, decl->Loc, "'noreturn' attribute only applies to functions");
    }

    if (is_constexpr) {
        type = CreateQualType(ctx->ast, type->base, type->quals | TQ_CONST);
    }

    if (aligned && is_register) {
        report_error(ctx->report, aligned->Loc,
                     "'%s' attribute cannot be applied to a variable with 'register' storage class",
                     aligned->gnu ? "aligned" : "alignas");
    }

    struct Decl *new = CreateVarDecl(ctx->ast, ctx->fn_scope.fn_decl, decl->Loc, decl->symbol, type, &attrs, is_static,
                                     is_extern, is_register, is_constexpr);
    parser_put(ctx, new, NS_IDENT);

    return new;
}

struct DeclGroup *parse_decl_impl(struct parser *ctx, struct list_head *attrs)
{
    LIST_HEAD(decls);

    if (lexer_match(ctx->lexer, SemicolonToken))
        return nullptr;

    if (lexer_is(ctx->lexer, StaticAssertToken)) {
        if (!list_empty(attrs)) {
            lexer_error(ctx->lexer, "an attribute list cannot appear here");
            return nullptr;
        }

        struct Decl *decl = parse_static_assert_decl(ctx);
        if (!decl_invalid(decl)) {
            list_add_tail(&decl->node, &decls);
        }

        return CreateDeclGroup(ctx->ast, &decls);
    }

    struct declspec spec;
    parse_declspecs(ctx, &spec);

    if (spec.tag_decl) {
        list_add_tail(&spec.tag_decl->node, &decls);
    }

    bool is_typedef = spec.quals & TQ_TYPEDEF;
    if (lexer_match(ctx->lexer, SemicolonToken)) {
        if (is_typedef) {
            report_warning(ctx->report, spec.Loc, "typedef requires a name");
        }

        return CreateDeclGroup(ctx->ast, &decls);
    }

    struct declarator D;
    declarator_init(&D, &spec, attrs, false);

    parse_declarator(ctx, &D);
    struct Decl *decl = decl_from_declarator(ctx, &D);

    if (is_typedef && lexer_is(ctx->lexer, LeftBraceToken)) {
        lexer_error(ctx->lexer, "function definition declared 'typedef'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return CreateDeclGroup(ctx->ast, &decls);
    }

    if (!decl_invalid(decl) && decl->kind == FunctionDecl && lexer_is(ctx->lexer, LeftBraceToken)) {
        list_add_tail(&decl->node, &decls);
        auto function = container_of(decl, struct FunctionDecl, decl);

        parser_push(ctx);
        InitFunctionScope(&ctx->fn_scope, function);

        struct ParmVarDecl *param;
        list_for_each_entry (param, &function->params, node) {
            if (param->symbol)
                parser_put(ctx, &param->decl, NS_IDENT);
        }

        struct Stmt *body = parse_compound_stmt(ctx);
        UpdateFunctionDecl(function, body);

        ctx->fn_scope.fn_decl = nullptr;
        parser_pop(ctx);

        struct Decl *it;
        list_for_each_entry (it, &ctx->fn_scope.unresolved, node) {
            report_error(ctx->report, it->Loc, "use of undeclared label '%s'", it->symbol);
        }

        return CreateDeclGroup(ctx->ast, &decls);
    }

    while (true) {
        if (!decl_invalid(decl)) {
            list_add_tail(&decl->node, &decls);
            if (decl->kind == VarDecl) {
                auto vdecl = container_of(decl, struct VarDecl, decl);
                parse_init_declarator(ctx, vdecl);
            }
        }

        if (!lexer_match(ctx->lexer, CommaToken))
            break;

        declarator_init(&D, &spec, nullptr, false);
        parse_declarator(ctx, &D);
        decl = decl_from_declarator(ctx, &D);
    }

    if (!lexer_match(ctx->lexer, SemicolonToken)) {
        lexer_error(ctx->lexer, "expected ';' after top level declarator");
        parser_skip(ctx, ConsumeAtSemi);
    }

    return CreateDeclGroup(ctx->ast, &decls);
}

struct DeclGroup *parse_decl(struct parser *ctx)
{
    /**
     * function-definition:
     *     attribute-specifier-sequence[opt] declaration-specifiers declarator function-body
     *
     * function-body:
     *     compound-statement
     *
     * declaration:
     *     declaration-specifiers init-declarator-list[opt] ;
     *     attribute-specifier-sequence declaration-specifiers init-declarator-list ;
     *     static_assert-declaration
     *     attribute-declaration
     *
     * declaration-specifiers:
     *     declaration-specifier attribute-specifier-sequence[opt]
     *     declaration-specifier declaration-specifiers
     *
     * declaration-specifier:
     *     storage-class-specifier
     *     type-specifier-qualifier
     *     function-specifier
     *
     * init-declarator-list:
     *     init-declarator
     *     init-declarator-list , init-declarator
     *
     * init-declarator:
     *     declarator
     *     declarator = initializer
     *
     * attribute-declaration:
     *     attribute-specifier-sequence ;
     */

    LIST_HEAD(attrs);
    parse_attribute_specifiers_opt(ctx, &attrs);
    return parse_decl_impl(ctx, &attrs);
}

void parse_init_declarator(struct parser *ctx, struct VarDecl *decl)
{
    /**
     * init-declarator:
     *     declarator
     *     declarator = initializer
     */

    struct Expr *init = nullptr;
    if (lexer_match(ctx->lexer, AssignToken)) {
        init = parse_initializer(ctx);
        if (expr_invalid(init))
            return;
    }

    UpdateVarDecl(ctx->ast, decl, init);
}

struct Decl *parse_static_assert_decl(struct parser *ctx)
{
    /**
     * static_assert-declaration:
     *     static_assert ( constant-expression , string-literal );
     *     static_assert ( constant-expression );
     */

    struct token tt = ctx->lexer->current;
    lexer_assert(ctx->lexer, StaticAssertToken);

    if (!lexer_match(ctx->lexer, LeftParenToken)) {
        lexer_error(ctx->lexer, "expected '('");
        parser_skip(ctx, ConsumeAtSemi | StopAtBrace);
        return nullptr;
    }

    struct Expr *cond = parse_conditional_expr(ctx);
    if (expr_invalid(cond)) {
        parser_skip(ctx, ConsumeAtSemi | StopAtBrace);
        return nullptr;
    }

    if (!lexer_is(ctx->lexer, CommaToken) && !lexer_is(ctx->lexer, RightParenToken)) {
        lexer_error(ctx->lexer, "expected ','");
        parser_skip(ctx, ConsumeAtSemi | StopAtBrace);
        return nullptr;
    }

    struct Expr *diag = nullptr;
    if (lexer_match(ctx->lexer, CommaToken)) {
        struct token lit = ctx->lexer->current;
        if (!lexer_match(ctx->lexer, StringToken)) {
            lexer_error(ctx->lexer, "expected string literal for diagnostic message in static_assert");
            parser_skip(ctx, ConsumeAtSemi | StopAtBrace);
            return nullptr;
        }

        diag = CreateStringLiteral(ctx->ast, lit.Loc, GetCharType(ctx->ast), sv_string_literal(lit.lexeme));
    }

    if (!lexer_match(ctx->lexer, RightParenToken)) {
        lexer_error(ctx->lexer, "expected ')'");
        parser_skip(ctx, ConsumeAtSemi | StopAtBrace);
        return nullptr;
    }

    if (!lexer_match(ctx->lexer, SemicolonToken)) {
        lexer_error(ctx->lexer, "expected ';' after 'static_assert'");
    }

    return CreateStaticAssertDecl(ctx->ast, tt.Loc, cond, diag);
}

void parse_member_decls(struct parser *ctx, struct list_head *decls, bool is_union)
{
    /**
     * member-declaration-list:
     *     member-declaration
     *     member-declaration-list member-
     *
     * member-declaration:
     *     attribute-specifier-sequence[opt] specifier-qualifier-list member-declarator-list[opt] ;
     *     static_assert-declaration
     */

    while (!lexer_eof(ctx->lexer)) {
        if (lexer_is(ctx->lexer, RightBraceToken))
            break;

        if (lexer_is(ctx->lexer, StaticAssertToken)) {
            struct Decl *decl = parse_static_assert_decl(ctx);
            if (!decl_invalid(decl)) {
                list_add_tail(&decl->node, decls);
            }

            continue;
        }

        if (lexer_match(ctx->lexer, SemicolonToken)) {
            lexer_warning(ctx->lexer, "extra ';' inside a %s", is_union ? "union" : "struct");
            continue;
        }

        LIST_HEAD(attrs);
        parse_attribute_specifiers_opt(ctx, &attrs);

        if (!is_type_name(ctx)) {
            lexer_error(ctx->lexer, "type name requires a specifier or qualifier");
            parser_skip(ctx, ConsumeAtSemi | StopAtBrace);
            continue;
        }

        struct declspec spec;
        parse_spec_quals(ctx, &spec);

        if (spec.tag_decl) {
            list_add_tail(&spec.tag_decl->node, decls);
        }

        if (!lexer_is(ctx->lexer, SemicolonToken) && !lexer_is(ctx->lexer, ColonToken) &&
            !lexer_is(ctx->lexer, AsteriskToken) && !lexer_is(ctx->lexer, IdentToken) &&
            !lexer_is(ctx->lexer, LeftParenToken)) {
            lexer_error(ctx->lexer, "expected member name or ';' after declaration specifiers");
            parser_skip(ctx, ConsumeAtSemi | StopAtBrace);
            continue;
        }

        if (lexer_is(ctx->lexer, SemicolonToken)) {
            struct QualType *type = type_from_declspec(ctx, &spec);
            struct Type *canon = type ? type_canonical(type->base) : nullptr;

            if (canon && IsRecordType(canon)) {
                auto record_ty = container_of(canon, struct RecordType, type);
                struct RecordDecl *record = type_record_decl(record_ty);

                LIST_HEAD(field_attrs);
                merge_decl_attrs(ctx, &field_attrs, &spec, &attrs);

                struct Decl *new = CreateFieldDecl(ctx->ast, spec.Loc, nullptr, type, &field_attrs, nullptr);
                auto field = container_of(new, struct FieldDecl, decl);
                list_add_tail(&field->node, decls);

                struct ValueDecl *it = nullptr;
                while ((it = record_next(it, record))) {
                    struct Decl *indirect = CreateIndirectFieldDecl(ctx->ast, it->Loc, it, field);
                    list_add_tail(&indirect->node, decls);
                }
            } else {
                lexer_warning(ctx->lexer, "declaration does not declare anything");
            }
        } else if (!parse_member_declarators(ctx, &spec, decls)) {
            continue;
        }

        if (!lexer_match(ctx->lexer, SemicolonToken)) {
            lexer_error(ctx->lexer, "expected ';' at end of declaration list");
            parser_skip(ctx, ConsumeAtSemi | StopAtBrace);
        }
    }
}

bool parse_member_declarators(struct parser *ctx, struct declspec *spec, struct list_head *decls)
{
    /**
     * member-declarator-list:
     *     member-declarator
     *     member-declarator-list , member-declarator
     *
     * member-declarator:
     *     declarator
     *     declarator[opt] : constant-expression
     */

    while (true) {
        struct declarator decl;
        declarator_init(&decl, spec, nullptr, false);

        parse_declarator(ctx, &decl);
        struct QualType *type = type_from_declarator(ctx, &decl);

        struct Expr *expr = nullptr;
        if (lexer_match(ctx->lexer, ColonToken)) {
            expr = parse_constant_expr(ctx);
            if (expr_invalid(expr)) {
                parser_skip(ctx, ConsumeAtSemi | StopAtBrace);
                return false;
            }
        }

        LIST_HEAD(attrs);
        merge_decl_attrs(ctx, &attrs, spec, &decl.attrs);

        struct Decl *field = CreateFieldDecl(ctx->ast, decl.Loc, decl.symbol, type, &attrs, expr);
        list_add_tail(&field->node, decls);

        if (!lexer_match(ctx->lexer, CommaToken))
            break;
    }

    return true;
}

static bool parse_parameters(struct parser *ctx, struct list_head *params)
{
    /**
     * parameter-type-list:
     *     parameter-list
     *     parameter-list , ...
     *     ...
     *
     * parameter-list:
     *     parameter-declaration
     *     parameter-list , parameter-declaration
     *
     * parameter-declaration:
     *     attribute-specifier-sequence[opt] declaration-specifiers declarator
     *     attribute-specifier-sequence[opt] declaration-specifiers abstract-declarator[opt]
     */

    parser_push(ctx);
    bool is_vararg = false;

    while (true) {
        if (lexer_match(ctx->lexer, EllipsisToken)) {
            is_vararg = true;
            break;
        }

        LIST_HEAD(attrs);
        parse_attribute_specifiers_opt(ctx, &attrs);

        struct declspec spec;
        parse_declspecs(ctx, &spec);

        if (declspec_empty(&spec)) {
            lexer_error(ctx->lexer, "expected parameter declarator");
            parser_skip(ctx, StopAtSemi | StopAtComma | StopAtParen);
        }

        if (spec.quals & TQ_INLINE) {
            report_error(ctx->report, spec.Loc, "'inline' can only appear on functions");
        }

        if (spec.quals & TQ_NORETURN) {
            report_error(ctx->report, spec.Loc, "'_Noreturn' can only appear on functions");
        }

        struct AlignedAttr *aligned = attrs_max_aligned(&spec.attrs);
        if (aligned) {
            report_error(ctx->report, aligned->Loc, "'%s' attribute cannot be applied to a function parameter",
                         aligned->gnu ? "aligned" : "alignas");
        }

        struct declarator decl;
        declarator_init(&decl, &spec, nullptr, true);

        parse_declarator(ctx, &decl);
        struct QualType *type = type_from_declarator(ctx, &decl);

        if (type_invalid(type)) {
            if (!lexer_match(ctx->lexer, CommaToken))
                break;

            continue;
        }

        bool is_auto = (spec.quals & TQ_AUTO) && !IsAutoType(type->base);
        enum typequal invalid = TQ_CONSTEXPR | TQ_EXTERN | TQ_STATIC | TQ_TYPEDEF;

        if (is_auto || (spec.quals & invalid)) {
            report_error(ctx->report, spec.Loc, "invalid storage class specifier in function declarator");
        }

        struct token tt = ctx->lexer->current;
        struct SrcLoc Loc = decl.symbol ? decl.Loc : tt.Loc;
        bool is_register = spec.quals & TQ_REGISTER;

        struct Decl *new = CreateParmVarDecl(ctx->ast, Loc, decl.symbol, type, &attrs, is_register);
        list_add_tail(&new->node, params);

        if (decl.symbol)
            parser_put(ctx, new, NS_IDENT);

        if (lexer_match(ctx->lexer, EllipsisToken)) {
            is_vararg = true;
            report_error(ctx->report, tt.Loc, "C requires a comma prior to the ellipsis in a variadic function type");
            break;
        }

        if (!lexer_match(ctx->lexer, CommaToken))
            break;
    }

    parser_pop(ctx);
    return is_vararg;
}

static void parse_asm_label(struct parser *ctx, struct declarator *decl)
{
    struct token tt = ctx->lexer->current;
    lexer_advance(ctx->lexer);

    if (!lexer_match(ctx->lexer, LeftParenToken)) {
        lexer_error(ctx->lexer, "expected '('");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return;
    }

    struct token label = ctx->lexer->current;
    if (!lexer_match(ctx->lexer, StringToken)) {
        report_error(ctx->report, label.Loc, "expected string literal in asm label");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return;
    }

    if (!lexer_match(ctx->lexer, RightParenToken)) {
        lexer_error(ctx->lexer, "expected ')'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
        return;
    }

    struct sv value = sv_string_literal(label.lexeme);
    struct Expr *expr = CreateStringLiteral(ctx->ast, label.Loc, GetCharType(ctx->ast), value);

    auto literal = container_of(expr, struct StringLiteral, expr);
    const char *name = intern_sv(&ctx->ast->driver->intern, literal->value);

    struct Attr *found = attrs_lookup(&decl->attrs, AsmLabelAttr);
    if (found) {
        auto attr = container_of(found, struct AsmLabelAttr, attr);
        if (attr->label != name) {
            report_error(ctx->report, tt.Loc, "conflicting asm label for '%s'", decl->symbol);
            parser_skip(ctx, StopAtSemi | StopAtBrace);
            return;
        }
    }

    struct Attr *attr = CreateAsmLabelAttr(ctx->ast, tt.Loc, name);
    list_add_tail(&attr->node, &decl->attrs);
}

void parse_declarator(struct parser *ctx, struct declarator *decl)
{
    LIST_HEAD(ptr_list);

    while (lexer_match(ctx->lexer, AsteriskToken)) {
        parse_attribute_specifiers_opt(ctx, &decl->attrs);

        enum typequal quals = TQ_NONE;
        parse_type_qualifiers_opt(ctx, &quals);

        struct decltail *new = GetPointerTail(ctx, quals);
        list_add(&new->node, &ptr_list);
    }

    parse_direct_declarator(ctx, decl);
    list_splice_tail(&ptr_list, &decl->tails);

    if (lexer_is(ctx->lexer, AsmToken)) {
        parse_asm_label(ctx, decl);
        parse_attribute_specifiers_opt(ctx, &decl->attrs);
    }
}

void parse_direct_declarator(struct parser *ctx, struct declarator *decl)
{
    /**
     * direct-declarator:
     *     ε
     *     ( declarator )
     *     identifier attribute-specifier-sequence[opt]
     *     array-declarator attribute-specifier-sequence[opt]
     *     function-declarator attribute-specifier-sequence[opt]
     */

    struct token ident = ctx->lexer->current;
    if (lexer_match(ctx->lexer, IdentToken)) {
        declarator_set_symbol(decl, ident.Loc, ident.lexeme.data);
        parse_attribute_specifiers_opt(ctx, &decl->attrs);
        parse_direct_declarator_tail(ctx, decl);
        return;
    }

    if (lexer_is(ctx->lexer, LeftParenToken) && !lexer_next_is(ctx->lexer, RightParenToken)) {
        lexer_advance(ctx->lexer);
        parse_declarator(ctx, decl);

        if (!lexer_match(ctx->lexer, RightParenToken)) {
            lexer_error(ctx->lexer, "expected ')'");
            parser_skip(ctx, StopAtSemi | StopAtBrace);
            return;
        }

        struct decltail *paren = GetParenTail(ctx);
        list_add_tail(&paren->node, &decl->tails);

        parse_direct_declarator_tail(ctx, decl);
        return;
    }

    parse_direct_declarator_tail(ctx, decl);
}

void parse_direct_declarator_tail(struct parser *ctx, struct declarator *decl)
{
    /**
     * array-declarator:
     *     direct-declarator [ type-qualifier-list[opt] assignment-expression[opt] ]
     *     direct-declarator [ static type-qualifier-list[opt] assignment-expression ]
     *     direct-declarator [ type-qualifier-list static assignment-expression ]
     *     direct-declarator [ type-qualifier-list[opt] * ]
     *
     * function-declarator:
     *     direct-declarator ( parameter-type-list[opt] )
     */

    while (true) {
        struct token tt = ctx->lexer->current;
        switch (tt.kind) {
        case LeftSquareToken: {
            lexer_advance(ctx->lexer);
            bool is_static = lexer_match(ctx->lexer, StaticToken);

            enum typequal quals = TQ_NONE;
            parse_type_qualifiers_opt(ctx, &quals);

            bool is_star = false;
            if (lexer_is(ctx->lexer, AsteriskToken) && lexer_next_is(ctx->lexer, RightSquareToken)) {
                lexer_advance(ctx->lexer);
                is_star = true;
            }

            if (lexer_match(ctx->lexer, StaticToken)) {
                is_static = true;
            }

            bool is_invalid = false;
            if (!decl->is_param) {
                if (is_star) {
                    is_invalid = true;
                    report_error(ctx->report, tt.Loc, "star modifier used outside of function prototype");
                }

                if (is_static) {
                    is_invalid = true;
                    report_error(ctx->report, tt.Loc,
                                 "'static' used in array declarator outside of function prototype");
                }

                if (quals & (TQ_CONST | TQ_RESTRICT | TQ_VOLATILE | TQ_ATOMIC)) {
                    is_invalid = true;
                    report_error(ctx->report, tt.Loc,
                                 "type qualifier used in array declarator outside of function prototype");
                }
            }

            struct Expr *expr = nullptr;
            if (!lexer_is(ctx->lexer, RightSquareToken)) {
                expr = parse_assign_expr(ctx);
                if (expr_invalid(expr))
                    return;
            }

            if (!lexer_match(ctx->lexer, RightSquareToken)) {
                lexer_error(ctx->lexer, "expected ']'");
                parser_skip(ctx, StopAtSemi | StopAtBrace);
                return;
            }

            parse_attribute_specifiers_opt(ctx, &decl->attrs);

            struct decltail *new = GetArrayTail(ctx, tt.Loc, expr, quals, is_star, is_invalid);
            list_add_tail(&new->node, &decl->tails);
            break;
        }

        case LeftParenToken: {
            lexer_advance(ctx->lexer);

            bool is_vararg = false;
            LIST_HEAD(params);

            if (!lexer_is(ctx->lexer, RightParenToken)) {
                is_vararg = parse_parameters(ctx, &params);
            }

            if (!lexer_match(ctx->lexer, RightParenToken)) {
                lexer_error(ctx->lexer, "expected ')'");
                parser_skip(ctx, StopAtSemi | StopAtBrace);
                return;
            }

            parse_attribute_specifiers_opt(ctx, &decl->attrs);

            struct decltail *new = GetFunctionTail(ctx, &params, is_vararg);
            list_add_tail(&new->node, &decl->tails);
            break;
        }

        default:
            return;
        }
    }
}
