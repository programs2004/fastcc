// RUN: %cc -E -P %s

#ifndef __has_c_attribute
#error __has_c_attribute
#endif

#if __has_c_attribute(not_exist)
#error not_exist
#endif

#if !__has_c_attribute(deprecated)
#error deprecated
#endif

#if !__has_c_attribute(fallthrough)
#error fallthrough
#endif

#if !__has_c_attribute(maybe_unused)
#error maybe_unused
#endif

#if !__has_c_attribute(nodiscard)
#error nodiscard
#endif

#if !__has_c_attribute(noreturn)
#error noreturn
#endif

#if !__has_c_attribute(_Noreturn)
#error _Noreturn
#endif

#if !__has_c_attribute(unsequenced)
#error unsequenced
#endif

#if !__has_c_attribute(reproducible)
#error reproducible
#endif
