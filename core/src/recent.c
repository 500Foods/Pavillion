/* O-3. recent_address from Sent, and contact.autocomplete. */

#define _POSIX_C_SOURCE 200809L

#include "pav_compose.h"

#include "pav_config.h"
#include "pav_db.h"
#include "pav_platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define MATCH_MAX 64

typedef struct Match {
    char email[256];
    char name[256];
    char account_id[64];
    char color[16];
    int count;
    int64_t last_used;
    int64_t score;
} Match;

static json_t *load_array(const char *text) {
    json_error_t jerr;
    json_t *obj;

    if (text == NULL || text[0] == '\0') {
        return json_array();
    }
    obj = json_loads(text, 0, &jerr);
    return json_is_array(obj) ? obj : (json_decref(obj), json_array());
}

static const char *addr_email(const json_t *item) {
    if (json_is_string(item)) {
        return json_string_value(item);
    }
    if (json_is_object(item)) {
        return json_string_value(json_object_get(item, "email"));
    }
    return NULL;
}

static const char *addr_name(const json_t *item) {
    const char *name;

    if (!json_is_object(item)) {
        return "";
    }
    name = json_string_value(json_object_get(item, "name"));
    return name != NULL ? name : "";
}

static int upsert_one(sqlite3 *db, const char *email, const char *name, int64_t used_ms) {
    sqlite3_stmt *stmt = NULL;

    if (email == NULL || email[0] == '\0') {
        return 0;
    }
    if (sqlite3_prepare_v2(db,
                           "INSERT INTO recent_address (email, name, last_used, count) VALUES (?, ?, ?, 1) "
                           "ON CONFLICT(email) DO UPDATE SET "
                           "name = CASE WHEN excluded.name != '' THEN excluded.name ELSE recent_address.name END, "
                           "last_used = CASE WHEN excluded.last_used > recent_address.last_used "
                           "THEN excluded.last_used ELSE recent_address.last_used END, "
                           "count = recent_address.count + 1",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, email, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, name != NULL ? name : "", -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 3, used_ms);
    if (sqlite3_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        return -1;
    }
    sqlite3_finalize(stmt);
    return 0;
}

static int upsert_list(sqlite3 *db, const char *json, int64_t used_ms) {
    json_t *list = load_array(json);
    size_t i;
    int rc = 0;

    if (list == NULL) {
        return -1;
    }
    for (i = 0; i < json_array_size(list); i++) {
        json_t *item = json_array_get(list, i);

        if (upsert_one(db, addr_email(item), addr_name(item), used_ms) != 0) {
            rc = -1;
            break;
        }
    }
    json_decref(list);
    return rc;
}

int pav_recent_from_sent(sqlite3 *db, const char *ra_id, const char *to_json, const char *cc_json,
                         const char *bcc_json, int64_t used_ms) {
    (void)ra_id;
    if (db == NULL) {
        return -1;
    }
    if (upsert_list(db, to_json, used_ms) != 0 || upsert_list(db, cc_json, used_ms) != 0 ||
        upsert_list(db, bcc_json, used_ms) != 0) {
        return -1;
    }
    return 0;
}

static const char *account_color(const char *account_id) {
    PavConfigLoad *load = pav_core_load();
    json_t *accounts;
    size_t i;

    if (account_id == NULL || load == NULL || load->profile == NULL) {
        return NULL;
    }
    accounts = json_object_get((json_t *)load->profile->doc, "accounts");
    if (!json_is_array(accounts)) {
        return NULL;
    }
    for (i = 0; i < json_array_size(accounts); i++) {
        json_t *row = json_array_get(accounts, i);
        const char *id = json_string_value(json_object_get(row, "id"));

        if (id != NULL && strcmp(id, account_id) == 0) {
            return json_string_value(json_object_get(row, "color"));
        }
    }
    return NULL;
}

static void account_of_ra(const char *ra_id, char *out, size_t n) {
    const char *slash;

    out[0] = '\0';
    if (ra_id == NULL) {
        return;
    }
    slash = strchr(ra_id, '/');
    if (slash == NULL || slash == ra_id || (size_t)(slash - ra_id) >= n) {
        return;
    }
    memcpy(out, ra_id, (size_t)(slash - ra_id));
    out[slash - ra_id] = '\0';
}

static void fill_account(sqlite3 *db, Match *row) {
    sqlite3_stmt *stmt = NULL;
    char like[280];

    row->account_id[0] = '\0';
    row->color[0] = '\0';
    snprintf(like, sizeof(like), "%%%s%%", row->email);
    if (sqlite3_prepare_v2(db,
                           "SELECT e.ra_id FROM email e "
                           "JOIN email_mailbox em ON em.email_rowid = e.rowid "
                           "JOIN mailbox m ON m.ra_id = em.ra_id AND m.id = em.mailbox_id "
                           "WHERE m.role = 'sent' AND (e.to_json LIKE ? OR e.cc_json LIKE ? OR e.bcc_json LIKE ?) "
                           "ORDER BY e.received_at DESC LIMIT 1",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return;
    }
    sqlite3_bind_text(stmt, 1, like, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, like, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, like, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        const char *ra = (const char *)sqlite3_column_text(stmt, 0);
        const char *color;

        account_of_ra(ra, row->account_id, sizeof(row->account_id));
        color = account_color(row->account_id);
        if (color != NULL) {
            snprintf(row->color, sizeof(row->color), "%s", color);
        }
    }
    sqlite3_finalize(stmt);
}

static int contains_ci(const char *hay, const char *needle) {
    size_t n;
    size_t i;

    if (hay == NULL || needle == NULL) {
        return 0;
    }
    n = strlen(needle);
    if (n == 0) {
        return 1;
    }
    for (i = 0; hay[i] != '\0'; i++) {
        if (strncasecmp(hay + i, needle, n) == 0) {
            return 1;
        }
    }
    return 0;
}

static int cmp_match(const void *a, const void *b) {
    const Match *x = a;
    const Match *y = b;

    if (x->score != y->score) {
        return x->score < y->score ? 1 : -1;
    }
    return strcasecmp(x->email, y->email);
}

int pav_cmd_contact_autocomplete(json_t *args, json_t **data, PavError *err) {
    static const char *const ok[] = {"prefix", "limit", NULL};
    const char *key;
    json_t *value;
    const char *prefix;
    json_t *limit_v;
    int limit = 8;
    PavConfigLoad *load;
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    Match rows[MATCH_MAX];
    int n = 0;
    int i;
    json_t *matches;
    json_t *root;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    load = pav_core_load();
    if (load == NULL || load->profile == NULL || strcmp(load->state, "ready") != 0) {
        pav_error_set(err, "not_ready", "profile is not loaded", 0);
        return -1;
    }
    if (!json_is_object(args)) {
        pav_error_set(err, "bad_args", "arguments must be an object", 0);
        return -1;
    }
    json_object_foreach(args, key, value) {
        int found = 0;
        size_t k;

        for (k = 0; ok[k] != NULL; k++) {
            if (strcmp(key, ok[k]) == 0) {
                found = 1;
                break;
            }
        }
        if (!found) {
            pav_error_set(err, "bad_args", "unknown argument", 0);
            return -1;
        }
    }
    prefix = json_string_value(json_object_get(args, "prefix"));
    if (prefix == NULL) {
        pav_error_set(err, "bad_args", "prefix is missing", 0);
        return -1;
    }
    limit_v = json_object_get(args, "limit");
    if (limit_v != NULL) {
        if (!json_is_integer(limit_v)) {
            pav_error_set(err, "bad_args", "limit must be an integer", 0);
            return -1;
        }
        limit = (int)json_integer_value(limit_v);
        if (limit < 1 || limit > 8) {
            pav_error_set(err, "bad_args", "limit is out of range", 0);
            return -1;
        }
    }
    if (pav_db_read_begin(&read) != 0) {
        pav_error_set(err, "internal", "cannot read recents", 0);
        return -1;
    }
    if (sqlite3_prepare_v2(pav_db_read_handle(read),
                           "SELECT IFNULL(email, ''), IFNULL(name, ''), IFNULL(count, 0), IFNULL(last_used, 0) "
                           "FROM recent_address",
                           -1, &stmt, NULL) != SQLITE_OK) {
        pav_db_read_end(read);
        pav_error_set(err, "internal", "cannot read recents", 0);
        return -1;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW && n < MATCH_MAX) {
        const char *email = (const char *)sqlite3_column_text(stmt, 0);
        const char *name = (const char *)sqlite3_column_text(stmt, 1);

        if (!contains_ci(email, prefix) && !contains_ci(name, prefix)) {
            continue;
        }
        memset(&rows[n], 0, sizeof(rows[n]));
        snprintf(rows[n].email, sizeof(rows[n].email), "%s", email != NULL ? email : "");
        snprintf(rows[n].name, sizeof(rows[n].name), "%s", name != NULL ? name : "");
        rows[n].count = sqlite3_column_int(stmt, 2);
        rows[n].last_used = sqlite3_column_int64(stmt, 3);
        rows[n].score = (int64_t)rows[n].count * (rows[n].last_used > 0 ? rows[n].last_used : 1);
        fill_account(pav_db_read_handle(read), &rows[n]);
        n++;
    }
    sqlite3_finalize(stmt);
    pav_db_read_end(read);
    qsort(rows, (size_t)n, sizeof(rows[0]), cmp_match);
    if (n > limit) {
        n = limit;
    }
    matches = json_array();
    root = json_object();
    if (matches == NULL || root == NULL) {
        json_decref(matches);
        json_decref(root);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    for (i = 0; i < n; i++) {
        json_t *obj = json_object();

        if (obj == NULL || json_object_set_new(obj, "email", json_string(rows[i].email)) != 0 ||
            json_object_set_new(obj, "name", json_string(rows[i].name)) != 0 ||
            json_object_set_new(obj, "count", json_integer(rows[i].count)) != 0 ||
            json_object_set_new(obj, "lastUsed", json_integer(rows[i].last_used)) != 0) {
            json_decref(obj);
            json_decref(matches);
            json_decref(root);
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
        if (rows[i].account_id[0] != '\0') {
            json_object_set_new(obj, "accountId", json_string(rows[i].account_id));
        } else {
            json_object_set_new(obj, "accountId", json_null());
        }
        if (rows[i].color[0] != '\0') {
            json_object_set_new(obj, "color", json_string(rows[i].color));
        } else {
            json_object_set_new(obj, "color", json_null());
        }
        json_array_append_new(matches, obj);
    }
    json_object_set_new(root, "matches", matches);
    *data = root;
    return 0;
}
