/* N-1 and N-4. Fetch one message body, cache the render text, sanitize HTML
   into a file, and answer message.get. The reply carries htmlUrl, not HTML
   bytes. A body store downloads the raw message, GMime parses it, and every
   leaf is written to the profile-wide SHA-256 store. store_version 1 is that
   parse. Opening, saving, and a preview of bytes that have no Content-ID
   stay N-7. */

#define _POSIX_C_SOURCE 200809L

#include "pav_body.h"

#include "account.h"
#include "dispatch.h"
#include "pav_activity.h"
#include "pav_blob.h"
#include "pav_db.h"
#include "pav_fts.h"
#include "pav_icon.h"
#include "pav_jmap.h"
#include "pav_mime.h"
#include "pav_net.h"
#include "pav_sanitize.h"
#include "pav_text_stats.h"
#include "pav_platform.h"
#include "pav_sync.h"
#include "pav_work.h"
#include "pavillion.h"

#include <jansson.h>
#include <sqlite3.h>

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define BODY_CAP 1024
#define SLOT_MAX 32
#define BODY_PROGRESS_MS 5000

static char *read_file_all(const char *path, size_t *out_n);
#define BODY_WAVE_MAX 8
#define FLIGHT_MAX 8
#define RECENT_MS (30LL * 24LL * 3600LL * 1000LL)
#define MAIL_URN "urn:ietf:params:jmap:mail"
#define CORE_URN "urn:ietf:params:jmap:core"

typedef struct BodyJob BodyJob;

struct BodyJob {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int wait;
    int done;
    int cancelled;
    int status;
    int auth_rc;
    int body_capped;
    int stage;
    int upgrade;
    int64_t activity;
    int64_t rowid;
    char account_id[64];
    char ra[256];
    char email_id[256];
    char jmap_id[128];
    char blob_id[256];
    char activity_kind[32];
    char api_url[2048];
    char download_url[2048];
    char username[256];
    char auth[32];
    char ca_file[1024];
    char keyring_user[192];
    char final_path[4096];
    char tmp_path[4096];
    char *request;
    char *copied;
    size_t copied_len;
    PavReq req;
};

static pthread_mutex_t g_slot_mu = PTHREAD_MUTEX_INITIALIZER;
static struct {
    char id[64];
    int users;
    int inflight;
    int used;
} g_slots[SLOT_MAX];

static pthread_mutex_t g_flight_mu = PTHREAD_MUTEX_INITIALIZER;
static struct {
    int64_t activity;
    PavReq *req;
} g_flights[FLIGHT_MAX];
/* The interactive message.get the worker is inside. Prefetch is not recorded. */
static PavReq *g_open_req;
static int g_open_stop;

/* The viewing pav-html serves. Trusted reads body-trusted:<rowid>. */
static pthread_mutex_t g_view_mu = PTHREAD_MUTEX_INITIALIZER;
static int64_t g_view_rowid;
static int g_view_trusted;
static int g_view_allow;

/* Held print document for pav-html://print/1. */
static pthread_mutex_t g_print_mu = PTHREAD_MUTEX_INITIALIZER;
static char *g_print_html;
static size_t g_print_n;

/* Stamped fragment for the open viewing. The nonce wrap is rebuilt each serve. */
static pthread_mutex_t g_serve_mu = PTHREAD_MUTEX_INITIALIZER;
static int64_t g_serve_rowid;
static int g_serve_trusted;
static int g_serve_slot;
static char g_serve_pane[65];
static char *g_serve_html;
static size_t g_serve_n;

#define PAV_BODY_GET_TIMEOUT_MS 10000
#define PAV_BODY_STORE_VERSION 1
#define UPGRADE_MAX 32

static int sanitize_stored(int64_t rowid, const char *ra, const char *html_path);
static void serve_cache_drop(void);
static void view_set(int64_t rowid, int trusted, int allow_remote);

static char *dup_text(const char *text) {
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

static char *dup_cap(const char *text, size_t max) {
    size_t n;
    char *out;

    if (text == NULL) {
        text = "";
    }
    n = strlen(text);
    if (n > max) {
        n = max;
        while (n > 0 && ((unsigned char)text[n] & 0xC0) == 0x80) {
            n--;
        }
    }
    out = malloc(n + 1);
    if (out == NULL) {
        return NULL;
    }
    memcpy(out, text, n);
    out[n] = '\0';
    return out;
}

static int copy_fit(char *dst, size_t n, const char *src) {
    size_t len;

    if (dst == NULL || n == 0) {
        return -1;
    }
    if (src == NULL) {
        src = "";
    }
    len = strlen(src);
    if (len >= n) {
        dst[0] = '\0';
        return -1;
    }
    memcpy(dst, src, len + 1);
    return 0;
}

static const char *profile_account_mode(const char *account_id) {
    PavConfigLoad *load = pav_core_load();
    json_t *accounts;
    size_t i;

    if (load == NULL || load->profile == NULL || load->profile->doc == NULL) {
        return "recent";
    }
    accounts = json_object_get((json_t *)load->profile->doc, "accounts");
    if (!json_is_array(accounts)) {
        return "recent";
    }
    for (i = 0; i < json_array_size(accounts); i++) {
        json_t *acct = json_array_get(accounts, i);
        const char *id = json_string_value(json_object_get(acct, "id"));
        const char *mode;

        if (id == NULL || strcmp(id, account_id) != 0) {
            continue;
        }
        mode = json_string_value(json_object_get(acct, "fetchBodies"));
        if (mode == NULL || mode[0] == '\0') {
            return "recent";
        }
        if (strcmp(mode, "none") == 0 || strcmp(mode, "all") == 0 || strcmp(mode, "recent") == 0) {
            return mode;
        }
        return "recent";
    }
    return "recent";
}

static int profile_account_copy(const char *account_id, char *user, size_t user_n, char *auth, size_t auth_n,
                                char *ca, size_t ca_n, char *keyring, size_t key_n) {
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
        if (copy_fit(user, user_n, json_string_value(json_object_get(acct, "username"))) != 0) {
            return -1;
        }
        auth_in = json_string_value(json_object_get(acct, "auth"));
        if (copy_fit(auth, auth_n, auth_in != NULL && auth_in[0] != '\0' ? auth_in : "basic") != 0) {
            return -1;
        }
        if (copy_fit(ca, ca_n, pav_account_ca_path(acct)) != 0) {
            return -1;
        }
        if ((size_t)snprintf(keyring, key_n, "%s/%s", load->profile->id, account_id) >= key_n) {
            return -1;
        }
        return 0;
    }
    return -1;
}

static int slot_index(const char *account_id, int create) {
    int i;
    int free_i = -1;

    for (i = 0; i < SLOT_MAX; i++) {
        if (g_slots[i].used && strcmp(g_slots[i].id, account_id) == 0) {
            return i;
        }
        if (!g_slots[i].used && free_i < 0) {
            free_i = i;
        }
    }
    if (!create || free_i < 0) {
        return -1;
    }
    memset(&g_slots[free_i], 0, sizeof(g_slots[free_i]));
    if (copy_fit(g_slots[free_i].id, sizeof(g_slots[free_i].id), account_id) != 0) {
        return -1;
    }
    g_slots[free_i].used = 1;
    return free_i;
}

static void post_body_kick(const char *account_id, int settled);

static void slot_user(const char *account_id, int delta) {
    int i;
    int resume = 0;

    pthread_mutex_lock(&g_slot_mu);
    i = slot_index(account_id, delta > 0);
    if (i >= 0) {
        g_slots[i].users += delta;
        if (g_slots[i].users < 0) {
            g_slots[i].users = 0;
        }
        if (delta < 0 && g_slots[i].users == 0) {
            resume = 1;
        }
        if (g_slots[i].users == 0 && g_slots[i].inflight == 0) {
            g_slots[i].used = 0;
        }
    }
    pthread_mutex_unlock(&g_slot_mu);
    if (resume && account_id != NULL) {
        post_body_kick(account_id, 0);
    }
}

static int slot_users(const char *account_id) {
    int i;
    int n = 0;

    pthread_mutex_lock(&g_slot_mu);
    i = slot_index(account_id, 0);
    if (i >= 0) {
        n = g_slots[i].users;
    }
    pthread_mutex_unlock(&g_slot_mu);
    return n;
}

static int slot_begin_prefetch(const char *account_id, int cap) {
    int i;
    int ok = 0;

    if (cap < 1) {
        cap = 1;
    }
    pthread_mutex_lock(&g_slot_mu);
    i = slot_index(account_id, 1);
    if (i >= 0 && g_slots[i].users == 0 && g_slots[i].inflight < cap) {
        g_slots[i].inflight++;
        ok = 1;
    }
    pthread_mutex_unlock(&g_slot_mu);
    return ok;
}

static void slot_end_prefetch(const char *account_id) {
    int i;

    pthread_mutex_lock(&g_slot_mu);
    i = slot_index(account_id, 0);
    if (i >= 0 && g_slots[i].inflight > 0) {
        g_slots[i].inflight--;
        if (g_slots[i].users == 0 && g_slots[i].inflight == 0) {
            g_slots[i].used = 0;
        }
    }
    pthread_mutex_unlock(&g_slot_mu);
}

static void flight_add(int64_t activity, PavReq *req) {
    int i;

    if (activity <= 0 || req == NULL) {
        return;
    }
    pthread_mutex_lock(&g_flight_mu);
    for (i = 0; i < FLIGHT_MAX; i++) {
        if (g_flights[i].req == NULL) {
            g_flights[i].activity = activity;
            g_flights[i].req = req;
            break;
        }
    }
    pthread_mutex_unlock(&g_flight_mu);
}

static void flight_del(int64_t activity) {
    int i;

    pthread_mutex_lock(&g_flight_mu);
    for (i = 0; i < FLIGHT_MAX; i++) {
        if (g_flights[i].activity == activity) {
            g_flights[i].req = NULL;
            g_flights[i].activity = 0;
        }
    }
    pthread_mutex_unlock(&g_flight_mu);
}

void pav_body_cancel(int64_t activity_id) {
    int i;
    PavReq *req = NULL;

    pthread_mutex_lock(&g_flight_mu);
    for (i = 0; i < FLIGHT_MAX; i++) {
        if (g_flights[i].activity == activity_id && g_flights[i].req != NULL) {
            req = g_flights[i].req;
            req->cancelled = 1;
            break;
        }
    }
    pthread_mutex_unlock(&g_flight_mu);
    if (req != NULL) {
        pav_net_wakeup();
    }
}

void pav_body_cancel_all(void) {
    int i;

    pthread_mutex_lock(&g_flight_mu);
    g_open_stop = 1;
    if (g_open_req != NULL) {
        g_open_req->cancelled = 1;
    }
    for (i = 0; i < FLIGHT_MAX; i++) {
        if (g_flights[i].req != NULL) {
            g_flights[i].req->cancelled = 1;
        }
    }
    pthread_mutex_unlock(&g_flight_mu);
    pav_net_wakeup();
    pav_remote_view_cancel();
}

static void open_begin(BodyJob *job) {
    pthread_mutex_lock(&g_flight_mu);
    g_open_stop = 0;
    g_open_req = &job->req;
    pthread_mutex_unlock(&g_flight_mu);
}

static void open_end(BodyJob *job) {
    pthread_mutex_lock(&g_flight_mu);
    if (g_open_req == &job->req) {
        g_open_req = NULL;
        g_open_stop = 0;
    }
    pthread_mutex_unlock(&g_flight_mu);
}

/* A click that arrived between the two stages of this open. */
static void open_apply_stop(BodyJob *job) {
    int stop;

    if (job->wait != 1) {
        return;
    }
    pthread_mutex_lock(&g_flight_mu);
    stop = g_open_stop;
    pthread_mutex_unlock(&g_flight_mu);
    if (stop) {
        job->req.cancelled = 1;
        job->cancelled = 1;
    }
}

char *pav_body_email_get_request(const char *jmap_account, const char *email_id) {
    json_t *root;
    json_t *using;
    json_t *calls;
    json_t *call;
    json_t *args;
    json_t *props;
    json_t *ids;
    char *text;
    static const char *names[] = {
        "id", "blobId", "textBody", "htmlBody", "bodyStructure", "bodyValues", "attachments", "hasAttachment",
        "header:List-Id:asText", "header:Authentication-Results:asText"};
    size_t i;

    if (jmap_account == NULL || jmap_account[0] == '\0' || email_id == NULL || email_id[0] == '\0') {
        return NULL;
    }
    root = json_object();
    using = json_array();
    calls = json_array();
    call = json_array();
    args = json_object();
    props = json_array();
    ids = json_array();
    if (root == NULL || using == NULL || calls == NULL || call == NULL || args == NULL || props == NULL ||
        ids == NULL) {
        json_decref(root);
        json_decref(using);
        json_decref(calls);
        json_decref(call);
        json_decref(args);
        json_decref(props);
        json_decref(ids);
        return NULL;
    }
    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (json_array_append_new(props, json_string(names[i])) != 0) {
            json_decref(root);
            json_decref(using);
            json_decref(calls);
            json_decref(call);
            json_decref(args);
            json_decref(props);
            json_decref(ids);
            return NULL;
        }
    }
    if (json_array_append_new(using, json_string(CORE_URN)) != 0 ||
        json_array_append_new(using, json_string(MAIL_URN)) != 0 ||
        json_array_append_new(ids, json_string(email_id)) != 0 ||
        json_object_set_new(args, "accountId", json_string(jmap_account)) != 0) {
        goto fail;
    }
    if (json_object_set_new(args, "ids", ids) != 0) {
        ids = NULL;
        goto fail;
    }
    ids = NULL;
    if (json_object_set_new(args, "properties", props) != 0) {
        props = NULL;
        goto fail;
    }
    props = NULL;
    if (json_object_set_new(args, "fetchTextBodyValues", json_true()) != 0 ||
        json_object_set_new(args, "fetchHTMLBodyValues", json_true()) != 0 ||
        json_object_set_new(args, "maxBodyValueBytes", json_integer(PAV_MIME_BODY_MAX)) != 0 ||
        json_array_append_new(call, json_string("Email/get")) != 0) {
        goto fail;
    }
    if (json_array_append_new(call, args) != 0) {
        args = NULL;
        goto fail;
    }
    args = NULL;
    if (json_array_append_new(call, json_string("b1")) != 0) {
        goto fail;
    }
    if (json_array_append_new(calls, call) != 0) {
        call = NULL;
        goto fail;
    }
    call = NULL;
    if (json_object_set_new(root, "using", using) != 0) {
        using = NULL;
        goto fail;
    }
    using = NULL;
    if (json_object_set_new(root, "methodCalls", calls) != 0) {
        calls = NULL;
        goto fail;
    }
    text = json_dumps(root, JSON_COMPACT);
    json_decref(root);
    return text;

fail:
    json_decref(ids);
    json_decref(props);
    json_decref(args);
    json_decref(call);
    json_decref(calls);
    json_decref(using);
    json_decref(root);
    return NULL;
}

static int pct_append(char *out, size_t len, size_t *used, const char *text) {
    static const char *hex = "0123456789ABCDEF";
    size_t o = *used;

    if (text == NULL) {
        text = "";
    }
    for (; *text != '\0'; text++) {
        unsigned char c = (unsigned char)*text;
        int safe = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ||
                   c == '_' || c == '.' || c == '~';

        if (safe) {
            if (o + 1 >= len) {
                return -1;
            }
            out[o++] = (char)c;
        } else {
            if (o + 3 >= len) {
                return -1;
            }
            out[o++] = '%';
            out[o++] = hex[c >> 4];
            out[o++] = hex[c & 15];
        }
    }
    out[o] = '\0';
    *used = o;
    return 0;
}

static int append_raw(char *out, size_t len, size_t *used, const char *text, size_t n) {
    if (*used + n >= len) {
        return -1;
    }
    memcpy(out + *used, text, n);
    *used += n;
    out[*used] = '\0';
    return 0;
}

static int build_download(char *out, size_t len, const char *templ, const char *account, const char *blob) {
    size_t i = 0;
    size_t o = 0;
    int saw = 0;

    if (templ == NULL || templ[0] == '\0' || account == NULL || blob == NULL || blob[0] == '\0') {
        return -1;
    }
    while (templ[i] != '\0') {
        const char *key = NULL;
        const char *value = NULL;
        size_t key_n = 0;

        if (templ[i] == '{') {
            if (strncmp(templ + i, "{accountId}", 11) == 0) {
                key = "{accountId}";
                key_n = 11;
                value = account;
            } else if (strncmp(templ + i, "{blobId}", 8) == 0) {
                key = "{blobId}";
                key_n = 8;
                value = blob;
            } else if (strncmp(templ + i, "{name}", 6) == 0) {
                key = "{name}";
                key_n = 6;
                value = "message.eml";
            } else if (strncmp(templ + i, "{type}", 6) == 0) {
                key = "{type}";
                key_n = 6;
                value = "message/rfc822";
            }
        }
        if (key != NULL) {
            saw = 1;
            if (pct_append(out, len, &o, value) != 0) {
                return -1;
            }
            i += key_n;
            continue;
        }
        if (append_raw(out, len, &o, templ + i, 1) != 0) {
            return -1;
        }
        i++;
    }
    if (!saw) {
        if (append_raw(out, len, &o, "/", 1) != 0 || pct_append(out, len, &o, account) != 0 ||
            append_raw(out, len, &o, "/", 1) != 0 || pct_append(out, len, &o, blob) != 0 ||
            append_raw(out, len, &o, "/message.eml?accept=", 20) != 0 ||
            pct_append(out, len, &o, "message/rfc822") != 0) {
            return -1;
        }
    }
    return out[0] != '\0' ? 0 : -1;
}

typedef struct StoreCtx {
    int64_t rowid;
    const char *ra;
    const char *list_id;
    const char *auth;
    const char *text_path;
    const char *html_path;
    const PavMimeDoc *doc;
    char **blob_ids;
    int headers_only;
    int store_version;
    int64_t now_ms;
    const char *state;
    const char *old_body;
    const char *index_body;
    int word_count;
    int reading_grade;
    int grade_null;
} StoreCtx;

static int store_job(void *ctx, sqlite3 *db) {
    StoreCtx *s = ctx;
    sqlite3_stmt *stmt = NULL;
    int i;

    if (s->headers_only) {
        if (pav_db_prepare(db, "body.headers", "UPDATE email SET list_id = ?, auth_summary = ? WHERE rowid = ?",
                           &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, s->list_id) != 0 || pav_db_bind_text(stmt, 2, s->auth) != 0 ||
            pav_db_bind_int64(stmt, 3, s->rowid) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
            return -1;
        }
        return 0;
    }
    if (pav_db_prepare(db, "body.email",
                       "UPDATE email SET list_id = ?, auth_summary = ?, body_state = 'fetched' WHERE rowid = ?",
                       &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, s->list_id) != 0 || pav_db_bind_text(stmt, 2, s->auth) != 0 ||
        pav_db_bind_int64(stmt, 3, s->rowid) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
        return -1;
    }
    stmt = NULL;
    if (pav_db_prepare(db, "body.cache",
                       "INSERT INTO body_cache (email_rowid, text_plain_path, html_raw_path, html_sanitized_path, "
                       "has_remote, sanitizer_version, fetched_at, store_version, word_count, reading_grade) "
                       "VALUES (?, ?, ?, NULL, 0, 0, ?, ?, ?, ?) "
                       "ON CONFLICT(email_rowid) DO UPDATE SET text_plain_path = excluded.text_plain_path, "
                       "html_raw_path = excluded.html_raw_path, html_sanitized_path = NULL, has_remote = 0, "
                       "sanitizer_version = 0, fetched_at = excluded.fetched_at, store_version = excluded.store_version, "
                       "word_count = excluded.word_count, reading_grade = excluded.reading_grade",
                       &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, s->rowid) != 0 || pav_db_bind_text(stmt, 2, s->text_path) != 0 ||
        pav_db_bind_text(stmt, 3, s->html_path) != 0 || pav_db_bind_int64(stmt, 4, s->now_ms) != 0 ||
        pav_db_bind_int(stmt, 5, s->store_version) != 0 || pav_db_bind_int(stmt, 6, s->word_count) != 0 ||
        (s->grade_null ? pav_db_bind_null(stmt, 7) : pav_db_bind_int(stmt, 7, s->reading_grade)) != 0 ||
        pav_db_step(stmt) != SQLITE_DONE) {
        return -1;
    }
    stmt = NULL;
    /* The extract was written before this job. old_body is the text the
       index held before that overwrite. */
    if (s->index_body == NULL ||
        pav_fts_set_body(db, s->rowid, s->old_body != NULL ? s->old_body : "", s->index_body) != 0) {
        return -1;
    }
    if (pav_db_prepare(db, "body.attach.clear", "DELETE FROM attachment WHERE email_rowid = ?", &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, s->rowid) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
        return -1;
    }
    if (s->doc == NULL) {
        return 0;
    }
    for (i = 0; i < s->doc->part_n; i++) {
        const PavMimePart *part = &s->doc->parts[i];

        stmt = NULL;
        if (pav_db_prepare(db, "body.attach.insert",
                           "INSERT INTO attachment (email_rowid, part_id, blob_id, name, mime, size, cid, "
                           "disposition, local_path) VALUES (?, ?, ?, ?, ?, ?, ?, ?, NULL)",
                           &stmt) != 0 ||
            pav_db_bind_int64(stmt, 1, s->rowid) != 0 || pav_db_bind_text(stmt, 2, part->part_id) != 0 ||
            pav_db_bind_text(stmt, 3, s->blob_ids != NULL ? s->blob_ids[i] : NULL) != 0 ||
            pav_db_bind_text(stmt, 4, part->name) != 0 || pav_db_bind_text(stmt, 5, part->mime) != 0 ||
            pav_db_bind_int64(stmt, 6, part->size) != 0 || pav_db_bind_text(stmt, 7, part->cid) != 0 ||
            pav_db_bind_text(stmt, 8, part->disposition) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
            return -1;
        }
    }
    (void)s->state;
    return 0;
}

static int write_body_file(const char *ra, int64_t rowid, const char *kind, const char *text, char *path,
                           size_t path_n) {
    char id[64];
    int n;

    n = snprintf(id, sizeof(id), "body-%s:%lld", kind, (long long)rowid);
    if (n < 0 || (size_t)n >= sizeof(id)) {
        return -1;
    }
    if (text == NULL || text[0] == '\0') {
        (void)pav_blob_remove(ra, id);
        if (path != NULL && path_n > 0) {
            path[0] = '\0';
        }
        return 0;
    }
    if (pav_blob_write(ra, id, text, strlen(text)) != 0) {
        return -1;
    }
    if (path != NULL && pav_blob_path(ra, id, path, path_n) != 0) {
        return -1;
    }
    return 0;
}

static int index_visible(const char *text) {
    if (text == NULL) {
        return 0;
    }
    while (*text != '\0') {
        unsigned char c = (unsigned char)*text;

        text++;
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r') {
            return 1;
        }
    }
    return 0;
}

static void stats_from_text(const char *text, int *words, int *grade, int *grade_null) {
    int g = -1;

    *words = 0;
    *grade = 0;
    *grade_null = 1;
    if (text == NULL || pav_text_stats(text, words, &g) != 0) {
        *words = 0;
        return;
    }
    if (g >= 1) {
        *grade = g;
        *grade_null = 0;
    }
}

static const char *stats_source(const char *plain, const char *index_body) {
    if (index_visible(plain)) {
        return plain;
    }
    if (index_visible(index_body)) {
        return index_body;
    }
    return "";
}

static char *index_cap(const char *text) {
    size_t n;
    char *out;

    if (text == NULL) {
        text = "";
    }
    n = strlen(text);
    if (n > PAV_FTS_BODY_CAP) {
        n = PAV_FTS_BODY_CAP;
        while (n > 0 && ((unsigned char)text[n] & 0xC0) == 0x80) {
            n--;
        }
    }
    out = malloc(n + 1);
    if (out == NULL) {
        return NULL;
    }
    memcpy(out, text, n);
    out[n] = '\0';
    return out;
}

/* One lexbor walk of the HTML. A blank extract falls back to the plain part.
   The caller writes the result and the index reads that file afterwards. */
static char *index_once(const PavMimeDoc *doc) {
    char *extract = NULL;

    if (doc->html != NULL && doc->html[0] != '\0' &&
        pav_html_text(doc->html, strlen(doc->html), PAV_FTS_BODY_CAP, &extract) != 0) {
        return NULL;
    }
    if (!index_visible(extract)) {
        free(extract);
        extract = index_cap(doc->text);
    }
    return extract;
}

static void blob_ids_free(char **ids, int n) {
    int i;

    if (ids == NULL) {
        return;
    }
    for (i = 0; i < n; i++) {
        free(ids[i]);
    }
    free(ids);
}

/* Hash each leaf file and move it into the shared store. */
static int write_leaf_hashes(PavMimeDoc *doc, char ***out) {
    char **ids;
    int i;

    *out = NULL;
    if (doc == NULL || doc->part_n <= 0) {
        return 0;
    }
    ids = calloc((size_t)doc->part_n, sizeof(*ids));
    if (ids == NULL) {
        return -1;
    }
    for (i = 0; i < doc->part_n; i++) {
        PavMimePart *part = &doc->parts[i];
        char hash[65];

        if (part->path == NULL) {
            continue;
        }
        if (pav_icon_sha256_file(part->path, hash) != 0 || pav_blob_shared_take(hash, part->path) != 0) {
            blob_ids_free(ids, doc->part_n);
            return -1;
        }
        free(part->path);
        part->path = NULL;
        ids[i] = dup_text(hash);
        if (ids[i] == NULL) {
            blob_ids_free(ids, doc->part_n);
            return -1;
        }
    }
    *out = ids;
    return 0;
}

