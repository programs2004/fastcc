// RUN: %cc -fsyntax-only %s

#ifndef __has_constexpr_builtin
#error __has_constexpr_builtin
#endif

static_assert(__has_constexpr_builtin(__builtin_addcb));

static_assert(__has_constexpr_builtin(__builtin_addcs));

static_assert(__has_constexpr_builtin(__builtin_addc));

static_assert(__has_constexpr_builtin(__builtin_addcl));

static_assert(__has_constexpr_builtin(__builtin_addcll));

static_assert(__has_constexpr_builtin(__builtin_assume));

static_assert(__has_constexpr_builtin(__builtin_bitreverse8));

static_assert(__has_constexpr_builtin(__builtin_bitreverse16));

static_assert(__has_constexpr_builtin(__builtin_bitreverse32));

static_assert(__has_constexpr_builtin(__builtin_bitreverse64));

static_assert(__has_constexpr_builtin(__builtin_bswap16));

static_assert(__has_constexpr_builtin(__builtin_bswap32));

static_assert(__has_constexpr_builtin(__builtin_bswap64));

static_assert(__has_constexpr_builtin(__builtin_clrsb));

static_assert(__has_constexpr_builtin(__builtin_clrsbl));

static_assert(__has_constexpr_builtin(__builtin_clrsbll));

static_assert(__has_constexpr_builtin(__builtin_clzs));

static_assert(__has_constexpr_builtin(__builtin_clz));

static_assert(__has_constexpr_builtin(__builtin_clzl));

static_assert(__has_constexpr_builtin(__builtin_clzll));

static_assert(__has_constexpr_builtin(__builtin_clzg));

static_assert(__has_constexpr_builtin(__builtin_ctzs));

static_assert(__has_constexpr_builtin(__builtin_ctz));

static_assert(__has_constexpr_builtin(__builtin_ctzl));

static_assert(__has_constexpr_builtin(__builtin_ctzll));

static_assert(__has_constexpr_builtin(__builtin_ctzg));

static_assert(__has_constexpr_builtin(__builtin_fabsf));

static_assert(__has_constexpr_builtin(__builtin_fabs));

static_assert(__has_constexpr_builtin(__builtin_fabsl));

static_assert(__has_constexpr_builtin(__builtin_ffs));

static_assert(__has_constexpr_builtin(__builtin_ffsl));

static_assert(__has_constexpr_builtin(__builtin_ffsll));

static_assert(__has_constexpr_builtin(__builtin_fmaxf));

static_assert(__has_constexpr_builtin(__builtin_fmax));

static_assert(__has_constexpr_builtin(__builtin_fmaxl));

static_assert(__has_constexpr_builtin(__builtin_fminf));

static_assert(__has_constexpr_builtin(__builtin_fmin));

static_assert(__has_constexpr_builtin(__builtin_fminl));

static_assert(__has_constexpr_builtin(__builtin_huge_valf));

static_assert(__has_constexpr_builtin(__builtin_huge_val));

static_assert(__has_constexpr_builtin(__builtin_huge_vall));

static_assert(__has_constexpr_builtin(__builtin_inff));

static_assert(__has_constexpr_builtin(__builtin_inf));

static_assert(__has_constexpr_builtin(__builtin_infl));

static_assert(__has_constexpr_builtin(__builtin_memcpy));

static_assert(__has_constexpr_builtin(__builtin_nanf));

static_assert(__has_constexpr_builtin(__builtin_nan));

static_assert(__has_constexpr_builtin(__builtin_nanl));

static_assert(__has_constexpr_builtin(__builtin_nansf));

static_assert(__has_constexpr_builtin(__builtin_nans));

static_assert(__has_constexpr_builtin(__builtin_nansl));

static_assert(__has_constexpr_builtin(__builtin_object_size));

static_assert(__has_constexpr_builtin(__builtin_parity));

static_assert(__has_constexpr_builtin(__builtin_parityl));

static_assert(__has_constexpr_builtin(__builtin_parityll));

static_assert(__has_constexpr_builtin(__builtin_popcount));

static_assert(__has_constexpr_builtin(__builtin_popcountl));

static_assert(__has_constexpr_builtin(__builtin_popcountll));

static_assert(__has_constexpr_builtin(__builtin_popcountg));

static_assert(__has_constexpr_builtin(__builtin_rotateleft8));

static_assert(__has_constexpr_builtin(__builtin_rotateleft16));

static_assert(__has_constexpr_builtin(__builtin_rotateleft32));

static_assert(__has_constexpr_builtin(__builtin_rotateleft64));

static_assert(__has_constexpr_builtin(__builtin_rotateright8));

static_assert(__has_constexpr_builtin(__builtin_rotateright16));

static_assert(__has_constexpr_builtin(__builtin_rotateright32));

static_assert(__has_constexpr_builtin(__builtin_rotateright64));

static_assert(__has_constexpr_builtin(__builtin_sadd_overflow));

static_assert(__has_constexpr_builtin(__builtin_saddl_overflow));

static_assert(__has_constexpr_builtin(__builtin_saddll_overflow));

static_assert(__has_constexpr_builtin(__builtin_smul_overflow));

static_assert(__has_constexpr_builtin(__builtin_smull_overflow));

static_assert(__has_constexpr_builtin(__builtin_smulll_overflow));

static_assert(__has_constexpr_builtin(__builtin_ssub_overflow));

static_assert(__has_constexpr_builtin(__builtin_ssubl_overflow));

static_assert(__has_constexpr_builtin(__builtin_ssubll_overflow));

static_assert(__has_constexpr_builtin(__builtin_subcb));

static_assert(__has_constexpr_builtin(__builtin_subcs));

static_assert(__has_constexpr_builtin(__builtin_subc));

static_assert(__has_constexpr_builtin(__builtin_subcl));

static_assert(__has_constexpr_builtin(__builtin_subcll));

static_assert(__has_constexpr_builtin(__builtin_uadd_overflow));

static_assert(__has_constexpr_builtin(__builtin_uaddl_overflow));

static_assert(__has_constexpr_builtin(__builtin_uaddll_overflow));

static_assert(__has_constexpr_builtin(__builtin_umul_overflow));

static_assert(__has_constexpr_builtin(__builtin_umull_overflow));

static_assert(__has_constexpr_builtin(__builtin_umulll_overflow));

static_assert(__has_constexpr_builtin(__builtin_usub_overflow));

static_assert(__has_constexpr_builtin(__builtin_usubl_overflow));

static_assert(__has_constexpr_builtin(__builtin_usubll_overflow));
