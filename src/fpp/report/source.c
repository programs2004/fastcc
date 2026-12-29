#include "source.h"

#include "linux/minmax.h"
#include "linux/stringhash.h"

#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

const struct SrcLoc BuiltinLoc = {
    .line = 0,
    .column = 0,
    .path = "<built-in>",
    .start = "",
};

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

struct source *source_new(struct source_map *ctx, const char *path, const char *content, size_t num_bytes,
                          bool is_system)
{
    struct source *new = arena_bump(&ctx->arena, sizeof *new);
    new->path = path;
    new->guard = nullptr;
    new->content = (const unsigned char *)content;
    new->is_system = is_system;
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
    return source_new(ctx, "<stdin>", buf, num_bytes, false);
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

struct source *source_from(struct source_map *ctx, const char *path, bool is_system)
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
    return source_new(ctx, path, buf, num_bytes, is_system);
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
    hash_init(ctx->lookups);
    hash_init(ctx->sources);
    hash_init(ctx->subdirs);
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

struct include_subdir {
    bool exists;
    struct sv name;
    struct include_path *dir;
    struct hlist_node hnode;
};

static bool source_map_has_subdir(struct source_map *map, struct include_path *dir, struct sv name)
{
    u32 hash = full_name_hash(dir, name.data, name.size);

    struct include_subdir *it;
    hash_for_each_possible (map->subdirs, it, hnode, hash) {
        if (it->dir == dir && !sv_strcmp(it->name, name))
            return it->exists;
    }

    struct include_subdir *new = arena_bump(&map->arena, sizeof *new);
    new->dir = dir;
    new->name = sv_strdup(&map->arena, name);

    const char *path = source_filename_join(map, dir->path, name);
    new->exists = !access(path, F_OK);

    hash_add(map->subdirs, &new->hnode, hash);
    return new->exists;
}

static const char *source_map_search(struct source_map *map, struct sv filename, bool system, struct include_path **dir)
{
    struct sv subdir = source_filename_dirname(filename);

    struct include_path *it = list_prepare_entry(*dir, &map->includes, node);
    list_for_each_entry_continue (it, &map->includes, node) {
        if (!*dir && system && it->is_quote)
            continue;

        if (!source_map_has_subdir(map, it, subdir))
            continue;

        const char *path = source_filename_join(map, it->path, filename);
        if (!access(path, F_OK)) {
            *dir = it;
            return path;
        }
    }

    return nullptr;
}

struct include_lookup {
    bool system;
    const char *path;
    struct sv filename;
    struct include_path *dir;
    struct include_path *prev;
    struct hlist_node hnode;
};

const char *source_map_fullpath(struct source_map *map, struct sv filename, struct SrcLoc current, bool is_system,
                                struct include_path **dir)
{
    struct include_path *prev = *dir;
    if (!prev && !is_system) {
        struct sv base = source_filename_dirname(sv_from(current.path));
        const char *path = source_filename_join(map, base, filename);

        if (!access(path, F_OK))
            return path;
    }

    u32 hash = full_name_hash(prev, filename.data, filename.size);

    struct include_lookup *it;
    hash_for_each_possible (map->lookups, it, hnode, hash) {
        if (it->prev == prev && it->system == is_system && !sv_strcmp(it->filename, filename)) {
            *dir = it->dir;
            return it->path;
        }
    }

    const char *path = source_map_search(map, filename, is_system, dir);
    if (!path)
        return nullptr;

    struct include_lookup *new = arena_bump(&map->arena, sizeof *new);
    new->filename = sv_strdup(&map->arena, filename);
    new->dir = *dir;
    new->path = path;
    new->prev = prev;
    new->system = is_system;

    hash_add(map->lookups, &new->hnode, hash);
    return path;
}

bool source_is_system(struct source_map *map, const char *path)
{
    struct source *source = source_get(map, path);
    return source && source->is_system;
}
