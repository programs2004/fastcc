#ifndef MPF_H
#define MPF_H

#include "mpi.h"

struct mpf_type {
    u8 exponents;
    u8 mantissas;
};

constexpr struct mpf_type mpf_f16 = {6, 11};
constexpr struct mpf_type mpf_f32 = {9, 24};
constexpr struct mpf_type mpf_f64 = {12, 53};
constexpr struct mpf_type mpf_f80 = {16, 64};
constexpr struct mpf_type mpf_f128 = {16, 113};

struct mpf {
    bool sign;
    struct mpi exponent;
    struct mpi mantissa;
};

struct mpf mpf_new(bool sign, struct mpi exponent, struct mpi mantissa);

struct mpf mpf_zero(bool sign, struct mpf_type type);

struct mpf mpf_inf(bool sign, struct mpf_type type);

struct mpf mpf_nan(bool sign, struct mpf_type type, struct mpi payload);

struct mpf mpf_nans(bool sign, struct mpf_type type, struct mpi payload);

struct mpf mpf_convert(struct mpf n, struct mpf_type type);

struct mpf mpf_from(f64 n);

f64 mpf_to_f64(struct mpf n);

struct mps mpf_to_mps(struct mpf n);

bool mpf_isinf(struct mpf n);

bool mpf_isnan(struct mpf n);

bool mpf_signbit(struct mpf n);

bool mpf_eq(struct mpf a, struct mpf b);

bool mpf_ne(struct mpf a, struct mpf b);

bool mpf_lt(struct mpf a, struct mpf b);

bool mpf_le(struct mpf a, struct mpf b);

bool mpf_gt(struct mpf a, struct mpf b);

bool mpf_ge(struct mpf a, struct mpf b);

bool mpf_one(struct mpf a, struct mpf b);

bool mpf_uno(struct mpf a, struct mpf b);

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

struct mpf mpf_maxnum(struct mpf a, struct mpf b);

struct mpf mpf_minnum(struct mpf a, struct mpf b);

struct mpf mpf_maximum(struct mpf a, struct mpf b);

struct mpf mpf_minimum(struct mpf a, struct mpf b);

struct mpf mpf_copysign(struct mpf a, struct mpf b);

void mpf_memcpy(void *dst, struct mpf src);

struct mpf str_to_mpf(struct sv string, struct sv *endptr, struct mpf_type type);

#endif
