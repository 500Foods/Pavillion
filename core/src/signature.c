/* O-4. Named signatures, identity defaults, and Identity/set push. */

#define _POSIX_C_SOURCE 200809L

#include "pav_signature.h"

#include "pav_blob.h"
#include "pav_config.h"
#include "pav_db.h"
#include "pav_icon.h"
#include "pav_jmap.h"
#include "pav_mime_build.h"
#include "pav_net.h"
#include "pav_platform.h"
#include "pav_sanitize.h"
#include "pavillion.h"

#include <jansson.h>
#include <sqlite3.h>

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define ID_MAX 128
#define RA_MAX 256

static unsigned g_sig_seq;

static int ready(PavError *err) {
    PavConfigLoad *load = pav_core_load();

    if (load == NULL || load->profile == NULL || strcmp(load->state, "ready") != 0) {
        pav_error_set(err, "not_ready", "profile is not loaded", 0);
        return 0;
    }
    return 1;
}

static int unknown_keys(json_t *args, const char *const *ok, PavError *err) {
    const char *key;
    json_t *value;
    size_t i;

    if (!json_is_object(args)) {
        pav_error_set(err, "bad_args", "arguments must be an object", 0);
        return -1;
    }
    json_object_foreach(args, key, value) {
        int found = 0;

        (void)value;
        for (i = 0; ok[i] != NULL; i++) {
            if (strcmp(key, ok[i]) == 0) {
                found = 1;
                break;
            }
        }
        if (!found) {
            char buf[96];

            snprintf(buf, sizeof(buf), "unknown argument %s", key);
            pav_error_set(err, "bad_args", buf, 0);
            return -1;
        }
    }
    return 0;
}

static int sanitize_compose(const char *html, char **out_html, char **out_text) {
    PavSanitizeOpts opts;
    char **links = NULL;
    size_t nlinks = 0;
    int remote = 0;
    int version = 0;
    size_t n;

    *out_html = NULL;
    if (out_text != NULL) {
        *out_text = NULL;
    }
    memset(&opts, 0, sizeof(opts));
    opts.compose = 1;
    opts.pane_id = "compose";
    n = html != NULL ? strlen(html) : 0;
    if (pav_sanitize(html, n, &opts, out_html, &links, &nlinks, &remote, &version) != 0) {
        pav_sanitize_result_free(*out_html, links, nlinks);
        *out_html = NULL;
        return -1;
    }
    pav_sanitize_result_free(NULL, links, nlinks);
    if (out_text != NULL && pav_html_text(*out_html, strlen(*out_html), 2 * 1024 * 1024, out_text) != 0) {
        free(*out_html);
        *out_html = NULL;
        return -1;
    }
    return 0;
}

static json_t *parts_of(sqlite3 *db, const char *id) {
    sqlite3_stmt *stmt = NULL;
    json_t *arr = json_array();

    if (arr == NULL) {
        return NULL;
    }
    if (sqlite3_prepare_v2(db,
                           "SELECT cid, blob_id, IFNULL(name, ''), IFNULL(mime, ''), IFNULL(size, 0) "
                           "FROM signature_part WHERE signature_id = ?",
                           -1, &stmt, NULL) != SQLITE_OK) {
        json_decref(arr);
        return NULL;
    }
    sqlite3_bind_text(stmt, 1, id, -1, SQLITE_TRANSIENT);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        json_t *row = json_object();

        if (row == NULL ||
            json_object_set_new(row, "cid", json_string((const char *)sqlite3_column_text(stmt, 0))) != 0 ||
            json_object_set_new(row, "hash", json_string((const char *)sqlite3_column_text(stmt, 1))) != 0 ||
            json_object_set_new(row, "name", json_string((const char *)sqlite3_column_text(stmt, 2))) != 0 ||
            json_object_set_new(row, "mime", json_string((const char *)sqlite3_column_text(stmt, 3))) != 0 ||
            json_object_set_new(row, "size", json_integer(sqlite3_column_int64(stmt, 4))) != 0 ||
            json_object_set_new(row, "inline", json_true()) != 0 || json_array_append_new(arr, row) != 0) {
            json_decref(row);
            sqlite3_finalize(stmt);
            json_decref(arr);
            return NULL;
        }
    }
    sqlite3_finalize(stmt);
    return arr;
}

static json_t *signature_row(sqlite3 *db, sqlite3_stmt *stmt) {
    json_t *row = json_object();
    const char *id = (const char *)sqlite3_column_text(stmt, 0);
    json_t *parts;

    if (row == NULL || id == NULL) {
        json_decref(row);
        return NULL;
    }
    parts = parts_of(db, id);
    if (parts == NULL || json_object_set_new(row, "id", json_string(id)) != 0 ||
        json_object_set_new(row, "name",
                            json_string(sqlite3_column_text(stmt, 1) != NULL ? (const char *)sqlite3_column_text(stmt, 1)
                                                                            : "")) != 0 ||
        json_object_set_new(row, "group",
                            json_string(sqlite3_column_text(stmt, 2) != NULL ? (const char *)sqlite3_column_text(stmt, 2)
                                                                            : "")) != 0 ||
        json_object_set_new(row, "html",
                            json_string(sqlite3_column_text(stmt, 3) != NULL ? (const char *)sqlite3_column_text(stmt, 3)
                                                                            : "")) != 0 ||
        json_object_set_new(row, "text",
                            json_string(sqlite3_column_text(stmt, 4) != NULL ? (const char *)sqlite3_column_text(stmt, 4)
                                                                            : "")) != 0 ||
        json_object_set_new(row, "updatedMs", json_integer(sqlite3_column_int64(stmt, 5))) != 0 ||
        json_object_set_new(row, "parts", parts) != 0) {
        json_decref(parts);
        json_decref(row);
        return NULL;
    }
    return row;
}

typedef struct ListJob {
    json_t *out;
} ListJob;

