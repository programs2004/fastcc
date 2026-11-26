#ifndef SOURCE_H
#define SOURCE_H

#include "sv.h"

#include "linux/hashtable.h"
#include "linux/list.h"

#include <time.h>

struct SrcLoc {
    size_t line;
    size_t column;
    const char *path;
    const char *start;
};

extern const struct SrcLoc BuiltinLoc;

void InitSrcLoc(struct SrcLoc *ctx, const char *path, const char *start);

struct include_path {
    bool is_quote;
    bool is_system;
    struct sv path;
    struct list_head node;
};

struct sv sv_realpath(struct arena *arena, const char *path);

struct source_map {
    struct arena arena;
    struct list_head includes;
    DECLARE_HASHTABLE(sources, 8);
};

void source_map_init(struct source_map *ctx);

void source_map_dispose(struct source_map *ctx);

const char *source_map_fullpath(struct source_map *ctx, struct sv filename, struct SrcLoc current, bool is_system,
                                bool include_next);

struct source {
    const char *path;
    size_t num_bytes;
    const unsigned char *content;
    struct list_head node;
    struct hlist_node hnode;
};

time_t source_mtime(struct arena *arena, struct sv path);

bool source_is_system(struct source_map *ctx, const char *path);

struct source *source_new(struct source_map *ctx, const char *path, const char *content, size_t num_bytes);

struct source *source_new_binary(struct source_map *ctx, const char *path, const unsigned char *content,
                                 size_t num_bytes);

struct source *source_from(struct source_map *ctx, const char *path);

struct source *source_from_stdin(struct source_map *ctx);

struct source *source_from_binary(struct source_map *ctx, const char *path, size_t num_bytes);

void source_put(struct source_map *ctx, struct source *node);

struct source *source_get(struct source_map *ctx, const char *path);

#endif
