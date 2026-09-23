#ifndef MPI_H
#define MPI_H

#include "sv.h"

#define mpi(imm) mpi_new(0, imm, 64)

struct mpi {
    u8 bits;
    u64 lo, hi;
};

void mpi_format(FFILE *ctx, va_list *arg);

struct mpi mpi_new(u64 hi, u64 lo, u8 bits);

struct mpi mpi_one(u8 bits);

struct mpi mpi_zero(u8 bits);

struct mpi mpi_smax_value(u8 bits);

struct mpi mpi_smin_value(u8 bits);

struct mpi mpi_umax_value(u8 bits);

struct mpi mpi_umin_value(u8 bits);

u64 mpi_to_u64(struct mpi n);

int mpi_bits(struct mpi n);

int mpi_usign(struct mpi n);

int mpi_ssign(struct mpi n);

int mpi_ucmp(struct mpi a, struct mpi b);

int mpi_scmp(struct mpi a, struct mpi b);

bool mpi_ueq(struct mpi a, struct mpi b);

bool mpi_une(struct mpi a, struct mpi b);

bool mpi_seq(struct mpi a, struct mpi b);

bool mpi_sne(struct mpi a, struct mpi b);

bool mpi_ult(struct mpi a, struct mpi b);

bool mpi_ule(struct mpi a, struct mpi b);

bool mpi_ugt(struct mpi a, struct mpi b);

bool mpi_uge(struct mpi a, struct mpi b);

bool mpi_slt(struct mpi a, struct mpi b);

bool mpi_sle(struct mpi a, struct mpi b);

bool mpi_sgt(struct mpi a, struct mpi b);

bool mpi_sge(struct mpi a, struct mpi b);

struct mpi mpi_abs(struct mpi n);

struct mpi mpi_clz(struct mpi n);

struct mpi mpi_ctz(struct mpi n);

struct mpi mpi_clrsb(struct mpi n);

struct mpi mpi_neg(struct mpi n);

struct mpi mpi_not(struct mpi n);

struct mpi mpi_inc(struct mpi n);

struct mpi mpi_dec(struct mpi n);

struct mpi mpi_sqrt(struct mpi n);

struct mpi mpi_bswap(struct mpi n);

struct mpi mpi_popcount(struct mpi n);

struct mpi mpi_bitreverse(struct mpi n);

struct mpi mpi_sext(struct mpi n, u8 bits);

struct mpi mpi_zext(struct mpi n, u8 bits);

struct mpi mpi_trunc(struct mpi n, u8 bits);

struct mpi mpi_add(struct mpi a, struct mpi b);

struct mpi mpi_add_imm(struct mpi a, u64 imm);

struct mpi mpi_sub(struct mpi a, struct mpi b);

struct mpi mpi_sub_imm(struct mpi a, u64 imm);

struct mpi mpi_mul(struct mpi a, struct mpi b);

struct mpi mpi_mul_imm(struct mpi a, u64 imm);

struct mpi mpi_udiv(struct mpi a, struct mpi b);

struct mpi mpi_udiv_imm(struct mpi a, u64 imm);

struct mpi mpi_sdiv(struct mpi a, struct mpi b);

struct mpi mpi_sdiv_imm(struct mpi a, u64 imm);

struct mpi mpi_urem(struct mpi a, struct mpi b);

struct mpi mpi_urem_imm(struct mpi a, u64 imm);

struct mpi mpi_srem(struct mpi a, struct mpi b);

struct mpi mpi_srem_imm(struct mpi a, u64 imm);

struct mpi mpi_clmul(struct mpi a, struct mpi b);

struct mpi mpi_clmul_imm(struct mpi a, u64 imm);

struct mpi mpi_pext(struct mpi a, struct mpi b);

struct mpi mpi_pext_imm(struct mpi a, u64 imm);

struct mpi mpi_pdep(struct mpi a, struct mpi b);

struct mpi mpi_pdep_imm(struct mpi a, u64 imm);

struct mpi mpi_and(struct mpi a, struct mpi b);

struct mpi mpi_and_imm(struct mpi a, u64 imm);

struct mpi mpi_xor(struct mpi a, struct mpi b);

struct mpi mpi_xor_imm(struct mpi a, u64 imm);

struct mpi mpi_or(struct mpi a, struct mpi b);

struct mpi mpi_or_imm(struct mpi a, u64 imm);

struct mpi mpi_rotl(struct mpi a, struct mpi b);

struct mpi mpi_rotl_imm(struct mpi n, u8 imm);

struct mpi mpi_rotr(struct mpi a, struct mpi b);

struct mpi mpi_rotr_imm(struct mpi n, u8 imm);

struct mpi mpi_shl(struct mpi a, struct mpi b);

struct mpi mpi_shl_imm(struct mpi n, u8 imm);

struct mpi mpi_ushr(struct mpi a, struct mpi b);

struct mpi mpi_ushr_imm(struct mpi n, u8 imm);

struct mpi mpi_sshr(struct mpi a, struct mpi b);

struct mpi mpi_sshr_imm(struct mpi n, u8 imm);

struct mpi mpi_umin(struct mpi a, struct mpi b);

struct mpi mpi_smin(struct mpi a, struct mpi b);

struct mpi mpi_umax(struct mpi a, struct mpi b);

struct mpi mpi_smax(struct mpi a, struct mpi b);

struct mpi mpi_uadd_sat(struct mpi a, struct mpi b);

struct mpi mpi_uadd_sat_imm(struct mpi a, u64 imm);

struct mpi mpi_sadd_sat(struct mpi a, struct mpi b);

struct mpi mpi_sadd_sat_imm(struct mpi a, u64 imm);

struct mpi mpi_usub_sat(struct mpi a, struct mpi b);

struct mpi mpi_usub_sat_imm(struct mpi a, u64 imm);

struct mpi mpi_ssub_sat(struct mpi a, struct mpi b);

struct mpi mpi_ssub_sat_imm(struct mpi a, u64 imm);

struct mpi mpi_fshl(struct mpi a, struct mpi b, struct mpi c);

struct mpi mpi_fshl_imm(struct mpi a, struct mpi b, u8 imm);

struct mpi mpi_fshr(struct mpi a, struct mpi b, struct mpi c);

struct mpi mpi_fshr_imm(struct mpi a, struct mpi b, u8 imm);

struct mpi mpi_uadd_ov(struct mpi a, struct mpi b, bool *overflow);

struct mpi mpi_uadd_ov_imm(struct mpi a, u64 imm, bool *overflow);

struct mpi mpi_sadd_ov(struct mpi a, struct mpi b, bool *overflow);

struct mpi mpi_sadd_ov_imm(struct mpi a, u64 imm, bool *overflow);

struct mpi mpi_usub_ov(struct mpi a, struct mpi b, bool *overflow);

struct mpi mpi_usub_ov_imm(struct mpi a, u64 imm, bool *overflow);

struct mpi mpi_ssub_ov(struct mpi a, struct mpi b, bool *overflow);

struct mpi mpi_ssub_ov_imm(struct mpi a, u64 imm, bool *overflow);

struct mpi mpi_umul_ov(struct mpi a, struct mpi b, bool *overflow);

struct mpi mpi_umul_ov_imm(struct mpi a, u64 imm, bool *overflow);

struct mpi mpi_smul_ov(struct mpi a, struct mpi b, bool *overflow);

struct mpi mpi_smul_ov_imm(struct mpi a, u64 imm, bool *overflow);

void mpi_memcpy(void *dst, struct mpi src);

struct mpi str_to_mpi(struct sv string, struct sv *endptr, int base);

#endif
