#include "pav_undo.h"

#include "pav_icon.h"
#include "pav_platform.h"
#include "pavillion.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UNDO_RAW_MAX (1024 * 1024)
#define UNDO_FILE_MAX 30

static int id_ok(const char *id) {
    size_t n;
    size_t i;

    if (id == NULL) {
        return 0;
    }
    n = strlen(id);
    if (n < 1 || n > 64) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        char c = id[i];

        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' ||
              c == '-')) {
            return 0;
        }
    }
    return 1;
}

static int undo_dir(char *out, size_t len) {
    PavConfigLoad *load = pav_core_load();
    char parent[4096];

    if (load == NULL || load->profile == NULL || load->profile->resolved_storage[0] == '\0') {
        return -1;
    }
    if (pav_path_parent(parent, sizeof(parent), load->profile->resolved_storage) != 0) {
        return -1;
    }
    return pav_path_join(out, len, parent, "undo");
}

struct undo_count {
    int n;
    int exists;
    const char *id;
};

static int undo_visit(const char *name, void *user) {
    struct undo_count *ctx = user;

    ctx->n += 1;
    if (ctx->id != NULL && strcmp(name, ctx->id) == 0) {
        ctx->exists = 1;
    }
    return 0;
}

static int undo_count_files(const char *dir, const char *id, struct undo_count *ctx) {
    ctx->n = 0;
    ctx->exists = 0;
    ctx->id = id;
    if (!pav_is_dir(dir)) {
        return 0;
    }
    return pav_dir_each(dir, undo_visit, ctx);
}

