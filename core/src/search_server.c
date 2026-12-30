/* Q-2. Server search: Email/query, fetch missing headers, merge. */

#define _POSIX_C_SOURCE 200809L

#include "pav_search.h"

#include "account.h"
#include "dispatch.h"
#include "pav_activity.h"
#include "pav_db.h"
#include "pav_fts.h"
#include "pav_jmap.h"
#include "pav_net.h"
#include "pavillion.h"

#include <jansson.h>
#include <sqlite3.h>

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REMOTE_MAX 64
#define ID_MAX 256
#define URL_MAX 2048
#define GET_BATCH 50
#define QUERY_PAGE 500

typedef struct Remote {
    char ra_id[ID_MAX];
    char account_id[64];
    char jmap_id[ID_MAX];
    char *session_json;
} Remote;

typedef struct Auth {
    char url[URL_MAX];
    char account_id[64];
    char username[256];
    char auth[32];
    char ca[4096];
    char keyring[320];
} Auth;

typedef struct Hit {
    char ra_id[ID_MAX];
    char email_id[ID_MAX];
    int64_t rowid;
    int fetched;
} Hit;

static int copy_fit(char *dst, size_t n, const char *src) {
    size_t len;

    if (dst == NULL || n == 0) {
        return -1;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return 0;
    }
    len = strlen(src);
    if (len >= n) {
        return -1;
    }
    memcpy(dst, src, len + 1);
    return 0;
}

static int64_t days_from_civil(int year, int month, int day) {
    int y = year;
    int era;
    unsigned yoe;
    unsigned doy;
    unsigned doe;

    y -= month <= 2;
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = (unsigned)(y - era * 400);
    doy = (153u * (unsigned)(month + (month > 2 ? -3 : 9)) + 2u) / 5u + (unsigned)day - 1u;
    doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return (int64_t)era * 146097 + (int64_t)doe - 719468;
}

static int64_t utc_date_ms(const char *text) {
    int year;
    int month;
    int day;
    int hour;
    int min;
    int sec;
    int64_t days;

    if (text == NULL || sscanf(text, "%d-%d-%dT%d:%d:%d", &year, &month, &day, &hour, &min, &sec) != 6) {
        return 0;
    }
    if (month < 1 || month > 12 || day < 1 || day > 31 || hour < 0 || hour > 23 || min < 0 || min > 59 ||
        sec < 0 || sec > 60) {
        return 0;
    }
    days = days_from_civil(year, month, day);
    return (days * 86400 + (int64_t)hour * 3600 + (int64_t)min * 60 + sec) * 1000;
}

static char *dump_json(const json_t *value) {
    if (value == NULL || json_is_null(value)) {
        return NULL;
    }
    return json_dumps(value, JSON_COMPACT);
}

static int profile_account_copy(const char *account_id, Auth *auth) {
    PavConfigLoad *load = pav_core_load();
    json_t *accounts;
    size_t i;
    const char *auth_in;

    if (load == NULL || load->profile == NULL || load->profile->doc == NULL || load->profile->id[0] == '\0') {
        return -1;
    }
    accounts = json_object_get((json_t *)load->profile->doc, "accounts");
    if (!json_is_array(accounts)) {
        return -1;
    }
    for (i = 0; i < json_array_size(accounts); i++) {
        json_t *acct = json_array_get(accounts, i);
        const char *id = json_string_value(json_object_get(acct, "id"));

        if (id == NULL || strcmp(id, account_id) != 0) {
            continue;
        }
        if (copy_fit(auth->username, sizeof(auth->username),
                     json_string_value(json_object_get(acct, "username"))) != 0) {
            return -1;
        }
        auth_in = json_string_value(json_object_get(acct, "auth"));
        if (copy_fit(auth->auth, sizeof(auth->auth),
                     auth_in != NULL && auth_in[0] != '\0' ? auth_in : "basic") != 0) {
            return -1;
        }
        if (copy_fit(auth->ca, sizeof(auth->ca), pav_account_ca_path(acct)) != 0) {
            return -1;
        }
        if ((size_t)snprintf(auth->keyring, sizeof(auth->keyring), "%s/%s", load->profile->id, account_id) >=
            sizeof(auth->keyring)) {
            return -1;
        }
        return 0;
    }
    return -1;
}

static int fill_auth(Remote *remote, Auth *auth) {
    PavJmapSession session;
    char parse_err[256];
    char saved[URL_MAX];

    memset(auth, 0, sizeof(*auth));
    if (remote->session_json == NULL || remote->session_json[0] == '\0') {
        return -1;
    }
    memset(&session, 0, sizeof(session));
    if (pav_jmap_parse_session(remote->session_json, strlen(remote->session_json), &session, parse_err,
                               sizeof(parse_err)) != 0 ||
        session.api_url[0] == '\0') {
        pav_jmap_session_free(&session);
        return -1;
    }
    if (copy_fit(auth->url, sizeof(auth->url), session.api_url) != 0) {
        pav_jmap_session_free(&session);
        return -1;
    }
    pav_jmap_session_free(&session);
    if (pav_account_saved_api_url(remote->account_id, saved, sizeof(saved)) == 0) {
        if (copy_fit(auth->url, sizeof(auth->url), saved) != 0) {
            return -1;
        }
    }
    if (copy_fit(auth->account_id, sizeof(auth->account_id), remote->account_id) != 0) {
        return -1;
    }
    return profile_account_copy(remote->account_id, auth);
}

