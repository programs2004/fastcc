#include "pp_parser_stmt.h"

#include "pp_parser_expr.h"

#include "linux/ilog2.h"

static void pp_skip_excluded(struct pp_parser *ctx)
{
    struct pp_cond_frame *info = ctx->cond;
    struct pp_include_frame *frame = ctx->include_stack;

    struct pp_token token;
    while (pp_parser_lex(ctx, &token)) {
        if (ctx->include_stack != frame) {
            pp_parser_unwind(ctx, &token);
            return;
        }

        if (!token.newline)
            continue;

        if (!pp_token_is(&token, PP_HASH))
            continue;

        pp_parser_lex(ctx, &token);

        switch (token.kind) {
        case PP_IF:
        case PP_IFDEF:
        case PP_IFNDEF:
            pp_parser_push_conditional(ctx, token.Loc);
            pp_parser_skip(ctx, &token);
            break;

        case PP_ELIF:
            if (ctx->cond != info) {
                pp_parser_skip(ctx, &token);
                break;
            }
            pp_parser_elif(ctx, &token);
            return;

        case PP_ELIFDEF:
            if (ctx->cond != info) {
                pp_parser_skip(ctx, &token);
                break;
            }
            pp_parser_elifdef(ctx, &token);
            return;

        case PP_ELIFNDEF:
            if (ctx->cond != info) {
                pp_parser_skip(ctx, &token);
                break;
            }
            pp_parser_elifndef(ctx, &token);
            return;

        case PP_ELSE:
            if (ctx->cond != info) {
                pp_parser_skip(ctx, &token);
                break;
            }
            pp_parser_else(ctx, &token);
            return;

        case PP_ENDIF:
            if (ctx->cond != info) {
                pp_parser_pop_conditional(ctx);
                pp_parser_skip(ctx, &token);
                break;
            }
            pp_parser_endif(ctx, &token);
            return;

        default:
            pp_parser_skip(ctx, &token);
            break;
        }
    }
}

void pp_parser_if(struct pp_parser *ctx, struct pp_token *directive)
{
    struct pp_cond_frame *info = pp_parser_push_conditional(ctx, directive->Loc);

    struct pp_token token;
    struct mps cond = pp_parser_expr(ctx, &token);

    if (!pp_token_is(&token, PP_EOL)) {
        report_error(ctx->report, token.Loc, "expected end of line in preprocessor expression");
        pp_parser_skip(ctx, &token);
    }

    info->cond_taken = mps_sign(cond);

    if (!info->cond_taken)
        pp_skip_excluded(ctx);
}

void pp_parser_ifdef(struct pp_parser *ctx, struct pp_token *directive)
{
    struct pp_cond_frame *info = pp_parser_push_conditional(ctx, directive->Loc);

    struct pp_token ident;
    if (!pp_parser_lex(ctx, &ident) || pp_token_is(&ident, PP_EOL)) {
        report_error(ctx->report, directive->Loc, "macro name missing");
        return;
    }

    if (!pp_token_is(&ident, PP_IDENT)) {
        report_error(ctx->report, ident.Loc, "macro name must be an identifier");
        pp_skip_excluded(ctx);
        return;
    }

    struct pp_token token;
    if (pp_parser_lex(ctx, &token) && !pp_token_is(&token, PP_EOL)) {
        report_error(ctx->report, token.Loc, "extra tokens at end of #ifdef directive");
        pp_skip_excluded(ctx);
        return;
    }

    bool cond = macro_get(ctx, ident.lexeme);
    info->cond_taken = cond;

    if (!cond)
        pp_skip_excluded(ctx);
}

void pp_parser_ifndef(struct pp_parser *ctx, struct pp_token *directive, bool has_tokens)
{
    // note: only an #ifndef with no tokens before it in its file may begin the include guard.
    //       this is decided before the push, since a top-level conditional invalidates the guard.
    struct pp_include_frame *frame = ctx->include_stack;
    bool first = !has_tokens && sv_empty(frame->guard);

    struct pp_cond_frame *info = pp_parser_push_conditional(ctx, directive->Loc);

    struct pp_token ident;
    if (!pp_parser_lex(ctx, &ident) || pp_token_is(&ident, PP_EOL)) {
        report_error(ctx->report, directive->Loc, "macro name missing");
        return;
    }

    if (!pp_token_is(&ident, PP_IDENT)) {
        report_error(ctx->report, ident.Loc, "macro name must be an identifier");
        pp_skip_excluded(ctx);
        return;
    }

    struct pp_token token;
    if (pp_parser_lex(ctx, &token) && !pp_token_is(&token, PP_EOL)) {
        report_error(ctx->report, token.Loc, "extra tokens at end of #ifndef directive");
        pp_skip_excluded(ctx);
        return;
    }

    bool cond = !macro_get(ctx, ident.lexeme);
    info->cond_taken = cond;

    // note: the include guard begins only if its macro is not defined yet.
    if (cond && first) {
        frame->guard = ident.lexeme;
    }

    if (!cond)
        pp_skip_excluded(ctx);
}

void pp_parser_elif(struct pp_parser *ctx, struct pp_token *directive)
{
    struct pp_cond_frame *info = ctx->cond;
    if (!info || info->else_exist) {
        report_error(ctx->report, directive->Loc, "#elif without #if");
        pp_parser_skip(ctx, directive);
        return;
    }

    info->elif_exist = true;

    struct pp_token token;
    struct mps cond = pp_parser_expr(ctx, &token);

    if (!pp_token_is(&token, PP_EOL)) {
        report_error(ctx->report, token.Loc, "expected end of line in preprocessor expression");
        pp_parser_skip(ctx, &token);
    }

    if (!mps_sign(cond) || info->cond_taken)
        pp_skip_excluded(ctx);

    info->cond_taken |= mps_sign(cond);
}

