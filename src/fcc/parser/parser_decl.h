#ifndef PARSER_DECL_H
#define PARSER_DECL_H

#include "parser_type.h"

static inline bool decl_invalid(struct Decl *decl)
{
    return !decl;
}

struct Decl *decl_from_declarator(struct parser *ctx, struct declarator *decl);

struct Decl *parse_static_assert_decl(struct parser *ctx);

struct DeclGroup *parse_decl_impl(struct parser *ctx, struct list_head *attrs);

struct DeclGroup *parse_decl(struct parser *ctx);

void parse_declarator(struct parser *ctx, struct declarator *decl);

void parse_init_declarator(struct parser *ctx, struct VarDecl *decl);

bool parse_member_declarators(struct parser *ctx, struct declspec *spec, struct list_head *decls);

void parse_member_decls(struct parser *ctx, struct list_head *decls, bool is_union);

void parse_direct_declarator(struct parser *ctx, struct declarator *decl);

void parse_direct_declarator_tail(struct parser *ctx, struct declarator *decl);

#endif