typedef struct SearchWait {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int done;
} SearchWait;

static void search_exchange_done(PavReq *req, void *user) {
    SearchWait *wait = user;

    (void)req;
    pthread_mutex_lock(&wait->mu);
    wait->done = 1;
    pthread_cond_signal(&wait->cv);
    pthread_mutex_unlock(&wait->mu);
}

/* pav_net_request returns when the call is queued. The body is ready in on_done. */
static char *jmap_exchange(const Auth *auth, const char *request) {
    PavReq req;
    SearchWait wait;
    char *copy = NULL;

    if (auth == NULL || request == NULL || strncmp(auth->url, "https://", 8) != 0) {
        return NULL;
    }
    memset(&req, 0, sizeof(req));
    memset(&wait, 0, sizeof(wait));
    pthread_mutex_init(&wait.mu, NULL);
    pthread_cond_init(&wait.cv, NULL);
    req.method = "POST";
    req.url = auth->url;
    req.account_id = auth->account_id;
    req.keyring_user = auth->keyring;
    req.username = auth->username;
    req.auth_method = auth->auth;
    req.ca_file = auth->ca[0] != '\0' ? auth->ca : NULL;
    req.body = request;
    req.body_len = strlen(request);
    req.headers = json_pack("{s:s}", "Content-Type", "application/json");
    req.retry_count = PAV_NET_RETRY_MAX - 1;
    req.on_done = search_exchange_done;
    req.user = &wait;
    if (req.headers == NULL) {
        pthread_cond_destroy(&wait.cv);
        pthread_mutex_destroy(&wait.mu);
        return NULL;
    }
    if (pav_net_request(&req) != 0) {
        json_decref(req.headers);
        pthread_cond_destroy(&wait.cv);
        pthread_mutex_destroy(&wait.mu);
        return NULL;
    }
    pthread_mutex_lock(&wait.mu);
    while (!wait.done) {
        pthread_cond_wait(&wait.cv, &wait.mu);
    }
    pthread_mutex_unlock(&wait.mu);
    if (req.auth_rc == 0 && req.status_code == 200 && req.body_out != NULL) {
        copy = malloc(req.body_out_len + 1);
        if (copy != NULL) {
            memcpy(copy, req.body_out, req.body_out_len);
            copy[req.body_out_len] = '\0';
        }
    }
    json_decref(req.headers);
    json_decref(req.resp_headers);
    pav_net_free(req.body_out);
    pthread_cond_destroy(&wait.cv);
    pthread_mutex_destroy(&wait.mu);
    return copy;
}

static char *build_request(json_t *calls) {
    json_t *root = json_object();
    json_t *using = json_array();
    char *text;

    if (root == NULL || using == NULL || calls == NULL) {
        json_decref(root);
        json_decref(using);
        json_decref(calls);
        return NULL;
    }
    if (json_array_append_new(using, json_string("urn:ietf:params:jmap:core")) != 0 ||
        json_array_append_new(using, json_string("urn:ietf:params:jmap:mail")) != 0 ||
        json_object_set_new(root, "using", using) != 0 || json_object_set(root, "methodCalls", calls) != 0) {
        json_decref(using);
        json_decref(root);
        json_decref(calls);
        return NULL;
    }
    using = NULL;
    text = json_dumps(root, JSON_COMPACT);
    json_decref(root);
    json_decref(calls);
    return text;
}

static json_t *method_named(json_t *resp, const char *name) {
    json_t *responses;
    size_t i;

    responses = json_object_get(resp, "methodResponses");
    if (!json_is_array(responses)) {
        return NULL;
    }
    for (i = 0; i < json_array_size(responses); i++) {
        json_t *entry = json_array_get(responses, i);
        const char *got = json_string_value(json_array_get(entry, 0));

        if (got != NULL && strcmp(got, name) == 0) {
            return json_array_get(entry, 1);
        }
    }
    return NULL;
}