static int key_allowed(const char *key, const char *const *allowed) {
    size_t i;

    for (i = 0; allowed[i] != NULL; i++) {
        if (strcmp(key, allowed[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

static int reject_unknown(json_t *args, const char *const *allowed, PavError *err) {
    const char *key;
    json_t *value;
    char buf[96];

    json_object_foreach(args, key, value) {
        if (key_allowed(key, allowed)) {
            continue;
        }
        snprintf(buf, sizeof(buf), "unknown argument %s", key);
        pav_error_set(err, "bad_args", buf, 0);
        return -1;
    }
    return 0;
}

static char *b64_encode(const void *data, size_t n) {
    static const char tab[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const unsigned char *p = data;
    size_t out_n = 4 * ((n + 2) / 3);
    char *out;
    size_t i;
    size_t o = 0;

    out = malloc(out_n + 1);
    if (out == NULL) {
        return NULL;
    }
    for (i = 0; i < n; i += 3) {
        unsigned int v = (unsigned int)p[i] << 16;
        int rem = (int)(n - i);

        if (rem > 1) {
            v |= (unsigned int)p[i + 1] << 8;
        }
        if (rem > 2) {
            v |= (unsigned int)p[i + 2];
        }
        out[o++] = tab[(v >> 18) & 63];
        out[o++] = tab[(v >> 12) & 63];
        out[o++] = rem > 1 ? tab[(v >> 6) & 63] : '=';
        out[o++] = rem > 2 ? tab[v & 63] : '=';
    }
    out[o] = '\0';
    return out;
}

static int undo_path(char *out, size_t len, const char *id, PavError *err) {
    char dir[4096];
    const PavPlatform *platform;

    if (undo_dir(dir, sizeof(dir)) != 0) {
        pav_error_set(err, "not_ready", "profile is not ready", 0);
        return -1;
    }
    platform = pav_platform();
    if (platform == NULL || platform->mkdir_private == NULL || platform->write_private == NULL) {
        pav_error_set(err, "internal", "platform is missing", 0);
        return -1;
    }
    if (platform->mkdir_private(dir) != 0) {
        pav_error_set(err, "internal", "cannot store that edit", 0);
        return -1;
    }
    if (pav_path_join(out, len, dir, id) != 0) {
        pav_error_set(err, "internal", "cannot store that edit", 0);
        return -1;
    }
    return 0;
}

int pav_cmd_undo_put(json_t *args, json_t **data, PavError *err) {
    const char *id;
    const char *b64;
    unsigned char *raw = NULL;
    size_t n = 0;
    char path[4096];
    char dir[4096];
    struct undo_count count;
    const PavPlatform *platform;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (!json_is_object(args)) {
        pav_error_set(err, "bad_args", "undo.put requires id and base64", 0);
        return -1;
    }
    if (reject_unknown(args, (const char *const[]){"id", "base64", NULL}, err) != 0) {
        return -1;
    }
    id = json_string_value(json_object_get(args, "id"));
    b64 = json_string_value(json_object_get(args, "base64"));
    if (!id_ok(id) || b64 == NULL) {
        pav_error_set(err, "bad_args", "id and base64 are required", 0);
        return -1;
    }
    if (strlen(b64) != json_string_length(json_object_get(args, "base64"))) {
        pav_error_set(err, "bad_args", "base64 must not contain NUL", 0);
        return -1;
    }
    if (strlen(b64) > (UNDO_RAW_MAX / 3) * 4 + 8) {
        pav_error_set(err, "too_large", "an undo file is at most 1 MB", 0);
        return -1;
    }
    if (undo_dir(dir, sizeof(dir)) != 0) {
        pav_error_set(err, "not_ready", "profile is not ready", 0);
        return -1;
    }
    if (undo_count_files(dir, id, &count) != 0) {
        pav_error_set(err, "internal", "cannot store that edit", 0);
        return -1;
    }
    if (!count.exists && count.n >= UNDO_FILE_MAX) {
        pav_error_set(err, "too_large", "undo holds 30 files", 0);
        return -1;
    }
    raw = pav_b64_decode(b64, &n);
    if (raw == NULL) {
        pav_error_set(err, "bad_args", "base64 is not valid", 0);
        return -1;
    }
    if (n == 0) {
        free(raw);
        pav_error_set(err, "bad_args", "the file is empty", 0);
        return -1;
    }
    if (n > UNDO_RAW_MAX) {
        free(raw);
        pav_error_set(err, "too_large", "an undo file is at most 1 MB", 0);
        return -1;
    }
    if (undo_path(path, sizeof(path), id, err) != 0) {
        free(raw);
        return -1;
    }
    platform = pav_platform();
    if (platform->write_private(path, raw, n) != 0) {
        free(raw);
        pav_log("undo", PAV_WARN, 1, "write failed: %s", id);
        pav_error_set(err, "internal", "cannot store that edit", 0);
        return -1;
    }
    free(raw);
    *data = json_pack("{s:s}", "id", id);
    if (*data == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    return 0;
}

int pav_cmd_undo_get(json_t *args, json_t **data, PavError *err) {
    const char *id;
    char path[4096];
    char dir[4096];
    int64_t size;
    FILE *fp;
    unsigned char *raw;
    size_t n = 0;
    char *encoded;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (!json_is_object(args)) {
        pav_error_set(err, "bad_args", "undo.get requires id", 0);
        return -1;
    }
    if (reject_unknown(args, (const char *const[]){"id", NULL}, err) != 0) {
        return -1;
    }
    id = json_string_value(json_object_get(args, "id"));
    if (!id_ok(id)) {
        pav_error_set(err, "bad_args", "id is required", 0);
        return -1;
    }
    if (undo_dir(dir, sizeof(dir)) != 0) {
        pav_error_set(err, "not_ready", "profile is not ready", 0);
        return -1;
    }
    if (pav_path_join(path, sizeof(path), dir, id) != 0) {
        pav_error_set(err, "internal", "cannot read that edit", 0);
        return -1;
    }
    size = pav_file_size(path);
    if (size < 0) {
        pav_error_set(err, "not_found", "that edit is gone", 0);
        return -1;
    }
    if (size == 0 || size > UNDO_RAW_MAX) {
        pav_error_set(err, "too_large", "an undo file is at most 1 MB", 0);
        return -1;
    }
    fp = fopen(path, "rb");
    if (fp == NULL) {
        pav_error_set(err, "internal", "cannot read that edit", 0);
        return -1;
    }
    raw = malloc((size_t)size);
    if (raw == NULL) {
        fclose(fp);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    n = fread(raw, 1, (size_t)size, fp);
    fclose(fp);
    if (n != (size_t)size) {
        free(raw);
        pav_error_set(err, "internal", "cannot read that edit", 0);
        return -1;
    }
    encoded = b64_encode(raw, n);
    free(raw);
    if (encoded == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    *data = json_pack("{s:s}", "base64", encoded);
    free(encoded);
    if (*data == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    return 0;
}

int pav_cmd_undo_drop(json_t *args, json_t **data, PavError *err) {
    json_t *ids;
    size_t i;
    size_t n;
    int dropped = 0;
    char dir[4096];
    char path[4096];

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (!json_is_object(args)) {
        pav_error_set(err, "bad_args", "undo.drop requires ids", 0);
        return -1;
    }
    if (reject_unknown(args, (const char *const[]){"ids", NULL}, err) != 0) {
        return -1;
    }
    ids = json_object_get(args, "ids");
    if (!json_is_array(ids)) {
        pav_error_set(err, "bad_args", "ids is required", 0);
        return -1;
    }
    n = json_array_size(ids);
    if (n < 1 || n > UNDO_FILE_MAX) {
        pav_error_set(err, "bad_args", "ids holds 1 to 30 ids", 0);
        return -1;
    }
    if (undo_dir(dir, sizeof(dir)) != 0) {
        pav_error_set(err, "not_ready", "profile is not ready", 0);
        return -1;
    }
    for (i = 0; i < n; i++) {
        const char *id = json_string_value(json_array_get(ids, i));

        if (!id_ok(id)) {
            pav_error_set(err, "bad_args", "id is required", 0);
            return -1;
        }
        if (pav_path_join(path, sizeof(path), dir, id) != 0) {
            pav_error_set(err, "internal", "cannot drop that edit", 0);
            return -1;
        }
        if (pav_file_size(path) < 0) {
            continue;
        }
        if (remove(path) != 0 && errno != ENOENT) {
            pav_log("undo", PAV_WARN, 1, "drop failed: %s", id);
            pav_error_set(err, "internal", "cannot drop that edit", 0);
            return -1;
        }
        dropped += 1;
    }
    *data = json_pack("{s:i}", "dropped", dropped);
    if (*data == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    return 0;
}
