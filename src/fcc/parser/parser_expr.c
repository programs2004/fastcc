#include "parser_expr.h"
#include "parser_stmt.h"
#include "parser_type.h"
#include "pp_parser_expr.h"

#include <assert.h>
#include <stdlib.h>

#include <string.h>

struct InitSlot {
    struct Expr *expr;
    struct QualType *type;
    struct InitSlot *parent;

    size_t num_slots;
    struct InitSlot *slots;
    struct FieldDecl *field;
};

static void InitSlot(struct ASTContext *ast, struct InitSlot *new, struct InitSlot *parent, struct QualType *type)
{
    memset(new, 0, sizeof *new);
    new->type = type;
    new->parent = parent;

    struct QualType *canon = type_canonical(ast, type);
    if (IsRecordType(canon)) {
        auto record_ty = type_container_of(canon, struct RecordType);
        struct RecordDecl *record = type_record_decl(record_ty);

        if (record->is_union) {
            new->field = record_indexof(record, 0);
        }
    }
}

struct InitBuilder {
    struct arena *arena;
    struct ASTContext *ast;

    struct InitSlot root;
    struct InitSlot *next;
    struct InitSlot *span;
};

static void InitBuilder(struct InitBuilder *new, struct parser *ctx, struct QualType *type)
{
    new->ast = ctx->ast;
    new->arena = &ctx->arena;
    InitSlot(new->ast, &new->root, nullptr, type);

    new->next = nullptr;
    new->span = &new->root;
}

static struct QualType *type_indexof(struct ASTContext *ast, struct QualType *type, size_t index)
{
    auto canon = type_canonical(ast, type);
    if (IsArrayType(canon)) {
        if (IsConstantArrayType(canon)) {
            auto arr_ty = type_container_of(canon, struct ConstantArrayType);
            if (index >= arr_ty->size)
                return nullptr;
        }

        return GetElementType(ast, canon);
    }

    if (IsRecordType(canon)) {
        auto record_ty = type_container_of(canon, struct RecordType);
        struct RecordDecl *record = type_record_decl(record_ty);

        if (record->is_union && index > 0)
            return nullptr;

        auto field = record_indexof(record, index);
        return field ? field->type : nullptr;
    }

    return nullptr;
}

static struct InitSlot *slot_index(struct InitBuilder *ctx, struct InitSlot *current, size_t index)
{
    if (!type_indexof(ctx->ast, current->type, index))
        return nullptr;

    size_t num_slots = index + 1;
    if (num_slots > current->num_slots) {
        struct InitSlot *resized = arena_bump(ctx->arena, num_slots * sizeof(struct InitSlot));
        if (current->num_slots > 0) {
            memcpy(resized, current->slots, current->num_slots * sizeof(struct InitSlot));
        }

        for (size_t i = current->num_slots; i < num_slots; i++) {
            InitSlot(ctx->ast, &resized[i], current, type_indexof(ctx->ast, current->type, i));
        }

        current->slots = resized;
        current->num_slots = num_slots;
    }

    return &current->slots[index];
}

static struct InitSlot *slot_field(struct InitBuilder *ctx, struct InitSlot *current, struct FieldDecl *field)
{
    struct QualType *canon = type_canonical(ctx->ast, current->type);
    assert(IsRecordType(canon));

    auto record_ty = type_container_of(canon, struct RecordType);
    struct RecordDecl *record = type_record_decl(record_ty);

    if (record->is_union) {
        struct InitSlot *slot = slot_index(ctx, current, 0);
        current->field = field;
        slot->type = field->type;
        return slot;
    }

    return slot_index(ctx, current, field->idx_field);
}

static struct InitSlot *slot_first(struct InitBuilder *ctx, struct InitSlot *root)
{
    while (root && type_indexof(ctx->ast, root->type, 0)) {
        root = slot_index(ctx, root, 0);
    }

    return root;
}

static struct InitSlot *slot_next(struct InitBuilder *ctx, struct InitSlot *root, struct InitSlot *current)
{
    for (struct InitSlot *it = current; it != root; it = it->parent) {
        struct InitSlot *parent = it->parent;
        size_t idx = it - parent->slots;

        if (!type_indexof(ctx->ast, parent->type, idx + 1))
            continue;

        struct InitSlot *next = slot_index(ctx, parent, idx + 1);
        return slot_first(ctx, next);
    }

