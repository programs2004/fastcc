#include "pp_parser_expr.h"
#include "pp_parser_stmt.h"

#define INTMAX_WIDTH 64

static struct mps pp_parser_conditional(struct pp_parser *ctx, struct pp_token *token, bool eval);

static struct mps pp_parser_logical_or(struct pp_parser *ctx, struct pp_token *token, bool eval);

static struct mps pp_parser_logical_and(struct pp_parser *ctx, struct pp_token *token, bool eval);

static struct mps pp_parser_bitwise_or(struct pp_parser *ctx, struct pp_token *token, bool eval);

static struct mps pp_parser_bitwise_xor(struct pp_parser *ctx, struct pp_token *token, bool eval);

static struct mps pp_parser_bitwise_and(struct pp_parser *ctx, struct pp_token *token, bool eval);

static struct mps pp_parser_equality(struct pp_parser *ctx, struct pp_token *token, bool eval);

static struct mps pp_parser_relational(struct pp_parser *ctx, struct pp_token *token, bool eval);

static struct mps pp_parser_shift(struct pp_parser *ctx, struct pp_token *token, bool eval);

static struct mps pp_parser_additive(struct pp_parser *ctx, struct pp_token *token, bool eval);

static struct mps pp_parser_multiplicative(struct pp_parser *ctx, struct pp_token *token, bool eval);

static struct mps pp_parser_unary(struct pp_parser *ctx, struct pp_token *token, bool eval);

static inline struct mps pp_mps_new(u64 value)
{
    struct mpi bits = mpi_new(0, value, INTMAX_WIDTH);
    return mps_new(bits, true);
}

static inline void pp_mps_promote(struct mps *a, struct mps *b)
{
    bool sign = a->sign && b->sign;
    *a = mps_signed(*a, sign);
    *b = mps_signed(*b, sign);
    *a = mps_resize(*a, INTMAX_WIDTH);
    *b = mps_resize(*b, INTMAX_WIDTH);
}

bool parse_integer_suffix(struct sv string, enum IntegerSuffix *kind)
{
    const char *end = &string.data[string.size];

    for (const char *p = string.data; p != end; p++) {
        switch (*p) {
        case 'u':
        case 'U':
            if (*kind & IS_U)
                return false;

            *kind |= IS_U;
            break;

        case 'l':
        case 'L':
            if (*kind & IS_LL)
                return false;

            if (*kind & IS_L) {
                *kind ^= IS_L | IS_LL;
            } else {
                *kind |= IS_L;
            }
            break;

        case 'w':
        case 'W':
            p++;

            if (*kind & IS_WB)
                return false;

            if (p == end || (*p != 'b' && *p != 'B'))
                return false;

            *kind |= IS_WB;
            break;

        default:
            return false;
        }
    }

    return true;
}

struct mps pp_parser_expr(struct pp_parser *ctx, struct pp_token *token)
{
    return pp_parser_conditional(ctx, token, true);
}

static struct mps __pp_parser_expr(struct pp_parser *ctx, struct pp_token *token, bool eval)
{
    struct mps lhs = pp_parser_conditional(ctx, token, eval);
    while (pp_token_is(token, PP_COMMA)) {
        struct SrcLoc Loc = token->Loc;
        lhs = pp_parser_conditional(ctx, token, eval);

        if (eval)
            report_warning(ctx->report, Loc, "comma operator in operand of #if");
    }

    return lhs;
}

static struct mps pp_parser_conditional(struct pp_parser *ctx, struct pp_token *token, bool eval)
{
    struct mps cond = pp_parser_logical_or(ctx, token, eval);
    if (!pp_token_is(token, PP_QUESTION))
        return cond;

    bool is_true = mps_sign(cond) != 0;
    struct mps true_expr = __pp_parser_expr(ctx, token, eval && is_true);

    if (!pp_token_is(token, PP_COLON)) {
        report_error(ctx->report, token->Loc, "expected ':'");
        return pp_mps_new(0);
    }

