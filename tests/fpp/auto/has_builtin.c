// RUN: %cc -fsyntax-only %s

#ifndef __has_builtin
#error __has_builtin
#endif

static_assert(__has_builtin(__atomic_load_n));

static_assert(__has_builtin(__atomic_store_n));

static_assert(__has_builtin(__builtin___memccpy_chk));

static_assert(__has_builtin(__builtin___memcpy_chk));

static_assert(__has_builtin(__builtin___memmove_chk));

static_assert(__has_builtin(__builtin___memset_chk));

static_assert(__has_builtin(__builtin___snprintf_chk));

static_assert(__has_builtin(__builtin___sprintf_chk));

static_assert(__has_builtin(__builtin___stpcpy_chk));

static_assert(__has_builtin(__builtin___stpncpy_chk));

static_assert(__has_builtin(__builtin___strcat_chk));

static_assert(__has_builtin(__builtin___strcpy_chk));

static_assert(__has_builtin(__builtin___strlcat_chk));

static_assert(__has_builtin(__builtin___strlcpy_chk));

static_assert(__has_builtin(__builtin___strncat_chk));

static_assert(__has_builtin(__builtin___strncpy_chk));

static_assert(__has_builtin(__builtin___vsnprintf_chk));

static_assert(__has_builtin(__builtin___vsprintf_chk));

static_assert(__has_builtin(__builtin_acosf));

static_assert(__has_builtin(__builtin_acos));

static_assert(__has_builtin(__builtin_acosl));

static_assert(__has_builtin(__builtin_acoshf));

static_assert(__has_builtin(__builtin_acosh));

static_assert(__has_builtin(__builtin_acoshl));

static_assert(__has_builtin(__builtin_addcb));

static_assert(__has_builtin(__builtin_addcs));

static_assert(__has_builtin(__builtin_addc));

static_assert(__has_builtin(__builtin_addcl));

static_assert(__has_builtin(__builtin_addcll));

static_assert(__has_builtin(__builtin_asinf));

static_assert(__has_builtin(__builtin_asin));

static_assert(__has_builtin(__builtin_asinl));

static_assert(__has_builtin(__builtin_asinhf));

static_assert(__has_builtin(__builtin_asinh));

static_assert(__has_builtin(__builtin_asinhl));

static_assert(__has_builtin(__builtin_atanf));

static_assert(__has_builtin(__builtin_atan));

static_assert(__has_builtin(__builtin_atanl));

static_assert(__has_builtin(__builtin_atan2f));

static_assert(__has_builtin(__builtin_atan2));

static_assert(__has_builtin(__builtin_atan2l));

static_assert(__has_builtin(__builtin_atanhf));

static_assert(__has_builtin(__builtin_atanh));

static_assert(__has_builtin(__builtin_atanhl));

static_assert(__has_builtin(__builtin_assume));

static_assert(__has_builtin(__builtin_bitreverse8));

static_assert(__has_builtin(__builtin_bitreverse16));

static_assert(__has_builtin(__builtin_bitreverse32));

static_assert(__has_builtin(__builtin_bitreverse64));

static_assert(__has_builtin(__builtin_bswap16));

static_assert(__has_builtin(__builtin_bswap32));

static_assert(__has_builtin(__builtin_bswap64));

static_assert(__has_builtin(__builtin_c23_va_start));

static_assert(__has_builtin(__builtin_cosf));

static_assert(__has_builtin(__builtin_cos));

static_assert(__has_builtin(__builtin_cosl));

static_assert(__has_builtin(__builtin_coshf));

static_assert(__has_builtin(__builtin_cosh));

static_assert(__has_builtin(__builtin_coshl));

static_assert(__has_builtin(__builtin_ceil));

static_assert(__has_builtin(__builtin_clrsb));

static_assert(__has_builtin(__builtin_clrsbl));

static_assert(__has_builtin(__builtin_clrsbll));

static_assert(__has_builtin(__builtin_clzs));

static_assert(__has_builtin(__builtin_clz));

static_assert(__has_builtin(__builtin_clzl));

static_assert(__has_builtin(__builtin_clzll));

static_assert(__has_builtin(__builtin_clzg));

static_assert(__has_builtin(__builtin_ctzs));

static_assert(__has_builtin(__builtin_ctz));

static_assert(__has_builtin(__builtin_ctzl));

static_assert(__has_builtin(__builtin_ctzll));

static_assert(__has_builtin(__builtin_ctzg));

static_assert(__has_builtin(__builtin_fabsf));

static_assert(__has_builtin(__builtin_fabs));

static_assert(__has_builtin(__builtin_fabsl));

static_assert(__has_builtin(__builtin_ffs));

static_assert(__has_builtin(__builtin_ffsl));

static_assert(__has_builtin(__builtin_ffsll));

static_assert(__has_builtin(__builtin_floorf));

static_assert(__has_builtin(__builtin_floor));

