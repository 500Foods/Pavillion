/* Load saves each received remote picture. The next Load reads that copy. */

#define _POSIX_C_SOURCE 200809L

#include "pav_body.h"

#include "pav_blob.h"
#include "pav_db.h"
#include "pav_icon.h"
#include "pav_platform.h"

#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void name_from_url(const char *url, char *out, size_t n) {
    const char *slash;
    const char *end;
    size_t len;

    if (out == NULL || n == 0) {
        return;
    }
    snprintf(out, n, "image");
    if (url == NULL) {
        return;
    }
    slash = strrchr(url, '/');
    if (slash == NULL || slash[1] == '\0') {
        return;
    }
    slash++;
    end = slash;
    while (*end != '\0' && *end != '?' && *end != '#') {
        end++;
    }
    len = (size_t)(end - slash);
    if (len == 0 || len + 1 > n) {
        return;
    }
    memcpy(out, slash, len);
    out[len] = '\0';
}

static unsigned char *read_leaf(const char *path, size_t *out_n) {
    int64_t size;
    FILE *fp;
    unsigned char *buf;
    size_t n = 0;

    *out_n = 0;
    size = pav_file_size(path);
    if (size <= 0 || size > 32LL * 1024LL * 1024LL) {
        return NULL;
    }
    fp = fopen(path, "rb");
    if (fp == NULL) {
        return NULL;
    }
    buf = malloc((size_t)size);
    if (buf == NULL) {
        fclose(fp);
        return NULL;
    }
    while (n < (size_t)size) {
        size_t got = fread(buf + n, 1, (size_t)size - n, fp);

        if (got == 0) {
            break;
        }
        n += got;
    }
    fclose(fp);
    if (n != (size_t)size) {
        free(buf);
        return NULL;
    }
    *out_n = n;
    return buf;
}

int pav_remote_cache_get(int64_t email_rowid, const char *url, unsigned char **out, size_t *out_n, char *mime,
                         size_t mime_n) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    const char *hash;
    const char *type;
    char path[4096];
    unsigned char *bytes;
    size_t n = 0;

    if (out == NULL || out_n == NULL) {
        return -1;
    }
    *out = NULL;
    *out_n = 0;
    if (mime != NULL && mime_n > 0) {
        mime[0] = '\0';
    }
    if (email_rowid <= 0 || url == NULL || url[0] == '\0') {
        return 1;
    }
    if (pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "remote.cache.get",
                       "SELECT blob_id, mime FROM remote_image WHERE email_rowid = ? AND url = ? LIMIT 1",
                       &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, email_rowid) != 0 || pav_db_bind_text(stmt, 2, url) != 0 ||
        pav_db_step(stmt) != SQLITE_ROW) {
        pav_db_read_end(read);
        return 1;
    }
    hash = (const char *)sqlite3_column_text(stmt, 0);
    type = (const char *)sqlite3_column_text(stmt, 1);
    if (hash == NULL || hash[0] == '\0' || pav_blob_shared_path(hash, path, sizeof(path)) != 0) {
        pav_db_read_end(read);
        return 1;
    }
    if (mime != NULL && mime_n > 0 && type != NULL) {
        snprintf(mime, mime_n, "%s", type);
    }
    pav_db_read_end(read);
    bytes = read_leaf(path, &n);
    if (bytes == NULL) {
        return 1;
    }
    *out = bytes;
    *out_n = n;
    return 0;
}

typedef struct CacheSave {
    int64_t rowid;
    char url[2049];
    char hash[65];
    char name[256];
    char mime[32];
    int64_t size;
} CacheSave;

static int save_job(void *ctx, sqlite3 *db) {
    CacheSave *save = ctx;
    sqlite3_stmt *stmt = NULL;

    if (pav_db_prepare(db, "remote.cache.put",
                       "INSERT OR REPLACE INTO remote_image (email_rowid, url, blob_id, name, mime, size) "
                       "VALUES (?, ?, ?, ?, ?, ?)",
                       &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, save->rowid) != 0 || pav_db_bind_text(stmt, 2, save->url) != 0 ||
        pav_db_bind_text(stmt, 3, save->hash) != 0 || pav_db_bind_text(stmt, 4, save->name) != 0 ||
        pav_db_bind_text(stmt, 5, save->mime) != 0 || pav_db_bind_int64(stmt, 6, save->size) != 0 ||
        pav_db_step(stmt) != SQLITE_DONE) {
        return -1;
    }
    return 0;
}

int pav_remote_cache_hash(int64_t email_rowid, const char *url, char *hash, size_t hash_n) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    const char *got;

    if (hash == NULL || hash_n < 65) {
        return -1;
    }
    hash[0] = '\0';
    if (email_rowid <= 0 || url == NULL || url[0] == '\0') {
        return 1;
    }
    if (pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "remote.cache.hash",
                       "SELECT blob_id FROM remote_image WHERE email_rowid = ? AND url = ? LIMIT 1", &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, email_rowid) != 0 || pav_db_bind_text(stmt, 2, url) != 0 ||
        pav_db_step(stmt) != SQLITE_ROW) {
        pav_db_read_end(read);
        return 1;
    }
    got = (const char *)sqlite3_column_text(stmt, 0);
    if (got == NULL || strlen(got) != 64) {
        pav_db_read_end(read);
        return 1;
    }
    memcpy(hash, got, 65);
    pav_db_read_end(read);
    return 0;
}

int pav_remote_cache_put(int64_t email_rowid, const char *url, const void *bytes, size_t n, const char *mime) {
    CacheSave save;

    if (email_rowid <= 0 || url == NULL || url[0] == '\0' || bytes == NULL || n == 0 || mime == NULL ||
        mime[0] == '\0' || strlen(url) >= sizeof(save.url)) {
        return -1;
    }
    memset(&save, 0, sizeof(save));
    save.rowid = email_rowid;
    save.size = (int64_t)n;
    snprintf(save.url, sizeof(save.url), "%s", url);
    snprintf(save.mime, sizeof(save.mime), "%s", mime);
    name_from_url(url, save.name, sizeof(save.name));
    if (pav_icon_sha256(bytes, n, save.hash) != 0) {
        return -1;
    }
    if (!pav_blob_shared_exists(save.hash) && pav_blob_shared_write(save.hash, bytes, n) != 0) {
        return -1;
    }
    return pav_db_call(save_job, &save);
}