static int load_remotes(const PavSearchIn *in, Remote *out, int *n) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    int rc;

    *n = 0;
    if (pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "search.remotes",
                       "SELECT r.id, r.account_id, r.jmap_account_id, s.session_json, IFNULL(r.name, '') "
                       "FROM remote_account r JOIN account_state s ON s.account_id = r.account_id "
                       "ORDER BY r.account_id, r.id",
                       &stmt) != 0) {
        pav_db_read_end(read);
        return -1;
    }
    while ((rc = pav_db_step(stmt)) == SQLITE_ROW && *n < REMOTE_MAX) {
        const char *ra = (const char *)sqlite3_column_text(stmt, 0);
        const char *account = (const char *)sqlite3_column_text(stmt, 1);
        const char *jmap = (const char *)sqlite3_column_text(stmt, 2);
        const char *session = (const char *)sqlite3_column_text(stmt, 3);
        const char *rname = (const char *)sqlite3_column_text(stmt, 4);
        int keep = 1;
        int i;

        if (ra == NULL || account == NULL || jmap == NULL) {
            continue;
        }
        if (in->have_accounts) {
            keep = 0;
            for (i = 0; i < in->ra_n; i++) {
                if (in->ra_ids[i] != NULL && strcmp(in->ra_ids[i], account) == 0) {
                    keep = 1;
                    break;
                }
            }
        }
        if (keep && in->account_token != NULL && strcmp(in->account_token, account) != 0 &&
            (rname == NULL || strcmp(in->account_token, rname) != 0) && strcmp(in->account_token, ra) != 0) {
            keep = 0;
        }
        if (keep && in->mailbox_node != NULL) {
            char prefix[ID_MAX + 8];

            snprintf(prefix, sizeof(prefix), "mbx:%s:", ra);
            if (strncmp(in->mailbox_node, prefix, strlen(prefix)) != 0) {
                keep = 0;
            }
        }
        if (!keep) {
            continue;
        }
        if (copy_fit(out[*n].ra_id, sizeof(out[*n].ra_id), ra) != 0 ||
            copy_fit(out[*n].account_id, sizeof(out[*n].account_id), account) != 0 ||
            copy_fit(out[*n].jmap_id, sizeof(out[*n].jmap_id), jmap) != 0) {
            continue;
        }
        out[*n].session_json = session != NULL ? strdup(session) : NULL;
        (*n)++;
    }
    pav_db_read_end(read);
    return rc == SQLITE_DONE || rc == SQLITE_ROW ? 0 : -1;
}

static void free_remotes(Remote *remotes, int n) {
    int i;

    for (i = 0; i < n; i++) {
        free(remotes[i].session_json);
        remotes[i].session_json = NULL;
    }
}

static int mailbox_ids_for(const char *ra, const char *token, char ids[][128], int cap, int *n) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    int rc;

    *n = 0;
    if (token == NULL) {
        return 0;
    }
    if (pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "search.mbox",
                       "SELECT id FROM mailbox WHERE ra_id = ? AND (name = ? OR role = ?)", &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, ra) != 0 || pav_db_bind_text(stmt, 2, token) != 0 ||
        pav_db_bind_text(stmt, 3, token) != 0) {
        pav_db_read_end(read);
        return -1;
    }
    while ((rc = pav_db_step(stmt)) == SQLITE_ROW && *n < cap) {
        const char *id = (const char *)sqlite3_column_text(stmt, 0);

        if (id != NULL && copy_fit(ids[*n], 128, id) == 0) {
            (*n)++;
        }
    }
    pav_db_read_end(read);
    return 0;
}

static int rewrite_in_mailbox(json_t *node, const char *id) {
    const char *key;
    json_t *value;

    if (node == NULL || !json_is_object(node) || id == NULL) {
        return 0;
    }
    if (json_object_get(node, "inMailbox") != NULL) {
        if (json_object_set_new(node, "inMailbox", json_string(id)) != 0) {
            return -1;
        }
    }
    json_object_foreach(node, key, value) {
        if (strcmp(key, "conditions") == 0 && json_is_array(value)) {
            size_t i;

            for (i = 0; i < json_array_size(value); i++) {
                if (rewrite_in_mailbox(json_array_get(value, i), id) != 0) {
                    return -1;
                }
            }
        }
    }
    return 0;
}

static int filter_has_mailbox(json_t *node) {
    const char *key;
    json_t *value;

    if (node == NULL || !json_is_object(node)) {
        return 0;
    }
    if (json_object_get(node, "inMailbox") != NULL) {
        return 1;
    }
    json_object_foreach(node, key, value) {
        if (strcmp(key, "conditions") == 0 && json_is_array(value)) {
            size_t i;

            for (i = 0; i < json_array_size(value); i++) {
                if (filter_has_mailbox(json_array_get(value, i))) {
                    return 1;
                }
            }
        }
    }
    return 0;
}

