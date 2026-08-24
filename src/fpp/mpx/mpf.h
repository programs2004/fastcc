#ifndef MPF_H
#define MPF_H

#include "mpi.h"

struct mpf {
    bool sign;
    struct mpi exponent;
    struct mpi mantissa;
};

struct mpf mpf_new(u1 sign, struct mpi exponent, struct mpi mantissa);

struct mpf mpf_one(u8 exponent, u8 mantissa);

struct mpf mpf_zero(u1 sign, u8 exponent, u8 mantissa);

struct mpf mpf_nan(u8 exponent, u8 mantissa);

struct mpf mpf_inf(u1 sign, u8 exponent, u8 mantissa);

struct mpf mpf_convert(struct mpf n, u8 exponent, u8 mantissa);

struct mpf mpf_from(f64 n);

f64 mpf_f64(struct mpf n);

bool mpf_isinf(struct mpf n);

bool mpf_isnan(struct mpf n);

bool mpf_eq(struct mpf a, struct mpf b);

bool mpf_ne(struct mpf a, struct mpf b);

bool mpf_lt(struct mpf a, struct mpf b);

bool mpf_le(struct mpf a, struct mpf b);

bool mpf_gt(struct mpf a, struct mpf b);

bool mpf_ge(struct mpf a, struct mpf b);

int mpf_sign(struct mpf n);

struct mpf mpf_neg(struct mpf n);

struct mpf mpf_abs(struct mpf n);

struct mpf mpf_sqrt(struct mpf n);

struct mpf mpf_ceil(struct mpf n);

struct mpf mpf_round(struct mpf n);

struct mpf mpf_floor(struct mpf n);

struct mpf mpf_trunc(struct mpf n);

struct mpf mpf_add(struct mpf a, struct mpf b);

struct mpf mpf_sub(struct mpf a, struct mpf b);

struct mpf mpf_mul(struct mpf a, struct mpf b);

struct mpf mpf_div(struct mpf a, struct mpf b);

struct mpf mpf_max(struct mpf a, struct mpf b);

struct mpf mpf_min(struct mpf a, struct mpf b);

#endif
