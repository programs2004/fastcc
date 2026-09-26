#ifndef MPS_H
#define MPS_H

#include "mpf.h"
#include "mpi.h"

struct mps {
    union {
        struct mpi;
        struct mpi mpi;
    };
    bool sign;
};

struct mps mps_new(struct mpi n, bool sign);

struct mps mps_max_new(size_t size, bool sign);

struct mps mps_min_new(size_t size, bool sign);

s64 mps_to_s64(struct mps n);

struct mps s64_to_mps(s64 n);

u64 mps_to_u64(struct mps n);

struct mps u64_to_mps(u64 n);

int mps_log2(struct mps n);

int mps_sign(struct mps n);

struct mps mps_abs(struct mps n);

struct mps mps_neg(struct mps n);

struct mps mps_not(struct mps n);

struct mps mps_signed(struct mps n, bool sign);

struct mps mps_extend(struct mps n, size_t size);

struct mps mps_reduce(struct mps n, size_t size);

struct mps mps_max(struct mps a, struct mps b);

struct mps mps_min(struct mps a, struct mps b);

struct mps mps_mulhi(struct mps a, struct mps b);

struct mps mps_add_sat(struct mps a, struct mps b);

struct mps mps_sub_sat(struct mps a, struct mps b);

int mps_cmp(struct mps a, struct mps b);

int mps_cmp_imm_s(struct mps n, s64 imm);

int mps_cmp_imm_u(struct mps n, u64 imm);

bool mps_eq(struct mps a, struct mps b);

bool mps_eq_imm_s(struct mps n, s64 imm);

bool mps_eq_imm_u(struct mps n, u64 imm);

bool mps_ne(struct mps a, struct mps b);

bool mps_ne_imm_s(struct mps n, s64 imm);

bool mps_ne_imm_u(struct mps n, u64 imm);

bool mps_lt(struct mps a, struct mps b);

bool mps_lt_imm_s(struct mps n, s64 imm);

bool mps_lt_imm_u(struct mps n, u64 imm);

bool mps_ge(struct mps a, struct mps b);

bool mps_ge_imm_s(struct mps n, s64 imm);

bool mps_ge_imm_u(struct mps n, u64 imm);

bool mps_gt(struct mps a, struct mps b);

bool mps_gt_imm_s(struct mps n, s64 imm);

bool mps_gt_imm_u(struct mps n, u64 imm);

bool mps_le(struct mps a, struct mps b);

bool mps_le_imm_s(struct mps n, s64 imm);

bool mps_le_imm_u(struct mps n, u64 imm);

struct mps mps_add(struct mps a, struct mps b);

struct mps mps_add_imm_s(struct mps n, s64 imm);

struct mps mps_add_imm_u(struct mps n, u64 imm);

struct mps mps_sub(struct mps a, struct mps b);

struct mps mps_sub_imm_s(struct mps n, s64 imm);

struct mps mps_sub_imm_u(struct mps n, u64 imm);

struct mps mps_mul(struct mps a, struct mps b);

struct mps mps_mul_imm_s(struct mps n, s64 imm);

struct mps mps_mul_imm_u(struct mps n, u64 imm);

struct mps mps_div(struct mps a, struct mps b);

struct mps mps_div_imm_s(struct mps n, s64 imm);

struct mps mps_div_imm_u(struct mps n, u64 imm);

struct mps mps_rem(struct mps a, struct mps b);

struct mps mps_rem_imm_s(struct mps n, s64 imm);

struct mps mps_rem_imm_u(struct mps n, u64 imm);

struct mps mps_and(struct mps a, struct mps b);

struct mps mps_and_imm_s(struct mps n, s64 imm);

struct mps mps_and_imm_u(struct mps n, u64 imm);

struct mps mps_or(struct mps a, struct mps b);

struct mps mps_or_imm_s(struct mps n, s64 imm);

struct mps mps_or_imm_u(struct mps n, u64 imm);

struct mps mps_xor(struct mps a, struct mps b);

struct mps mps_xor_imm_s(struct mps n, s64 imm);

struct mps mps_xor_imm_u(struct mps n, u64 imm);

struct mps mps_shl(struct mps a, struct mps b);

struct mps mps_shl_imm_s(struct mps n, s64 imm);

struct mps mps_shl_imm_u(struct mps n, u64 imm);

struct mps mps_shr(struct mps a, struct mps b);

struct mps mps_shr_imm_s(struct mps n, s64 imm);

struct mps mps_shr_imm_u(struct mps n, u64 imm);

struct mps mps_add_overflow(struct mps a, struct mps b, bool *overflow);

struct mps mps_sub_overflow(struct mps a, struct mps b, bool *overflow);

struct mps mps_mul_overflow(struct mps a, struct mps b, bool *overflow);

void mps_divrem(struct mps a, struct mps b, struct mps *q, struct mps *r);

void mps_format(FFILE *stream, va_list *pvlist);

struct mpf mps_to_mpf(struct mps n, struct mpf_type type);

struct mps str_to_mps(struct sv string, struct sv *endptr, int base);

#endif