static json_t *filter_for_mailbox(const json_t *base, const char *mailbox_id) {
    json_t *copy;
    json_t *box;
    json_t *conds;
    json_t *wrap;

    if (base == NULL || json_is_null(base)) {
        if (mailbox_id == NULL) {
            return json_null();
        }
        return json_pack("{s:s}", "inMailbox", mailbox_id);
    }
    copy = json_deep_copy(base);
    if (copy == NULL) {
        return NULL;
    }
    if (mailbox_id == NULL) {
        return copy;
    }
    if (filter_has_mailbox(copy)) {
        if (rewrite_in_mailbox(copy, mailbox_id) != 0) {
            json_decref(copy);
            return NULL;
        }
        return copy;
    }
    box = json_pack("{s:s}", "inMailbox", mailbox_id);
    conds = json_array();
    wrap = json_object();
    if (box == NULL || conds == NULL || wrap == NULL || json_array_append_new(conds, copy) != 0 ||
        json_array_append_new(conds, box) != 0 ||
        json_object_set_new(wrap, "operator", json_string("AND")) != 0 ||
        json_object_set_new(wrap, "conditions", conds) != 0) {
        json_decref(copy);
        json_decref(box);
        json_decref(conds);
        json_decref(wrap);
        return NULL;
    }
    return wrap;
}

static int email_known(const char *ra, const char *id) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    int rc;
    int found = 0;

    if (pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "search.email",
                       "SELECT 1 FROM email WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, ra) != 0 || pav_db_bind_text(stmt, 2, id) != 0) {
        pav_db_read_end(read);
        return -1;
    }
    rc = pav_db_step(stmt);
    found = rc == SQLITE_ROW;
    pav_db_read_end(read);
    return found ? 1 : (rc == SQLITE_DONE ? 0 : -1);
}