static int list_job(void *ctx, sqlite3 *db) {
    ListJob *job = ctx;
    sqlite3_stmt *stmt = NULL;
    json_t *sigs = json_array();
    json_t *defs = json_array();

    if (sigs == NULL || defs == NULL) {
        json_decref(sigs);
        json_decref(defs);
        return -1;
    }
    if (sqlite3_prepare_v2(db,
                           "SELECT id, name, IFNULL(grp, ''), html, text, IFNULL(updated, 0) FROM signature ORDER BY name, id",
                           -1,
                           &stmt, NULL) != SQLITE_OK) {
        json_decref(sigs);
        json_decref(defs);
        return -1;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        json_t *row = signature_row(db, stmt);

        if (row == NULL || json_array_append_new(sigs, row) != 0) {
            json_decref(row);
            sqlite3_finalize(stmt);
            json_decref(sigs);
            json_decref(defs);
            return -1;
        }
    }
    sqlite3_finalize(stmt);
    if (sqlite3_prepare_v2(db,
                           "SELECT ra_id, id, IFNULL(signature_id, '') FROM identity WHERE signature_id IS NOT NULL "
                           "AND signature_id != ''",
                           -1, &stmt, NULL) != SQLITE_OK) {
        json_decref(sigs);
        json_decref(defs);
        return -1;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        json_t *row = json_object();
        const char *ra = (const char *)sqlite3_column_text(stmt, 0);
        char account[64];
        const char *slash;

        account[0] = '\0';
        if (ra != NULL) {
            slash = strchr(ra, '/');
            if (slash != NULL && (size_t)(slash - ra) < sizeof(account)) {
                memcpy(account, ra, (size_t)(slash - ra));
                account[slash - ra] = '\0';
            }
        }
        if (row == NULL || json_object_set_new(row, "accountId", json_string(account)) != 0 ||
            json_object_set_new(row, "raId", json_string(ra != NULL ? ra : "")) != 0 ||
            json_object_set_new(row, "identityId",
                                json_string(sqlite3_column_text(stmt, 1) != NULL
                                                ? (const char *)sqlite3_column_text(stmt, 1)
                                                : "")) != 0 ||
            json_object_set_new(row, "signatureId",
                                json_string((const char *)sqlite3_column_text(stmt, 2))) != 0 ||
            json_array_append_new(defs, row) != 0) {
            json_decref(row);
            sqlite3_finalize(stmt);
            json_decref(sigs);
            json_decref(defs);
            return -1;
        }
    }
    sqlite3_finalize(stmt);
    job->out = json_object();
    if (job->out == NULL || json_object_set_new(job->out, "signatures", sigs) != 0 ||
        json_object_set_new(job->out, "defaults", defs) != 0) {
        json_decref(sigs);
        json_decref(defs);
        json_decref(job->out);
        job->out = NULL;
        return -1;
    }
    return 0;
}

int pav_cmd_signature_list(json_t *args, json_t **data, PavError *err) {
    static const char *const ok[] = {NULL};
    ListJob job;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (!ready(err)) {
        return -1;
    }
    if (args != NULL && json_is_object(args) && json_object_size(args) > 0 && unknown_keys(args, ok, err) != 0) {
        return -1;
    }
    memset(&job, 0, sizeof(job));
    if (pav_db_call(list_job, &job) != 0 || job.out == NULL) {
        json_decref(job.out);
        pav_error_set(err, "internal", "cannot list signatures", 0);
        return -1;
    }
    *data = job.out;
    return 0;
}

typedef struct SaveJob {
    char id[ID_MAX];
    char name[256];
    char group[256];
    char *html;
    char *text;
    json_t *parts;
    int64_t updated;
    int missing;
} SaveJob;

