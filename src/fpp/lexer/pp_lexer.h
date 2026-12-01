#ifndef PP_LEXER_H
#define PP_LEXER_H

#include "pp_token.h"

struct driver;

struct pp_lexer {
    union {
        struct pp_stream;
        struct pp_stream stream;
    };

    bool space;
    bool newline;

    struct SrcLoc Loc;
    const char *source;
    struct driver *driver;
};

void pp_lexer_init(struct pp_lexer *ctx, struct driver *driver, struct source *source);

bool pp_lexer_next(struct pp_lexer *ctx, struct pp_token *token);

void pp_lexer_skip(struct pp_lexer *ctx);

void pp_lexer_lineno(struct pp_lexer *ctx, int lineno);

void pp_lexer_filename(struct pp_lexer *ctx, const char *filename);

struct pp_embed_params {
    bool has_limit;
    bool has_prefix;
    bool has_suffix;
    bool has_if_empty;
    size_t num_limits;
    struct list_head prefix_tokens;
    struct list_head suffix_tokens;
    struct list_head if_empty_tokens;
};

void pp_embed_params_init(struct pp_embed_params *new);

struct pp_embed {
    union {
        struct pp_stream;
        struct pp_stream stream;
    };

    bool is_comma;
    bool is_first;
    struct SrcLoc Loc;

    size_t num_bytes;
    size_t read_bytes;
    const unsigned char *source;

    struct arena arena;
    struct driver *driver;
    struct report *report;
    struct pp_embed_params *params;

    struct pp_buffer empty;
    struct pp_buffer prefix;
    struct pp_buffer suffix;
};

void pp_embed_init(struct pp_embed *ctx, struct driver *driver, struct source *source, struct pp_embed_params *params);

bool pp_embed_next(struct pp_embed *ctx, struct pp_token *token);

#endif