static int write_skel(const char *ra, int64_t rowid, const PavMimeDoc *doc, char **ids) {
    json_t *arr;
    char *text;
    char id[64];
    int i;
    int wrote;
    int rc;

    if (doc == NULL) {
        return 0;
    }
    wrote = snprintf(id, sizeof(id), "body-skel:%lld", (long long)rowid);
    if (wrote < 0 || (size_t)wrote >= sizeof(id)) {
        return -1;
    }
    arr = json_array();
    if (arr == NULL) {
        return -1;
    }
    for (i = 0; i < doc->part_n; i++) {
        const PavMimePart *part = &doc->parts[i];
        json_t *one = json_object();

        if (one == NULL ||
            json_object_set_new(one, "partId", json_string(part->part_id != NULL ? part->part_id : "")) != 0 ||
            json_object_set_new(one, "mime", json_string(part->mime != NULL ? part->mime : "")) != 0 ||
            json_object_set_new(one, "size", json_integer(part->size)) != 0) {
            json_decref(one);
            json_decref(arr);
            return -1;
        }
        if (part->cid != NULL) {
            json_object_set_new(one, "cid", json_string(part->cid));
        }
        if (ids != NULL && ids[i] != NULL) {
            json_object_set_new(one, "blob", json_string(ids[i]));
        }
        if (json_array_append_new(arr, one) != 0) {
            json_decref(arr);
            return -1;
        }
    }
    text = json_dumps(arr, JSON_COMPACT);
    json_decref(arr);
    if (text == NULL) {
        return -1;
    }
    rc = pav_blob_write(ra, id, text, strlen(text));
    free(text);
    return rc;
}

static int store_doc(int64_t rowid, const char *ra, PavMimeDoc *doc, int headers_only) {
    StoreCtx ctx;
    char text_path[4096];
    char html_path[4096];
    char *list_id;
    char *auth;
    char *old_body = NULL;
    char *index_body = NULL;
    char **blob_ids = NULL;
    int rc;

    if (doc == NULL || ra == NULL || ra[0] == '\0' || rowid <= 0) {
        return -1;
    }
    list_id = dup_cap(doc->list_id, BODY_CAP);
    auth = dup_cap(doc->auth_summary, BODY_CAP);
    if (list_id == NULL || auth == NULL) {
        free(list_id);
        free(auth);
        return -1;
    }
    memset(&ctx, 0, sizeof(ctx));
    ctx.rowid = rowid;
    ctx.ra = ra;
    ctx.list_id = list_id;
    ctx.auth = auth;
    ctx.doc = doc;
    ctx.headers_only = headers_only;
    ctx.store_version = doc->headers != NULL ? PAV_BODY_STORE_VERSION : 0;
    ctx.now_ms = pav_now_ms();
    if (ctx.now_ms < 0) {
        ctx.now_ms = 0;
    }
    text_path[0] = '\0';
    html_path[0] = '\0';
    if (!headers_only) {
        index_body = index_once(doc);
        if (index_body == NULL) {
            free(list_id);
            free(auth);
            return -1;
        }
        /* Capture the indexed body before the files change. A fetched row
           reads the saved extract, so a later read would see the new text. */
        if (pav_fts_indexed_body_read(rowid, &old_body) != 0 ||
            write_body_file(ra, rowid, "text", doc->text, text_path, sizeof(text_path)) != 0 ||
            write_body_file(ra, rowid, "html", doc->html, html_path, sizeof(html_path)) != 0 ||
            write_body_file(ra, rowid, "index", index_body, NULL, 0) != 0 ||
            write_leaf_hashes(doc, &blob_ids) != 0 || write_skel(ra, rowid, doc, blob_ids) != 0 ||
            (doc->headers != NULL && doc->headers[0] != '\0' &&
             write_body_file(ra, rowid, "head", doc->headers, NULL, 0) != 0)) {
            blob_ids_free(blob_ids, doc->part_n);
            free(index_body);
            free(old_body);
            free(list_id);
            free(auth);
            return -1;
        }
        ctx.text_path = text_path[0] != '\0' ? text_path : NULL;
        ctx.html_path = html_path[0] != '\0' ? html_path : NULL;
        ctx.old_body = old_body;
        ctx.index_body = index_body;
        ctx.blob_ids = blob_ids;
        stats_from_text(stats_source(doc->text, index_body), &ctx.word_count, &ctx.reading_grade, &ctx.grade_null);
    }
    rc = pav_db_call(store_job, &ctx);
    blob_ids_free(blob_ids, doc->part_n);
    free(index_body);
    free(old_body);
    free(list_id);
    free(auth);
    if (rc == 0 && !headers_only) {
        (void)sanitize_stored(rowid, ra, html_path[0] != '\0' ? html_path : NULL);
    }
    return rc;
}

static int part_skipped(json_t *skip, const char *part_id) {
    return part_id != NULL && json_object_get(skip, part_id) != NULL;
}

static int add_json_part(PavMimeDoc *doc, json_t *part) {
    const char *part_id = json_string_value(json_object_get(part, "partId"));
    const char *name = json_string_value(json_object_get(part, "name"));
    const char *mime = json_string_value(json_object_get(part, "type"));
    const char *cid = json_string_value(json_object_get(part, "cid"));
    const char *disp = json_string_value(json_object_get(part, "disposition"));
    json_t *size = json_object_get(part, "size");
    char *cid_copy = NULL;
    int rc;

    if (part_id == NULL || part_id[0] == '\0') {
        part_id = "0";
    }
    if (cid != NULL && cid[0] == '<' && cid[strlen(cid) - 1] == '>') {
        cid_copy = dup_cap(cid + 1, strlen(cid));
        if (cid_copy != NULL && cid_copy[0] != '\0') {
            cid_copy[strlen(cid_copy) - 1] = '\0';
        }
        cid = cid_copy;
    }
    rc = 0;
    {
        PavMimePart *grown = realloc(doc->parts, (size_t)(doc->part_n + 1) * sizeof(*grown));
        PavMimePart *slot;

        if (grown == NULL) {
            free(cid_copy);
            return -1;
        }
        doc->parts = grown;
        slot = &doc->parts[doc->part_n];
        memset(slot, 0, sizeof(*slot));
        slot->part_id = dup_text(part_id);
        slot->name = dup_text(name != NULL ? name : "");
        slot->mime = dup_text(mime != NULL ? mime : "application/octet-stream");
        slot->size = json_is_integer(size) ? (int64_t)json_integer_value(size) : 0;
        slot->cid = cid != NULL && cid[0] != '\0' ? dup_text(cid) : NULL;
        slot->disposition = disp != NULL && disp[0] != '\0' ? dup_text(disp) : NULL;
        if (slot->part_id == NULL || slot->name == NULL || slot->mime == NULL) {
            rc = -1;
        } else {
            doc->part_n++;
        }
    }
    free(cid_copy);
    return rc;
}

static int walk_structure(PavMimeDoc *doc, json_t *part, json_t *skip) {
    json_t *subs;
    const char *part_id;

    if (!json_is_object(part)) {
        return 0;
    }
    subs = json_object_get(part, "subParts");
    if (json_is_array(subs) && json_array_size(subs) > 0) {
        size_t i;

        for (i = 0; i < json_array_size(subs); i++) {
            if (walk_structure(doc, json_array_get(subs, i), skip) != 0) {
                return -1;
            }
        }
        return 0;
    }
    part_id = json_string_value(json_object_get(part, "partId"));
    if (part_skipped(skip, part_id)) {
        return 0;
    }
    return add_json_part(doc, part);
}

static int body_value_bad(json_t *values, const char *part_id) {
    json_t *one;
    json_t *truncated;
    json_t *problem;

    if (part_id == NULL) {
        return 1;
    }
    one = json_object_get(values, part_id);
    if (!json_is_object(one) || !json_is_string(json_object_get(one, "value"))) {
        return 1;
    }
    truncated = json_object_get(one, "isTruncated");
    problem = json_object_get(one, "isEncodingProblem");
    if (json_is_true(truncated) || json_is_true(problem)) {
        return 1;
    }
    return 0;
}

static const char *first_value(json_t *values, json_t *parts) {
    size_t i;

    if (!json_is_array(parts)) {
        return NULL;
    }
    for (i = 0; i < json_array_size(parts); i++) {
        const char *part_id = json_string_value(json_object_get(json_array_get(parts, i), "partId"));
        json_t *one = part_id != NULL ? json_object_get(values, part_id) : NULL;
        const char *value = json_string_value(json_object_get(one, "value"));

        if (value != NULL) {
            return value;
        }
    }
    return NULL;
}

static int note_part_ids(json_t *skip, json_t *parts) {
    size_t i;

    if (!json_is_array(parts)) {
        return 0;
    }
    for (i = 0; i < json_array_size(parts); i++) {
        const char *part_id = json_string_value(json_object_get(json_array_get(parts, i), "partId"));

        if (part_id != NULL && json_object_set_new(skip, part_id, json_true()) != 0) {
            return -1;
        }
    }
    return 0;
}

int pav_body_apply_jmap(int64_t email_rowid, const char *ra, const char *email_json) {
    json_error_t jerr;
    json_t *email;
    json_t *values;
    json_t *text_parts;
    json_t *html_parts;
    json_t *skip = NULL;
    PavMimeDoc doc;
    int need_raw = 0;
    int rc;
    size_t i;

    if (email_json == NULL) {
        return -1;
    }
    email = json_loads(email_json, 0, &jerr);
    if (!json_is_object(email)) {
        json_decref(email);
        return -1;
    }
    memset(&doc, 0, sizeof(doc));
    doc.list_id = dup_cap(json_string_value(json_object_get(email, "header:List-Id:asText")), BODY_CAP);
    doc.auth_summary =
        dup_cap(json_string_value(json_object_get(email, "header:Authentication-Results:asText")), BODY_CAP);
    if (doc.list_id == NULL || doc.auth_summary == NULL) {
        pav_mime_free(&doc);
        json_decref(email);
        return -1;
    }
    values = json_object_get(email, "bodyValues");
    text_parts = json_object_get(email, "textBody");
    html_parts = json_object_get(email, "htmlBody");
    if (json_is_array(text_parts)) {
        for (i = 0; i < json_array_size(text_parts); i++) {
            const char *part_id = json_string_value(json_object_get(json_array_get(text_parts, i), "partId"));

            if (body_value_bad(values, part_id)) {
                need_raw = 1;
            }
        }
    }
    if (json_is_array(html_parts)) {
        for (i = 0; i < json_array_size(html_parts); i++) {
            const char *part_id = json_string_value(json_object_get(json_array_get(html_parts, i), "partId"));

            if (body_value_bad(values, part_id)) {
                need_raw = 1;
            }
        }
    }
    if (need_raw) {
        rc = store_doc(email_rowid, ra, &doc, 1);
        pav_mime_free(&doc);
        json_decref(email);
        return rc == 0 ? 1 : -1;
    }
    doc.text = dup_text(first_value(values, text_parts));
    doc.html = dup_text(first_value(values, html_parts));
    if (doc.text == NULL) {
        doc.text = dup_text("");
    }
    if (doc.text == NULL || (first_value(values, html_parts) != NULL && doc.html == NULL)) {
        pav_mime_free(&doc);
        json_decref(email);
        return -1;
    }
    skip = json_object();
    if (skip == NULL || note_part_ids(skip, text_parts) != 0 || note_part_ids(skip, html_parts) != 0 ||
        walk_structure(&doc, json_object_get(email, "bodyStructure"), skip) != 0) {
        json_decref(skip);
        pav_mime_free(&doc);
        json_decref(email);
        return -1;
    }
    json_decref(skip);
    rc = store_doc(email_rowid, ra, &doc, 0);
    pav_mime_free(&doc);
    json_decref(email);
    return rc == 0 ? 0 : -1;
}

int pav_body_store_bytes(int64_t email_rowid, const char *ra, const void *bytes, size_t len) {
    PavMimeDoc doc;
    int rc;

    if (pav_mime_parse(bytes, len, &doc) != 0) {
        return -1;
    }
    rc = store_doc(email_rowid, ra, &doc, 0);
    pav_mime_free(&doc);
    return rc;
}

static int state_job(void *ctx, sqlite3 *db) {
    StoreCtx *s = ctx;
    sqlite3_stmt *stmt = NULL;

    if (pav_db_prepare(db, "body.state", "UPDATE email SET body_state = ? WHERE rowid = ?", &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, s->state) != 0 || pav_db_bind_int64(stmt, 2, s->rowid) != 0 ||
        pav_db_step(stmt) != SQLITE_DONE) {
        return -1;
    }
    return 0;
}

static void mark_state(int64_t rowid, const char *state) {
    StoreCtx ctx;

    memset(&ctx, 0, sizeof(ctx));
    ctx.rowid = rowid;
    ctx.state = state;
    (void)pav_db_call(state_job, &ctx);
}

static int open_job(void *ctx, sqlite3 *db) {
    StoreCtx *s = ctx;
    sqlite3_stmt *stmt = NULL;

    if (pav_db_prepare(db, "body.opened", "UPDATE email SET last_opened = ? WHERE rowid = ?", &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, s->now_ms) != 0 || pav_db_bind_int64(stmt, 2, s->rowid) != 0 ||
        pav_db_step(stmt) != SQLITE_DONE) {
        return -1;
    }
    return 0;
}

static void touch_opened(int64_t rowid) {
    StoreCtx ctx;

    memset(&ctx, 0, sizeof(ctx));
    ctx.rowid = rowid;
    ctx.now_ms = pav_now_ms();
    if (ctx.now_ms < 0) {
        ctx.now_ms = 0;
    }
    (void)pav_db_call(open_job, &ctx);
}

int pav_body_select(const char *account_id, const char *mode, int64_t now_ms, int limit, int64_t *out, int *out_n) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    int64_t cutoff;
    int n = 0;
    static const char k_sql[] =
        "SELECT e.rowid FROM email e JOIN remote_account r ON r.id = e.ra_id "
        "LEFT JOIN body_cache b ON b.email_rowid = e.rowid "
        "WHERE r.account_id = ? AND ("
        "(e.body_state IN ('none', 'evicted') AND (? = 'all' OR (? = 'recent' AND IFNULL(e.received_at, 0) >= ?))) "
        "OR (e.body_state = 'fetched' AND IFNULL(b.store_version, 0) < ?)"
        ") ORDER BY e.received_at DESC, e.rowid DESC LIMIT ?";

    if (out_n == NULL) {
        return -1;
    }
    *out_n = 0;
    if (account_id == NULL || mode == NULL || out == NULL || limit <= 0) {
        return -1;
    }
    if (strcmp(mode, "none") != 0 && strcmp(mode, "recent") != 0 && strcmp(mode, "all") != 0) {
        return -1;
    }
    cutoff = now_ms - RECENT_MS;
    if (pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "body.select", k_sql, &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, account_id) != 0 || pav_db_bind_text(stmt, 2, mode) != 0 ||
        pav_db_bind_text(stmt, 3, mode) != 0 || pav_db_bind_int64(stmt, 4, cutoff) != 0 ||
        pav_db_bind_int(stmt, 5, PAV_BODY_STORE_VERSION) != 0 || pav_db_bind_int(stmt, 6, limit) != 0) {
        pav_db_read_end(read);
        return -1;
    }
    while (pav_db_step(stmt) == SQLITE_ROW && n < limit) {
        out[n++] = sqlite3_column_int64(stmt, 0);
    }
    pav_db_read_end(read);
    *out_n = n;
    return 0;
}

typedef struct MailRow {
    int found;
    int cache;
    int64_t rowid;
    int64_t sent_at;
    int64_t received_at;
    int sent_null;
    int received_null;
    int draft;
    char ra[256];
    char email_id[256];
    char blob_id[256];
    char account_id[64];
    char jmap_id[128];
    char body_state[32];
    char *message_id;
    char *subject;
    char *from_json;
    char *to_json;
    char *cc_json;
    char *bcc_json;
    char *reply_json;
    char *list_id;
    char *auth;
    char *session_json;
    char *text_path;
    char *html_path;
    char *san_path;
    int64_t size;
    int has_remote;
    int san_version;
    int store_version;
    int word_count;
    int reading_grade;
    int stats_missing;
    int grade_null;
} MailRow;

static int open_remote_html(const MailRow *row, int trusted, char **out);
static void mail_fetch_trust(const MailRow *row, char *ca, size_t ca_n, char *origin, size_t origin_n);

static void mail_row_free(MailRow *row) {
    if (row == NULL) {
        return;
    }
    free(row->message_id);
    free(row->subject);
    free(row->from_json);
    free(row->to_json);
    free(row->cc_json);
    free(row->bcc_json);
    free(row->reply_json);
    free(row->list_id);
    free(row->auth);
    free(row->session_json);
    free(row->text_path);
    free(row->html_path);
    free(row->san_path);
}

static char *col_dup(sqlite3_stmt *stmt, int col) {
    const char *text = (const char *)sqlite3_column_text(stmt, col);

    if (text == NULL) {
        return NULL;
    }
    return dup_text(text);
}

static int load_row(const char *wire_id, MailRow *row) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    static const char k_sql[] =
        "SELECT e.rowid, e.ra_id, e.id, e.blob_id, e.message_id, e.subject, e.from_json, e.to_json, "
        "e.cc_json, e.bcc_json, e.reply_to_json, e.sent_at, e.received_at, e.draft, e.body_state, "
        "e.list_id, e.auth_summary, r.account_id, r.jmap_account_id, s.session_json, "
        "b.text_plain_path, b.html_raw_path, b.html_sanitized_path, b.has_remote, b.sanitizer_version, "
        "e.size, b.store_version, b.word_count, b.reading_grade "
        "FROM email e JOIN remote_account r ON r.id = e.ra_id "
        "LEFT JOIN account_state s ON s.account_id = r.account_id "
        "LEFT JOIN body_cache b ON b.email_rowid = e.rowid "
        "WHERE ('msg:' || e.ra_id || ':' || e.id) = ?";

    memset(row, 0, sizeof(*row));
    if (pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "body.row", k_sql, &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, wire_id) != 0) {
        pav_db_read_end(read);
        return -1;
    }
    if (pav_db_step(stmt) != SQLITE_ROW) {
        pav_db_read_end(read);
        return 0;
    }
    row->found = 1;
    row->rowid = sqlite3_column_int64(stmt, 0);
    copy_fit(row->ra, sizeof(row->ra), (const char *)sqlite3_column_text(stmt, 1));
    copy_fit(row->email_id, sizeof(row->email_id), (const char *)sqlite3_column_text(stmt, 2));
    copy_fit(row->blob_id, sizeof(row->blob_id), (const char *)sqlite3_column_text(stmt, 3));
    row->message_id = col_dup(stmt, 4);
    row->subject = col_dup(stmt, 5);
    row->from_json = col_dup(stmt, 6);
    row->to_json = col_dup(stmt, 7);
    row->cc_json = col_dup(stmt, 8);
    row->bcc_json = col_dup(stmt, 9);
    row->reply_json = col_dup(stmt, 10);
    row->sent_null = sqlite3_column_type(stmt, 11) == SQLITE_NULL;
    row->sent_at = row->sent_null ? 0 : sqlite3_column_int64(stmt, 11);
    row->received_null = sqlite3_column_type(stmt, 12) == SQLITE_NULL;
    row->received_at = row->received_null ? 0 : sqlite3_column_int64(stmt, 12);
    row->draft = sqlite3_column_int(stmt, 13);
    copy_fit(row->body_state, sizeof(row->body_state), (const char *)sqlite3_column_text(stmt, 14));
    row->list_id = col_dup(stmt, 15);
    row->auth = col_dup(stmt, 16);
    copy_fit(row->account_id, sizeof(row->account_id), (const char *)sqlite3_column_text(stmt, 17));
    copy_fit(row->jmap_id, sizeof(row->jmap_id), (const char *)sqlite3_column_text(stmt, 18));
    row->session_json = col_dup(stmt, 19);
    row->text_path = col_dup(stmt, 20);
    row->html_path = col_dup(stmt, 21);
    row->san_path = col_dup(stmt, 22);
    row->has_remote = sqlite3_column_int(stmt, 23);
    row->san_version = sqlite3_column_type(stmt, 24) == SQLITE_NULL ? 0 : sqlite3_column_int(stmt, 24);
    row->size = sqlite3_column_type(stmt, 25) == SQLITE_NULL ? 0 : sqlite3_column_int64(stmt, 25);
    row->store_version = sqlite3_column_type(stmt, 26) == SQLITE_NULL ? 0 : sqlite3_column_int(stmt, 26);
    row->stats_missing = sqlite3_column_type(stmt, 27) == SQLITE_NULL;
    row->word_count = row->stats_missing ? 0 : sqlite3_column_int(stmt, 27);
    row->grade_null = sqlite3_column_type(stmt, 28) == SQLITE_NULL;
    row->reading_grade = row->grade_null ? 0 : sqlite3_column_int(stmt, 28);
    pav_db_read_end(read);
    if (strcmp(row->body_state, "fetched") == 0) {
        int text_ok = row->text_path == NULL || pav_exists(row->text_path);
        int html_ok = row->html_path == NULL || pav_exists(row->html_path);

        row->cache = text_ok && html_ok;
    }
    return 0;
}

static int64_t inline_limit_bytes(void) {
    PavConfigLoad *load = pav_core_load();
    int mb = PAV_INLINE_MB_DEFAULT;

    if (load != NULL && load->profile != NULL && load->profile->inline_mb >= PAV_CACHE_MB_MIN &&
        load->profile->inline_mb <= PAV_CACHE_MB_MAX) {
        mb = load->profile->inline_mb;
    }
    return (int64_t)mb * 1024 * 1024;
}

/* The whole plain-text file, or an empty string with *omitted set when the
   file is larger than the inline ceiling. A missing path is an empty body.
   A read failure returns NULL. */
static char *read_inline(const char *path, int *omitted) {
    int64_t size;
    FILE *fp;
    char *buf;
    size_t n = 0;

    *omitted = 0;
    if (path == NULL || path[0] == '\0') {
        return dup_text("");
    }
    size = pav_file_size(path);
    if (size < 0) {
        return NULL;
    }
    if (size > inline_limit_bytes()) {
        *omitted = 1;
        return dup_text("");
    }
    fp = fopen(path, "rb");
    if (fp == NULL) {
        return NULL;
    }
    buf = malloc((size_t)size + 1);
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
    buf[n] = '\0';
    return buf;
}

static json_t *parse_array(const char *raw) {
    json_error_t jerr;
    json_t *value = raw != NULL && raw[0] != '\0' ? json_loads(raw, 0, &jerr) : NULL;

    if (!json_is_array(value)) {
        json_decref(value);
        value = json_array();
    }
    return value;
}

static json_t *parse_message_id(const char *raw) {
    json_error_t jerr;
    json_t *value;
    json_t *arr;

    if (raw == NULL || raw[0] == '\0') {
        return json_array();
    }
    value = json_loads(raw, 0, &jerr);
    if (json_is_array(value)) {
        return value;
    }
    arr = json_array();
    if (arr == NULL) {
        json_decref(value);
        return NULL;
    }
    if (json_is_string(value)) {
        json_array_append(arr, value);
    } else {
        json_array_append_new(arr, json_string(raw));
    }
    json_decref(value);
    return arr;
}

static char *identity_for(const char *ra, const char *from_json) {
    json_t *addrs;
    const char *email;
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    char *id = NULL;
    static const char k_sql[] = "SELECT id FROM identity WHERE ra_id = ? AND lower(email) = lower(?) LIMIT 1";

    addrs = parse_array(from_json);
    email = json_string_value(json_object_get(json_array_get(addrs, 0), "email"));
    if (email == NULL || email[0] == '\0') {
        json_decref(addrs);
        return NULL;
    }
    if (pav_db_read_begin(&read) == 0) {
        if (pav_db_prepare(pav_db_read_handle(read), "body.identity", k_sql, &stmt) == 0 &&
            pav_db_bind_text(stmt, 1, ra) == 0 && pav_db_bind_text(stmt, 2, email) == 0 &&
            pav_db_step(stmt) == SQLITE_ROW) {
            id = col_dup(stmt, 0);
        }
        pav_db_read_end(read);
    }
    json_decref(addrs);
    return id;
}

static int append_part(json_t *arr, const char *part_id, const char *name, const char *mime, int64_t size,
                       const char *cid, const char *disp, const char *hash) {
    json_t *one = json_object();

    if (one == NULL || json_object_set_new(one, "partId", json_string(part_id != NULL ? part_id : "")) != 0 ||
        json_object_set_new(one, "name", json_string(name != NULL ? name : "")) != 0 ||
        json_object_set_new(one, "mime", json_string(mime != NULL ? mime : "")) != 0 ||
        json_object_set_new(one, "size", json_integer(size)) != 0 ||
        json_object_set_new(one, "cid", cid != NULL ? json_string(cid) : json_null()) != 0 ||
        json_object_set_new(one, "disposition", disp != NULL ? json_string(disp) : json_null()) != 0) {
        json_decref(one);
        return -1;
    }
    if (hash != NULL && hash[0] != '\0' && json_object_set_new(one, "blobId", json_string(hash)) != 0) {
        json_decref(one);
        return -1;
    }
    if (json_array_append_new(arr, one) != 0) {
        json_decref(one);
        return -1;
    }
    return 0;
}

