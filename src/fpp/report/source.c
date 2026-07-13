#include "source.h"

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

const struct SrcLoc BuiltinLoc = {
    .line = 0,
    .column = 0,
    .path = "<built-in>",
    .start = "",
};

extern char *realpath(const char *restrict name, char *restrict resolved);

void InitSrcLoc(struct SrcLoc *new, const char *path, const char *start)
{
    new->line = 1;
    new->column = 1;
    new->path = path;
    new->start = start;
}

void source_put(struct source_map *map, struct source *node)
{
    struct rb_node *parent = nullptr;
    struct rb_node **new = &map->sources.rb_node;

    while (*new) {
        parent = *new;
        struct source *data = rb_entry(*new, struct source, rb_node);

        int c = strcmp(node->path, data->path);
        if (c < 0)
            new = &(*new)->rb_left;
        else
            new = &(*new)->rb_right;
    }

    rb_link_node(&node->rb_node, parent, new);
    rb_insert_color(&node->rb_node, &map->sources);
}

struct source *source_get(struct source_map *map, const char *path)
{
    struct rb_node *node = map->sources.rb_node;

    while (node) {
        struct source *data = rb_entry(node, struct source, rb_node);

        int c = strcmp(path, data->path);
        if (c < 0)
            node = node->rb_left;
        else if (c > 0)
            node = node->rb_right;
        else
            return data;
    }

    return nullptr;
}

struct source *source_new(struct source_map *ctx, const char *path, const char *content)
{
    struct source *new = arena_bump(&ctx->arena, sizeof *new);
    new->path = path;
    new->content = (const unsigned char *)content;
    new->num_bytes = strlen(content);
    source_put(ctx, new);
    return new;
}

struct source *source_new_binary(struct source_map *ctx, const char *path, const unsigned char *content,
                                 size_t num_bytes)
{
    struct source *new = arena_bump(&ctx->arena, sizeof *new);
    new->path = path;
    new->content = content;
    new->num_bytes = num_bytes;
    return new;
}

struct source *source_from_stdin(struct source_map *ctx)
{
    size_t capacity = 4096;
    size_t num_bytes = 0;
    char *buf = arena_bump(&ctx->arena, capacity);

    size_t num_read;
    while ((num_read = fread(buf + num_bytes, 1, capacity - num_bytes - 2, stdin)) > 0) {
        num_bytes += num_read;

        if (num_bytes < capacity - 2)
            continue;

        capacity *= 2;
        char *new = arena_bump(&ctx->arena, capacity);

        memcpy(new, buf, num_bytes);
        buf = new;
    }

    if (num_bytes == 0 || buf[num_bytes - 1] != '\n') {
        buf[num_bytes++] = '\n';
    }

    buf[num_bytes] = '\0';
    return source_new(ctx, "<stdin>", buf);
}

struct source *source_from(struct source_map *ctx, const char *path)
{
    struct source *exist = source_get(ctx, path);
    if (exist)
        return exist;

    FILE *file = fopen(path, "r");
    if (!file)
        return nullptr;

    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return nullptr;
    }

    long filesize = ftell(file);
    if (filesize < 0) {
        fclose(file);
        return nullptr;
    }

    rewind(file);

    size_t num_bytes = filesize;
    char *buf = arena_bump(&ctx->arena, num_bytes + 2);

    size_t read_size = fread(buf, 1, num_bytes, file);
    fclose(file);

    if (read_size != num_bytes)
        return nullptr;

    if (num_bytes == 0 || buf[num_bytes - 1] != '\n') {
        buf[num_bytes++] = '\n';
    }

    buf[num_bytes] = '\0';
    return source_new(ctx, path, buf);
}

