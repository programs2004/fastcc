// RUN: %cpp %s

#ifndef __has_builtin
#error __has_builtin
#endif

#if !__has_builtin(__atomic_load_n)
#error __atomic_load_n
#endif

#if !__has_builtin(__atomic_store_n)
#error __atomic_store_n
#endif

#if !__has_builtin(__builtin___memccpy_chk)
#error __builtin___memccpy_chk
#endif

#if !__has_builtin(__builtin___memcpy_chk)
#error __builtin___memcpy_chk
#endif

#if !__has_builtin(__builtin___memmove_chk)
#error __builtin___memmove_chk
#endif

#if !__has_builtin(__builtin___memset_chk)
#error __builtin___memset_chk
#endif

#if !__has_builtin(__builtin___snprintf_chk)
#error __builtin___snprintf_chk
#endif

#if !__has_builtin(__builtin___sprintf_chk)
#error __builtin___sprintf_chk
#endif

#if !__has_builtin(__builtin___stpcpy_chk)
#error __builtin___stpcpy_chk
#endif

#if !__has_builtin(__builtin___stpncpy_chk)
#error __builtin___stpncpy_chk
#endif

#if !__has_builtin(__builtin___strcat_chk)
#error __builtin___strcat_chk
#endif

#if !__has_builtin(__builtin___strcpy_chk)
#error __builtin___strcpy_chk
#endif

#if !__has_builtin(__builtin___strlcat_chk)
#error __builtin___strlcat_chk
#endif

#if !__has_builtin(__builtin___strlcpy_chk)
#error __builtin___strlcpy_chk
#endif

#if !__has_builtin(__builtin___strncat_chk)
#error __builtin___strncat_chk
#endif

#if !__has_builtin(__builtin___strncpy_chk)
#error __builtin___strncpy_chk
#endif

#if !__has_builtin(__builtin___vsnprintf_chk)
#error __builtin___vsnprintf_chk
#endif

#if !__has_builtin(__builtin___vsprintf_chk)
#error __builtin___vsprintf_chk
#endif

#if !__has_builtin(__builtin_acosf)
#error __builtin_acosf
#endif

#if !__has_builtin(__builtin_acos)
#error __builtin_acos
#endif

#if !__has_builtin(__builtin_acosl)
#error __builtin_acosl
#endif

#if !__has_builtin(__builtin_acoshf)
#error __builtin_acoshf
#endif

#if !__has_builtin(__builtin_acosh)
#error __builtin_acosh
#endif

#if !__has_builtin(__builtin_acoshl)
#error __builtin_acoshl
#endif

#if !__has_builtin(__builtin_addcb)
#error __builtin_addcb
#endif

#if !__has_builtin(__builtin_addcs)
#error __builtin_addcs
#endif

#if !__has_builtin(__builtin_addc)
#error __builtin_addc
#endif

#if !__has_builtin(__builtin_addcl)
#error __builtin_addcl
#endif

#if !__has_builtin(__builtin_addcll)
#error __builtin_addcll
#endif

#if !__has_builtin(__builtin_asinf)
#error __builtin_asinf
#endif

#if !__has_builtin(__builtin_asin)
#error __builtin_asin
#endif

#if !__has_builtin(__builtin_asinl)
#error __builtin_asinl
#endif

#if !__has_builtin(__builtin_asinhf)
#error __builtin_asinhf
#endif

#if !__has_builtin(__builtin_asinh)
#error __builtin_asinh
#endif

#if !__has_builtin(__builtin_asinhl)
#error __builtin_asinhl
#endif

#if !__has_builtin(__builtin_atanf)
#error __builtin_atanf
#endif

#if !__has_builtin(__builtin_atan)
#error __builtin_atan
#endif

#if !__has_builtin(__builtin_atanl)
#error __builtin_atanl
#endif

#if !__has_builtin(__builtin_atan2f)
#error __builtin_atan2f
#endif

