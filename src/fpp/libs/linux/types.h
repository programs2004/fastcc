#ifndef TYPES_H
#define TYPES_H

#include <stdint.h>

#define u1(x) ((u1)(x))
#define zu(x) ((size_t)(x))
#define td(x) ((ptrdiff_t)(x))

#define i8(x) ((i8)(x))
#define u8(x) ((u8)(x))
#define i16(x) ((i16)(x))
#define u16(x) ((u16)(x))
#define i32(x) ((i32)(x))
#define u32(x) ((u32)(x))
#define i64(x) ((i64)(x))
#define u64(x) ((u64)(x))

#define f32(x) ((f32)(x))
#define f64(x) ((f64)(x))

typedef bool u1;
typedef int8_t i8;
typedef uint8_t u8;
typedef int16_t i16;
typedef uint16_t u16;
typedef int32_t i32;
typedef uint32_t u32;
typedef int64_t i64;
typedef uint64_t u64;

typedef float f32;
typedef double f64;

#endif