void pp_parser_elifdef(struct pp_parser *ctx, struct pp_token *directive)
{
    struct pp_cond_frame *info = ctx->cond;
    if (!info || info->else_exist) {
        report_error(ctx->report, directive->Loc, "#elifdef without #if");
        pp_parser_skip(ctx, directive);
        return;
    }

    info->elif_exist = true;

    struct pp_token ident;
    if (!pp_parser_lex(ctx, &ident) || pp_token_is(&ident, PP_EOL)) {
        report_error(ctx->report, directive->Loc, "macro name missing");
        return;
    }

    if (!pp_token_is(&ident, PP_IDENT)) {
        report_error(ctx->report, ident.Loc, "macro name must be an identifier");
        pp_skip_excluded(ctx);
        return;
    }

    struct pp_token token;
    if (pp_parser_lex(ctx, &token) && !pp_token_is(&token, PP_EOL)) {
        report_error(ctx->report, token.Loc, "extra tokens at end of #ifdef directive");
        pp_skip_excluded(ctx);
        return;
    }

    bool cond = macro_get(ctx, ident.lexeme);
    if (!cond || info->cond_taken)
        pp_skip_excluded(ctx);

    info->cond_taken |= cond;
}

void pp_parser_elifndef(struct pp_parser *ctx, struct pp_token *directive)
{
    struct pp_cond_frame *info = ctx->cond;
    if (!info || info->else_exist) {
        report_error(ctx->report, directive->Loc, "#elifndef without #if");
        pp_parser_skip(ctx, directive);
        return;
    }

    info->elif_exist = true;

    struct pp_token ident;
    if (!pp_parser_lex(ctx, &ident) || pp_token_is(&ident, PP_EOL)) {
        report_error(ctx->report, directive->Loc, "macro name missing");
        return;
    }

    if (!pp_token_is(&ident, PP_IDENT)) {
        report_error(ctx->report, ident.Loc, "macro name must be an identifier");
        pp_skip_excluded(ctx);
        return;
    }

    struct pp_token token;
    if (pp_parser_lex(ctx, &token) && !pp_token_is(&token, PP_EOL)) {
        report_error(ctx->report, token.Loc, "extra tokens at end of #ifdef directive");
        pp_skip_excluded(ctx);
        return;
    }

    bool cond = !macro_get(ctx, ident.lexeme);
    if (!cond || info->cond_taken)
        pp_skip_excluded(ctx);

    info->cond_taken |= cond;
}

void pp_parser_else(struct pp_parser *ctx, struct pp_token *directive)
{
    struct pp_cond_frame *info = ctx->cond;
    if (!info || info->else_exist) {
        report_error(ctx->report, directive->Loc, "#else without #if");
        pp_parser_skip(ctx, directive);
        return;
    }

    struct pp_token token;
    if (pp_parser_lex(ctx, &token) && !pp_token_is(&token, PP_EOL)) {
        report_warning(ctx->report, token.Loc, "extra tokens at end of #else directive");
        pp_parser_skip(ctx, &token);
    }

    info->else_exist = true;
    if (info->cond_taken) {
        pp_skip_excluded(ctx);
        return;
    }

    info->cond_taken = true;
}

void pp_parser_endif(struct pp_parser *ctx, struct pp_token *directive)
{
    struct pp_cond_frame *info = ctx->cond;
    if (!info) {
        report_error(ctx->report, directive->Loc, "#endif without #if");
        return;
    }

    pp_parser_pop_conditional(ctx);

    struct pp_token token;
    if (pp_parser_lex(ctx, &token) && !pp_token_is(&token, PP_EOL)) {
        report_warning(ctx->report, token.Loc, "extra tokens at end of #endif directive");
        pp_parser_skip(ctx, &token);
    }

    // note: a top-level #endif while the include guard is valid closes the guard,
    //       which leaves no tokens outside it unless the guard has an #elif or #else.

    struct pp_include_frame *frame = ctx->include_stack;
    bool guarded = frame && !sv_empty(frame->guard);
    bool toplevel = !info->prev;

    if (guarded && toplevel && !info->elif_exist && !info->else_exist) {
        frame->has_tokens = false;
    }
}

bool pp_parser_header(struct pp_parser *ctx, struct pp_token *token, struct sv *header, bool *is_system)
{
    if (!pp_parser_expand(ctx, token)) {
        report_error(ctx->report, token->Loc, "expected \"FILENAME\" or <FILENAME>");
        return false;
    }

    switch (token->kind) {
    case PP_STRING: {
        *is_system = false;
        struct sv lexeme = token->lexeme;
        *header = sv_slice(lexeme, 1, lexeme.size - 1);
        break;
    }

    case PP_LESS: {
        *is_system = true;

        *header = sv("");
        while (true) {
            if (!pp_parser_lex(ctx, token) || pp_token_is(token, PP_EOL)) {
                report_error(ctx->report, token->Loc, "expected '>'");
                return false;
            }

            if (pp_token_is(token, PP_GREATER))
                break;

            *header = sv_strcat(&ctx->arena, *header, token->lexeme);
            pp_parser_expand_token(ctx, token);
        }
        break;
    }

    default:
        report_error(ctx->report, token->Loc, "expected \"FILENAME\" or <FILENAME>");
        return false;
    }

    return true;
}

