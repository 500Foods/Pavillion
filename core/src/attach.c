/* N-7. Open and save one stored leaf, and write the raw .eml into cache. */

#define _POSIX_C_SOURCE 200809L

#include "dispatch.h"
#include "pav_blob.h"
#include "pav_body.h"
#include "pav_config.h"
#include "pav_db.h"
#include "pav_platform.h"
#include "pavillion.h"

#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int ascii_lower(int c) {
    if (c >= 'A' && c <= 'Z') {
        return c - 'A' + 'a';
    }
    return c;
}

static int ends_with_ext(const char *name, const char *ext) {
    size_t n;
    size_t e;
    size_t i;

    if (name == NULL || ext == NULL) {
        return 0;
    }
    n = strlen(name);
    e = strlen(ext);
    if (n < e + 1 || name[n - e - 1] != '.') {
        return 0;
    }
    for (i = 0; i < e; i++) {
        if (ascii_lower((unsigned char)name[n - e + i]) != ascii_lower((unsigned char)ext[i])) {
            return 0;
        }
    }
    return 1;
}

int pav_attach_executable(const char *mime, const char *name) {
    static const char *const k_ext[] = {"exe", "bat",  "cmd", "com", "scr", "js",
                                        "jar", "msi", "sh",  "desktop", "appimage"};
    size_t i;
    char lower[128];
    size_t n;

    if (mime != NULL && mime[0] != '\0') {
        n = strlen(mime);
        if (n >= sizeof(lower)) {
            n = sizeof(lower) - 1;
        }
        for (i = 0; i < n; i++) {
            lower[i] = (char)ascii_lower((unsigned char)mime[i]);
        }
        lower[n] = '\0';
        if (strcmp(lower, "application/x-executable") == 0 || strcmp(lower, "application/x-msdownload") == 0 ||
            strcmp(lower, "application/javascript") == 0 || strcmp(lower, "text/javascript") == 0 ||
            strcmp(lower, "application/java-archive") == 0) {
            return 1;
        }
    }
    for (i = 0; i < sizeof(k_ext) / sizeof(k_ext[0]); i++) {
        if (ends_with_ext(name, k_ext[i])) {
            return 1;
        }
    }
    return 0;
}

static int copy_file(const char *src, const char *dst) {
    FILE *in;
    FILE *out;
    unsigned char buf[65536];
    size_t n;

    in = fopen(src, "rb");
    if (in == NULL) {
        return -1;
    }
    out = fopen(dst, "wb");
    if (out == NULL) {
        fclose(in);
        return -1;
    }
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) {
            fclose(in);
            fclose(out);
            remove(dst);
            return -1;
        }
    }
    if (ferror(in) || fclose(out) != 0) {
        fclose(in);
        remove(dst);
        return -1;
    }
    fclose(in);
    return pav_file_private(dst);
}

static void sanitize_name(const char *in, char *out, size_t len) {
    size_t i = 0;
    size_t o = 0;

    if (out == NULL || len == 0) {
        return;
    }
    if (in == NULL) {
        in = "";
    }
    while (in[i] != '\0' && o + 1 < len) {
        unsigned char c = (unsigned char)in[i++];

        if (c < 32 || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' ||
            c == '>' || c == '|') {
            out[o++] = '_';
        } else {
            out[o++] = (char)c;
        }
    }
    while (o > 0 && (out[o - 1] == ' ' || out[o - 1] == '.')) {
        o--;
    }
    out[o] = '\0';
    if (out[0] == '\0' || strcmp(out, ".") == 0 || strcmp(out, "..") == 0) {
        snprintf(out, len, "attachment");
    }
}

static int lookup_rowid(const char *wire_id, int64_t *rowid, char *ra, size_t ra_n) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    static const char k_sql[] =
        "SELECT e.rowid, e.ra_id FROM email e WHERE ('msg:' || e.ra_id || ':' || e.id) = ?";

    if (pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "attach.row", k_sql, &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, wire_id) != 0) {
        pav_db_read_end(read);
        return -1;
    }
    if (pav_db_step(stmt) != SQLITE_ROW) {
        pav_db_read_end(read);
        return 1;
    }
    *rowid = sqlite3_column_int64(stmt, 0);
    if (ra != NULL && ra_n > 0) {
        const char *id = (const char *)sqlite3_column_text(stmt, 1);

        snprintf(ra, ra_n, "%s", id != NULL ? id : "");
    }
    pav_db_read_end(read);
    return 0;
}

