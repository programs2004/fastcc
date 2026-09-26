#ifndef MPI_H
#define MPI_H

#include "sv.h"

struct mpi {
    size_t size;
    u64 lo, hi;
};

struct mpi mpi_new(size_t size, u64 lo, u64 hi);

struct mpi mpi_smax_new(size_t size);

struct mpi mpi_smin_new(size_t size);

struct mpi mpi_umax_new(size_t size);

struct mpi mpi_umin_new(size_t size);

u64 mpi_to_u64(struct mpi n);

struct mpi u64_to_mpi(u64 n);

int mpi_ilog2(struct mpi n);

int mpi_ssign(struct mpi n);

int mpi_usign(struct mpi n);

struct mpi mpi_clz(struct mpi n);

struct mpi mpi_ctz(struct mpi n);

struct mpi mpi_cls(struct mpi n);

struct mpi mpi_bnot(struct mpi n);

struct mpi mpi_iabs(struct mpi n);

struct mpi mpi_ineg(struct mpi n);

struct mpi mpi_bswap(struct mpi n);

struct mpi mpi_isqrt(struct mpi n);

struct mpi mpi_bitrev(struct mpi n);

struct mpi mpi_popcnt(struct mpi n);

struct mpi mpi_ireduce(struct mpi n, size_t size);

struct mpi mpi_sextend(struct mpi n, size_t size);

struct mpi mpi_uextend(struct mpi n, size_t size);

struct mpi mpi_smin(struct mpi a, struct mpi b);

struct mpi mpi_umin(struct mpi a, struct mpi b);

struct mpi mpi_smax(struct mpi a, struct mpi b);

struct mpi mpi_umax(struct mpi a, struct mpi b);

struct mpi mpi_pext(struct mpi a, struct mpi b);

struct mpi mpi_pdep(struct mpi a, struct mpi b);

struct mpi mpi_clmul(struct mpi a, struct mpi b);

struct mpi mpi_umulhi(struct mpi a, struct mpi b);

struct mpi mpi_smulhi(struct mpi a, struct mpi b);

struct mpi mpi_uadd_sat(struct mpi a, struct mpi b);

struct mpi mpi_sadd_sat(struct mpi a, struct mpi b);

struct mpi mpi_usub_sat(struct mpi a, struct mpi b);

struct mpi mpi_ssub_sat(struct mpi a, struct mpi b);

int mpi_ucmp(struct mpi a, struct mpi b);

int mpi_ucmp_imm_s(struct mpi n, s64 imm);

int mpi_ucmp_imm_u(struct mpi n, u64 imm);

int mpi_scmp(struct mpi a, struct mpi b);

int mpi_scmp_imm_s(struct mpi n, s64 imm);

int mpi_scmp_imm_u(struct mpi n, u64 imm);

bool mpi_eq(struct mpi a, struct mpi b);

bool mpi_eq_imm_s(struct mpi n, s64 imm);

bool mpi_eq_imm_u(struct mpi n, u64 imm);

bool mpi_ne(struct mpi a, struct mpi b);

bool mpi_ne_imm_s(struct mpi n, s64 imm);

bool mpi_ne_imm_u(struct mpi n, u64 imm);

bool mpi_slt(struct mpi a, struct mpi b);

bool mpi_slt_imm_s(struct mpi n, s64 imm);

bool mpi_slt_imm_u(struct mpi n, u64 imm);

bool mpi_ult(struct mpi a, struct mpi b);

bool mpi_ult_imm_s(struct mpi n, s64 imm);

bool mpi_ult_imm_u(struct mpi n, u64 imm);

bool mpi_sge(struct mpi a, struct mpi b);

bool mpi_sge_imm_s(struct mpi n, s64 imm);

bool mpi_sge_imm_u(struct mpi n, u64 imm);

bool mpi_uge(struct mpi a, struct mpi b);

bool mpi_uge_imm_s(struct mpi n, s64 imm);

bool mpi_uge_imm_u(struct mpi n, u64 imm);

bool mpi_sgt(struct mpi a, struct mpi b);

bool mpi_sgt_imm_s(struct mpi n, s64 imm);

bool mpi_sgt_imm_u(struct mpi n, u64 imm);

bool mpi_ugt(struct mpi a, struct mpi b);

bool mpi_ugt_imm_s(struct mpi n, s64 imm);

bool mpi_ugt_imm_u(struct mpi n, u64 imm);

bool mpi_sle(struct mpi a, struct mpi b);

bool mpi_sle_imm_s(struct mpi n, s64 imm);

bool mpi_sle_imm_u(struct mpi n, u64 imm);

bool mpi_ule(struct mpi a, struct mpi b);

bool mpi_ule_imm_s(struct mpi n, s64 imm);