    return current;
}

static struct InitSlot *slot_pull(struct InitSlot *root, struct InitSlot *current)
{
    while (current->parent && current->parent != root) {
        current = current->parent;
    }

    return current;
}

static void MoveInitBuilder(struct InitBuilder *ctx, struct InitSlot *slot)
{
    ctx->next = slot;
    ctx->span = slot;
}

static struct InitSlot *AdvanceInitBuilder(struct InitBuilder *ctx)
{
    if (!ctx->next) {
        ctx->next = slot_first(ctx, &ctx->root);
    } else {
        ctx->next = slot_next(ctx, &ctx->root, ctx->next);
    }

    ctx->span = slot_pull(&ctx->root, ctx->next);
    return ctx->span;
}

static void SetInitBuilder(struct InitBuilder *ctx, struct Expr *expr)
{
    if (expr->kind == InitListExpr) {
        ctx->span->expr = expr;
        ctx->next = ctx->span;
        ctx->span = slot_pull(&ctx->root, ctx->span);
    } else {
        ctx->next->expr = expr;
        ctx->span = slot_pull(&ctx->root, ctx->next);
    }
}

static struct Expr *InitBuilderExpr(struct InitBuilder *ctx, struct InitSlot *slot);

static struct Expr *InitBuilderAggregate(struct InitBuilder *ctx, struct InitSlot *slot, size_t num_slots)
{
    LIST_HEAD(inits);
    for (size_t i = 0; i < num_slots; i++) {
        struct Expr *expr = nullptr;
        if (i < slot->num_slots) {
            expr = InitBuilderExpr(ctx, &slot->slots[i]);
        } else {
            expr = CreateImplicitValueInitExpr(ctx->ast, BuiltinLoc, type_indexof(ctx->ast, slot->type, i));
        }

        list_add_tail(&expr->node, &inits);
    }

    return CreateInitListExpr(ctx->ast, BuiltinLoc, slot->type, &inits);
}

static struct Expr *InitBuilderExpr(struct InitBuilder *ctx, struct InitSlot *slot)
{
    if (slot->expr) {
        return slot->expr;
    }

    if (slot->num_slots == 0) {
        return CreateImplicitValueInitExpr(ctx->ast, BuiltinLoc, slot->type);
    }

    struct QualType *canon = type_canonical(ctx->ast, slot->type);
    if (IsArrayType(canon)) {
        return InitBuilderAggregate(ctx, slot, slot->num_slots);
    }

    if (IsRecordType(canon)) {
        auto record_ty = type_container_of(canon, struct RecordType);
        struct RecordDecl *record = type_record_decl(record_ty);

        if (record->is_union) {
            struct Expr *expr = InitBuilderAggregate(ctx, slot, slot->num_slots);
            auto init = container_of(expr, struct InitListExpr, expr);
            init->field = slot->field;
            return expr;
        }

        return InitBuilderAggregate(ctx, slot, record->num_fields);
    }

    return CreateImplicitValueInitExpr(ctx->ast, BuiltinLoc, slot->type);
}

static struct Expr *FinishInitBuilder(struct InitBuilder *ctx)
{
    struct Expr *expr = InitBuilderExpr(ctx, &ctx->root);

    if (expr->kind != InitListExpr) {
        LIST_HEAD(inits);
        list_add_tail(&expr->node, &inits);
        expr = CreateInitListExpr(ctx->ast, BuiltinLoc, ctx->root.type, &inits);
    }

    return expr;
}

static struct InitSlot *parse_designation_field(struct parser *ctx, struct InitBuilder *builder, struct InitSlot *slot)
{
    struct token ident = ctx->lexer->current;
    if (!lexer_match(ctx->lexer, IdentToken)) {
        lexer_error(ctx->lexer, "expected identifier");
        return nullptr;
    }

    struct QualType *canon = type_canonical(ctx->ast, slot->type);
    if (!IsRecordType(canon)) {
        report_error(ctx->report, ident.Loc, "field designator cannot initialize type '%T'", slot->type);
        return nullptr;
    }

    auto record_ty = type_container_of(canon, struct RecordType);
    struct ValueDecl *field = record_lookup(record_ty->decl, ident.lexeme);
    if (!field) {
        report_error(ctx->report, ident.Loc, "field designator '%S' does not refer to any field in type '%T'",
                     ident.lexeme, slot->type);
        return nullptr;
    }

