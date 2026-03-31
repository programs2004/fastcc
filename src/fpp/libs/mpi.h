#ifndef MPI_H
#define MPI_H

#include "sv.h"

struct mpi {
    u8 width;
    u1 is_signed;
    u64 lo, hi;
};

void mpi_format(FFILE *ctx, va_list *arg);

struct mpi svtompi(struct sv string, struct sv *endptr, int base);

struct mpi mpi_new(u8 width, u1 is_signed, u64 hi, u64 lo);

struct mpi mpi_from(u8 width, u1 is_signed, struct mpi value);

i64 mpi_i64(struct mpi value);

u64 mpi_u64(struct mpi value);

f64 mpi_f64(struct mpi value);

u8 mpi_ilog(struct mpi value);

int mpi_sign(struct mpi value);

int mpi_cmp(struct mpi lhs, struct mpi rhs);

struct mpi mpi_abs(struct mpi value);

struct mpi mpi_not(struct mpi value);

struct mpi mpi_neg(struct mpi value);

struct mpi mpi_add(struct mpi lhs, struct mpi rhs);

struct mpi mpi_sub(struct mpi lhs, struct mpi rhs);

struct mpi mpi_mul(struct mpi lhs, struct mpi rhs);

struct mpi mpi_div(struct mpi lhs, struct mpi rhs);

struct mpi mpi_rem(struct mpi lhs, struct mpi rhs);

struct mpi mpi_and(struct mpi lhs, struct mpi rhs);

struct mpi mpi_xor(struct mpi lhs, struct mpi rhs);

struct mpi mpi_or(struct mpi lhs, struct mpi rhs);

struct mpi mpi_shl(struct mpi lhs, struct mpi rhs);

struct mpi mpi_shr(struct mpi lhs, struct mpi rhs);

void mpi_memcpy(void *dst, struct mpi src, size_t size);

#endif