static json_t *attachment_json(int64_t rowid, int allow_remote) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    json_t *arr = json_array();
    int remote_n = 0;
    static const char k_sql[] =
        "SELECT part_id, name, mime, size, cid, disposition, blob_id FROM attachment WHERE email_rowid = ? "
        "AND part_id != 'html:done' AND part_id != 'html:v2' ORDER BY part_id";
    static const char k_remote[] =
        "SELECT name, mime, size, blob_id FROM remote_image WHERE email_rowid = ? ORDER BY url";

    if (arr == NULL || pav_db_read_begin(&read) != 0) {
        json_decref(arr);
        return NULL;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "body.attach.list", k_sql, &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, rowid) != 0) {
        pav_db_read_end(read);
        json_decref(arr);
        return NULL;
    }
    while (pav_db_step(stmt) == SQLITE_ROW) {
        const char *disp = (const char *)sqlite3_column_text(stmt, 5);
        const char *cid = sqlite3_column_type(stmt, 4) == SQLITE_NULL ? NULL : (const char *)sqlite3_column_text(stmt, 4);
        const char *hash = sqlite3_column_type(stmt, 6) == SQLITE_NULL ? NULL : (const char *)sqlite3_column_text(stmt, 6);

        if (append_part(arr, (const char *)sqlite3_column_text(stmt, 0), (const char *)sqlite3_column_text(stmt, 1),
                        (const char *)sqlite3_column_text(stmt, 2), sqlite3_column_int64(stmt, 3), cid, disp, hash) !=
            0) {
            json_decref(arr);
            pav_db_read_end(read);
            return NULL;
        }
    }
    if (allow_remote) {
        if (pav_db_prepare(pav_db_read_handle(read), "body.remote.list", k_remote, &stmt) != 0 ||
            pav_db_bind_int64(stmt, 1, rowid) != 0) {
            pav_db_read_end(read);
            json_decref(arr);
            return NULL;
        }
        while (pav_db_step(stmt) == SQLITE_ROW) {
            char part_id[32];
            const char *hash =
                sqlite3_column_type(stmt, 3) == SQLITE_NULL ? NULL : (const char *)sqlite3_column_text(stmt, 3);

            remote_n++;
            snprintf(part_id, sizeof(part_id), "remote:%d", remote_n);
            if (append_part(arr, part_id, (const char *)sqlite3_column_text(stmt, 0),
                            (const char *)sqlite3_column_text(stmt, 1), sqlite3_column_int64(stmt, 2), NULL, "inline",
                            hash) != 0) {
                json_decref(arr);
                pav_db_read_end(read);
                return NULL;
            }
        }
    }
    pav_db_read_end(read);
    return arr;
}

typedef struct HtmlReady {
    char *url;
    json_t *links;
    json_t *link_texts;
    int has_remote;
    int remote_loaded;
    int allow_remote;
    int64_t bytes;
} HtmlReady;

static void html_ready_clear(HtmlReady *ready) {
    if (ready == NULL) {
        return;
    }
    free(ready->url);
    json_decref(ready->links);
    json_decref(ready->link_texts);
    memset(ready, 0, sizeof(*ready));
}

typedef struct StatsSave {
    int64_t rowid;
    int word_count;
    int reading_grade;
    int grade_null;
} StatsSave;

static int stats_save_job(void *ctx, sqlite3 *db) {
    StatsSave *s = ctx;
    sqlite3_stmt *stmt = NULL;

    if (pav_db_prepare(db, "body.stats",
                       "UPDATE body_cache SET word_count = ?, reading_grade = ? WHERE email_rowid = ?", &stmt) != 0 ||
        pav_db_bind_int(stmt, 1, s->word_count) != 0 ||
        (s->grade_null ? pav_db_bind_null(stmt, 2) : pav_db_bind_int(stmt, 2, s->reading_grade)) != 0 ||
        pav_db_bind_int64(stmt, 3, s->rowid) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
        return -1;
    }
    return 0;
}

static void ensure_body_stats(MailRow *row) {
    char *plain = NULL;
    char *index_body = NULL;
    StatsSave save;
    const char *source;

    if (row == NULL || !row->cache || !row->stats_missing) {
        return;
    }
    if (row->text_path != NULL && row->text_path[0] != '\0') {
        plain = read_file_all(row->text_path, NULL);
    }
    (void)pav_fts_indexed_body_read(row->rowid, &index_body);
    source = stats_source(plain, index_body);
    memset(&save, 0, sizeof(save));
    save.rowid = row->rowid;
    stats_from_text(source, &save.word_count, &save.reading_grade, &save.grade_null);
    row->word_count = save.word_count;
    row->reading_grade = save.reading_grade;
    row->grade_null = save.grade_null;
    if (pav_db_call(stats_save_job, &save) == 0) {
        row->stats_missing = 0;
    }
    free(plain);
    free(index_body);
}

static char *read_file_all(const char *path, size_t *out_n) {
    int64_t size;
    FILE *fp;
    char *buf;
    size_t n = 0;

    if (out_n != NULL) {
        *out_n = 0;
    }
    if (path == NULL || path[0] == '\0') {
        return NULL;
    }
    size = pav_file_size(path);
    if (size < 0 || size > 32LL * 1024LL * 1024LL) {
        return NULL;
    }
    fp = fopen(path, "rb");
    if (fp == NULL) {
        return NULL;
    }
    buf = malloc((size_t)size + 1);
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
    buf[n] = '\0';
    if (out_n != NULL) {
        *out_n = n;
    }
    return buf;
}

static int cid_bytes_missing(int64_t rowid) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    int missing = 0;
    static const char k_sql[] =
        "SELECT blob_id FROM attachment WHERE email_rowid = ? AND cid IS NOT NULL AND cid != ''";

    if (rowid <= 0 || pav_db_read_begin(&read) != 0) {
        return 0;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "body.cid.missing", k_sql, &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, rowid) != 0) {
        pav_db_read_end(read);
        return 0;
    }
    while (pav_db_step(stmt) == SQLITE_ROW) {
        const char *hash = (const char *)sqlite3_column_text(stmt, 0);

        if (hash == NULL || hash[0] == '\0' || !pav_blob_shared_exists(hash)) {
            missing = 1;
            break;
        }
    }
    pav_db_read_end(read);
    return missing;
}

static int cid_parts_present(int64_t rowid) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    int present = 0;
    static const char k_sql[] =
        "SELECT 1 FROM attachment WHERE email_rowid = ? AND cid IS NOT NULL AND cid != '' LIMIT 1";

    if (rowid <= 0 || pav_db_read_begin(&read) != 0) {
        return 0;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "body.cid.present", k_sql, &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, rowid) != 0) {
        pav_db_read_end(read);
        return 0;
    }
    present = pav_db_step(stmt) == SQLITE_ROW;
    pav_db_read_end(read);
    return present;
}

int pav_cid_read(int64_t email_rowid, const char *cid, unsigned char **out, size_t *out_n, char *mime,
                 size_t mime_n) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    const char *hash;
    const char *type;
    char path[4096];
    char *bytes;
    size_t n = 0;
    static const char k_sql[] =
        "SELECT blob_id, mime FROM attachment WHERE email_rowid = ? AND cid = ? LIMIT 1";

    if (out == NULL || out_n == NULL) {
        return -1;
    }
    *out = NULL;
    *out_n = 0;
    if (mime != NULL && mime_n > 0) {
        mime[0] = '\0';
    }
    if (email_rowid <= 0 || cid == NULL || cid[0] == '\0') {
        return 1;
    }
    if (pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "body.cid.read", k_sql, &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, email_rowid) != 0 || pav_db_bind_text(stmt, 2, cid) != 0) {
        pav_db_read_end(read);
        return -1;
    }
    if (pav_db_step(stmt) != SQLITE_ROW) {
        pav_db_read_end(read);
        return 1;
    }
    hash = (const char *)sqlite3_column_text(stmt, 0);
    type = (const char *)sqlite3_column_text(stmt, 1);
    if (hash == NULL || hash[0] == '\0' || pav_blob_shared_path(hash, path, sizeof(path)) != 0) {
        pav_db_read_end(read);
        return 1;
    }
    if (mime != NULL && mime_n > 0) {
        const char *use = type != NULL && type[0] != '\0' ? type : "application/octet-stream";
        size_t len = strlen(use);

        if (len + 1 > mime_n) {
            pav_db_read_end(read);
            return -1;
        }
        memcpy(mime, use, len + 1);
    }
    pav_db_read_end(read);
    bytes = read_file_all(path, &n);
    if (bytes == NULL) {
        return 1;
    }
    *out = (unsigned char *)bytes;
    *out_n = n;
    return 0;
}

static int links_blob_id(int64_t rowid, char *out, size_t n) {
    int wrote = snprintf(out, n, "body-links:%lld", (long long)rowid);

    return wrote > 0 && (size_t)wrote < n ? 0 : -1;
}

static int links_array_ok(json_t *arr) {
    size_t i;

    if (!json_is_array(arr)) {
        return 0;
    }
    for (i = 0; i < json_array_size(arr); i++) {
        if (!json_is_string(json_array_get(arr, i))) {
            return 0;
        }
    }
    return 1;
}

/* Old files are an array of URLs. New files are {urls, texts}. */
static int links_from_file(const char *ra, int64_t rowid, json_t **urls, json_t **texts, int *legacy) {
    char id[64];
    char path[4096];
    char *text;
    json_t *root;
    json_t *got_urls;
    json_t *got_texts;
    size_t i;

    *urls = NULL;
    *texts = NULL;
    if (legacy != NULL) {
        *legacy = 0;
    }
    if (links_blob_id(rowid, id, sizeof(id)) != 0 || pav_blob_path(ra, id, path, sizeof(path)) != 0) {
        return -1;
    }
    text = read_file_all(path, NULL);
    if (text == NULL) {
        return -1;
    }
    root = json_loads(text, 0, NULL);
    free(text);
    if (json_is_array(root)) {
        if (!links_array_ok(root)) {
            json_decref(root);
            return -1;
        }
        *urls = root;
        *texts = json_array();
        if (*texts == NULL) {
            json_decref(root);
            *urls = NULL;
            return -1;
        }
        for (i = 0; i < json_array_size(root); i++) {
            if (json_array_append_new(*texts, json_string("")) != 0) {
                json_decref(*urls);
                json_decref(*texts);
                *urls = NULL;
                *texts = NULL;
                return -1;
            }
        }
        if (legacy != NULL) {
            *legacy = 1;
        }
        return 0;
    }
    got_urls = json_object_get(root, "urls");
    got_texts = json_object_get(root, "texts");
    if (!json_is_object(root) || !links_array_ok(got_urls) || !links_array_ok(got_texts) ||
        json_array_size(got_urls) != json_array_size(got_texts)) {
        json_decref(root);
        return -1;
    }
    *urls = json_incref(got_urls);
    *texts = json_incref(got_texts);
    json_decref(root);
    return 0;
}

static int links_save(const char *ra, int64_t rowid, char **links, char **texts, size_t nlinks) {
    json_t *obj = json_object();
    json_t *urls = json_array();
    json_t *arr = json_array();
    char *text = NULL;
    size_t i;
    int rc;

    if (obj == NULL || urls == NULL || arr == NULL) {
        json_decref(obj);
        json_decref(urls);
        json_decref(arr);
        return -1;
    }
    for (i = 0; i < nlinks; i++) {
        if (json_array_append_new(urls, json_string(links[i] != NULL ? links[i] : "")) != 0 ||
            json_array_append_new(arr, json_string(texts != NULL && texts[i] != NULL ? texts[i] : "")) != 0) {
            json_decref(obj);
            json_decref(urls);
            json_decref(arr);
            return -1;
        }
    }
    if (json_object_set_new(obj, "urls", urls) != 0 || json_object_set_new(obj, "texts", arr) != 0) {
        json_decref(obj);
        return -1;
    }
    text = json_dumps(obj, JSON_COMPACT);
    json_decref(obj);
    if (text == NULL) {
        return -1;
    }
    rc = write_body_file(ra, rowid, "links", text, NULL, 0);
    free(text);
    return rc;
}

typedef struct SanSave {
    int64_t rowid;
    const char *path;
    int has_remote;
    int version;
} SanSave;

static int san_save_job(void *ctx, sqlite3 *db) {
    SanSave *s = ctx;
    sqlite3_stmt *stmt = NULL;

    if (pav_db_prepare(db, "body.san.save",
                       "UPDATE body_cache SET html_sanitized_path = ?, has_remote = ?, sanitizer_version = ? "
                       "WHERE email_rowid = ?",
                       &stmt) != 0) {
        return -1;
    }
    if (s->path == NULL || s->path[0] == '\0') {
        if (pav_db_bind_null(stmt, 1) != 0) {
            return -1;
        }
    } else if (pav_db_bind_text(stmt, 1, s->path) != 0) {
        return -1;
    }
    if (pav_db_bind_int(stmt, 2, s->has_remote) != 0 || pav_db_bind_int(stmt, 3, s->version) != 0 ||
        pav_db_bind_int64(stmt, 4, s->rowid) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
        return -1;
    }
    return 0;
}

/* Copies allowed names onto the stack. The profile document can change on
   the core thread while this worker is inside pav_sanitize. */
static void css_extra_fill(char store[][64], const char **out, size_t cap) {
    PavConfigLoad *load = pav_core_load();
    json_t *prefs;
    json_t *mail;
    json_t *extra;
    size_t i;
    size_t n = 0;

    out[0] = NULL;
    if (cap == 0 || load == NULL || load->profile == NULL || load->profile->doc == NULL) {
        return;
    }
    prefs = json_object_get((json_t *)load->profile->doc, "preferences");
    mail = json_is_object(prefs) ? json_object_get(prefs, "mail") : NULL;
    extra = json_is_object(mail) ? json_object_get(mail, "cssExtra") : NULL;
    if (!json_is_array(extra)) {
        return;
    }
    for (i = 0; i < json_array_size(extra) && n + 1 < cap; i++) {
        const char *name = json_string_value(json_array_get(extra, i));
        size_t len;

        if (name == NULL || !pav_css_property_extra_ok(name)) {
            continue;
        }
        len = strlen(name);
        if (len == 0 || len >= 64) {
            continue;
        }
        memcpy(store[n], name, len + 1);
        out[n] = store[n];
        n++;
    }
    out[n] = NULL;
}

static int html_url_for(int64_t rowid, char **out) {
    char buf[64];
    int wrote;

    *out = NULL;
    wrote = snprintf(buf, sizeof(buf), "pav-html://%s/%lld", PAV_HTML_HOME_PANE, (long long)rowid);
    if (wrote < 0 || (size_t)wrote >= sizeof(buf)) {
        return -1;
    }
    *out = dup_text(buf);
    return *out != NULL ? 0 : -1;
}

static void serve_cache_drop(void) {
    pthread_mutex_lock(&g_serve_mu);
    free(g_serve_html);
    g_serve_html = NULL;
    g_serve_n = 0;
    g_serve_rowid = 0;
    g_serve_trusted = 0;
    g_serve_slot = 0;
    g_serve_pane[0] = '\0';
    pthread_mutex_unlock(&g_serve_mu);
}

static void view_set(int64_t rowid, int trusted, int allow_remote) {
    pthread_mutex_lock(&g_view_mu);
    g_view_rowid = rowid;
    g_view_trusted = trusted ? 1 : 0;
    g_view_allow = allow_remote ? 1 : 0;
    pthread_mutex_unlock(&g_view_mu);
    serve_cache_drop();
}

static int loaded_file_path(const char *ra, int64_t rowid, int trusted, char *out, size_t out_n) {
    char id[64];
    int n;

    n = snprintf(id, sizeof(id), trusted ? "body-load-trusted:%lld" : "body-load:%lld", (long long)rowid);
    if (n < 0 || (size_t)n >= sizeof(id)) {
        return -1;
    }
    return pav_blob_path(ra, id, out, out_n);
}

static void loaded_files_drop(const char *ra, int64_t rowid) {
    (void)write_body_file(ra, rowid, "load", NULL, NULL, 0);
    (void)write_body_file(ra, rowid, "load-trusted", NULL, NULL, 0);
}

static void fetch_loaded_pictures(MailRow *row, int trusted) {
    char *opened = NULL;
    char ca[1024];
    char origin[2048];
    PavFetchedRemote *pics = NULL;
    size_t n = 0;

    if (open_remote_html(row, trusted, &opened) != 0 || opened == NULL) {
        free(opened);
        return;
    }
    mail_fetch_trust(row, ca, sizeof(ca), origin, sizeof(origin));
    if (pav_remote_fetch_html(row->rowid, opened, ca[0] != '\0' ? ca : NULL, origin[0] != '\0' ? origin : NULL, &pics,
                              &n) == 0) {
        pav_remote_fetch_free(pics, n);
    }
    free(opened);
}

static int write_loaded_kind(MailRow *row, int trusted) {
    char *opened = NULL;
    char *loaded = NULL;
    int embedded = 0;

    if (open_remote_html(row, trusted, &opened) != 0 || opened == NULL) {
        free(opened);
        return -1;
    }
    if (pav_remote_rewrite_saved(row->rowid, row->ra, opened, &loaded, &embedded) != 0 || loaded == NULL ||
        embedded <= 0) {
        free(loaded);
        free(opened);
        return 0;
    }
    if (write_body_file(row->ra, row->rowid, trusted ? "load-trusted" : "load", loaded, NULL, 0) != 0) {
        free(loaded);
        free(opened);
        return -1;
    }
    free(loaded);
    free(opened);
    return embedded;
}

static int loaded_file_ready(MailRow *row, int trusted) {
    char path[4096];
    char *opened = NULL;
    int ready = 0;

    path[0] = '\0';
    if (row->san_version != PAV_SANITIZER_VERSION ||
        loaded_file_path(row->ra, row->rowid, trusted, path, sizeof(path)) != 0 || path[0] == '\0' ||
        !pav_exists(path)) {
        return 0;
    }
    if (open_remote_html(row, trusted, &opened) != 0 || opened == NULL) {
        free(opened);
        return 0;
    }
    ready = pav_remote_saved_complete(row->rowid, opened);
    free(opened);
    return ready;
}

static int trusted_file_path(const char *ra, int64_t rowid, char *out, size_t out_n) {
    char id[64];
    int n;

    n = snprintf(id, sizeof(id), "body-trusted:%lld", (long long)rowid);
    if (n < 0 || (size_t)n >= sizeof(id)) {
        return -1;
    }
    return pav_blob_path(ra, id, out, out_n);
}

static int sanitize_kind(const char *raw, int64_t rowid, int trusted, int allow_remote, char **safe, char ***links,
                         char ***texts, size_t *nlinks, int *remote, int *version) {
    char extra_store[PAV_CSS_EXTRA_MAX][64];
    const char *extra[PAV_CSS_EXTRA_MAX + 1];
    PavSanitizeOpts opts;

    css_extra_fill(extra_store, extra, sizeof(extra) / sizeof(extra[0]));
    memset(&opts, 0, sizeof(opts));
    opts.allow_remote = allow_remote ? 1 : 0;
    opts.trusted = trusted ? 1 : 0;
    opts.email_rowid = rowid;
    opts.pane_id = PAV_HTML_SENTINEL;
    opts.extra_properties = extra[0] != NULL ? extra : NULL;
    return pav_sanitize_with_text(raw, strlen(raw), &opts, safe, links, texts, nlinks, remote, version);
}

/* Writes both sanitized files. A failure leaves the plain-text reply usable. */
static int sanitize_stored(int64_t rowid, const char *ra, const char *html_path) {
    char path[4096];
    char trusted_path[4096];
    char *raw = NULL;
    char *safe = NULL;
    char *trusted = NULL;
    char **links = NULL;
    char **texts = NULL;
    char **trusted_links = NULL;
    char **trusted_texts = NULL;
    size_t nlinks = 0;
    size_t trusted_nlinks = 0;
    int remote = 0;
    int trusted_remote = 0;
    int version = 0;
    int trusted_version = 0;
    SanSave save;

    serve_cache_drop();
    if (ra == NULL || ra[0] == '\0' || rowid <= 0) {
        return -1;
    }
    if (html_path == NULL || html_path[0] == '\0' || !pav_exists(html_path)) {
        (void)write_body_file(ra, rowid, "san", NULL, NULL, 0);
        (void)write_body_file(ra, rowid, "trusted", NULL, NULL, 0);
        loaded_files_drop(ra, rowid);
        return 0;
    }
    raw = read_file_all(html_path, NULL);
    if (raw == NULL) {
        pav_log("mail", PAV_WARN, 1, "html not shown row %lld", (long long)rowid);
        return -1;
    }
    if (raw[0] == '\0') {
        free(raw);
        (void)write_body_file(ra, rowid, "san", NULL, NULL, 0);
        (void)write_body_file(ra, rowid, "trusted", NULL, NULL, 0);
        loaded_files_drop(ra, rowid);
        return 0;
    }
    if (sanitize_kind(raw, rowid, 0, 0, &safe, &links, &texts, &nlinks, &remote, &version) != 0 || safe == NULL ||
        sanitize_kind(raw, rowid, 1, 0, &trusted, &trusted_links, &trusted_texts, &trusted_nlinks, &trusted_remote,
                      &trusted_version) != 0 ||
        trusted == NULL) {
        free(raw);
        pav_sanitize_result_free(safe, links, nlinks);
        pav_sanitize_texts_free(texts, nlinks);
        pav_sanitize_result_free(trusted, trusted_links, trusted_nlinks);
        pav_sanitize_texts_free(trusted_texts, trusted_nlinks);
        pav_log("mail", PAV_WARN, 1, "sanitize failed row %lld", (long long)rowid);
        return -1;
    }
    free(raw);
    path[0] = '\0';
    trusted_path[0] = '\0';
    if (safe[0] == '\0' || write_body_file(ra, rowid, "san", safe, path, sizeof(path)) != 0 || path[0] == '\0' ||
        links_save(ra, rowid, links, texts, nlinks) != 0 || trusted[0] == '\0' ||
        write_body_file(ra, rowid, "trusted", trusted, trusted_path, sizeof(trusted_path)) != 0 ||
        trusted_path[0] == '\0') {
        pav_sanitize_result_free(safe, links, nlinks);
        pav_sanitize_texts_free(texts, nlinks);
        pav_sanitize_result_free(trusted, trusted_links, trusted_nlinks);
        pav_sanitize_texts_free(trusted_texts, trusted_nlinks);
        pav_log("mail", PAV_WARN, 1, "sanitize failed row %lld", (long long)rowid);
        return -1;
    }
    pav_sanitize_result_free(safe, links, nlinks);
    pav_sanitize_texts_free(texts, nlinks);
    pav_sanitize_result_free(trusted, trusted_links, trusted_nlinks);
    pav_sanitize_texts_free(trusted_texts, trusted_nlinks);
    memset(&save, 0, sizeof(save));
    save.rowid = rowid;
    save.path = path;
    save.has_remote = remote ? 1 : 0;
    save.version = version > 0 ? version : PAV_SANITIZER_VERSION;
    if (pav_db_call(san_save_job, &save) != 0) {
        pav_log("mail", PAV_WARN, 1, "sanitize failed row %lld", (long long)rowid);
        return -1;
    }
    (void)trusted_remote;
    (void)trusted_version;
    loaded_files_drop(ra, rowid);
    return 0;
}

/* Load sanitizes the raw HTML again with the remote addresses kept. The
   blocked file has already replaced those addresses with the pixel. */
static int open_remote_html(const MailRow *row, int trusted, char **out) {
    char *raw = NULL;
    char **links = NULL;
    char **texts = NULL;
    size_t nlinks = 0;
    int remote = 0;
    int version = 0;

    *out = NULL;
    if (row == NULL || row->html_path == NULL || row->html_path[0] == '\0' || !pav_exists(row->html_path)) {
        return 0;
    }
    raw = read_file_all(row->html_path, NULL);
    if (raw == NULL) {
        return 0;
    }
    if (sanitize_kind(raw, row->rowid, trusted, 1, out, &links, &texts, &nlinks, &remote, &version) != 0) {
        free(*out);
        *out = NULL;
    }
    free(raw);
    pav_sanitize_result_free(NULL, links, nlinks);
    pav_sanitize_texts_free(texts, nlinks);
    (void)remote;
    (void)version;
    return 0;
}

