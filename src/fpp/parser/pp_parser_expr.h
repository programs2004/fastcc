#ifndef PP_PARSER_EXPR_H
#define PP_PARSER_EXPR_H

#include "mps.h"
#include "pp_parser.h"

enum IntegerSuffix {
    IS_None = 0,
    IS_U = 1 << 0,
    IS_L = 1 << 1,
    IS_LL = 1 << 2,
    IS_WB = 1 << 3,
    IS_UL = IS_U | IS_L,
    IS_ULL = IS_U | IS_LL,
    IS_UWB = IS_U | IS_WB,
};

bool parse_integer_suffix(struct sv string, enum IntegerSuffix *kind);

struct mps pp_parser_expr(struct pp_parser *ctx, struct pp_token *token);

#endif