static int save_job(void *ctx, sqlite3 *db) {
    SaveJob *job = ctx;
    sqlite3_stmt *stmt = NULL;
    size_t i;

    if (sqlite3_prepare_v2(db,
                           "INSERT INTO signature (id, name, grp, html, text, updated) VALUES (?, ?, ?, ?, ?, ?) "
                           "ON CONFLICT(id) DO UPDATE SET name = excluded.name, grp = excluded.grp, html = excluded.html, "
                           "text = excluded.text, updated = excluded.updated",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, job->id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, job->name, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, job->group, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, job->html != NULL ? job->html : "", -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 5, job->text != NULL ? job->text : "", -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 6, job->updated);
    if (sqlite3_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        return -1;
    }
    sqlite3_finalize(stmt);
    if (sqlite3_prepare_v2(db, "DELETE FROM signature_part WHERE signature_id = ?", -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, job->id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        return -1;
    }
    sqlite3_finalize(stmt);
    if (!json_is_array(job->parts)) {
        return 0;
    }
    for (i = 0; i < json_array_size(job->parts); i++) {
        json_t *row = json_array_get(job->parts, i);
        const char *cid = json_string_value(json_object_get(row, "cid"));
        const char *hash = json_string_value(json_object_get(row, "hash"));
        const char *name = json_string_value(json_object_get(row, "name"));
        const char *mime = json_string_value(json_object_get(row, "mime"));
        int64_t size = json_integer_value(json_object_get(row, "size"));

        if (cid == NULL || hash == NULL) {
            continue;
        }
        if (sqlite3_prepare_v2(db,
                               "INSERT INTO signature_part (signature_id, cid, blob_id, name, mime, size) "
                               "VALUES (?, ?, ?, ?, ?, ?)",
                               -1, &stmt, NULL) != SQLITE_OK) {
            return -1;
        }
        sqlite3_bind_text(stmt, 1, job->id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, cid, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, hash, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, name != NULL ? name : "", -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 5, mime != NULL ? mime : "", -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt, 6, size);
        if (sqlite3_step(stmt) != SQLITE_DONE) {
            sqlite3_finalize(stmt);
            return -1;
        }
        sqlite3_finalize(stmt);
    }
    return 0;
}

typedef struct DefaultJob {
    char ra_id[RA_MAX];
    char identity_id[ID_MAX];
    char signature_id[ID_MAX];
    int clear;
    int missing;
} DefaultJob;

static int default_job(void *ctx, sqlite3 *db) {
    DefaultJob *job = ctx;
    sqlite3_stmt *stmt = NULL;

    if (job->identity_id[0] == '\0') {
        if (sqlite3_prepare_v2(db, "SELECT 1 FROM identity WHERE ra_id = ? LIMIT 1", -1, &stmt, NULL) != SQLITE_OK) {
            return -1;
        }
        sqlite3_bind_text(stmt, 1, job->ra_id, -1, SQLITE_TRANSIENT);
    } else {
        if (sqlite3_prepare_v2(db, "SELECT 1 FROM identity WHERE ra_id = ? AND id = ?", -1, &stmt, NULL) != SQLITE_OK) {
            return -1;
        }
        sqlite3_bind_text(stmt, 1, job->ra_id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, job->identity_id, -1, SQLITE_TRANSIENT);
    }
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        job->missing = 1;
        return 0;
    }
    sqlite3_finalize(stmt);
    if (job->clear) {
        if (job->identity_id[0] == '\0') {
            if (sqlite3_prepare_v2(db, "UPDATE identity SET signature_id = NULL WHERE ra_id = ?", -1, &stmt, NULL) !=
                SQLITE_OK) {
                return -1;
            }
            sqlite3_bind_text(stmt, 1, job->ra_id, -1, SQLITE_TRANSIENT);
        } else {
            if (sqlite3_prepare_v2(db, "UPDATE identity SET signature_id = NULL WHERE ra_id = ? AND id = ?", -1, &stmt,
                                   NULL) != SQLITE_OK) {
                return -1;
            }
            sqlite3_bind_text(stmt, 1, job->ra_id, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 2, job->identity_id, -1, SQLITE_TRANSIENT);
        }
        if (sqlite3_step(stmt) != SQLITE_DONE) {
            sqlite3_finalize(stmt);
            return -1;
        }
        sqlite3_finalize(stmt);
        return 0;
    }
    if (sqlite3_prepare_v2(db, "SELECT 1 FROM signature WHERE id = ?", -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, job->signature_id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        job->missing = 1;
        return 0;
    }
    sqlite3_finalize(stmt);
    if (job->identity_id[0] == '\0') {
        if (sqlite3_prepare_v2(db, "UPDATE identity SET signature_id = ? WHERE ra_id = ?", -1, &stmt, NULL) != SQLITE_OK) {
            return -1;
        }
        sqlite3_bind_text(stmt, 1, job->signature_id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, job->ra_id, -1, SQLITE_TRANSIENT);
    } else {
        if (sqlite3_prepare_v2(db, "UPDATE identity SET signature_id = ? WHERE ra_id = ? AND id = ?", -1, &stmt, NULL) !=
            SQLITE_OK) {
            return -1;
        }
        sqlite3_bind_text(stmt, 1, job->signature_id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, job->ra_id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, job->identity_id, -1, SQLITE_TRANSIENT);
    }
    return sqlite3_step(stmt) == SQLITE_DONE ? (sqlite3_finalize(stmt), 0) : (sqlite3_finalize(stmt), -1);
}

typedef struct WaitNet {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int done;
    int status;
    char *body;
} WaitNet;

static void wait_done(PavReq *req, void *user) {
    WaitNet *wait = user;

    pthread_mutex_lock(&wait->mu);
    wait->status = req->status_code;
    wait->body = req->body_out;
    req->body_out = NULL;
    wait->done = 1;
    pthread_cond_signal(&wait->cv);
    pthread_mutex_unlock(&wait->mu);
}

static int jmap_wait(const char *url, const char *account_id, const char *keyring, const char *username,
                     const char *auth, const char *ca, const char *body, char **out) {
    PavReq req;
    WaitNet wait;

    memset(&req, 0, sizeof(req));
    memset(&wait, 0, sizeof(wait));
    pthread_mutex_init(&wait.mu, NULL);
    pthread_cond_init(&wait.cv, NULL);
    req.method = "POST";
    req.url = url;
    req.account_id = account_id;
    req.keyring_user = keyring;
    req.username = username;
    req.auth_method = auth;
    req.ca_file = ca;
    req.body = body;
    req.body_len = strlen(body);
    req.headers = json_pack("{s:s}", "Content-Type", "application/json");
    req.on_done = wait_done;
    req.user = &wait;
    req.retry_count = PAV_NET_RETRY_MAX - 1;
    if (pav_net_request(&req) != 0) {
        json_decref(req.headers);
        pthread_mutex_destroy(&wait.mu);
        pthread_cond_destroy(&wait.cv);
        return -1;
    }
    pthread_mutex_lock(&wait.mu);
    while (!wait.done) {
        pthread_cond_wait(&wait.cv, &wait.mu);
    }
    pthread_mutex_unlock(&wait.mu);
    json_decref(req.headers);
    pthread_mutex_destroy(&wait.mu);
    pthread_cond_destroy(&wait.cv);
    *out = wait.body;
    return wait.status >= 200 && wait.status < 300 ? 0 : -1;
}

static int push_identity(const char *ra_id, const char *identity_id, const char *html, const char *text) {
    PavConfigLoad *load = pav_core_load();
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    json_t *accounts;
    json_t *session = NULL;
    json_error_t jerr;
    char account_id[64];
    char jmap_id[128];
    char api_url[2048];
    char username[256];
    char auth[32];
    char ca[1024];
    char keyring[192];
    char *session_json = NULL;
    char *body = NULL;
    char *reply = NULL;
    json_t *root;
    json_t *calls;
    json_t *call;
    json_t *args;
    json_t *update;
    json_t *one;
    const char *slash;
    size_t i;
    int rc = -1;

    api_url[0] = '\0';
    username[0] = '\0';
    snprintf(auth, sizeof(auth), "basic");
    ca[0] = '\0';
    if (load == NULL || load->profile == NULL || ra_id == NULL) {
        return 0;
    }
    slash = strchr(ra_id, '/');
    if (slash == NULL || (size_t)(slash - ra_id) >= sizeof(account_id)) {
        return 0;
    }
    memcpy(account_id, ra_id, (size_t)(slash - ra_id));
    account_id[slash - ra_id] = '\0';
    snprintf(jmap_id, sizeof(jmap_id), "%s", slash + 1);
    snprintf(keyring, sizeof(keyring), "%s/%s", load->profile->id, account_id);
    accounts = json_object_get((json_t *)load->profile->doc, "accounts");
    if (json_is_array(accounts)) {
        for (i = 0; i < json_array_size(accounts); i++) {
            json_t *acct = json_array_get(accounts, i);
            const char *id = json_string_value(json_object_get(acct, "id"));
            const char *a;

            if (id == NULL || strcmp(id, account_id) != 0) {
                continue;
            }
            snprintf(username, sizeof(username), "%s",
                     json_string_value(json_object_get(acct, "username")) != NULL
                         ? json_string_value(json_object_get(acct, "username"))
                         : "");
            a = json_string_value(json_object_get(acct, "auth"));
            if (a != NULL && a[0] != '\0') {
                snprintf(auth, sizeof(auth), "%s", a);
            }
            snprintf(api_url, sizeof(api_url), "%s",
                     json_string_value(json_object_get(acct, "apiUrl")) != NULL
                         ? json_string_value(json_object_get(acct, "apiUrl"))
                         : "");
            break;
        }
    }
    if (pav_db_read_begin(&read) != 0) {
        return 0;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "sig.session", "SELECT session_json FROM account_state WHERE account_id = ?",
                       &stmt) == 0 &&
        pav_db_bind_text(stmt, 1, account_id) == 0 && pav_db_step(stmt) == SQLITE_ROW &&
        sqlite3_column_text(stmt, 0) != NULL) {
        session_json = strdup((const char *)sqlite3_column_text(stmt, 0));
    }
    pav_db_read_end(read);
    if (session_json != NULL) {
        session = json_loads(session_json, 0, &jerr);
        if (api_url[0] == '\0') {
            const char *api = json_string_value(json_object_get(session, "apiUrl"));

            if (api != NULL) {
                snprintf(api_url, sizeof(api_url), "%s", api);
            }
        }
    }
    json_decref(session);
    free(session_json);
    if (api_url[0] == '\0') {
        return 0;
    }
    root = json_object();
    calls = json_array();
    call = json_array();
    args = json_object();
    update = json_object();
    one = json_object();
    if (root == NULL || calls == NULL || call == NULL || args == NULL || update == NULL || one == NULL) {
        json_decref(root);
        json_decref(calls);
        json_decref(call);
        json_decref(args);
        json_decref(update);
        json_decref(one);
        return -1;
    }
    json_object_set_new(one, "htmlSignature", json_string(html != NULL ? html : ""));
    json_object_set_new(one, "textSignature", json_string(text != NULL ? text : ""));
    json_object_set_new(update, identity_id, one);
    json_object_set_new(args, "accountId", json_string(jmap_id));
    json_object_set_new(args, "update", update);
    json_array_append_new(call, json_string("Identity/set"));
    json_array_append_new(call, args);
    json_array_append_new(call, json_string("i"));
    json_array_append_new(calls, call);
    json_object_set_new(root, "using", json_pack("[s,s]", "urn:ietf:params:jmap:core", "urn:ietf:params:jmap:mail"));
    json_object_set_new(root, "methodCalls", calls);
    body = json_dumps(root, JSON_COMPACT);
    json_decref(root);
    if (body == NULL) {
        return -1;
    }
    rc = jmap_wait(api_url, account_id, keyring, username, auth, ca[0] != '\0' ? ca : NULL, body, &reply);
    free(body);
    pav_net_free(reply);
    return rc;
}

typedef struct PushRaJob {
    char ra_id[RA_MAX];
    json_t *rows;
} PushRaJob;

static int push_ra_job(void *ctx, sqlite3 *db) {
    PushRaJob *job = ctx;
    sqlite3_stmt *stmt = NULL;

    job->rows = json_array();
    if (job->rows == NULL) {
        return -1;
    }
    if (sqlite3_prepare_v2(db,
                           "SELECT identity.id, IFNULL(signature.html, ''), IFNULL(signature.text, '') "
                           "FROM identity LEFT JOIN signature ON signature.id = identity.signature_id "
                           "WHERE identity.ra_id = ?",
                           -1, &stmt, NULL) != SQLITE_OK) {
        json_decref(job->rows);
        job->rows = NULL;
        return -1;
    }
    sqlite3_bind_text(stmt, 1, job->ra_id, -1, SQLITE_TRANSIENT);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        json_t *row = json_pack("{s:s,s:s,s:s}", "id",
                                sqlite3_column_text(stmt, 0) != NULL ? (const char *)sqlite3_column_text(stmt, 0) : "",
                                "html",
                                sqlite3_column_text(stmt, 1) != NULL ? (const char *)sqlite3_column_text(stmt, 1) : "",
                                "text",
                                sqlite3_column_text(stmt, 2) != NULL ? (const char *)sqlite3_column_text(stmt, 2) : "");

        if (row == NULL || json_array_append_new(job->rows, row) != 0) {
            json_decref(row);
            sqlite3_finalize(stmt);
            json_decref(job->rows);
            job->rows = NULL;
            return -1;
        }
    }
    sqlite3_finalize(stmt);
    return 0;
}

