// RUN: %cc -E -P %s

#ifndef __has_include
#error __has_include
#endif

#if !__has_include("has_include.valid.h")
#error __has_include
#endif
