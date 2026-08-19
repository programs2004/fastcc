#ifndef MPS_H
#define MPS_H

#include "mpi.h"

struct mps {
    union {
        struct mpi;
        struct mpi base;
    };
    u1 sign;
};

void mps_format(FFILE *ctx, va_list *arg);

struct mps svtomps(struct sv string, struct sv *endptr, int base);

struct mps mps_new(struct mpi n, u1 sign);

struct mps mps_one(u8 bits);

struct mps mps_zero(u8 bits);

i64 mps_i64(struct mps n);

u64 mps_u64(struct mps n);

int mps_bits(struct mps n);

int mps_sign(struct mps n);

int mps_cmp(struct mps a, struct mps b);

bool mps_eq(struct mps a, struct mps b);

bool mps_ne(struct mps a, struct mps b);

bool mps_lt(struct mps a, struct mps b);

bool mps_le(struct mps a, struct mps b);

bool mps_gt(struct mps a, struct mps b);

bool mps_ge(struct mps a, struct mps b);

struct mps mps_abs(struct mps n);

struct mps mps_neg(struct mps n);

struct mps mps_not(struct mps n);

struct mps mps_inc(struct mps n);

struct mps mps_dec(struct mps n);

struct mps mps_signed(struct mps n, u1 sign);

struct mps mps_resize(struct mps n, u8 bits);

struct mps mps_shl_imm(struct mps n, u8 imm);

struct mps mps_shr_imm(struct mps n, u8 imm);

struct mps mps_add(struct mps a, struct mps b);

struct mps mps_sub(struct mps a, struct mps b);

struct mps mps_mul(struct mps a, struct mps b);

struct mps mps_div(struct mps a, struct mps b);

struct mps mps_rem(struct mps a, struct mps b);

struct mps mps_and(struct mps a, struct mps b);

struct mps mps_xor(struct mps a, struct mps b);

struct mps mps_or(struct mps a, struct mps b);

struct mps mps_shl(struct mps a, struct mps b);

struct mps mps_shr(struct mps a, struct mps b);

struct mps mps_min(struct mps a, struct mps b);

struct mps mps_max(struct mps a, struct mps b);

struct mps mps_add_ov(struct mps a, struct mps b, bool *overflow);

struct mps mps_sub_ov(struct mps a, struct mps b, bool *overflow);

struct mps mps_mul_ov(struct mps a, struct mps b, bool *overflow);

#endif