static void mail_fetch_trust(const MailRow *row, char *ca, size_t ca_n, char *origin, size_t origin_n) {
    PavJmapSession session;
    char parse_err[256];
    char user[256];
    char auth[32];
    char keyring[192];
    const char *slash;
    size_t len;

    if (ca_n > 0) {
        ca[0] = '\0';
    }
    if (origin_n > 0) {
        origin[0] = '\0';
    }
    if (row == NULL) {
        return;
    }
    (void)profile_account_copy(row->account_id, user, sizeof(user), auth, sizeof(auth), ca, ca_n, keyring,
                               sizeof(keyring));
    if (row->session_json == NULL || row->session_json[0] == '\0') {
        return;
    }
    memset(&session, 0, sizeof(session));
    if (pav_jmap_parse_session(row->session_json, strlen(row->session_json), &session, parse_err, sizeof(parse_err)) !=
            0 ||
        strncmp(session.api_url, "https://", 8) != 0 || session.api_url[8] == '\0') {
        pav_jmap_session_free(&session);
        return;
    }
    slash = strchr(session.api_url + 8, '/');
    len = slash != NULL ? (size_t)(slash - session.api_url) : strlen(session.api_url);
    if (len > 0 && len < origin_n) {
        memcpy(origin, session.api_url, len);
        origin[len] = '\0';
    }
    pav_jmap_session_free(&session);
}

void pav_body_mail_trust(const char *wire_id, char *ca, size_t ca_n, char *origin, size_t origin_n) {
    MailRow row;

    if (ca_n > 0) {
        ca[0] = '\0';
    }
    if (origin_n > 0) {
        origin[0] = '\0';
    }
    if (wire_id == NULL || wire_id[0] == '\0') {
        return;
    }
    if (load_row(wire_id, &row) != 0 || !row.found) {
        mail_row_free(&row);
        return;
    }
    mail_fetch_trust(&row, ca, ca_n, origin, origin_n);
    mail_row_free(&row);
}

/* Uses the sanitized files written at store. A missing or stale file is
   written again. A failure leaves the plain-text reply usable. */
static int prepare_html(MailRow *row, HtmlReady *ready) {
    char trusted_path[4096];
    char san_id[64];
    char san_path[4096];
    int cache_hit;
    int legacy = 0;
    json_t *cached = NULL;
    json_t *cached_texts = NULL;

    memset(ready, 0, sizeof(*ready));
    ready->links = json_array();
    ready->link_texts = json_array();
    if (ready->links == NULL || ready->link_texts == NULL) {
        return -1;
    }
    if (row->html_path == NULL || row->html_path[0] == '\0' || !pav_exists(row->html_path)) {
        return 0;
    }
    trusted_path[0] = '\0';
    cache_hit = row->san_version == PAV_SANITIZER_VERSION && row->san_path != NULL && row->san_path[0] != '\0' &&
                pav_exists(row->san_path) &&
                trusted_file_path(row->ra, row->rowid, trusted_path, sizeof(trusted_path)) == 0 &&
                trusted_path[0] != '\0' && pav_exists(trusted_path);
    if (cache_hit && (links_from_file(row->ra, row->rowid, &cached, &cached_texts, &legacy) != 0 || legacy)) {
        cache_hit = 0;
    }
    json_decref(cached);
    json_decref(cached_texts);
    cached = NULL;
    cached_texts = NULL;
    if (!cache_hit) {
        if (sanitize_stored(row->rowid, row->ra, row->html_path) != 0) {
            return 0;
        }
        free(row->san_path);
        row->san_path = NULL;
        snprintf(san_id, sizeof(san_id), "body-san:%lld", (long long)row->rowid);
        if (pav_blob_path(row->ra, san_id, san_path, sizeof(san_path)) == 0) {
            row->san_path = dup_text(san_path);
        }
        row->san_version = PAV_SANITIZER_VERSION;
        {
            PavDbRead *read = NULL;
            sqlite3_stmt *stmt = NULL;

            if (pav_db_read_begin(&read) == 0 &&
                pav_db_prepare(pav_db_read_handle(read), "body.san.flag",
                               "SELECT has_remote FROM body_cache WHERE email_rowid = ?", &stmt) == 0 &&
                pav_db_bind_int64(stmt, 1, row->rowid) == 0 && pav_db_step(stmt) == SQLITE_ROW) {
                row->has_remote = sqlite3_column_int(stmt, 0) ? 1 : 0;
            }
            if (read != NULL) {
                pav_db_read_end(read);
            }
        }
        if (trusted_file_path(row->ra, row->rowid, trusted_path, sizeof(trusted_path)) != 0) {
            trusted_path[0] = '\0';
        }
    }
    if (links_from_file(row->ra, row->rowid, &cached, &cached_texts, NULL) == 0) {
        json_decref(ready->links);
        json_decref(ready->link_texts);
        ready->links = cached;
        ready->link_texts = cached_texts;
    }
    ready->has_remote = row->has_remote ? 1 : 0;
    if (row->san_path == NULL || row->san_path[0] == '\0' || !pav_exists(row->san_path) || trusted_path[0] == '\0' ||
        !pav_exists(trusted_path)) {
        return 0;
    }
    ready->bytes = pav_file_size(row->san_path);
    if (ready->bytes < 0) {
        ready->bytes = 0;
    }
    return html_url_for(row->rowid, &ready->url);
}

static char *stamp_pane(const char *html, size_t n, const char *pane, size_t *out_n) {
    char from[96];
    char to[96];
    int from_n;
    int to_n;
    size_t count = 0;
    size_t i = 0;
    size_t extra = 0;
    size_t shrink = 0;
    size_t need;
    char *out;
    size_t w = 0;

    *out_n = 0;
    from_n = snprintf(from, sizeof(from), "pav-link://%s/", PAV_HTML_SENTINEL);
    to_n = snprintf(to, sizeof(to), "pav-link://%s/", pane);
    if (from_n < 1 || to_n < 1 || from_n >= (int)sizeof(from) || to_n >= (int)sizeof(to)) {
        return NULL;
    }
    while (i + (size_t)from_n <= n) {
        if (memcmp(html + i, from, (size_t)from_n) == 0) {
            count++;
            i += (size_t)from_n;
        } else {
            i++;
        }
    }
    if (to_n >= from_n) {
        extra = (size_t)(to_n - from_n);
    } else {
        shrink = (size_t)(from_n - to_n);
    }
    if (count > 0 && shrink > 0 && n < count * shrink) {
        return NULL;
    }
    need = n - count * shrink + count * extra;
    out = malloc(need + 1);
    if (out == NULL) {
        return NULL;
    }
    i = 0;
    while (i < n) {
        if (i + (size_t)from_n <= n && memcmp(html + i, from, (size_t)from_n) == 0) {
            memcpy(out + w, to, (size_t)to_n);
            w += (size_t)to_n;
            i += (size_t)from_n;
        } else {
            out[w++] = html[i++];
        }
    }
    out[w] = '\0';
    *out_n = w;
    return out;
}

static int pane_token_ok(const char *id) {
    size_t i;
    size_t n;

    if (id == NULL) {
        return 0;
    }
    n = strlen(id);
    if (n < 1 || n > 64) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)id[i];

        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) {
            return 0;
        }
    }
    return 1;
}

static int nav_nonce_ok(const char *nonce) {
    size_t i;

    if (nonce == NULL) {
        return 0;
    }
    for (i = 0; i < 32; i++) {
        char c = nonce[i];

        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return 0;
        }
    }
    return nonce[32] == '\0';
}

/* One static script. The letter cannot know the nonce. The JavaScript has
   no "</", so the element cannot close early. The sanitized file is itself
   a document, so the CSP and this script are written into that document.
   The iframe fills the panel. The parent scales the iframe. This script
   fills the background, centers the page, and draws the bars. Tooltips and
   bars are spliced in from the strings below. */
static const char k_nav_script_fmt[] =
    "<script nonce=\"%s\">(function(){"
    "var view={zoom:1,shell:1,scrollbars:1,track:\"#140a0a\",thumb:\"#6a3030\",arrow:\"#c8a0a0\",radius:\"4px\",up:\"\",down:\"\",left:\"\",right:\"\",fg:\"#ffffff\",bg:\"#000000\"};"
    "function num(v,d){v=Number(v);return isFinite(v)&&v>0?v:d;}"
    "function safeColor(s,d){return typeof s===\"string\"&&s.length>0&&s.length<64&&/^[#a-zA-Z0-9(),.%%\\s-]+$/.test(s)?s:d;}"
    "function safeIcon(s){return typeof s===\"string\"&&s.length>0&&s.length<8000&&s.charAt(0)===\"<\"&&s.toLowerCase().indexOf(\"script\")<0?s:\"\";}"
    "function thick(){var z=num(view.zoom,1),t=Math.round(14*num(view.scrollbars,1)/z);return t<1?1:t;}"
    "function applyView(data){"
    "view.zoom=num(data.zoom,view.zoom);view.shell=num(data.shell,view.shell);view.scrollbars=num(data.scrollbars,view.scrollbars);"
    "view.track=safeColor(data.track,view.track);view.thumb=safeColor(data.thumb,view.thumb);"
    "view.arrow=safeColor(data.arrow,view.arrow);view.radius=safeColor(data.radius,view.radius);"
    "view.up=safeIcon(data.up);view.down=safeIcon(data.down);view.left=safeIcon(data.left);view.right=safeIcon(data.right);"
    "view.fg=safeColor(data.fg,view.fg);view.bg=safeColor(data.bg,view.bg);"
    "try{if(typeof applyTheme===\"function\")applyTheme();"
    "if(typeof layoutNeeded!==\"function\"||layoutNeeded()){hideNative();fillBg();if(typeof insetSides===\"function\")insetSides();else centerPage();}"
    "if(typeof paintBars===\"function\")paintBars();}catch(e){}}"
    "document.addEventListener(\"click\",function(e){"
    "var n=e.target;"
    "while(n&&!(n.nodeType===1&&n.tagName&&n.tagName.toUpperCase()===\"A\"))n=n.parentNode;"
    "if(!n||!n.getAttribute)return;"
    "var h=n.getAttribute(\"href\")||\"\";"
    "if(h.charAt(0)!==\"#\"||h.length<2)return;"
    "e.preventDefault();"
    "var t=document.getElementById(h.slice(1));"
    "if(t&&t.scrollIntoView)t.scrollIntoView();"
    "},true);"
    "window.addEventListener(\"wheel\",function(e){"
    "if(!e.ctrlKey)return;"
    "e.preventDefault();"
    "var steps=0;"
    "if(e.deltaMode!==0)steps=e.deltaY>0?1:-1;"
    "else if(Math.abs(e.deltaY)>=40)steps=e.deltaY>0?1:-1;"
    "if(!steps)return;"
    "parent.postMessage({pav:\"view\",kind:\"zoom\",steps:steps},\"*\");"
    "},{capture:true,passive:false});"
    "window.addEventListener(\"message\",function(event){"
    "var data=event.data;"
    "if(!data||typeof data!==\"object\"||data.pav!==\"view\")return;"
    "if(event.source!==parent)return;"
    "if(data.kind===\"print\"){try{window.print();}catch(e){}return;}"
    "if(data.kind!==\"view\")return;"
    "applyView(data);"
    "});"
    "window.addEventListener(\"resize\",function(){if(typeof layoutNeeded!==\"function\"||layoutNeeded()){if(typeof insetSides===\"function\")insetSides();else centerPage();}if(typeof paintBars===\"function\")paintBars();});"
    "window.addEventListener(\"scroll\",function(){if(typeof paintBars===\"function\")paintBars();},true);"
    "function ready(){try{if(typeof applyTheme===\"function\")applyTheme();"
    "if(typeof layoutNeeded!==\"function\"||layoutNeeded()){hideNative();fillBg();if(typeof insetSides===\"function\")insetSides();}}catch(e){}"
    "parent.postMessage({pav:\"view\",kind:\"ready\"},\"*\");}"
    "})();</script>";

/* Hide the native bar, fill the ground, and center. Kept apart so each
   literal stays under the 4095-byte ISO C99 limit. No "</", so the element
   cannot close early. */
static const char k_nav_fill_js[] =
    "function hideNative(){"
    "var st=document.getElementById(\"pav-view-css\"),css=\"html,body{scrollbar-width:none}html::-webkit-scrollbar,body::-webkit-scrollbar{width:0;height:0;display:none}\";"
    "if(!st){st=document.createElement(\"style\");st.id=\"pav-view-css\";document.documentElement.appendChild(st);}"
    "if(st.textContent!==css)st.textContent=css;if(document.documentElement.style.overflow!==\"auto\")document.documentElement.style.overflow=\"auto\";}"
    "function fillBg(){"
    "var html=document.documentElement,body=document.body,bg;if(!html||!body)return;"
    "if(typeof insetSides!==\"function\"){"
    "bg=getComputedStyle(body).backgroundColor;"
    "if(!bg||bg===\"transparent\"||bg===\"rgba(0, 0, 0, 0)\")bg=getComputedStyle(html).backgroundColor;"
    "if(bg&&bg!==\"transparent\"&&bg!==\"rgba(0, 0, 0, 0)\"&&html.style.background!==bg)html.style.background=bg;}"
    "if(html.style.minHeight!==\"100%\")html.style.minHeight=\"100%\";if(body.style.minHeight!==\"100%\")body.style.minHeight=\"100%\";}"
    "function centerPage(){"
    "var html=document.documentElement,body=document.body;if(!html||!body||!body.getBoundingClientRect)return;"
    "if(body.style.marginLeft!==\"0\")body.style.marginLeft=\"0\";if(body.style.marginRight!==\"0\")body.style.marginRight=\"0\";"
    "var iw=html.clientWidth||0,bw=body.getBoundingClientRect().width||0;"
    "if(iw>0&&bw>0&&bw+1<iw){var m=(iw-bw)/2,px=m+\"px\";if(body.style.marginLeft!==px)body.style.marginLeft=px;if(body.style.marginRight!==px)body.style.marginRight=px;}}";

/* Link hover for the reader footer. Kept apart so each literal stays under
   the 4095-byte ISO C99 limit. No "</", so the element cannot close early. */
static const char k_nav_hover_js[] =
    "function linkOf(n){while(n&&!(n.nodeType===1&&n.tagName&&n.tagName.toUpperCase()===\"A\"))n=n.parentNode;"
    "return n&&n.nodeType===1?n:null;}"
    "document.addEventListener(\"mouseover\",function(e){var n=linkOf(e.target);if(!n||!n.getAttribute)return;"
    "var h=n.getAttribute(\"href\")||\"\";if(h.length>2048)h=h.slice(0,2048);"
    "parent.postMessage({pav:\"view\",kind:\"hover\",href:h},\"*\");},true);"
    "document.addEventListener(\"mouseout\",function(e){var n=linkOf(e.target);if(!n)return;"
    "var r=linkOf(e.relatedTarget);if(r===n)return;"
    "parent.postMessage({pav:\"view\",kind:\"hover\",href:\"\"},\"*\");},true);";

/* Tooltip listeners, kept in a second string so each literal stays under
   the 4095-byte ISO C99 limit. No "</", so the element cannot close early. */
static const char k_nav_tip_js[] =
    "function tipOf(n){while(n&&n.nodeType===1){var t=n.getAttribute&&n.getAttribute(\"data-pav-tip\");"
    "if(t)return t;n=n.parentNode;}return \"\";}"
    "var tipBox=null;"
    "function placeTip(e){var t=tipOf(e.target);if(!t){if(tipBox)tipBox.style.display=\"none\";return;}"
    "if(!tipBox){tipBox=document.createElement(\"div\");tipBox.setAttribute(\"data-pav-tipbox\",\"1\");"
    "tipBox.style.cssText=\"position:fixed;left:0;top:0;z-index:2147483647;pointer-events:none;"
    "background:rgba(0,0,0,.82);color:#fff;padding:4px 8px;border-radius:4px;"
    "font:12px/1.3 system-ui,sans-serif;max-width:320px;white-space:pre-line;"
    "box-shadow:0 2px 8px rgba(0,0,0,.35)\";document.body.appendChild(tipBox);}"
    "tipBox.textContent=t;tipBox.style.display=\"block\";"
    "tipBox.style.left=(e.clientX+12)+\"px\";tipBox.style.top=(e.clientY+16)+\"px\";}"
    "document.addEventListener(\"mouseover\",placeTip,true);"
    "document.addEventListener(\"mousemove\",function(e){if(tipBox&&tipBox.style.display!==\"none\")placeTip(e);},true);"
    "document.addEventListener(\"mouseout\",function(e){if(!tipBox)return;var t=tipOf(e.target);if(!t)return;"
    "var r=e.relatedTarget;if(r&&tipOf(r))return;tipBox.style.display=\"none\";},true);";

/* Bars stay outside the letter zoom. Each literal stays under 4095 bytes. */
static const char k_nav_bar_js[] =
    "var barY=null,barX=null,drag=null;"
    "function iconHtml(s){return s||\"\";}"
    "function makeBar(axis){"
    "var bar=document.createElement(\"div\");bar.setAttribute(\"data-pav-bar\",axis);"
    "bar.style.cssText=\"position:fixed;z-index:2147483646;display:none;box-sizing:border-box;\";"
    "var a1=document.createElement(\"button\");a1.type=\"button\";a1.setAttribute(\"data-dir\",axis===\"y\"?\"up\":\"left\");"
    "var a2=document.createElement(\"button\");a2.type=\"button\";a2.setAttribute(\"data-dir\",axis===\"y\"?\"down\":\"right\");"
    "var track=document.createElement(\"div\");track.setAttribute(\"data-track\",\"1\");"
    "var thumb=document.createElement(\"div\");thumb.setAttribute(\"data-thumb\",\"1\");"
    "track.appendChild(thumb);bar.appendChild(a1);bar.appendChild(track);bar.appendChild(a2);"
    "document.documentElement.appendChild(bar);return bar;}"
    "function paintOne(bar,axis){"
    "if(!bar)return;"
    "var html=document.documentElement,t=thick();"
    "var client=axis===\"y\"?(html.clientHeight||0):(html.clientWidth||0);"
    "var scroll=axis===\"y\"?(html.scrollHeight||0):(html.scrollWidth||0);"
    "if(!(scroll>client+1)){bar.style.display=\"none\";return;}"
    "bar.style.display=\"flex\";bar.style.background=view.track;"
    "if(axis===\"y\"){bar.style.top=\"0\";bar.style.right=\"0\";bar.style.bottom=\"0\";bar.style.width=t+\"px\";bar.style.flexDirection=\"column\";}"
    "else{bar.style.left=\"0\";bar.style.right=(barY&&barY.style.display!==\"none\"?t:0)+\"px\";bar.style.bottom=\"0\";bar.style.height=t+\"px\";bar.style.flexDirection=\"row\";}"
    "var a1=bar.children[0],track=bar.children[1],a2=bar.children[2],thumb=track.firstChild;"
    "a1.style.cssText=a2.style.cssText=\"width:\"+t+\"px;height:\"+t+\"px;padding:0;border:0;background:transparent;color:\"+view.arrow+\";display:flex;align-items:center;justify-content:center;\";"
    "a1.innerHTML=iconHtml(axis===\"y\"?view.up:view.left);a2.innerHTML=iconHtml(axis===\"y\"?view.down:view.right);"
    "track.style.cssText=\"flex:1;position:relative;background:\"+view.track+\";\";"
    "var travel=axis===\"y\"?(track.clientHeight||0):(track.clientWidth||0);"
    "var size=Math.max(t*1.5,travel*client/scroll);if(size>travel)size=travel;"
    "var max=scroll-client,pos=axis===\"y\"?(html.scrollTop||window.scrollY||0):(html.scrollLeft||window.scrollX||0);"
    "var off=max>0?(travel-size)*pos/max:0;"
    "thumb.style.cssText=\"position:absolute;background:\"+view.thumb+\";border-radius:\"+view.radius+\";\"+"
    "(axis===\"y\"?(\"left:0;right:0;height:\"+size+\"px;top:\"+off+\"px;\"):(\"top:0;bottom:0;width:\"+size+\"px;left:\"+off+\"px;\"));}"
    "function paintBars(){"
    "if(!barY)barY=makeBar(\"y\");if(!barX)barX=makeBar(\"x\");"
    "paintOne(barY,\"y\");paintOne(barX,\"x\");}"
    "function stepBar(dir){"
    "var html=document.documentElement,t=thick();"
    "if(dir===\"up\")html.scrollTop-=Math.max(16,t*3);"
    "else if(dir===\"down\")html.scrollTop+=Math.max(16,t*3);"
    "else if(dir===\"left\")html.scrollLeft-=Math.max(16,Math.round((html.clientWidth||0)/10));"
    "else if(dir===\"right\")html.scrollLeft+=Math.max(16,Math.round((html.clientWidth||0)/10));"
    "paintBars();}"
    "document.addEventListener(\"click\",function(e){"
    "var n=e.target;while(n&&n.nodeType===1&&!n.getAttribute(\"data-dir\"))n=n.parentNode;"
    "if(!n||!n.getAttribute)return;var dir=n.getAttribute(\"data-dir\");if(!dir)return;"
    "e.preventDefault();stepBar(dir);},true);"
    "document.addEventListener(\"pointerup\",function(){drag=null;},true);";

/* Uncentered letters take the same left and right inset as the top gap.
   A side closer than 5px to the frame is raised to 5px. A later view or
   resize lays out again only when the theme or the frame width changed. */
static const char k_nav_inset_js[] =
    "var laid=0,laidFg=\"\",laidBg=\"\",laidW=-1;"
    "function layoutNeeded(){"
    "var html=document.documentElement,w=html&&html.clientWidth||0;"
    "if(laid&&laidFg===view.fg&&laidBg===view.bg&&laidW===w)return 0;"
    "laid=1;laidFg=view.fg;laidBg=view.bg;laidW=w;return 1;}"
    "function skipKid(el){"
    "return el.getAttribute&&(el.getAttribute(\"data-pav-bar\")||el.getAttribute(\"data-pav-tipbox\"));}"
    "function topGap(){"
    "var html=document.documentElement,body=document.body,origin=0,min=null,i,el,r,n,kids;"
    "if(!html||!body||!body.getBoundingClientRect)return 0;"
    "origin=html.getBoundingClientRect().top||0;kids=body.children;"
    "if(kids){for(i=0;i<kids.length;i++){el=kids[i];"
    "if(!el.getBoundingClientRect||skipKid(el))continue;"
    "r=el.getBoundingClientRect();if(!(r.width>0||r.height>0))continue;"
    "n=r.top-origin;if(n<0)n=0;if(min===null||n<min)min=n;}}"
    "if(min===null){n=(body.getBoundingClientRect().top||0)-origin;min=n>0?n:0;}"
    "return min;}"
    "function edgeGaps(){"
    "var html=document.documentElement,body=document.body,hr,i,el,r,kids,scrollY,docH;"
    "var top=null,left=null,right=null,bottom=null,n;"
    "if(!html||!body||!body.getBoundingClientRect)return {top:0,left:0,right:0,bottom:0};"
    "hr=html.getBoundingClientRect();scrollY=html.scrollTop||0;"
    "docH=Math.max(html.scrollHeight||0,body.scrollHeight||0,html.clientHeight||0);kids=body.children;"
    "if(kids){for(i=0;i<kids.length;i++){el=kids[i];"
    "if(!el.getBoundingClientRect||skipKid(el))continue;"
    "r=el.getBoundingClientRect();if(!(r.width>0||r.height>0))continue;"
    "n=r.top-(hr.top||0);if(n<0)n=0;if(top===null||n<top)top=n;"
    "n=r.left-(hr.left||0);if(n<0)n=0;if(left===null||n<left)left=n;"
    "n=(html.clientWidth||hr.width||0)-(r.right-(hr.left||0));if(n<0)n=0;if(right===null||n<right)right=n;"
    "n=docH-(r.bottom-(hr.top||0)+scrollY);if(n<0)n=0;if(bottom===null||n<bottom)bottom=n;}}"
    "return {top:top===null?0:top,left:left===null?0:left,right:right===null?0:right,bottom:bottom===null?0:bottom};}";

/* Padding writes for the reading-frame inset. Kept apart so each literal
   stays under the 4095-byte ISO C99 limit. */
