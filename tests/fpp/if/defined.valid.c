// RUN: %cc -E -P %s

#define A

#if !defined A
#error defined A
#endif

#if defined B
#error defined B
#endif
