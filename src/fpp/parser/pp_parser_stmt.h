#ifndef PP_PARSER_STMT_H
#define PP_PARSER_STMT_H

#include "pp_parser.h"

void pp_parser_directive(struct pp_parser *ctx);

void pp_parser_if(struct pp_parser *ctx, struct pp_token *directive);

void pp_parser_ifdef(struct pp_parser *ctx, struct pp_token *directive);

void pp_parser_ifndef(struct pp_parser *ctx, struct pp_token *directive);

void pp_parser_elif(struct pp_parser *ctx, struct pp_token *directive);

void pp_parser_elifdef(struct pp_parser *ctx, struct pp_token *directive);

void pp_parser_elifndef(struct pp_parser *ctx, struct pp_token *directive);

void pp_parser_else(struct pp_parser *ctx, struct pp_token *directive);

void pp_parser_endif(struct pp_parser *ctx, struct pp_token *directive);

void pp_parser_include(struct pp_parser *ctx, struct pp_token *directive, bool include_next);

void pp_parser_embed(struct pp_parser *ctx, struct pp_token *directive);

void pp_parser_define(struct pp_parser *ctx, struct pp_token *directive);

void pp_parser_undef(struct pp_parser *ctx, struct pp_token *directive);

void pp_parser_line(struct pp_parser *ctx, struct pp_token *directive);

void pp_parser_error(struct pp_parser *ctx, struct pp_token *directive);

void pp_parser_warning(struct pp_parser *ctx, struct pp_token *directive);

void pp_parser_null(struct pp_parser *ctx, struct pp_token *directive);

void pp_parser_pragma(struct pp_parser *ctx, struct pp_token *directive);

bool pp_parser_header(struct pp_parser *ctx, struct pp_token *token, struct sv *header, bool *is_system);

bool pp_parser_balanced(struct pp_parser *ctx, struct pp_token *token, struct list_head *tokens);

bool pp_parser_limit(struct pp_parser *ctx, struct pp_token *token, struct pp_embed_params *params);

bool pp_parser_prefix(struct pp_parser *ctx, struct pp_token *token, struct pp_embed_params *params);

bool pp_parser_suffix(struct pp_parser *ctx, struct pp_token *token, struct pp_embed_params *params);

bool pp_parser_if_empty(struct pp_parser *ctx, struct pp_token *token, struct pp_embed_params *params);

bool pp_parser_embed_params(struct pp_parser *ctx, struct pp_token *token, struct pp_embed_params *params);

#endif
