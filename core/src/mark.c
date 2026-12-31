/* Local row marks (2026-12-21). Mail, mailbox, account, and Help. */

#include "pav_mark.h"

#include "pav_activity.h"
#include "pav_config.h"
#include "pav_db.h"
#include "pav_logdb.h"
#include "pavillion.h"

#include <sqlite3.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const k_marks[] = {"heart", "star", "bookmark", "tag", "clock", "briefcase", NULL};

int pav_mark_ok(const char *name) {
    int i;

    if (name == NULL) {
        return 0;
    }
    for (i = 0; k_marks[i] != NULL; i++) {
        if (strcmp(name, k_marks[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

static json_t *keywords_object(const char *text) {
    json_t *obj;
    json_error_t err;

    if (text == NULL || text[0] == '\0') {
        return json_object();
    }
    obj = json_loads(text, 0, &err);
    if (!json_is_object(obj)) {
        json_decref(obj);
        return json_object();
    }
    return obj;
}

json_t *pav_marks_array(const char *keywords_json) {
    json_t *obj = keywords_object(keywords_json);
    json_t *arr = json_array();
    int i;

    if (obj == NULL || arr == NULL) {
        json_decref(obj);
        json_decref(arr);
        return NULL;
    }
    for (i = 0; k_marks[i] != NULL; i++) {
        if (json_is_true(json_object_get(obj, k_marks[i]))) {
            if (json_array_append_new(arr, json_string(k_marks[i])) != 0) {
                json_decref(obj);
                json_decref(arr);
                return NULL;
            }
        }
    }
    json_decref(obj);
    return arr;
}

int pav_mark_apply_text(const char *keywords_json, const char *mark, int on, char **out) {
    json_t *obj;
    char *dump;

    if (out == NULL || !pav_mark_ok(mark)) {
        return -1;
    }
    *out = NULL;
    obj = keywords_object(keywords_json);
    if (obj == NULL) {
        return -1;
    }
    if (on) {
        if (json_object_set_new(obj, mark, json_true()) != 0) {
            json_decref(obj);
            return -1;
        }
    } else {
        json_object_del(obj, mark);
    }
    dump = json_dumps(obj, JSON_COMPACT);
    json_decref(obj);
    if (dump == NULL) {
        return -1;
    }
    *out = dump;
    return 0;
}

char *pav_mark_merge_local(const char *server_json, const char *local_json) {
    json_t *server = keywords_object(server_json);
    json_t *local = keywords_object(local_json);
    char *dump;
    int i;

    if (server == NULL || local == NULL) {
        json_decref(server);
        json_decref(local);
        return NULL;
    }
    for (i = 0; k_marks[i] != NULL; i++) {
        if (json_is_true(json_object_get(local, k_marks[i]))) {
            if (json_object_set_new(server, k_marks[i], json_true()) != 0) {
                json_decref(server);
                json_decref(local);
                return NULL;
            }
        } else {
            json_object_del(server, k_marks[i]);
        }
    }
    dump = json_dumps(server, JSON_COMPACT);
    json_decref(server);
    json_decref(local);
    return dump;
}

static int profile_ready(PavError *err) {
    PavConfigLoad *load = pav_core_load();

    if (load == NULL || load->profile == NULL || strcmp(load->state, "ready") != 0) {
        pav_error_set(err, "not_ready", "profile is not ready", 0);
        return -1;
    }
    return 0;
}

static int take_set_args(json_t *args, const char **kind, const char **id, const char **ra_id, const char **mark,
                         int *on, PavError *err) {
    const char *key;
    json_t *value;
    int saw_kind = 0;
    int saw_id = 0;
    int saw_mark = 0;
    int saw_on = 0;

    *kind = NULL;
    *id = NULL;
    *ra_id = NULL;
    *mark = NULL;
    *on = 0;
    if (!json_is_object(args)) {
        pav_error_set(err, "bad_args", "arguments are not an object", 0);
        return -1;
    }
    json_object_foreach(args, key, value) {
        if (strcmp(key, "kind") == 0) {
            *kind = json_string_value(value);
            saw_kind = 1;
        } else if (strcmp(key, "id") == 0) {
            *id = json_string_value(value);
            saw_id = 1;
        } else if (strcmp(key, "raId") == 0) {
            *ra_id = json_string_value(value);
        } else if (strcmp(key, "mark") == 0) {
            *mark = json_string_value(value);
            saw_mark = 1;
        } else if (strcmp(key, "on") == 0) {
            if (!json_is_boolean(value)) {
                pav_error_set(err, "bad_args", "on must be a boolean", 0);
                return -1;
            }
            *on = json_is_true(value) ? 1 : 0;
            saw_on = 1;
        } else {
            char buf[128];

            snprintf(buf, sizeof(buf), "unknown argument %s", key);
            pav_error_set(err, "bad_args", buf, 0);
            return -1;
        }
    }
    if (!saw_kind || *kind == NULL ||
        (strcmp(*kind, "message") != 0 && strcmp(*kind, "mailbox") != 0 && strcmp(*kind, "account") != 0 &&
         strcmp(*kind, "help") != 0 && strcmp(*kind, "activity") != 0 && strcmp(*kind, "log") != 0 &&
         strcmp(*kind, "watchdog") != 0 && strcmp(*kind, "contact") != 0 && strcmp(*kind, "addressbook") != 0 &&
         strcmp(*kind, "contactsmart") != 0)) {
        pav_error_set(err, "bad_args",
                      "kind must be message, mailbox, account, help, activity, log, watchdog, contact, addressbook, or "
                      "contactsmart",
                      0);
        return -1;
    }
    if (!saw_id || *id == NULL || (*id)[0] == '\0' || strlen(*id) >= 640) {
        pav_error_set(err, "bad_args", "id must be a string", 0);
        return -1;
    }
    if (!saw_mark || !pav_mark_ok(*mark)) {
        pav_error_set(err, "bad_args", "mark must be heart, star, bookmark, tag, clock, or briefcase", 0);
        return -1;
    }
    if (!saw_on) {
        pav_error_set(err, "bad_args", "on is required", 0);
        return -1;
    }
    if (strcmp(*kind, "message") == 0 && (*ra_id == NULL || (*ra_id)[0] == '\0' || strlen(*ra_id) >= 256)) {
        pav_error_set(err, "bad_args", "raId is required", 0);
        return -1;
    }
    return 0;
}

static int reply_marks(const char *kind, const char *id, const char *keywords, json_t **data, PavError *err) {
    json_t *root = json_object();
    json_t *marks = pav_marks_array(keywords);

    if (root == NULL || marks == NULL || json_object_set_new(root, "kind", json_string(kind)) != 0 ||
        json_object_set_new(root, "id", json_string(id)) != 0 || json_object_set_new(root, "marks", marks) != 0) {
        json_decref(root);
        json_decref(marks);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    *data = root;
    return 0;
}

struct mark_write {
    const char *kind;
    const char *id;
    const char *ra_id;
    const char *mark;
    int on;
    char *keywords;
    int missing;
};

static int slash_parts(const char *id, char *ra_id, size_t ra_n, char *server_id, size_t server_n) {
    const char *slash;

    if (id == NULL) {
        return -1;
    }
    slash = strrchr(id, '/');
    if (slash == NULL || slash == id || slash[1] == '\0') {
        return -1;
    }
    if ((size_t)(slash - id) >= ra_n || strlen(slash + 1) >= server_n) {
        return -1;
    }
    memcpy(ra_id, id, (size_t)(slash - id));
    ra_id[slash - id] = '\0';
    memcpy(server_id, slash + 1, strlen(slash + 1) + 1);
    return 0;
}

static int mailbox_parts(const char *node_id, char *ra_id, size_t ra_n, char *mailbox_id, size_t mailbox_n) {
    const char *rest;
    const char *colon;

    if (node_id == NULL || strncmp(node_id, "mbx:", 4) != 0) {
        return -1;
    }
    rest = node_id + 4;
    colon = strrchr(rest, ':');
    if (colon == NULL || colon == rest || colon[1] == '\0') {
        return -1;
    }
    if ((size_t)(colon - rest) >= ra_n || strlen(colon + 1) >= mailbox_n) {
        return -1;
    }
    memcpy(ra_id, rest, (size_t)(colon - rest));
    ra_id[colon - rest] = '\0';
    memcpy(mailbox_id, colon + 1, strlen(colon + 1) + 1);
    return 0;
}

static int write_keywords_job(void *ctx, sqlite3 *db) {
    struct mark_write *job = ctx;
    sqlite3_stmt *stmt = NULL;
    const char *have = NULL;
    char *next = NULL;
    int rc;

    job->missing = 0;
    if (strcmp(job->kind, "message") == 0) {
        if (pav_db_prepare(db, "mark.email_get", "SELECT keywords FROM email WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, job->ra_id) != 0 || pav_db_bind_text(stmt, 2, job->id) != 0) {
            return -1;
        }
    } else if (strcmp(job->kind, "mailbox") == 0) {
        char ra_id[256];
        char mailbox_id[128];

        if (mailbox_parts(job->id, ra_id, sizeof(ra_id), mailbox_id, sizeof(mailbox_id)) != 0) {
            job->missing = 1;
            return 0;
        }
        if (pav_db_prepare(db, "mark.mbx_get", "SELECT keywords FROM mailbox WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, mailbox_id) != 0) {
            return -1;
        }
    } else if (strcmp(job->kind, "contact") == 0 || strcmp(job->kind, "addressbook") == 0) {
        char ra_id[256];
        char server_id[128];

        if (slash_parts(job->id, ra_id, sizeof(ra_id), server_id, sizeof(server_id)) != 0) {
            job->missing = 1;
            return 0;
        }
        if (strcmp(job->kind, "contact") == 0) {
            if (pav_db_prepare(db, "mark.contact_get", "SELECT keywords FROM contact WHERE ra_id = ? AND id = ?",
                               &stmt) != 0 ||
                pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, server_id) != 0) {
                return -1;
            }
        } else if (pav_db_prepare(db, "mark.ab_get", "SELECT keywords FROM addressbook WHERE ra_id = ? AND id = ?",
                                  &stmt) != 0 ||
                   pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, server_id) != 0) {
            return -1;
        }
    } else if (strcmp(job->kind, "contactsmart") == 0) {
        if (pav_db_prepare(db, "mark.cs_get", "SELECT keywords FROM contact_smart WHERE id = ?", &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, job->id) != 0) {
            return -1;
        }
    } else {
        if (pav_db_prepare(db, "mark.help_get", "SELECT keywords FROM help_mark WHERE id = ?", &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, job->id) != 0) {
            return -1;
        }
    }
    rc = pav_db_step(stmt);
    if (rc == SQLITE_ROW) {
        have = (const char *)sqlite3_column_text(stmt, 0);
    } else if (rc == SQLITE_DONE) {
        if (strcmp(job->kind, "help") != 0) {
            job->missing = 1;
            return 0;
        }
        have = "{}";
    } else {
        return -1;
    }
    {
        char *have_copy = NULL;
        size_t n = have != NULL ? strlen(have) : 0;

        have_copy = malloc(n + 1);
        if (have_copy == NULL) {
            return -1;
        }
        memcpy(have_copy, have != NULL ? have : "", n + 1);
        if (pav_mark_apply_text(have_copy, job->mark, job->on, &next) != 0) {
            free(have_copy);
            return -1;
        }
        free(have_copy);
    }
    if (strcmp(job->kind, "message") == 0) {
        if (pav_db_prepare(db, "mark.email_set", "UPDATE email SET keywords = ? WHERE ra_id = ? AND id = ?", &stmt) !=
                0 ||
            pav_db_bind_text(stmt, 1, next) != 0 || pav_db_bind_text(stmt, 2, job->ra_id) != 0 ||
            pav_db_bind_text(stmt, 3, job->id) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
            free(next);
            return -1;
        }
    } else if (strcmp(job->kind, "mailbox") == 0) {
        char ra_id[256];
        char mailbox_id[128];

        if (mailbox_parts(job->id, ra_id, sizeof(ra_id), mailbox_id, sizeof(mailbox_id)) != 0 ||
            pav_db_prepare(db, "mark.mbx_set", "UPDATE mailbox SET keywords = ? WHERE ra_id = ? AND id = ?", &stmt) !=
                0 ||
            pav_db_bind_text(stmt, 1, next) != 0 || pav_db_bind_text(stmt, 2, ra_id) != 0 ||
            pav_db_bind_text(stmt, 3, mailbox_id) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
            free(next);
            return -1;
        }
    } else if (strcmp(job->kind, "contact") == 0 || strcmp(job->kind, "addressbook") == 0) {
        char ra_id[256];
        char server_id[128];
        int set_rc;

        if (slash_parts(job->id, ra_id, sizeof(ra_id), server_id, sizeof(server_id)) != 0) {
            free(next);
            return -1;
        }
        if (strcmp(job->kind, "contact") == 0) {
            set_rc = pav_db_prepare(db, "mark.contact_set", "UPDATE contact SET keywords = ? WHERE ra_id = ? AND id = ?",
                                    &stmt);
        } else {
            set_rc = pav_db_prepare(db, "mark.ab_set", "UPDATE addressbook SET keywords = ? WHERE ra_id = ? AND id = ?",
                                    &stmt);
        }
        if (set_rc != 0 || pav_db_bind_text(stmt, 1, next) != 0 || pav_db_bind_text(stmt, 2, ra_id) != 0 ||
            pav_db_bind_text(stmt, 3, server_id) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
            free(next);
            return -1;
        }
    } else if (strcmp(job->kind, "contactsmart") == 0) {
        if (pav_db_prepare(db, "mark.cs_set", "UPDATE contact_smart SET keywords = ? WHERE id = ?", &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, next) != 0 || pav_db_bind_text(stmt, 2, job->id) != 0 ||
            pav_db_step(stmt) != SQLITE_DONE) {
            free(next);
            return -1;
        }
    } else if (pav_db_prepare(db, "mark.help_set",
                              "INSERT INTO help_mark (id, keywords) VALUES (?, ?) "
                              "ON CONFLICT(id) DO UPDATE SET keywords = excluded.keywords",
                              &stmt) != 0 ||
               pav_db_bind_text(stmt, 1, job->id) != 0 || pav_db_bind_text(stmt, 2, next) != 0 ||
               pav_db_step(stmt) != SQLITE_DONE) {
        free(next);
        return -1;
    }
    job->keywords = next;
    return 0;
}

static json_t *account_find(json_t *accounts, const char *id) {
    size_t i;

    if (!json_is_array(accounts) || id == NULL) {
        return NULL;
    }
    for (i = 0; i < json_array_size(accounts); i++) {
        json_t *acct = json_array_get(accounts, i);
        const char *have = json_string_value(json_object_get(acct, "id"));

        if (have != NULL && strcmp(have, id) == 0) {
            return acct;
        }
    }
    return NULL;
}

static int set_account_mark(const char *id, const char *mark, int on, char **keywords, PavError *err) {
    PavConfigLoad *load = pav_core_load();
    json_t *accounts;
    json_t *acct;
    json_t *kw;
    char *dump;
    char errbuf[256];

    accounts = json_object_get((json_t *)load->profile->doc, "accounts");
    acct = account_find(accounts, id);
    if (acct == NULL) {
        pav_error_set(err, "not_found", "account not found", 0);
        return -1;
    }
    kw = json_object_get(acct, "keywords");
    dump = json_is_object(kw) ? json_dumps(kw, JSON_COMPACT) : NULL;
    if (pav_mark_apply_text(dump != NULL ? dump : "{}", mark, on, keywords) != 0) {
        free(dump);
        pav_error_set(err, "internal", "cannot write mark", 0);
        return -1;
    }
    free(dump);
    kw = json_loads(*keywords, 0, NULL);
    if (!json_is_object(kw) || json_object_set_new(acct, "keywords", kw) != 0) {
        json_decref(kw);
        pav_error_set(err, "internal", "cannot write mark", 0);
        return -1;
    }
    errbuf[0] = '\0';
    if (pav_profile_store(load->profile_path, load->profile, errbuf, sizeof(errbuf)) != 0) {
        pav_error_set(err, "internal", errbuf[0] != '\0' ? errbuf : "cannot write profile", 0);
        return -1;
    }
    return 0;
}

static int parse_row_id(const char *text, int64_t *out) {
    const char *p;
    int64_t n = 0;

    if (text == NULL || text[0] < '1' || text[0] > '9') {
        return -1;
    }
    p = text;
    while (*p >= '0' && *p <= '9') {
        if (n > (INT64_MAX - (*p - '0')) / 10) {
            return -1;
        }
        n = n * 10 + (*p - '0');
        p++;
    }
    if (*p != '\0') {
        return -1;
    }
    *out = n;
    return 0;
}

struct log_mark_job {
    const char *kind;
    int64_t id;
    const char *mark;
    int on;
    char *keywords;
    int missing;
};

static int set_log_mark_on_log(void *ctx, sqlite3 *db, int64_t session) {
    struct log_mark_job *job = ctx;

    (void)session;
    return pav_logdb_set_mark(db, job->kind, job->id, job->mark, job->on, &job->keywords, &job->missing);
}

int pav_cmd_mark_set(json_t *args, json_t **data, PavError *err) {
    const char *kind;
    const char *id;
    const char *ra_id;
    const char *mark;
    int on;
    struct mark_write job;
    char *account_kw = NULL;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (take_set_args(args, &kind, &id, &ra_id, &mark, &on, err) != 0 || profile_ready(err) != 0) {
        return -1;
    }
    if (strcmp(kind, "account") == 0) {
        if (set_account_mark(id, mark, on, &account_kw, err) != 0) {
            free(account_kw);
            return -1;
        }
        if (reply_marks(kind, id, account_kw, data, err) != 0) {
            free(account_kw);
            return -1;
        }
        free(account_kw);
        return 0;
    }
    if (strcmp(kind, "activity") == 0) {
        char *keywords = NULL;
        int missing = 0;

        if (pav_activity_set_mark(id, mark, on, &keywords, &missing) != 0) {
            free(keywords);
            pav_error_set(err, "internal", "cannot write mark", 0);
            return -1;
        }
        if (missing) {
            free(keywords);
            pav_error_set(err, "not_found", "row not found", 0);
            return -1;
        }
        if (reply_marks(kind, id, keywords, data, err) != 0) {
            free(keywords);
            return -1;
        }
        free(keywords);
        return 0;
    }
    if (strcmp(kind, "log") == 0 || strcmp(kind, "watchdog") == 0) {
        struct log_mark_job job;
        int rc;

        memset(&job, 0, sizeof(job));
        job.kind = kind;
        job.mark = mark;
        job.on = on;
        if (parse_row_id(id, &job.id) != 0) {
            pav_error_set(err, "bad_args", "id must be a decimal row id", 0);
            return -1;
        }
        pav_log_flush();
        rc = pav_log_db_call(set_log_mark_on_log, &job);
        if (rc == -2) {
            pav_error_set(err, "not_ready", "log.db is not open", 0);
            return -1;
        }
        if (rc != 0) {
            free(job.keywords);
            pav_error_set(err, "internal", "cannot write mark", 0);
            return -1;
        }
        if (job.missing) {
            free(job.keywords);
            pav_error_set(err, "not_found", "row not found", 0);
            return -1;
        }
        if (reply_marks(kind, id, job.keywords, data, err) != 0) {
            free(job.keywords);
            return -1;
        }
        free(job.keywords);
        return 0;
    }
    memset(&job, 0, sizeof(job));
    job.kind = kind;
    job.id = id;
    job.ra_id = ra_id;
    job.mark = mark;
    job.on = on;
    if (!pav_db_writer_running() || pav_db_call(write_keywords_job, &job) != 0) {
        free(job.keywords);
        pav_error_set(err, "internal", "cannot write mark", 0);
        return -1;
    }
    if (job.missing) {
        free(job.keywords);
        pav_error_set(err, "not_found", "row not found", 0);
        return -1;
    }
    if (reply_marks(kind, id, job.keywords, data, err) != 0) {
        free(job.keywords);
        return -1;
    }
    free(job.keywords);
    return 0;
}

int pav_cmd_mark_list(json_t *args, json_t **data, PavError *err) {
    const char *key;
    json_t *value;
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    json_t *help;
    json_t *root;
    int rc;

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
        char buf[128];

        (void)value;
        snprintf(buf, sizeof(buf), "unknown argument %s", key);
        pav_error_set(err, "bad_args", buf, 0);
        return -1;
    }
    if (profile_ready(err) != 0) {
        return -1;
    }
    if (pav_db_read_begin(&read) != 0) {
        pav_error_set(err, "internal", "cannot read marks", 0);
        return -1;
    }
    if (sqlite3_prepare_v2(pav_db_read_handle(read), "SELECT id, keywords FROM help_mark", -1, &stmt, NULL) !=
        SQLITE_OK) {
        pav_db_read_end(read);
        pav_error_set(err, "internal", "cannot read marks", 0);
        return -1;
    }
    help = json_array();
    root = json_object();
    if (help == NULL || root == NULL) {
        json_decref(help);
        json_decref(root);
        sqlite3_finalize(stmt);
        pav_db_read_end(read);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        json_t *row = json_object();
        json_t *marks = pav_marks_array((const char *)sqlite3_column_text(stmt, 1));
        const char *id = (const char *)sqlite3_column_text(stmt, 0);

        if (row == NULL || marks == NULL || id == NULL || json_object_set_new(row, "id", json_string(id)) != 0 ||
            json_object_set_new(row, "marks", marks) != 0 || json_array_append_new(help, row) != 0) {
            json_decref(row);
            json_decref(marks);
            json_decref(help);
            json_decref(root);
            sqlite3_finalize(stmt);
            pav_db_read_end(read);
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
    }
    sqlite3_finalize(stmt);
    pav_db_read_end(read);
    if (rc != SQLITE_DONE || json_object_set_new(root, "help", help) != 0) {
        json_decref(help);
        json_decref(root);
        pav_error_set(err, "internal", "cannot read marks", 0);
        return -1;
    }
    *data = root;
    return 0;
}