void pp_parser_include(struct pp_parser *ctx, struct pp_token *directive, bool include_next)
{
    struct include_path *dir = nullptr;
    if (include_next)
        dir = pp_parser_include_next_start(ctx, directive->Loc);

    struct sv filename;
    bool is_system = false;

    struct pp_token token;
    if (!pp_parser_header(ctx, &token, &filename, &is_system)) {
        pp_parser_skip(ctx, &token);
        return;
    }

    struct pp_token extra;
    if (pp_parser_expand(ctx, &extra) && !pp_token_is(&extra, PP_EOL)) {
        report_warning(ctx->report, extra.Loc, "extra tokens at end of #%s directive",
                       include_next ? "include_next" : "include");
        pp_parser_skip(ctx, &extra);
    }

    const char *path = source_map_fullpath(ctx->source_map, filename, directive->Loc, is_system, &dir);
    if (!path) {
        report_error(ctx->report, directive->Loc, "'%S' file not found", filename);
        return;
    }

    // note: a header is a system header if it was found in a system directory or included from one.
    bool in_system = (dir && dir->is_system) || source_is_system(ctx->source_map, directive->Loc.path);

    struct source *source = source_from(ctx->source_map, path, in_system);
    if (!source) {
        report_error(ctx->report, directive->Loc, "'%S' file not found", filename);
        return;
    }

    // note: entering a file again has no effect while the macro of its include guard is defined.
    //       a file without an include guard has an empty guard, which names no macro.
    if (macro_get(ctx, source->guard))
        return;

    struct pp_lexer *lexer = arena_bump(&ctx->arena, sizeof *lexer);
    pp_lexer_init(lexer, ctx->report, source);
    pp_parser_push_include_stream(ctx, &lexer->stream, dir, source);
}

bool pp_parser_balanced(struct pp_parser *ctx, struct pp_token *token, struct list_head *tokens)
{
    int depth = 0;

    while (pp_parser_lex(ctx, token)) {
        switch (token->kind) {
        case PP_L_PAREN:
            depth++;
            break;

        case PP_R_PAREN:
            if (depth == 0)
                return true;

            depth--;
            break;

        case PP_EOL:
            report_error(ctx->report, token->Loc, "expected ')'");
            pp_parser_skip(ctx, token);
            return false;

        default:
            break;
        }

        struct pp_token *new = pp_token_dup(&ctx->arena, token);
        list_add_tail(&new->node, tokens);
    }

    report_error(ctx->report, token->Loc, "expected ')'");
    pp_parser_skip(ctx, token);
    return false;
}

bool pp_parser_limit(struct pp_parser *ctx, struct pp_token *token, struct pp_embed_params *params)
{
    if (params->has_limit) {
        report_error(ctx->report, token->Loc, "cannot specify parameter 'limit' twice in the same '#embed' directive");
        pp_parser_skip(ctx, token);
        return false;
    }

    if (!pp_parser_expand(ctx, token) || !pp_token_is(token, PP_L_PAREN)) {
        report_error(ctx->report, token->Loc, "expected '('");
        pp_parser_skip(ctx, token);
        return false;
    }

    if (!pp_parser_expand(ctx, token) || pp_token_is(token, PP_EOL) || pp_token_is(token, PP_R_PAREN)) {
        report_error(ctx->report, token->Loc, "expected value in expression");
        pp_parser_skip(ctx, token);
        return false;
    }

    pp_parser_unwind(ctx, token);

    struct mps num_limits = pp_parser_expr(ctx, token);
    if (mps_sign(num_limits) < 0) {
        report_error(ctx->report, token->Loc, "invalid value '%I'; must be positive", num_limits);
        pp_parser_skip(ctx, token);
        return false;
    }

    params->num_limits = mps_to_u64(num_limits);

    if (!pp_token_is(token, PP_R_PAREN)) {
        report_error(ctx->report, token->Loc, "expected ')'");
        pp_parser_skip(ctx, token);
        return false;
    }

    params->has_limit = true;
    return true;
}

bool pp_parser_prefix(struct pp_parser *ctx, struct pp_token *token, struct pp_embed_params *params)
{
    if (params->has_prefix) {
        report_error(ctx->report, token->Loc, "cannot specify parameter 'prefix' twice in the same '#embed' directive");
        pp_parser_skip(ctx, token);
        return false;
    }

    if (!pp_parser_expand(ctx, token) || !pp_token_is(token, PP_L_PAREN)) {
        report_error(ctx->report, token->Loc, "expected '('");
        pp_parser_skip(ctx, token);
        return false;
    }

    if (!pp_parser_balanced(ctx, token, &params->prefix_tokens))
        return false;

    params->has_prefix = true;
    return true;
}

bool pp_parser_suffix(struct pp_parser *ctx, struct pp_token *token, struct pp_embed_params *params)
{
    if (params->has_suffix) {
        report_error(ctx->report, token->Loc, "cannot specify parameter 'suffix' twice in the same '#embed' directive");
        pp_parser_skip(ctx, token);
        return false;
    }

    if (!pp_parser_expand(ctx, token) || !pp_token_is(token, PP_L_PAREN)) {
        report_error(ctx->report, token->Loc, "expected '('");
        pp_parser_skip(ctx, token);
        return false;
    }

    if (!pp_parser_balanced(ctx, token, &params->suffix_tokens))
        return false;

    params->has_suffix = true;
    return true;
}

bool pp_parser_if_empty(struct pp_parser *ctx, struct pp_token *token, struct pp_embed_params *params)
{
    if (params->has_if_empty) {
        report_error(ctx->report, token->Loc,
                     "cannot specify parameter 'if_empty' twice in the same '#embed' directive");
        pp_parser_skip(ctx, token);
        return false;
    }

    if (!pp_parser_expand(ctx, token) || !pp_token_is(token, PP_L_PAREN)) {
        report_error(ctx->report, token->Loc, "expected '('");
        pp_parser_skip(ctx, token);
        return false;
    }

    if (!pp_parser_balanced(ctx, token, &params->if_empty_tokens))
        return false;

    params->has_if_empty = true;
    return true;
}

