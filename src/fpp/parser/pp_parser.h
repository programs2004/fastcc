#ifndef PP_PARSER_H
#define PP_PARSER_H

#include "driver.h"
#include "pp_lexer.h"

#include "linux/hashtable.h"

#include <stdio.h>

enum macro_kind {
    MACRO_BUILTIN,
    MACRO_FUNCTION,
    MACRO_OBJECT,
};

struct macro {
    enum macro_kind kind;
    bool usable;
    bool is_builtin;
    struct sv name;
    struct hlist_node node;
    struct list_head tokens;
};

void macro_init(struct macro *ctx, struct sv name);

bool macro_equals(struct macro *a, struct macro *b);

struct fn_macro {
    union {
        struct macro;
        struct macro macro;
    };

    struct sv va_args;
    struct list_head params;
};

void fn_macro_init(struct fn_macro *ctx, struct sv name);

bool fn_macro_exist(struct fn_macro *fn, struct sv name);

struct macro_arg {
    bool is_expanded;
    struct sv name;
    struct list_head node;
    struct list_head expanded;
    struct list_head unexpand;
};

struct macro_arg *macro_arg_new(struct arena *arena, struct sv name);

struct macro_arg *macro_args_get(struct list_head *args, struct sv name);

struct pp_macro {
    union {
        struct pp_stream;
        struct pp_stream stream;
    };

    struct macro *m;
    struct arena *arena;
    struct driver *driver;
    struct report *report;
    struct pp_buffer buffer;
};

struct pp_macro *pp_macro_new(struct arena *arena, struct driver *driver, struct macro *macro,
                              struct list_head *expanded);

bool pp_macro_next(struct pp_macro *ctx, struct pp_token *token);

struct pp_parser {
    struct arena arena;
    struct report *report;
    struct driver *driver;

    bool in_macro_argument;
    struct pp_lexer *lexer;
    struct pp_stream *stream;
    struct source_map *source_map;

    size_t alignment;
    struct pp_cond_frame *cond;
    struct pp_pack_frame *pack;

    int counter;
    int include_level;
    struct pp_include_frame *include_stack;

    struct sv date;
    struct sv time;
    const char *base_file;
    DECLARE_HASHTABLE(macros, 14);
};

struct macro *macro_put(struct pp_parser *ctx, struct macro *m);

struct macro *macro_get(struct pp_parser *ctx, struct sv name);

int sv_strtoc(struct sv s);

struct sv sv_string_literal(struct sv s);

void pp_parser_init(struct pp_parser *ctx, struct driver *driver, struct pp_lexer *lexer);

void pp_parser_discard(struct pp_parser *ctx);

void pp_parser_preprocess(struct pp_parser *ctx, FILE *output);

size_t pp_parser_alignment(struct pp_parser *ctx);

void pp_parser_set_alignment(struct pp_parser *ctx, size_t alignment);

bool pp_parser_lex(struct pp_parser *ctx, struct pp_token *token);

bool pp_parser_next(struct pp_parser *ctx, struct pp_token *token);

void pp_parser_skip(struct pp_parser *ctx, struct pp_token *token);

bool pp_parser_expand(struct pp_parser *ctx, struct pp_token *token);

bool pp_parser_expand_token(struct pp_parser *ctx, struct pp_token *token);

void pp_parser_unwind(struct pp_parser *ctx, struct pp_token *token);

void pp_parser_push_stream(struct pp_parser *ctx, struct pp_stream *new);

struct pp_include_frame {
    bool has_tokens;
    struct sv guard;
    struct source *source;
    struct pp_lexer *lexer;
    struct include_path *dir;
    struct pp_cond_frame *cond;
    struct pp_include_frame *prev;
};

bool pp_parser_read_tokens(struct pp_parser *ctx);

struct include_path *pp_parser_include_next_start(struct pp_parser *ctx, struct SrcLoc Loc);

void pp_parser_push_include_stream(struct pp_parser *ctx, struct pp_lexer *new, struct include_path *dir,
                                   struct source *source);

struct pp_cond_frame {
    bool cond_taken;
    bool elif_exist;
    bool else_exist;
    struct SrcLoc Loc;
    struct pp_cond_frame *prev;
};

void pp_parser_pop_conditional(struct pp_parser *ctx);

struct pp_cond_frame *pp_parser_push_conditional(struct pp_parser *ctx, struct SrcLoc Loc);

struct pp_pack_frame {
    struct sv name;
    size_t alignment;
    struct SrcLoc Loc;
    struct pp_pack_frame *prev;
};

void pp_parser_push_alignment(struct pp_parser *ctx, struct SrcLoc Loc, struct sv name, size_t alignment);

void pp_parser_pop_alignment(struct pp_parser *ctx, struct SrcLoc Loc, struct sv name);

#endif