bool mpi_ule_imm_u(struct mpi n, u64 imm);

struct mpi mpi_iadd(struct mpi a, struct mpi b);

struct mpi mpi_iadd_imm_s(struct mpi n, s64 imm);

struct mpi mpi_iadd_imm_u(struct mpi n, u64 imm);

struct mpi mpi_isub(struct mpi a, struct mpi b);

struct mpi mpi_isub_imm_s(struct mpi n, s64 imm);

struct mpi mpi_isub_imm_u(struct mpi n, u64 imm);

struct mpi mpi_imul(struct mpi a, struct mpi b);

struct mpi mpi_imul_imm_s(struct mpi n, s64 imm);

struct mpi mpi_imul_imm_u(struct mpi n, u64 imm);

struct mpi mpi_udiv(struct mpi a, struct mpi b);

struct mpi mpi_udiv_imm_s(struct mpi n, s64 imm);

struct mpi mpi_udiv_imm_u(struct mpi n, u64 imm);

struct mpi mpi_sdiv(struct mpi a, struct mpi b);

struct mpi mpi_sdiv_imm_s(struct mpi n, s64 imm);

struct mpi mpi_sdiv_imm_u(struct mpi n, u64 imm);

struct mpi mpi_urem(struct mpi a, struct mpi b);

struct mpi mpi_urem_imm_s(struct mpi n, s64 imm);

struct mpi mpi_urem_imm_u(struct mpi n, u64 imm);

struct mpi mpi_srem(struct mpi a, struct mpi b);

struct mpi mpi_srem_imm_s(struct mpi n, s64 imm);

struct mpi mpi_srem_imm_u(struct mpi n, u64 imm);

struct mpi mpi_band(struct mpi a, struct mpi b);

struct mpi mpi_band_imm_s(struct mpi n, s64 imm);

struct mpi mpi_band_imm_u(struct mpi n, u64 imm);

struct mpi mpi_bor(struct mpi a, struct mpi b);

struct mpi mpi_bor_imm_s(struct mpi n, s64 imm);

struct mpi mpi_bor_imm_u(struct mpi n, u64 imm);

struct mpi mpi_bxor(struct mpi a, struct mpi b);

struct mpi mpi_bxor_imm_s(struct mpi n, s64 imm);

struct mpi mpi_bxor_imm_u(struct mpi n, u64 imm);

struct mpi mpi_rotl(struct mpi a, struct mpi b);

struct mpi mpi_rotl_imm_s(struct mpi n, s64 imm);

struct mpi mpi_rotl_imm_u(struct mpi n, u64 imm);

struct mpi mpi_rotr(struct mpi a, struct mpi b);

struct mpi mpi_rotr_imm_s(struct mpi n, s64 imm);

struct mpi mpi_rotr_imm_u(struct mpi n, u64 imm);

struct mpi mpi_ishl(struct mpi a, struct mpi b);

struct mpi mpi_ishl_imm_s(struct mpi n, s64 imm);

struct mpi mpi_ishl_imm_u(struct mpi n, u64 imm);

struct mpi mpi_sshr(struct mpi a, struct mpi b);

struct mpi mpi_sshr_imm_s(struct mpi n, s64 imm);

struct mpi mpi_sshr_imm_u(struct mpi n, u64 imm);

struct mpi mpi_ushr(struct mpi a, struct mpi b);

struct mpi mpi_ushr_imm_s(struct mpi n, s64 imm);

struct mpi mpi_ushr_imm_u(struct mpi n, u64 imm);

struct mpi mpi_fshl(struct mpi a, struct mpi b, struct mpi c);

struct mpi mpi_fshr(struct mpi a, struct mpi b, struct mpi c);

struct mpi mpi_uadd_overflow(struct mpi a, struct mpi b, bool *overflow);

struct mpi mpi_sadd_overflow(struct mpi a, struct mpi b, bool *overflow);

struct mpi mpi_usub_overflow(struct mpi a, struct mpi b, bool *overflow);

struct mpi mpi_ssub_overflow(struct mpi a, struct mpi b, bool *overflow);

struct mpi mpi_umul_overflow(struct mpi a, struct mpi b, bool *overflow);

struct mpi mpi_smul_overflow(struct mpi a, struct mpi b, bool *overflow);

void mpi_udivrem(struct mpi a, struct mpi b, struct mpi *q, struct mpi *r);

void mpi_sdivrem(struct mpi a, struct mpi b, struct mpi *q, struct mpi *r);

void mpi_memcpy(void *dst, struct mpi src);

void mpi_format(FFILE *stream, va_list *pvlist);

struct mpi str_to_mpi(struct sv string, struct sv *endptr, int base);

#endif