static void pp_parser_embed_ident(struct pp_parser *ctx, struct pp_token *token)
{
    struct sv name = token->lexeme;
    pp_parser_expand(ctx, token);

    if (pp_token_is(token, PP_COLON_COLON)) {
        if (!pp_parser_expand(ctx, token) || !pp_token_is(token, PP_IDENT)) {
            report_error(ctx->report, token->Loc, "expected identifier");
            return;
        }

        name = sv_strcat(&ctx->arena, name, sv("::"));
        name = sv_strcat(&ctx->arena, name, token->lexeme);

        pp_parser_expand(ctx, token);
    }

    if (pp_token_is(token, PP_L_PAREN)) {
        LIST_HEAD(tokens);
        if (!pp_parser_balanced(ctx, token, &tokens))
            return;
    }

    report_error(ctx->report, token->Loc, "unknown embed preprocessor parameter '%S'", name);
}

bool pp_parser_embed_params(struct pp_parser *ctx, struct pp_token *token, struct pp_embed_params *params)
{
    while (true) {
        pp_parser_expand(ctx, token);

        switch (token->kind) {
        case PP_EOL:
        case PP_R_PAREN:
            return true;

        case PP_LIMIT:
            if (pp_parser_limit(ctx, token, params))
                continue;

            return false;

        case PP_PREFIX:
            if (pp_parser_prefix(ctx, token, params))
                continue;

            return false;

        case PP_SUFFIX:
            if (pp_parser_suffix(ctx, token, params))
                continue;

            return false;

        case PP_IF_EMPTY:
            if (pp_parser_if_empty(ctx, token, params))
                continue;

            return false;

        case PP_IDENT: {
            pp_parser_embed_ident(ctx, token);
            pp_parser_skip(ctx, token);
            return false;
        }

        default:
            report_error(ctx->report, token->Loc, "expected identifier");
            pp_parser_skip(ctx, token);
            return false;
        }
    }
}

void pp_parser_embed(struct pp_parser *ctx, struct pp_token *directive)
{
    struct sv filename;
    bool is_system = false;

    struct pp_token token;
    if (!pp_parser_header(ctx, &token, &filename, &is_system)) {
        pp_parser_skip(ctx, &token);
        return;
    }

    struct pp_embed_params *params = arena_bump(&ctx->arena, sizeof *params);
    pp_embed_params_init(params);

    if (!pp_parser_embed_params(ctx, &token, params))
        return;

    if (pp_token_is(&token, PP_R_PAREN)) {
        report_error(ctx->report, token.Loc, "expected identifier");
        pp_parser_skip(ctx, &token);
        return;
    }

    struct include_path *dir = nullptr;
    const char *path = source_map_fullpath(ctx->source_map, filename, directive->Loc, is_system, &dir);

    if (!path) {
        report_error(ctx->report, directive->Loc, "'%S' file not found", filename);
        return;
    }

    size_t num_bytes = params->has_limit ? params->num_limits : zu(-1);
    struct source *source = source_from_binary(ctx->source_map, path, num_bytes);

    if (!source) {
        report_error(ctx->report, directive->Loc, "'%S' file not found", filename);
        return;
    }

    struct pp_embed *embed = arena_bump(&ctx->arena, sizeof *embed);
    pp_embed_init(embed, ctx->driver, source, params);
    pp_parser_push_stream(ctx, &embed->stream);
}

static bool pp_parser_params(struct pp_parser *ctx, struct pp_token *token, struct fn_macro *fn)
{
    if (!pp_parser_lex(ctx, token) || pp_token_is(token, PP_EOL)) {
        report_error(ctx->report, token->Loc, "missing ')' in macro parameter list");
        return false;
    }

    if (pp_token_is(token, PP_R_PAREN))
        return true;

    while (true) {
        if (pp_token_is(token, PP_ELLIPSIS)) {
            if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_R_PAREN)) {
                report_error(ctx->report, token->Loc, "missing ')' in macro parameter list");
                return false;
            }

            fn->va_args = sv("__VA_ARGS__");
            return true;
        }

        if (!pp_token_is(token, PP_IDENT)) {
            if (pp_token_is(token, PP_EOL)) {
                report_error(ctx->report, token->Loc, "missing ')' in macro parameter list");
            } else if (list_empty(&fn->params)) {
                report_error(ctx->report, token->Loc, "invalid token in macro parameter list");
            } else if (pp_token_is(token, PP_R_PAREN)) {
                report_error(ctx->report, token->Loc, "expected identifier in macro parameter list");
            } else {
                report_error(ctx->report, token->Loc, "expected comma in macro parameter list");
            }
            return false;
        }

        if (fn_macro_exist(fn, token->lexeme)) {
            report_error(ctx->report, token->Loc, "duplicate macro parameter name '%S'", token->lexeme);
            return false;
        }

        struct pp_token *new = pp_token_dup(&ctx->arena, token);
        list_add_tail(&new->node, &fn->params);

        if (!pp_parser_lex(ctx, token) || pp_token_is(token, PP_EOL)) {
            report_error(ctx->report, token->Loc, "expected comma in macro parameter list");
            return false;
        }

        if (pp_token_is(token, PP_ELLIPSIS)) {
            if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_R_PAREN)) {
                report_error(ctx->report, token->Loc, "missing ')' in macro parameter list");
                return false;
            }

            fn->va_args = new->lexeme;
            return true;
        }

        if (pp_token_is(token, PP_R_PAREN))
            return true;

        if (!pp_token_is(token, PP_COMMA)) {
            report_error(ctx->report, token->Loc, "expected comma in macro parameter list");
            return false;
        }

        if (!pp_parser_lex(ctx, token) || pp_token_is(token, PP_EOL)) {
            report_error(ctx->report, token->Loc, "missing ')' in macro parameter list");
            return false;
        }
    }
}