static const char k_nav_pad_js[] =
    "function clearInset(){"
    "var body=document.body;if(!body||body.getAttribute(\"data-pav-inset\")!==\"1\")return;"
    "body.style.paddingLeft=body.getAttribute(\"data-pav-pl\")||\"\";"
    "body.style.paddingRight=body.getAttribute(\"data-pav-pr\")||\"\";"
    "body.style.paddingTop=body.getAttribute(\"data-pav-pt\")||\"\";"
    "body.style.paddingBottom=body.getAttribute(\"data-pav-pb\")||\"\";"
    "body.style.boxSizing=body.getAttribute(\"data-pav-bs\")||\"\";"
    "body.removeAttribute(\"data-pav-inset\");}"
    "function markInset(body){"
    "if(body.getAttribute(\"data-pav-inset\")===\"1\")return;"
    "body.setAttribute(\"data-pav-pl\",body.style.paddingLeft||\"\");"
    "body.setAttribute(\"data-pav-pr\",body.style.paddingRight||\"\");"
    "body.setAttribute(\"data-pav-pt\",body.style.paddingTop||\"\");"
    "body.setAttribute(\"data-pav-pb\",body.style.paddingBottom||\"\");"
    "body.setAttribute(\"data-pav-bs\",body.style.boxSizing||\"\");"
    "body.setAttribute(\"data-pav-inset\",\"1\");"
    "body.style.boxSizing=\"border-box\";}"
    "function addPad(body,side,amount){"
    "var cs,cur;if(!(amount>0))return;markInset(body);"
    "cs=getComputedStyle(body);cur=parseFloat(cs[\"padding\"+side])||0;"
    "body.style[\"padding\"+side]=(cur+amount)+\"px\";}"
    "function insetSides(){"
    "var html=document.documentElement,body=document.body,gap,edges,min=5,iw,bw,m=0,cs,bg;"
    "var baseL,baseR,baseT,baseB,padL=0,padR=0,padT=0,padB=0,left,right,top,bottom;"
    "if(!html||!body)return;clearInset();"
    "if(body.style.marginLeft!==\"0\")body.style.marginLeft=\"0\";"
    "if(body.style.marginRight!==\"0\")body.style.marginRight=\"0\";"
    "bg=getComputedStyle(body).backgroundColor;"
    "if(!bg||bg===\"transparent\"||bg===\"rgba(0, 0, 0, 0)\")bg=getComputedStyle(html).backgroundColor;"
    "iw=html.clientWidth||0;bw=body.getBoundingClientRect?(body.getBoundingClientRect().width||0):0;"
    "gap=topGap();edges=edgeGaps();cs=getComputedStyle(body);"
    "baseL=parseFloat(cs.paddingLeft)||0;baseR=parseFloat(cs.paddingRight)||0;"
    "baseT=parseFloat(cs.paddingTop)||0;baseB=parseFloat(cs.paddingBottom)||0;"
    "left=edges.left;right=edges.right;top=edges.top;bottom=edges.bottom;"
    "if(iw>0&&bw>0&&bw+1<iw){m=(iw-bw)/2;left+=m;right+=m;}"
    "else if(gap>0){padL+=gap;padR+=gap;left+=gap;right+=gap;}"
    "if(top<min)padT+=min-top;if(left<min)padL+=min-left;"
    "if(right<min)padR+=min-right;if(bottom<min)padB+=min-bottom;"
    "if(bg&&bg!==\"transparent\"&&bg!==\"rgba(0, 0, 0, 0)\"&&html.style.background!==bg)html.style.background=bg;"
    "if(m>0){if(body.style.marginLeft!==m+\"px\")body.style.marginLeft=m+\"px\";"
    "if(body.style.marginRight!==m+\"px\")body.style.marginRight=m+\"px\";}"
    "if(padL||padR||padT||padB){markInset(body);"
    "if(padL)body.style.paddingLeft=(baseL+padL)+\"px\";if(padR)body.style.paddingRight=(baseR+padR)+\"px\";"
    "if(padT)body.style.paddingTop=(baseT+padT)+\"px\";if(padB)body.style.paddingBottom=(baseB+padB)+\"px\";}}";

/* Default message color and ground. Written first so a letter that set its
   own still wins. Print stays inside this script. */
static const char k_nav_theme_js[] =
    "function applyTheme(){"
    "var st=document.getElementById(\"pav-msg-theme\");"
    "var head=document.head||document.documentElement;"
    "if(!st){st=document.createElement(\"style\");st.id=\"pav-msg-theme\";"
    "if(head.firstChild)head.insertBefore(st,head.firstChild);else head.appendChild(st);}"
    "var css=\"html,body{color:\"+view.fg+\";background:\"+view.bg+\"}\";"
    "if(st.textContent!==css)st.textContent=css;}"
    "try{applyTheme();}catch(e){}";

static const char k_nav_drag_js[] =
    "document.addEventListener(\"pointerdown\",function(e){"
    "var n=e.target;if(!n||!n.getAttribute||n.getAttribute(\"data-thumb\")!==\"1\")return;"
    "var bar=n.parentNode&&n.parentNode.parentNode;if(!bar)return;"
    "drag={axis:bar.getAttribute(\"data-pav-bar\"),start:0,pos:0};"
    "drag.start=drag.axis===\"x\"?e.clientX:e.clientY;"
    "var html=document.documentElement;"
    "drag.pos=drag.axis===\"y\"?(html.scrollTop||0):(html.scrollLeft||0);"
    "e.preventDefault();},true);"
    "document.addEventListener(\"pointermove\",function(e){"
    "if(!drag)return;var html=document.documentElement;"
    "var bar=drag.axis===\"y\"?barY:barX;if(!bar)return;"
    "var track=bar.children[1],thumb=track.firstChild;"
    "var client=drag.axis===\"y\"?(html.clientHeight||0):(html.clientWidth||0);"
    "var scroll=drag.axis===\"y\"?(html.scrollHeight||0):(html.scrollWidth||0);"
    "var travel=drag.axis===\"y\"?(track.clientHeight||0):(track.clientWidth||0);"
    "var size=drag.axis===\"y\"?(thumb.offsetHeight||0):(thumb.offsetWidth||0);"
    "var delta=(drag.axis===\"y\"?e.clientY:e.clientX)-drag.start;"
    "var max=scroll-client,span=travel-size;"
    "var next=drag.pos+(span>0?delta*max/span:0);"
    "if(drag.axis===\"y\")html.scrollTop=next;else html.scrollLeft=next;"
    "paintBars();},true);"
    "document.addEventListener(\"click\",function(e){"
    "var n=e.target;if(!n||!n.getAttribute||n.getAttribute(\"data-track\")!==\"1\")return;"
    "var bar=n.parentNode;if(!bar)return;var axis=bar.getAttribute(\"data-pav-bar\");"
    "var html=document.documentElement,track=n,rect=track.getBoundingClientRect();"
    "var client=axis===\"y\"?(html.clientHeight||0):(html.clientWidth||0);"
    "var scroll=axis===\"y\"?(html.scrollHeight||0):(html.scrollWidth||0);"
    "var frac=axis===\"y\"?((e.clientY-rect.top)/(rect.height||1)):((e.clientX-rect.left)/(rect.width||1));"
    "if(frac<0)frac=0;if(frac>1)frac=1;"
    "if(axis===\"y\")html.scrollTop=frac*(scroll-client);else html.scrollLeft=frac*(scroll-client);"
    "paintBars();},true);";

static const char *find_ci(const char *s, size_t n, const char *needle) {
    size_t m = strlen(needle);
    size_t i;

    if (s == NULL || needle == NULL || m == 0 || n < m) {
        return NULL;
    }
    for (i = 0; i + m <= n; i++) {
        size_t k;

        for (k = 0; k < m; k++) {
            unsigned char a = (unsigned char)s[i + k];
            unsigned char b = (unsigned char)needle[k];

            if (a >= 'A' && a <= 'Z') {
                a = (unsigned char)(a - 'A' + 'a');
            }
            if (b >= 'A' && b <= 'Z') {
                b = (unsigned char)(b - 'A' + 'a');
            }
            if (a != b) {
                break;
            }
        }
        if (k == m) {
            return s + i;
        }
    }
    return NULL;
}

static const char *after_open_tag(const char *s, size_t n, const char *name) {
    const char *at = find_ci(s, n, name);
    const char *end;

    if (at == NULL) {
        return NULL;
    }
    end = memchr(at, '>', n - (size_t)(at - s));
    return end != NULL ? end + 1 : NULL;
}

/* Write the CSP, the base style, and the nonce script into the letter's own
   document. A fragment with no html element is wrapped, the old path. */
static char *serve_document(const char *stamped, size_t stamped_n, const char *script, int script_n,
                            const char *meta_script, size_t *out_n) {
    static const char prefix_open[] =
        "<!DOCTYPE html><html><head><meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; ";
    static const char prefix_tail[] =
        "img-src pav-cid: pav-blob: data:; style-src 'unsafe-inline'; font-src data:; frame-src pav-link:\"><style>"
        "body{margin:0;font:16px/1.45 \"Vanadium Sans\",system-ui,sans-serif}"
        "img{max-width:100%;height:auto}</style></head><body>";
    static const char suffix[] = "</body></html>";
    static const char head_open[] = "<head>";
    static const char head_close[] = "</head>";
    char meta[320];
    char bits[640];
    int meta_n;
    int bits_n;
    const char *head_at;
    const char *body_at;
    const char *html_at;
    size_t insert_head;
    size_t insert_script;
    size_t doc_n;
    char *doc;
    char *at;
    int wrap = 0;

    *out_n = 0;
    meta_n = snprintf(meta, sizeof(meta),
                      "<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; %s"
                      "img-src pav-cid: pav-blob: data:; style-src 'unsafe-inline'; font-src data:; frame-src pav-link:\">",
                      meta_script != NULL ? meta_script : "");
    bits_n = snprintf(bits, sizeof(bits),
                      "%s<style>body{margin:0;font:16px/1.45 \"Vanadium Sans\",system-ui,sans-serif}"
                      "img{max-width:100%%;height:auto}</style>",
                      meta_n > 0 ? meta : "");
    if (meta_n < 0 || (size_t)meta_n >= sizeof(meta) || bits_n < 0 || (size_t)bits_n >= sizeof(bits)) {
        return NULL;
    }
    {
        const char *head_open_end = after_open_tag(stamped, stamped_n, "<head");
        const char *head_close = find_ci(stamped, stamped_n, "</head>");

        /* Insert after <head>, so the letter's own rules follow the fallback. */
        head_at = head_open_end != NULL ? head_open_end : head_close;
    }
    html_at = find_ci(stamped, stamped_n, "<html");
    if (head_at == NULL && html_at == NULL) {
        wrap = 1;
    }
    if (wrap) {
        size_t open_n = strlen(prefix_open);
        size_t meta_script_n = meta_script != NULL ? strlen(meta_script) : 0;
        size_t tail_n = strlen(prefix_tail);
        size_t suffix_n = strlen(suffix);

        doc_n = open_n + meta_script_n + tail_n + (size_t)(script_n > 0 ? script_n : 0) + stamped_n + suffix_n;
        doc = malloc(doc_n + 1);
        if (doc == NULL) {
            return NULL;
        }
        at = doc;
        memcpy(at, prefix_open, open_n);
        at += open_n;
        if (meta_script_n > 0) {
            memcpy(at, meta_script, meta_script_n);
            at += meta_script_n;
        }
        memcpy(at, prefix_tail, tail_n);
        at += tail_n;
        if (script_n > 0 && script != NULL) {
            memcpy(at, script, (size_t)script_n);
            at += script_n;
        }
        memcpy(at, stamped, stamped_n);
        at += stamped_n;
        memcpy(at, suffix, suffix_n + 1);
        *out_n = doc_n;
        return doc;
    }
    /* The fallback style sits at the start of the head, so the letter's own
       font, color, and background win. */
    if (head_at != NULL) {
        insert_head = (size_t)(head_at - stamped);
    } else {
        insert_head = 0;
    }
    body_at = find_ci(stamped, stamped_n, "</body>");
    if (body_at == NULL) {
        body_at = find_ci(stamped, stamped_n, "</html>");
    }
    insert_script = body_at != NULL ? (size_t)(body_at - stamped) : stamped_n;
    doc_n = stamped_n + (size_t)bits_n + (head_at == NULL ? strlen(head_open) + strlen(head_close) : 0) +
            (size_t)(script_n > 0 ? script_n : 0);
    doc = malloc(doc_n + 1);
    if (doc == NULL) {
        return NULL;
    }
    at = doc;
    if (head_at == NULL) {
        const char *html_end = after_open_tag(stamped, stamped_n, "<html");
        size_t lead = html_end != NULL ? (size_t)(html_end - stamped) : 0;

        memcpy(at, stamped, lead);
        at += lead;
        memcpy(at, head_open, strlen(head_open));
        at += strlen(head_open);
        memcpy(at, bits, (size_t)bits_n);
        at += bits_n;
        memcpy(at, head_close, strlen(head_close));
        at += strlen(head_close);
        if (insert_script < lead) {
            insert_script = lead;
        }
        memcpy(at, stamped + lead, insert_script - lead);
        at += insert_script - lead;
        if (script_n > 0 && script != NULL) {
            memcpy(at, script, (size_t)script_n);
            at += script_n;
        }
        memcpy(at, stamped + insert_script, stamped_n - insert_script);
        at += stamped_n - insert_script;
    } else {
        memcpy(at, stamped, insert_head);
        at += insert_head;
        memcpy(at, bits, (size_t)bits_n);
        at += bits_n;
        if (insert_script < insert_head) {
            insert_script = insert_head;
        }
        memcpy(at, stamped + insert_head, insert_script - insert_head);
        at += insert_script - insert_head;
        if (script_n > 0 && script != NULL) {
            memcpy(at, script, (size_t)script_n);
            at += script_n;
        }
        memcpy(at, stamped + insert_script, stamped_n - insert_script);
        at += stamped_n - insert_script;
    }
    *at = '\0';
    *out_n = (size_t)(at - doc);
    return doc;
}

static int email_ra(int64_t rowid, char *ra, size_t ra_n) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    const char *text;

    if (rowid <= 0 || ra == NULL || ra_n == 0 || pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "body.ra", "SELECT ra_id FROM email WHERE rowid = ?", &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, rowid) != 0 || pav_db_step(stmt) != SQLITE_ROW) {
        pav_db_read_end(read);
        return 1;
    }
    text = (const char *)sqlite3_column_text(stmt, 0);
    copy_fit(ra, ra_n, text != NULL ? text : "");
    pav_db_read_end(read);
    return ra[0] != '\0' ? 0 : 1;
}

static int read_named_blob(const char *ra, const char *id, char **out, size_t *out_n) {
    char path[4096];

    *out = NULL;
    if (out_n != NULL) {
        *out_n = 0;
    }
    if (pav_blob_path(ra, id, path, sizeof(path)) != 0 || !pav_exists(path)) {
        return 1;
    }
    *out = read_file_all(path, out_n);
    return *out != NULL ? 0 : -1;
}

static char *pretty_skel(const char *raw) {
    json_error_t jerr;
    json_t *parsed;
    char *pretty;

    if (raw == NULL || raw[0] == '\0') {
        return dup_text("");
    }
    parsed = json_loads(raw, 0, &jerr);
    if (parsed == NULL) {
        return dup_text(raw);
    }
    pretty = json_dumps(parsed, JSON_INDENT(2));
    json_decref(parsed);
    return pretty != NULL ? pretty : dup_text(raw);
}

/* Header and Source are text. They are not the sanitized letter. */
static int serve_text_pane(int64_t email_rowid, const char *pane, char **out, size_t *out_n) {
    char ra[256];
    char id[64];
    char *head = NULL;
    char *skel = NULL;
    char *pretty = NULL;
    char *html = NULL;
    char path[4096];
    size_t head_n = 0;
    size_t html_n = 0;
    size_t pretty_n;
    char *doc;
    int rc;

    *out = NULL;
    *out_n = 0;
    rc = email_ra(email_rowid, ra, sizeof(ra));
    if (rc != 0) {
        return rc < 0 ? -1 : 1;
    }
    if (strcmp(pane, "source") == 0) {
        PavDbRead *read = NULL;
        sqlite3_stmt *stmt = NULL;
        const char *stored;

        if (pav_db_read_begin(&read) != 0) {
            return -1;
        }
        if (pav_db_prepare(pav_db_read_handle(read), "body.html.raw",
                           "SELECT html_raw_path FROM body_cache WHERE email_rowid = ?", &stmt) != 0 ||
            pav_db_bind_int64(stmt, 1, email_rowid) != 0 || pav_db_step(stmt) != SQLITE_ROW) {
            pav_db_read_end(read);
            return 1;
        }
        stored = (const char *)sqlite3_column_text(stmt, 0);
        copy_fit(path, sizeof(path), stored != NULL ? stored : "");
        pav_db_read_end(read);
        if (path[0] == '\0' || !pav_exists(path)) {
            return 1;
        }
        html = read_file_all(path, &html_n);
        if (html == NULL) {
            return -1;
        }
        *out = html;
        *out_n = html_n;
        return 0;
    }
    snprintf(id, sizeof(id), "body-head:%lld", (long long)email_rowid);
    rc = read_named_blob(ra, id, &head, &head_n);
    if (rc != 0) {
        return rc;
    }
    snprintf(id, sizeof(id), "body-skel:%lld", (long long)email_rowid);
    if (read_named_blob(ra, id, &skel, NULL) == 0 && skel != NULL) {
        pretty = pretty_skel(skel);
        free(skel);
    } else {
        pretty = dup_text("");
    }
    if (pretty == NULL) {
        free(head);
        return -1;
    }
    pretty_n = strlen(pretty);
    doc = malloc(head_n + pretty_n + 3);
    if (doc == NULL) {
        free(head);
        free(pretty);
        return -1;
    }
    memcpy(doc, head, head_n);
    doc[head_n] = '\n';
    doc[head_n + 1] = '\n';
    memcpy(doc + head_n + 2, pretty, pretty_n);
    doc[head_n + 2 + pretty_n] = '\0';
    free(head);
    free(pretty);
    *out = doc;
    *out_n = head_n + 2 + pretty_n;
    return 0;
}

int pav_html_serve(int64_t email_rowid, const char *pane, const char *script_nonce, int print, char **out,
                  size_t *out_n) {
    char meta_script[80];
    char *script = NULL;
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    char *path = NULL;
    char *file = NULL;
    char *stamped = NULL;
    char *doc = NULL;
    size_t file_n = 0;
    size_t stamped_n = 0;
    size_t doc_n;
    int script_n = 0;
    static const char sql[] =
        "SELECT b.html_sanitized_path, e.ra_id FROM body_cache b "
        "JOIN email e ON e.rowid = b.email_rowid WHERE b.email_rowid = ?";
    int view_trusted = 0;
    int view_allow = 0;
    int slot = 0;
    char *ra = NULL;

    if (out == NULL || out_n == NULL) {
        return -1;
    }
    *out = NULL;
    *out_n = 0;
    if (pane != NULL && (strcmp(pane, "header") == 0 || strcmp(pane, "source") == 0)) {
        if (script_nonce != NULL) {
            return 1;
        }
        return serve_text_pane(email_rowid, pane, out, out_n);
    }
    meta_script[0] = '\0';
    if (script_nonce != NULL) {
        int meta_n;

        if (!nav_nonce_ok(script_nonce)) {
            return 1;
        }
        meta_n = snprintf(meta_script, sizeof(meta_script), "script-src 'nonce-%s'; ", script_nonce);
        {
            static const char k_nav_ready_js[] =
                "if(document.readyState!==\"loading\")ready();else document.addEventListener(\"DOMContentLoaded\",ready);"
                "window.addEventListener(\"load\",function(){try{if(typeof paintBars===\"function\")paintBars();}catch(e){}});";
            size_t extra = strlen(k_nav_fill_js) + strlen(k_nav_hover_js) + strlen(k_nav_tip_js) +
                           strlen(k_nav_bar_js) + strlen(k_nav_inset_js) + strlen(k_nav_pad_js) +
                           strlen(k_nav_theme_js) + strlen(k_nav_drag_js) + strlen(k_nav_ready_js);
            size_t cap = strlen(k_nav_script_fmt) + extra + 32;
            char *end;
            size_t at = 0;

            script = malloc(cap);
            if (script == NULL) {
                return -1;
            }
            script_n = snprintf(script, cap, k_nav_script_fmt, script_nonce);
            if (meta_n < 0 || (size_t)meta_n >= sizeof(meta_script) || script_n < 0 || (size_t)script_n >= cap) {
                free(script);
                return -1;
            }
            end = strstr(script, "})();</script>");
            if (end == NULL || (size_t)script_n + extra >= cap) {
                free(script);
                return -1;
            }
            memmove(end + extra, end, strlen(end) + 1);
            memcpy(end + at, k_nav_fill_js, strlen(k_nav_fill_js));
            at += strlen(k_nav_fill_js);
            memcpy(end + at, k_nav_hover_js, strlen(k_nav_hover_js));
            at += strlen(k_nav_hover_js);
            memcpy(end + at, k_nav_tip_js, strlen(k_nav_tip_js));
            at += strlen(k_nav_tip_js);
            memcpy(end + at, k_nav_bar_js, strlen(k_nav_bar_js));
            at += strlen(k_nav_bar_js);
            memcpy(end + at, k_nav_inset_js, strlen(k_nav_inset_js));
            at += strlen(k_nav_inset_js);
            memcpy(end + at, k_nav_pad_js, strlen(k_nav_pad_js));
            at += strlen(k_nav_pad_js);
            memcpy(end + at, k_nav_theme_js, strlen(k_nav_theme_js));
            at += strlen(k_nav_theme_js);
            memcpy(end + at, k_nav_drag_js, strlen(k_nav_drag_js));
            at += strlen(k_nav_drag_js);
            memcpy(end + at, k_nav_ready_js, strlen(k_nav_ready_js));
            script_n += (int)extra;
        }
        if (print) {
            char *theme = strstr(script, "fg:\"#ffffff\",bg:\"#000000\"");

            if (theme != NULL) {
                memcpy(theme, "fg:\"#000000\",bg:\"#ffffff\"", 25);
            }
        }
    }
    if (email_rowid <= 0 || !pane_token_ok(pane)) {
        free(script);
        return 1;
    }
    pthread_mutex_lock(&g_view_mu);
    view_trusted = g_view_trusted && g_view_rowid == email_rowid;
    view_allow = g_view_allow && g_view_rowid == email_rowid;
    pthread_mutex_unlock(&g_view_mu);
    /* A loaded file is the fragment for this viewing. The blocked file is the
       fallback, and a copy failure falls through to that file. */
    if (view_allow && pav_remote_view_copy(email_rowid, &file) == 0 && file != NULL) {
        file_n = strlen(file);
        slot = 1;
    } else if (view_allow) {
        char loaded_path[4096];
        char loaded_ra[256];

        loaded_path[0] = '\0';
        loaded_ra[0] = '\0';
        if (email_ra(email_rowid, loaded_ra, sizeof(loaded_ra)) == 0 &&
            loaded_file_path(loaded_ra, email_rowid, view_trusted, loaded_path, sizeof(loaded_path)) == 0 &&
            loaded_path[0] != '\0' && pav_exists(loaded_path)) {
            file = read_file_all(loaded_path, &file_n);
            slot = 1;
        }
    }
    if (file == NULL) {
        if (pav_db_read_begin(&read) != 0) {
            free(script);
            return -1;
        }
        if (pav_db_prepare(pav_db_read_handle(read), "body.san.path", sql, &stmt) != 0 ||
            pav_db_bind_int64(stmt, 1, email_rowid) != 0) {
            pav_db_read_end(read);
            free(script);
            return -1;
        }
        if (pav_db_step(stmt) == SQLITE_ROW) {
            if (sqlite3_column_type(stmt, 0) != SQLITE_NULL) {
                path = col_dup(stmt, 0);
            }
            ra = col_dup(stmt, 1);
        }
        pav_db_read_end(read);
        if (view_trusted && ra != NULL) {
            char trusted_path[4096];

            trusted_path[0] = '\0';
            if (trusted_file_path(ra, email_rowid, trusted_path, sizeof(trusted_path)) == 0 &&
                trusted_path[0] != '\0' && pav_exists(trusted_path)) {
                free(path);
                path = dup_text(trusted_path);
            }
        }
        free(ra);
        if (path == NULL || path[0] == '\0' || !pav_exists(path)) {
            free(path);
            free(script);
            return 1;
        }
        file = read_file_all(path, &file_n);
        free(path);
        if (file == NULL) {
            free(script);
            return -1;
        }
    }
    pthread_mutex_lock(&g_serve_mu);
    if (g_serve_html != NULL && g_serve_rowid == email_rowid && g_serve_trusted == view_trusted &&
        g_serve_slot == slot && strcmp(g_serve_pane, pane) == 0) {
        stamped = malloc(g_serve_n + 1);
        if (stamped != NULL) {
            memcpy(stamped, g_serve_html, g_serve_n + 1);
            stamped_n = g_serve_n;
        }
        pthread_mutex_unlock(&g_serve_mu);
        free(file);
        file = NULL;
    } else {
        pthread_mutex_unlock(&g_serve_mu);
        stamped = stamp_pane(file, file_n, pane, &stamped_n);
        free(file);
        file = NULL;
        if (stamped != NULL) {
            char *keep = malloc(stamped_n + 1);

            if (keep != NULL) {
                memcpy(keep, stamped, stamped_n + 1);
                pthread_mutex_lock(&g_serve_mu);
                free(g_serve_html);
                g_serve_html = keep;
                g_serve_n = stamped_n;
                g_serve_rowid = email_rowid;
                g_serve_trusted = view_trusted;
                g_serve_slot = slot;
                snprintf(g_serve_pane, sizeof(g_serve_pane), "%s", pane);
                pthread_mutex_unlock(&g_serve_mu);
            }
        }
    }
    if (stamped == NULL) {
        free(script);
        return -1;
    }
    doc = serve_document(stamped, stamped_n, script, script_n, meta_script, &doc_n);
    free(stamped);
    free(script);
    if (doc == NULL) {
        return -1;
    }
    *out = doc;
    *out_n = doc_n;
    return 0;
}

