// RUN: %cc -E -P %s

#ifndef __has_embed
#error __has_embed
#endif

#if !__has_embed("has_embed.valid.h")
#error __has_embed
#endif
