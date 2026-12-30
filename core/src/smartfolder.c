/* N-6a. Local smart folders. Membership is live from mailbox roles and
   names, plus include and exclude rows. Counts come from the store. */

#include "smartfolder.h"

#include "pav_db.h"
#include "pav_query.h"
#include "pav_search.h"
#include "pavillion.h"

#include <jansson.h>
#include <sqlite3.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PAV_SMART_NAME_MAX 128
#define PAV_SMART_ID_MAX 64
#define PAV_SMART_MEMBERS_MAX 4096
#define PAV_SMART_ICON_MAX 4096

typedef struct FolderRow {
    char id[PAV_SMART_ID_MAX];
    char parent[PAV_SMART_ID_MAX];
    char name[PAV_SMART_NAME_MAX];
    char badge[16];
    char match_role[32];
    char match_name[PAV_SMART_NAME_MAX];
    int sort_order;
    int starter;
    int parent_set;
    int role_set;
    int name_set;
    char *icon;
    char *query;
} FolderRow;

typedef struct MailboxRow {
    char ra_id[256];
    char id[128];
    char name[256];
    char role[32];
} MailboxRow;

typedef struct MemberRow {
    char folder_id[PAV_SMART_ID_MAX];
    char ra_id[256];
    char mailbox_id[128];
    int included;
} MemberRow;

typedef struct MemberKey {
    char ra_id[256];
    char mailbox_id[128];
} MemberKey;

static int profile_ready(PavError *err) {
    PavConfigLoad *load = pav_core_load();

    if (load == NULL || load->profile == NULL || strcmp(load->state, "ready") != 0) {
        pav_error_set(err, "not_ready", "profile is not ready", 0);
        return -1;
    }
    return 0;
}

static int ascii_eq_ci(const char *a, const char *b) {
    if (a == NULL || b == NULL) {
        return 0;
    }
    while (*a != '\0' && *b != '\0') {
        unsigned char ca = (unsigned char)*a++;
        unsigned char cb = (unsigned char)*b++;

        if (ca >= 'A' && ca <= 'Z') {
            ca = (unsigned char)(ca - 'A' + 'a');
        }
        if (cb >= 'A' && cb <= 'Z') {
            cb = (unsigned char)(cb - 'A' + 'a');
        }
        if (ca != cb) {
            return 0;
        }
    }
    return *a == *b;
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

static void free_folders(FolderRow *rows, int n) {
    int i;

    if (rows == NULL) {
        return;
    }
    for (i = 0; i < n; i++) {
        free(rows[i].icon);
        free(rows[i].query);
    }
    free(rows);
}

static int query_ok(const char *query, PavError *err) {
    PavQuery *parsed = NULL;
    char msg[128];

    if (query == NULL || query[0] == '\0') {
        pav_error_set(err, "bad_args", "query must be a string", 0);
        return -1;
    }
    if (strlen(query) > PAV_QUERY_MAX) {
        pav_error_set(err, "bad_args", "query is too long", 0);
        return -1;
    }
    msg[0] = '\0';
    if (pav_query_parse(query, &parsed, msg, sizeof(msg)) != 0) {
        pav_error_set(err, "bad_args", msg[0] != '\0' ? msg : "query is empty", 0);
        return -1;
    }
    pav_query_free(parsed);
    return 0;
}

static int icon_ok(const char *icon, PavError *err) {
    if (icon == NULL) {
        return 0;
    }
    if (strlen(icon) > PAV_SMART_ICON_MAX) {
        pav_error_set(err, "bad_args", "icon is too long", 0);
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

static int name_ok(const char *name, PavError *err) {
    if (name == NULL || name[0] == '\0') {
        pav_error_set(err, "bad_args", "name must be a string", 0);
        return -1;
    }
    if (strlen(name) >= PAV_SMART_NAME_MAX) {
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
    if (strlen(id) >= PAV_SMART_ID_MAX || strncmp(id, "sf:", 3) != 0) {
        pav_error_set(err, "bad_args", "id must be a smart folder id", 0);
        return -1;
    }
    return 0;
}

static int badge_ok(const char *badge) {
    return badge != NULL &&
           (strcmp(badge, "unread") == 0 || strcmp(badge, "total") == 0 || strcmp(badge, "size") == 0);
}

static void post_changed(void) {
    pav_event_post("mail.mailboxes_changed", "{\"accountId\":\"\"}");
}

static int load_folders(sqlite3 *db, FolderRow **out, int *n_out, PavError *err) {
    sqlite3_stmt *stmt = NULL;
    FolderRow *rows = NULL;
    int n = 0;
    int cap = 0;
    int rc;

    *out = NULL;
    *n_out = 0;
    rc = sqlite3_prepare_v2(db,
                            "SELECT id, parent_id, name, sort_order, badge, match_role, match_name, starter, "
                            "icon, query FROM smart_folder ORDER BY sort_order, id",
                            -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        pav_error_set(err, "internal", "cannot read smart folders", 0);
        return -1;
    }
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        FolderRow *grown;
        const char *id = (const char *)sqlite3_column_text(stmt, 0);
        const char *parent = (const char *)sqlite3_column_text(stmt, 1);
        const char *name = (const char *)sqlite3_column_text(stmt, 2);
        const char *badge = (const char *)sqlite3_column_text(stmt, 4);
        const char *role = (const char *)sqlite3_column_text(stmt, 5);
        const char *match_name = (const char *)sqlite3_column_text(stmt, 6);

        if (n == cap) {
            int next = cap == 0 ? 8 : cap * 2;

            grown = realloc(rows, (size_t)next * sizeof(*rows));
            if (grown == NULL) {
                free_folders(rows, n);
                sqlite3_finalize(stmt);
                pav_error_set(err, "internal", "out of memory", 0);
                return -1;
            }
            rows = grown;
            cap = next;
        }
        memset(&rows[n], 0, sizeof(rows[n]));
        if (!copy_fit(rows[n].id, sizeof(rows[n].id), id) || !copy_fit(rows[n].name, sizeof(rows[n].name), name) ||
            !copy_fit(rows[n].badge, sizeof(rows[n].badge), badge != NULL ? badge : "unread")) {
            free_folders(rows, n);
            sqlite3_finalize(stmt);
            pav_error_set(err, "internal", "cannot read smart folders", 0);
            return -1;
        }
        {
            const char *icon = (const char *)sqlite3_column_text(stmt, 8);
            const char *query = (const char *)sqlite3_column_text(stmt, 9);

            if (icon != NULL && icon[0] != '\0') {
                rows[n].icon = dup_text(icon);
                if (rows[n].icon == NULL) {
                    free_folders(rows, n);
                    sqlite3_finalize(stmt);
                    pav_error_set(err, "internal", "out of memory", 0);
                    return -1;
                }
            }
            if (query != NULL && query[0] != '\0') {
                rows[n].query = dup_text(query);
                if (rows[n].query == NULL) {
                    free(rows[n].icon);
                    free_folders(rows, n);
                    sqlite3_finalize(stmt);
                    pav_error_set(err, "internal", "out of memory", 0);
                    return -1;
                }
            }
        }
        rows[n].sort_order = sqlite3_column_int(stmt, 3);
        rows[n].starter = sqlite3_column_int(stmt, 7) != 0;
        if (parent != NULL && parent[0] != '\0' && copy_fit(rows[n].parent, sizeof(rows[n].parent), parent)) {
            rows[n].parent_set = 1;
        }
        if (role != NULL && role[0] != '\0' && copy_fit(rows[n].match_role, sizeof(rows[n].match_role), role)) {
            rows[n].role_set = 1;
        }
        if (match_name != NULL && match_name[0] != '\0' &&
            copy_fit(rows[n].match_name, sizeof(rows[n].match_name), match_name)) {
            rows[n].name_set = 1;
        }
        n++;
    }
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        free_folders(rows, n);
        pav_error_set(err, "internal", "cannot read smart folders", 0);
        return -1;
    }
    *out = rows;
    *n_out = n;
    return 0;
}

static int find_folder(const FolderRow *rows, int n, const char *id) {
    int i;

    for (i = 0; i < n; i++) {
        if (strcmp(rows[i].id, id) == 0) {
            return i;
        }
    }
    return -1;
}

static int load_mailboxes(sqlite3 *db, MailboxRow **out, int *n_out, PavError *err) {
    sqlite3_stmt *stmt = NULL;
    MailboxRow *rows = NULL;
    int n = 0;
    int cap = 0;
    int rc;

    *out = NULL;
    *n_out = 0;
    rc = sqlite3_prepare_v2(db, "SELECT ra_id, id, IFNULL(name, ''), IFNULL(role, '') FROM mailbox", -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        pav_error_set(err, "internal", "cannot read smart folders", 0);
        return -1;
    }
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        MailboxRow *grown;

        if (n == cap) {
            int next = cap == 0 ? 16 : cap * 2;

            grown = realloc(rows, (size_t)next * sizeof(*rows));
            if (grown == NULL) {
                free(rows);
                sqlite3_finalize(stmt);
                pav_error_set(err, "internal", "out of memory", 0);
                return -1;
            }
            rows = grown;
            cap = next;
        }
        memset(&rows[n], 0, sizeof(rows[n]));
        if (!copy_fit(rows[n].ra_id, sizeof(rows[n].ra_id), (const char *)sqlite3_column_text(stmt, 0)) ||
            !copy_fit(rows[n].id, sizeof(rows[n].id), (const char *)sqlite3_column_text(stmt, 1)) ||
            !copy_fit(rows[n].name, sizeof(rows[n].name), (const char *)sqlite3_column_text(stmt, 2)) ||
            !copy_fit(rows[n].role, sizeof(rows[n].role), (const char *)sqlite3_column_text(stmt, 3))) {
            free(rows);
            sqlite3_finalize(stmt);
            pav_error_set(err, "internal", "cannot read smart folders", 0);
            return -1;
        }
        n++;
    }
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        free(rows);
        pav_error_set(err, "internal", "cannot read smart folders", 0);
        return -1;
    }
    *out = rows;
    *n_out = n;
    return 0;
}