#if !__has_builtin(__builtin_atan2)
#error __builtin_atan2
#endif

#if !__has_builtin(__builtin_atan2l)
#error __builtin_atan2l
#endif

#if !__has_builtin(__builtin_atanhf)
#error __builtin_atanhf
#endif

#if !__has_builtin(__builtin_atanh)
#error __builtin_atanh
#endif

#if !__has_builtin(__builtin_atanhl)
#error __builtin_atanhl
#endif

#if !__has_builtin(__builtin_assume)
#error __builtin_assume
#endif

#if !__has_builtin(__builtin_bitreverse8)
#error __builtin_bitreverse8
#endif

#if !__has_builtin(__builtin_bitreverse16)
#error __builtin_bitreverse16
#endif

#if !__has_builtin(__builtin_bitreverse32)
#error __builtin_bitreverse32
#endif

#if !__has_builtin(__builtin_bitreverse64)
#error __builtin_bitreverse64
#endif

#if !__has_builtin(__builtin_bswap16)
#error __builtin_bswap16
#endif

#if !__has_builtin(__builtin_bswap32)
#error __builtin_bswap32
#endif

#if !__has_builtin(__builtin_bswap64)
#error __builtin_bswap64
#endif

#if !__has_builtin(__builtin_c23_va_start)
#error __builtin_c23_va_start
#endif

#if !__has_builtin(__builtin_cosf)
#error __builtin_cosf
#endif

#if !__has_builtin(__builtin_cos)
#error __builtin_cos
#endif

#if !__has_builtin(__builtin_cosl)
#error __builtin_cosl
#endif

#if !__has_builtin(__builtin_coshf)
#error __builtin_coshf
#endif

#if !__has_builtin(__builtin_cosh)
#error __builtin_cosh
#endif

#if !__has_builtin(__builtin_coshl)
#error __builtin_coshl
#endif

#if !__has_builtin(__builtin_ceil)
#error __builtin_ceil
#endif

#if !__has_builtin(__builtin_clrsb)
#error __builtin_clrsb
#endif

#if !__has_builtin(__builtin_clrsbl)
#error __builtin_clrsbl
#endif

#if !__has_builtin(__builtin_clrsbll)
#error __builtin_clrsbll
#endif

#if !__has_builtin(__builtin_clzs)
#error __builtin_clzs
#endif

#if !__has_builtin(__builtin_clz)
#error __builtin_clz
#endif

#if !__has_builtin(__builtin_clzl)
#error __builtin_clzl
#endif

#if !__has_builtin(__builtin_clzll)
#error __builtin_clzll
#endif

#if !__has_builtin(__builtin_clzg)
#error __builtin_clzg
#endif

#if !__has_builtin(__builtin_ctzs)
#error __builtin_ctzs
#endif

#if !__has_builtin(__builtin_ctz)
#error __builtin_ctz
#endif

#if !__has_builtin(__builtin_ctzl)
#error __builtin_ctzl
#endif

#if !__has_builtin(__builtin_ctzll)
#error __builtin_ctzll
#endif

#if !__has_builtin(__builtin_ctzg)
#error __builtin_ctzg
#endif

#if !__has_builtin(__builtin_fabsf)
#error __builtin_fabsf
#endif

#if !__has_builtin(__builtin_fabs)
#error __builtin_fabs
#endif

#if !__has_builtin(__builtin_fabsl)
#error __builtin_fabsl
#endif

#if !__has_builtin(__builtin_ffs)
#error __builtin_ffs
#endif

#if !__has_builtin(__builtin_ffsl)
#error __builtin_ffsl
#endif

#if !__has_builtin(__builtin_ffsll)
#error __builtin_ffsll
#endif

#if !__has_builtin(__builtin_floorf)
#error __builtin_floorf
#endif

#if !__has_builtin(__builtin_floor)
#error __builtin_floor
#endif

#if !__has_builtin(__builtin_floorl)
#error __builtin_floorl
#endif

