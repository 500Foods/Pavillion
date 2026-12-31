/* S-2. Local contact collections. Membership is live for starters, plus
   include and exclude rows on address books. Nested collections union. */

#include "contactsmart.h"

#include "pav_db.h"
#include "pav_mark.h"
#include "pav_platform.h"
#include "pavillion.h"

#include <jansson.h>
#include <sqlite3.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CS_NAME_MAX 128
#define CS_ID_MAX 64
#define CS_ICON_MAX 4096
#define CS_QUERY_MAX 2000
#define CS_DEPTH_MAX 32

typedef struct CollRow {
    char id[CS_ID_MAX];
    char parent[CS_ID_MAX];
    char name[CS_NAME_MAX];
    char kind[16];
    char match_kind[32];
    char badge[16];
    char *icon;
    char *query;
    char *keywords;
    int sort;
    int parent_set;
} CollRow;

static int profile_ready(PavError *err) {
    PavConfigLoad *load = pav_core_load();

    if (load == NULL || load->profile == NULL || strcmp(load->state, "ready") != 0) {
        pav_error_set(err, "not_ready", "profile is not ready", 0);
        return -1;
    }
    return 0;
}

static int copy_fit(char *dst, size_t n, const char *src) {
    size_t len;

    if (dst == NULL || n == 0) {
        return 0;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return 1;
    }
    len = strlen(src);
    if (len >= n) {
        return 0;
    }
    memcpy(dst, src, len + 1);
    return 1;
}

static char *dup_text(const char *src) {
    size_t n;
    char *out;

    if (src == NULL || src[0] == '\0') {
        return NULL;
    }
    n = strlen(src);
    out = malloc(n + 1);
    if (out == NULL) {
        return NULL;
    }
    memcpy(out, src, n + 1);
    return out;
}

static int name_ok(const char *name, PavError *err) {
    if (name == NULL || name[0] == '\0') {
        pav_error_set(err, "bad_args", "name must be a string", 0);
        return -1;
    }
    if (strlen(name) >= CS_NAME_MAX) {
        pav_error_set(err, "bad_args", "name is too long", 0);
        return -1;
    }
    return 0;
}

static int id_ok(const char *id, PavError *err) {
    if (id == NULL || id[0] == '\0') {
        pav_error_set(err, "bad_args", "id must be a string", 0);
        return -1;
    }
    if (strlen(id) >= CS_ID_MAX || strncmp(id, "cs:", 3) != 0) {
        pav_error_set(err, "bad_args", "id must be a collection id", 0);
        return -1;
    }
    return 0;
}

static int query_ok(const char *query, PavError *err) {
    if (query == NULL || query[0] == '\0') {
        pav_error_set(err, "bad_args", "query must be a string", 0);
        return -1;
    }
    if (strlen(query) >= CS_QUERY_MAX) {
        pav_error_set(err, "bad_args", "query is too long", 0);
        return -1;
    }
    return 0;
}

static int icon_ok(const char *icon, PavError *err) {
    if (icon == NULL) {
        return 0;
    }
    if (strlen(icon) > CS_ICON_MAX) {
        pav_error_set(err, "bad_args", "icon is too long", 0);
        return -1;
    }
    return 0;
}

static void post_changed(void) {
    pav_event_post("contacts.changed", "{\"accountId\":\"\"}");
}

static void free_colls(CollRow *rows, int n) {
    int i;

    if (rows == NULL) {
        return;
    }
    for (i = 0; i < n; i++) {
        free(rows[i].icon);
        free(rows[i].query);
        free(rows[i].keywords);
    }
    free(rows);
}

static int load_colls(sqlite3 *db, CollRow **out, int *out_n, PavError *err) {
    sqlite3_stmt *stmt = NULL;
    CollRow *rows = NULL;
    int n = 0;
    int cap = 0;

    *out = NULL;
    *out_n = 0;
    if (sqlite3_prepare_v2(db,
                           "SELECT id, parent_id, name, kind, match_kind, query, icon, badge, sort, keywords "
                           "FROM contact_smart ORDER BY sort, name, id",
                           -1, &stmt, NULL) != SQLITE_OK) {
        pav_error_set(err, "internal", "cannot read collections", 0);
        return -1;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        CollRow *grown;
        CollRow *row;
        const char *parent = (const char *)sqlite3_column_text(stmt, 1);

        if (n == cap) {
            cap = cap == 0 ? 8 : cap * 2;
            grown = realloc(rows, (size_t)cap * sizeof(*rows));
            if (grown == NULL) {
                sqlite3_finalize(stmt);
                free_colls(rows, n);
                pav_error_set(err, "internal", "out of memory", 0);
                return -1;
            }
            rows = grown;
        }
        row = &rows[n];
        memset(row, 0, sizeof(*row));
        if (!copy_fit(row->id, sizeof(row->id), (const char *)sqlite3_column_text(stmt, 0)) ||
            !copy_fit(row->name, sizeof(row->name), (const char *)sqlite3_column_text(stmt, 2)) ||
            !copy_fit(row->kind, sizeof(row->kind), (const char *)sqlite3_column_text(stmt, 3))) {
            sqlite3_finalize(stmt);
            free_colls(rows, n);
            pav_error_set(err, "internal", "collection row is too long", 0);
            return -1;
        }
        copy_fit(row->match_kind, sizeof(row->match_kind), (const char *)sqlite3_column_text(stmt, 4));
        copy_fit(row->badge, sizeof(row->badge),
                 sqlite3_column_text(stmt, 7) != NULL ? (const char *)sqlite3_column_text(stmt, 7) : "total");
        row->query = dup_text((const char *)sqlite3_column_text(stmt, 5));
        row->icon = dup_text((const char *)sqlite3_column_text(stmt, 6));
        row->keywords = dup_text((const char *)sqlite3_column_text(stmt, 9));
        row->sort = sqlite3_column_int(stmt, 8);
        if (parent != NULL && parent[0] != '\0') {
            copy_fit(row->parent, sizeof(row->parent), parent);
            row->parent_set = 1;
        }
        n++;
    }
    sqlite3_finalize(stmt);
    *out = rows;
    *out_n = n;
    return 0;
}