static int lookup_part(int64_t rowid, const char *part_id, char *hash, size_t hash_n, char *name, size_t name_n,
                       char *mime, size_t mime_n) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    const char *blob;
    const char *filename;
    const char *type;
    static const char k_sql[] =
        "SELECT blob_id, name, mime FROM attachment WHERE email_rowid = ? AND part_id = ? LIMIT 1";

    if (pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "attach.part", k_sql, &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, rowid) != 0 || pav_db_bind_text(stmt, 2, part_id) != 0) {
        pav_db_read_end(read);
        return -1;
    }
    if (pav_db_step(stmt) != SQLITE_ROW) {
        int n = 0;
        const char *p;

        pav_db_read_end(read);
        if (part_id == NULL || strncmp(part_id, "remote:", 7) != 0) {
            return 1;
        }
        p = part_id + 7;
        if (*p == '\0') {
            return 1;
        }
        while (*p != '\0') {
            if (*p < '0' || *p > '9') {
                return 1;
            }
            n = n * 10 + (*p - '0');
            if (n > 100000) {
                return 1;
            }
            p++;
        }
        if (n < 1) {
            return 1;
        }
        if (pav_db_read_begin(&read) != 0) {
            return -1;
        }
        if (pav_db_prepare(pav_db_read_handle(read), "attach.remote",
                           "SELECT blob_id, name, mime FROM remote_image WHERE email_rowid = ? ORDER BY url "
                           "LIMIT 1 OFFSET ?",
                           &stmt) != 0 ||
            pav_db_bind_int64(stmt, 1, rowid) != 0 || pav_db_bind_int(stmt, 2, n - 1) != 0) {
            pav_db_read_end(read);
            return -1;
        }
        if (pav_db_step(stmt) != SQLITE_ROW) {
            pav_db_read_end(read);
            return 1;
        }
    }
    blob = (const char *)sqlite3_column_text(stmt, 0);
    filename = (const char *)sqlite3_column_text(stmt, 1);
    type = (const char *)sqlite3_column_text(stmt, 2);
    snprintf(hash, hash_n, "%s", blob != NULL ? blob : "");
    snprintf(name, name_n, "%s", filename != NULL ? filename : "");
    snprintf(mime, mime_n, "%s", type != NULL ? type : "");
    pav_db_read_end(read);
    return hash[0] != '\0' ? 0 : 1;
}

static int leaf_path(const char *wire_id, const char *part_id, char *path, size_t path_n, char *name, size_t name_n,
                     char *mime, size_t mime_n, PavError *err) {
    int64_t rowid = 0;
    char hash[80];
    int got;

    if (pav_body_ensure(wire_id, "attachment.download", err) != 0) {
        return -1;
    }
    got = lookup_rowid(wire_id, &rowid, NULL, 0);
    if (got != 0) {
        pav_error_set(err, got < 0 ? "internal" : "not_found", got < 0 ? "cannot read message" : "unknown message",
                      0);
        return -1;
    }
    got = lookup_part(rowid, part_id, hash, sizeof(hash), name, name_n, mime, mime_n);
    if (got != 0) {
        pav_error_set(err, got < 0 ? "internal" : "not_found", got < 0 ? "cannot read attachment" : "unknown attachment",
                      0);
        return -1;
    }
    if (pav_blob_shared_path(hash, path, path_n) != 0 || !pav_exists(path)) {
        pav_error_set(err, "not_found", "unknown attachment", 0);
        return -1;
    }
    return 0;
}

static int runtime_copy(const char *src, const char *name, char *out, size_t out_n) {
    const PavPlatform *platform = pav_platform();
    char root[4096];
    char dir[4096];
    char safe[256];
    char candidate[4096];
    int n;

    if (pav_runtime_open_prepare() != 0) {
        return -1;
    }
    if (platform == NULL || platform->dir == NULL || platform->dir(PAV_DIR_RUNTIME, root, sizeof(root)) != 0 ||
        pav_path_join(dir, sizeof(dir), root, "open") != 0) {
        return -1;
    }
    sanitize_name(name, safe, sizeof(safe));
    if (pav_path_join(candidate, sizeof(candidate), dir, safe) != 0) {
        return -1;
    }
    if (pav_exists(candidate)) {
        char stem[256];
        char *dot = strrchr(safe, '.');
        int i;

        if (dot != NULL && dot != safe) {
            *dot = '\0';
            snprintf(stem, sizeof(stem), "%s", safe);
            *dot = '.';
        } else {
            snprintf(stem, sizeof(stem), "%s", safe);
            dot = NULL;
        }
        for (i = 1; i < 1000; i++) {
            char numbered[280];

            if (dot != NULL) {
                n = snprintf(numbered, sizeof(numbered), "%s-%d%s", stem, i, dot);
            } else {
                n = snprintf(numbered, sizeof(numbered), "%s-%d", stem, i);
            }
            if (n < 0 || (size_t)n >= sizeof(numbered) ||
                pav_path_join(candidate, sizeof(candidate), dir, numbered) != 0) {
                return -1;
            }
            if (!pav_exists(candidate)) {
                break;
            }
        }
    }
    if (copy_file(src, candidate) != 0) {
        return -1;
    }
    if (strlen(candidate) + 1 > out_n) {
        return -1;
    }
    memcpy(out, candidate, strlen(candidate) + 1);
    return 0;
}