static int build_reply(const char *wire_id, MailRow *row, const HtmlReady *html, json_t **data, PavError *err) {
    json_t *obj;
    json_t *from;
    json_t *msgid;
    json_t *attachments;
    json_t *links;
    json_t *html_url;
    char *text;
    char *hint;
    int64_t when = 0;
    int when_null = 1;
    int omitted = 0;
    int remote = 0;

    text = read_inline(row->text_path, &omitted);
    if (text == NULL) {
        pav_error_set(err, "internal", "cannot read cached body", 0);
        return -1;
    }
    from = parse_array(row->from_json);
    msgid = parse_message_id(row->message_id);
    attachments = attachment_json(row->rowid, html != NULL && html->allow_remote);
    hint = identity_for(row->ra, row->from_json);
    obj = json_object();
    if (from == NULL || msgid == NULL || attachments == NULL || obj == NULL) {
        free(text);
        free(hint);
        json_decref(from);
        json_decref(msgid);
        json_decref(attachments);
        json_decref(obj);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    if (!row->sent_null) {
        when = row->sent_at;
        when_null = 0;
    } else if (!row->received_null) {
        when = row->received_at;
        when_null = 0;
    }
    if (html != NULL && html->links != NULL) {
        links = json_incref(html->links);
    } else {
        links = json_array();
    }
    {
        json_t *texts = html != NULL && html->link_texts != NULL ? json_incref(html->link_texts) : json_array();

        if (texts == NULL || json_object_set_new(obj, "linkText", texts) != 0) {
            json_decref(texts);
            json_decref(links);
            free(text);
            free(hint);
            json_decref(from);
            json_decref(msgid);
            json_decref(attachments);
            json_decref(obj);
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
    }
    if (html != NULL && html->url != NULL && html->url[0] != '\0') {
        html_url = json_string(html->url);
    } else {
        html_url = json_null();
    }
    remote = html != NULL && html->has_remote ? 1 : 0;
    if (links == NULL || html_url == NULL) {
        free(text);
        free(hint);
        json_decref(from);
        json_decref(msgid);
        json_decref(attachments);
        json_decref(obj);
        json_decref(links);
        json_decref(html_url);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    if (json_object_set_new(obj, "htmlUrl", html_url) != 0) {
        json_decref(links);
        free(text);
        free(hint);
        json_decref(from);
        json_decref(msgid);
        json_decref(attachments);
        json_decref(obj);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    if (json_object_set_new(obj, "links", links) != 0 ||
        json_object_set_new(obj, "hasRemote", remote ? json_true() : json_false()) != 0 ||
        json_object_set_new(obj, "remoteLoaded", html != NULL && html->remote_loaded ? json_true() : json_false()) != 0 ||
        json_object_set_new(obj, "htmlBytes", json_integer(html != NULL && html->bytes > 0 ? html->bytes : 0)) != 0) {
        free(text);
        free(hint);
        json_decref(from);
        json_decref(msgid);
        json_decref(attachments);
        json_decref(obj);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    links = NULL;
    html_url = NULL;
    if (json_object_set_new(obj, "id", json_string(wire_id)) != 0 ||
        json_object_set_new(obj, "from", from) != 0 ||
        json_object_set_new(obj, "to", parse_array(row->to_json)) != 0 ||
        json_object_set_new(obj, "cc", parse_array(row->cc_json)) != 0 ||
        json_object_set_new(obj, "bcc", parse_array(row->bcc_json)) != 0 ||
        json_object_set_new(obj, "replyTo", parse_array(row->reply_json)) != 0 ||
        json_object_set_new(obj, "subject", json_string(row->subject != NULL ? row->subject : "")) != 0 ||
        json_object_set_new(obj, "date", when_null ? json_null() : json_integer(when)) != 0 ||
        json_object_set_new(obj, "messageId", msgid) != 0 ||
        json_object_set_new(obj, "listId", json_string(row->list_id != NULL ? row->list_id : "")) != 0 ||
        json_object_set_new(obj, "authenticationResults", json_string(row->auth != NULL ? row->auth : "")) != 0 ||
        json_object_set_new(obj, "text", omitted ? json_null() : json_string(text)) != 0 ||
        json_object_set_new(obj, "textOmitted", omitted ? json_true() : json_false()) != 0 ||
        json_object_set_new(obj, "attachments", attachments) != 0 ||
        json_object_set_new(obj, "isDraft", row->draft ? json_true() : json_false()) != 0 ||
        json_object_set_new(obj, "identityHint", hint != NULL ? json_string(hint) : json_null()) != 0 ||
        json_object_set_new(obj, "size", json_integer(row->size > 0 ? row->size : 0)) != 0 ||
        json_object_set_new(obj, "wordCount", json_integer(row->word_count > 0 ? row->word_count : 0)) != 0 ||
        json_object_set_new(obj, "readingGrade",
                            row->grade_null || row->reading_grade < 1 ? json_null()
                                                                     : json_integer(row->reading_grade)) != 0) {
        free(text);
        free(hint);
        json_decref(obj);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    {
        char url[64];
        json_t *header_url = json_null();
        json_t *source_url = json_null();

        if (row->cache) {
            snprintf(url, sizeof(url), "pav-html://header/%lld", (long long)row->rowid);
            json_decref(header_url);
            header_url = json_string(url);
        }
        if (row->html_path != NULL && row->html_path[0] != '\0' && pav_exists(row->html_path)) {
            snprintf(url, sizeof(url), "pav-html://source/%lld", (long long)row->rowid);
            json_decref(source_url);
            source_url = json_string(url);
        }
        if (header_url == NULL || source_url == NULL || json_object_set_new(obj, "headerUrl", header_url) != 0) {
            json_decref(header_url);
            json_decref(source_url);
            free(text);
            free(hint);
            json_decref(obj);
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
        if (json_object_set_new(obj, "sourceUrl", source_url) != 0) {
            json_decref(source_url);
            free(text);
            free(hint);
            json_decref(obj);
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
    }
    free(text);
    free(hint);
    from = NULL;
    msgid = NULL;
    attachments = NULL;
    *data = obj;
    return 0;
}

static void job_clear_net(BodyJob *job) {
    pav_net_free(job->copied);
    job->copied = NULL;
    job->copied_len = 0;
    job->done = 0;
    job->status = 0;
    job->auth_rc = 0;
    job->body_capped = 0;
    job->cancelled = 0;
}

static void on_net(PavReq *req, void *user) {
    BodyJob *job = user;

    pthread_mutex_lock(&job->mu);
    job->status = req->status_code;
    job->auth_rc = req->auth_rc;
    job->body_capped = req->body_capped;
    job->cancelled = req->cancelled;
    if (req->body_out != NULL && req->body_out_len > 0) {
        job->copied = malloc(req->body_out_len + 1);
        if (job->copied != NULL) {
            memcpy(job->copied, req->body_out, req->body_out_len);
            job->copied[req->body_out_len] = '\0';
            job->copied_len = req->body_out_len;
        }
    }
    pav_net_free(req->body_out);
    req->body_out = NULL;
    req->body_out_len = 0;
    job->done = 1;
    pthread_cond_signal(&job->cv);
    pthread_mutex_unlock(&job->mu);
}

static BodyJob *job_new(const MailRow *row) {
    BodyJob *job = calloc(1, sizeof(*job));

    if (job == NULL) {
        return NULL;
    }
    pthread_mutex_init(&job->mu, NULL);
    pthread_cond_init(&job->cv, NULL);
    job->rowid = row->rowid;
    job->activity = 0;
    copy_fit(job->account_id, sizeof(job->account_id), row->account_id);
    copy_fit(job->ra, sizeof(job->ra), row->ra);
    copy_fit(job->email_id, sizeof(job->email_id), row->email_id);
    copy_fit(job->jmap_id, sizeof(job->jmap_id), row->jmap_id);
    copy_fit(job->blob_id, sizeof(job->blob_id), row->blob_id);
    return job;
}

static void job_free(BodyJob *job) {
    if (job == NULL) {
        return;
    }
    flight_del(job->activity);
    free(job->request);
    free(job->copied);
    json_decref(job->req.headers);
    json_decref(job->req.resp_headers);
    pthread_mutex_destroy(&job->mu);
    pthread_cond_destroy(&job->cv);
    free(job);
}

static int fill_session(BodyJob *job, const char *session_json, PavError *err) {
    PavJmapSession session;
    char parse_err[256];

    if (session_json == NULL || session_json[0] == '\0') {
        pav_error_set(err, "not_ready", "mail session is not stored", 0);
        return -1;
    }
    memset(&session, 0, sizeof(session));
    if (pav_jmap_parse_session(session_json, strlen(session_json), &session, parse_err, sizeof(parse_err)) != 0 ||
        session.api_url[0] == '\0') {
        pav_jmap_session_free(&session);
        pav_error_set(err, "not_ready", "mail session is not stored", 0);
        return -1;
    }
    if (copy_fit(job->api_url, sizeof(job->api_url), session.api_url) != 0 ||
        copy_fit(job->download_url, sizeof(job->download_url), session.download_url) != 0) {
        pav_jmap_session_free(&session);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    {
        char saved[2048];
        char retargeted[2048];

        if (pav_account_saved_api_url(job->account_id, saved, sizeof(saved)) == 0) {
            if (copy_fit(job->api_url, sizeof(job->api_url), saved) != 0) {
                pav_jmap_session_free(&session);
                pav_error_set(err, "internal", "out of memory", 0);
                return -1;
            }
            if (pav_jmap_retarget_url(job->download_url, saved, retargeted, sizeof(retargeted)) == 0) {
                copy_fit(job->download_url, sizeof(job->download_url), retargeted);
            }
        }
    }
    pav_jmap_session_free(&session);
    if (profile_account_copy(job->account_id, job->username, sizeof(job->username), job->auth, sizeof(job->auth),
                             job->ca_file, sizeof(job->ca_file), job->keyring_user, sizeof(job->keyring_user)) != 0) {
        pav_error_set(err, "not_ready", "mail session is not stored", 0);
        return -1;
    }
    return 0;
}

static int submit_json(BodyJob *job) {
    job->request = pav_body_email_get_request(job->jmap_id, job->email_id);
    if (job->request == NULL) {
        return -1;
    }
    job->stage = 0;
    job->req.method = "POST";
    job->req.url = job->api_url;
    job->req.account_id = job->account_id;
    job->req.keyring_user = job->keyring_user;
    job->req.username = job->username;
    job->req.auth_method = job->auth;
    job->req.ca_file = job->ca_file[0] != '\0' ? job->ca_file : NULL;
    job->req.body = job->request;
    job->req.body_len = strlen(job->request);
    job->req.download_path = NULL;
    job->req.body_capped = 0;
    job->req.headers = json_pack("{s:s}", "Content-Type", "application/json");
    /* Prefetch sets prefetch_on_net before this. message.get leaves it empty. */
    if (job->req.on_done == NULL) {
        job->req.on_done = on_net;
    }
    job->req.user = job;
    if (job->req.headers == NULL) {
        return -1;
    }
    /* Email/get is small. One short attempt, then the pane can say so. */
    if (job->wait == 1) {
        job->req.retry_count = PAV_NET_RETRY_MAX - 1;
        job->req.timeout_ms = PAV_BODY_GET_TIMEOUT_MS;
    }
    open_apply_stop(job);
    flight_add(job->activity, &job->req);
    return pav_net_request(&job->req);
}

static int submit_download(BodyJob *job) {
    char url[4096];
    char blob[256];
    const PavPlatform *platform = pav_platform();
    char parent[4096];

    if (job->blob_id[0] == '\0') {
        snprintf(blob, sizeof(blob), "raw:%lld", (long long)job->rowid);
    } else {
        snprintf(blob, sizeof(blob), "%s", job->blob_id);
    }
    if (build_download(url, sizeof(url), job->download_url, job->jmap_id, blob) != 0) {
        return -1;
    }
    if (pav_blob_path(job->ra, blob, job->final_path, sizeof(job->final_path)) != 0) {
        return -1;
    }
    {
        size_t n = strlen(job->final_path);

        if (n + 5 > sizeof(job->tmp_path)) {
            return -1;
        }
        memcpy(job->tmp_path, job->final_path, n);
        memcpy(job->tmp_path + n, ".tmp", 5);
    }
    if (platform == NULL || platform->mkdir_private == NULL ||
        pav_path_parent(parent, sizeof(parent), job->final_path) != 0 || platform->mkdir_private(parent) != 0) {
        return -1;
    }
    free(job->request);
    job->request = NULL;
    json_decref(job->req.headers);
    job->req.headers = NULL;
    job->req.method = "GET";
    if (copy_fit(job->api_url, sizeof(job->api_url), url) != 0) {
        return -1;
    }
    job->req.url = job->api_url;
    job->req.body = NULL;
    job->req.body_len = 0;
    job->req.download_path = job->tmp_path;
    job->stage = 1;
    job_clear_net(job);
    /* One attempt. The 60 s cap stays so a large raw message can finish. */
    if (job->wait == 1) {
        job->req.retry_count = PAV_NET_RETRY_MAX - 1;
        job->req.timeout_ms = 0;
    }
    /* The file path never calls submit_json. That is what used to set the
       callback job and the keyring fields. on_net locks job->mu, and a null
       user is a null mutex. Without the keyring fields the GET is anonymous.
       Prefetch sets its own callback first. A Content-ID download starts from
       a fresh job, so this sets on_net when that callback is still empty. */
    if (job->req.on_done == NULL) {
        job->req.on_done = on_net;
    }
    job->req.account_id = job->account_id;
    job->req.keyring_user = job->keyring_user;
    job->req.username = job->username;
    job->req.auth_method = job->auth;
    job->req.ca_file = job->ca_file[0] != '\0' ? job->ca_file : NULL;
    job->req.user = job;
    open_apply_stop(job);
    return pav_net_request(&job->req);
}

static int wait_net(BodyJob *job) {
    struct timespec ts;

    /* Return only after the net thread has finished this request. Freeing
       the job at a spin cap raced the retry and used the request after free. */
    pthread_mutex_lock(&job->mu);
    while (!job->done) {
        if (job->req.cancelled || pav_activity_cancelled(job->activity)) {
            job->req.cancelled = 1;
            pthread_mutex_unlock(&job->mu);
            pav_net_wakeup();
            pthread_mutex_lock(&job->mu);
            if (job->done) {
                break;
            }
        }
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_nsec += 100000000L;
        if (ts.tv_nsec >= 1000000000L) {
            ts.tv_sec++;
            ts.tv_nsec -= 1000000000L;
        }
        pthread_cond_timedwait(&job->cv, &job->mu, &ts);
    }
    pthread_mutex_unlock(&job->mu);
    return 0;
}

static int take_email_object(BodyJob *job, json_t **email, int *missing) {
    json_error_t jerr;
    json_t *root;
    json_t *calls;
    json_t *call;
    json_t *args;
    json_t *list;
    json_t *not_found;
    const char *blob;

    *email = NULL;
    *missing = 0;
    if (job->copied == NULL) {
        return -1;
    }
    root = json_loads(job->copied, 0, &jerr);
    if (!json_is_object(root)) {
        json_decref(root);
        return -1;
    }
    calls = json_object_get(root, "methodResponses");
    call = json_is_array(calls) ? json_array_get(calls, 0) : NULL;
    args = json_is_array(call) ? json_array_get(call, 1) : NULL;
    list = json_object_get(args, "list");
    not_found = json_object_get(args, "notFound");
    if (json_is_array(not_found)) {
        size_t i;

        for (i = 0; i < json_array_size(not_found); i++) {
            const char *id = json_string_value(json_array_get(not_found, i));

            if (id != NULL && strcmp(id, job->email_id) == 0) {
                *missing = 1;
            }
        }
    }
    if (json_is_array(list) && json_array_size(list) > 0 && json_is_object(json_array_get(list, 0))) {
        *email = json_incref(json_array_get(list, 0));
        blob = json_string_value(json_object_get(*email, "blobId"));
        if (blob != NULL && blob[0] != '\0') {
            copy_fit(job->blob_id, sizeof(job->blob_id), blob);
        }
    }
    json_decref(root);
    return *email != NULL || *missing ? 0 : -1;
}

static int finish_download_file(BodyJob *job) {
    if (job->status != 200) {
        remove(job->tmp_path);
        pav_log("mail", PAV_INFO, 2, "body file %s failed %d", job->email_id, job->status);
        return -1;
    }
    remove(job->final_path);
    if (rename(job->tmp_path, job->final_path) != 0) {
        remove(job->tmp_path);
        pav_log("mail", PAV_INFO, 1, "body file %s rename failed", job->email_id);
        return -1;
    }
    if (pav_file_private(job->final_path) != 0) {
        pav_log("mail", PAV_INFO, 1, "body file %s mode failed", job->email_id);
        return -1;
    }
    pav_log("mail", PAV_INFO, 2, "body written %s %lld", job->email_id, (long long)job->req.body_out_len);
    return 0;
}

static int store_path(BodyJob *job) {
    PavMimeDoc doc;
    int rc;

    if (pav_mime_parse_path(job->final_path, &doc) != 0) {
        pav_log("mail", PAV_INFO, 1, "body file %s parse failed", job->email_id);
        return -1;
    }
    rc = store_doc(job->rowid, job->ra, &doc, 0);
    pav_mime_free(&doc);
    if (rc == 0 && job->final_path[0] != '\0') {
        remove(job->final_path);
    }
    return rc;
}

static int store_path_job(void *ctx) {
    return store_path(ctx);
}

static void map_status(BodyJob *job, int missing, PavError *err) {
    if (job->cancelled || pav_activity_cancelled(job->activity)) {
        pav_error_set(err, "internal", "cancelled", 0);
        return;
    }
    if (job->auth_rc == PAV_SECRET_LOCKED) {
        pav_error_set(err, "auth", "keyring is locked", 0);
        return;
    }
    if (job->auth_rc == PAV_SECRET_MISSING || job->auth_rc == PAV_SECRET_FAILED || job->status == 401) {
        pav_error_set(err, "auth", "authentication failed", 0);
        return;
    }
    if (missing) {
        pav_error_set(err, "not_found", "unknown message", 0);
        return;
    }
    if (job->status >= 500) {
        pav_error_set(err, "server", "server error", 1);
        return;
    }
    if (job->status >= 400) {
        pav_error_set(err, "server", "request rejected", 0);
        return;
    }
    pav_error_set(err, "network", "request failed", 1);
}

int pav_body_after_email_get(int status, int have_email, int missing, int applied) {
    if (status == 200 && have_email && !missing) {
        if (applied == 0) {
            return 0;
        }
        if (applied < 0) {
            return -1;
        }
        return 1;
    }
    if (missing || status != 200) {
        return -1;
    }
    return 1;
}

static int run_fetch(BodyJob *job, PavError *err) {
    json_t *email = NULL;
    int missing = 0;
    int rc = -1;

    pav_sync_set_body_hold(job->account_id, 1);
    slot_user(job->account_id, 1);
    open_begin(job);
    job->activity = pav_activity_begin(job->activity_kind[0] != '\0' ? job->activity_kind : "body.fetch",
                                      job->account_id, job->email_id, 1, 0);
    if (submit_json(job) != 0 || wait_net(job) != 0) {
        map_status(job, 0, err);
        goto done;
    }
    if (job->cancelled || pav_activity_cancelled(job->activity)) {
        map_status(job, 0, err);
        goto done;
    }
    /* A transport failure is status 0. That used to fall through into the
       raw download and sit on the low-speed cap. Any non-200 stops here.
       A 200 that returned the message always downloads the raw blob. */
    {
        if (job->status != 200 || take_email_object(job, &email, &missing) != 0 || email == NULL || missing) {
            map_status(job, missing, err);
            goto done;
        }
    }
    if (submit_download(job) != 0 || wait_net(job) != 0) {
        map_status(job, 0, err);
        goto done;
    }
    if (job->cancelled || pav_activity_cancelled(job->activity)) {
        remove(job->tmp_path);
        map_status(job, 0, err);
        goto done;
    }
    if (finish_download_file(job) != 0 || pav_work_call(store_path_job, job) != 0) {
        if (err->code[0] == '\0') {
            map_status(job, 0, err);
        }
        mark_state(job->rowid, "failed");
        goto done;
    }
    rc = 0;

done:
    open_end(job);
    json_decref(email);
    if (rc == 0) {
        pav_log("mail", PAV_INFO, 1, "body fetched %s", job->email_id);
        if (job->activity > 0) {
            pav_activity_end(job->activity, PAV_ACT_DONE, NULL);
        }
    } else if (job->cancelled || strcmp(err->message, "cancelled") == 0) {
        if (job->activity > 0) {
            pav_activity_end(job->activity, PAV_ACT_CANCELLED, NULL);
        }
    } else {
        if (strcmp(err->code, "not_found") != 0 && strcmp(err->code, "not_ready") != 0) {
            mark_state(job->rowid, "failed");
        }
        if (job->activity > 0) {
            pav_activity_end(job->activity, PAV_ACT_FAILED, err->message);
        }
    }
    flight_del(job->activity);
    slot_user(job->account_id, -1);
    pav_sync_set_body_hold(job->account_id, 0);
    return rc;
}

typedef struct BodyCore {
    int kind;
    BodyJob *job;
} BodyCore;

typedef struct BodyKick {
    int kind;
    int settled;
    char account_id[64];
} BodyKick;

typedef struct BodyWave {
    int used;
    char account_id[64];
    char api_url[2048];
    int64_t activity;
    int64_t total;
    int64_t done;
    int64_t last_ui;
    int active;
} BodyWave;

static BodyWave g_waves[BODY_WAVE_MAX];

static int prefetch_one(const char *account_id, int64_t rowid, int upgrade);
static int load_rowid(int64_t rowid, MailRow *row);

static BodyWave *wave_find(const char *account_id, int create) {
    int i;
    int free_i = -1;

    if (account_id == NULL || account_id[0] == '\0') {
        return NULL;
    }
    for (i = 0; i < BODY_WAVE_MAX; i++) {
        if (g_waves[i].used && strcmp(g_waves[i].account_id, account_id) == 0) {
            return &g_waves[i];
        }
        if (!g_waves[i].used && free_i < 0) {
            free_i = i;
        }
    }
    if (!create || free_i < 0) {
        return NULL;
    }
    memset(&g_waves[free_i], 0, sizeof(g_waves[free_i]));
    if (copy_fit(g_waves[free_i].account_id, sizeof(g_waves[free_i].account_id), account_id) != 0) {
        return NULL;
    }
    g_waves[free_i].used = 1;
    return &g_waves[free_i];
}

static void wave_clear(BodyWave *wave) {
    if (wave != NULL) {
        memset(wave, 0, sizeof(*wave));
    }
}

static void wave_progress(BodyWave *wave, int force) {
    int64_t now;

    if (wave == NULL || wave->activity <= 0) {
        return;
    }
    now = pav_now_ms();
    if (now < 0) {
        now = 0;
    }
    if (!force && wave->last_ui != 0 && now - wave->last_ui < BODY_PROGRESS_MS) {
        return;
    }
    pav_activity_progress(wave->activity, wave->done, wave->total, "bodies", "Bodies");
    wave->last_ui = now;
}

static void wave_finish(BodyWave *wave) {
    char account_id[64];

    if (wave == NULL || !wave->used) {
        return;
    }
    wave->done = wave->total;
    wave_progress(wave, 1);
    copy_fit(account_id, sizeof(account_id), wave->account_id);
    wave_clear(wave);
    pav_sync_bodies_finished(account_id);
}

static int reset_fetching_job(void *ctx, sqlite3 *db) {
    const char *account_id = ctx;
    sqlite3_stmt *stmt = NULL;

    if (pav_db_prepare(db, "body.reset",
                       "UPDATE email SET body_state = 'none' WHERE body_state = 'fetching' AND ra_id IN "
                       "(SELECT id FROM remote_account WHERE account_id = ?)",
                       &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, account_id) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
        return -1;
    }
    return 0;
}

static int claim_job(void *ctx, sqlite3 *db) {
    int64_t *rowid = ctx;
    sqlite3_stmt *stmt = NULL;

    if (pav_db_prepare(db, "body.claim",
                       "UPDATE email SET body_state = 'fetching' WHERE rowid = ? AND body_state IN ('none', 'evicted')",
                       &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, *rowid) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
        return -1;
    }
    return sqlite3_changes(db) == 1 ? 0 : 1;
}

static pthread_mutex_t g_upgrade_mu = PTHREAD_MUTEX_INITIALIZER;
static int64_t g_upgrade[UPGRADE_MAX];
static int g_upgrade_n;

static int upgrade_held(int64_t rowid) {
    int i;
    int held = 0;

    pthread_mutex_lock(&g_upgrade_mu);
    for (i = 0; i < g_upgrade_n; i++) {
        if (g_upgrade[i] == rowid) {
            held = 1;
            break;
        }
    }
    pthread_mutex_unlock(&g_upgrade_mu);
    return held;
}

static int upgrade_count(void) {
    int n;

    pthread_mutex_lock(&g_upgrade_mu);
    n = g_upgrade_n;
    pthread_mutex_unlock(&g_upgrade_mu);
    return n;
}

static int upgrade_claim(int64_t rowid) {
    int i;

    pthread_mutex_lock(&g_upgrade_mu);
    for (i = 0; i < g_upgrade_n; i++) {
        if (g_upgrade[i] == rowid) {
            pthread_mutex_unlock(&g_upgrade_mu);
            return 1;
        }
    }
    if (g_upgrade_n >= UPGRADE_MAX) {
        pthread_mutex_unlock(&g_upgrade_mu);
        return 1;
    }
    g_upgrade[g_upgrade_n++] = rowid;
    pthread_mutex_unlock(&g_upgrade_mu);
    return 0;
}

static void upgrade_release(int64_t rowid) {
    int i;

    pthread_mutex_lock(&g_upgrade_mu);
    for (i = 0; i < g_upgrade_n; i++) {
        if (g_upgrade[i] == rowid) {
            g_upgrade[i] = g_upgrade[g_upgrade_n - 1];
            g_upgrade_n--;
            break;
        }
    }
    pthread_mutex_unlock(&g_upgrade_mu);
}

static int count_bodies(const char *account_id, const char *mode, int64_t now_ms, int *out) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    int64_t cutoff;
    static const char k_sql[] =
        "SELECT count(*) FROM email e JOIN remote_account r ON r.id = e.ra_id "
        "LEFT JOIN body_cache b ON b.email_rowid = e.rowid "
        "WHERE r.account_id = ? AND ("
        "(e.body_state IN ('none', 'evicted') AND (? = 'all' OR (? = 'recent' AND IFNULL(e.received_at, 0) >= ?))) "
        "OR (e.body_state = 'fetched' AND IFNULL(b.store_version, 0) < ?)"
        ")";

    *out = 0;
    cutoff = now_ms - RECENT_MS;
    if (pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "body.count", k_sql, &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, account_id) != 0 || pav_db_bind_text(stmt, 2, mode) != 0 ||
        pav_db_bind_text(stmt, 3, mode) != 0 || pav_db_bind_int64(stmt, 4, cutoff) != 0 ||
        pav_db_bind_int(stmt, 5, PAV_BODY_STORE_VERSION) != 0 || pav_db_step(stmt) != SQLITE_ROW) {
        pav_db_read_end(read);
        return -1;
    }
    *out = sqlite3_column_int(stmt, 0);
    pav_db_read_end(read);
    return 0;
}

static void post_body_kick(const char *account_id, int settled) {
    BodyKick *kick;

    if (account_id == NULL || account_id[0] == '\0') {
        return;
    }
    kick = calloc(1, sizeof(*kick));
    if (kick == NULL) {
        return;
    }
    kick->kind = PAV_BODY_KICK_KIND;
    kick->settled = settled;
    if (copy_fit(kick->account_id, sizeof(kick->account_id), account_id) != 0 || pav_core_post_sync(kick) != 0) {
        free(kick);
    }
}

/* 1 when nothing is left in flight and the caller should end the wave.
   A message.get in progress keeps the wave. */
static int prefetch_kick(const char *account_id, int settled) {
    BodyWave *wave;
    const char *mode;
    int64_t ids[PAV_NET_CAP_MAX + UPGRADE_MAX];
    int n = 0;
    int i;
    int cap;
    int room;
    int want;
    int64_t now;
    int64_t left;

    wave = wave_find(account_id, 0);
    if (wave == NULL) {
        return 0;
    }
    if (wave->activity > 0 && pav_activity_cancelled(wave->activity)) {
        return 1;
    }
    if (settled) {
        if (wave->active > 0) {
            wave->active--;
        }
        if (wave->done < wave->total) {
            wave->done++;
        }
        wave_progress(wave, wave->done >= wave->total);
    }
    if (wave->done >= wave->total && wave->active <= 0) {
        return 1;
    }
    if (slot_users(account_id) > 0) {
        return 0;
    }
    cap = pav_net_effective_account_cap(wave->api_url, account_id);
    if (cap > PAV_NET_CAP_MAX) {
        cap = PAV_NET_CAP_MAX;
    }
    room = cap - wave->active;
    left = wave->total - wave->done - wave->active;
    if (left < room) {
        room = (int)left;
    }
    if (room <= 0) {
        return 0;
    }
    mode = profile_account_mode(account_id);
    now = pav_now_ms();
    want = room + upgrade_count();
    if (want > (int)(sizeof(ids) / sizeof(ids[0]))) {
        want = (int)(sizeof(ids) / sizeof(ids[0]));
    }
    if (pav_body_select(account_id, mode, now > 0 ? now : 0, want, ids, &n) != 0) {
        return wave->active <= 0;
    }
    if (n == 0 && wave->active <= 0) {
        return 1;
    }
    for (i = 0; i < n && room > 0; i++) {
        int64_t rowid = ids[i];
        MailRow row;
        int upgrade = 0;

        if (upgrade_held(rowid)) {
            continue;
        }
        if (!slot_begin_prefetch(account_id, cap)) {
            break;
        }
        memset(&row, 0, sizeof(row));
        if (load_rowid(rowid, &row) != 0) {
            slot_end_prefetch(account_id);
            continue;
        }
        if (strcmp(row.body_state, "fetched") == 0 && row.store_version < PAV_BODY_STORE_VERSION) {
            upgrade = 1;
        }
        mail_row_free(&row);
        if (upgrade) {
            if (upgrade_claim(rowid) != 0) {
                slot_end_prefetch(account_id);
                continue;
            }
        } else if (pav_db_call(claim_job, &rowid) != 0) {
            slot_end_prefetch(account_id);
            continue;
        }
        if (prefetch_one(account_id, rowid, upgrade) != 0) {
            if (upgrade) {
                upgrade_release(rowid);
            } else {
                mark_state(rowid, "none");
            }
            continue;
        }
        wave->active++;
        room--;
    }
    return wave->active <= 0;
}

static int load_rowid(int64_t rowid, MailRow *row) {
    char wire[600];
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    const char *ra;
    const char *id;
    int n;

    if (pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "body.rowid", "SELECT ra_id, id FROM email WHERE rowid = ?", &stmt) !=
            0 ||
        pav_db_bind_int64(stmt, 1, rowid) != 0 || pav_db_step(stmt) != SQLITE_ROW) {
        pav_db_read_end(read);
        return -1;
    }
    ra = (const char *)sqlite3_column_text(stmt, 0);
    id = (const char *)sqlite3_column_text(stmt, 1);
    n = snprintf(wire, sizeof(wire), "msg:%s:%s", ra != NULL ? ra : "", id != NULL ? id : "");
    pav_db_read_end(read);
    if (n < 0 || (size_t)n >= sizeof(wire)) {
        return -1;
    }
    return load_row(wire, row) == 0 && row->found ? 0 : -1;
}

static void prefetch_done(BodyJob *job, int ok, int cancelled) {
    flight_del(job->activity);
    if (job->upgrade) {
        upgrade_release(job->rowid);
    }
    if (cancelled) {
        remove(job->tmp_path);
        if (job->activity > 0) {
            pav_activity_end(job->activity, PAV_ACT_CANCELLED, NULL);
        }
    } else if (ok) {
        pav_log("mail", PAV_DEBUG, 1, "body fetched %s", job->email_id);
        if (job->activity > 0) {
            pav_activity_end(job->activity, PAV_ACT_DONE, NULL);
        }
    } else if (job->upgrade) {
        if (job->activity > 0) {
            pav_activity_end(job->activity, PAV_ACT_FAILED, NULL);
        }
    } else {
        mark_state(job->rowid, "failed");
        if (job->activity > 0) {
            pav_activity_end(job->activity, PAV_ACT_FAILED, NULL);
        }
    }
    slot_end_prefetch(job->account_id);
    {
        BodyKick *kick = calloc(1, sizeof(*kick));

        if (kick != NULL) {
            kick->kind = PAV_BODY_KICK_KIND;
            kick->settled = 1;
            if (copy_fit(kick->account_id, sizeof(kick->account_id), job->account_id) != 0 ||
                pav_core_post_sync(kick) != 0) {
                free(kick);
            }
        }
        job_free(job);
    }
}

static void prefetch_after_json(BodyJob *job) {
    json_t *email = NULL;
    int missing = 0;
    int cancelled;

    pthread_mutex_lock(&job->mu);
    cancelled = job->cancelled;
    pthread_mutex_unlock(&job->mu);
    if (cancelled || pav_activity_cancelled(job->activity)) {
        prefetch_done(job, 0, 1);
        return;
    }
    if (job->status != 200 || take_email_object(job, &email, &missing) != 0 || email == NULL || missing) {
        json_decref(email);
        prefetch_done(job, 0, 0);
        return;
    }
    json_decref(email);
    if (job->body_capped) {
        pav_log("mail", PAV_INFO, 2, "body capped %s %lld", job->email_id, (long long)job->copied_len);
    }
    {
        BodyCore *core = calloc(1, sizeof(*core));

        if (core == NULL || (core->kind = PAV_BODY_CORE_KIND, core->job = job, pav_core_post_sync(core) != 0)) {
            free(core);
            prefetch_done(job, 0, 0);
        }
    }
}

static void prefetch_after_json_job(void *ctx) {
    prefetch_after_json(ctx);
}

static int ascii_equal_ci(const char *a, const char *b) {
    if (a == NULL || b == NULL) {
        return 0;
    }
    while (*a != '\0' && *b != '\0') {
        unsigned char ca = (unsigned char)*a;
        unsigned char cb = (unsigned char)*b;

        if (ca >= 'A' && ca <= 'Z') {
            ca = (unsigned char)(ca - 'A' + 'a');
        }
        if (cb >= 'A' && cb <= 'Z') {
            cb = (unsigned char)(cb - 'A' + 'a');
        }
        if (ca != cb) {
            return 0;
        }
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static void mailbox_address(const char *in, char *out, size_t n) {
    const char *lt;
    const char *gt;
    const char *start;
    const char *end;
    size_t len;

    if (out == NULL || n == 0) {
        return;
    }
    out[0] = '\0';
    if (in == NULL) {
        return;
    }
    while (*in == ' ' || *in == '\t') {
        in++;
    }
    lt = strrchr(in, '<');
    gt = lt != NULL ? strchr(lt + 1, '>') : NULL;
    start = in;
    end = in + strlen(in);
    if (lt != NULL && gt != NULL && gt > lt + 1) {
        start = lt + 1;
        end = gt;
    }
    while (start < end && (*start == ' ' || *start == '\t')) {
        start++;
    }
    while (end > start && (end[-1] == ' ' || end[-1] == '\t')) {
        end--;
    }
    len = (size_t)(end - start);
    if (len >= n) {
        len = n - 1;
    }
    memcpy(out, start, len);
    out[len] = '\0';
}

static int sender_allows_remote(const char *from_json) {
    json_t *from = parse_array(from_json);
    const char *email = json_string_value(json_object_get(json_array_get(from, 0), "email"));
    char want[320];
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    int allowed = 0;

    mailbox_address(email, want, sizeof(want));
    if (want[0] == '\0') {
        json_decref(from);
        return 0;
    }
    if (pav_db_read_begin(&read) != 0) {
        json_decref(from);
        return 0;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "body.allow_remote",
                       "SELECT emails_json, card_json FROM contact WHERE allow_remote = 1", &stmt) == 0) {
        while (pav_db_step(stmt) == SQLITE_ROW) {
            json_t *emails = parse_array((const char *)sqlite3_column_text(stmt, 0));
            const char *card_text = (const char *)sqlite3_column_text(stmt, 1);
            json_t *card = card_text != NULL ? json_loads(card_text, 0, NULL) : NULL;
            json_t *map = json_is_object(card) ? json_object_get(card, "emails") : NULL;
            const char *key;
            json_t *val;
            size_t i;

            for (i = 0; i < json_array_size(emails); i++) {
                const char *one = json_string_value(json_array_get(emails, i));
                char have[320];

                mailbox_address(one, have, sizeof(have));
                if (ascii_equal_ci(have, want)) {
                    allowed = 1;
                    break;
                }
            }
            if (!allowed && json_is_object(map)) {
                json_object_foreach(map, key, val) {
                    const char *one = json_string_value(json_object_get(val, "address"));
                    char have[320];

                    (void)key;
                    if (one == NULL) {
                        continue;
                    }
                    mailbox_address(one, have, sizeof(have));
                    if (ascii_equal_ci(have, want)) {
                        allowed = 1;
                        break;
                    }
                }
            }
            json_decref(emails);
            json_decref(card);
            if (allowed) {
                break;
            }
        }
    }
    pav_db_read_end(read);
    json_decref(from);
    return allowed;
}

static void prefetch_fetch_remotes(int64_t rowid) {
    MailRow row;

    memset(&row, 0, sizeof(row));
    if (load_rowid(rowid, &row) != 0) {
        return;
    }
    if (!row.has_remote || !sender_allows_remote(row.from_json)) {
        mail_row_free(&row);
        return;
    }
    fetch_loaded_pictures(&row, 0);
    (void)write_loaded_kind(&row, 0);
    (void)write_loaded_kind(&row, 1);
    mail_row_free(&row);
}

static void prefetch_store_job(void *ctx) {
    BodyJob *job = ctx;

    if (job->cancelled || pav_activity_cancelled(job->activity)) {
        prefetch_done(job, 0, 1);
        return;
    }
    if (finish_download_file(job) != 0 || store_path(job) != 0) {
        prefetch_done(job, 0, 0);
        return;
    }
    prefetch_fetch_remotes(job->rowid);
    prefetch_done(job, 1, 0);
}

static void prefetch_on_net(PavReq *req, void *user) {
    BodyJob *job = user;

    on_net(req, job);
    if (job->stage == 0) {
        if (pav_work_submit(prefetch_after_json_job, job) != 0) {
            prefetch_after_json(job);
        }
        return;
    }
    if (job->cancelled || pav_activity_cancelled(job->activity)) {
        prefetch_done(job, 0, 1);
        return;
    }
    if (pav_work_submit(prefetch_store_job, job) != 0) {
        prefetch_store_job(job);
    }
}

static void body_continue(BodyJob *job) {
    PavError err;

    if (job == NULL) {
        return;
    }
    memset(&err, 0, sizeof(err));
    job->req.on_done = prefetch_on_net;
    if (job->cancelled || pav_activity_cancelled(job->activity) || submit_download(job) != 0) {
        prefetch_done(job, 0, job->cancelled || pav_activity_cancelled(job->activity));
    }
}

int pav_body_take_core(void *result) {
    BodyCore *core = result;
    int kind;

    if (result == NULL) {
        return 0;
    }
    kind = *(int *)result;
    if (kind == PAV_BODY_KICK_KIND) {
        BodyKick *kick = result;

        if (prefetch_kick(kick->account_id, kick->settled)) {
            BodyWave *wave = wave_find(kick->account_id, 0);

            if (wave != NULL) {
                wave_finish(wave);
            }
        }
        free(kick);
        return 1;
    }
    if (kind != PAV_BODY_CORE_KIND) {
        return 0;
    }
    body_continue(core->job);
    free(core);
    return 1;
}

static int prefetch_one(const char *account_id, int64_t rowid, int upgrade) {
    MailRow row;
    BodyJob *job;
    PavError err;

    memset(&row, 0, sizeof(row));
    memset(&err, 0, sizeof(err));
    if (load_rowid(rowid, &row) != 0) {
        slot_end_prefetch(account_id);
        return -1;
    }
    job = job_new(&row);
    if (job == NULL || fill_session(job, row.session_json, &err) != 0) {
        /* No session yet: leave body_state alone so the next sync can retry. */
        mail_row_free(&row);
        job_free(job);
        slot_end_prefetch(account_id);
        return -1;
    }
    {
        int have_blob = row.blob_id[0] != '\0';

        mail_row_free(&row);
        job->wait = 0;
        job->activity = 0;
        job->upgrade = upgrade;
        job->req.on_done = prefetch_on_net;
        /* Header sync already stored blobId. Download the raw message. */
        if (have_blob) {
            if (submit_download(job) != 0) {
                job_free(job);
                slot_end_prefetch(account_id);
                return -1;
            }
            return 0;
        }
    }
    if (submit_json(job) != 0) {
        job_free(job);
        slot_end_prefetch(account_id);
        return -1;
    }
    return 0;
}

int pav_body_begin_wave(const char *account_id, const char *api_url, int64_t activity_id) {
    BodyWave *wave;
    const char *mode;
    int count = 0;
    int64_t now;

    if (account_id == NULL || account_id[0] == '\0') {
        return 1;
    }
    mode = profile_account_mode(account_id);
    if (pav_db_call(reset_fetching_job, (void *)account_id) != 0) {
        return -1;
    }
    now = pav_now_ms();
    if (count_bodies(account_id, mode, now > 0 ? now : 0, &count) != 0) {
        return -1;
    }
    if (count <= 0) {
        return 1;
    }
    wave = wave_find(account_id, 1);
    if (wave == NULL) {
        return -1;
    }
    wave->activity = activity_id;
    wave->total = count;
    wave->done = 0;
    wave->active = 0;
    wave->last_ui = 0;
    if (api_url != NULL) {
        copy_fit(wave->api_url, sizeof(wave->api_url), api_url);
    }
    pav_log("mail", PAV_INFO, 2, "bodies %s %d", account_id, count);
    wave_progress(wave, 1);
    if (prefetch_kick(account_id, 0)) {
        wave_clear(wave);
        return 1;
    }
    return 0;
}

/* A stored body behind the current store version downloads the raw message
   once and reparses. A missing Content-ID leaf, or an older sanitizer
   version on a letter with those parts, does the same. A failed download
   leaves the old cache. */
static void ensure_cid_bytes(const MailRow *row, int force) {
    BodyJob *job;
    PavError err;

    if (row == NULL || (!force && !cid_bytes_missing(row->rowid))) {
        return;
    }
    memset(&err, 0, sizeof(err));
    job = job_new(row);
    if (job == NULL || fill_session(job, row->session_json, &err) != 0) {
        job_free(job);
        return;
    }
    job->wait = 1;
    pav_sync_set_body_hold(job->account_id, 1);
    slot_user(job->account_id, 1);
    open_begin(job);
    if (submit_download(job) == 0 && wait_net(job) == 0 && !job->cancelled &&
        !pav_activity_cancelled(job->activity) && finish_download_file(job) == 0) {
        (void)pav_work_call(store_path_job, job);
    } else if (job->tmp_path[0] != '\0') {
        remove(job->tmp_path);
    }
    open_end(job);
    slot_user(job->account_id, -1);
    pav_sync_set_body_hold(job->account_id, 0);
    job_free(job);
}

int pav_cmd_message_get(json_t *args, json_t **data, PavError *err) {
    const char *key;
    json_t *value;
    const char *id = NULL;
    int saw_id = 0;
    int allow_remote = 0;
    int trusted = 0;
    int want_headers = 0;
    MailRow row;
    BodyJob *job = NULL;
    int fetched = 0;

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
        } else if (strcmp(key, "allowRemote") == 0) {
            if (!json_is_boolean(value)) {
                pav_error_set(err, "bad_args", "allowRemote must be a boolean", 0);
                return -1;
            }
            allow_remote = json_is_true(value);
        } else if (strcmp(key, "trusted") == 0) {
            if (!json_is_boolean(value)) {
                pav_error_set(err, "bad_args", "trusted must be a boolean", 0);
                return -1;
            }
            trusted = json_is_true(value);
        } else if (strcmp(key, "headers") == 0) {
            if (!json_is_boolean(value)) {
                pav_error_set(err, "bad_args", "headers must be a boolean", 0);
                return -1;
            }
            want_headers = json_is_true(value);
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
    if (load_row(id, &row) != 0) {
        pav_error_set(err, "internal", "cannot read message", 0);
        return -1;
    }
    if (!row.found) {
        pav_error_set(err, "not_found", "unknown message", 0);
        return -1;
    }
    if (!row.cache) {
        job = job_new(&row);
        if (job == NULL || fill_session(job, row.session_json, err) != 0) {
            if (err->code[0] == '\0') {
                pav_error_set(err, "internal", "out of memory", 0);
            }
            job_free(job);
            mail_row_free(&row);
            return -1;
        }
        job->wait = 1;
        if (run_fetch(job, err) != 0) {
            job_free(job);
            mail_row_free(&row);
            return -1;
        }
        job_free(job);
        fetched = 1;
        mail_row_free(&row);
        memset(&row, 0, sizeof(row));
        if (load_row(id, &row) != 0 || !row.found) {
            mail_row_free(&row);
            pav_error_set(err, "internal", "cannot read message", 0);
            return -1;
        }
    }
    if (row.cache && row.store_version < PAV_BODY_STORE_VERSION) {
        ensure_cid_bytes(&row, 1);
        mail_row_free(&row);
        memset(&row, 0, sizeof(row));
        if (load_row(id, &row) != 0 || !row.found) {
            mail_row_free(&row);
            pav_error_set(err, "internal", "cannot read message", 0);
            return -1;
        }
    }
    {
        int missing = cid_bytes_missing(row.rowid);
        int stale_cid = row.san_version != PAV_SANITIZER_VERSION && cid_parts_present(row.rowid);

        if (missing || stale_cid) {
            ensure_cid_bytes(&row, stale_cid);
            mail_row_free(&row);
            memset(&row, 0, sizeof(row));
            if (load_row(id, &row) != 0 || !row.found) {
                mail_row_free(&row);
                pav_error_set(err, "internal", "cannot read message", 0);
                return -1;
            }
        }
    }
    if (want_headers) {
        char head_id[64];

        snprintf(head_id, sizeof(head_id), "body-head:%lld", (long long)row.rowid);
        if (!pav_blob_exists(row.ra, head_id)) {
            ensure_cid_bytes(&row, 1);
            mail_row_free(&row);
            memset(&row, 0, sizeof(row));
            if (load_row(id, &row) != 0 || !row.found) {
                mail_row_free(&row);
                pav_error_set(err, "internal", "cannot read message", 0);
                return -1;
            }
        }
    }
    ensure_body_stats(&row);
    {
        HtmlReady ready;

        memset(&ready, 0, sizeof(ready));
        if (prepare_html(&row, &ready) != 0) {
            html_ready_clear(&ready);
            mail_row_free(&row);
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
        ready.allow_remote = allow_remote;
        view_set(row.rowid, trusted, allow_remote);
        if (!allow_remote) {
            pav_remote_view_clear();
            if (trusted) {
                char trusted_path[4096];

                trusted_path[0] = '\0';
                if (trusted_file_path(row.ra, row.rowid, trusted_path, sizeof(trusted_path)) == 0) {
                    ready.bytes = pav_file_size(trusted_path);
                    if (ready.bytes < 0) {
                        ready.bytes = 0;
                    }
                }
            }
        } else {
            int installed = 0;

            if (ready.has_remote && loaded_file_ready(&row, trusted)) {
                char loaded_path[4096];
                char *served = NULL;

                loaded_path[0] = '\0';
                if (loaded_file_path(row.ra, row.rowid, trusted, loaded_path, sizeof(loaded_path)) == 0) {
                    served = read_file_all(loaded_path, NULL);
                }
                if (served != NULL) {
                    ready.remote_loaded = strstr(served, "pav-blob://") != NULL ? 1 : 0;
                    ready.bytes = (int64_t)strlen(served);
                    (void)pav_remote_view_store(row.rowid, served, pav_remote_view_generation());
                    installed = ready.remote_loaded;
                    free(served);
                }
            }
            if (!installed && ready.has_remote) {
                int embedded;

                fetch_loaded_pictures(&row, trusted);
                embedded = write_loaded_kind(&row, trusted);

                if (trusted) {
                    (void)write_loaded_kind(&row, 0);
                } else {
                    (void)write_loaded_kind(&row, 1);
                }
                if (embedded > 0) {
                    char loaded_path[4096];
                    char *served = NULL;

                    loaded_path[0] = '\0';
                    if (loaded_file_path(row.ra, row.rowid, trusted, loaded_path, sizeof(loaded_path)) == 0) {
                        served = read_file_all(loaded_path, NULL);
                    }
                    if (served != NULL) {
                        ready.remote_loaded = 1;
                        installed = 1;
                        ready.bytes = (int64_t)strlen(served);
                        (void)pav_remote_view_store(row.rowid, served, pav_remote_view_generation());
                        free(served);
                    }
                }
            }
            if (!installed) {
                pav_remote_view_clear();
            }
        }
        if (row.html_path != NULL && row.html_path[0] != '\0') {
            (void)pav_html_embed_ensure(row.rowid);
        }
        if (build_reply(id, &row, &ready, data, err) != 0) {
            html_ready_clear(&ready);
            mail_row_free(&row);
            return -1;
        }
        html_ready_clear(&ready);
    }
    touch_opened(row.rowid);
    mail_row_free(&row);
    (void)fetched;
    return 0;
}

void pav_print_clear(void) {
    pthread_mutex_lock(&g_print_mu);
    free(g_print_html);
    g_print_html = NULL;
    g_print_n = 0;
    pthread_mutex_unlock(&g_print_mu);
}

int pav_print_serve(char **out, size_t *out_n) {
    char *copy;

    if (out == NULL || out_n == NULL) {
        return -1;
    }
    *out = NULL;
    *out_n = 0;
    pthread_mutex_lock(&g_print_mu);
    if (g_print_html == NULL) {
        pthread_mutex_unlock(&g_print_mu);
        return 1;
    }
    copy = malloc(g_print_n + 1);
    if (copy == NULL) {
        pthread_mutex_unlock(&g_print_mu);
        return -1;
    }
    memcpy(copy, g_print_html, g_print_n + 1);
    *out = copy;
    *out_n = g_print_n;
    pthread_mutex_unlock(&g_print_mu);
    return 0;
}

typedef struct PrintBuf {
    char *p;
    size_t n;
    size_t cap;
} PrintBuf;

static int print_grow(PrintBuf *b, size_t add) {
    size_t need;
    size_t cap;
    char *next;

    if (add > SIZE_MAX - b->n - 1) {
        return -1;
    }
    need = b->n + add + 1;
    if (need <= b->cap) {
        return 0;
    }
    cap = b->cap == 0 ? 256 : b->cap;
    while (cap < need) {
        if (cap > SIZE_MAX / 2) {
            cap = need;
            break;
        }
        cap *= 2;
    }
    next = realloc(b->p, cap);
    if (next == NULL) {
        return -1;
    }
    b->p = next;
    b->cap = cap;
    return 0;
}

static int print_puts(PrintBuf *b, const char *s) {
    size_t n = strlen(s);

    if (print_grow(b, n) != 0) {
        return -1;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = '\0';
    return 0;
}

static int print_esc(PrintBuf *b, const char *s, size_t n) {
    size_t i;

    if (s == NULL) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        const char *rep = NULL;
        char ch = s[i];

        if (ch == '&') {
            rep = "&amp;";
        } else if (ch == '<') {
            rep = "&lt;";
        } else if (ch == '>') {
            rep = "&gt;";
        } else if (ch == '"') {
            rep = "&quot;";
        }
        if (rep != NULL) {
            if (print_puts(b, rep) != 0) {
                return -1;
            }
        } else {
            if (print_grow(b, 1) != 0) {
                return -1;
            }
            b->p[b->n++] = ch;
            b->p[b->n] = '\0';
        }
    }
    return 0;
}

static void print_size(int64_t size, char *out, size_t cap) {
    if (size < 0) {
        out[0] = '\0';
        return;
    }
    if (size < 1024) {
        snprintf(out, cap, "%lld b", (long long)size);
        return;
    }
    if (size < 1024 * 1024) {
        if (size % 1024 == 0) {
            snprintf(out, cap, "%lld kb", (long long)(size / 1024));
        } else {
            snprintf(out, cap, "%.1f kb", (double)size / 1024.0);
        }
        return;
    }
    if (size % (1024 * 1024) == 0) {
        snprintf(out, cap, "%lld mb", (long long)(size / (1024 * 1024)));
    } else {
        snprintf(out, cap, "%.2f mb", (double)size / (1024.0 * 1024.0));
    }
}

static int print_show_part(const char *mime, const char *disposition) {
    char mime_l[128];
    char disp_l[32];
    size_t i;

    mime_l[0] = '\0';
    disp_l[0] = '\0';
    if (mime != NULL) {
        for (i = 0; mime[i] != '\0' && i + 1 < sizeof(mime_l); i++) {
            unsigned char c = (unsigned char)mime[i];

            mime_l[i] = (char)(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
        }
        mime_l[i] = '\0';
    }
    if (disposition != NULL) {
        for (i = 0; disposition[i] != '\0' && i + 1 < sizeof(disp_l); i++) {
            unsigned char c = (unsigned char)disposition[i];

            disp_l[i] = (char)(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
        }
        disp_l[i] = '\0';
    }
    if (strncmp(mime_l, "multipart/", 10) == 0) {
        return 0;
    }
    if ((strcmp(mime_l, "text/plain") == 0 || strcmp(mime_l, "text/html") == 0) && strcmp(disp_l, "attachment") != 0) {
        return 0;
    }
    return 1;
}

static int print_wrap(PrintBuf *body, char **out, size_t *out_n) {
    static const char head[] =
        "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><style>"
        "html,body{margin:0;background:#fff;color:#000}"
        "pre,table{margin:1rem;font:14px/1.4 ui-monospace,monospace;white-space:pre-wrap}"
        "table{border-collapse:collapse;font-family:sans-serif;white-space:normal}"
        "td,th{border:1px solid #bbb;padding:4px 8px;text-align:left}"
        "</style></head><body>";
    static const char tail[] = "</body></html>";
    PrintBuf doc = {0};

    if (print_puts(&doc, head) != 0 || print_puts(&doc, body->p != NULL ? body->p : "") != 0 ||
        print_puts(&doc, tail) != 0) {
        free(doc.p);
        return -1;
    }
    *out = doc.p;
    *out_n = doc.n;
    return 0;
}

static int print_plain(MailRow *row, PrintBuf *body) {
    char *text;
    int omitted = 0;

    text = read_inline(row->text_path, &omitted);
    if (text == NULL) {
        return -1;
    }
    if (print_puts(body, "<pre>") != 0) {
        free(text);
        return -1;
    }
    if (omitted) {
        if (print_puts(body, "This message is too large to show as plain text.") != 0) {
            free(text);
            return -1;
        }
    } else if (text[0] == '\0') {
        if (print_puts(body, "This message has no plain text.") != 0) {
            free(text);
            return -1;
        }
    } else if (print_esc(body, text, strlen(text)) != 0) {
        free(text);
        return -1;
    }
    free(text);
    return print_puts(body, "</pre>");
}

static int print_attachments(MailRow *row, PrintBuf *body) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    static const char k_sql[] =
        "SELECT name, mime, size, disposition FROM attachment WHERE email_rowid = ? ORDER BY part_id";
    int shown = 0;

    if (print_puts(body, "<table><thead><tr><th>Filename</th><th>Type</th><th>Size</th></tr></thead><tbody>") != 0) {
        return -1;
    }
    if (pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "body.print.attach", k_sql, &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, row->rowid) != 0) {
        pav_db_read_end(read);
        return -1;
    }
    while (pav_db_step(stmt) == SQLITE_ROW) {
        const char *name = (const char *)sqlite3_column_text(stmt, 0);
        const char *mime = (const char *)sqlite3_column_text(stmt, 1);
        const char *disp = (const char *)sqlite3_column_text(stmt, 3);
        char size_text[32];

        if (!print_show_part(mime, disp)) {
            continue;
        }
        print_size(sqlite3_column_int64(stmt, 2), size_text, sizeof(size_text));
        if (print_puts(body, "<tr><td>") != 0 || print_esc(body, name != NULL ? name : "", name != NULL ? strlen(name) : 0) != 0 ||
            print_puts(body, "</td><td>") != 0 ||
            print_esc(body, mime != NULL ? mime : "", mime != NULL ? strlen(mime) : 0) != 0 || print_puts(body, "</td><td>") != 0 ||
            print_esc(body, size_text, strlen(size_text)) != 0 || print_puts(body, "</td></tr>") != 0) {
            pav_db_read_end(read);
            return -1;
        }
        shown = 1;
    }
    pav_db_read_end(read);
    if (!shown && print_puts(body, "<tr><td colspan=\"3\">No attachments.</td></tr>") != 0) {
        return -1;
    }
    return print_puts(body, "</tbody></table>");
}

static int print_text_tab(MailRow *row, const char *pane, PrintBuf *body) {
    char *text = NULL;
    size_t n = 0;
    int rc = serve_text_pane(row->rowid, pane, &text, &n);

    if (rc != 0) {
        free(text);
        return rc;
    }
    if (print_puts(body, "<pre>") != 0 || print_esc(body, text, n) != 0 || print_puts(body, "</pre>") != 0) {
        free(text);
        return -1;
    }
    free(text);
    return 0;
}

/* Consume the body and replace the held document only on success. */
static int print_finish(PrintBuf *body, int built, json_t **data, PavError *err) {
    char *doc = NULL;
    size_t doc_n = 0;
    json_t *obj;

    if (built != 0 || print_wrap(body, &doc, &doc_n) != 0) {
        free(body->p);
        pav_error_set(err, "internal", "cannot build print document", 0);
        return -1;
    }
    free(body->p);
    obj = json_pack("{s:s}", "url", "pav-html://print/1");
    if (obj == NULL) {
        free(doc);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    pthread_mutex_lock(&g_print_mu);
    free(g_print_html);
    g_print_html = doc;
    g_print_n = doc_n;
    pthread_mutex_unlock(&g_print_mu);
    *data = obj;
    return 0;
}

static int print_account_fields(PrintBuf *body, json_t *account) {
    /* Only these settings, as text. Never render an icon or open a CA file. */
    static const struct {
        const char *key;
        const char *label;
    } fields[] = {
        {NULL, "Account"}, {"number", "Number"}, {"name", "Name"}, {"id", "Account ID"},
        {"enabled", "Enabled"}, {"groupName", "Group"}, {"color", "Color"},
        {"displayName", "Display name"}, {"organization", "Organization"},
        {"email", "Email"}, {"replyAddress", "Reply address"},
        {NULL, "Connection"}, {"username", "Username"}, {"auth", "Authentication"},
        {"kind", "Account type"}, {"mailVia", "Mail protocol"},
        {"sessionUrl", "Session URL"}, {"sessionOn", "Session enabled"},
        {"apiUrl", "API URL"}, {"apiOn", "API enabled"}, {"apiUrlDetected", "Detected API URL"},
        {"imapHost", "IMAP host"}, {"imapPort", "IMAP port"}, {"imapSecurity", "IMAP security"},
        {"imapOn", "IMAP enabled"}, {"smtpHost", "SMTP host"}, {"smtpPort", "SMTP port"},
        {"smtpSecurity", "SMTP security"}, {"smtpOn", "SMTP enabled"},
        {"caFile", "CA bundle path"}, {"caOn", "CA bundle enabled"},
        {NULL, "Synchronization"}, {"syncMail", "Mail"}, {"syncContacts", "Contacts"},
        {"syncCalendars", "Calendars"}, {"syncFiles", "Files"}, {"fetchBodies", "Fetch message bodies"}
    };
    size_t i;

    if (print_puts(body, "<table style=\"width:calc(100% - 2rem);table-layout:fixed;overflow-wrap:anywhere;"
                         "font-size:12px\"><caption style=\"font-size:20px;font-weight:bold;text-align:left;"
                         "padding-bottom:8px\">Account settings</caption><colgroup><col style=\"width:30%\">"
                         "<col></colgroup><tbody>") != 0) {
        return -1;
    }
    for (i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
        const char *key = fields[i].key;
        json_t *value;
        const char *text;
        char number[32];
        size_t n;

        if (key == NULL) {
            if (print_puts(body, "<tr><th colspan=\"2\" style=\"background:#eee;font-size:14px\">") != 0 ||
                print_puts(body, fields[i].label) != 0 || print_puts(body, "</th></tr>") != 0) {
                return -1;
            }
            continue;
        }
        value = json_object_get(account, key);
        text = json_string_value(value);
        if (json_is_boolean(value)) {
            text = json_is_true(value) ? "Yes" : "No";
        } else if (json_is_integer(value)) {
            snprintf(number, sizeof(number), "%lld", (long long)json_integer_value(value));
            text = number;
        }
        if (text == NULL || text[0] == '\0') {
            continue;
        }
        n = strlen(text);
        if (strcmp(key, "sessionUrl") == 0 || strcmp(key, "apiUrl") == 0 || strcmp(key, "apiUrlDetected") == 0) {
            /* Queries, fragments and URL credentials do not belong on paper. */
            n = strcspn(text, "?#");
            if (memchr(text, '@', n) != NULL) {
                text = "Withheld";
                n = strlen(text);
            }
        }
        if (print_puts(body, "<tr><th scope=\"row\">") != 0 || print_puts(body, fields[i].label) != 0 ||
            print_puts(body, "</th><td>") != 0 || print_esc(body, text, n) != 0 ||
            print_puts(body, "</td></tr>") != 0) {
            return -1;
        }
    }
    return print_puts(body, "</tbody></table>");
}

int pav_print_account_sheet(json_t *account, json_t **data, PavError *err) {
    PrintBuf body = {0};
    int built = print_account_fields(&body, account);

    return print_finish(&body, built, data, err);
}

int pav_cmd_message_print(json_t *args, json_t **data, PavError *err) {
    const char *key;
    json_t *value;
    const char *id = NULL;
    const char *tab = NULL;
    int saw_id = 0;
    int saw_tab = 0;
    MailRow row;
    PrintBuf body = {0};
    int built;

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
        } else if (strcmp(key, "tab") == 0) {
            if (!json_is_string(value) || json_string_value(value)[0] == '\0') {
                pav_error_set(err, "bad_args", "tab is required", 0);
                return -1;
            }
            tab = json_string_value(value);
            saw_tab = 1;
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
    if (!saw_tab || (strcmp(tab, "plain") != 0 && strcmp(tab, "attachments") != 0 && strcmp(tab, "header") != 0 &&
                     strcmp(tab, "source") != 0)) {
        pav_error_set(err, "bad_args", "tab is required", 0);
        return -1;
    }
    memset(&row, 0, sizeof(row));
    if (load_row(id, &row) != 0) {
        pav_error_set(err, "internal", "cannot read message", 0);
        return -1;
    }
    if (!row.found) {
        mail_row_free(&row);
        pav_error_set(err, "not_found", "unknown message", 0);
        return -1;
    }
    if (!row.cache) {
        mail_row_free(&row);
        pav_error_set(err, "not_ready", "message body is not stored", 0);
        return -1;
    }
    if (strcmp(tab, "plain") == 0) {
        built = print_plain(&row, &body);
    } else if (strcmp(tab, "attachments") == 0) {
        built = print_attachments(&row, &body);
    } else {
        built = print_text_tab(&row, tab, &body);
    }
    mail_row_free(&row);
    if (built == 1) {
        free(body.p);
        pav_error_set(err, "not_ready", "print document is not stored", 0);
        return -1;
    }
    return print_finish(&body, built, data, err);
}

int pav_body_ensure(const char *wire_id, const char *activity_kind, PavError *err) {
    MailRow row;
    BodyJob *job = NULL;

    if (wire_id == NULL || strncmp(wire_id, "msg:", 4) != 0) {
        pav_error_set(err, "bad_args", "id is required", 0);
        return -1;
    }
    if (load_row(wire_id, &row) != 0) {
        pav_error_set(err, "internal", "cannot read message", 0);
        return -1;
    }
    if (!row.found) {
        mail_row_free(&row);
        pav_error_set(err, "not_found", "unknown message", 0);
        return -1;
    }
    if (row.cache && row.store_version >= PAV_BODY_STORE_VERSION) {
        mail_row_free(&row);
        return 0;
    }
    job = job_new(&row);
    if (job == NULL || fill_session(job, row.session_json, err) != 0) {
        if (err->code[0] == '\0') {
            pav_error_set(err, "internal", "out of memory", 0);
        }
        job_free(job);
        mail_row_free(&row);
        return -1;
    }
    if (activity_kind != NULL && activity_kind[0] != '\0') {
        copy_fit(job->activity_kind, sizeof(job->activity_kind), activity_kind);
    }
    job->wait = 1;
    if (row.cache) {
        pav_sync_set_body_hold(job->account_id, 1);
        slot_user(job->account_id, 1);
        open_begin(job);
        job->activity = pav_activity_begin(job->activity_kind[0] != '\0' ? job->activity_kind : "body.fetch",
                                          job->account_id, job->email_id, 1, 0);
        if (submit_download(job) != 0 || wait_net(job) != 0 || job->cancelled ||
            pav_activity_cancelled(job->activity) || finish_download_file(job) != 0 ||
            pav_work_call(store_path_job, job) != 0) {
            if (job->tmp_path[0] != '\0') {
                remove(job->tmp_path);
            }
            map_status(job, 0, err);
            if (job->activity > 0) {
                pav_activity_end(job->activity, PAV_ACT_FAILED, err->message);
            }
            open_end(job);
            slot_user(job->account_id, -1);
            pav_sync_set_body_hold(job->account_id, 0);
            job_free(job);
            mail_row_free(&row);
            return -1;
        }
        if (job->activity > 0) {
            pav_activity_end(job->activity, PAV_ACT_DONE, NULL);
        }
        open_end(job);
        slot_user(job->account_id, -1);
        pav_sync_set_body_hold(job->account_id, 0);
        job_free(job);
        mail_row_free(&row);
        return 0;
    }
    if (run_fetch(job, err) != 0) {
        job_free(job);
        mail_row_free(&row);
        return -1;
    }
    job_free(job);
    mail_row_free(&row);
    return 0;
}

int pav_body_download_raw(const char *wire_id, const char *dest, PavError *err) {
    MailRow row;
    BodyJob *job = NULL;

    if (dest == NULL || dest[0] == '\0' || !pav_path_is_absolute(dest)) {
        pav_error_set(err, "bad_args", "path is required", 0);
        return -1;
    }
    if (wire_id == NULL || strncmp(wire_id, "msg:", 4) != 0) {
        pav_error_set(err, "bad_args", "id is required", 0);
        return -1;
    }
    if (pav_exists(dest) && !pav_is_dir(dest)) {
        return 0;
    }
    if (load_row(wire_id, &row) != 0) {
        pav_error_set(err, "internal", "cannot read message", 0);
        return -1;
    }
    if (!row.found) {
        mail_row_free(&row);
        pav_error_set(err, "not_found", "unknown message", 0);
        return -1;
    }
    job = job_new(&row);
    if (job == NULL || fill_session(job, row.session_json, err) != 0) {
        if (err->code[0] == '\0') {
            pav_error_set(err, "internal", "out of memory", 0);
        }
        job_free(job);
        mail_row_free(&row);
        return -1;
    }
    copy_fit(job->activity_kind, sizeof(job->activity_kind), "attachment.download");
    job->wait = 1;
    pav_sync_set_body_hold(job->account_id, 1);
    slot_user(job->account_id, 1);
    open_begin(job);
    job->activity = pav_activity_begin("attachment.download", job->account_id, job->email_id, 1, 0);
    if (submit_download(job) != 0 || wait_net(job) != 0 || job->cancelled ||
        pav_activity_cancelled(job->activity) || finish_download_file(job) != 0) {
        if (job->tmp_path[0] != '\0') {
            remove(job->tmp_path);
        }
        map_status(job, 0, err);
        if (job->activity > 0) {
            pav_activity_end(job->activity, PAV_ACT_FAILED, err->message);
        }
        open_end(job);
        slot_user(job->account_id, -1);
        pav_sync_set_body_hold(job->account_id, 0);
        job_free(job);
        mail_row_free(&row);
        return -1;
    }
    if (rename(job->final_path, dest) != 0) {
        FILE *in = fopen(job->final_path, "rb");
        FILE *out = fopen(dest, "wb");
        unsigned char buf[65536];
        size_t n;
        int bad = in == NULL || out == NULL;

        while (!bad && (n = fread(buf, 1, sizeof(buf), in)) > 0) {
            if (fwrite(buf, 1, n, out) != n) {
                bad = 1;
            }
        }
        if (in != NULL) {
            fclose(in);
        }
        if (out != NULL && fclose(out) != 0) {
            bad = 1;
        }
        remove(job->final_path);
        if (bad) {
            remove(dest);
            pav_error_set(err, "internal", "cannot write raw message", 0);
            if (job->activity > 0) {
                pav_activity_end(job->activity, PAV_ACT_FAILED, err->message);
            }
            open_end(job);
            slot_user(job->account_id, -1);
            pav_sync_set_body_hold(job->account_id, 0);
            job_free(job);
            mail_row_free(&row);
            return -1;
        }
    }
    (void)pav_file_private(dest);
    if (job->activity > 0) {
        pav_activity_end(job->activity, PAV_ACT_DONE, NULL);
    }
    open_end(job);
    slot_user(job->account_id, -1);
    pav_sync_set_body_hold(job->account_id, 0);
    job_free(job);
    mail_row_free(&row);
    return 0;
}

int pav_blob_owned(const char *ra, const char *hash) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    int owned = 0;
    static const char k_sql[] =
        "SELECT 1 FROM attachment a JOIN email e ON e.rowid = a.email_rowid "
        "WHERE e.ra_id = ? AND a.blob_id = ? "
        "UNION SELECT 1 FROM remote_image r JOIN email e ON e.rowid = r.email_rowid "
        "WHERE e.ra_id = ? AND r.blob_id = ? "
        "UNION SELECT 1 FROM draft_local WHERE ra_id = ? AND json LIKE '%' || ? || '%' "
        "UNION SELECT 1 FROM signature_part p JOIN identity i ON i.signature_id = p.signature_id "
        "WHERE i.ra_id = ? AND p.blob_id = ? "
        "UNION SELECT 1 FROM signature_part WHERE blob_id = ? LIMIT 1";

    if (ra == NULL || ra[0] == '\0' || hash == NULL || hash[0] == '\0') {
        return 0;
    }
    if (pav_db_read_begin(&read) != 0) {
        return 0;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "body.blob.owned", k_sql, &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, ra) != 0 || pav_db_bind_text(stmt, 2, hash) != 0 ||
        pav_db_bind_text(stmt, 3, ra) != 0 || pav_db_bind_text(stmt, 4, hash) != 0 ||
        pav_db_bind_text(stmt, 5, ra) != 0 || pav_db_bind_text(stmt, 6, hash) != 0 ||
        pav_db_bind_text(stmt, 7, ra) != 0 || pav_db_bind_text(stmt, 8, hash) != 0 ||
        pav_db_bind_text(stmt, 9, hash) != 0) {
        pav_db_read_end(read);
        return 0;
    }
    owned = pav_db_step(stmt) == SQLITE_ROW;
    pav_db_read_end(read);
    return owned;
}

int pav_blob_read(const char *ra, const char *hash, unsigned char **out, size_t *out_n, char *mime, size_t mime_n) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    const char *type;
    char path[4096];
    char *bytes;
    size_t n = 0;
    static const char k_sql[] =
        "SELECT mime FROM ("
        "SELECT a.mime AS mime FROM attachment a JOIN email e ON e.rowid = a.email_rowid "
        "WHERE e.ra_id = ? AND a.blob_id = ? "
        "UNION ALL SELECT r.mime FROM remote_image r JOIN email e ON e.rowid = r.email_rowid "
        "WHERE e.ra_id = ? AND r.blob_id = ? "
        "UNION ALL SELECT mime FROM signature_part WHERE blob_id = ?) LIMIT 1";

    if (out == NULL || out_n == NULL) {
        return -1;
    }
    *out = NULL;
    *out_n = 0;
    if (mime != NULL && mime_n > 0) {
        mime[0] = '\0';
    }
    if (!pav_blob_owned(ra, hash) || pav_blob_shared_path(hash, path, sizeof(path)) != 0) {
        return 1;
    }
    if (mime != NULL && mime_n > 0 && pav_db_read_begin(&read) == 0) {
        if (pav_db_prepare(pav_db_read_handle(read), "body.blob.mime", k_sql, &stmt) == 0 &&
            pav_db_bind_text(stmt, 1, ra) == 0 && pav_db_bind_text(stmt, 2, hash) == 0 &&
            pav_db_bind_text(stmt, 3, ra) == 0 && pav_db_bind_text(stmt, 4, hash) == 0 &&
            pav_db_bind_text(stmt, 5, hash) == 0 && pav_db_step(stmt) == SQLITE_ROW) {
            type = (const char *)sqlite3_column_text(stmt, 0);
            if (type != NULL && type[0] != '\0') {
                size_t len = strlen(type);

                if (len + 1 <= mime_n) {
                    memcpy(mime, type, len + 1);
                }
            }
        }
        pav_db_read_end(read);
    }
    bytes = read_file_all(path, &n);
    if (bytes == NULL) {
        return 1;
    }
    *out = (unsigned char *)bytes;
    *out_n = n;
    return 0;
}

static int photo_blob_match(json_t *card, const char *blob_id, char *mime, size_t mime_n) {
    json_t *photos;
    const char *key;
    json_t *item;

    photos = json_object_get(card, "photos");
    if (!json_is_object(photos) || blob_id == NULL) {
        return 0;
    }
    json_object_foreach(photos, key, item) {
        const char *id;
        const char *type;

        (void)key;
        if (!json_is_object(item)) {
            continue;
        }
        id = json_string_value(json_object_get(item, "blobId"));
        if (id == NULL || strcmp(id, blob_id) != 0) {
            continue;
        }
        type = json_string_value(json_object_get(item, "mediaType"));
        if (mime != NULL && mime_n > 0) {
            if (type != NULL && strncmp(type, "image/", 6) == 0 && strlen(type) + 1 <= mime_n) {
                memcpy(mime, type, strlen(type) + 1);
            } else {
                memcpy(mime, "image/png", 10);
            }
        }
        return 1;
    }
    return 0;
}

int pav_contact_photo_read(const char *ra, const char *blob_id, unsigned char **out, size_t *out_n, char *mime,
                           size_t mime_n) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    char path[4096];
    char *bytes;
    size_t n = 0;
    int found = 0;

    if (out == NULL || out_n == NULL) {
        return -1;
    }
    *out = NULL;
    *out_n = 0;
    if (mime != NULL && mime_n > 0) {
        mime[0] = '\0';
    }
    if (ra == NULL || ra[0] == '\0' || blob_id == NULL || blob_id[0] == '\0') {
        return 1;
    }
    if (pav_db_read_begin(&read) != 0) {
        return 1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "body.contact.photo",
                       "SELECT card_json FROM contact WHERE ra_id = ?", &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, ra) != 0) {
        pav_db_read_end(read);
        return -1;
    }
    while (pav_db_step(stmt) == SQLITE_ROW) {
        const char *raw = (const char *)sqlite3_column_text(stmt, 0);
        json_t *card;

        if (raw == NULL || raw[0] == '\0') {
            continue;
        }
        card = json_loads(raw, 0, NULL);
        if (card != NULL && photo_blob_match(card, blob_id, mime, mime_n)) {
            found = 1;
            json_decref(card);
            break;
        }
        json_decref(card);
    }
    pav_db_read_end(read);
    if (!found || pav_blob_path(ra, blob_id, path, sizeof(path)) != 0) {
        return 1;
    }
    bytes = read_file_all(path, &n);
    if (bytes == NULL) {
        return 1;
    }
    *out = (unsigned char *)bytes;
    *out_n = n;
    return 0;
}
