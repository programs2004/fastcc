#ifndef MPF_H
#define MPF_H

#include "mpi.h"

struct mpf_type {
    size_t exponents;
    size_t mantissas;
};

constexpr struct mpf_type mpf_f16 = {5, 11};
constexpr struct mpf_type mpf_f32 = {8, 24};
constexpr struct mpf_type mpf_f64 = {11, 53};
constexpr struct mpf_type mpf_f80 = {15, 64};
constexpr struct mpf_type mpf_f128 = {15, 113};

struct mpf {
    bool sign;
    struct mpi exponent;
    struct mpi mantissa;
};

struct mpf_type mpf_typeof(struct mpf n);

struct mpf mpf_new(bool sign, struct mpi exponent, struct mpi mantissa);

struct mpf mpf_inf(bool sign, struct mpf_type type);

struct mpf mpf_min_normal(struct mpf_type type);

struct mpf mpf_nan(bool sign, struct mpf_type type, struct mpi payload);

struct mpf mpf_nans(bool sign, struct mpf_type type, struct mpi payload);

f64 mpf_to_f64(struct mpf n);

struct mpf f64_to_mpf(f64 n, struct mpf_type type);

struct mpi mpf_to_mpi(struct mpf n, size_t size);

struct mpf mpi_to_mpf(struct mpi n, struct mpf_type type);

struct mps mpf_to_mps(struct mpf n, size_t size, bool sign);

struct mpf mps_to_mpf(struct mps n, struct mpf_type type);

int mpf_sign(struct mpf n);

bool mpf_signbit(struct mpf n);

bool mpf_isinf(struct mpf n);

bool mpf_isnan(struct mpf n);

bool mpf_isfinite(struct mpf n);

bool mpf_isnormal(struct mpf n);

bool mpf_issubnormal(struct mpf n);

bool mpf_iszero(struct mpf n);

bool mpf_issignaling(struct mpf n);

enum mpf_fpclass {
    MPF_FPCLASS_SNAN = 1 << 0,
    MPF_FPCLASS_QNAN = 1 << 1,
    MPF_FPCLASS_NINF = 1 << 2,
    MPF_FPCLASS_NNORMAL = 1 << 3,
    MPF_FPCLASS_NSUBNORMAL = 1 << 4,
    MPF_FPCLASS_NZERO = 1 << 5,
    MPF_FPCLASS_PZERO = 1 << 6,
    MPF_FPCLASS_PSUBNORMAL = 1 << 7,
    MPF_FPCLASS_PNORMAL = 1 << 8,
    MPF_FPCLASS_PINF = 1 << 9,
    MPF_FPCLASS_NAN = MPF_FPCLASS_SNAN | MPF_FPCLASS_QNAN,
    MPF_FPCLASS_INF = MPF_FPCLASS_NINF | MPF_FPCLASS_PINF,
    MPF_FPCLASS_NORMAL = MPF_FPCLASS_NNORMAL | MPF_FPCLASS_PNORMAL,
    MPF_FPCLASS_SUBNORMAL = MPF_FPCLASS_NSUBNORMAL | MPF_FPCLASS_PSUBNORMAL,
    MPF_FPCLASS_ZERO = MPF_FPCLASS_NZERO | MPF_FPCLASS_PZERO,
    MPF_FPCLASS_FINITE = MPF_FPCLASS_NORMAL | MPF_FPCLASS_SUBNORMAL | MPF_FPCLASS_ZERO,
};

bool mpf_isfpclass(struct mpf n, enum mpf_fpclass mask);

struct mps mpf_ilogb(struct mpf n);

struct mpf mpf_scalbn(struct mpf n, struct mps exponent);

struct mpf mpf_abs(struct mpf n);

struct mpf mpf_neg(struct mpf n);

struct mpf mpf_ceil(struct mpf n);

struct mpf mpf_floor(struct mpf n);

struct mpf mpf_round(struct mpf n);

struct mpf mpf_trunc(struct mpf n);

struct mpf mpf_convert(struct mpf n, struct mpf_type type);

struct mpf mpf_maxnum(struct mpf a, struct mpf b);

struct mpf mpf_minnum(struct mpf a, struct mpf b);

struct mpf mpf_maximum(struct mpf a, struct mpf b);

struct mpf mpf_minimum(struct mpf a, struct mpf b);

struct mpf mpf_maximumnum(struct mpf a, struct mpf b);

struct mpf mpf_minimumnum(struct mpf a, struct mpf b);

struct mpf mpf_copysign(struct mpf a, struct mpf b);

int mpf_cmp(struct mpf a, struct mpf b);

bool mpf_oeq(struct mpf a, struct mpf b);

bool mpf_one(struct mpf a, struct mpf b);

bool mpf_ogt(struct mpf a, struct mpf b);

bool mpf_oge(struct mpf a, struct mpf b);

bool mpf_olt(struct mpf a, struct mpf b);

bool mpf_ole(struct mpf a, struct mpf b);

bool mpf_ord(struct mpf a, struct mpf b);

bool mpf_ueq(struct mpf a, struct mpf b);

bool mpf_une(struct mpf a, struct mpf b);

bool mpf_ugt(struct mpf a, struct mpf b);

bool mpf_uge(struct mpf a, struct mpf b);

bool mpf_ult(struct mpf a, struct mpf b);

bool mpf_ule(struct mpf a, struct mpf b);

bool mpf_uno(struct mpf a, struct mpf b);

struct mpf mpf_add(struct mpf a, struct mpf b);

struct mpf mpf_sub(struct mpf a, struct mpf b);

struct mpf mpf_mul(struct mpf a, struct mpf b);

struct mpf mpf_div(struct mpf a, struct mpf b);

struct mpf mpf_fma(struct mpf a, struct mpf b, struct mpf c);

void mpf_memcpy(void *dst, struct mpf src);

struct mpf str_to_mpf(struct sv string, struct sv *endptr, struct mpf_type type);

#endif