static void push_ra_defaults(const char *ra_id) {
    PushRaJob job;
    size_t i;

    memset(&job, 0, sizeof(job));
    snprintf(job.ra_id, sizeof(job.ra_id), "%s", ra_id);
    if (pav_db_call(push_ra_job, &job) != 0 || job.rows == NULL) {
        json_decref(job.rows);
        return;
    }
    for (i = 0; i < json_array_size(job.rows); i++) {
        json_t *row = json_array_get(job.rows, i);
        const char *id = json_string_value(json_object_get(row, "id"));
        const char *html = json_string_value(json_object_get(row, "html"));
        const char *text = json_string_value(json_object_get(row, "text"));

        if (id != NULL && id[0] != '\0') {
            (void)push_identity(ra_id, id, html != NULL ? html : "", text != NULL ? text : "");
        }
    }
    json_decref(job.rows);
}

static int copy_file_sig(const char *src, const char *dst) {
    FILE *in = fopen(src, "rb");
    FILE *out;
    char buf[8192];
    size_t n;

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
    fclose(in);
    fclose(out);
    return pav_file_private(dst);
}

static const char *base_name_sig(const char *path) {
    const char *slash;
    const char *bslash;

    if (path == NULL) {
        return "image";
    }
    slash = strrchr(path, '/');
    bslash = strrchr(path, '\\');
    if (bslash != NULL && (slash == NULL || bslash > slash)) {
        slash = bslash;
    }
    return slash != NULL && slash[1] != '\0' ? slash + 1 : path;
}