#if !__has_builtin(__builtin_fmaxf)
#error __builtin_fmaxf
#endif

#if !__has_builtin(__builtin_fmax)
#error __builtin_fmax
#endif

#if !__has_builtin(__builtin_fmaxl)
#error __builtin_fmaxl
#endif

#if !__has_builtin(__builtin_fminf)
#error __builtin_fminf
#endif

#if !__has_builtin(__builtin_fmin)
#error __builtin_fmin
#endif

#if !__has_builtin(__builtin_fminl)
#error __builtin_fminl
#endif

#if !__has_builtin(__builtin_huge_valf)
#error __builtin_huge_valf
#endif

#if !__has_builtin(__builtin_huge_val)
#error __builtin_huge_val
#endif

#if !__has_builtin(__builtin_huge_vall)
#error __builtin_huge_vall
#endif

#if !__has_builtin(__builtin_inff)
#error __builtin_inff
#endif

#if !__has_builtin(__builtin_inf)
#error __builtin_inf
#endif

#if !__has_builtin(__builtin_infl)
#error __builtin_infl
#endif

#if !__has_builtin(__builtin_memcpy)
#error __builtin_memcpy
#endif

#if !__has_builtin(__builtin_memset)
#error __builtin_memset
#endif

#if !__has_builtin(__builtin_nanf)
#error __builtin_nanf
#endif

#if !__has_builtin(__builtin_nan)
#error __builtin_nan
#endif

#if !__has_builtin(__builtin_nanl)
#error __builtin_nanl
#endif

#if !__has_builtin(__builtin_nansf)
#error __builtin_nansf
#endif

#if !__has_builtin(__builtin_nans)
#error __builtin_nans
#endif

#if !__has_builtin(__builtin_nansl)
#error __builtin_nansl
#endif

#if !__has_builtin(__builtin_object_size)
#error __builtin_object_size
#endif

#if !__has_builtin(__builtin_offsetof)
#error __builtin_offsetof
#endif

#if !__has_builtin(__builtin_parity)
#error __builtin_parity
#endif

#if !__has_builtin(__builtin_parityl)
#error __builtin_parityl
#endif

#if !__has_builtin(__builtin_parityll)
#error __builtin_parityll
#endif

#if !__has_builtin(__builtin_popcount)
#error __builtin_popcount
#endif

#if !__has_builtin(__builtin_popcountl)
#error __builtin_popcountl
#endif

#if !__has_builtin(__builtin_popcountll)
#error __builtin_popcountll
#endif

#if !__has_builtin(__builtin_popcountg)
#error __builtin_popcountg
#endif

#if !__has_builtin(__builtin_rotateleft8)
#error __builtin_rotateleft8
#endif

#if !__has_builtin(__builtin_rotateleft16)
#error __builtin_rotateleft16
#endif

#if !__has_builtin(__builtin_rotateleft32)
#error __builtin_rotateleft32
#endif

#if !__has_builtin(__builtin_rotateleft64)
#error __builtin_rotateleft64
#endif

#if !__has_builtin(__builtin_rotateright8)
#error __builtin_rotateright8
#endif

#if !__has_builtin(__builtin_rotateright16)
#error __builtin_rotateright16
#endif

#if !__has_builtin(__builtin_rotateright32)
#error __builtin_rotateright32
#endif

#if !__has_builtin(__builtin_rotateright64)
#error __builtin_rotateright64
#endif

#if !__has_builtin(__builtin_sadd_overflow)
#error __builtin_sadd_overflow
#endif

#if !__has_builtin(__builtin_saddl_overflow)
#error __builtin_saddl_overflow
#endif

#if !__has_builtin(__builtin_saddll_overflow)
#error __builtin_saddll_overflow
#endif

#if !__has_builtin(__builtin_sinf)
#error __builtin_sinf
#endif

#if !__has_builtin(__builtin_sin)
#error __builtin_sin
#endif