static bool validate_fn_replacement(struct pp_parser *ctx, struct fn_macro *fn)
{
    struct pp_token *it;
    list_for_each_entry (it, &fn->tokens, node) {
        if (pp_token_is(it, PP_HASH)) {
            struct pp_token *next = list_next_entry(it, node);
            if (list_entry_is_head(next, &fn->tokens, node)) {
                report_error(ctx->report, it->Loc, "'#' is not followed by a macro parameter");
                return false;
            }

            if (!fn_macro_exist(fn, next->lexeme)) {
                report_error(ctx->report, it->Loc, "'#' is not followed by a macro parameter");
                return false;
            }

            continue;
        }

        if (pp_token_is(it, PP_VA_OPT)) {
            struct pp_token *lparen = list_next_entry(it, node);
            if (list_entry_is_head(lparen, &fn->tokens, node) || !pp_token_is(lparen, PP_L_PAREN)) {
                report_error(ctx->report, it->Loc, "missing '(' following __VA_OPT__");
                return false;
            }

            int depth = 0;
            struct pp_token *next = lparen;

            while (!list_entry_is_head(next, &fn->tokens, node)) {
                if (pp_token_is(next, PP_L_PAREN))
                    depth++;

                if (pp_token_is(next, PP_R_PAREN)) {
                    depth--;
                    if (depth == 0)
                        break;
                }

                if (pp_token_is(next, PP_VA_OPT)) {
                    report_error(ctx->report, next->Loc,
                                 "__VA_OPT__ cannot be nested within its own replacement tokens");
                    return false;
                }

                next = list_next_entry(next, node);
            }

            if (list_entry_is_head(next, &fn->tokens, node)) {
                struct pp_token *last = list_last_entry(&fn->tokens, struct pp_token, node);
                if (pp_token_is(last, PP_IDENT)) {
                    report_error(ctx->report, last->Loc, "missing ')' after identifier");
                } else {
                    report_error(ctx->report, last->Loc, "missing ')' after '%S'", last->lexeme);
                }
                return false;
            }

            struct pp_token *first = list_next_entry(lparen, node);
            if (pp_token_is(first, PP_HASH_HASH)) {
                report_error(ctx->report, first->Loc, "'##' cannot appear at start of __VA_OPT__ argument");
                return false;
            }

            struct pp_token *last = list_prev_entry(next, node);
            if (pp_token_is(last, PP_HASH_HASH)) {
                report_error(ctx->report, last->Loc, "'##' cannot appear at end of __VA_OPT__ argument");
                return false;
            }

            continue;
        }
    }

    return true;
}

static bool macro_is_variadic(struct macro *m)
{
    if (m->kind != MACRO_FUNCTION)
        return false;

    auto fn = container_of(m, struct fn_macro, macro);
    return !sv_empty(fn->va_args);
}

static bool pp_parser_replacement(struct pp_parser *ctx, struct pp_token *token, struct macro *m)
{
    while (!pp_token_is(token, PP_EOL)) {
        bool variadic = macro_is_variadic(m);
        if (!variadic && pp_token_is(token, PP_VA_OPT))
            report_warning(ctx->report, token->Loc, "__VA_OPT__ can only appear in the expansion of a variadic macro");

        if (!variadic && pp_token_is(token, PP_VA_ARGS))
            report_warning(ctx->report, token->Loc,
                           "__VA_ARGS__ can only appear in the expansion of a C99 variadic macro");

        struct pp_token *new = pp_token_dup(&ctx->arena, token);
        list_add_tail(&new->node, &m->tokens);

        if (!pp_parser_lex(ctx, token))
            break;
    }

    if (!list_empty(&m->tokens)) {
        struct pp_token *first = list_first_entry(&m->tokens, struct pp_token, node);
        if (pp_token_is(first, PP_HASH_HASH)) {
            report_error(ctx->report, first->Loc, "'##' cannot appear at start of macro expansion");
            return false;
        }

        struct pp_token *last = list_last_entry(&m->tokens, struct pp_token, node);
        if (pp_token_is(last, PP_HASH_HASH)) {
            report_error(ctx->report, last->Loc, "'##' cannot appear at end of macro expansion");
            return false;
        }

        if (m->kind == MACRO_FUNCTION) {
            auto fn = container_of(m, struct fn_macro, macro);
            return validate_fn_replacement(ctx, fn);
        }
    }

    return true;
}

void pp_parser_define(struct pp_parser *ctx, struct pp_token *directive)
{
    struct pp_token ident;
    if (!pp_parser_lex(ctx, &ident) || pp_token_is(&ident, PP_EOL)) {
        report_error(ctx->report, directive->Loc, "macro name missing");
        return;
    }

    if (!pp_token_is(&ident, PP_IDENT)) {
        report_error(ctx->report, ident.Loc, "macro name must be an identifier");
        pp_parser_skip(ctx, &ident);
        return;
    }

    struct pp_token token;
    pp_parser_lex(ctx, &token);

    if (pp_token_is(&ident, PP_TRUE) || pp_token_is(&ident, PP_FALSE)) {
        report_warning(ctx->report, ident.Loc, "keyword is hidden by macro definition");
    }

    struct macro *new;
    if (!token.space && pp_token_is(&token, PP_L_PAREN)) {
        struct fn_macro *fn = arena_bump(&ctx->arena, sizeof *fn);
        fn_macro_init(fn, ident.lexeme);

        if (!pp_parser_params(ctx, &token, fn)) {
            pp_parser_skip(ctx, &token);
            return;
        }

        new = &fn->macro;
        pp_parser_lex(ctx, &token);
    } else {
        new = arena_bump(&ctx->arena, sizeof *new);
        macro_init(new, ident.lexeme);

        if (!token.space && !pp_token_is(&token, PP_EOL)) {
            report_warning(ctx->report, token.Loc, "ISO C99 requires whitespace after the macro name");
            pp_parser_skip(ctx, &token);
        }
    }

    if (!pp_parser_replacement(ctx, &token, new)) {
        pp_parser_skip(ctx, &token);
        return;
    }

    struct macro *macro = macro_put(ctx, new);
    if (!macro)
        return;

    if (macro->is_builtin) {
        report_warning(ctx->report, ident.Loc, "redefining builtin macro");
    } else if (!macro_equals(macro, new)) {
        report_warning(ctx->report, ident.Loc, "'%S' macro redefined", ident.lexeme);
    }
}

