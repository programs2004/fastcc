#ifndef MPI_H
#define MPI_H

#include "sv.h"

#define mpi(imm) mpi_new(0, imm, 64)

struct mpi {
    u8 bits;
    u64 lo, hi;
};

void mpi_format(FFILE *ctx, va_list *arg);

struct mpi svtompi(struct sv string, struct sv *endptr, int base);

struct mpi mpi_new(u64 hi, u64 lo, u8 bits);

u64 mpi_u64(struct mpi value);

int mpi_clz(struct mpi value);

int mpi_ctz(struct mpi value);

int mpi_bits(struct mpi value);

int mpi_usign(struct mpi value);

int mpi_ssign(struct mpi value);

int mpi_ucmp(struct mpi lhs, struct mpi rhs);

int mpi_scmp(struct mpi lhs, struct mpi rhs);

struct mpi mpi_abs(struct mpi value);

struct mpi mpi_neg(struct mpi value);

struct mpi mpi_not(struct mpi value);

struct mpi mpi_inc(struct mpi value);

struct mpi mpi_dec(struct mpi value);

struct mpi mpi_bswap(struct mpi value);

struct mpi mpi_sext(struct mpi value, u8 bits);

struct mpi mpi_zext(struct mpi value, u8 bits);

struct mpi mpi_trunc(struct mpi value, u8 bits);

struct mpi mpi_add(struct mpi lhs, struct mpi rhs);

struct mpi mpi_sub(struct mpi lhs, struct mpi rhs);

struct mpi mpi_mul(struct mpi lhs, struct mpi rhs);

struct mpi mpi_udiv(struct mpi lhs, struct mpi rhs);

struct mpi mpi_sdiv(struct mpi lhs, struct mpi rhs);

struct mpi mpi_urem(struct mpi lhs, struct mpi rhs);

struct mpi mpi_srem(struct mpi lhs, struct mpi rhs);

struct mpi mpi_and(struct mpi lhs, struct mpi rhs);

struct mpi mpi_xor(struct mpi lhs, struct mpi rhs);

struct mpi mpi_or(struct mpi lhs, struct mpi rhs);

struct mpi mpi_shl(struct mpi lhs, struct mpi rhs);

struct mpi mpi_ushr(struct mpi lhs, struct mpi rhs);

struct mpi mpi_sshr(struct mpi lhs, struct mpi rhs);

void mpi_memcpy(void *dst, struct mpi src, size_t size);

#endif