#if !__has_builtin(__builtin_sinl)
#error __builtin_sinl
#endif

#if !__has_builtin(__builtin_sincosf)
#error __builtin_sincosf
#endif

#if !__has_builtin(__builtin_sincos)
#error __builtin_sincos
#endif

#if !__has_builtin(__builtin_sincosl)
#error __builtin_sincosl
#endif

#if !__has_builtin(__builtin_sincospif)
#error __builtin_sincospif
#endif

#if !__has_builtin(__builtin_sincospi)
#error __builtin_sincospi
#endif

#if !__has_builtin(__builtin_sincospil)
#error __builtin_sincospil
#endif

#if !__has_builtin(__builtin_sinhf)
#error __builtin_sinhf
#endif

#if !__has_builtin(__builtin_sinh)
#error __builtin_sinh
#endif

#if !__has_builtin(__builtin_sinhl)
#error __builtin_sinhl
#endif

#if !__has_builtin(__builtin_smul_overflow)
#error __builtin_smul_overflow
#endif

#if !__has_builtin(__builtin_smull_overflow)
#error __builtin_smull_overflow
#endif

#if !__has_builtin(__builtin_smulll_overflow)
#error __builtin_smulll_overflow
#endif

#if !__has_builtin(__builtin_ssub_overflow)
#error __builtin_ssub_overflow
#endif

#if !__has_builtin(__builtin_ssubl_overflow)
#error __builtin_ssubl_overflow
#endif

#if !__has_builtin(__builtin_ssubll_overflow)
#error __builtin_ssubll_overflow
#endif

#if !__has_builtin(__builtin_subcb)
#error __builtin_subcb
#endif

#if !__has_builtin(__builtin_subcs)
#error __builtin_subcs
#endif

#if !__has_builtin(__builtin_subc)
#error __builtin_subc
#endif

#if !__has_builtin(__builtin_subcl)
#error __builtin_subcl
#endif

#if !__has_builtin(__builtin_subcll)
#error __builtin_subcll
#endif

#if !__has_builtin(__builtin_tanf)
#error __builtin_tanf
#endif

#if !__has_builtin(__builtin_tan)
#error __builtin_tan
#endif

#if !__has_builtin(__builtin_tanl)
#error __builtin_tanl
#endif

#if !__has_builtin(__builtin_tanhf)
#error __builtin_tanhf
#endif

#if !__has_builtin(__builtin_tanh)
#error __builtin_tanh
#endif

#if !__has_builtin(__builtin_tanhl)
#error __builtin_tanhl
#endif

#if !__has_builtin(__builtin_uadd_overflow)
#error __builtin_uadd_overflow
#endif

#if !__has_builtin(__builtin_uaddl_overflow)
#error __builtin_uaddl_overflow
#endif

#if !__has_builtin(__builtin_uaddll_overflow)
#error __builtin_uaddll_overflow
#endif

#if !__has_builtin(__builtin_umul_overflow)
#error __builtin_umul_overflow
#endif

#if !__has_builtin(__builtin_umull_overflow)
#error __builtin_umull_overflow
#endif

#if !__has_builtin(__builtin_umulll_overflow)
#error __builtin_umulll_overflow
#endif

#if !__has_builtin(__builtin_unreachable)
#error __builtin_unreachable
#endif

#if !__has_builtin(__builtin_usub_overflow)
#error __builtin_usub_overflow
#endif

#if !__has_builtin(__builtin_usubl_overflow)
#error __builtin_usubl_overflow
#endif

#if !__has_builtin(__builtin_usubll_overflow)
#error __builtin_usubll_overflow
#endif

#if !__has_builtin(__builtin_va_arg)
#error __builtin_va_arg
#endif

#if !__has_builtin(__builtin_va_copy)
#error __builtin_va_copy
#endif

#if !__has_builtin(__builtin_va_end)
#error __builtin_va_end
#endif

#if !__has_builtin(__sync_synchronize)
#error __sync_synchronize
#endif