void pp_parser_undef(struct pp_parser *ctx, struct pp_token *directive)
{
    struct pp_token ident;
    if (!pp_parser_lex(ctx, &ident) || pp_token_is(&ident, PP_EOL)) {
        report_error(ctx->report, directive->Loc, "macro name missing");
        return;
    }

    if (!pp_token_is(&ident, PP_IDENT)) {
        report_error(ctx->report, ident.Loc, "macro name must be an identifier");
        pp_parser_skip(ctx, &ident);
        return;
    }

    struct macro *macro = macro_get(ctx, ident.lexeme);
    if (macro) {
        if (macro->is_builtin) {
            report_warning(ctx->report, ident.Loc, "undefining builtin macro");
        }

        hash_del(&macro->node);
    }
}

void pp_parser_line(struct pp_parser *ctx, struct pp_token *directive)
{
    auto lexer = container_of(ctx->stream, struct pp_lexer, stream);

    struct pp_token token;
    if (!pp_parser_expand(ctx, &token) || !pp_token_is(&token, PP_NUMBER)) {
        report_error(ctx->report, directive->Loc, "#line directive requires a positive integer argument");
        pp_parser_skip(ctx, &token);
        return;
    }

    struct sv suffix;
    struct mps lineno = str_to_mps(token.lexeme, &suffix, 10);

    if (!sv_empty(suffix)) {
        report_error(ctx->report, token.Loc, "#line directive requires a simple digit sequence");
        pp_parser_skip(ctx, &token);
        return;
    }

    if (!mps_sign(lineno)) {
        report_warning(ctx->report, token.Loc, "#line directive with zero argument is a GNU extension");
    }

    if (mps_gt_imm_u(lineno, 2147483647)) {
        report_error(ctx->report, token.Loc,
                     "C requires #line number to be less than 2147483648, allowed as extension");
        pp_parser_skip(ctx, &token);
        return;
    }

    pp_lexer_lineno(lexer, mps_to_u64(lineno));

    if (!pp_parser_expand(ctx, &token))
        return;

    if (!pp_token_is(&token, PP_EOL)) {
        if (!pp_token_is(&token, PP_STRING)) {
            report_error(ctx->report, token.Loc, "invalid filename for #line directive");
            pp_parser_skip(ctx, &token);
            return;
        }

        struct sv lexeme = token.lexeme;
        lexeme = sv_slice(lexeme, 1, lexeme.size - 1);

        char *filename = sv_cstr(&ctx->driver->arena, lexeme);
        pp_lexer_filename(lexer, filename);

        if (!pp_parser_expand(ctx, &token))
            return;

        if (!pp_token_is(&token, PP_EOL)) {
            report_error(ctx->report, token.Loc, "extra tokens at end of #line directive");
            pp_parser_skip(ctx, &token);
            return;
        }
    }
}

void pp_parser_error(struct pp_parser *ctx, struct pp_token *directive)
{
    struct sv message = sv("");
    while (true) {
        struct pp_token token;
        if (!pp_parser_lex(ctx, &token) || pp_token_is(&token, PP_EOL))
            break;

        message = sv_strcat(&ctx->arena, message, token.lexeme);
        message = sv_strcat(&ctx->arena, message, sv(" "));
    }

    report_error(ctx->report, directive->Loc, "%S", message);
}

void pp_parser_warning(struct pp_parser *ctx, struct pp_token *directive)
{
    struct sv message = sv("");
    while (true) {
        struct pp_token token;
        if (!pp_parser_lex(ctx, &token) || pp_token_is(&token, PP_EOL))
            break;

        message = sv_strcat(&ctx->arena, message, token.lexeme);
        message = sv_strcat(&ctx->arena, message, sv(" "));
    }

    report_warning(ctx->report, directive->Loc, "%S", message);
}

static bool pp_parser_pack_alignment(struct pp_token *token, size_t *alignment)
{
    struct sv suffix;
    struct mps value = str_to_mps(token->lexeme, &suffix, 0);

    if (!sv_empty(suffix) || mps_sign(value) < 0 || mps_gt_imm_u(value, 16))
        return false;

    u64 number = mps_to_u64(value);
    if (!is_power_of_2(number))
        return false;

    *alignment = number;
    return true;
}

static void pp_parser_pragma_pack_end(struct pp_parser *ctx, struct pp_token *token)
{
    if (pp_parser_expand(ctx, token) && !pp_token_is(token, PP_EOL)) {
        report_warning(ctx->report, token->Loc, "extra tokens at end of '#pragma pack' - ignored");
        pp_parser_skip(ctx, token);
    }
}