struct source *source_from_binary(struct source_map *ctx, const char *path, size_t num_bytes)
{
    FILE *file = fopen(path, "rb");
    if (!file)
        return nullptr;

    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return nullptr;
    }

    long filesize = ftell(file);
    if (filesize < 0) {
        fclose(file);
        return nullptr;
    }

    if (num_bytes > (size_t)filesize) {
        num_bytes = filesize;
    }

    unsigned char *buf = arena_bump(&ctx->arena, num_bytes + 1);
    rewind(file);

    size_t read_size = fread(buf, 1, num_bytes, file);
    fclose(file);

    if (read_size != num_bytes)
        return nullptr;

    buf[num_bytes] = '\0';
    return source_new_binary(ctx, path, buf, num_bytes);
}

void source_map_init(struct source_map *ctx)
{
    ctx->sources = RB_ROOT;
    arena_init(&ctx->arena);
    INIT_LIST_HEAD(&ctx->includes);
}

void source_map_dispose(struct source_map *ctx)
{
    arena_dispose(&ctx->arena);
}

static struct sv source_filename_dirname(struct sv path)
{
    for (size_t i = path.size; i > 0; i--) {
        const char *slash = &path.data[i - 1];
        if (*slash != '/')
            continue;

        if (slash == path.data)
            return sv("/");

        return sv_new(path.data, slash - path.data);
    }

    return sv(".");
}

static const char *source_filename_join(struct source_map *map, struct sv path, struct sv filename)
{
    if (sv_empty(path) || !sv_strcmp(path, sv("."))) {
        return sv_cstr(&map->arena, filename);
    }

    size_t len_path = path.size;
    size_t len_filename = filename.size;

    bool is_root = !sv_strcmp(path, sv("/"));
    char *fullpath = arena_bump(&map->arena, len_path + !is_root + len_filename + 1);

    memcpy(fullpath, path.data, len_path);
    if (!is_root) {
        fullpath[len_path++] = '/';
    }

    memcpy(fullpath + len_path, filename.data, len_filename);
    fullpath[len_path + len_filename] = '\0';

    return fullpath;
}

static bool path_contains(struct sv path, struct sv dir)
{
    if (path.size < dir.size)
        return false;

    if (strncmp(path.data, dir.data, dir.size) != 0)
        return false;

    if (path.size == dir.size)
        return true;

    return path.data[dir.size] == '/';
}

struct sv sv_realpath(struct arena *arena, const char *path)
{
    char *new = realpath(path, nullptr);
    if (!new)
        return sv("");

    char *dup = arena_strdup(arena, new);
    free(new);

    return sv_from(dup);
}

const char *source_map_fullpath(struct source_map *map, struct sv filename, struct SrcLoc current, bool is_system,
                                bool include_next)
{
    struct stat buf;
    struct sv real = sv_realpath(&map->arena, current.path);

    if (!is_system && !include_next) {
        struct sv dir = source_filename_dirname(real);
        const char *path = source_filename_join(map, dir, filename);

        if (!stat(path, &buf))
            return path;
    }

    if (list_empty(&map->includes))
        return nullptr;

    auto item = list_first_entry(&map->includes, struct include_path, node);

    if (include_next) {
        while (!list_entry_is_head(item, &map->includes, node)) {
            if (path_contains(real, item->path)) {
                item = list_next_entry(item, node);
                break;
            }

            item = list_next_entry(item, node);
        }
    }

    while (!list_entry_is_head(item, &map->includes, node)) {
        const char *path = source_filename_join(map, item->path, filename);
        if (!stat(path, &buf))
            return path;

        item = list_next_entry(item, node);
    }

    return nullptr;
}

time_t source_mtime(struct arena *arena, struct sv path)
{
    const char *dup = sv_cstr(arena, path);

    struct stat st;
    if (stat(dup, &st) == 0) {
        return st.st_mtime;
    }

    return time(nullptr);
}

bool source_is_system(struct source_map *map, const char *path)
{
    struct sv real = sv_realpath(&map->arena, path);

    struct include_path *it;
    list_for_each_entry (it, &map->includes, node) {
        if (it->is_system && path_contains(real, it->path))
            return true;
    }

    return false;
}