static int parse_part_args(json_t *args, const char **message_id, const char **part_id, const char **dest,
                           int want_dest, PavError *err) {
    const char *key;
    json_t *value;
    int saw_id = 0;
    int saw_part = 0;
    int saw_dest = 0;

    *message_id = NULL;
    *part_id = NULL;
    if (dest != NULL) {
        *dest = NULL;
    }
    if (!json_is_object(args)) {
        pav_error_set(err, "bad_args", "arguments are not an object", 0);
        return -1;
    }
    json_object_foreach(args, key, value) {
        if (strcmp(key, "messageId") == 0) {
            if (!json_is_string(value) || json_string_value(value)[0] == '\0') {
                pav_error_set(err, "bad_args", "messageId is required", 0);
                return -1;
            }
            *message_id = json_string_value(value);
            saw_id = 1;
        } else if (strcmp(key, "partId") == 0) {
            if (!json_is_string(value) || json_string_value(value)[0] == '\0') {
                pav_error_set(err, "bad_args", "partId is required", 0);
                return -1;
            }
            *part_id = json_string_value(value);
            saw_part = 1;
        } else if (want_dest && strcmp(key, "destPath") == 0) {
            if (!json_is_string(value) || json_string_value(value)[0] == '\0') {
                pav_error_set(err, "bad_args", "destPath is required", 0);
                return -1;
            }
            *dest = json_string_value(value);
            saw_dest = 1;
        } else {
            char buf[128];

            snprintf(buf, sizeof(buf), "unknown argument %s", key);
            pav_error_set(err, "bad_args", buf, 0);
            return -1;
        }
    }
    if (!saw_id || strncmp(*message_id, "msg:", 4) != 0) {
        pav_error_set(err, "bad_args", "messageId is required", 0);
        return -1;
    }
    if (!saw_part) {
        pav_error_set(err, "bad_args", "partId is required", 0);
        return -1;
    }
    if (want_dest && (!saw_dest || !pav_path_is_absolute(*dest) || pav_is_dir(*dest))) {
        pav_error_set(err, "bad_args", "destPath is required", 0);
        return -1;
    }
    return 0;
}