static const char *mime_of_name_sig(const char *name) {
    const char *dot = name != NULL ? strrchr(name, '.') : NULL;

    if (dot == NULL) {
        return "application/octet-stream";
    }
    if (strcmp(dot, ".png") == 0 || strcmp(dot, ".PNG") == 0) {
        return "image/png";
    }
    if (strcmp(dot, ".jpg") == 0 || strcmp(dot, ".jpeg") == 0 || strcmp(dot, ".JPG") == 0) {
        return "image/jpeg";
    }
    if (strcmp(dot, ".gif") == 0 || strcmp(dot, ".GIF") == 0) {
        return "image/gif";
    }
    if (strcmp(dot, ".webp") == 0) {
        return "image/webp";
    }
    if (strcmp(dot, ".mp4") == 0) {
        return "video/mp4";
    }
    if (strcmp(dot, ".webm") == 0) {
        return "video/webm";
    }
    return "application/octet-stream";
}

static int store_sig_file(const char *path, char *hash, size_t hash_n, int64_t *size_out) {
    PavConfigLoad *load = pav_core_load();
    const PavPlatform *platform = pav_platform();
    char dir[4096];
    char tmp[4096];
    char name[64];
    struct stat st;

    if (path == NULL || !pav_path_is_absolute(path) || hash == NULL || hash_n < 65) {
        return -1;
    }
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
        return -1;
    }
    if (load == NULL || load->profile == NULL || load->profile->resolved_cache[0] == '\0') {
        return -1;
    }
    if (pav_path_join(dir, sizeof(dir), load->profile->resolved_cache, "attach") != 0) {
        return -1;
    }
    if (platform == NULL || platform->mkdir_private == NULL || platform->mkdir_private(dir) != 0) {
        return -1;
    }
    snprintf(name, sizeof(name), "sig-%lld.bin", (long long)pav_now_ms());
    if (pav_path_join(tmp, sizeof(tmp), dir, name) != 0) {
        return -1;
    }
    if (copy_file_sig(path, tmp) != 0 || pav_icon_sha256_file(tmp, hash) != 0 || pav_blob_shared_take(hash, tmp) != 0) {
        remove(tmp);
        return -1;
    }
    if (size_out != NULL) {
        *size_out = (int64_t)st.st_size;
    }
    return 0;
}

typedef struct PartsJob {
    char id[ID_MAX];
    json_t *parts;
} PartsJob;

static int parts_job(void *ctx, sqlite3 *db) {
    PartsJob *job = ctx;

    job->parts = parts_of(db, job->id);
    return job->parts != NULL ? 0 : -1;
}

typedef struct GroupJob {
    char id[ID_MAX];
    char group[256];
} GroupJob;

static int group_job(void *ctx, sqlite3 *db) {
    GroupJob *job = ctx;
    sqlite3_stmt *stmt = NULL;

    job->group[0] = '\0';
    if (sqlite3_prepare_v2(db, "SELECT IFNULL(grp, '') FROM signature WHERE id = ?", -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, job->id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) == SQLITE_ROW && sqlite3_column_text(stmt, 0) != NULL) {
        snprintf(job->group, sizeof(job->group), "%s", (const char *)sqlite3_column_text(stmt, 0));
    }
    sqlite3_finalize(stmt);
    return 0;
}