static int mailbox_exists(sqlite3 *db, const char *ra, const char *id) {
    sqlite3_stmt *stmt = NULL;
    int rc;

    if (pav_db_prepare(db, "search.mbox_one", "SELECT 1 FROM mailbox WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, ra) != 0 || pav_db_bind_text(stmt, 2, id) != 0) {
        return 0;
    }
    rc = pav_db_step(stmt);
    return rc == SQLITE_ROW;
}

typedef struct StoreOne {
    const char *ra;
    json_t *obj;
    int64_t rowid;
    int inserted;
} StoreOne;

static int store_one_job(void *ctx, sqlite3 *db) {
    StoreOne *job = ctx;
    json_t *obj = job->obj;
    const char *id = json_string_value(json_object_get(obj, "id"));
    sqlite3_stmt *stmt = NULL;
    int rc;
    int seen = 0;
    int flagged = 0;
    int answered = 0;
    int forwarded = 0;
    int draft = 0;
    int junk = 0;
    char *from_json;
    char *to_json;
    char *cc_json;
    char *keywords;
    char *from_text;
    char *to_text;
    const char *subject;
    int64_t received;
    json_t *boxes;
    void *it;

    job->rowid = 0;
    job->inserted = 0;
    if (id == NULL || id[0] == '\0') {
        return -1;
    }
    if (pav_db_prepare(db, "search.email_find", "SELECT rowid FROM email WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, job->ra) != 0 || pav_db_bind_text(stmt, 2, id) != 0) {
        return -1;
    }
    rc = pav_db_step(stmt);
    if (rc == SQLITE_ROW) {
        job->rowid = sqlite3_column_int64(stmt, 0);
        return 0;
    }
    if (rc != SQLITE_DONE) {
        return -1;
    }
    subject = json_string_value(json_object_get(obj, "subject"));
    from_json = dump_json(json_object_get(obj, "from"));
    to_json = dump_json(json_object_get(obj, "to"));
    cc_json = dump_json(json_object_get(obj, "cc"));
    keywords = dump_json(json_object_get(obj, "keywords"));
    from_text = pav_fts_addresses(json_object_get(obj, "from"), NULL);
    to_text = pav_fts_addresses(json_object_get(obj, "to"), json_object_get(obj, "cc"));
    received = utc_date_ms(json_string_value(json_object_get(obj, "receivedAt")));
    json_is_true(json_object_get(json_object_get(obj, "keywords"), "$seen")) ? (seen = 1) : 0;
    json_is_true(json_object_get(json_object_get(obj, "keywords"), "$flagged")) ? (flagged = 1) : 0;
    json_is_true(json_object_get(json_object_get(obj, "keywords"), "$answered")) ? (answered = 1) : 0;
    json_is_true(json_object_get(json_object_get(obj, "keywords"), "$forwarded")) ? (forwarded = 1) : 0;
    json_is_true(json_object_get(json_object_get(obj, "keywords"), "$draft")) ? (draft = 1) : 0;
    json_is_true(json_object_get(json_object_get(obj, "keywords"), "$junk")) ? (junk = 1) : 0;
    /* The writer already opened the transaction around this job. */
    if (sqlite3_prepare_v2(db,
                           "INSERT INTO email (ra_id, id, thread_id, blob_id, message_id, subject, from_json, "
                           "to_json, cc_json, received_at, size, preview, has_attachment, seen, flagged, "
                           "answered, forwarded, draft, junk, keywords, body_state) "
                           "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 'none')",
                           -1, &stmt, NULL) != SQLITE_OK) {
        goto fail;
    }
    pav_db_bind_text(stmt, 1, job->ra);
    pav_db_bind_text(stmt, 2, id);
    pav_db_bind_text(stmt, 3, json_string_value(json_object_get(obj, "threadId")));
    pav_db_bind_text(stmt, 4, json_string_value(json_object_get(obj, "blobId")));
    pav_db_bind_text(stmt, 5, json_string_value(json_array_get(json_object_get(obj, "messageId"), 0)));
    pav_db_bind_text(stmt, 6, subject != NULL ? subject : "");
    pav_db_bind_text(stmt, 7, from_json != NULL ? from_json : "[]");
    pav_db_bind_text(stmt, 8, to_json != NULL ? to_json : "[]");
    pav_db_bind_text(stmt, 9, cc_json != NULL ? cc_json : "[]");
    pav_db_bind_int64(stmt, 10, received);
    pav_db_bind_int64(stmt, 11, json_integer_value(json_object_get(obj, "size")));
    pav_db_bind_text(stmt, 12, json_string_value(json_object_get(obj, "preview")));
    pav_db_bind_int(stmt, 13, json_is_true(json_object_get(obj, "hasAttachment")) ? 1 : 0);
    pav_db_bind_int(stmt, 14, seen);
    pav_db_bind_int(stmt, 15, flagged);
    pav_db_bind_int(stmt, 16, answered);
    pav_db_bind_int(stmt, 17, forwarded);
    pav_db_bind_int(stmt, 18, draft);
    pav_db_bind_int(stmt, 19, junk);
    pav_db_bind_text(stmt, 20, keywords != NULL ? keywords : "{}");
    if (pav_db_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        stmt = NULL;
        goto fail;
    }
    sqlite3_finalize(stmt);
    stmt = NULL;
    job->rowid = sqlite3_last_insert_rowid(db);
    boxes = json_object_get(obj, "mailboxIds");
    for (it = json_object_iter(boxes); it != NULL; it = json_object_iter_next(boxes, it)) {
        const char *box = json_object_iter_key(it);

        if (!json_is_true(json_object_iter_value(it)) || box == NULL || !mailbox_exists(db, job->ra, box)) {
            continue;
        }
        if (sqlite3_prepare_v2(db,
                               "INSERT OR IGNORE INTO email_mailbox (email_rowid, ra_id, mailbox_id, received_at) "
                               "VALUES (?, ?, ?, ?)",
                               -1, &stmt, NULL) != SQLITE_OK) {
            goto fail;
        }
        pav_db_bind_int64(stmt, 1, job->rowid);
        pav_db_bind_text(stmt, 2, job->ra);
        pav_db_bind_text(stmt, 3, box);
        pav_db_bind_int64(stmt, 4, received);
        if (pav_db_step(stmt) != SQLITE_DONE) {
            sqlite3_finalize(stmt);
            stmt = NULL;
            goto fail;
        }
        sqlite3_finalize(stmt);
        stmt = NULL;
    }
    if (pav_fts_index_headers(db, job->rowid, subject != NULL ? subject : "", from_text != NULL ? from_text : "",
                              to_text != NULL ? to_text : "", 0) != 0) {
        goto fail;
    }
    job->inserted = 1;
    free(from_json);
    free(to_json);
    free(cc_json);
    free(keywords);
    free(from_text);
    free(to_text);
    return 0;

fail:
    if (stmt != NULL) {
        sqlite3_finalize(stmt);
    }
    free(from_json);
    free(to_json);
    free(cc_json);
    free(keywords);
    free(from_text);
    free(to_text);
    return -1;
}

static int store_email(const char *ra, json_t *obj, int64_t *rowid, int *inserted) {
    StoreOne job;

    memset(&job, 0, sizeof(job));
    job.ra = ra;
    job.obj = obj;
    if (pav_db_call(store_one_job, &job) != 0) {
        return -1;
    }
    *rowid = job.rowid;
    *inserted = job.inserted;
    return 0;
}

static int query_ids(const Auth *auth, const char *jmap_id, json_t *filter, int limit, char ids[][ID_MAX],
                     int *n) {
    json_t *calls = json_array();
    json_t *args = json_object();
    json_t *call;
    json_t *parsed = NULL;
    json_t *result;
    json_t *id_arr;
    char *request;
    char *body;
    size_t i;

    *n = 0;
    if (calls == NULL || args == NULL) {
        json_decref(calls);
        json_decref(args);
        return -1;
    }
    if (json_object_set_new(args, "accountId", json_string(jmap_id)) != 0 ||
        json_object_set_new(args, "limit", json_integer(limit)) != 0 ||
        json_object_set_new(args, "calculateTotal", json_false()) != 0) {
        json_decref(calls);
        json_decref(args);
        return -1;
    }
    if (filter != NULL && !json_is_null(filter) && json_object_set(args, "filter", filter) != 0) {
        json_decref(calls);
        json_decref(args);
        return -1;
    }
    call = json_pack("[s,O,s]", "Email/query", args, "q");
    json_decref(args);
    if (call == NULL || json_array_append_new(calls, call) != 0) {
        json_decref(call);
        json_decref(calls);
        return -1;
    }
    request = build_request(calls);
    if (request == NULL) {
        return -1;
    }
    body = jmap_exchange(auth, request);
    free(request);
    if (body == NULL) {
        return -1;
    }
    parsed = json_loads(body, 0, NULL);
    free(body);
    if (parsed == NULL) {
        return -1;
    }
    result = method_named(parsed, "Email/query");
    id_arr = result != NULL ? json_object_get(result, "ids") : NULL;
    if (!json_is_array(id_arr)) {
        json_decref(parsed);
        return -1;
    }
    for (i = 0; i < json_array_size(id_arr) && *n < limit; i++) {
        const char *id = json_string_value(json_array_get(id_arr, i));

        if (id != NULL && copy_fit(ids[*n], ID_MAX, id) == 0) {
            (*n)++;
        }
    }
    json_decref(parsed);
    return 0;
}

static json_t *header_properties(void) {
    static const char *const names[] = {"id",        "threadId", "mailboxIds", "keywords", "size",
                                        "receivedAt", "subject",  "from",      "to",       "cc",
                                        "preview",    "hasAttachment", "blobId", "messageId"};
    json_t *arr = json_array();
    size_t i;

    if (arr == NULL) {
        return NULL;
    }
    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (json_array_append_new(arr, json_string(names[i])) != 0) {
            json_decref(arr);
            return NULL;
        }
    }
    return arr;
}

static int fetch_headers(const Auth *auth, const char *jmap_id, const char *ra, char ids[][ID_MAX], int n,
                         Hit *hits, int *hit_n, int hit_cap) {
    int off = 0;

    while (off < n) {
        json_t *calls = json_array();
        json_t *args = json_object();
        json_t *id_arr = json_array();
        json_t *props = header_properties();
        json_t *call;
        json_t *parsed = NULL;
        json_t *result;
        json_t *list;
        char *request;
        char *body;
        int batch = n - off;
        int i;

        if (batch > GET_BATCH) {
            batch = GET_BATCH;
        }
        if (calls == NULL || args == NULL || id_arr == NULL || props == NULL) {
            json_decref(calls);
            json_decref(args);
            json_decref(id_arr);
            json_decref(props);
            return -1;
        }
        for (i = 0; i < batch; i++) {
            if (json_array_append_new(id_arr, json_string(ids[off + i])) != 0) {
                json_decref(calls);
                json_decref(args);
                json_decref(id_arr);
                json_decref(props);
                return -1;
            }
        }
        if (json_object_set_new(args, "accountId", json_string(jmap_id)) != 0 ||
            json_object_set_new(args, "ids", id_arr) != 0 ||
            json_object_set_new(args, "properties", props) != 0) {
            json_decref(calls);
            json_decref(args);
            json_decref(id_arr);
            json_decref(props);
            return -1;
        }
        call = json_pack("[s,O,s]", "Email/get", args, "g");
        json_decref(args);
        if (call == NULL || json_array_append_new(calls, call) != 0) {
            json_decref(call);
            json_decref(calls);
            return -1;
        }
        request = build_request(calls);
        if (request == NULL) {
            return -1;
        }
        body = jmap_exchange(auth, request);
        free(request);
        if (body == NULL) {
            return -1;
        }
        parsed = json_loads(body, 0, NULL);
        free(body);
        if (parsed == NULL) {
            return -1;
        }
        result = method_named(parsed, "Email/get");
        list = result != NULL ? json_object_get(result, "list") : NULL;
        if (json_is_array(list)) {
            size_t k;

            for (k = 0; k < json_array_size(list) && *hit_n < hit_cap; k++) {
                json_t *obj = json_array_get(list, k);
                const char *id = json_string_value(json_object_get(obj, "id"));
                int64_t rowid = 0;
                int inserted = 0;

                if (id == NULL || store_email(ra, obj, &rowid, &inserted) != 0) {
                    continue;
                }
                copy_fit(hits[*hit_n].ra_id, sizeof(hits[*hit_n].ra_id), ra);
                copy_fit(hits[*hit_n].email_id, sizeof(hits[*hit_n].email_id), id);
                hits[*hit_n].rowid = rowid;
                hits[*hit_n].fetched = inserted;
                (*hit_n)++;
            }
        }
        json_decref(parsed);
        off += batch;
    }
    return 0;
}

static int row_in_messages(json_t *messages, const char *ra, const char *id) {
    size_t i;

    for (i = 0; i < json_array_size(messages); i++) {
        json_t *row = json_array_get(messages, i);
        const char *got_id = json_string_value(json_object_get(row, "id"));
        const char *got_ra = json_string_value(json_object_get(row, "raId"));

        if (got_id != NULL && got_ra != NULL && strcmp(got_id, id) == 0 && strcmp(got_ra, ra) == 0) {
            return 1;
        }
    }
    return 0;
}

static int append_rowid(json_t *messages, int64_t rowid) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    size_t used = 0;
    int added;

    if (pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (sqlite3_prepare_v2(pav_db_read_handle(read),
                           "SELECT e.id, IFNULL(e.subject, ''), IFNULL(e.from_json, ''), IFNULL(e.to_json, ''), "
                           "IFNULL(e.preview, ''), IFNULL(e.received_at, 0), IFNULL(e.seen, 0), IFNULL(e.flagged, 0), "
                           "IFNULL(e.answered, 0), IFNULL(e.forwarded, 0), IFNULL(e.has_attachment, 0), "
                           "IFNULL(r.account_id, ''), IFNULL(e.ra_id, ''), IFNULL(e.keywords, ''), "
                           "IFNULL(e.thread_id, ''), IFNULL(e.size, 0) "
                           "FROM email e JOIN remote_account r ON r.id = e.ra_id "
                           "WHERE e.rowid = ? AND " PAV_SQL_NOT_DELETED,
                           -1, &stmt, NULL) != SQLITE_OK ||
        pav_db_bind_int64(stmt, 1, rowid) != 0) {
        sqlite3_finalize(stmt);
        pav_db_read_end(read);
        return -1;
    }
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        pav_db_read_end(read);
        return 0;
    }
    added = pav_list_append_row(messages, &used, (2u * 1024u * 1024u) - 128u, stmt);
    sqlite3_finalize(stmt);
    pav_db_read_end(read);
    return added < 0 ? -1 : 0;
}

