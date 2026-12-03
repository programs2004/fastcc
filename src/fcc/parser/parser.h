#ifndef PARSER_H
#define PARSER_H

#include "ast_stmt.h"
#include "lexer.h"

#include "linux/hashtable.h"

enum Namespace {
    NS_TAG,
    NS_IDENT,
    NS_LABEL_RESOLVED,
    NS_LABEL_UNRESOLVED,
};

struct Scope {
    struct rb_root tag;
    struct rb_root ident;
    struct VarDecl *nrvo;
    struct list_head nrvos;
    struct JumpContext jump;
    struct SwitchContext *swctx;
    struct Scope *prev;
};

struct FunctionScope {
    struct Scope *scope;
    DECLARE_HASHTABLE(resolved, 8);
    struct list_head unresolved;
    struct FunctionDecl *fn_decl;
};

void InitFunctionScope(struct FunctionScope *ctx, struct FunctionDecl *fn_decl);

enum StopFlags {
    StopAtSemi = 1 << 0,
    StopAtComma = 1 << 1,
    StopAtParen = 1 << 2,
    StopAtBrace = 1 << 3,
    StopAtBracket = 1 << 4,
    ConsumeAtSemi = 1 << 5,
    ConsumeAtComma = 1 << 6,
    ConsumeAtParen = 1 << 7,
    ConsumeAtBrace = 1 << 8,
    ConsumeAtBracket = 1 << 9,
};

struct parser {
    struct arena arena;
    struct lexer *lexer;
    struct report *report;
    struct ASTContext *ast;
    struct FunctionScope fn_scope;
};

void parser_init(struct parser *ctx, struct report *report, struct lexer *lexer, struct ASTContext *ast);

void parser_declare_file_builtins(struct parser *ctx, struct QualType *File);

void parser_pop(struct parser *ctx);

void parser_push(struct parser *ctx);

void parser_update_nrvo(struct parser *ctx, struct VarDecl *decl);

struct Decl *parser_get(struct parser *ctx, const char *symbol, enum Namespace namespace);

bool parser_put(struct parser *ctx, const char *symbol, struct Decl *decl, enum Namespace namespace);

void parser_skip(struct parser *ctx, enum StopFlags flags);

struct TranslationUnitDecl *parse_translation_unit(struct parser *ctx);

#endif