static int coll_index(const CollRow *rows, int n, const char *id) {
    int i;

    for (i = 0; i < n; i++) {
        if (strcmp(rows[i].id, id) == 0) {
            return i;
        }
    }
    return -1;
}

static int query_hit(sqlite3 *db, const char *ra_id, const char *contact_id, const char *query) {
    sqlite3_stmt *stmt = NULL;
    char quoted[CS_QUERY_MAX * 2 + 4];
    size_t i;
    size_t o = 0;
    int hit = 0;

    if (db == NULL || ra_id == NULL || contact_id == NULL || query == NULL || query[0] == '\0') {
        return 0;
    }
    quoted[o++] = '"';
    for (i = 0; query[i] != '\0' && o + 2 < sizeof(quoted); i++) {
        if (query[i] == '"') {
            quoted[o++] = '"';
        }
        quoted[o++] = query[i];
    }
    quoted[o++] = '"';
    quoted[o] = '\0';
    if (sqlite3_prepare_v2(db,
                           "SELECT 1 FROM contact c JOIN contact_fts f ON f.rowid = c.rowid "
                           "WHERE c.ra_id = ? AND c.id = ? AND contact_fts MATCH ?",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return 0;
    }
    sqlite3_bind_text(stmt, 1, ra_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, contact_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, quoted, -1, SQLITE_TRANSIENT);
    hit = sqlite3_step(stmt) == SQLITE_ROW;
    sqlite3_finalize(stmt);
    return hit;
}

static int override_of(sqlite3 *db, const char *smart_id, const char *ra_id, const char *book_id, int *included,
                       int *found) {
    sqlite3_stmt *stmt = NULL;

    *found = 0;
    *included = 0;
    if (sqlite3_prepare_v2(db,
                           "SELECT included FROM contact_smart_member WHERE smart_id = ? AND ra_id = ? AND book_id = ?",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, smart_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, ra_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, book_id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        *found = 1;
        *included = sqlite3_column_int(stmt, 0) ? 1 : 0;
    }
    sqlite3_finalize(stmt);
    return 0;
}

static int live_book(const CollRow *row) {
    return strcmp(row->kind, "starter") == 0;
}

static int book_named_trusted(sqlite3 *db, const char *ra_id, const char *book_id) {
    sqlite3_stmt *stmt = NULL;
    int hit = 0;

    if (sqlite3_prepare_v2(db, "SELECT 1 FROM addressbook WHERE ra_id = ? AND id = ? AND name = 'Trusted Senders'", -1,
                           &stmt, NULL) != SQLITE_OK) {
        return 0;
    }
    sqlite3_bind_text(stmt, 1, ra_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, book_id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        hit = 1;
    }
    sqlite3_finalize(stmt);
    return hit;
}

static int live_match(sqlite3 *db, const CollRow *row, const char *ra_id, const char *book_id) {
    if (!live_book(row)) {
        return 0;
    }
    if (strcmp(row->match_kind, "trusted") == 0) {
        return book_named_trusted(db, ra_id, book_id);
    }
    return 1;
}

static int contact_in_coll(sqlite3 *db, const CollRow *row, const char *ra_id, const char *contact_id, const char *books,
                           int64_t created, int64_t updated, int64_t cutoff) {
    json_t *arr;
    size_t i;
    int hit = 0;

    if (strcmp(row->kind, "search") == 0) {
        return query_hit(db, ra_id, contact_id, row->query);
    }
    if (strcmp(row->match_kind, "recent_added") == 0) {
        int64_t when = created > 0 ? created : updated;

        if (when < cutoff) {
            return 0;
        }
    } else if (strcmp(row->match_kind, "recent_modified") == 0) {
        if (updated < cutoff) {
            return 0;
        }
    }
    arr = books != NULL ? json_loads(books, 0, NULL) : NULL;
    if (!json_is_array(arr) || json_array_size(arr) == 0) {
        json_decref(arr);
        return live_book(row) && strcmp(row->match_kind, "all") == 0;
    }
    for (i = 0; i < json_array_size(arr); i++) {
        const char *book_id = json_string_value(json_array_get(arr, i));
        int found = 0;
        int included = 0;

        if (book_id == NULL || ra_id == NULL) {
            continue;
        }
        if (override_of(db, row->id, ra_id, book_id, &included, &found) != 0) {
            json_decref(arr);
            return 0;
        }
        if (found) {
            if (included) {
                hit = 1;
                break;
            }
            continue;
        }
        if (live_match(db, row, ra_id, book_id)) {
            hit = 1;
            break;
        }
    }
    json_decref(arr);
    return hit;
}

static int keep_tree(sqlite3 *db, const CollRow *rows, int n, int at, const char *ra_id, const char *contact_id,
                     const char *books, int64_t created, int64_t updated, int64_t cutoff, int depth) {
    int i;

    if (depth > CS_DEPTH_MAX || at < 0) {
        return 0;
    }
    if (contact_in_coll(db, &rows[at], ra_id, contact_id, books, created, updated, cutoff)) {
        return 1;
    }
    for (i = 0; i < n; i++) {
        if (rows[i].parent_set && strcmp(rows[i].parent, rows[at].id) == 0 &&
            keep_tree(db, rows, n, i, ra_id, contact_id, books, created, updated, cutoff, depth + 1)) {
            return 1;
        }
    }
    return 0;
}

int pav_contactsmart_keep(sqlite3 *db, const char *smart_id, const char *ra_id, const char *contact_id,
                          const char *book_ids_json, int64_t created, int64_t updated, int64_t cutoff, int *keep,
                          PavError *err) {
    CollRow *rows = NULL;
    int n = 0;
    int at;

    if (keep == NULL) {
        pav_error_set(err, "internal", "missing keep", 0);
        return -1;
    }
    *keep = 0;
    if (load_colls(db, &rows, &n, err) != 0) {
        return -1;
    }
    at = coll_index(rows, n, smart_id);
    if (at < 0) {
        free_colls(rows, n);
        pav_error_set(err, "not_found", "collection not found", 0);
        return -1;
    }
    *keep = keep_tree(db, rows, n, at, ra_id, contact_id, book_ids_json, created, updated, cutoff, 0);
    free_colls(rows, n);
    return 0;
}

int pav_contactsmart_query(sqlite3 *db, const char *smart_id, char **query_out, PavError *err) {
    sqlite3_stmt *stmt = NULL;
    const char *kind;
    const char *query;

    if (query_out == NULL) {
        pav_error_set(err, "internal", "missing query", 0);
        return -1;
    }
    *query_out = NULL;
    if (sqlite3_prepare_v2(db, "SELECT kind, query FROM contact_smart WHERE id = ?", -1, &stmt, NULL) != SQLITE_OK) {
        pav_error_set(err, "internal", "cannot read collections", 0);
        return -1;
    }
    sqlite3_bind_text(stmt, 1, smart_id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        pav_error_set(err, "not_found", "collection not found", 0);
        return -1;
    }
    kind = (const char *)sqlite3_column_text(stmt, 0);
    query = (const char *)sqlite3_column_text(stmt, 1);
    if (kind != NULL && strcmp(kind, "search") == 0 && query != NULL && query[0] != '\0') {
        *query_out = dup_text(query);
        if (*query_out == NULL) {
            sqlite3_finalize(stmt);
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
    }
    sqlite3_finalize(stmt);
    return 0;
}

static int count_coll(sqlite3 *db, const char *smart_id, int *total, PavError *err) {
    sqlite3_stmt *stmt = NULL;
    int64_t cutoff = pav_now_ms() - (30LL * 86400LL * 1000LL);
    char *stored = NULL;
    int n = 0;

    *total = 0;
    if (pav_contactsmart_query(db, smart_id, &stored, err) != 0) {
        return -1;
    }
    if (stored != NULL) {
        char quoted[CS_QUERY_MAX * 2 + 4];
        size_t i;
        size_t o = 0;

        quoted[o++] = '"';
        for (i = 0; stored[i] != '\0' && o + 2 < sizeof(quoted); i++) {
            if (stored[i] == '"') {
                quoted[o++] = '"';
            }
            quoted[o++] = stored[i];
        }
        quoted[o++] = '"';
        quoted[o] = '\0';
        free(stored);
        if (sqlite3_prepare_v2(db,
                               "SELECT c.ra_id, c.id, c.book_ids, c.created, c.updated FROM contact c "
                               "JOIN contact_fts f ON f.rowid = c.rowid WHERE contact_fts MATCH ?",
                               -1, &stmt, NULL) != SQLITE_OK) {
            pav_error_set(err, "internal", "cannot count collections", 0);
            return -1;
        }
        sqlite3_bind_text(stmt, 1, quoted, -1, SQLITE_TRANSIENT);
    } else if (sqlite3_prepare_v2(db, "SELECT ra_id, id, book_ids, created, updated FROM contact", -1, &stmt, NULL) !=
               SQLITE_OK) {
        pav_error_set(err, "internal", "cannot count collections", 0);
        return -1;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        int keep = 0;

        if (pav_contactsmart_keep(db, smart_id, (const char *)sqlite3_column_text(stmt, 0),
                                  (const char *)sqlite3_column_text(stmt, 1),
                                  (const char *)sqlite3_column_text(stmt, 2), sqlite3_column_int64(stmt, 3),
                                  sqlite3_column_int64(stmt, 4), cutoff, &keep, err) != 0) {
            sqlite3_finalize(stmt);
            return -1;
        }
        if (keep) {
            n++;
        }
    }
    sqlite3_finalize(stmt);
    *total = n;
    return 0;
}

static int members_json(sqlite3 *db, const char *smart_id, json_t **out, PavError *err) {
    sqlite3_stmt *stmt = NULL;
    json_t *arr = json_array();
    CollRow *rows = NULL;
    int n = 0;
    int at;
    int starter = 0;

    *out = NULL;
    if (arr == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    if (load_colls(db, &rows, &n, err) != 0) {
        json_decref(arr);
        return -1;
    }
    at = coll_index(rows, n, smart_id);
    starter = at >= 0 && live_book(&rows[at]);
    if (starter) {
        if (sqlite3_prepare_v2(db, "SELECT ra_id, id, name FROM addressbook ORDER BY ra_id, id", -1, &stmt, NULL) !=
            SQLITE_OK) {
            free_colls(rows, n);
            json_decref(arr);
            pav_error_set(err, "internal", "cannot read collections", 0);
            return -1;
        }
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            char composite[384];
            const char *ra = (const char *)sqlite3_column_text(stmt, 0);
            const char *book = (const char *)sqlite3_column_text(stmt, 1);
            int found = 0;
            int included = 0;
            int wrote;
            int on;

            if (ra == NULL || book == NULL) {
                continue;
            }
            if (override_of(db, smart_id, ra, book, &included, &found) != 0) {
                sqlite3_finalize(stmt);
                free_colls(rows, n);
                json_decref(arr);
                pav_error_set(err, "internal", "cannot read collections", 0);
                return -1;
            }
            on = found ? included : live_match(db, &rows[at], ra, book);
            if (!on) {
                continue;
            }
            wrote = snprintf(composite, sizeof(composite), "%s/%s", ra, book);
            if (wrote < 0 || (size_t)wrote >= sizeof(composite) ||
                json_array_append_new(arr, json_string(composite)) != 0) {
                sqlite3_finalize(stmt);
                free_colls(rows, n);
                json_decref(arr);
                pav_error_set(err, "internal", "out of memory", 0);
                return -1;
            }
        }
        sqlite3_finalize(stmt);
        free_colls(rows, n);
        *out = arr;
        return 0;
    }
    free_colls(rows, n);
    if (sqlite3_prepare_v2(db,
                           "SELECT ra_id, book_id FROM contact_smart_member WHERE smart_id = ? AND included = 1 "
                           "ORDER BY ra_id, book_id",
                           -1, &stmt, NULL) != SQLITE_OK) {
        json_decref(arr);
        pav_error_set(err, "internal", "cannot read collections", 0);
        return -1;
    }
    sqlite3_bind_text(stmt, 1, smart_id, -1, SQLITE_TRANSIENT);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        char composite[384];
        const char *ra = (const char *)sqlite3_column_text(stmt, 0);
        const char *book = (const char *)sqlite3_column_text(stmt, 1);
        int wrote;

        if (ra == NULL || book == NULL) {
            continue;
        }
        wrote = snprintf(composite, sizeof(composite), "%s/%s", ra, book);
        if (wrote < 0 || (size_t)wrote >= sizeof(composite) || json_array_append_new(arr, json_string(composite)) != 0) {
            sqlite3_finalize(stmt);
            json_decref(arr);
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
    }
    sqlite3_finalize(stmt);
    *out = arr;
    return 0;
}

static int take_empty(json_t *args, PavError *err) {
    const char *key;
    json_t *value;

    if (!json_is_object(args)) {
        pav_error_set(err, "bad_args", "arguments are not an object", 0);
        return -1;
    }
    json_object_foreach(args, key, value) {
        char buf[128];

        snprintf(buf, sizeof(buf), "unknown argument %s", key);
        pav_error_set(err, "bad_args", buf, 0);
        return -1;
    }
    return 0;
}

int pav_cmd_contactsmart_list(json_t *args, json_t **data, PavError *err) {
    PavDbRead *read = NULL;
    CollRow *rows = NULL;
    json_t *nodes;
    json_t *root;
    int n = 0;
    int i;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (take_empty(args, err) != 0 || profile_ready(err) != 0) {
        return -1;
    }
    if (pav_db_read_begin(&read) != 0) {
        pav_error_set(err, "internal", "cannot read collections", 0);
        return -1;
    }
    if (load_colls(pav_db_read_handle(read), &rows, &n, err) != 0) {
        pav_db_read_end(read);
        return -1;
    }
    nodes = json_array();
    root = json_object();
    if (nodes == NULL || root == NULL || json_object_set_new(root, "nodes", nodes) != 0) {
        json_decref(nodes);
        json_decref(root);
        free_colls(rows, n);
        pav_db_read_end(read);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    for (i = 0; i < n; i++) {
        json_t *node = json_object();
        json_t *marks = pav_marks_array(rows[i].keywords != NULL ? rows[i].keywords : "{}");
        json_t *members = NULL;
        int total = 0;
        int child = 0;
        int j;

        if (count_coll(pav_db_read_handle(read), rows[i].id, &total, err) != 0 ||
            members_json(pav_db_read_handle(read), rows[i].id, &members, err) != 0) {
            json_decref(marks);
            json_decref(node);
            json_decref(root);
            free_colls(rows, n);
            pav_db_read_end(read);
            return -1;
        }
        for (j = 0; j < n; j++) {
            if (rows[j].parent_set && strcmp(rows[j].parent, rows[i].id) == 0) {
                child = 1;
                break;
            }
        }
        if (node == NULL || marks == NULL ||
            json_object_set_new(node, "id", json_string(rows[i].id)) != 0 ||
            json_object_set_new(node, "parentId", rows[i].parent_set ? json_string(rows[i].parent) : json_null()) != 0 ||
            json_object_set_new(node, "kind", json_string("smart")) != 0 ||
            json_object_set_new(node, "label", json_string(rows[i].name)) != 0 ||
            json_object_set_new(node, "order", json_integer(rows[i].sort)) != 0 ||
            json_object_set_new(node, "total", json_integer(total)) != 0 ||
            json_object_set_new(node, "hasChildren", child ? json_true() : json_false()) != 0 ||
            json_object_set_new(node, "badge", json_string(rows[i].badge[0] != '\0' ? rows[i].badge : "total")) != 0 ||
            json_object_set_new(node, "starter", strcmp(rows[i].kind, "starter") == 0 ? json_true() : json_false()) != 0 ||
            json_object_set_new(node, "icon", rows[i].icon != NULL ? json_string(rows[i].icon) : json_null()) != 0 ||
            json_object_set_new(node, "query", rows[i].query != NULL ? json_string(rows[i].query) : json_null()) != 0 ||
            json_object_set_new(node, "marks", marks) != 0 || json_object_set_new(node, "members", members) != 0 ||
            json_array_append_new(nodes, node) != 0) {
            json_decref(marks);
            json_decref(members);
            json_decref(node);
            json_decref(root);
            free_colls(rows, n);
            pav_db_read_end(read);
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
    }
    free_colls(rows, n);
    pav_db_read_end(read);
    *data = root;
    return 0;
}

static int take_id(json_t *args, const char **id, PavError *err) {
    const char *key;
    json_t *value;

    *id = NULL;
    if (!json_is_object(args)) {
        pav_error_set(err, "bad_args", "arguments are not an object", 0);
        return -1;
    }
    json_object_foreach(args, key, value) {
        if (strcmp(key, "id") == 0) {
            *id = json_string_value(value);
        } else {
            char buf[128];

            snprintf(buf, sizeof(buf), "unknown argument %s", key);
            pav_error_set(err, "bad_args", buf, 0);
            return -1;
        }
    }
    return id_ok(*id, err);
}

int pav_cmd_contactsmart_get(json_t *args, json_t **data, PavError *err) {
    const char *id = NULL;
    PavDbRead *read = NULL;
    CollRow *rows = NULL;
    json_t *root;
    json_t *members = NULL;
    json_t *marks;
    int n = 0;
    int at;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (take_id(args, &id, err) != 0 || profile_ready(err) != 0) {
        return -1;
    }
    if (pav_db_read_begin(&read) != 0) {
        pav_error_set(err, "internal", "cannot read collections", 0);
        return -1;
    }
    if (load_colls(pav_db_read_handle(read), &rows, &n, err) != 0) {
        pav_db_read_end(read);
        return -1;
    }
    at = coll_index(rows, n, id);
    if (at < 0) {
        free_colls(rows, n);
        pav_db_read_end(read);
        pav_error_set(err, "not_found", "collection not found", 0);
        return -1;
    }
    if (members_json(pav_db_read_handle(read), id, &members, err) != 0) {
        free_colls(rows, n);
        pav_db_read_end(read);
        return -1;
    }
    marks = pav_marks_array(rows[at].keywords != NULL ? rows[at].keywords : "{}");
    root = json_object();
    if (root == NULL || marks == NULL || json_object_set_new(root, "id", json_string(rows[at].id)) != 0 ||
        json_object_set_new(root, "parentId", rows[at].parent_set ? json_string(rows[at].parent) : json_null()) != 0 ||
        json_object_set_new(root, "name", json_string(rows[at].name)) != 0 ||
        json_object_set_new(root, "badge", json_string(rows[at].badge[0] != '\0' ? rows[at].badge : "total")) != 0 ||
        json_object_set_new(root, "starter", strcmp(rows[at].kind, "starter") == 0 ? json_true() : json_false()) != 0 ||
        json_object_set_new(root, "icon", rows[at].icon != NULL ? json_string(rows[at].icon) : json_null()) != 0 ||
        json_object_set_new(root, "query", rows[at].query != NULL ? json_string(rows[at].query) : json_null()) != 0 ||
        json_object_set_new(root, "marks", marks) != 0 || json_object_set_new(root, "members", members) != 0) {
        json_decref(marks);
        json_decref(members);
        json_decref(root);
        free_colls(rows, n);
        pav_db_read_end(read);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    free_colls(rows, n);
    pav_db_read_end(read);
    *data = root;
    return 0;
}

struct CreateJob {
    char name[CS_NAME_MAX];
    char parent[CS_ID_MAX];
    char query[CS_QUERY_MAX];
    char id[CS_ID_MAX];
    int parent_set;
    int query_set;
    int missing;
};

static int next_id(sqlite3 *db, char *out, size_t n) {
    sqlite3_stmt *stmt = NULL;
    int seq = 1;

    if (sqlite3_prepare_v2(db, "SELECT id FROM contact_smart WHERE id LIKE 'cs:u%'", -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const char *id = (const char *)sqlite3_column_text(stmt, 0);
        int got;

        if (id != NULL && sscanf(id, "cs:u%d", &got) == 1 && got >= seq) {
            seq = got + 1;
        }
    }
    sqlite3_finalize(stmt);
    return snprintf(out, n, "cs:u%d", seq) > 0 && strlen(out) < n ? 0 : -1;
}

static int create_job(void *ctx, sqlite3 *db) {
    struct CreateJob *job = ctx;
    sqlite3_stmt *stmt = NULL;
    int sort = 0;

    if (job->parent_set) {
        if (sqlite3_prepare_v2(db, "SELECT 1 FROM contact_smart WHERE id = ?", -1, &stmt, NULL) != SQLITE_OK) {
            return -1;
        }
        sqlite3_bind_text(stmt, 1, job->parent, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) != SQLITE_ROW) {
            sqlite3_finalize(stmt);
            job->missing = 1;
            return -1;
        }
        sqlite3_finalize(stmt);
        stmt = NULL;
    }
    if (next_id(db, job->id, sizeof(job->id)) != 0) {
        return -1;
    }
    if (sqlite3_prepare_v2(db, "SELECT IFNULL(MAX(sort), -1) + 1 FROM contact_smart", -1, &stmt, NULL) != SQLITE_OK ||
        sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        return -1;
    }
    sort = sqlite3_column_int(stmt, 0);
    sqlite3_finalize(stmt);
    if (sqlite3_prepare_v2(db,
                           "INSERT INTO contact_smart (id, parent_id, name, kind, match_kind, query, icon, badge, sort, "
                           "keywords) VALUES (?, ?, ?, ?, NULL, ?, NULL, 'total', ?, '{}')",
                           -1, &stmt, NULL) != SQLITE_OK ||
        pav_db_bind_text(stmt, 1, job->id) != 0 ||
        pav_db_bind_text(stmt, 2, job->parent_set ? job->parent : NULL) != 0 ||
        pav_db_bind_text(stmt, 3, job->name) != 0 ||
        pav_db_bind_text(stmt, 4, job->query_set ? "search" : "custom") != 0 ||
        pav_db_bind_text(stmt, 5, job->query_set ? job->query : NULL) != 0 || pav_db_bind_int(stmt, 6, sort) != 0 ||
        sqlite3_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        return -1;
    }
    sqlite3_finalize(stmt);
    return 0;
}

int pav_cmd_contactsmart_create(json_t *args, json_t **data, PavError *err) {
    const char *key;
    json_t *value;
    const char *name = NULL;
    const char *parent = NULL;
    const char *query = NULL;
    struct CreateJob job;
    json_t *root;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (!json_is_object(args)) {
        pav_error_set(err, "bad_args", "arguments are not an object", 0);
        return -1;
    }
    json_object_foreach(args, key, value) {
        if (strcmp(key, "name") == 0) {
            name = json_string_value(value);
        } else if (strcmp(key, "parentId") == 0) {
            parent = json_is_null(value) ? NULL : json_string_value(value);
        } else if (strcmp(key, "query") == 0) {
            query = json_is_null(value) ? NULL : json_string_value(value);
        } else {
            char buf[128];

            snprintf(buf, sizeof(buf), "unknown argument %s", key);
            pav_error_set(err, "bad_args", buf, 0);
            return -1;
        }
    }
    if (name_ok(name, err) != 0 || profile_ready(err) != 0) {
        return -1;
    }
    if (query != NULL && query_ok(query, err) != 0) {
        return -1;
    }
    memset(&job, 0, sizeof(job));
    copy_fit(job.name, sizeof(job.name), name);
    if (parent != NULL && parent[0] != '\0') {
        if (id_ok(parent, err) != 0) {
            return -1;
        }
        copy_fit(job.parent, sizeof(job.parent), parent);
        job.parent_set = 1;
    }
    if (query != NULL) {
        copy_fit(job.query, sizeof(job.query), query);
        job.query_set = 1;
    }
    if (pav_db_call(create_job, &job) != 0) {
        pav_error_set(err, job.missing ? "not_found" : "internal",
                      job.missing ? "collection not found" : "cannot create collection", 0);
        return -1;
    }
    root = json_object();
    if (root == NULL || json_object_set_new(root, "id", json_string(job.id)) != 0) {
        json_decref(root);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    pav_log("sync", PAV_INFO, 1, "contact collection created %s", job.id);
    post_changed();
    *data = root;
    return 0;
}

struct RenameJob {
    char id[CS_ID_MAX];
    char name[CS_NAME_MAX];
    int missing;
};

static int rename_job(void *ctx, sqlite3 *db) {
    struct RenameJob *job = ctx;
    sqlite3_stmt *stmt = NULL;

    if (sqlite3_prepare_v2(db, "SELECT 1 FROM contact_smart WHERE id = ?", -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, job->id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        job->missing = 1;
        return -1;
    }
    sqlite3_finalize(stmt);
    if (sqlite3_prepare_v2(db, "UPDATE contact_smart SET name = ? WHERE id = ?", -1, &stmt, NULL) != SQLITE_OK ||
        pav_db_bind_text(stmt, 1, job->name) != 0 || pav_db_bind_text(stmt, 2, job->id) != 0 ||
        sqlite3_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        return -1;
    }
    sqlite3_finalize(stmt);
    return 0;
}

static int take_id_name(json_t *args, const char **id, const char **name, int need_name, PavError *err) {
    const char *key;
    json_t *value;

    *id = NULL;
    if (name != NULL) {
        *name = NULL;
    }
    if (!json_is_object(args)) {
        pav_error_set(err, "bad_args", "arguments are not an object", 0);
        return -1;
    }
    json_object_foreach(args, key, value) {
        if (strcmp(key, "id") == 0) {
            *id = json_string_value(value);
        } else if (need_name && strcmp(key, "name") == 0) {
            *name = json_string_value(value);
        } else {
            char buf[128];

            snprintf(buf, sizeof(buf), "unknown argument %s", key);
            pav_error_set(err, "bad_args", buf, 0);
            return -1;
        }
    }
    if (id_ok(*id, err) != 0) {
        return -1;
    }
    if (need_name && name_ok(*name, err) != 0) {
        return -1;
    }
    return 0;
}

int pav_cmd_contactsmart_rename(json_t *args, json_t **data, PavError *err) {
    const char *id = NULL;
    const char *name = NULL;
    struct RenameJob job;
    json_t *root;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (take_id_name(args, &id, &name, 1, err) != 0 || profile_ready(err) != 0) {
        return -1;
    }
    memset(&job, 0, sizeof(job));
    copy_fit(job.id, sizeof(job.id), id);
    copy_fit(job.name, sizeof(job.name), name);
    if (pav_db_call(rename_job, &job) != 0) {
        pav_error_set(err, job.missing ? "not_found" : "internal",
                      job.missing ? "collection not found" : "cannot rename collection", 0);
        return -1;
    }
    root = json_object();
    if (root == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    post_changed();
    *data = root;
    return 0;
}

struct DeleteJob {
    char id[CS_ID_MAX];
    int missing;
};

static int delete_job(void *ctx, sqlite3 *db) {
    struct DeleteJob *job = ctx;
    sqlite3_stmt *stmt = NULL;

    if (sqlite3_prepare_v2(db, "SELECT 1 FROM contact_smart WHERE id = ?", -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, job->id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        job->missing = 1;
        return -1;
    }
    sqlite3_finalize(stmt);
    if (sqlite3_prepare_v2(db, "DELETE FROM contact_smart WHERE id = ?", -1, &stmt, NULL) != SQLITE_OK ||
        pav_db_bind_text(stmt, 1, job->id) != 0 || sqlite3_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        return -1;
    }
    sqlite3_finalize(stmt);
    return 0;
}

int pav_cmd_contactsmart_delete(json_t *args, json_t **data, PavError *err) {
    const char *id = NULL;
    struct DeleteJob job;
    json_t *root;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (take_id_name(args, &id, NULL, 0, err) != 0 || profile_ready(err) != 0) {
        return -1;
    }
    memset(&job, 0, sizeof(job));
    copy_fit(job.id, sizeof(job.id), id);
    if (pav_db_call(delete_job, &job) != 0) {
        pav_error_set(err, job.missing ? "not_found" : "internal",
                      job.missing ? "collection not found" : "cannot delete collection", 0);
        return -1;
    }
    root = json_object();
    if (root == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    post_changed();
    *data = root;
    return 0;
}

struct SetJob {
    char id[CS_ID_MAX];
    char name[CS_NAME_MAX];
    char badge[16];
    json_t *members;
    const char *icon;
    const char *query;
    int name_set;
    int badge_set;
    int members_set;
    int icon_set;
    int icon_null;
    int query_set;
    int query_null;
    int missing;
    int bad_member;
};

static int split_book(const char *id, char *ra, size_t ra_n, char *book, size_t book_n) {
    const char *slash;

    if (id == NULL) {
        return -1;
    }
    slash = strrchr(id, '/');
    if (slash == NULL || slash == id || slash[1] == '\0') {
        return -1;
    }
    if ((size_t)(slash - id) >= ra_n || strlen(slash + 1) >= book_n) {
        return -1;
    }
    memcpy(ra, id, (size_t)(slash - id));
    ra[slash - id] = '\0';
    memcpy(book, slash + 1, strlen(slash + 1) + 1);
    return 0;
}

static int set_job(void *ctx, sqlite3 *db) {
    struct SetJob *job = ctx;
    sqlite3_stmt *stmt = NULL;
    char kind[16];
    int starter = 0;

    if (sqlite3_prepare_v2(db, "SELECT kind FROM contact_smart WHERE id = ?", -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, job->id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        job->missing = 1;
        return -1;
    }
    copy_fit(kind, sizeof(kind), (const char *)sqlite3_column_text(stmt, 0));
    starter = strcmp(kind, "starter") == 0;
    sqlite3_finalize(stmt);
    if (job->name_set || job->badge_set) {
        if (sqlite3_prepare_v2(db,
                               "UPDATE contact_smart SET name = CASE WHEN ? THEN ? ELSE name END, "
                               "badge = CASE WHEN ? THEN ? ELSE badge END WHERE id = ?",
                               -1, &stmt, NULL) != SQLITE_OK ||
            pav_db_bind_int(stmt, 1, job->name_set) != 0 || pav_db_bind_text(stmt, 2, job->name) != 0 ||
            pav_db_bind_int(stmt, 3, job->badge_set) != 0 || pav_db_bind_text(stmt, 4, job->badge) != 0 ||
            pav_db_bind_text(stmt, 5, job->id) != 0 || sqlite3_step(stmt) != SQLITE_DONE) {
            sqlite3_finalize(stmt);
            return -1;
        }
        sqlite3_finalize(stmt);
    }
    if (job->icon_set && !starter) {
        if (sqlite3_prepare_v2(db, "UPDATE contact_smart SET icon = ? WHERE id = ?", -1, &stmt, NULL) != SQLITE_OK ||
            pav_db_bind_text(stmt, 1, job->icon_null ? NULL : job->icon) != 0 ||
            pav_db_bind_text(stmt, 2, job->id) != 0 || sqlite3_step(stmt) != SQLITE_DONE) {
            sqlite3_finalize(stmt);
            return -1;
        }
        sqlite3_finalize(stmt);
    }
    if (job->query_set && strcmp(kind, "search") == 0) {
        if (sqlite3_prepare_v2(db, "UPDATE contact_smart SET query = ? WHERE id = ?", -1, &stmt, NULL) != SQLITE_OK ||
            pav_db_bind_text(stmt, 1, job->query_null ? NULL : job->query) != 0 ||
            pav_db_bind_text(stmt, 2, job->id) != 0 || sqlite3_step(stmt) != SQLITE_DONE) {
            sqlite3_finalize(stmt);
            return -1;
        }
        sqlite3_finalize(stmt);
    }
    if (job->members_set) {
        size_t i;

        if (sqlite3_prepare_v2(db, "DELETE FROM contact_smart_member WHERE smart_id = ?", -1, &stmt, NULL) != SQLITE_OK ||
            pav_db_bind_text(stmt, 1, job->id) != 0 || sqlite3_step(stmt) != SQLITE_DONE) {
            sqlite3_finalize(stmt);
            return -1;
        }
        sqlite3_finalize(stmt);
        for (i = 0; i < json_array_size(job->members); i++) {
            const char *node = json_string_value(json_array_get(job->members, i));
            char ra[256];
            char book[128];

            if (split_book(node, ra, sizeof(ra), book, sizeof(book)) != 0) {
                job->bad_member = 1;
                return -1;
            }
            if (sqlite3_prepare_v2(db,
                                   "INSERT INTO contact_smart_member (smart_id, ra_id, book_id, included) "
                                   "VALUES (?, ?, ?, 1)",
                                   -1, &stmt, NULL) != SQLITE_OK ||
                pav_db_bind_text(stmt, 1, job->id) != 0 || pav_db_bind_text(stmt, 2, ra) != 0 ||
                pav_db_bind_text(stmt, 3, book) != 0 || sqlite3_step(stmt) != SQLITE_DONE) {
                sqlite3_finalize(stmt);
                return -1;
            }
            sqlite3_finalize(stmt);
        }
        if (starter) {
            sqlite3_stmt *books = NULL;

            if (sqlite3_prepare_v2(db, "SELECT ra_id, id FROM addressbook", -1, &books, NULL) != SQLITE_OK) {
                return -1;
            }
            while (sqlite3_step(books) == SQLITE_ROW) {
                const char *ra = (const char *)sqlite3_column_text(books, 0);
                const char *book = (const char *)sqlite3_column_text(books, 1);
                int want = 0;
                size_t i;

                for (i = 0; i < json_array_size(job->members); i++) {
                    const char *node = json_string_value(json_array_get(job->members, i));
                    char cra[256];
                    char cbook[128];

                    if (split_book(node, cra, sizeof(cra), cbook, sizeof(cbook)) == 0 && ra != NULL && book != NULL &&
                        strcmp(cra, ra) == 0 && strcmp(cbook, book) == 0) {
                        want = 1;
                        break;
                    }
                }
                if (!want) {
                    if (sqlite3_prepare_v2(db,
                                           "INSERT INTO contact_smart_member (smart_id, ra_id, book_id, included) "
                                           "VALUES (?, ?, ?, 0)",
                                           -1, &stmt, NULL) != SQLITE_OK ||
                        pav_db_bind_text(stmt, 1, job->id) != 0 || pav_db_bind_text(stmt, 2, ra) != 0 ||
                        pav_db_bind_text(stmt, 3, book) != 0 || sqlite3_step(stmt) != SQLITE_DONE) {
                        sqlite3_finalize(stmt);
                        sqlite3_finalize(books);
                        return -1;
                    }
                    sqlite3_finalize(stmt);
                }
            }
            sqlite3_finalize(books);
        }
    }
    return 0;
}

int pav_cmd_contactsmart_set(json_t *args, json_t **data, PavError *err) {
    const char *key;
    json_t *value;
    struct SetJob job;
    json_t *root;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    memset(&job, 0, sizeof(job));
    if (!json_is_object(args)) {
        pav_error_set(err, "bad_args", "arguments are not an object", 0);
        return -1;
    }
    json_object_foreach(args, key, value) {
        if (strcmp(key, "id") == 0) {
            const char *id = json_string_value(value);

            if (id_ok(id, err) != 0) {
                return -1;
            }
            copy_fit(job.id, sizeof(job.id), id);
        } else if (strcmp(key, "name") == 0) {
            const char *name = json_string_value(value);

            if (name_ok(name, err) != 0) {
                return -1;
            }
            copy_fit(job.name, sizeof(job.name), name);
            job.name_set = 1;
        } else if (strcmp(key, "badge") == 0) {
            const char *badge = json_string_value(value);

            if (badge == NULL || strcmp(badge, "total") != 0) {
                pav_error_set(err, "bad_args", "badge must be total", 0);
                return -1;
            }
            copy_fit(job.badge, sizeof(job.badge), badge);
            job.badge_set = 1;
        } else if (strcmp(key, "members") == 0) {
            if (!json_is_array(value)) {
                pav_error_set(err, "bad_args", "members must be an array", 0);
                return -1;
            }
            job.members = value;
            job.members_set = 1;
        } else if (strcmp(key, "icon") == 0) {
            job.icon_set = 1;
            if (json_is_null(value)) {
                job.icon_null = 1;
            } else {
                job.icon = json_string_value(value);
                if (icon_ok(job.icon, err) != 0) {
                    return -1;
                }
            }
        } else if (strcmp(key, "query") == 0) {
            job.query_set = 1;
            if (json_is_null(value)) {
                job.query_null = 1;
            } else {
                job.query = json_string_value(value);
                if (query_ok(job.query, err) != 0) {
                    return -1;
                }
            }
        } else {
            char buf[128];

            snprintf(buf, sizeof(buf), "unknown argument %s", key);
            pav_error_set(err, "bad_args", buf, 0);
            return -1;
        }
    }
    if (job.id[0] == '\0') {
        pav_error_set(err, "bad_args", "id must be a collection id", 0);
        return -1;
    }
    if (profile_ready(err) != 0) {
        return -1;
    }
    if (pav_db_call(set_job, &job) != 0) {
        if (job.missing) {
            pav_error_set(err, "not_found", "collection not found", 0);
        } else if (job.bad_member) {
            pav_error_set(err, "bad_args", "members must be <raId>/<bookId>", 0);
        } else {
            pav_error_set(err, "internal", "cannot update collection", 0);
        }
        return -1;
    }
    root = json_object();
    if (root == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    post_changed();
    *data = root;
    return 0;
}