    if (field->kind == FieldDecl) {
        auto fdecl = container_of(field, struct FieldDecl, vdecl);
        return slot_field(builder, slot, fdecl);
    }

    if (field->kind == IndirectFieldDecl) {
        auto idecl = container_of(field, struct IndirectFieldDecl, vdecl);
        for (size_t i = 0; i < idecl->num_paths; i++) {
            struct FieldDecl *path = idecl->paths[i];
            slot = slot_field(builder, slot, path);
        }

        return slot;
    }

    unreachable();
}

static struct InitSlot *parse_designation_index(struct parser *ctx, struct InitBuilder *builder, struct InitSlot *slot)
{
    struct Expr *index = parse_constant_expr(ctx);
    if (!lexer_match(ctx->lexer, RightSquareToken)) {
        lexer_error(ctx->lexer, "expected ']'");
        return nullptr;
    }

    struct QualType *canon = type_canonical(ctx->ast, slot->type);
    if (!IsArrayType(canon)) {
        report_error(ctx->report, index->Loc, "array designator cannot initialize non-array type '%T'", slot->type);
        return nullptr;
    }

    struct APValue *val = EvalExpr(ctx->ast, index);
    if (!IsAPInt(val)) {
        report_error(ctx->report, index->Loc, "integer constant expression must have integer type, not '%T'",
                     index->type);
        return nullptr;
    }

    auto ival = container_of(val, struct APInt, base);
    size_t idx = mps_u64(ival->value);

    if (IsConstantArrayType(canon)) {
        auto const_arr = type_container_of(canon, struct ConstantArrayType);
        if (idx >= const_arr->size) {
            report_error(ctx->report, index->Loc, "excess elements in array initializer");
            return nullptr;
        }
    }

    return slot_index(builder, slot, idx);
}

static struct InitSlot *parse_designation(struct parser *ctx, struct InitBuilder *builder)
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
     *     . identifier
     */

    struct InitSlot *slot = &builder->root;
    while (true) {
        if (lexer_match(ctx->lexer, AssignToken))
            break;

        if (lexer_match(ctx->lexer, DotToken)) {
            slot = parse_designation_field(ctx, builder, slot);
            continue;
        }

        if (lexer_match(ctx->lexer, LeftSquareToken)) {
            slot = parse_designation_index(ctx, builder, slot);
            continue;
        }

        lexer_error(ctx->lexer, "expected '=' or another designator");
        return slot;
    }

    return slot;
}

struct Expr *parse_braced_initializer(struct parser *ctx, struct QualType *init_ty)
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

    lexer_assert(ctx->lexer, LeftBraceToken);

    struct InitBuilder builder;
    InitBuilder(&builder, ctx, init_ty);

    while (true) {
        if (lexer_is(ctx->lexer, RightBraceToken))
            break;

        struct InitSlot *slot;
        if (lexer_is(ctx->lexer, DotToken) || lexer_is(ctx->lexer, LeftSquareToken)) {
            slot = parse_designation(ctx, &builder);
            MoveInitBuilder(&builder, slot);
        } else {
            slot = AdvanceInitBuilder(&builder);
        }

        struct Expr *expr = parse_initializer(ctx, slot->type);
        if (expr_invalid(expr))
            return nullptr;

        SetInitBuilder(&builder, expr);

        if (!lexer_match(ctx->lexer, CommaToken))
            break;
    }

    if (!lexer_match(ctx->lexer, RightBraceToken)) {
        lexer_error(ctx->lexer, "expected '}'");
        parser_skip(ctx, StopAtSemi | StopAtBrace);
    }

    return FinishInitBuilder(&builder);
}

struct Expr *parse_initializer(struct parser *ctx, struct QualType *init_ty)
{
    /**
     * initializer:
     *     assignment-expression
     *     braced-initializer
     */

    if (lexer_is(ctx->lexer, LeftBraceToken))
        return parse_braced_initializer(ctx, init_ty);

    struct Expr *expr = parse_assign_expr(ctx);
    if (expr_invalid(expr))
        return nullptr;

    struct QualType *canon = type_canonical(ctx->ast, init_ty);
    if (IsScalarType(canon)) {
        struct QualType *unqual = type_unqual(ctx->ast, init_ty);
        expr = TryImplicitConversion(ctx->ast, expr, unqual);
    }