static void mark_server_only(json_t *data, Hit *hits, int hit_n) {
    json_t *messages = json_object_get(data, "messages");
    size_t i;
    int h;

    if (!json_is_array(messages)) {
        return;
    }
    for (i = 0; i < json_array_size(messages); i++) {
        json_t *row = json_array_get(messages, i);
        const char *id = json_string_value(json_object_get(row, "id"));
        const char *ra = json_string_value(json_object_get(row, "raId"));
        int only = 0;

        for (h = 0; h < hit_n; h++) {
            if (hits[h].fetched && id != NULL && ra != NULL && strcmp(hits[h].email_id, id) == 0 &&
                strcmp(hits[h].ra_id, ra) == 0) {
                only = 1;
                break;
            }
        }
        json_object_set_new(row, "serverOnly", only ? json_true() : json_false());
    }
}

int pav_search_server_merge(const char *query, const PavQuery *parsed, const PavSearchIn *in, json_t **data,
                            PavError *err) {
    Remote remotes[REMOTE_MAX];
    Hit *hits = NULL;
    json_t *base_filter = NULL;
    json_t *local;
    json_t *messages;
    int remote_n = 0;
    int hit_n = 0;
    int64_t act;
    int i;
    int limit;
    char zone[64];
    char jerr[128];
    int64_t added = 0;
    const int hit_cap = 1000;

    (void)query;
    if (data == NULL || *data == NULL || parsed == NULL || in == NULL) {
        pav_error_set(err, "internal", "cannot search", 0);
        return -1;
    }
    local = *data;
    messages = json_object_get(local, "messages");
    limit = in->limit < 1 ? 100 : in->limit;
    if (limit > QUERY_PAGE * 10) {
        limit = QUERY_PAGE * 10;
    }
    memset(remotes, 0, sizeof(remotes));
    hits = calloc((size_t)hit_cap, sizeof(*hits));
    if (hits == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    if (pav_net_start() != 0) {
        free(hits);
        pav_error_set(err, "network", "cannot start the network", 1);
        return -1;
    }
    {
        PavConfigLoad *load = pav_core_load();
        const char *z = "America/Vancouver";

        if (load != NULL && load->profile != NULL && load->profile->timezone[0] != '\0') {
            z = load->profile->timezone;
        }
        snprintf(zone, sizeof(zone), "%s", z);
    }
    jerr[0] = '\0';
    if (pav_query_jmap(parsed, zone, &base_filter, jerr, sizeof(jerr)) != 0) {
        pav_net_stop();
        free(hits);
        pav_error_set(err, "bad_args", jerr[0] != '\0' ? jerr : "cannot search", 0);
        return -1;
    }
    if (load_remotes(in, remotes, &remote_n) != 0) {
        pav_net_stop();
        json_decref(base_filter);
        free(hits);
        pav_error_set(err, "internal", "cannot search", 0);
        return -1;
    }
    act = pav_activity_begin("search.server", NULL, "Server search", 1, 0);
    if (act <= 0) {
        pav_net_stop();
        free_remotes(remotes, remote_n);
        json_decref(base_filter);
        free(hits);
        pav_error_set(err, "internal", "cannot start server search", 0);
        return -1;
    }
    json_object_set_new(local, "serverPending", json_true());
    for (i = 0; i < remote_n; i++) {
        Auth auth;
        char boxes[8][128];
        int box_n = 0;
        int b;
        const char *mbox_token = pav_query_mailbox(parsed);

        if (pav_activity_cancelled(act)) {
            pav_activity_end(act, PAV_ACT_CANCELLED, NULL);
            pav_net_stop();
            free_remotes(remotes, remote_n);
            json_decref(base_filter);
            free(hits);
            json_object_set_new(local, "serverPending", json_false());
            return 0;
        }
        pav_activity_progress(act, i, remote_n, "accounts", remotes[i].account_id);
        if (fill_auth(&remotes[i], &auth) != 0) {
            continue;
        }
        if (mbox_token != NULL) {
            if (mailbox_ids_for(remotes[i].ra_id, mbox_token, boxes, 8, &box_n) != 0 || box_n == 0) {
                continue;
            }
        } else if (in->mailbox_node != NULL) {
            const char *cut = strrchr(in->mailbox_node, ':');

            if (cut == NULL || cut[1] == '\0' || copy_fit(boxes[0], 128, cut + 1) != 0) {
                continue;
            }
            box_n = 1;
        } else {
            box_n = 1;
            boxes[0][0] = '\0';
        }
        for (b = 0; b < box_n; b++) {
            json_t *filter = filter_for_mailbox(base_filter, boxes[b][0] != '\0' ? boxes[b] : NULL);
            char (*ids)[ID_MAX] = NULL;
            char (*missing)[ID_MAX] = NULL;
            int id_n = 0;
            int miss_n = 0;
            int k;

            if (filter == NULL) {
                continue;
            }
            ids = calloc((size_t)QUERY_PAGE, sizeof(*ids));
            missing = calloc((size_t)QUERY_PAGE, sizeof(*missing));
            if (ids == NULL || missing == NULL) {
                free(ids);
                free(missing);
                json_decref(filter);
                continue;
            }
            if (query_ids(&auth, remotes[i].jmap_id, filter, limit < QUERY_PAGE ? limit : QUERY_PAGE, ids, &id_n) !=
                0) {
                json_decref(filter);
                free(ids);
                free(missing);
                continue;
            }
            json_decref(filter);
            for (k = 0; k < id_n; k++) {
                int known = email_known(remotes[i].ra_id, ids[k]);

                if (known == 0 && miss_n < QUERY_PAGE) {
                    memcpy(missing[miss_n], ids[k], ID_MAX);
                    miss_n++;
                } else if (known == 1 && hit_n < hit_cap) {
                    /* Already local. Keep the id so a body-only server hit can
                       still be appended when local FTS missed it. */
                    int64_t rowid = 0;
                    PavDbRead *read = NULL;
                    sqlite3_stmt *stmt = NULL;

                    if (pav_db_read_begin(&read) == 0) {
                        if (pav_db_prepare(pav_db_read_handle(read), "search.rowid",
                                           "SELECT rowid FROM email WHERE ra_id = ? AND id = ?", &stmt) == 0 &&
                            pav_db_bind_text(stmt, 1, remotes[i].ra_id) == 0 &&
                            pav_db_bind_text(stmt, 2, ids[k]) == 0 && pav_db_step(stmt) == SQLITE_ROW) {
                            rowid = sqlite3_column_int64(stmt, 0);
                        }
                        pav_db_read_end(read);
                    }
                    if (rowid > 0) {
                        copy_fit(hits[hit_n].ra_id, sizeof(hits[hit_n].ra_id), remotes[i].ra_id);
                        copy_fit(hits[hit_n].email_id, sizeof(hits[hit_n].email_id), ids[k]);
                        hits[hit_n].rowid = rowid;
                        hits[hit_n].fetched = 0;
                        hit_n++;
                    }
                }
            }
            if (miss_n > 0) {
                (void)fetch_headers(&auth, remotes[i].jmap_id, remotes[i].ra_id, missing, miss_n, hits, &hit_n,
                                    hit_cap);
            }
            free(ids);
            free(missing);
        }
    }
    for (i = 0; i < hit_n; i++) {
        if (!row_in_messages(messages, hits[i].ra_id, hits[i].email_id)) {
            if (append_rowid(messages, hits[i].rowid) == 0) {
                added++;
            }
        }
        if (hits[i].fetched) {
            /* counted in mark_server_only */
        }
    }
    if (added > 0) {
        json_t *total = json_object_get(local, "total");
        int64_t n = json_is_integer(total) ? json_integer_value(total) : 0;

        json_object_set_new(local, "total", json_integer(n + added));
    }
    mark_server_only(local, hits, hit_n);
    json_object_set_new(local, "serverPending", json_false());
    pav_activity_progress(act, remote_n, remote_n, "accounts", NULL);
    pav_activity_end(act, PAV_ACT_DONE, NULL);
    pav_net_stop();
    free_remotes(remotes, remote_n);
    json_decref(base_filter);
    free(hits);
    if (added > 0) {
        pav_event_post("mail.messages_changed", "{\"accountId\":null}");
    }
    return 0;
}