    struct mps false_expr = pp_parser_conditional(ctx, token, eval && !is_true);
    pp_mps_promote(&true_expr, &false_expr);

    return is_true ? true_expr : false_expr;
}

static struct mps pp_parser_logical_or(struct pp_parser *ctx, struct pp_token *token, bool eval)
{
    struct mps lhs = pp_parser_logical_and(ctx, token, eval);
    while (pp_token_is(token, PP_PIPE_PIPE)) {
        struct mps rhs = pp_parser_logical_and(ctx, token, eval && (mps_sign(lhs) == 0));
        lhs = pp_mps_new(mps_sign(lhs) != 0 || mps_sign(rhs) != 0);
    }
    return lhs;
}

static struct mps pp_parser_logical_and(struct pp_parser *ctx, struct pp_token *token, bool eval)
{
    struct mps lhs = pp_parser_bitwise_or(ctx, token, eval);
    while (pp_token_is(token, PP_AMP_AMP)) {
        struct mps rhs = pp_parser_bitwise_or(ctx, token, eval && (mps_sign(lhs) != 0));
        lhs = pp_mps_new(mps_sign(lhs) != 0 && mps_sign(rhs) != 0);
    }
    return lhs;
}

static struct mps pp_parser_bitwise_or(struct pp_parser *ctx, struct pp_token *token, bool eval)
{
    struct mps lhs = pp_parser_bitwise_xor(ctx, token, eval);
    while (pp_token_is(token, PP_PIPE)) {
        struct mps rhs = pp_parser_bitwise_xor(ctx, token, eval);
        pp_mps_promote(&lhs, &rhs);
        lhs = mps_or(lhs, rhs);
    }
    return lhs;
}

static struct mps pp_parser_bitwise_xor(struct pp_parser *ctx, struct pp_token *token, bool eval)
{
    struct mps lhs = pp_parser_bitwise_and(ctx, token, eval);
    while (pp_token_is(token, PP_CARET)) {
        struct mps rhs = pp_parser_bitwise_and(ctx, token, eval);
        pp_mps_promote(&lhs, &rhs);
        lhs = mps_xor(lhs, rhs);
    }
    return lhs;
}

static struct mps pp_parser_bitwise_and(struct pp_parser *ctx, struct pp_token *token, bool eval)
{
    struct mps lhs = pp_parser_equality(ctx, token, eval);
    while (pp_token_is(token, PP_AMP)) {
        struct mps rhs = pp_parser_equality(ctx, token, eval);
        pp_mps_promote(&lhs, &rhs);
        lhs = mps_and(lhs, rhs);
    }
    return lhs;
}

static struct mps pp_parser_equality(struct pp_parser *ctx, struct pp_token *token, bool eval)
{
    struct mps lhs = pp_parser_relational(ctx, token, eval);
    while (true) {
        if (pp_token_is(token, PP_EQUAL_EQUAL)) {
            struct mps rhs = pp_parser_relational(ctx, token, eval);
            pp_mps_promote(&lhs, &rhs);
            lhs = pp_mps_new(mps_eq(lhs, rhs));
        } else if (pp_token_is(token, PP_EXCL_EQUAL)) {
            struct mps rhs = pp_parser_relational(ctx, token, eval);
            pp_mps_promote(&lhs, &rhs);
            lhs = pp_mps_new(mps_ne(lhs, rhs));
        } else {
            return lhs;
        }
    }
}

