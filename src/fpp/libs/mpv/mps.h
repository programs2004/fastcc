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

struct mps mps_new(struct mpi value, u1 sign);

i64 mps_i64(struct mps value);

u64 mps_u64(struct mps value);

int mps_bits(struct mps value);

int mps_sign(struct mps value);

int mps_cmp(struct mps lhs, struct mps rhs);

struct mps mps_abs(struct mps value);

struct mps mps_neg(struct mps value);

struct mps mps_not(struct mps value);

struct mps mps_inc(struct mps value);

struct mps mps_dec(struct mps value);

struct mps mps_signed(struct mps value, u1 sign);

struct mps mps_resize(struct mps value, u8 bits);

struct mps mps_add(struct mps lhs, struct mps rhs);

struct mps mps_sub(struct mps lhs, struct mps rhs);

struct mps mps_mul(struct mps lhs, struct mps rhs);

struct mps mps_div(struct mps lhs, struct mps rhs);

struct mps mps_rem(struct mps lhs, struct mps rhs);

struct mps mps_and(struct mps lhs, struct mps rhs);

struct mps mps_xor(struct mps lhs, struct mps rhs);

struct mps mps_or(struct mps lhs, struct mps rhs);

struct mps mps_shl(struct mps lhs, struct mps rhs);

struct mps mps_shr(struct mps lhs, struct mps rhs);

#endif
