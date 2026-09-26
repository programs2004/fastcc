#ifndef TYPES_H
#define TYPES_H

#include <stdint.h>

#define f32(x) ((f32)(x))
#define f64(x) ((f64)(x))

#define s8(x) ((s8)(x))
#define s16(x) ((s16)(x))
#define s32(x) ((s32)(x))
#define s64(x) ((s64)(x))

#define u1(x) ((u1)(x))
#define u8(x) ((u8)(x))
#define u16(x) ((u16)(x))
#define u32(x) ((u32)(x))
#define u64(x) ((u64)(x))

#define zu(x) ((size_t)(x))
#define zd(x) ((ssize_t)(x))
#define jd(x) ((intmax_t)(x))
#define ju(x) ((uintmax_t)(x))
#define td(x) ((ptrdiff_t)(x))

typedef float f32;
typedef double f64;

typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;

typedef bool u1;
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

#endif