static int load_overrides(sqlite3 *db, MemberRow **out, int *n_out, PavError *err) {
    sqlite3_stmt *stmt = NULL;
    MemberRow *rows = NULL;
    int n = 0;
    int cap = 0;
    int rc;

    *out = NULL;
    *n_out = 0;
    rc = sqlite3_prepare_v2(db, "SELECT folder_id, ra_id, mailbox_id, included FROM smart_folder_member", -1, &stmt,
                            NULL);
    if (rc != SQLITE_OK) {
        pav_error_set(err, "internal", "cannot read smart folders", 0);
        return -1;
    }
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        MemberRow *grown;

        if (n == cap) {
            int next = cap == 0 ? 8 : cap * 2;

            grown = realloc(rows, (size_t)next * sizeof(*rows));
            if (grown == NULL) {
                free(rows);
                sqlite3_finalize(stmt);
                pav_error_set(err, "internal", "out of memory", 0);
                return -1;
            }
            rows = grown;
            cap = next;
        }
        memset(&rows[n], 0, sizeof(rows[n]));
        if (!copy_fit(rows[n].folder_id, sizeof(rows[n].folder_id), (const char *)sqlite3_column_text(stmt, 0)) ||
            !copy_fit(rows[n].ra_id, sizeof(rows[n].ra_id), (const char *)sqlite3_column_text(stmt, 1)) ||
            !copy_fit(rows[n].mailbox_id, sizeof(rows[n].mailbox_id), (const char *)sqlite3_column_text(stmt, 2))) {
            free(rows);
            sqlite3_finalize(stmt);
            pav_error_set(err, "internal", "cannot read smart folders", 0);
            return -1;
        }
        rows[n].included = sqlite3_column_int(stmt, 3) != 0;
        n++;
    }
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        free(rows);
        pav_error_set(err, "internal", "cannot read smart folders", 0);
        return -1;
    }
    *out = rows;
    *n_out = n;
    return 0;
}

static int key_eq(const MemberKey *key, const char *ra_id, const char *mailbox_id) {
    return strcmp(key->ra_id, ra_id) == 0 && strcmp(key->mailbox_id, mailbox_id) == 0;
}