static void pp_parser_pragma_pack_set(struct pp_parser *ctx, struct pp_token *token)
{
    if (pp_token_is(token, PP_R_PAREN)) {
        pp_parser_set_alignment(ctx, 0);
        pp_parser_pragma_pack_end(ctx, token);
        return;
    }

    struct pp_token number = *token;
    if (!pp_parser_expand(ctx, token) || !pp_token_is(token, PP_R_PAREN)) {
        report_warning(ctx->report, token->Loc, "missing ')' after '#pragma pack' - ignoring");
        pp_parser_skip(ctx, token);
        return;
    }

    size_t alignment;
    if (!pp_parser_pack_alignment(&number, &alignment)) {
        report_warning(ctx->report, number.Loc, "expected #pragma pack parameter to be '1', '2', '4', '8', or '16'");
        pp_parser_skip(ctx, token);
        return;
    }

    pp_parser_set_alignment(ctx, alignment);
    pp_parser_pragma_pack_end(ctx, token);
}

static void pp_parser_pragma_pack_show(struct pp_parser *ctx)
{
    struct pp_token token;
    if (!pp_parser_expand(ctx, &token) || !pp_token_is(&token, PP_R_PAREN)) {
        report_warning(ctx->report, token.Loc, "missing ')' after '#pragma pack' - ignoring");
        pp_parser_skip(ctx, &token);
        return;
    }

    size_t alignment = pp_parser_alignment(ctx);
    report_warning(ctx->report, token.Loc, "value of #pragma pack(show) == %zu", alignment ? alignment : 8);
    pp_parser_pragma_pack_end(ctx, &token);
}

static void pp_parser_pragma_pack_push(struct pp_parser *ctx, struct SrcLoc Loc)
{
    struct pp_token token;
    if (!pp_parser_expand(ctx, &token) || !(pp_token_is(&token, PP_COMMA) || pp_token_is(&token, PP_R_PAREN))) {
        report_warning(ctx->report, token.Loc, "missing ')' after '#pragma pack' - ignoring");
        pp_parser_skip(ctx, &token);
        return;
    }

    size_t alignment = pp_parser_alignment(ctx);
    if (pp_token_is(&token, PP_R_PAREN)) {
        pp_parser_push_alignment(ctx, Loc, sv(""), alignment);
        pp_parser_pragma_pack_end(ctx, &token);
        return;
    }

    if (!pp_parser_expand(ctx, &token) || !(pp_token_is(&token, PP_IDENT) || pp_token_is(&token, PP_NUMBER))) {
        report_warning(ctx->report, token.Loc, "expected integer or identifier in '#pragma pack' - ignored");
        pp_parser_skip(ctx, &token);
        return;
    }

    struct sv name = sv("");
    if (pp_token_is(&token, PP_IDENT)) {
        name = token.lexeme;
        if (!pp_parser_expand(ctx, &token) || !(pp_token_is(&token, PP_COMMA) || pp_token_is(&token, PP_R_PAREN))) {
            report_warning(ctx->report, token.Loc, "missing ')' after '#pragma pack' - ignoring");
            pp_parser_skip(ctx, &token);
            return;
        }

        if (pp_token_is(&token, PP_R_PAREN)) {
            pp_parser_push_alignment(ctx, Loc, name, alignment);
            pp_parser_pragma_pack_end(ctx, &token);
            return;
        }

        if (!pp_parser_expand(ctx, &token) || !pp_token_is(&token, PP_NUMBER)) {
            report_warning(ctx->report, token.Loc, "expected integer or identifier in '#pragma pack' - ignored");
            pp_parser_skip(ctx, &token);
            return;
        }
    }

    struct pp_token number = token;
    if (!pp_parser_expand(ctx, &token) || !pp_token_is(&token, PP_R_PAREN)) {
        report_warning(ctx->report, token.Loc, "missing ')' after '#pragma pack' - ignoring");
        pp_parser_skip(ctx, &token);
        return;
    }

    if (!pp_parser_pack_alignment(&number, &alignment)) {
        report_warning(ctx->report, number.Loc, "expected #pragma pack parameter to be '1', '2', '4', '8', or '16'");
        pp_parser_skip(ctx, &token);
        return;
    }

    pp_parser_push_alignment(ctx, Loc, name, alignment);
    pp_parser_pragma_pack_end(ctx, &token);
}

static void pp_parser_pragma_pack_pop(struct pp_parser *ctx)
{
    struct pp_token token;
    if (!pp_parser_expand(ctx, &token) || !(pp_token_is(&token, PP_COMMA) || pp_token_is(&token, PP_R_PAREN))) {
        report_warning(ctx->report, token.Loc, "missing ')' after '#pragma pack' - ignoring");
        pp_parser_skip(ctx, &token);
        return;
    }

    if (pp_token_is(&token, PP_R_PAREN)) {
        pp_parser_pop_alignment(ctx, token.Loc, sv(""));
        pp_parser_pragma_pack_end(ctx, &token);
        return;
    }

    if (!pp_parser_expand(ctx, &token) || !(pp_token_is(&token, PP_IDENT) || pp_token_is(&token, PP_NUMBER))) {
        report_warning(ctx->report, token.Loc, "expected integer or identifier in '#pragma pack' - ignored");
        pp_parser_skip(ctx, &token);
        return;
    }

    struct sv name = sv("");
    if (pp_token_is(&token, PP_IDENT)) {
        name = token.lexeme;
        if (!pp_parser_expand(ctx, &token) || !(pp_token_is(&token, PP_COMMA) || pp_token_is(&token, PP_R_PAREN))) {
            report_warning(ctx->report, token.Loc, "missing ')' after '#pragma pack' - ignoring");
            pp_parser_skip(ctx, &token);
            return;
        }

        if (pp_token_is(&token, PP_R_PAREN)) {
            pp_parser_pop_alignment(ctx, token.Loc, name);
            pp_parser_pragma_pack_end(ctx, &token);
            return;
        }

        if (!pp_parser_expand(ctx, &token) || !pp_token_is(&token, PP_NUMBER)) {
            report_warning(ctx->report, token.Loc, "expected integer or identifier in '#pragma pack' - ignored");
            pp_parser_skip(ctx, &token);
            return;
        }
    }

    struct pp_token number = token;
    if (!pp_parser_expand(ctx, &token) || !pp_token_is(&token, PP_R_PAREN)) {
        report_warning(ctx->report, token.Loc, "missing ')' after '#pragma pack' - ignoring");
        pp_parser_skip(ctx, &token);
        return;
    }

    size_t alignment;
    if (!pp_parser_pack_alignment(&number, &alignment)) {
        report_warning(ctx->report, number.Loc, "expected #pragma pack parameter to be '1', '2', '4', '8', or '16'");
        pp_parser_skip(ctx, &token);
        return;
    }

    if (!sv_empty(name))
        report_warning(ctx->report, token.Loc, "specifying both a name and alignment to 'pop' is undefined");

    pp_parser_pop_alignment(ctx, token.Loc, name);
    pp_parser_set_alignment(ctx, alignment);
    pp_parser_pragma_pack_end(ctx, &token);
}

