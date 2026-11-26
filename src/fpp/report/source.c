#include "source.h"

#include "linux/minmax.h"
#include "linux/stringhash.h"

#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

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
    u32 hash = full_name_hash(nullptr, node->path, strlen(node->path));
    hash_add(map->sources, &node->hnode, hash);
}

struct source *source_get(struct source_map *map, const char *path)
{
    u32 hash = full_name_hash(nullptr, path, strlen(path));

    struct source *it;
    hash_for_each_possible (map->sources, it, hnode, hash) {
        if (!strcmp(it->path, path))
            return it;
    }

    return nullptr;
}

struct source *source_new(struct source_map *ctx, const char *path, const char *content, size_t num_bytes)
{
    struct source *new = arena_bump(&ctx->arena, sizeof *new);
    new->path = path;
    new->content = (const unsigned char *)content;
    new->num_bytes = num_bytes;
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

    ssize_t num_read;
    while ((num_read = read(STDIN_FILENO, buf + num_bytes, capacity - num_bytes - 2)) > 0) {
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
    return source_new(ctx, "<stdin>", buf, num_bytes);
}

static unsigned char *source_read(struct source_map *ctx, const char *path, size_t *num_bytes)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return nullptr;

    struct stat st;
    if (fstat(fd, &st) != 0) {
        close(fd);
        return nullptr;
    }

    *num_bytes = min(zu(st.st_size), *num_bytes);
    unsigned char *buf = arena_bump(&ctx->arena, *num_bytes + 2);

    size_t offset = 0;
    while (offset < *num_bytes) {
        ssize_t num_read = read(fd, buf + offset, *num_bytes - offset);
        if (num_read <= 0)
            break;

        offset += num_read;
    }

    close(fd);
    return buf;
}

struct source *source_from(struct source_map *ctx, const char *path)
{
    struct source *exist = source_get(ctx, path);
    if (exist)
        return exist;

    size_t num_bytes = zu(-1);
    char *buf = (char *)source_read(ctx, path, &num_bytes);

    if (!buf)
        return nullptr;

    if (num_bytes == 0 || buf[num_bytes - 1] != '\n') {
        buf[num_bytes++] = '\n';
    }

    buf[num_bytes] = '\0';
    return source_new(ctx, path, buf, num_bytes);
}

struct source *source_from_binary(struct source_map *ctx, const char *path, size_t num_bytes)
{
    unsigned char *buf = source_read(ctx, path, &num_bytes);
    if (!buf)
        return nullptr;

    buf[num_bytes] = '\0';
    return source_new_binary(ctx, path, buf, num_bytes);
}

void source_map_init(struct source_map *ctx)
{
    hash_init(ctx->sources);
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
    struct sv real = sv_realpath(&map->arena, current.path);
    if (!is_system && !include_next) {
        struct sv dir = source_filename_dirname(real);
        const char *path = source_filename_join(map, dir, filename);

        if (!access(path, F_OK))
            return path;
    }

    auto it = list_entry(&map->includes, struct include_path, node);
    if (include_next) {
        list_for_each_entry_continue (it, &map->includes, node) {
            if (path_contains(real, it->path))
                break;
        }
    }

    list_for_each_entry_continue (it, &map->includes, node) {
        if (is_system && it->is_quote)
            continue;

        const char *path = source_filename_join(map, it->path, filename);
        if (!access(path, F_OK))
            return path;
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