static int add_key(MemberKey **keys, int *n, int *cap, const char *ra_id, const char *mailbox_id, PavError *err) {
    int i;
    MemberKey *grown;

    for (i = 0; i < *n; i++) {
        if (key_eq(&(*keys)[i], ra_id, mailbox_id)) {
            return 0;
        }
    }
    if (*n >= PAV_SMART_MEMBERS_MAX) {
        pav_error_set(err, "internal", "too many smart folder members", 0);
        return -1;
    }
    if (*n == *cap) {
        int next = *cap == 0 ? 8 : *cap * 2;

        grown = realloc(*keys, (size_t)next * sizeof(**keys));
        if (grown == NULL) {
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
        *keys = grown;
        *cap = next;
    }
    if (!copy_fit((*keys)[*n].ra_id, sizeof((*keys)[*n].ra_id), ra_id) ||
        !copy_fit((*keys)[*n].mailbox_id, sizeof((*keys)[*n].mailbox_id), mailbox_id)) {
        pav_error_set(err, "internal", "cannot read smart folders", 0);
        return -1;
    }
    (*n)++;
    return 0;
}

static void drop_key(MemberKey *keys, int *n, const char *ra_id, const char *mailbox_id) {
    int i;

    for (i = 0; i < *n; i++) {
        if (key_eq(&keys[i], ra_id, mailbox_id)) {
            keys[i] = keys[*n - 1];
            (*n)--;
            return;
        }
    }
}

static int live_match(const FolderRow *folder, const MailboxRow *box) {
    if (folder->role_set && box->role[0] != '\0' && strcmp(folder->match_role, box->role) == 0) {
        return 1;
    }
    if (folder->name_set && ascii_eq_ci(folder->match_name, box->name)) {
        return 1;
    }
    return 0;
}

static int folder_members(const FolderRow *folder, const MailboxRow *boxes, int box_n, const MemberRow *overs,
                          int over_n, MemberKey **keys, int *n, int *cap, PavError *err) {
    int i;

    for (i = 0; i < box_n; i++) {
        if (live_match(folder, &boxes[i]) &&
            add_key(keys, n, cap, boxes[i].ra_id, boxes[i].id, err) != 0) {
            return -1;
        }
    }
    for (i = 0; i < over_n; i++) {
        if (strcmp(overs[i].folder_id, folder->id) != 0) {
            continue;
        }
        if (overs[i].included) {
            if (add_key(keys, n, cap, overs[i].ra_id, overs[i].mailbox_id, err) != 0) {
                return -1;
            }
        } else {
            drop_key(*keys, n, overs[i].ra_id, overs[i].mailbox_id);
        }
    }
    return 0;
}

static int collect_desc(const FolderRow *rows, int n, const char *id, char ids[][PAV_SMART_ID_MAX], int *count,
                        PavError *err) {
    int i;
    int seen;

    if (*count >= 256) {
        pav_error_set(err, "internal", "too many smart folders", 0);
        return -1;
    }
    for (seen = 0; seen < *count; seen++) {
        if (strcmp(ids[seen], id) == 0) {
            return 0;
        }
    }
    if (!copy_fit(ids[*count], PAV_SMART_ID_MAX, id)) {
        pav_error_set(err, "internal", "cannot read smart folders", 0);
        return -1;
    }
    (*count)++;
    for (i = 0; i < n; i++) {
        if (rows[i].parent_set && strcmp(rows[i].parent, id) == 0) {
            if (collect_desc(rows, n, rows[i].id, ids, count, err) != 0) {
                return -1;
            }
        }
    }
    return 0;
}

static int resolve_keys(sqlite3 *db, const char *folder_id, int descendants, MemberKey **keys_out, int *n_out,
                        FolderRow **folders_out, int *folder_n_out, PavError *err) {
    FolderRow *folders = NULL;
    MailboxRow *boxes = NULL;
    MemberRow *overs = NULL;
    MemberKey *keys = NULL;
    char ids[256][PAV_SMART_ID_MAX];
    int folder_n = 0;
    int box_n = 0;
    int over_n = 0;
    int key_n = 0;
    int key_cap = 0;
    int id_n = 0;
    int i;
    int at;

    *keys_out = NULL;
    *n_out = 0;
    if (folders_out != NULL) {
        *folders_out = NULL;
        *folder_n_out = 0;
    }
    if (load_folders(db, &folders, &folder_n, err) != 0) {
        return -1;
    }
    at = find_folder(folders, folder_n, folder_id);
    if (at < 0) {
        free_folders(folders, folder_n);
        pav_error_set(err, "not_found", "smart folder is not in the store", 0);
        return -1;
    }
    if (load_mailboxes(db, &boxes, &box_n, err) != 0 || load_overrides(db, &overs, &over_n, err) != 0) {
        free_folders(folders, folder_n);
        free(boxes);
        free(overs);
        return -1;
    }
    if (descendants) {
        if (collect_desc(folders, folder_n, folder_id, ids, &id_n, err) != 0) {
            free_folders(folders, folder_n);
            free(boxes);
            free(overs);
            return -1;
        }
    } else {
        copy_fit(ids[0], PAV_SMART_ID_MAX, folder_id);
        id_n = 1;
    }
    for (i = 0; i < id_n; i++) {
        int fi = find_folder(folders, folder_n, ids[i]);

        if (fi < 0) {
            continue;
        }
        if (folder_members(&folders[fi], boxes, box_n, overs, over_n, &keys, &key_n, &key_cap, err) != 0) {
            free_folders(folders, folder_n);
            free(boxes);
            free(overs);
            free(keys);
            return -1;
        }
    }
    free(boxes);
    free(overs);
    if (folders_out != NULL) {
        *folders_out = folders;
        *folder_n_out = folder_n;
    } else {
        free_folders(folders, folder_n);
    }
    *keys_out = keys;
    *n_out = key_n;
    return 0;
}

static int keys_json(const MemberKey *keys, int n, char **out, PavError *err) {
    json_t *arr = json_array();
    char *dump;
    int i;

    *out = NULL;
    if (arr == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    for (i = 0; i < n; i++) {
        json_t *pair = json_array();

        if (pair == NULL || json_array_append_new(pair, json_string(keys[i].ra_id)) != 0 ||
            json_array_append_new(pair, json_string(keys[i].mailbox_id)) != 0 || json_array_append_new(arr, pair) != 0) {
            json_decref(pair);
            json_decref(arr);
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
    }
    dump = json_dumps(arr, JSON_COMPACT);
    json_decref(arr);
    if (dump == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    *out = dump;
    return 0;
}

int pav_smart_member_json(sqlite3 *db, const char *folder_id, char **json_out, PavError *err) {
    MemberKey *keys = NULL;
    int n = 0;
    int rc;

    *json_out = NULL;
    if (id_ok(folder_id, err) != 0) {
        return -1;
    }
    rc = resolve_keys(db, folder_id, 1, &keys, &n, NULL, NULL, err);
    if (rc != 0) {
        return -1;
    }
    rc = keys_json(keys, n, json_out, err);
    free(keys);
    return rc;
}

static int id_in_array(json_t *arr, const char *id) {
    size_t i;

    for (i = 0; i < json_array_size(arr); i++) {
        const char *have = json_string_value(json_array_get(arr, i));

        if (have != NULL && strcmp(have, id) == 0) {
            return 1;
        }
    }
    return 0;
}

int pav_smart_hit_json(sqlite3 *db, const char *folder_id, char **json_out, PavError *err) {
    FolderRow *folders = NULL;
    json_t *ids = NULL;
    char desc[256][PAV_SMART_ID_MAX];
    char *dump;
    int folder_n = 0;
    int desc_n = 0;
    int i;

    *json_out = NULL;
    if (id_ok(folder_id, err) != 0) {
        return -1;
    }
    if (load_folders(db, &folders, &folder_n, err) != 0) {
        return -1;
    }
    if (find_folder(folders, folder_n, folder_id) < 0) {
        free_folders(folders, folder_n);
        pav_error_set(err, "not_found", "smart folder is not in the store", 0);
        return -1;
    }
    if (collect_desc(folders, folder_n, folder_id, desc, &desc_n, err) != 0) {
        free_folders(folders, folder_n);
        return -1;
    }
    ids = json_array();
    if (ids == NULL) {
        free_folders(folders, folder_n);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    for (i = 0; i < desc_n; i++) {
        int at = find_folder(folders, folder_n, desc[i]);
        json_t *reply = NULL;
        json_t *messages;
        size_t m;

        if (at < 0 || folders[at].query == NULL) {
            continue;
        }
        if (pav_search_on_db(db, folders[at].query, &reply, err) != 0) {
            json_decref(ids);
            free_folders(folders, folder_n);
            return -1;
        }
        messages = json_object_get(reply, "messages");
        for (m = 0; json_is_array(messages) && m < json_array_size(messages); m++) {
            const char *id = json_string_value(json_object_get(json_array_get(messages, m), "id"));

            if (id == NULL || id[0] == '\0' || id_in_array(ids, id)) {
                continue;
            }
            if (json_array_append_new(ids, json_string(id)) != 0) {
                json_decref(reply);
                json_decref(ids);
                free_folders(folders, folder_n);
                pav_error_set(err, "internal", "out of memory", 0);
                return -1;
            }
        }
        json_decref(reply);
    }
    free_folders(folders, folder_n);
    dump = json_dumps(ids, JSON_COMPACT);
    json_decref(ids);
    if (dump == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    *json_out = dump;
    return 0;
}

static int count_members(sqlite3 *db, const char *members_json, const char *hits_json, int64_t *unread, int64_t *total,
                         int64_t *size, PavError *err) {
    sqlite3_stmt *stmt = NULL;
    int rc;
    const char *hits = hits_json != NULL ? hits_json : "[]";

    *unread = 0;
    *total = 0;
    *size = 0;
    rc = sqlite3_prepare_v2(db,
                            "SELECT COUNT(*), "
                            "SUM(CASE WHEN IFNULL(e.seen, 0) = 0 AND IFNULL(e.draft, 0) = 0 THEN 1 ELSE 0 END), "
                            "SUM(IFNULL(e.size, 0)) FROM email e WHERE ("
                            "e.rowid IN ("
                            "SELECT em.email_rowid FROM email_mailbox em, json_each(?1) "
                            "WHERE em.ra_id = json_extract(json_each.value, '$[0]') "
                            "AND em.mailbox_id = json_extract(json_each.value, '$[1]')) "
                            "OR e.id IN (SELECT value FROM json_each(?2))) AND " PAV_SQL_NOT_DELETED,
                            -1, &stmt, NULL);
    if (rc != SQLITE_OK || pav_db_bind_text(stmt, 1, members_json) != 0 || pav_db_bind_text(stmt, 2, hits) != 0) {
        sqlite3_finalize(stmt);
        pav_error_set(err, "internal", "cannot read smart folders", 0);
        return -1;
    }
    rc = sqlite3_step(stmt);
    if (rc != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        pav_error_set(err, "internal", "cannot read smart folders", 0);
        return -1;
    }
    *total = sqlite3_column_int64(stmt, 0);
    *unread = sqlite3_column_type(stmt, 1) == SQLITE_NULL ? 0 : sqlite3_column_int64(stmt, 1);
    *size = sqlite3_column_type(stmt, 2) == SQLITE_NULL ? 0 : sqlite3_column_int64(stmt, 2);
    sqlite3_finalize(stmt);
    return 0;
}

static int folder_exists_db(sqlite3 *db, const char *id) {
    sqlite3_stmt *stmt = NULL;
    int found = 0;

    if (sqlite3_prepare_v2(db, "SELECT 1 FROM smart_folder WHERE id = ?1", -1, &stmt, NULL) != SQLITE_OK ||
        pav_db_bind_text(stmt, 1, id) != 0) {
        sqlite3_finalize(stmt);
        return -1;
    }
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        found = 1;
    }
    sqlite3_finalize(stmt);
    return found;
}

static int mailbox_node_id(char *dst, size_t n, const char *ra_id, const char *mailbox_id);

/* Mailbox node ids for this folder alone. Nested smart folders are separate rows. */
static int member_node_ids(const MemberKey *keys, int n, json_t **out, PavError *err) {
    json_t *arr = json_array();
    int i;

    *out = NULL;
    if (arr == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    for (i = 0; i < n; i++) {
        char node_id[400];

        if (!mailbox_node_id(node_id, sizeof(node_id), keys[i].ra_id, keys[i].mailbox_id) ||
            json_array_append_new(arr, json_string(node_id)) != 0) {
            json_decref(arr);
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
    }
    *out = arr;
    return 0;
}

int pav_cmd_smartfolder_list(json_t *args, json_t **data, PavError *err) {
    PavDbRead *read = NULL;
    FolderRow *folders = NULL;
    json_t *root;
    json_t *nodes;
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
        pav_error_set(err, "internal", "cannot read smart folders", 0);
        return -1;
    }
    if (load_folders(pav_db_read_handle(read), &folders, &n, err) != 0) {
        pav_db_read_end(read);
        return -1;
    }
    nodes = json_array();
    root = json_object();
    if (nodes == NULL || root == NULL || json_object_set_new(root, "nodes", nodes) != 0) {
        json_decref(nodes);
        json_decref(root);
        free_folders(folders, n);
        pav_db_read_end(read);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    for (i = 0; i < n; i++) {
        MemberKey *keys = NULL;
        MemberKey *own = NULL;
        char *members = NULL;
        char *hits = NULL;
        json_t *node;
        json_t *member_ids = NULL;
        int64_t unread = 0;
        int64_t total = 0;
        int64_t size = 0;
        int key_n = 0;
        int own_n = 0;
        int child = 0;
        int j;

        if (resolve_keys(pav_db_read_handle(read), folders[i].id, 1, &keys, &key_n, NULL, NULL, err) != 0 ||
            keys_json(keys, key_n, &members, err) != 0 ||
            pav_smart_hit_json(pav_db_read_handle(read), folders[i].id, &hits, err) != 0 ||
            count_members(pav_db_read_handle(read), members, hits, &unread, &total, &size, err) != 0 ||
            resolve_keys(pav_db_read_handle(read), folders[i].id, 0, &own, &own_n, NULL, NULL, err) != 0) {
            free(keys);
            free(own);
            free(members);
            free(hits);
            json_decref(root);
            free_folders(folders, n);
            pav_db_read_end(read);
            return -1;
        }
        free(keys);
        free(members);
        free(hits);
        if (member_node_ids(own, own_n, &member_ids, err) != 0) {
            free(own);
            json_decref(root);
            free_folders(folders, n);
            pav_db_read_end(read);
            return -1;
        }
        free(own);
        for (j = 0; j < n; j++) {
            if (folders[j].parent_set && strcmp(folders[j].parent, folders[i].id) == 0) {
                child = 1;
                break;
            }
        }
        node = json_object();
        if (node == NULL) {
            json_decref(member_ids);
            json_decref(root);
            free_folders(folders, n);
            pav_db_read_end(read);
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
        if (json_object_set_new(node, "id", json_string(folders[i].id)) != 0 ||
            json_object_set_new(node, "parentId",
                                folders[i].parent_set ? json_string(folders[i].parent) : json_null()) != 0 ||
            json_object_set_new(node, "kind", json_string("smart")) != 0 ||
            json_object_set_new(node, "label", json_string(folders[i].name)) != 0 ||
            json_object_set_new(node, "role", folders[i].role_set ? json_string(folders[i].match_role) : json_null()) !=
                0 ||
            json_object_set_new(node, "order", json_integer(folders[i].sort_order)) != 0 ||
            json_object_set_new(node, "unread", json_integer(unread)) != 0 ||
            json_object_set_new(node, "total", json_integer(total)) != 0 ||
            json_object_set_new(node, "sizeBytes", json_integer(size)) != 0 ||
            json_object_set_new(node, "hasChildren", (child || own_n > 0) ? json_true() : json_false()) != 0 ||
            json_object_set_new(node, "badge", json_string(folders[i].badge)) != 0 ||
            json_object_set_new(node, "starter", folders[i].starter ? json_true() : json_false()) != 0 ||
            json_object_set_new(node, "icon", folders[i].icon != NULL ? json_string(folders[i].icon) : json_null()) !=
                0 ||
            json_object_set_new(node, "query", folders[i].query != NULL ? json_string(folders[i].query) : json_null()) !=
                0) {
            json_decref(member_ids);
            json_decref(node);
            json_decref(root);
            free_folders(folders, n);
            pav_db_read_end(read);
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
        /* set_new steals member_ids, including when it fails. */
        if (json_object_set_new(node, "members", member_ids) != 0 || json_array_append_new(nodes, node) != 0) {
            json_decref(node);
            json_decref(root);
            free_folders(folders, n);
            pav_db_read_end(read);
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
    }
    free_folders(folders, n);
    pav_db_read_end(read);
    *data = root;
    return 0;
}

static int mailbox_node_id(char *dst, size_t n, const char *ra_id, const char *mailbox_id) {
    int wrote = snprintf(dst, n, "mbx:%s:%s", ra_id, mailbox_id);

    return wrote > 0 && (size_t)wrote < n;
}

int pav_cmd_smartfolder_get(json_t *args, json_t **data, PavError *err) {
    const char *key;
    json_t *value;
    const char *id = NULL;
    PavDbRead *read = NULL;
    FolderRow *folders = NULL;
    MemberKey *keys = NULL;
    json_t *root;
    json_t *members;
    int folder_n = 0;
    int key_n = 0;
    int at;
    int i;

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
        if (strcmp(key, "id") == 0) {
            id = json_string_value(value);
        } else {
            char buf[128];

            snprintf(buf, sizeof(buf), "unknown argument %s", key);
            pav_error_set(err, "bad_args", buf, 0);
            return -1;
        }
    }
    if (id_ok(id, err) != 0 || profile_ready(err) != 0) {
        return -1;
    }
    if (pav_db_read_begin(&read) != 0) {
        pav_error_set(err, "internal", "cannot read smart folders", 0);
        return -1;
    }
    if (resolve_keys(pav_db_read_handle(read), id, 0, &keys, &key_n, &folders, &folder_n, err) != 0) {
        pav_db_read_end(read);
        return -1;
    }
    at = find_folder(folders, folder_n, id);
    members = json_array();
    root = json_object();
    if (at < 0 || members == NULL || root == NULL) {
        json_decref(members);
        json_decref(root);
        free_folders(folders, folder_n);
        free(keys);
        pav_db_read_end(read);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    for (i = 0; i < key_n; i++) {
        char node_id[400];

        if (!mailbox_node_id(node_id, sizeof(node_id), keys[i].ra_id, keys[i].mailbox_id) ||
            json_array_append_new(members, json_string(node_id)) != 0) {
            json_decref(members);
            json_decref(root);
            free_folders(folders, folder_n);
            free(keys);
            pav_db_read_end(read);
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
    }
    if (json_object_set_new(root, "id", json_string(folders[at].id)) != 0 ||
        json_object_set_new(root, "parentId", folders[at].parent_set ? json_string(folders[at].parent) : json_null()) !=
            0 ||
        json_object_set_new(root, "name", json_string(folders[at].name)) != 0 ||
        json_object_set_new(root, "badge", json_string(folders[at].badge)) != 0 ||
        json_object_set_new(root, "matchRole",
                            folders[at].role_set ? json_string(folders[at].match_role) : json_null()) != 0 ||
        json_object_set_new(root, "matchName",
                            folders[at].name_set ? json_string(folders[at].match_name) : json_null()) != 0 ||
        json_object_set_new(root, "starter", folders[at].starter ? json_true() : json_false()) != 0 ||
        json_object_set_new(root, "members", members) != 0 ||
        json_object_set_new(root, "icon", folders[at].icon != NULL ? json_string(folders[at].icon) : json_null()) != 0 ||
        json_object_set_new(root, "query", folders[at].query != NULL ? json_string(folders[at].query) : json_null()) !=
            0) {
        json_decref(root);
        free_folders(folders, folder_n);
        free(keys);
        pav_db_read_end(read);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    free_folders(folders, folder_n);
    free(keys);
    pav_db_read_end(read);
    *data = root;
    return 0;
}

struct CreateJob {
    char name[PAV_SMART_NAME_MAX];
    char parent[PAV_SMART_ID_MAX];
    char id[PAV_SMART_ID_MAX];
    char query[PAV_QUERY_MAX + 1];
    int parent_set;
    int query_set;
    int missing;
    int bad_parent;
};

static int create_job(void *ctx, sqlite3 *db) {
    struct CreateJob *job = ctx;
    sqlite3_stmt *stmt = NULL;
    int next = 1;
    int order = 0;
    int rc;

    if (job->parent_set) {
        int found = folder_exists_db(db, job->parent);

        if (found < 0) {
            return -1;
        }
        if (!found) {
            job->missing = 1;
            return -1;
        }
    }
    if (sqlite3_prepare_v2(db, "SELECT id FROM smart_folder WHERE id LIKE 'sf:u%'", -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        const char *id = (const char *)sqlite3_column_text(stmt, 0);
        int n;

        if (id != NULL && sscanf(id, "sf:u%d", &n) == 1 && n >= next) {
            next = n + 1;
        }
    }
    sqlite3_finalize(stmt);
    stmt = NULL;
    if (snprintf(job->id, sizeof(job->id), "sf:u%d", next) < 0) {
        return -1;
    }
    if (sqlite3_prepare_v2(db,
                           "SELECT IFNULL(MAX(sort_order), -1) + 1 FROM smart_folder WHERE "
                           "((?1 IS NULL AND parent_id IS NULL) OR parent_id = ?1)",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    if (job->parent_set) {
        if (pav_db_bind_text(stmt, 1, job->parent) != 0) {
            sqlite3_finalize(stmt);
            return -1;
        }
    } else if (pav_db_bind_null(stmt, 1) != 0) {
        sqlite3_finalize(stmt);
        return -1;
    }
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        order = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
    stmt = NULL;
    if (sqlite3_prepare_v2(db,
                           "INSERT INTO smart_folder (id, parent_id, name, sort_order, badge, starter, query) "
                           "VALUES (?1, ?2, ?3, ?4, 'unread', 0, ?5)",
                           -1, &stmt, NULL) != SQLITE_OK ||
        pav_db_bind_text(stmt, 1, job->id) != 0 || pav_db_bind_text(stmt, 3, job->name) != 0 ||
        pav_db_bind_int(stmt, 4, order) != 0) {
        sqlite3_finalize(stmt);
        return -1;
    }
    if (job->parent_set) {
        if (pav_db_bind_text(stmt, 2, job->parent) != 0) {
            sqlite3_finalize(stmt);
            return -1;
        }
    } else if (pav_db_bind_null(stmt, 2) != 0) {
        sqlite3_finalize(stmt);
        return -1;
    }
    if (job->query_set) {
        if (pav_db_bind_text(stmt, 5, job->query) != 0) {
            sqlite3_finalize(stmt);
            return -1;
        }
    } else if (pav_db_bind_null(stmt, 5) != 0) {
        sqlite3_finalize(stmt);
        return -1;
    }
    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE ? 0 : -1;
}

int pav_cmd_smartfolder_create(json_t *args, json_t **data, PavError *err) {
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
            if (json_is_null(value)) {
                parent = NULL;
            } else {
                parent = json_string_value(value);
                if (parent == NULL) {
                    pav_error_set(err, "bad_args", "parentId must be a string", 0);
                    return -1;
                }
            }
        } else if (strcmp(key, "query") == 0) {
            if (json_is_null(value)) {
                query = NULL;
            } else {
                query = json_string_value(value);
                if (query == NULL) {
                    pav_error_set(err, "bad_args", "query must be a string", 0);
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
    if (name_ok(name, err) != 0 || profile_ready(err) != 0) {
        return -1;
    }
    if (query != NULL && query_ok(query, err) != 0) {
        return -1;
    }
    memset(&job, 0, sizeof(job));
    if (!copy_fit(job.name, sizeof(job.name), name)) {
        pav_error_set(err, "bad_args", "name is too long", 0);
        return -1;
    }
    if (parent != NULL && parent[0] != '\0') {
        if (id_ok(parent, err) != 0 || !copy_fit(job.parent, sizeof(job.parent), parent)) {
            return -1;
        }
        job.parent_set = 1;
    }
    if (query != NULL) {
        if (!copy_fit(job.query, sizeof(job.query), query)) {
            pav_error_set(err, "bad_args", "query is too long", 0);
            return -1;
        }
        job.query_set = 1;
    }
    if (pav_db_call(create_job, &job) != 0) {
        if (job.missing) {
            pav_error_set(err, "not_found", "smart folder is not in the store", 0);
        } else {
            pav_error_set(err, "internal", "cannot create smart folder", 0);
        }
        return -1;
    }
    root = json_object();
    if (root == NULL || json_object_set_new(root, "id", json_string(job.id)) != 0) {
        json_decref(root);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    pav_log("mail", PAV_INFO, 1, "smart folder created %s", job.id);
    post_changed();
    *data = root;
    return 0;
}

struct RenameJob {
    char id[PAV_SMART_ID_MAX];
    char name[PAV_SMART_NAME_MAX];
    int missing;
};

static int rename_job(void *ctx, sqlite3 *db) {
    struct RenameJob *job = ctx;
    sqlite3_stmt *stmt = NULL;
    int found = folder_exists_db(db, job->id);

    if (found < 0) {
        return -1;
    }
    if (!found) {
        job->missing = 1;
        return -1;
    }
    if (sqlite3_prepare_v2(db, "UPDATE smart_folder SET name = ?1 WHERE id = ?2", -1, &stmt, NULL) != SQLITE_OK ||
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

int pav_cmd_smartfolder_rename(json_t *args, json_t **data, PavError *err) {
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
                      job.missing ? "smart folder is not in the store" : "cannot rename smart folder", 0);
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
    char id[PAV_SMART_ID_MAX];
    int missing;
};

static int delete_job(void *ctx, sqlite3 *db) {
    struct DeleteJob *job = ctx;
    sqlite3_stmt *stmt = NULL;
    int found = folder_exists_db(db, job->id);

    if (found < 0) {
        return -1;
    }
    if (!found) {
        job->missing = 1;
        return -1;
    }
    if (sqlite3_prepare_v2(db, "DELETE FROM smart_folder WHERE id = ?1", -1, &stmt, NULL) != SQLITE_OK ||
        pav_db_bind_text(stmt, 1, job->id) != 0 || sqlite3_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        return -1;
    }
    sqlite3_finalize(stmt);
    return 0;
}

int pav_cmd_smartfolder_delete(json_t *args, json_t **data, PavError *err) {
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
                      job.missing ? "smart folder is not in the store" : "cannot delete smart folder", 0);
        return -1;
    }
    root = json_object();
    if (root == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    pav_log("mail", PAV_INFO, 1, "smart folder deleted %s", job.id);
    post_changed();
    *data = root;
    return 0;
}

struct SetJob {
    char id[PAV_SMART_ID_MAX];
    char name[PAV_SMART_NAME_MAX];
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
    int bad_query;
};

static int parse_mailbox_node(sqlite3 *db, const char *node_id, char *ra_id, size_t ra_n, char *mailbox_id,
                              size_t mailbox_n) {
    sqlite3_stmt *stmt = NULL;
    int found = 0;

    if (sqlite3_prepare_v2(db,
                           "SELECT ra_id, id FROM mailbox WHERE ('mbx:' || ra_id || ':' || id) = ?1 LIMIT 1", -1,
                           &stmt, NULL) != SQLITE_OK ||
        pav_db_bind_text(stmt, 1, node_id) != 0) {
        sqlite3_finalize(stmt);
        return -1;
    }
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        found = copy_fit(ra_id, ra_n, (const char *)sqlite3_column_text(stmt, 0)) &&
                copy_fit(mailbox_id, mailbox_n, (const char *)sqlite3_column_text(stmt, 1));
    }
    sqlite3_finalize(stmt);
    return found;
}

static int write_override(sqlite3 *db, const char *folder_id, const char *ra_id, const char *mailbox_id, int included) {
    sqlite3_stmt *stmt = NULL;
    int rc;

    if (sqlite3_prepare_v2(db,
                           "INSERT INTO smart_folder_member (folder_id, ra_id, mailbox_id, included) "
                           "VALUES (?1, ?2, ?3, ?4) "
                           "ON CONFLICT(folder_id, ra_id, mailbox_id) DO UPDATE SET included = excluded.included",
                           -1, &stmt, NULL) != SQLITE_OK ||
        pav_db_bind_text(stmt, 1, folder_id) != 0 || pav_db_bind_text(stmt, 2, ra_id) != 0 ||
        pav_db_bind_text(stmt, 3, mailbox_id) != 0 || pav_db_bind_int(stmt, 4, included) != 0) {
        sqlite3_finalize(stmt);
        return -1;
    }
    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE ? 0 : -1;
}

static int clear_override(sqlite3 *db, const char *folder_id, const char *ra_id, const char *mailbox_id) {
    sqlite3_stmt *stmt = NULL;
    int rc;

    if (sqlite3_prepare_v2(db,
                           "DELETE FROM smart_folder_member WHERE folder_id = ?1 AND ra_id = ?2 AND mailbox_id = ?3",
                           -1, &stmt, NULL) != SQLITE_OK ||
        pav_db_bind_text(stmt, 1, folder_id) != 0 || pav_db_bind_text(stmt, 2, ra_id) != 0 ||
        pav_db_bind_text(stmt, 3, mailbox_id) != 0) {
        sqlite3_finalize(stmt);
        return -1;
    }
    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE ? 0 : -1;
}

static int set_job(void *ctx, sqlite3 *db) {
    struct SetJob *job = ctx;
    FolderRow *folders = NULL;
    MailboxRow *boxes = NULL;
    MemberRow *overs = NULL;
    MemberKey *want = NULL;
    MemberKey *live = NULL;
    PavError err;
    int folder_n = 0;
    int box_n = 0;
    int over_n = 0;
    int want_n = 0;
    int want_cap = 0;
    int live_n = 0;
    int live_cap = 0;
    int at;
    int i;
    sqlite3_stmt *stmt = NULL;

    memset(&err, 0, sizeof(err));
    if (folder_exists_db(db, job->id) == 0) {
        job->missing = 1;
        return -1;
    }
    if (job->name_set || job->badge_set) {
        if (sqlite3_prepare_v2(db, "UPDATE smart_folder SET name = CASE WHEN ?1 THEN ?2 ELSE name END, "
                                  "badge = CASE WHEN ?3 THEN ?4 ELSE badge END WHERE id = ?5",
                               -1, &stmt, NULL) != SQLITE_OK ||
            pav_db_bind_int(stmt, 1, job->name_set) != 0 || pav_db_bind_text(stmt, 2, job->name) != 0 ||
            pav_db_bind_int(stmt, 3, job->badge_set) != 0 || pav_db_bind_text(stmt, 4, job->badge) != 0 ||
            pav_db_bind_text(stmt, 5, job->id) != 0 || sqlite3_step(stmt) != SQLITE_DONE) {
            sqlite3_finalize(stmt);
            return -1;
        }
        sqlite3_finalize(stmt);
        stmt = NULL;
    }
    if (job->icon_set || job->query_set) {
        int starter = 0;

        if (sqlite3_prepare_v2(db, "SELECT starter FROM smart_folder WHERE id = ?1", -1, &stmt, NULL) != SQLITE_OK ||
            pav_db_bind_text(stmt, 1, job->id) != 0) {
            sqlite3_finalize(stmt);
            return -1;
        }
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            starter = sqlite3_column_int(stmt, 0) != 0;
        }
        sqlite3_finalize(stmt);
        stmt = NULL;
        if (starter && job->query_set) {
            job->bad_query = 1;
            return -1;
        }
        if (job->query_set) {
            if (sqlite3_prepare_v2(db, "UPDATE smart_folder SET query = ?1 WHERE id = ?2", -1, &stmt, NULL) !=
                    SQLITE_OK ||
                pav_db_bind_text(stmt, 2, job->id) != 0) {
                sqlite3_finalize(stmt);
                return -1;
            }
            if (job->query_null) {
                if (pav_db_bind_null(stmt, 1) != 0) {
                    sqlite3_finalize(stmt);
                    return -1;
                }
            } else if (pav_db_bind_text(stmt, 1, job->query) != 0) {
                sqlite3_finalize(stmt);
                return -1;
            }
            if (sqlite3_step(stmt) != SQLITE_DONE) {
                sqlite3_finalize(stmt);
                return -1;
            }
            sqlite3_finalize(stmt);
            stmt = NULL;
        }
        if (job->icon_set && !starter) {
            if (sqlite3_prepare_v2(db, "UPDATE smart_folder SET icon = ?1 WHERE id = ?2", -1, &stmt, NULL) !=
                    SQLITE_OK ||
                pav_db_bind_text(stmt, 2, job->id) != 0) {
                sqlite3_finalize(stmt);
                return -1;
            }
            if (job->icon_null || job->icon == NULL || job->icon[0] == '\0') {
                if (pav_db_bind_null(stmt, 1) != 0) {
                    sqlite3_finalize(stmt);
                    return -1;
                }
            } else if (pav_db_bind_text(stmt, 1, job->icon) != 0) {
                sqlite3_finalize(stmt);
                return -1;
            }
            if (sqlite3_step(stmt) != SQLITE_DONE) {
                sqlite3_finalize(stmt);
                return -1;
            }
            sqlite3_finalize(stmt);
            stmt = NULL;
        }
    }
    if (!job->members_set) {
        return 0;
    }
    if (load_folders(db, &folders, &folder_n, &err) != 0 || load_mailboxes(db, &boxes, &box_n, &err) != 0 ||
        load_overrides(db, &overs, &over_n, &err) != 0) {
        free_folders(folders, folder_n);
        free(boxes);
        free(overs);
        return -1;
    }
    at = find_folder(folders, folder_n, job->id);
    if (at < 0) {
        free_folders(folders, folder_n);
        free(boxes);
        free(overs);
        job->missing = 1;
        return -1;
    }
    for (i = 0; i < box_n; i++) {
        if (live_match(&folders[at], &boxes[i]) &&
            add_key(&live, &live_n, &live_cap, boxes[i].ra_id, boxes[i].id, &err) != 0) {
            free_folders(folders, folder_n);
            free(boxes);
            free(overs);
            free(live);
            return -1;
        }
    }
    for (i = 0; i < (int)json_array_size(job->members); i++) {
        const char *node = json_string_value(json_array_get(job->members, (size_t)i));
        char ra_id[256];
        char mailbox_id[128];
        int found;

        if (node == NULL) {
            job->bad_member = 1;
            free_folders(folders, folder_n);
            free(boxes);
            free(overs);
            free(live);
            free(want);
            return -1;
        }
        found = parse_mailbox_node(db, node, ra_id, sizeof(ra_id), mailbox_id, sizeof(mailbox_id));
        if (found <= 0) {
            job->bad_member = 1;
            free_folders(folders, folder_n);
            free(boxes);
            free(overs);
            free(live);
            free(want);
            return -1;
        }
        if (add_key(&want, &want_n, &want_cap, ra_id, mailbox_id, &err) != 0) {
            free_folders(folders, folder_n);
            free(boxes);
            free(overs);
            free(live);
            free(want);
            return -1;
        }
    }
    if (sqlite3_prepare_v2(db, "DELETE FROM smart_folder_member WHERE folder_id = ?1", -1, &stmt, NULL) != SQLITE_OK ||
        pav_db_bind_text(stmt, 1, job->id) != 0 || sqlite3_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        free_folders(folders, folder_n);
        free(boxes);
        free(overs);
        free(live);
        free(want);
        return -1;
    }
    sqlite3_finalize(stmt);
    for (i = 0; i < box_n; i++) {
        int in_live = 0;
        int in_want = 0;
        int j;

        for (j = 0; j < live_n; j++) {
            if (key_eq(&live[j], boxes[i].ra_id, boxes[i].id)) {
                in_live = 1;
                break;
            }
        }
        for (j = 0; j < want_n; j++) {
            if (key_eq(&want[j], boxes[i].ra_id, boxes[i].id)) {
                in_want = 1;
                break;
            }
        }
        if (in_want && !in_live) {
            if (write_override(db, job->id, boxes[i].ra_id, boxes[i].id, 1) != 0) {
                free_folders(folders, folder_n);
                free(boxes);
                free(overs);
                free(live);
                free(want);
                return -1;
            }
        } else if (!in_want && in_live) {
            if (write_override(db, job->id, boxes[i].ra_id, boxes[i].id, 0) != 0) {
                free_folders(folders, folder_n);
                free(boxes);
                free(overs);
                free(live);
                free(want);
                return -1;
            }
        } else if (clear_override(db, job->id, boxes[i].ra_id, boxes[i].id) != 0) {
            free_folders(folders, folder_n);
            free(boxes);
            free(overs);
            free(live);
            free(want);
            return -1;
        }
    }
    free_folders(folders, folder_n);
    free(boxes);
    free(overs);
    free(live);
    free(want);
    return 0;
}

int pav_cmd_smartfolder_set(json_t *args, json_t **data, PavError *err) {
    const char *key;
    json_t *value;
    const char *id = NULL;
    const char *name = NULL;
    const char *badge = NULL;
    json_t *members = NULL;
    json_t *icon = NULL;
    json_t *query = NULL;
    int saw_icon = 0;
    int saw_query = 0;
    struct SetJob job;
    json_t *root;
    int saw = 0;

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
        if (strcmp(key, "id") == 0) {
            id = json_string_value(value);
        } else if (strcmp(key, "name") == 0) {
            name = json_string_value(value);
        } else if (strcmp(key, "badge") == 0) {
            badge = json_string_value(value);
        } else if (strcmp(key, "members") == 0) {
            members = value;
        } else if (strcmp(key, "icon") == 0) {
            icon = value;
            saw_icon = 1;
        } else if (strcmp(key, "query") == 0) {
            query = value;
            saw_query = 1;
        } else {
            char buf[128];

            snprintf(buf, sizeof(buf), "unknown argument %s", key);
            pav_error_set(err, "bad_args", buf, 0);
            return -1;
        }
    }
    if (id_ok(id, err) != 0 || profile_ready(err) != 0) {
        return -1;
    }
    memset(&job, 0, sizeof(job));
    copy_fit(job.id, sizeof(job.id), id);
    if (name != NULL) {
        if (name_ok(name, err) != 0 || !copy_fit(job.name, sizeof(job.name), name)) {
            return -1;
        }
        job.name_set = 1;
        saw = 1;
    }
    if (badge != NULL) {
        if (!badge_ok(badge) || !copy_fit(job.badge, sizeof(job.badge), badge)) {
            pav_error_set(err, "bad_args", "badge must be unread, total, or size", 0);
            return -1;
        }
        job.badge_set = 1;
        saw = 1;
    }
    if (members != NULL) {
        if (!json_is_array(members)) {
            pav_error_set(err, "bad_args", "members must be an array", 0);
            return -1;
        }
        job.members = members;
        job.members_set = 1;
        saw = 1;
    }
    if (saw_icon) {
        if (json_is_null(icon)) {
            job.icon_null = 1;
        } else {
            job.icon = json_string_value(icon);
            if (job.icon == NULL || icon_ok(job.icon, err) != 0) {
                if (job.icon == NULL) {
                    pav_error_set(err, "bad_args", "icon must be a string", 0);
                }
                return -1;
            }
        }
        job.icon_set = 1;
        saw = 1;
    }
    if (saw_query) {
        if (json_is_null(query)) {
            job.query_null = 1;
        } else {
            job.query = json_string_value(query);
            if (job.query == NULL || query_ok(job.query, err) != 0) {
                if (job.query == NULL) {
                    pav_error_set(err, "bad_args", "query must be a string", 0);
                }
                return -1;
            }
        }
        job.query_set = 1;
        saw = 1;
    }
    if (!saw) {
        pav_error_set(err, "bad_args", "name, badge, members, icon, or query is required", 0);
        return -1;
    }
    if (pav_db_call(set_job, &job) != 0) {
        if (job.missing) {
            pav_error_set(err, "not_found", "smart folder is not in the store", 0);
        } else if (job.bad_member) {
            pav_error_set(err, "not_found", "mailbox is not in the store", 0);
        } else if (job.bad_query) {
            pav_error_set(err, "bad_args", "a starter cannot store a query", 0);
        } else {
            pav_error_set(err, "internal", "cannot update smart folder", 0);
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