static void pp_parser_pragma_pack(struct pp_parser *ctx, struct pp_token *directive)
{
    struct pp_token token;
    if (!pp_parser_expand(ctx, &token) || !pp_token_is(&token, PP_L_PAREN)) {
        report_warning(ctx->report, token.Loc, "missing '(' after '#pragma pack' - ignoring");
        pp_parser_skip(ctx, &token);
        return;
    }

    if (!pp_parser_expand(ctx, &token)) {
        report_warning(ctx->report, token.Loc, "missing ')' after '#pragma pack' - ignoring");
        return;
    }

    if (pp_token_is(&token, PP_R_PAREN) || pp_token_is(&token, PP_NUMBER)) {
        pp_parser_pragma_pack_set(ctx, &token);
        return;
    }

    if (!pp_token_is(&token, PP_IDENT)) {
        report_warning(ctx->report, token.Loc, "missing ')' after '#pragma pack' - ignoring");
        pp_parser_skip(ctx, &token);
        return;
    }

    if (!sv_strcmp(token.lexeme, sv("show"))) {
        pp_parser_pragma_pack_show(ctx);
        return;
    }

    if (!sv_strcmp(token.lexeme, sv("push"))) {
        pp_parser_pragma_pack_push(ctx, directive->Loc);
        return;
    }

    if (!sv_strcmp(token.lexeme, sv("pop"))) {
        pp_parser_pragma_pack_pop(ctx);
        return;
    }

    report_warning(ctx->report, token.Loc, "unknown action for '#pragma pack' - ignored");
    pp_parser_skip(ctx, &token);
}

void pp_parser_pragma(struct pp_parser *ctx, struct pp_token *directive)
{
    struct pp_token token;
    if (!pp_parser_lex(ctx, &token))
        return;

    if (pp_token_is(&token, PP_IDENT) && !sv_strcmp(token.lexeme, sv("pack"))) {
        pp_parser_pragma_pack(ctx, &token);
        return;
    }

    pp_parser_skip(ctx, &token);
}

void pp_parser_directive(struct pp_parser *ctx)
{
    struct pp_token token;
    if (!pp_parser_lex(ctx, &token))
        return;

    if (ctx->in_macro_argument) {
        switch (token.kind) {
        case PP_EMBED:
        case PP_INCLUDE_NEXT:
        case PP_INCLUDE:
        case PP_PRAGMA:
            report_error(ctx->report, token.Loc, "embedding a #%S directive within macro arguments is not supported",
                         token.lexeme);
            pp_parser_skip(ctx, &token);
            return;

        default:
            report_warning(ctx->report, token.Loc,
                           "embedding a directive within macro arguments has undefined behavior");
            break;
        }
    }

    if (pp_token_is(&token, PP_EOL))
        return;

    bool has_tokens = pp_parser_read_tokens(ctx);
    switch (token.kind) {
    case PP_IF:
        pp_parser_if(ctx, &token);
        break;

    case PP_IFDEF:
        pp_parser_ifdef(ctx, &token);
        break;

    case PP_IFNDEF:
        pp_parser_ifndef(ctx, &token, has_tokens);
        break;

    case PP_ELIF:
        pp_parser_elif(ctx, &token);
        break;

    case PP_ELSE:
        pp_parser_else(ctx, &token);
        break;

    case PP_ELIFDEF:
        pp_parser_elifdef(ctx, &token);
        break;

    case PP_ELIFNDEF:
        pp_parser_elifndef(ctx, &token);
        break;

    case PP_ENDIF:
        pp_parser_endif(ctx, &token);
        break;

    case PP_INCLUDE:
        pp_parser_include(ctx, &token, false);
        break;

    case PP_INCLUDE_NEXT:
        pp_parser_include(ctx, &token, true);
        break;

    case PP_EMBED:
        pp_parser_embed(ctx, &token);
        break;

    case PP_DEFINE:
        pp_parser_define(ctx, &token);
        break;

    case PP_UNDEF:
        pp_parser_undef(ctx, &token);
        break;

    case PP_LINE:
        pp_parser_line(ctx, &token);
        break;

    case PP_ERROR:
        pp_parser_error(ctx, &token);
        break;

    case PP_WARNING:
        pp_parser_warning(ctx, &token);
        break;

    case PP_PRAGMA:
        pp_parser_pragma(ctx, &token);
        break;

    default:
        report_error(ctx->report, token.Loc, "invalid preprocessing directive");
        pp_parser_skip(ctx, &token);
        break;
    }
}