int pav_cmd_attachment_open(json_t *args, json_t **data, PavError *err) {
    const char *message_id = NULL;
    const char *part_id = NULL;
    char src[4096];
    char name[256];
    char mime[128];
    char dest[4096];

    if (parse_part_args(args, &message_id, &part_id, NULL, 0, err) != 0) {
        return -1;
    }
    if (leaf_path(message_id, part_id, src, sizeof(src), name, sizeof(name), mime, sizeof(mime), err) != 0) {
        return -1;
    }
    (void)mime;
    if (runtime_copy(src, name[0] != '\0' ? name : "attachment", dest, sizeof(dest)) != 0) {
        pav_error_set(err, "internal", "cannot copy attachment", 0);
        return -1;
    }
    if (pav_open_path(dest) != 0) {
        pav_error_set(err, "internal", "cannot open attachment", 0);
        return -1;
    }
    *data = json_object();
    if (*data == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    return 0;
}

int pav_cmd_attachment_save(json_t *args, json_t **data, PavError *err) {
    const char *message_id = NULL;
    const char *part_id = NULL;
    const char *dest = NULL;
    char src[4096];
    char name[256];
    char mime[128];
    char parent[4096];

    if (parse_part_args(args, &message_id, &part_id, &dest, 1, err) != 0) {
        return -1;
    }
    if (pav_path_parent(parent, sizeof(parent), dest) != 0 || !pav_is_dir(parent)) {
        pav_error_set(err, "bad_args", "directory does not exist", 0);
        return -1;
    }
    if (leaf_path(message_id, part_id, src, sizeof(src), name, sizeof(name), mime, sizeof(mime), err) != 0) {
        return -1;
    }
    (void)mime;
    if (copy_file(src, dest) != 0) {
        pav_error_set(err, "internal", "cannot write attachment", 0);
        return -1;
    }
    *data = json_object();
    if (*data == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    return 0;
}

static int unique_dest(const char *dir, const char *name, char *out, size_t out_n) {
    char safe[256];
    char candidate[4096];
    char stem[256];
    const char *dot;
    int i;
    int n;

    sanitize_name(name, safe, sizeof(safe));
    if (pav_path_join(candidate, sizeof(candidate), dir, safe) != 0) {
        return -1;
    }
    if (pav_exists(candidate)) {
        dot = strrchr(safe, '.');
        if (dot != NULL && dot != safe) {
            size_t stem_n = (size_t)(dot - safe);

            if (stem_n >= sizeof(stem)) {
                return -1;
            }
            memcpy(stem, safe, stem_n);
            stem[stem_n] = '\0';
        } else {
            snprintf(stem, sizeof(stem), "%s", safe);
            dot = NULL;
        }
        for (i = 1; i < 1000; i++) {
            char numbered[280];

            if (dot != NULL) {
                n = snprintf(numbered, sizeof(numbered), "%s-%d%s", stem, i, dot);
            } else {
                n = snprintf(numbered, sizeof(numbered), "%s-%d", stem, i);
            }
            if (n < 0 || (size_t)n >= sizeof(numbered) ||
                pav_path_join(candidate, sizeof(candidate), dir, numbered) != 0) {
                return -1;
            }
            if (!pav_exists(candidate)) {
                break;
            }
        }
    }
    if (strlen(candidate) + 1 > out_n) {
        return -1;
    }
    memcpy(out, candidate, strlen(candidate) + 1);
    return 0;
}

static int is_attachment_disp(const char *disp) {
    size_t i;
    char lower[32];

    if (disp == NULL) {
        return 0;
    }
    for (i = 0; disp[i] != '\0' && i + 1 < sizeof(lower); i++) {
        lower[i] = (char)ascii_lower((unsigned char)disp[i]);
    }
    lower[i] = '\0';
    return strcmp(lower, "attachment") == 0;
}

int pav_cmd_attachment_save_all(json_t *args, json_t **data, PavError *err) {
    const char *message_id = NULL;
    const char *dest_dir = NULL;
    const char *key;
    json_t *value;
    int64_t rowid = 0;
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    int wrote = 0;

    if (!json_is_object(args)) {
        pav_error_set(err, "bad_args", "arguments are not an object", 0);
        return -1;
    }
    json_object_foreach(args, key, value) {
        if (strcmp(key, "messageId") == 0) {
            if (!json_is_string(value) || json_string_value(value)[0] == '\0') {
                pav_error_set(err, "bad_args", "messageId is required", 0);
                return -1;
            }
            message_id = json_string_value(value);
        } else if (strcmp(key, "destDir") == 0) {
            if (!json_is_string(value) || json_string_value(value)[0] == '\0') {
                pav_error_set(err, "bad_args", "destDir is required", 0);
                return -1;
            }
            dest_dir = json_string_value(value);
        } else {
            char buf[128];

            snprintf(buf, sizeof(buf), "unknown argument %s", key);
            pav_error_set(err, "bad_args", buf, 0);
            return -1;
        }
    }
    if (message_id == NULL || strncmp(message_id, "msg:", 4) != 0) {
        pav_error_set(err, "bad_args", "messageId is required", 0);
        return -1;
    }
    if (dest_dir == NULL || !pav_path_is_absolute(dest_dir) || !pav_is_dir(dest_dir)) {
        pav_error_set(err, "bad_args", "destDir is required", 0);
        return -1;
    }
    if (pav_body_ensure(message_id, "attachment.download", err) != 0) {
        return -1;
    }
    if (lookup_rowid(message_id, &rowid, NULL, 0) != 0) {
        pav_error_set(err, "not_found", "unknown message", 0);
        return -1;
    }
    if (pav_db_read_begin(&read) != 0) {
        pav_error_set(err, "internal", "cannot read attachments", 0);
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "attach.save_all",
                       "SELECT part_id, name, disposition, blob_id FROM attachment WHERE email_rowid = ? ORDER BY part_id",
                       &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, rowid) != 0) {
        pav_db_read_end(read);
        pav_error_set(err, "internal", "cannot read attachments", 0);
        return -1;
    }
    while (pav_db_step(stmt) == SQLITE_ROW) {
        const char *part_id = (const char *)sqlite3_column_text(stmt, 0);
        const char *name = (const char *)sqlite3_column_text(stmt, 1);
        const char *disp = (const char *)sqlite3_column_text(stmt, 2);
        const char *hash = (const char *)sqlite3_column_text(stmt, 3);
        char src[4096];
        char dest[4096];

        if (!is_attachment_disp(disp) || hash == NULL || hash[0] == '\0') {
            continue;
        }
        if (pav_blob_shared_path(hash, src, sizeof(src)) != 0 || !pav_exists(src)) {
            pav_db_read_end(read);
            pav_error_set(err, "not_found", "unknown attachment", 0);
            return -1;
        }
        if (unique_dest(dest_dir, name != NULL && name[0] != '\0' ? name : "attachment", dest, sizeof(dest)) != 0 ||
            copy_file(src, dest) != 0) {
            pav_db_read_end(read);
            pav_error_set(err, "internal", "cannot write attachment", 0);
            return -1;
        }
        (void)part_id;
        wrote = 1;
    }
    pav_db_read_end(read);
    if (!wrote) {
        pav_error_set(err, "not_found", "unknown attachment", 0);
        return -1;
    }
    *data = json_object();
    if (*data == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    return 0;
}

static int cache_eml_path(int64_t rowid, char *out, size_t len) {
    PavConfigLoad *load = pav_core_load();
    const PavPlatform *platform = pav_platform();
    char dir[4096];
    char name[32];
    int n;

    if (load == NULL || load->profile == NULL || load->profile->resolved_cache[0] == '\0') {
        return -1;
    }
    if (pav_path_join(dir, sizeof(dir), load->profile->resolved_cache, "raw") != 0) {
        return -1;
    }
    if (platform == NULL || platform->mkdir_private == NULL || platform->mkdir_private(dir) != 0) {
        return -1;
    }
    n = snprintf(name, sizeof(name), "%lld.eml", (long long)rowid);
    if (n < 0 || (size_t)n >= sizeof(name)) {
        return -1;
    }
    return pav_path_join(out, len, dir, name);
}

int pav_cmd_message_raw(json_t *args, json_t **data, PavError *err) {
    const char *key;
    json_t *value;
    const char *id = NULL;
    const char *dest = NULL;
    int saw_id = 0;
    int64_t rowid = 0;
    char path[4096];
    int got;

    if (!json_is_object(args)) {
        pav_error_set(err, "bad_args", "arguments are not an object", 0);
        return -1;
    }
    json_object_foreach(args, key, value) {
        if (strcmp(key, "id") == 0) {
            if (!json_is_string(value) || json_string_value(value)[0] == '\0') {
                pav_error_set(err, "bad_args", "id is required", 0);
                return -1;
            }
            id = json_string_value(value);
            saw_id = 1;
        } else if (strcmp(key, "destPath") == 0) {
            if (!json_is_string(value) || json_string_value(value)[0] == '\0' ||
                !pav_path_is_absolute(json_string_value(value))) {
                pav_error_set(err, "bad_args", "destPath must be an absolute path", 0);
                return -1;
            }
            dest = json_string_value(value);
        } else {
            char buf[128];

            snprintf(buf, sizeof(buf), "unknown argument %s", key);
            pav_error_set(err, "bad_args", buf, 0);
            return -1;
        }
    }
    if (!saw_id || strncmp(id, "msg:", 4) != 0) {
        pav_error_set(err, "bad_args", "id is required", 0);
        return -1;
    }
    got = lookup_rowid(id, &rowid, NULL, 0);
    if (got != 0) {
        pav_error_set(err, got < 0 ? "internal" : "not_found", got < 0 ? "cannot read message" : "unknown message",
                      0);
        return -1;
    }
    if (cache_eml_path(rowid, path, sizeof(path)) != 0) {
        pav_error_set(err, "internal", "cannot write raw message", 0);
        return -1;
    }
    if (pav_body_download_raw(id, path, err) != 0) {
        return -1;
    }
    if (dest != NULL) {
        char parent[4096];

        if (pav_is_dir(dest) || pav_path_parent(parent, sizeof(parent), dest) != 0 || !pav_is_dir(parent)) {
            pav_error_set(err, "bad_args", "destPath must be an absolute path", 0);
            return -1;
        }
        if (copy_file(path, dest) != 0) {
            pav_error_set(err, "internal", "cannot write raw message", 0);
            return -1;
        }
    }
    *data = json_pack("{s:s}", "path", path);
    if (*data == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    return 0;
}