int pav_cmd_signature_set(json_t *args, json_t **data, PavError *err) {
    static const char *const ok[] = {"id", "name", "group", "html", "text", "identityId", "accountId", "raId",
                                     "signatureId", "parts", "attachPath", "attachInline", NULL};
    const char *id;
    const char *name;
    const char *html;
    const char *text;
    const char *identity_id;
    const char *ra_id;
    const char *account_id;
    json_t *sig_id;
    SaveJob save;
    DefaultJob def;
    char *safe = NULL;
    char *plain = NULL;
    char *mapped = NULL;
    json_t *parts;
    ListJob listed;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (!ready(err) || unknown_keys(args, ok, err) != 0) {
        return -1;
    }
    identity_id = json_string_value(json_object_get(args, "identityId"));
    ra_id = json_string_value(json_object_get(args, "raId"));
    account_id = json_string_value(json_object_get(args, "accountId"));
    (void)account_id;
    sig_id = json_object_get(args, "signatureId");
    name = json_string_value(json_object_get(args, "name"));
    if (name == NULL && ra_id != NULL) {
        memset(&def, 0, sizeof(def));
        snprintf(def.ra_id, sizeof(def.ra_id), "%s", ra_id);
        if (identity_id != NULL) {
            snprintf(def.identity_id, sizeof(def.identity_id), "%s", identity_id);
        }
        if (json_is_null(sig_id) || sig_id == NULL) {
            def.clear = 1;
        } else if (json_is_string(sig_id)) {
            snprintf(def.signature_id, sizeof(def.signature_id), "%s", json_string_value(sig_id));
        } else {
            pav_error_set(err, "bad_args", "signatureId is invalid", 0);
            return -1;
        }
        if (pav_db_call(default_job, &def) != 0) {
            pav_error_set(err, "internal", "cannot store default", 0);
            return -1;
        }
        if (def.missing) {
            pav_error_set(err, "not_found", "identity or signature is missing", 0);
            return -1;
        }
        push_ra_defaults(ra_id);
        *data = json_pack("{s:b}", "ok", 1);
        return *data != NULL ? 0 : -1;
    }
    if (name == NULL && identity_id != NULL) {
        pav_error_set(err, "bad_args", "raId is required", 0);
        return -1;
    }
    if (name == NULL || name[0] == '\0') {
        pav_error_set(err, "bad_args", "name is required", 0);
        return -1;
    }
    html = json_string_value(json_object_get(args, "html"));
    text = json_string_value(json_object_get(args, "text"));
    if (html == NULL) {
        html = "";
    }
    if (sanitize_compose(html, &safe, text == NULL ? &plain : NULL) != 0) {
        pav_error_set(err, "bad_args", "html is invalid", 0);
        return -1;
    }
    parts = json_object_get(args, "parts");
    memset(&save, 0, sizeof(save));
    id = json_string_value(json_object_get(args, "id"));
    if (id != NULL && id[0] != '\0') {
        snprintf(save.id, sizeof(save.id), "%s", id);
    } else {
        g_sig_seq++;
        snprintf(save.id, sizeof(save.id), "sg-%lld-%u", (long long)pav_now_ms(), g_sig_seq);
    }
    {
        json_t *owned = NULL;
        const char *attach_path = json_string_value(json_object_get(args, "attachPath"));

        if (json_is_array(parts)) {
            owned = json_deep_copy(parts);
        } else if (id != NULL && id[0] != '\0') {
            PartsJob loaded;

            memset(&loaded, 0, sizeof(loaded));
            snprintf(loaded.id, sizeof(loaded.id), "%s", save.id);
            if (pav_db_call(parts_job, &loaded) == 0) {
                owned = loaded.parts;
            }
        }
        if (owned == NULL) {
            owned = json_array();
        }
        if (attach_path != NULL) {
            char hash[65];
            char cid[96];
            int64_t size = 0;
            json_t *row;
            const char *fname;
            int inline_part = json_object_get(args, "attachInline") == NULL ||
                              json_is_true(json_object_get(args, "attachInline"));

            if (!pav_path_is_absolute(attach_path) || store_sig_file(attach_path, hash, sizeof(hash), &size) != 0) {
                json_decref(owned);
                free(safe);
                free(plain);
                pav_error_set(err, "bad_args", "cannot copy that file", 0);
                return -1;
            }
            fname = base_name_sig(attach_path);
            row = json_object();
            snprintf(cid, sizeof(cid), "pav-%s@pavillion", hash);
            if (row == NULL || json_object_set_new(row, "cid", json_string(cid)) != 0 ||
                json_object_set_new(row, "hash", json_string(hash)) != 0 ||
                json_object_set_new(row, "name", json_string(fname)) != 0 ||
                json_object_set_new(row, "mime", json_string(mime_of_name_sig(fname))) != 0 ||
                json_object_set_new(row, "size", json_integer(size)) != 0 ||
                json_object_set_new(row, "inline", inline_part ? json_true() : json_false()) != 0 ||
                json_array_append_new(owned, row) != 0) {
                json_decref(row);
                json_decref(owned);
                free(safe);
                free(plain);
                pav_error_set(err, "internal", "cannot store signature part", 0);
                return -1;
            }
        }
        parts = owned;
        if (pav_mime_map_blobs(safe, parts, &mapped) != 0) {
            json_decref(owned);
            free(safe);
            free(plain);
            pav_error_set(err, "internal", "cannot map signature", 0);
            return -1;
        }
        save.parts = owned;
    }
    snprintf(save.name, sizeof(save.name), "%s", name);
    {
        json_t *group_val = json_object_get(args, "group");
        const char *group = json_string_value(group_val);

        save.group[0] = '\0';
        if (group_val != NULL && !json_is_string(group_val)) {
            json_decref(save.parts);
            free(safe);
            free(plain);
            free(mapped);
            pav_error_set(err, "bad_args", "group is invalid", 0);
            return -1;
        }
        if (group != NULL) {
            while (*group == ' ' || *group == '\t') {
                group++;
            }
            if (strlen(group) >= sizeof(save.group)) {
                json_decref(save.parts);
                free(safe);
                free(plain);
                free(mapped);
                pav_error_set(err, "bad_args", "group is too long", 0);
                return -1;
            }
            snprintf(save.group, sizeof(save.group), "%s", group);
            {
                size_t n = strlen(save.group);

                while (n > 0 && (save.group[n - 1] == ' ' || save.group[n - 1] == '\t')) {
                    save.group[--n] = '\0';
                }
            }
        } else if (id != NULL && id[0] != '\0') {
            GroupJob loaded;

            memset(&loaded, 0, sizeof(loaded));
            snprintf(loaded.id, sizeof(loaded.id), "%s", save.id);
            if (pav_db_call(group_job, &loaded) == 0) {
                snprintf(save.group, sizeof(save.group), "%s", loaded.group);
            }
        }
    }
    save.html = mapped;
    save.text = plain != NULL ? plain : (char *)(text != NULL ? text : "");
    save.updated = pav_now_ms();
    if (pav_db_call(save_job, &save) != 0) {
        json_decref(save.parts);
        free(safe);
        free(plain);
        free(mapped);
        pav_error_set(err, "internal", "cannot store signature", 0);
        return -1;
    }
    json_decref(save.parts);
    if (identity_id != NULL && ra_id != NULL) {
        memset(&def, 0, sizeof(def));
        snprintf(def.ra_id, sizeof(def.ra_id), "%s", ra_id);
        snprintf(def.identity_id, sizeof(def.identity_id), "%s", identity_id);
        snprintf(def.signature_id, sizeof(def.signature_id), "%s", save.id);
        (void)pav_db_call(default_job, &def);
        (void)push_identity(ra_id, identity_id, mapped, save.text);
    }
    free(safe);
    free(plain);
    free(mapped);
    memset(&listed, 0, sizeof(listed));
    if (pav_db_call(list_job, &listed) != 0 || listed.out == NULL) {
        json_decref(listed.out);
        pav_error_set(err, "internal", "cannot read signature", 0);
        return -1;
    }
    {
        json_t *sigs = json_object_get(listed.out, "signatures");
        size_t i;

        *data = NULL;
        if (json_is_array(sigs)) {
            for (i = 0; i < json_array_size(sigs); i++) {
                json_t *row = json_array_get(sigs, i);
                const char *rid = json_string_value(json_object_get(row, "id"));

                if (rid != NULL && strcmp(rid, save.id) == 0) {
                    *data = json_deep_copy(row);
                    break;
                }
            }
        }
        json_decref(listed.out);
    }
    return *data != NULL ? 0 : -1;
}

