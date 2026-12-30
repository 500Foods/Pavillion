/* N-6c. One conversation, oldest first. Missing members are fetched. */

#define _POSIX_C_SOURCE 200809L

#include "dispatch.h"

#include "account.h"
#include "pav_config.h"
#include "pav_db.h"
#include "pav_fts.h"
#include "pav_jmap.h"
#include "pav_net.h"
#include "pav_search.h"
#include "pavillion.h"

#include <jansson.h>
#include <pthread.h>
#include <sqlite3.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ID_MAX 256
#define URL_MAX 2048
#define WIRE_MAX 640
#define MEMBER_MAX 500

typedef struct Auth {
    char url[URL_MAX];
    char account_id[64];
    char username[256];
    char auth[32];
    char ca[4096];
    char keyring[320];
} Auth;

typedef struct Wait {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int done;
} Wait;

typedef struct StoreOne {
    const char *ra;
    json_t *obj;
    int64_t rowid;
} StoreOne;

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

static const char *col_text(sqlite3_stmt *stmt, int col) {
    const char *text = (const char *)sqlite3_column_text(stmt, col);

    return text != NULL ? text : "";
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
    doy = (unsigned)((153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1);
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (int64_t)era * 146097 + (int64_t)doe - 719468;
}

static int64_t utc_date_ms(const char *text) {
    int year = 0;
    int month = 0;
    int day = 0;
    int hour = 0;
    int min = 0;
    int sec = 0;
    int64_t days;

    if (text == NULL || sscanf(text, "%d-%d-%dT%d:%d:%d", &year, &month, &day, &hour, &min, &sec) < 3) {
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

static void wait_done(PavReq *req, void *user) {
    Wait *wait = user;

    (void)req;
    pthread_mutex_lock(&wait->mu);
    wait->done = 1;
    pthread_cond_signal(&wait->cv);
    pthread_mutex_unlock(&wait->mu);
}

static char *jmap_exchange(const Auth *auth, const char *request) {
    PavReq req;
    Wait wait;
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
    req.on_done = wait_done;
    req.user = &wait;
    if (req.headers == NULL || pav_net_request(&req) != 0) {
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

static int mailbox_exists(sqlite3 *db, const char *ra, const char *id) {
    sqlite3_stmt *stmt = NULL;
    int rc;

    if (pav_db_prepare(db, "thread.mbox_one", "SELECT 1 FROM mailbox WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, ra) != 0 || pav_db_bind_text(stmt, 2, id) != 0) {
        return 0;
    }
    rc = pav_db_step(stmt);
    return rc == SQLITE_ROW;
}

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
    if (id == NULL || id[0] == '\0') {
        return -1;
    }
    if (pav_db_prepare(db, "thread.email_find", "SELECT rowid FROM email WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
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
            goto fail;
        }
        sqlite3_finalize(stmt);
        stmt = NULL;
    }
    if (pav_fts_index_headers(db, job->rowid, subject != NULL ? subject : "", from_text != NULL ? from_text : "",
                              to_text != NULL ? to_text : "", 0) != 0) {
        goto fail;
    }
    free(from_json);
    free(to_json);
    free(cc_json);
    free(keywords);
    free(from_text);
    free(to_text);
    return 0;

fail:
    sqlite3_finalize(stmt);
    free(from_json);
    free(to_json);
    free(cc_json);
    free(keywords);
    free(from_text);
    free(to_text);
    return -1;
}

static int store_thread_job(void *ctx, sqlite3 *db) {
    json_t *obj = ctx;
    const char *ra = json_string_value(json_object_get(obj, "ra"));
    const char *id = json_string_value(json_object_get(obj, "id"));
    const char *email_ids = json_string_value(json_object_get(obj, "emailIds"));
    sqlite3_stmt *stmt = NULL;

    if (ra == NULL || id == NULL || email_ids == NULL) {
        return -1;
    }
    if (sqlite3_prepare_v2(db,
                           "INSERT INTO thread (ra_id, id, email_ids) VALUES (?, ?, ?) "
                           "ON CONFLICT(ra_id, id) DO UPDATE SET email_ids = excluded.email_ids",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    pav_db_bind_text(stmt, 1, ra);
    pav_db_bind_text(stmt, 2, id);
    pav_db_bind_text(stmt, 3, email_ids);
    if (pav_db_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        return -1;
    }
    sqlite3_finalize(stmt);
    return 0;
}

static int fill_auth(const char *ra, char *jmap_id, size_t jmap_n, Auth *auth) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    PavJmapSession session;
    PavConfigLoad *load;
    json_t *accounts;
    char parse_err[256];
    char saved[URL_MAX];
    const char *account_id;
    const char *session_json;
    size_t i;

    memset(auth, 0, sizeof(*auth));
    if (pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "thread.remote",
                       "SELECT r.account_id, r.jmap_account_id, s.session_json FROM remote_account r "
                       "JOIN account_state s ON s.account_id = r.account_id WHERE r.id = ?",
                       &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, ra) != 0 || pav_db_step(stmt) != SQLITE_ROW) {
        pav_db_read_end(read);
        return -1;
    }
    account_id = col_text(stmt, 0);
    if (copy_fit(jmap_id, jmap_n, col_text(stmt, 1)) != 0 || copy_fit(auth->account_id, sizeof(auth->account_id),
                                                                      account_id) != 0) {
        pav_db_read_end(read);
        return -1;
    }
    session_json = col_text(stmt, 2);
    memset(&session, 0, sizeof(session));
    if (session_json[0] == '\0' ||
        pav_jmap_parse_session(session_json, strlen(session_json), &session, parse_err, sizeof(parse_err)) != 0 ||
        session.api_url[0] == '\0' || copy_fit(auth->url, sizeof(auth->url), session.api_url) != 0) {
        pav_jmap_session_free(&session);
        pav_db_read_end(read);
        return -1;
    }
    pav_jmap_session_free(&session);
    pav_db_read_end(read);
    if (pav_account_saved_api_url(auth->account_id, saved, sizeof(saved)) == 0) {
        (void)copy_fit(auth->url, sizeof(auth->url), saved);
    }
    load = pav_core_load();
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
        const char *auth_in;

        if (id == NULL || strcmp(id, auth->account_id) != 0) {
            continue;
        }
        auth_in = json_string_value(json_object_get(acct, "auth"));
        if (copy_fit(auth->username, sizeof(auth->username), json_string_value(json_object_get(acct, "username"))) !=
                0 ||
            copy_fit(auth->auth, sizeof(auth->auth), auth_in != NULL && auth_in[0] != '\0' ? auth_in : "basic") != 0 ||
            copy_fit(auth->ca, sizeof(auth->ca), pav_account_ca_path(acct)) != 0 ||
            (size_t)snprintf(auth->keyring, sizeof(auth->keyring), "%s/%s", load->profile->id, auth->account_id) >=
                sizeof(auth->keyring)) {
            return -1;
        }
        return 0;
    }
    return -1;
}

static int email_known(sqlite3 *db, const char *ra, const char *id) {
    sqlite3_stmt *stmt = NULL;
    int rc;

    if (pav_db_prepare(db, "thread.email_known", "SELECT 1 FROM email WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, ra) != 0 || pav_db_bind_text(stmt, 2, id) != 0) {
        return 0;
    }
    rc = pav_db_step(stmt);
    return rc == SQLITE_ROW;
}

static int keep_trash_junk(sqlite3 *db, const char *mailbox_id) {
    sqlite3_stmt *stmt = NULL;
    const char *role;

    if (mailbox_id == NULL || mailbox_id[0] == '\0') {
        return 0;
    }
    if (strcmp(mailbox_id, "sf:trash") == 0 || strcmp(mailbox_id, "sf:junk") == 0) {
        return 1;
    }
    if (strncmp(mailbox_id, "mbx:", 4) != 0) {
        return 0;
    }
    if (pav_db_prepare(db, "thread.mbox_role",
                       "SELECT IFNULL(role, '') FROM mailbox WHERE ('mbx:' || ra_id || ':' || id) = ?", &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, mailbox_id) != 0 || pav_db_step(stmt) != SQLITE_ROW) {
        return 0;
    }
    role = col_text(stmt, 0);
    return strcmp(role, "trash") == 0 || strcmp(role, "junk") == 0;
}

static int only_trash_junk(sqlite3 *db, int64_t rowid) {
    sqlite3_stmt *stmt = NULL;
    int rc;
    int saw = 0;

    if (pav_db_prepare(db, "thread.mbox_roles",
                       "SELECT IFNULL(m.role, '') FROM email_mailbox em "
                       "JOIN mailbox m ON m.ra_id = em.ra_id AND m.id = em.mailbox_id "
                       "WHERE em.email_rowid = ?",
                       &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, rowid) != 0) {
        return 0;
    }
    while ((rc = pav_db_step(stmt)) == SQLITE_ROW) {
        const char *role = col_text(stmt, 0);

        saw = 1;
        if (strcmp(role, "trash") != 0 && strcmp(role, "junk") != 0) {
            return 0;
        }
    }
    return saw;
}

static int fetch_missing(const char *ra, const char *thread_id, json_t *email_ids) {
    Auth auth;
    char jmap_id[ID_MAX];
    json_t *calls;
    json_t *args;
    json_t *ids;
    json_t *props;
    json_t *parsed;
    json_t *result;
    json_t *list;
    char *request;
    char *body;
    char *dumped;
    size_t i;
    int missing = 0;
    PavDbRead *read = NULL;
    sqlite3 *db;
    json_t *members = email_ids;
    json_t *owned = NULL;

    if (thread_id == NULL || thread_id[0] == '\0' || !json_is_array(email_ids)) {
        return 0;
    }
    if (pav_db_read_begin(&read) != 0) {
        return -1;
    }
    db = pav_db_read_handle(read);
    for (i = 0; i < json_array_size(email_ids); i++) {
        const char *id = json_string_value(json_array_get(email_ids, i));

        if (id != NULL && id[0] != '\0' && !email_known(db, ra, id)) {
            missing = 1;
            break;
        }
    }
    pav_db_read_end(read);
    if (!missing) {
        return 0;
    }
    if (fill_auth(ra, jmap_id, sizeof(jmap_id), &auth) != 0) {
        pav_log("mail", PAV_WARN, 0, "thread fetch skipped");
        return 0;
    }
    calls = json_array();
    args = json_object();
    ids = json_array();
    if (calls == NULL || args == NULL || ids == NULL || json_array_append_new(ids, json_string(thread_id)) != 0 ||
        json_object_set_new(args, "accountId", json_string(jmap_id)) != 0 ||
        json_object_set_new(args, "ids", ids) != 0 ||
        json_array_append_new(calls, json_pack("[s,O,s]", "Thread/get", args, "t")) != 0) {
        json_decref(calls);
        json_decref(args);
        json_decref(ids);
        return 0;
    }
    json_decref(args);
    request = build_request(calls);
    if (request == NULL) {
        return 0;
    }
    body = jmap_exchange(&auth, request);
    free(request);
    if (body == NULL) {
        pav_log("mail", PAV_WARN, 0, "thread fetch failed");
        return 0;
    }
    parsed = json_loads(body, 0, NULL);
    free(body);
    result = parsed != NULL ? method_named(parsed, "Thread/get") : NULL;
    list = result != NULL ? json_object_get(result, "list") : NULL;
    if (json_is_array(list) && json_array_size(list) > 0) {
        json_t *thread = json_array_get(list, 0);
        json_t *got = json_object_get(thread, "emailIds");

        if (json_is_array(got)) {
            owned = json_incref(got);
            members = owned;
            dumped = json_dumps(got, JSON_COMPACT);
            if (dumped != NULL) {
                json_t *row = json_pack("{s:s,s:s,s:s}", "ra", ra, "id", thread_id, "emailIds", dumped);

                free(dumped);
                if (row != NULL) {
                    (void)pav_db_call(store_thread_job, row);
                    json_decref(row);
                }
            }
        }
    }
    json_decref(parsed);
    calls = json_array();
    args = json_object();
    ids = json_array();
    props = json_array();
    if (calls == NULL || args == NULL || ids == NULL || props == NULL) {
        json_decref(calls);
        json_decref(args);
        json_decref(ids);
        json_decref(props);
        json_decref(owned);
        return 0;
    }
    {
        static const char *const names[] = {"id",           "threadId", "mailboxIds", "keywords", "size",
                                            "receivedAt",   "subject",  "from",       "to",       "cc",
                                            "preview",      "hasAttachment", "blobId", "messageId"};
        size_t n;

        for (n = 0; n < sizeof(names) / sizeof(names[0]); n++) {
            if (json_array_append_new(props, json_string(names[n])) != 0) {
                json_decref(calls);
                json_decref(args);
                json_decref(ids);
                json_decref(props);
                json_decref(owned);
                return 0;
            }
        }
    }
    if (pav_db_read_begin(&read) != 0) {
        json_decref(calls);
        json_decref(args);
        json_decref(ids);
        json_decref(props);
        json_decref(owned);
        return -1;
    }
    db = pav_db_read_handle(read);
    for (i = 0; i < json_array_size(members) && json_array_size(ids) < MEMBER_MAX; i++) {
        const char *id = json_string_value(json_array_get(members, i));

        if (id != NULL && id[0] != '\0' && !email_known(db, ra, id)) {
            (void)json_array_append_new(ids, json_string(id));
        }
    }
    pav_db_read_end(read);
    if (json_array_size(ids) == 0) {
        json_decref(calls);
        json_decref(args);
        json_decref(ids);
        json_decref(props);
        json_decref(owned);
        return 0;
    }
    if (json_object_set_new(args, "accountId", json_string(jmap_id)) != 0 ||
        json_object_set_new(args, "ids", ids) != 0 || json_object_set_new(args, "properties", props) != 0 ||
        json_array_append_new(calls, json_pack("[s,O,s]", "Email/get", args, "g")) != 0) {
        json_decref(calls);
        json_decref(args);
        json_decref(owned);
        return 0;
    }
    json_decref(args);
    request = build_request(calls);
    if (request == NULL) {
        json_decref(owned);
        return 0;
    }
    body = jmap_exchange(&auth, request);
    free(request);
    if (body == NULL) {
        pav_log("mail", PAV_WARN, 0, "thread headers failed");
        json_decref(owned);
        return 0;
    }
    parsed = json_loads(body, 0, NULL);
    free(body);
    result = parsed != NULL ? method_named(parsed, "Email/get") : NULL;
    list = result != NULL ? json_object_get(result, "list") : NULL;
    if (json_is_array(list)) {
        for (i = 0; i < json_array_size(list); i++) {
            json_t *obj = json_array_get(list, i);
            const char *id = json_string_value(json_object_get(obj, "id"));
            StoreOne job;
            json_t *get_args;
            json_t *detail = NULL;
            PavError get_err;
            char wire[WIRE_MAX];

            memset(&job, 0, sizeof(job));
            job.ra = ra;
            job.obj = obj;
            if (id == NULL || pav_db_call(store_one_job, &job) != 0) {
                continue;
            }
            if ((size_t)snprintf(wire, sizeof(wire), "msg:%s:%s", ra, id) >= sizeof(wire)) {
                continue;
            }
            get_args = json_pack("{s:s}", "id", wire);
            memset(&get_err, 0, sizeof(get_err));
            if (get_args != NULL) {
                (void)pav_cmd_message_get(get_args, &detail, &get_err);
                json_decref(get_args);
                json_decref(detail);
            }
        }
    }
    json_decref(parsed);
    json_decref(owned);
    return 0;
}

static int load_email_ids(sqlite3 *db, const char *ra, const char *thread_id, json_t **out) {
    sqlite3_stmt *stmt = NULL;
    const char *text;
    json_t *parsed;

    *out = json_array();
    if (*out == NULL) {
        return -1;
    }
    if (thread_id == NULL || thread_id[0] == '\0') {
        return 0;
    }
    if (pav_db_prepare(db, "thread.ids", "SELECT email_ids FROM thread WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, ra) != 0 || pav_db_bind_text(stmt, 2, thread_id) != 0) {
        return -1;
    }
    if (pav_db_step(stmt) != SQLITE_ROW) {
        return 0;
    }
    text = col_text(stmt, 0);
    parsed = text[0] != '\0' ? json_loads(text, 0, NULL) : NULL;
    if (json_is_array(parsed)) {
        json_decref(*out);
        *out = parsed;
        return 0;
    }
    json_decref(parsed);
    return 0;
}

int pav_cmd_thread_get(json_t *args, json_t **data, PavError *err) {
    const char *key;
    json_t *value;
    const char *id = NULL;
    const char *mailbox_id = NULL;
    PavDbRead *read = NULL;
    sqlite3 *db;
    sqlite3_stmt *stmt = NULL;
    char ra[ID_MAX];
    char thread_id[ID_MAX];
    json_t *email_ids = NULL;
    json_t *messages;
    json_t *root;
    int keep_tj;
    int rc;
    size_t used = 0;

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
        } else if (strcmp(key, "mailboxId") == 0) {
            if (!json_is_string(value)) {
                pav_error_set(err, "bad_args", "mailboxId must be a string", 0);
                return -1;
            }
            mailbox_id = json_string_value(value);
        } else {
            char buf[128];

            snprintf(buf, sizeof(buf), "unknown argument %s", key);
            pav_error_set(err, "bad_args", buf, 0);
            return -1;
        }
    }
    if (id == NULL || strncmp(id, "msg:", 4) != 0) {
        pav_error_set(err, "bad_args", "id is required", 0);
        return -1;
    }
    if (pav_db_read_begin(&read) != 0) {
        pav_error_set(err, "internal", "cannot read thread", 0);
        return -1;
    }
    db = pav_db_read_handle(read);
    if (sqlite3_prepare_v2(db, "SELECT ra_id, IFNULL(thread_id, '') FROM email WHERE ('msg:' || ra_id || ':' || id) = ?",
                           -1, &stmt, NULL) != SQLITE_OK ||
        pav_db_bind_text(stmt, 1, id) != 0) {
        sqlite3_finalize(stmt);
        pav_db_read_end(read);
        pav_error_set(err, "internal", "cannot read thread", 0);
        return -1;
    }
    rc = sqlite3_step(stmt);
    if (rc != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        pav_db_read_end(read);
        pav_error_set(err, rc == SQLITE_DONE ? "not_found" : "internal",
                      rc == SQLITE_DONE ? "unknown message" : "cannot read thread", 0);
        return -1;
    }
    if (copy_fit(ra, sizeof(ra), col_text(stmt, 0)) != 0 || copy_fit(thread_id, sizeof(thread_id), col_text(stmt, 1)) != 0) {
        sqlite3_finalize(stmt);
        pav_db_read_end(read);
        pav_error_set(err, "internal", "cannot read thread", 0);
        return -1;
    }
    sqlite3_finalize(stmt);
    stmt = NULL;
    if (load_email_ids(db, ra, thread_id, &email_ids) != 0) {
        pav_db_read_end(read);
        pav_error_set(err, "internal", "cannot read thread", 0);
        return -1;
    }
    pav_db_read_end(read);
    (void)fetch_missing(ra, thread_id, email_ids);
    json_decref(email_ids);
    email_ids = NULL;
    if (pav_db_read_begin(&read) != 0) {
        pav_error_set(err, "internal", "cannot read thread", 0);
        return -1;
    }
    db = pav_db_read_handle(read);
    keep_tj = keep_trash_junk(db, mailbox_id);
    messages = json_array();
    root = json_object();
    if (messages == NULL || root == NULL) {
        json_decref(messages);
        json_decref(root);
        pav_db_read_end(read);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    if (thread_id[0] == '\0') {
        rc = sqlite3_prepare_v2(db,
                                "SELECT e.id, IFNULL(e.subject, ''), IFNULL(e.from_json, ''), IFNULL(e.to_json, ''), "
                                "IFNULL(e.preview, ''), IFNULL(e.received_at, 0), IFNULL(e.seen, 0), IFNULL(e.flagged, 0), "
                                "IFNULL(e.answered, 0), IFNULL(e.forwarded, 0), IFNULL(e.has_attachment, 0), "
                                "IFNULL(r.account_id, ''), IFNULL(e.ra_id, ''), IFNULL(e.keywords, ''), "
                                "IFNULL(e.thread_id, ''), IFNULL(e.size, 0), e.rowid FROM email e "
                                "JOIN remote_account r ON r.id = e.ra_id "
                                "WHERE ('msg:' || e.ra_id || ':' || e.id) = ? AND " PAV_SQL_NOT_DELETED,
                                -1, &stmt, NULL);
        if (rc != SQLITE_OK || pav_db_bind_text(stmt, 1, id) != 0) {
            sqlite3_finalize(stmt);
            json_decref(messages);
            json_decref(root);
            pav_db_read_end(read);
            pav_error_set(err, "internal", "cannot read thread", 0);
            return -1;
        }
    } else {
        rc = sqlite3_prepare_v2(db,
                                "SELECT e.id, IFNULL(e.subject, ''), IFNULL(e.from_json, ''), IFNULL(e.to_json, ''), "
                                "IFNULL(e.preview, ''), IFNULL(e.received_at, 0), IFNULL(e.seen, 0), IFNULL(e.flagged, 0), "
                                "IFNULL(e.answered, 0), IFNULL(e.forwarded, 0), IFNULL(e.has_attachment, 0), "
                                "IFNULL(r.account_id, ''), IFNULL(e.ra_id, ''), IFNULL(e.keywords, ''), "
                                "IFNULL(e.thread_id, ''), IFNULL(e.size, 0), e.rowid FROM email e "
                                "JOIN remote_account r ON r.id = e.ra_id "
                                "WHERE e.ra_id = ? AND e.thread_id = ? AND " PAV_SQL_NOT_DELETED " "
                                "ORDER BY e.received_at ASC, e.rowid ASC",
                                -1, &stmt, NULL);
        if (rc != SQLITE_OK || pav_db_bind_text(stmt, 1, ra) != 0 || pav_db_bind_text(stmt, 2, thread_id) != 0) {
            sqlite3_finalize(stmt);
            json_decref(messages);
            json_decref(root);
            pav_db_read_end(read);
            pav_error_set(err, "internal", "cannot read thread", 0);
            return -1;
        }
    }
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        int64_t rowid = sqlite3_column_int64(stmt, 16);
        int added;

        if (!keep_tj && only_trash_junk(db, rowid)) {
            continue;
        }
        added = pav_list_append_row(messages, &used, (2u * 1024u * 1024u) - 128u, stmt);
        if (added < 0) {
            sqlite3_finalize(stmt);
            json_decref(messages);
            json_decref(root);
            pav_db_read_end(read);
            pav_error_set(err, "internal", "cannot read thread", 0);
            return -1;
        }
        if (added == 0) {
            break;
        }
    }
    sqlite3_finalize(stmt);
    pav_db_read_end(read);
    if (json_object_set_new(root, "threadId", json_string(thread_id)) != 0 ||
        json_object_set_new(root, "messages", messages) != 0) {
        json_decref(messages);
        json_decref(root);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    *data = root;
    return 0;
}