static_assert(__has_builtin(__builtin_floorl));

static_assert(__has_builtin(__builtin_fmaxf));

static_assert(__has_builtin(__builtin_fmax));

static_assert(__has_builtin(__builtin_fmaxl));

static_assert(__has_builtin(__builtin_fminf));

static_assert(__has_builtin(__builtin_fmin));

static_assert(__has_builtin(__builtin_fminl));

static_assert(__has_builtin(__builtin_huge_valf));

static_assert(__has_builtin(__builtin_huge_val));

static_assert(__has_builtin(__builtin_huge_vall));

static_assert(__has_builtin(__builtin_inff));

static_assert(__has_builtin(__builtin_inf));

static_assert(__has_builtin(__builtin_infl));

static_assert(__has_builtin(__builtin_memcpy));

static_assert(__has_builtin(__builtin_memset));

static_assert(__has_builtin(__builtin_nanf));

static_assert(__has_builtin(__builtin_nan));

static_assert(__has_builtin(__builtin_nanl));

static_assert(__has_builtin(__builtin_nansf));

static_assert(__has_builtin(__builtin_nans));

static_assert(__has_builtin(__builtin_nansl));

static_assert(__has_builtin(__builtin_object_size));

static_assert(__has_builtin(__builtin_offsetof));

static_assert(__has_builtin(__builtin_parity));

static_assert(__has_builtin(__builtin_parityl));

static_assert(__has_builtin(__builtin_parityll));

static_assert(__has_builtin(__builtin_popcount));

static_assert(__has_builtin(__builtin_popcountl));

static_assert(__has_builtin(__builtin_popcountll));

static_assert(__has_builtin(__builtin_popcountg));

static_assert(__has_builtin(__builtin_rotateleft8));

static_assert(__has_builtin(__builtin_rotateleft16));

static_assert(__has_builtin(__builtin_rotateleft32));

static_assert(__has_builtin(__builtin_rotateleft64));

static_assert(__has_builtin(__builtin_rotateright8));

static_assert(__has_builtin(__builtin_rotateright16));

static_assert(__has_builtin(__builtin_rotateright32));

static_assert(__has_builtin(__builtin_rotateright64));

static_assert(__has_builtin(__builtin_sadd_overflow));

static_assert(__has_builtin(__builtin_saddl_overflow));

static_assert(__has_builtin(__builtin_saddll_overflow));

static_assert(__has_builtin(__builtin_sinf));

static_assert(__has_builtin(__builtin_sin));

static_assert(__has_builtin(__builtin_sinl));

static_assert(__has_builtin(__builtin_sincosf));

static_assert(__has_builtin(__builtin_sincos));

static_assert(__has_builtin(__builtin_sincosl));

static_assert(__has_builtin(__builtin_sincospif));

static_assert(__has_builtin(__builtin_sincospi));

static_assert(__has_builtin(__builtin_sincospil));

static_assert(__has_builtin(__builtin_sinhf));

static_assert(__has_builtin(__builtin_sinh));

static_assert(__has_builtin(__builtin_sinhl));

static_assert(__has_builtin(__builtin_smul_overflow));

static_assert(__has_builtin(__builtin_smull_overflow));

static_assert(__has_builtin(__builtin_smulll_overflow));

static_assert(__has_builtin(__builtin_ssub_overflow));

static_assert(__has_builtin(__builtin_ssubl_overflow));

static_assert(__has_builtin(__builtin_ssubll_overflow));

static_assert(__has_builtin(__builtin_subcb));

static_assert(__has_builtin(__builtin_subcs));

static_assert(__has_builtin(__builtin_subc));

static_assert(__has_builtin(__builtin_subcl));

static_assert(__has_builtin(__builtin_subcll));

static_assert(__has_builtin(__builtin_tanf));

static_assert(__has_builtin(__builtin_tan));

static_assert(__has_builtin(__builtin_tanl));

static_assert(__has_builtin(__builtin_tanhf));

static_assert(__has_builtin(__builtin_tanh));

static_assert(__has_builtin(__builtin_tanhl));

static_assert(__has_builtin(__builtin_uadd_overflow));

static_assert(__has_builtin(__builtin_uaddl_overflow));

static_assert(__has_builtin(__builtin_uaddll_overflow));

static_assert(__has_builtin(__builtin_umul_overflow));

static_assert(__has_builtin(__builtin_umull_overflow));

static_assert(__has_builtin(__builtin_umulll_overflow));

static_assert(__has_builtin(__builtin_unreachable));

static_assert(__has_builtin(__builtin_usub_overflow));

static_assert(__has_builtin(__builtin_usubl_overflow));

static_assert(__has_builtin(__builtin_usubll_overflow));

static_assert(__has_builtin(__builtin_va_arg));

static_assert(__has_builtin(__builtin_va_copy));

static_assert(__has_builtin(__builtin_va_end));

static_assert(__has_builtin(__sync_synchronize));