typedef struct DelJob {
    char id[ID_MAX];
    int missing;
} DelJob;

static int del_job(void *ctx, sqlite3 *db) {
    DelJob *job = ctx;
    sqlite3_stmt *stmt = NULL;

    if (sqlite3_prepare_v2(db, "SELECT 1 FROM signature WHERE id = ?", -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, job->id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        job->missing = 1;
        return 0;
    }
    sqlite3_finalize(stmt);
    if (sqlite3_prepare_v2(db, "UPDATE identity SET signature_id = NULL WHERE signature_id = ?", -1, &stmt, NULL) !=
        SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, job->id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        return -1;
    }
    sqlite3_finalize(stmt);
    if (sqlite3_prepare_v2(db, "DELETE FROM signature_part WHERE signature_id = ?", -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, job->id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        return -1;
    }
    sqlite3_finalize(stmt);
    if (sqlite3_prepare_v2(db, "DELETE FROM signature WHERE id = ?", -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, job->id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        return -1;
    }
    sqlite3_finalize(stmt);
    return 0;
}

int pav_cmd_signature_delete(json_t *args, json_t **data, PavError *err) {
    static const char *const ok[] = {"id", NULL};
    const char *id = json_string_value(json_object_get(args, "id"));
    DelJob job;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (!ready(err) || unknown_keys(args, ok, err) != 0) {
        return -1;
    }
    if (id == NULL || id[0] == '\0') {
        pav_error_set(err, "bad_args", "id is required", 0);
        return -1;
    }
    memset(&job, 0, sizeof(job));
    snprintf(job.id, sizeof(job.id), "%s", id);
    if (pav_db_call(del_job, &job) != 0) {
        pav_error_set(err, "internal", "cannot delete signature", 0);
        return -1;
    }
    if (job.missing) {
        pav_error_set(err, "not_found", "signature is missing", 0);
        return -1;
    }
    *data = json_object();
    return *data != NULL ? 0 : -1;
}

static char *dup_text_sig(const char *text);

static int is_p_open(const char *p) {
    return p[0] == '<' && (p[1] == 'p' || p[1] == 'P') && (p[2] == '>' || p[2] == ' ' || p[2] == '/');
}

/* Reply quote starts at the attribution paragraph, then the blockquote.
   Forward quote starts at the forwarded-message paragraph. */
static const char *quote_mark(const char *src) {
    const char *mark;
    const char *p;

    mark = strstr(src, "<blockquote");
    if (mark != NULL) {
        p = mark;
        while (p > src && (p[-1] == ' ' || p[-1] == '\t' || p[-1] == '\n' || p[-1] == '\r')) {
            p--;
        }
        if ((size_t)(p - src) >= 10 && strncmp(p - 10, "wrote:</p>", 10) == 0) {
            p -= 10;
            while (p > src && !is_p_open(p)) {
                p--;
            }
            if (is_p_open(p)) {
                return p;
            }
        }
        return mark;
    }
    mark = strstr(src, "---------- Forwarded message ----------");
    if (mark != NULL) {
        while (mark > src && mark[-1] != '<') {
            mark--;
        }
        if (mark > src) {
            mark--;
        }
        return mark;
    }
    return NULL;
}

static char *insert_html(const char *body, const char *sig, int at_end) {
    const char *src = body != NULL ? body : "";
    const char *mark;
    size_t n;
    char *out;

    if (sig == NULL || sig[0] == '\0') {
        return dup_text_sig(src);
    }
    if (at_end) {
        n = strlen(src) + strlen(sig) + 40;
        out = malloc(n);
        if (out == NULL) {
            return NULL;
        }
        snprintf(out, n, "%s<div class=\"pav-signature\">%s</div>", src, sig);
        return out;
    }
    mark = quote_mark(src);
    if (mark == NULL) {
        return insert_html(src, sig, 1);
    }
    n = strlen(src) + strlen(sig) + 40;
    out = malloc(n);
    if (out == NULL) {
        return NULL;
    }
    memcpy(out, src, (size_t)(mark - src));
    memcpy(out + (mark - src), "<div class=\"pav-signature\">", 27);
    memcpy(out + (mark - src) + 27, sig, strlen(sig));
    memcpy(out + (mark - src) + 27 + strlen(sig), "</div>", 6);
    memcpy(out + (mark - src) + 33 + strlen(sig), mark, strlen(mark) + 1);
    return out;
}

/* dup_text is local to this file under another name because mime_build has its own. */
static char *dup_text_sig(const char *text) {
    size_t n;
    char *out;

    if (text == NULL) {
        text = "";
    }
    n = strlen(text);
    out = malloc(n + 1);
    if (out == NULL) {
        return NULL;
    }
    memcpy(out, text, n + 1);
    return out;
}

int pav_signature_insert(sqlite3 *db, json_t *draft, const char *ra_id) {
    const char *identity_id;
    const char *mode;
    sqlite3_stmt *stmt = NULL;
    char sig_id[ID_MAX];
    char *html = NULL;
    char *text = NULL;
    char *next_html;
    char *next_text;
    json_t *parts;
    json_t *attachments;
    size_t i;
    int at_end;

    if (db == NULL || draft == NULL) {
        return -1;
    }
    identity_id = json_string_value(json_object_get(draft, "identityId"));
    if (identity_id == NULL || ra_id == NULL || ra_id[0] == '\0') {
        return 0;
    }
    if (sqlite3_prepare_v2(db, "SELECT IFNULL(signature_id, '') FROM identity WHERE ra_id = ? AND id = ?", -1, &stmt,
                           NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, ra_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, identity_id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        return 0;
    }
    snprintf(sig_id, sizeof(sig_id), "%s",
             sqlite3_column_text(stmt, 0) != NULL ? (const char *)sqlite3_column_text(stmt, 0) : "");
    sqlite3_finalize(stmt);
    if (sig_id[0] == '\0') {
        return 0;
    }
    if (sqlite3_prepare_v2(db, "SELECT IFNULL(html, ''), IFNULL(text, '') FROM signature WHERE id = ?", -1, &stmt, NULL) !=
        SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, sig_id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        return 0;
    }
    html = dup_text_sig((const char *)sqlite3_column_text(stmt, 0));
    text = dup_text_sig((const char *)sqlite3_column_text(stmt, 1));
    sqlite3_finalize(stmt);
    if (html == NULL || text == NULL) {
        free(html);
        free(text);
        return -1;
    }
    mode = json_string_value(json_object_get(draft, "mode"));
    {
        const char *quote_html = json_string_value(json_object_get(draft, "quoteHtml"));
        int pictured = quote_html != NULL && quote_html[0] != '\0';

        at_end = mode == NULL || strcmp(mode, "new") == 0 || strcmp(mode, "forward_attach") == 0 ||
                 ((strcmp(mode, "reply") == 0 || strcmp(mode, "reply_all") == 0 || strcmp(mode, "forward") == 0) &&
                  pictured);
    }
    next_html = insert_html(json_string_value(json_object_get(draft, "html")), html, at_end);
    {
        const char *body = json_string_value(json_object_get(draft, "text"));
        size_t n = strlen(body != NULL ? body : "") + strlen(text) + 3;

        next_text = malloc(n);
        if (next_text != NULL) {
            if (at_end) {
                snprintf(next_text, n, "%s%s%s", body != NULL ? body : "", body != NULL && body[0] != '\0' ? "\n" : "",
                         text);
            } else {
                snprintf(next_text, n, "%s\n%s", text, body != NULL ? body : "");
            }
        }
    }
    free(html);
    free(text);
    if (next_html == NULL || next_text == NULL) {
        free(next_html);
        free(next_text);
        return -1;
    }
    json_object_set_new(draft, "html", json_string(next_html));
    json_object_set_new(draft, "text", json_string(next_text));
    free(next_html);
    free(next_text);
    parts = parts_of(db, sig_id);
    attachments = json_object_get(draft, "attachments");
    if (!json_is_array(attachments)) {
        attachments = json_array();
        json_object_set_new(draft, "attachments", attachments);
    }
    if (json_is_array(parts) && json_is_array(attachments)) {
        for (i = 0; i < json_array_size(parts); i++) {
            json_t *part = json_deep_copy(json_array_get(parts, i));
            char id[64];

            if (part == NULL) {
                json_decref(parts);
                return -1;
            }
            snprintf(id, sizeof(id), "att-sig-%zu", i + 1);
            json_object_set_new(part, "id", json_string(id));
            json_array_append_new(attachments, part);
        }
    }
    json_decref(parts);
    json_object_set_new(draft, "signatureId", json_string(sig_id));
    return 0;
}

int pav_signature_import_identity(sqlite3 *db, const char *ra_id, const char *id, const char *html, const char *text) {
    sqlite3_stmt *stmt = NULL;
    char sig_id[ID_MAX];
    char name[256];
    int64_t now = pav_now_ms();

    if (db == NULL || ra_id == NULL || id == NULL) {
        return -1;
    }
    if ((html == NULL || html[0] == '\0') && (text == NULL || text[0] == '\0')) {
        return 0;
    }
    if (sqlite3_prepare_v2(db, "SELECT IFNULL(signature_id, ''), IFNULL(email, '') FROM identity WHERE ra_id = ? AND id = ?",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, ra_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        return 0;
    }
    if (sqlite3_column_text(stmt, 0) != NULL && ((const char *)sqlite3_column_text(stmt, 0))[0] != '\0') {
        sqlite3_finalize(stmt);
        return 0;
    }
    snprintf(name, sizeof(name), "%s",
             sqlite3_column_text(stmt, 1) != NULL ? (const char *)sqlite3_column_text(stmt, 1) : id);
    sqlite3_finalize(stmt);
    g_sig_seq++;
    snprintf(sig_id, sizeof(sig_id), "sg-%lld-%u", (long long)now, g_sig_seq);
    if (sqlite3_prepare_v2(db, "INSERT INTO signature (id, name, grp, html, text, updated) VALUES (?, ?, '', ?, ?, ?)", -1,
                           &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, sig_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, name, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, html != NULL ? html : "", -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, text != NULL ? text : "", -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 5, now);
    if (sqlite3_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        return -1;
    }
    sqlite3_finalize(stmt);
    if (sqlite3_prepare_v2(db, "UPDATE identity SET signature_id = ? WHERE ra_id = ? AND id = ?", -1, &stmt, NULL) !=
        SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, sig_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, ra_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        return -1;
    }
    sqlite3_finalize(stmt);
    if (sqlite3_prepare_v2(db,
                           "UPDATE identity SET signature_id = ? WHERE ra_id = ? AND (signature_id IS NULL OR signature_id = '')",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, sig_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, ra_id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        return -1;
    }
    sqlite3_finalize(stmt);
    return 0;
}