    return expr;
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
    FS_None = 0,
    FS_F = 1 << 0,
    FS_L = 1 << 1,
    FS_D = 1 << 2,
};

static bool parse_float_suffix(const char *suffix, enum FloatSuffix *kind)
{
    *kind = FS_None;

    while (*suffix) {
        if (!strncmp(suffix, "f", 1) || !strncmp(suffix, "F", 1)) {
            if (*kind & FS_F)
                return false;

            suffix++;
            *kind |= FS_F;
        } else if (!strncmp(suffix, "l", 1) || !strncmp(suffix, "L", 1)) {
            if (*kind & FS_L)
                return false;

            suffix++;
            *kind |= FS_L;
        } else if (!strncmp(suffix, "d", 1) || !strncmp(suffix, "D", 1)) {
            if (*kind & FS_D)
                return false;

            suffix++;
            *kind |= FS_D;
        } else {
            return false;
        }
    }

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

    default:
        return CreateErrorType(ctx->ast);
    }
}

static struct Expr *parse_float_number(struct parser *ctx, struct SrcLoc Loc, const char *number)
{
    char *suffix = nullptr;
    f64 value = strtod(number, &suffix);

    enum FloatSuffix suffix_ty = FS_None;
    if (!parse_float_suffix(suffix, &suffix_ty)) {
        report_error(ctx->report, Loc, "invalid suffix '%s' on floating constant", suffix);
        return nullptr;
    }

    struct QualType *float_ty = from_float_suffix(ctx, Loc, suffix_ty);
    if (type_invalid(float_ty)) {
        report_error(ctx->report, Loc, "invalid suffix '%s' on floating constant", suffix);
        return nullptr;
    }

    return CreateFloatingLiteral(ctx->ast, Loc, value, float_ty);
}

static struct QualType *select_integer_type(struct parser *ctx, struct mps value, size_t count, ...)
{
    va_list ap;
    va_start(ap);