static struct mps pp_parser_relational(struct pp_parser *ctx, struct pp_token *token, bool eval)
{
    struct mps lhs = pp_parser_shift(ctx, token, eval);
    while (true) {
        if (pp_token_is(token, PP_LESS)) {
            struct mps rhs = pp_parser_shift(ctx, token, eval);
            pp_mps_promote(&lhs, &rhs);
            lhs = pp_mps_new(mps_lt(lhs, rhs));
        } else if (pp_token_is(token, PP_GREATER)) {
            struct mps rhs = pp_parser_shift(ctx, token, eval);
            pp_mps_promote(&lhs, &rhs);
            lhs = pp_mps_new(mps_gt(lhs, rhs));
        } else if (pp_token_is(token, PP_LESS_EQUAL)) {
            struct mps rhs = pp_parser_shift(ctx, token, eval);
            pp_mps_promote(&lhs, &rhs);
            lhs = pp_mps_new(mps_le(lhs, rhs));
        } else if (pp_token_is(token, PP_GREATER_EQUAL)) {
            struct mps rhs = pp_parser_shift(ctx, token, eval);
            pp_mps_promote(&lhs, &rhs);
            lhs = pp_mps_new(mps_ge(lhs, rhs));
        } else {
            return lhs;
        }
    }
}

static struct mps pp_parser_shift(struct pp_parser *ctx, struct pp_token *token, bool eval)
{
    struct mps lhs = pp_parser_additive(ctx, token, eval);
    while (true) {
        if (pp_token_is(token, PP_LESS_LESS)) {
            struct mps rhs = pp_parser_additive(ctx, token, eval);
            lhs = mps_shl(lhs, rhs);
        } else if (pp_token_is(token, PP_GREATER_GREATER)) {
            struct mps rhs = pp_parser_additive(ctx, token, eval);
            lhs = mps_shr(lhs, rhs);
        } else {
            return lhs;
        }
    }
}

static struct mps pp_parser_additive(struct pp_parser *ctx, struct pp_token *token, bool eval)
{
    struct mps lhs = pp_parser_multiplicative(ctx, token, eval);
    while (true) {
        if (pp_token_is(token, PP_PLUS)) {
            struct mps rhs = pp_parser_multiplicative(ctx, token, eval);
            pp_mps_promote(&lhs, &rhs);
            lhs = mps_add(lhs, rhs);
        } else if (pp_token_is(token, PP_MINUS)) {
            struct mps rhs = pp_parser_multiplicative(ctx, token, eval);
            pp_mps_promote(&lhs, &rhs);
            lhs = mps_sub(lhs, rhs);
        } else {
            return lhs;
        }
    }
}

static struct mps pp_parser_multiplicative(struct pp_parser *ctx, struct pp_token *token, bool eval)
{
    struct mps lhs = pp_parser_unary(ctx, token, eval);
    while (true) {
        struct SrcLoc Loc = token->Loc;
        if (pp_token_is(token, PP_STAR)) {
            struct mps rhs = pp_parser_unary(ctx, token, eval);
            pp_mps_promote(&lhs, &rhs);
            lhs = mps_mul(lhs, rhs);
        } else if (pp_token_is(token, PP_SLASH)) {
            struct mps rhs = pp_parser_unary(ctx, token, eval);
            if (!eval)
                continue;

            if (!mps_sign(rhs)) {
                report_error(ctx->report, Loc, "division by zero in preprocessor expression");
                continue;
            }

            pp_mps_promote(&lhs, &rhs);
            lhs = mps_div(lhs, rhs);
        } else if (pp_token_is(token, PP_PERCENT)) {
            struct mps rhs = pp_parser_unary(ctx, token, eval);
            if (!eval)
                continue;

            if (!mps_sign(rhs)) {
                report_error(ctx->report, Loc, "division by zero in preprocessor expression");
                continue;
            }

            pp_mps_promote(&lhs, &rhs);
            lhs = mps_rem(lhs, rhs);
        } else {
            return lhs;
        }
    }
}

static inline bool pp_number_is_float(struct sv suffix)
{
    if (sv_empty(suffix))
        return false;

    char c = suffix.data[0];
    return c == '.' || c == 'e' || c == 'E' || c == 'p' || c == 'P';
}