    for (size_t i = 0; i < count; i++) {
        auto type = va_arg(ap, struct QualType *);
        if (type_representable(ctx->ast, type, value)) {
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
        return CreateBitintType(ctx->ast, mps_bits(value) + 1, false);

    case IS_UWB:
        return CreateBitintType(ctx->ast, mps_bits(value), true);

    default:
        return CreateErrorType(ctx->ast);
    }
}

static struct Expr *parse_integer_number(struct parser *ctx, struct SrcLoc Loc, struct sv number)
{
    struct sv suffix;
    struct mps value = svtomps(number, &suffix, 0);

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

static inline struct Expr *parse_number(struct parser *ctx, struct SrcLoc Loc, struct sv lexeme)
{
    if (token_is_float(lexeme)) {
        char *buf = sv_cstr(&ctx->arena, lexeme);
        return parse_float_number(ctx, Loc, buf);
    }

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
    struct QualType *type = type_canonical(builder->ast, builder->type);
    if (!IsRecordType(type)) {
        report_error(builder->ast->report, Loc, "offsetof requires struct, union, or class type, '%T' invalid",
                     builder->type);
        return false;
    }

    auto record_ty = type_container_of(type, struct RecordType);
    struct RecordDecl *record = type_record_decl(record_ty);

    struct ValueDecl *member = record_lookup(record, field_name);
    if (!member) {
        report_error(builder->ast->report, Loc, "no member named '%S' in '%S'", field_name, record->symbol);
        return false;
    }

    struct FieldDecl *field = field_canonical(member);
    if (field->bit_width) {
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
    index = LValueConversion(builder->ast, index);

    struct QualType *canon = type_canonical(builder->ast, builder->type);
    if (!IsArrayType(canon)) {
        report_error(builder->ast->report, index->Loc, "subscripted value is not an array");
        return false;
    }

    builder->type = GetElementType(builder->ast, canon);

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

    case StringToken:
        lexer_advance(ctx->lexer);
        return CreateStringLiteral(ctx->ast, tt.Loc, sv_string_literal(tt.lexeme));

    case IdentToken: {
        lexer_advance(ctx->lexer);

        if (!sv_strcmp(tt.lexeme, sv("__builtin_va_arg"))) {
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

            return CreateVaArgExpr(ctx->ast, tt.Loc, ap, type);
        }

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
        return CreateDeclRefExpr(ctx->ast, ctx->fn_scope.fn_decl, tt.Loc, vdecl);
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
            LHS = CreateUnaryExpr(ctx->ast, UE_PostInc, tt.Loc, LHS);
            break;
        }

        case DecrementToken: {
            lexer_advance(ctx->lexer);
            LHS = CreateUnaryExpr(ctx->ast, UE_PostDec, tt.Loc, LHS);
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

        return CreateUnaryExpr(ctx->ast, UE_AddrOf, op.Loc, expr);

    case AsteriskToken:
        lexer_advance(ctx->lexer);

        expr = parse_cast_expr(ctx);
        if (expr_invalid(expr))
            return nullptr;

        return CreateUnaryExpr(ctx->ast, UE_Deref, op.Loc, expr);

    case PlusToken:
        lexer_advance(ctx->lexer);

        expr = parse_cast_expr(ctx);
        if (expr_invalid(expr))
            return nullptr;

        return CreateUnaryExpr(ctx->ast, UE_Plus, op.Loc, expr);

    case MinusToken:
        lexer_advance(ctx->lexer);

        expr = parse_cast_expr(ctx);
        if (expr_invalid(expr))
            return nullptr;

        return CreateUnaryExpr(ctx->ast, UE_Minus, op.Loc, expr);

    case TildeToken:
        lexer_advance(ctx->lexer);

        expr = parse_cast_expr(ctx);
        if (expr_invalid(expr))
            return nullptr;

        return CreateUnaryExpr(ctx->ast, UE_Not, op.Loc, expr);

    case ExclamationToken:
        lexer_advance(ctx->lexer);

        expr = parse_cast_expr(ctx);
        if (expr_invalid(expr))
            return nullptr;

        return CreateUnaryExpr(ctx->ast, UE_LNot, op.Loc, expr);

    case IncrementToken:
        lexer_advance(ctx->lexer);

        expr = parse_cast_expr(ctx);
        if (expr_invalid(expr))
            return nullptr;

        return CreateUnaryExpr(ctx->ast, UE_PreInc, op.Loc, expr);

    case DecrementToken:
        lexer_advance(ctx->lexer);

        expr = parse_cast_expr(ctx);
        if (expr_invalid(expr))
            return nullptr;

        return CreateUnaryExpr(ctx->ast, UE_PreDec, op.Loc, expr);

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

        struct QualType *canon = type_canonical(ctx->ast, type);
        enum CastKind kind = IsVoidType(canon) ? CE_ToVoid : CE_NoOp;
        return CreateCastExpr(ctx->ast, lparen.Loc, kind, type, Sub);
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

            LHS = CreateBinaryExpr(ctx->ast, BE_Mul, op.Loc, LHS, RHS);
            break;

        case SlashToken:
            lexer_advance(ctx->lexer);

            RHS = parse_cast_expr(ctx);
            if (expr_invalid(RHS))
                return nullptr;

            LHS = CreateBinaryExpr(ctx->ast, BE_Div, op.Loc, LHS, RHS);
            break;

        case PercentToken:
            lexer_advance(ctx->lexer);

            RHS = parse_cast_expr(ctx);
            if (expr_invalid(RHS))
                return nullptr;

            LHS = CreateBinaryExpr(ctx->ast, BE_Rem, op.Loc, LHS, RHS);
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

            LHS = CreateBinaryExpr(ctx->ast, BE_Add, op.Loc, LHS, RHS);
            break;

        case MinusToken:
            lexer_advance(ctx->lexer);

            RHS = parse_mul_expr(ctx);
            if (expr_invalid(RHS))
                return nullptr;

            LHS = CreateBinaryExpr(ctx->ast, BE_Sub, op.Loc, LHS, RHS);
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

            LHS = CreateBinaryExpr(ctx->ast, BE_Shl, op.Loc, LHS, RHS);
            break;

        case RightShiftToken:
            lexer_advance(ctx->lexer);

            RHS = parse_add_expr(ctx);
            if (expr_invalid(RHS))
                return nullptr;

            LHS = CreateBinaryExpr(ctx->ast, BE_Shr, op.Loc, LHS, RHS);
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

            LHS = CreateBinaryExpr(ctx->ast, BE_LT, op.Loc, LHS, RHS);
            break;

        case GreaterThanToken:
            lexer_advance(ctx->lexer);

            RHS = parse_shift_expr(ctx);
            if (expr_invalid(RHS))
                return nullptr;

            LHS = CreateBinaryExpr(ctx->ast, BE_GT, op.Loc, LHS, RHS);
            break;

        case LessThanEqualsToken:
            lexer_advance(ctx->lexer);

            RHS = parse_shift_expr(ctx);
            if (expr_invalid(RHS))
                return nullptr;

            LHS = CreateBinaryExpr(ctx->ast, BE_LE, op.Loc, LHS, RHS);
            break;

        case GreaterThanEqualsToken:
            lexer_advance(ctx->lexer);

            RHS = parse_shift_expr(ctx);
            if (expr_invalid(RHS))
                return nullptr;

            LHS = CreateBinaryExpr(ctx->ast, BE_GE, op.Loc, LHS, RHS);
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

            LHS = CreateBinaryExpr(ctx->ast, BE_EQ, op.Loc, LHS, RHS);
            break;

        case NotEqualsToken:
            lexer_advance(ctx->lexer);

            RHS = parse_compare_expr(ctx);
            if (expr_invalid(RHS))
                return nullptr;

            LHS = CreateBinaryExpr(ctx->ast, BE_NE, op.Loc, LHS, RHS);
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

        LHS = CreateBinaryExpr(ctx->ast, BE_And, op.Loc, LHS, RHS);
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

        LHS = CreateBinaryExpr(ctx->ast, BE_Xor, op.Loc, LHS, RHS);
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

        LHS = CreateBinaryExpr(ctx->ast, BE_Or, op.Loc, LHS, RHS);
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

        LHS = CreateBinaryExpr(ctx->ast, BE_LAnd, op.Loc, LHS, RHS);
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

        LHS = CreateBinaryExpr(ctx->ast, BE_LOr, op.Loc, LHS, RHS);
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

        return CreateBinaryExpr(ctx->ast, BE_Assign, op.Loc, LHS, RHS);

    case MulAssignToken:
        lexer_advance(ctx->lexer);

        RHS = parse_assign_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        return CreateCompoundAssignExpr(ctx->ast, BE_MulAssign, op.Loc, LHS, RHS);

    case DivAssignToken:
        lexer_advance(ctx->lexer);

        RHS = parse_assign_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        return CreateCompoundAssignExpr(ctx->ast, BE_DivAssign, op.Loc, LHS, RHS);

    case RemAssignToken:
        lexer_advance(ctx->lexer);

        RHS = parse_assign_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        return CreateCompoundAssignExpr(ctx->ast, BE_RemAssign, op.Loc, LHS, RHS);

    case AddAssignToken:
        lexer_advance(ctx->lexer);

        RHS = parse_assign_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        return CreateCompoundAssignExpr(ctx->ast, BE_AddAssign, op.Loc, LHS, RHS);

    case SubAssignToken:
        lexer_advance(ctx->lexer);

        RHS = parse_assign_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        return CreateCompoundAssignExpr(ctx->ast, BE_SubAssign, op.Loc, LHS, RHS);

    case ShlAssignToken:
        lexer_advance(ctx->lexer);

        RHS = parse_assign_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        return CreateCompoundAssignExpr(ctx->ast, BE_ShlAssign, op.Loc, LHS, RHS);

    case ShrAssignToken:
        lexer_advance(ctx->lexer);

        RHS = parse_assign_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        return CreateCompoundAssignExpr(ctx->ast, BE_ShrAssign, op.Loc, LHS, RHS);

    case AndAssignToken:
        lexer_advance(ctx->lexer);

        RHS = parse_assign_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        return CreateCompoundAssignExpr(ctx->ast, BE_AndAssign, op.Loc, LHS, RHS);

    case XorAssignToken:
        lexer_advance(ctx->lexer);

        RHS = parse_assign_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        return CreateCompoundAssignExpr(ctx->ast, BE_XorAssign, op.Loc, LHS, RHS);

    case OrAssignToken:
        lexer_advance(ctx->lexer);

        RHS = parse_assign_expr(ctx);
        if (expr_invalid(RHS))
            return nullptr;

        return CreateCompoundAssignExpr(ctx->ast, BE_OrAssign, op.Loc, LHS, RHS);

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

        LHS = CreateBinaryExpr(ctx->ast, BE_Comma, op.Loc, LHS, RHS);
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