static inline struct mps pp_parser_number(struct pp_parser *ctx, struct pp_token *token)
{
    struct sv suffix;
    struct mps value = svtomps(token->lexeme, &suffix, 0);

    if (pp_number_is_float(suffix)) {
        report_error(ctx->report, token->Loc, "floating point literal in preprocessor expression");
        return pp_mps_new(0);
    }

    enum IntegerSuffix kind = IS_None;
    if (!parse_integer_suffix(suffix, &kind)) {
        report_error(ctx->report, token->Loc, "invalid suffix '%S' on integer constant", suffix);
        return pp_mps_new(0);
    }

    bool is_unsigned = (kind & IS_U) || mps_to_i64(value) > INTMAX_MAX;
    value = mps_signed(value, !is_unsigned);
    return mps_resize(value, INTMAX_WIDTH);
}

static inline struct mps pp_parser_has_constexpr_builtin(struct sv name)
{
    if (!sv_strcmp(name, sv("__builtin_addcb")) || !sv_strcmp(name, sv("__builtin_addcs")) ||
        !sv_strcmp(name, sv("__builtin_addc")) || !sv_strcmp(name, sv("__builtin_addcl")) ||
        !sv_strcmp(name, sv("__builtin_addcll")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_assume")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_bitreverse8")) || !sv_strcmp(name, sv("__builtin_bitreverse16")) ||
        !sv_strcmp(name, sv("__builtin_bitreverse32")) || !sv_strcmp(name, sv("__builtin_bitreverse64")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_bswap16")) || !sv_strcmp(name, sv("__builtin_bswap32")) ||
        !sv_strcmp(name, sv("__builtin_bswap64")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_clrsb")) || !sv_strcmp(name, sv("__builtin_clrsbl")) ||
        !sv_strcmp(name, sv("__builtin_clrsbll")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_clzs")) || !sv_strcmp(name, sv("__builtin_clz")) ||
        !sv_strcmp(name, sv("__builtin_clzl")) || !sv_strcmp(name, sv("__builtin_clzll")) ||
        !sv_strcmp(name, sv("__builtin_clzg")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_ctzs")) || !sv_strcmp(name, sv("__builtin_ctz")) ||
        !sv_strcmp(name, sv("__builtin_ctzl")) || !sv_strcmp(name, sv("__builtin_ctzll")) ||
        !sv_strcmp(name, sv("__builtin_ctzg")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_fabsf")) || !sv_strcmp(name, sv("__builtin_fabs")) ||
        !sv_strcmp(name, sv("__builtin_fabsl")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_ffs")) || !sv_strcmp(name, sv("__builtin_ffsl")) ||
        !sv_strcmp(name, sv("__builtin_ffsll")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_fmaxf")) || !sv_strcmp(name, sv("__builtin_fmax")) ||
        !sv_strcmp(name, sv("__builtin_fmaxl")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_fminf")) || !sv_strcmp(name, sv("__builtin_fmin")) ||
        !sv_strcmp(name, sv("__builtin_fminl")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_huge_valf")) || !sv_strcmp(name, sv("__builtin_huge_val")) ||
        !sv_strcmp(name, sv("__builtin_huge_vall")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_inff")) || !sv_strcmp(name, sv("__builtin_inf")) ||
        !sv_strcmp(name, sv("__builtin_infl")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_memcpy")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_nanf")) || !sv_strcmp(name, sv("__builtin_nan")) ||
        !sv_strcmp(name, sv("__builtin_nanl")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_nansf")) || !sv_strcmp(name, sv("__builtin_nans")) ||
        !sv_strcmp(name, sv("__builtin_nansl")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_object_size")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_parity")) || !sv_strcmp(name, sv("__builtin_parityl")) ||
        !sv_strcmp(name, sv("__builtin_parityll")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_popcount")) || !sv_strcmp(name, sv("__builtin_popcountl")) ||
        !sv_strcmp(name, sv("__builtin_popcountll")) || !sv_strcmp(name, sv("__builtin_popcountg")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_rotateleft8")) || !sv_strcmp(name, sv("__builtin_rotateleft16")) ||
        !sv_strcmp(name, sv("__builtin_rotateleft32")) || !sv_strcmp(name, sv("__builtin_rotateleft64")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_rotateright8")) || !sv_strcmp(name, sv("__builtin_rotateright16")) ||
        !sv_strcmp(name, sv("__builtin_rotateright32")) || !sv_strcmp(name, sv("__builtin_rotateright64")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_sadd_overflow")) || !sv_strcmp(name, sv("__builtin_saddl_overflow")) ||
        !sv_strcmp(name, sv("__builtin_saddll_overflow")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_smul_overflow")) || !sv_strcmp(name, sv("__builtin_smull_overflow")) ||
        !sv_strcmp(name, sv("__builtin_smulll_overflow")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_ssub_overflow")) || !sv_strcmp(name, sv("__builtin_ssubl_overflow")) ||
        !sv_strcmp(name, sv("__builtin_ssubll_overflow")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_subcb")) || !sv_strcmp(name, sv("__builtin_subcs")) ||
        !sv_strcmp(name, sv("__builtin_subc")) || !sv_strcmp(name, sv("__builtin_subcl")) ||
        !sv_strcmp(name, sv("__builtin_subcll")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_uadd_overflow")) || !sv_strcmp(name, sv("__builtin_uaddl_overflow")) ||
        !sv_strcmp(name, sv("__builtin_uaddll_overflow")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_umul_overflow")) || !sv_strcmp(name, sv("__builtin_umull_overflow")) ||
        !sv_strcmp(name, sv("__builtin_umulll_overflow")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_usub_overflow")) || !sv_strcmp(name, sv("__builtin_usubl_overflow")) ||
        !sv_strcmp(name, sv("__builtin_usubll_overflow")))
        return pp_mps_new(1);

    return pp_mps_new(0);
}

static inline struct mps pp_parser_has_builtin(struct sv name)
{
    if (!sv_strcmp(name, sv("__atomic_load_n")) || !sv_strcmp(name, sv("__atomic_store_n")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin___memccpy_chk")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin___memcpy_chk")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin___memmove_chk")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin___memset_chk")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin___snprintf_chk")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin___sprintf_chk")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin___stpcpy_chk")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin___stpncpy_chk")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin___strcat_chk")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin___strcpy_chk")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin___strlcat_chk")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin___strlcpy_chk")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin___strncat_chk")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin___strncpy_chk")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin___vsnprintf_chk")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin___vsprintf_chk")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_acosf")) || !sv_strcmp(name, sv("__builtin_acos")) ||
        !sv_strcmp(name, sv("__builtin_acosl")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_acoshf")) || !sv_strcmp(name, sv("__builtin_acosh")) ||
        !sv_strcmp(name, sv("__builtin_acoshl")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_asinf")) || !sv_strcmp(name, sv("__builtin_asin")) ||
        !sv_strcmp(name, sv("__builtin_asinl")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_asinhf")) || !sv_strcmp(name, sv("__builtin_asinh")) ||
        !sv_strcmp(name, sv("__builtin_asinhl")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_atanf")) || !sv_strcmp(name, sv("__builtin_atan")) ||
        !sv_strcmp(name, sv("__builtin_atanl")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_atan2f")) || !sv_strcmp(name, sv("__builtin_atan2")) ||
        !sv_strcmp(name, sv("__builtin_atan2l")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_atanhf")) || !sv_strcmp(name, sv("__builtin_atanh")) ||
        !sv_strcmp(name, sv("__builtin_atanhl")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_c23_va_start")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_cosf")) || !sv_strcmp(name, sv("__builtin_cos")) ||
        !sv_strcmp(name, sv("__builtin_cosl")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_coshf")) || !sv_strcmp(name, sv("__builtin_cosh")) ||
        !sv_strcmp(name, sv("__builtin_coshl")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_ceil")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_floorf")) || !sv_strcmp(name, sv("__builtin_floor")) ||
        !sv_strcmp(name, sv("__builtin_floorl")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_memset")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_offsetof")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_sinf")) || !sv_strcmp(name, sv("__builtin_sin")) ||
        !sv_strcmp(name, sv("__builtin_sinl")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_sincosf")) || !sv_strcmp(name, sv("__builtin_sincos")) ||
        !sv_strcmp(name, sv("__builtin_sincosl")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_sincospif")) || !sv_strcmp(name, sv("__builtin_sincospi")) ||
        !sv_strcmp(name, sv("__builtin_sincospil")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_sinhf")) || !sv_strcmp(name, sv("__builtin_sinh")) ||
        !sv_strcmp(name, sv("__builtin_sinhl")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_tanf")) || !sv_strcmp(name, sv("__builtin_tan")) ||
        !sv_strcmp(name, sv("__builtin_tanl")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_tanhf")) || !sv_strcmp(name, sv("__builtin_tanh")) ||
        !sv_strcmp(name, sv("__builtin_tanhl")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_unreachable")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_va_arg")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_va_copy")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__builtin_va_end")))
        return pp_mps_new(1);

    if (!sv_strcmp(name, sv("__sync_synchronize")))
        return pp_mps_new(1);

    return pp_parser_has_constexpr_builtin(name);
}

static inline struct mps pp_parser_has_extension(struct sv name)
{
    if (!sv_strcmp(name, sv("c_atomic")))
        return pp_mps_new(1);

    return pp_mps_new(0);
}

static inline struct mps pp_parser_has_c_attribute(struct sv name)
{
    if (!sv_strcmp(name, sv("deprecated")) || !sv_strcmp(name, sv("__deprecated__")))
        return pp_mps_new(202311L);

    if (!sv_strcmp(name, sv("fallthrough")) || !sv_strcmp(name, sv("__fallthrough__")))
        return pp_mps_new(202311L);

    if (!sv_strcmp(name, sv("maybe_unused")) || !sv_strcmp(name, sv("__maybe_unused__")))
        return pp_mps_new(202311L);

    if (!sv_strcmp(name, sv("nodiscard")) || !sv_strcmp(name, sv("__nodiscard__")))
        return pp_mps_new(202311L);

    if (!sv_strcmp(name, sv("noreturn")) || !sv_strcmp(name, sv("__noreturn__")))
        return pp_mps_new(202311L);

    if (!sv_strcmp(name, sv("_Noreturn")) || !sv_strcmp(name, sv("___Noreturn__")))
        return pp_mps_new(202311L);

    if (!sv_strcmp(name, sv("reproducible")) || !sv_strcmp(name, sv("__reproducible__")))
        return pp_mps_new(202311L);

    if (!sv_strcmp(name, sv("unsequenced")) || !sv_strcmp(name, sv("__unsequenced__")))
        return pp_mps_new(202311L);

    return pp_mps_new(0);
}

static struct mps pp_parser_unary(struct pp_parser *ctx, struct pp_token *token, bool eval)
{
    pp_parser_expand(ctx, token);

    switch (token->kind) {
    case PP_PLUS:
        return pp_parser_unary(ctx, token, eval);

    case PP_MINUS:
        return mps_neg(pp_parser_unary(ctx, token, eval));

    case PP_EXCL:
        return pp_mps_new(!mps_sign(pp_parser_unary(ctx, token, eval)));

    case PP_TILDE:
        return mps_not(pp_parser_unary(ctx, token, eval));

    case PP_DEFINED: {
        if (!pp_parser_lex(ctx, token) || pp_token_is(token, PP_EOL)) {
            report_error(ctx->report, token->Loc, "macro name missing");
            pp_parser_skip(ctx, token);
            return pp_mps_new(0);
        }

        bool has_paren = false;
        if (pp_token_is(token, PP_L_PAREN)) {
            has_paren = true;
            if (!pp_parser_lex(ctx, token) || pp_token_is(token, PP_EOL)) {
                report_error(ctx->report, token->Loc, "macro name missing");
                pp_parser_skip(ctx, token);
                return pp_mps_new(0);
            }
        }

        if (!pp_token_is(token, PP_IDENT)) {
            report_error(ctx->report, token->Loc, "macro name must be an identifier");
            pp_parser_skip(ctx, token);
            return pp_mps_new(0);
        }

        bool result = macro_get(&ctx->macros, token->lexeme);
        if (has_paren && (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_R_PAREN))) {
            report_error(ctx->report, token->Loc, "missing ')' after 'defined'");
            pp_parser_skip(ctx, token);
            return pp_mps_new(0);
        }

        pp_parser_expand(ctx, token);
        return pp_mps_new(result);
    }

    case PP_HAS_INCLUDE:
    case PP_HAS_INCLUDE_NEXT: {
        bool is_include_next = pp_token_is(token, PP_HAS_INCLUDE_NEXT);
        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_L_PAREN)) {
            report_error(ctx->report, token->Loc, "missing '(' after '__has_include'");
            pp_parser_skip(ctx, token);
            return pp_mps_new(0);
        }

        bool is_system;
        struct sv filename;

        if (!pp_parser_header(ctx, token, &filename, &is_system)) {
            pp_parser_skip(ctx, token);
            return pp_mps_new(0);
        }

        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_R_PAREN)) {
            report_error(ctx->report, token->Loc, "missing ')' after '__has_include'");
            pp_parser_skip(ctx, token);
            return pp_mps_new(0);
        }

        if (sv_empty(filename)) {
            report_error(ctx->report, token->Loc, "empty filename");
            pp_parser_skip(ctx, token);
            return pp_mps_new(0);
        }

        pp_parser_expand(ctx, token);

        const char *found = source_map_fullpath(ctx->source_map, filename, token->Loc, is_system, is_include_next);
        return pp_mps_new(found != nullptr);
    }

    case PP_HAS_EMBED: {
        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_L_PAREN)) {
            report_error(ctx->report, token->Loc, "missing '(' after '__has_embed'");
            pp_parser_skip(ctx, token);
            return pp_mps_new(0);
        }

        bool is_system;
        struct sv filename;

        if (!pp_parser_header(ctx, token, &filename, &is_system)) {
            pp_parser_skip(ctx, token);
            return pp_mps_new(0);
        }

        struct pp_embed_params params;
        pp_embed_params_init(&params);

        if (!pp_parser_embed_params(ctx, token, &params))
            return pp_mps_new(0);

        if (!pp_token_is(token, PP_R_PAREN)) {
            report_error(ctx->report, token->Loc, "missing ')' after '__has_embed'");
            pp_parser_skip(ctx, token);
            return pp_mps_new(0);
        }

        if (sv_empty(filename)) {
            report_error(ctx->report, token->Loc, "empty filename");
            pp_parser_skip(ctx, token);
            return pp_mps_new(0);
        }

        pp_parser_expand(ctx, token);

        const char *path = source_map_fullpath(ctx->source_map, filename, token->Loc, is_system, false);
        if (!path)
            return pp_mps_new(__STDC_EMBED_NOT_FOUND__);

        size_t num_bytes = params.has_limit ? params.num_limits : zu(-1);
        struct source *source = source_from_binary(ctx->source_map, path, num_bytes);

        if (!source)
            return pp_mps_new(__STDC_EMBED_NOT_FOUND__);

        if (!source->num_bytes)
            return pp_mps_new(__STDC_EMBED_EMPTY__);

        return pp_mps_new(__STDC_EMBED_FOUND__);
    }

    case PP_HAS_BUILTIN:
    case PP_HAS_CONSTEXPR_BUILTIN: {
        bool has_builtin = pp_token_is(token, PP_HAS_BUILTIN);
        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_L_PAREN)) {
            report_error(ctx->report, token->Loc, "missing '(' after '%s'",
                         has_builtin ? "__has_builtin" : "__has_constexpr_builtin");
            pp_parser_skip(ctx, token);
            return pp_mps_new(0);
        }

        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_IDENT)) {
            report_error(ctx->report, token->Loc, "builtin feature check macro requires a parenthesized identifier");
            pp_parser_skip(ctx, token);
            return pp_mps_new(0);
        }

        struct pp_token ident = *token;
        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_R_PAREN)) {
            report_error(ctx->report, token->Loc, "missing ')' after '%S'", token->lexeme);
            pp_parser_skip(ctx, token);
            return pp_mps_new(0);
        }

        pp_parser_expand(ctx, token);
        return has_builtin ? pp_parser_has_builtin(ident.lexeme) : pp_parser_has_constexpr_builtin(ident.lexeme);
    }

    case PP_HAS_EXTENSION: {
        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_L_PAREN)) {
            report_error(ctx->report, token->Loc, "missing '(' after '__has_extension'");
            pp_parser_skip(ctx, token);
            return pp_mps_new(0);
        }

        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_IDENT)) {
            report_error(ctx->report, token->Loc, "extension feature check macro requires a parenthesized identifier");
            pp_parser_skip(ctx, token);
            return pp_mps_new(0);
        }

        struct pp_token ident = *token;
        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_R_PAREN)) {
            report_error(ctx->report, token->Loc, "missing ')' after '%S'", token->lexeme);
            pp_parser_skip(ctx, token);
            return pp_mps_new(0);
        }

        pp_parser_expand(ctx, token);
        return pp_parser_has_extension(ident.lexeme);
    }

    case PP_HAS_C_ATTRIBUTE: {
        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_L_PAREN)) {
            report_error(ctx->report, token->Loc, "missing '(' after '__has_c_attribute'");
            pp_parser_skip(ctx, token);
            return pp_mps_new(0);
        }

        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_IDENT)) {
            report_error(ctx->report, token->Loc, "builtin feature check macro requires a parenthesized identifier");
            pp_parser_skip(ctx, token);
            return pp_mps_new(0);
        }

        struct pp_token ident = *token;
        if (!pp_parser_lex(ctx, token) || !pp_token_is(token, PP_R_PAREN)) {
            report_error(ctx->report, token->Loc, "missing ')' after '%S'", token->lexeme);
            pp_parser_skip(ctx, token);
            return pp_mps_new(0);
        }

        pp_parser_expand(ctx, token);
        return pp_parser_has_c_attribute(ident.lexeme);
    }

    case PP_NUMBER: {
        struct mps expr = pp_parser_number(ctx, token);
        pp_parser_expand(ctx, token);
        return expr;
    }

    case PP_FALSE:
        pp_parser_expand(ctx, token);
        return pp_mps_new(0);

    case PP_TRUE:
        pp_parser_expand(ctx, token);
        return pp_mps_new(1);

    case PP_CHAR: {
        struct mps expr = pp_mps_new(sv_strtoc(token->lexeme));
        pp_parser_expand(ctx, token);
        return expr;
    }

    case PP_L_PAREN: {
        struct mps expr = __pp_parser_expr(ctx, token, eval);
        if (!pp_token_is(token, PP_R_PAREN)) {
            report_error(ctx->report, token->Loc, "expected ')'");
            pp_parser_skip(ctx, token);
            return pp_mps_new(0);
        }

        pp_parser_expand(ctx, token);
        return expr;
    }

    case PP_R_PAREN:
        report_error(ctx->report, token->Loc, "expected value in expression");
        pp_parser_skip(ctx, token);
        return pp_mps_new(0);

    default:
        if (!pp_token_is(token, PP_IDENT)) {
            report_error(ctx->report, token->Loc, "invalid token at start of a preprocessor expression");
            pp_parser_skip(ctx, token);
            return pp_mps_new(0);
        }

        pp_parser_expand(ctx, token);
        return pp_mps_new(0);
    }
}
