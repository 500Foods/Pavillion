/* M-6. Optimistic mail mutations, the op_queue, and undo. The local apply
   and the queue row are one pav_db_write job. The net thread sends the
   JMAP call. The sync thread applies the reduced result. */

#define _POSIX_C_SOURCE 200809L

#include "pav_opqueue.h"

#include "pav_contact.h"
#include "pav_blob.h"
#include "pav_draft.h"
#include "pav_icon.h"

#include "account.h"
#include "dispatch.h"
#include "pav_activity.h"
#include "pav_config.h"
#include "pav_db.h"
#include "pav_jmap.h"
#include "pav_mark.h"
#include "pav_net.h"
#include "pav_platform.h"
#include "pav_sync.h"
#include "pavillion.h"

#include <jansson.h>
#include <sqlite3.h>

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define KIND_MAX 32
#define KIND_CAP 32
#define RA_MAX 256
#define ID_MAX 256
#define STATE_MAX 128
#define HOLD_MS_DEFAULT 5000
#define RETRY_MAX 8
#define PAYLOAD_MAX 65536

typedef struct PavOpKind {
    char kind[KIND_MAX];
    PavOpApply apply_local;
    PavOpBuild build_request;
    PavOpResult on_result;
} PavOpKind;

typedef struct EnqJob {
    char ra_id[RA_MAX];
    char kind[KIND_MAX];
    json_t *payload;
    int hold;
    int64_t now_ms;
    int64_t hold_ms;
    int64_t op_id;
    char err[160];
} EnqJob;

typedef struct UndoJob {
    int64_t op_id;
    int64_t now_ms;
    char err[160];
    int missing;
    int too_late;
} UndoJob;

typedef struct FlushPick {
    int64_t op_id;
    char ra_id[RA_MAX];
    char kind[KIND_MAX];
    char *payload;
    char *base_state;
    char last_error[160];
    char skip_account[64];
    int attempts;
    int found;
} FlushPick;

typedef struct NetInfo {
    char account_id[64];
    char jmap_id[128];
    char api_url[2048];
    char ca_file[1024];
    char username[256];
    char auth[32];
    char keyring_user[192];
    char email_state[STATE_MAX];
    char mailbox_state[STATE_MAX];
    char ab_state[STATE_MAX];
    char card_state[STATE_MAX];
} NetInfo;

typedef struct OpReq {
    int64_t op_id;
    char ra_id[RA_MAX];
    char kind[KIND_MAX];
    char *payload;
    char *body;
    char url[2048];
    char ca_file[1024];
    char keyring_user[192];
    char username[256];
    char auth_method[32];
    char account_id[64];
    PavReq req;
} OpReq;

typedef struct OpResult {
    int kind;
    int64_t op_id;
    int status;
    int auth_rc;
    int parsed;
    char error[160];
    json_t *method_responses;
} OpResult;

typedef struct ResultJob {
    int64_t op_id;
    char ra_id[RA_MAX];
    char kind[KIND_MAX];
    json_t *payload;
    json_t *response;
    int status;
    int network;
    int mismatch;
    int not_found;
    int meaningful;
    int attempts;
    char last_error[160];
    char new_state[STATE_MAX];
    char err[160];
} ResultJob;

static PavOpKind g_kinds[KIND_CAP];
static int g_kind_n;
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static int g_alive;
static int g_flushing;
static int g_kick_again;
static int64_t g_flush_op;
static int g_hold_ms = HOLD_MS_DEFAULT;
static int64_t g_activity;
static char g_mismatch_account[64];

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

static void copy_fit(char *dst, size_t n, const char *src) {
    if (dst == NULL || n == 0) {
        return;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    strncpy(dst, src, n - 1);
    dst[n - 1] = '\0';
}

static int64_t now_ms(void) {
    int64_t now = pav_now_ms();

    return now > 0 ? now : 0;
}

static PavOpKind *find_kind(const char *kind) {
    int i;

    if (kind == NULL) {
        return NULL;
    }
    for (i = 0; i < g_kind_n; i++) {
        if (strcmp(g_kinds[i].kind, kind) == 0) {
            return &g_kinds[i];
        }
    }
    return NULL;
}

int pav_op_register(const char *kind, PavOpApply apply_local, PavOpBuild build_request, PavOpResult on_result) {
    PavOpKind *slot;

    if (kind == NULL || kind[0] == '\0' || strlen(kind) >= KIND_MAX || apply_local == NULL ||
        build_request == NULL || on_result == NULL) {
        return -1;
    }
    pthread_mutex_lock(&g_mu);
    slot = find_kind(kind);
    if (slot != NULL) {
        slot->apply_local = apply_local;
        slot->build_request = build_request;
        slot->on_result = on_result;
        pthread_mutex_unlock(&g_mu);
        return 0;
    }
    if (g_kind_n >= KIND_CAP) {
        pthread_mutex_unlock(&g_mu);
        return -1;
    }
    copy_fit(g_kinds[g_kind_n].kind, sizeof(g_kinds[g_kind_n].kind), kind);
    g_kinds[g_kind_n].apply_local = apply_local;
    g_kinds[g_kind_n].build_request = build_request;
    g_kinds[g_kind_n].on_result = on_result;
    g_kind_n++;
    pthread_mutex_unlock(&g_mu);
    return 0;
}

static int split_ra(const char *ra_id, char *account_id, size_t account_n, char *jmap_id, size_t jmap_n) {
    const char *slash;

    if (ra_id == NULL || account_id == NULL || jmap_id == NULL) {
        return -1;
    }
    slash = strchr(ra_id, '/');
    if (slash == NULL || slash == ra_id || slash[1] == '\0') {
        return -1;
    }
    if ((size_t)(slash - ra_id) >= account_n || strlen(slash + 1) >= jmap_n) {
        return -1;
    }
    memcpy(account_id, ra_id, (size_t)(slash - ra_id));
    account_id[slash - ra_id] = '\0';
    copy_fit(jmap_id, jmap_n, slash + 1);
    return 0;
}

static json_t *load_json(const char *text) {
    json_error_t err;
    json_t *obj;

    if (text == NULL || text[0] == '\0') {
        return json_object();
    }
    obj = json_loads(text, 0, &err);
    if (obj == NULL) {
        return json_object();
    }
    return obj;
}

static char *dump_json(const json_t *obj) {
    if (obj == NULL) {
        return dup_text("{}");
    }
    return json_dumps(obj, JSON_COMPACT);
}

static int email_rowid(sqlite3 *db, const char *ra_id, const char *email_id, int64_t *rowid) {
    sqlite3_stmt *stmt = NULL;
    int rc;

    if (pav_db_prepare(db, "op.email_row", "SELECT rowid FROM email WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, email_id) != 0) {
        return -1;
    }
    rc = pav_db_step(stmt);
    if (rc == SQLITE_ROW) {
        *rowid = sqlite3_column_int64(stmt, 0);
        return 1;
    }
    return rc == SQLITE_DONE ? 0 : -1;
}

static int set_keyword_flag(json_t *kw, const char *name, int on) {
    if (on) {
        return json_object_set_new(kw, name, json_true());
    }
    json_object_del(kw, name);
    return 0;
}

static void refresh_flag_columns(const json_t *kw, int *seen, int *flagged, int *answered, int *forwarded, int *draft,
                                 int *junk) {
    *seen = json_is_true(json_object_get(kw, "$seen")) ? 1 : 0;
    *flagged = json_is_true(json_object_get(kw, "$flagged")) ? 1 : 0;
    *answered = json_is_true(json_object_get(kw, "$answered")) ? 1 : 0;
    *forwarded = json_is_true(json_object_get(kw, "$forwarded")) ? 1 : 0;
    *draft = json_is_true(json_object_get(kw, "$draft")) ? 1 : 0;
    *junk = json_is_true(json_object_get(kw, "$junk")) ? 1 : 0;
}

static int apply_flags(sqlite3 *db, const char *ra_id, json_t *payload, json_t **undo_out) {
    const char *email_id = json_string_value(json_object_get(payload, "id"));
    sqlite3_stmt *stmt = NULL;
    json_t *kw;
    json_t *undo;
    json_t *add;
    json_t *remove;
    const char *keywords = NULL;
    int64_t rowid = 0;
    int found;
    int seen = 0;
    int flagged = 0;
    int answered = 0;
    int forwarded = 0;
    int draft = 0;
    int junk = 0;
    char *text;
    size_t i;

    if (email_id == NULL || email_id[0] == '\0') {
        return -1;
    }
    found = email_rowid(db, ra_id, email_id, &rowid);
    if (found <= 0) {
        return found == 0 ? 1 : -1;
    }
    if (pav_db_prepare(db, "op.email_kw", "SELECT keywords FROM email WHERE rowid = ?", &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, rowid) != 0) {
        return -1;
    }
    if (pav_db_step(stmt) == SQLITE_ROW) {
        keywords = (const char *)sqlite3_column_text(stmt, 0);
    }
    kw = load_json(keywords);
    undo = json_object();
    if (kw == NULL || undo == NULL || json_object_set(undo, "keywords", kw) != 0 ||
        json_object_set_new(undo, "id", json_string(email_id)) != 0) {
        json_decref(kw);
        json_decref(undo);
        return -1;
    }
    if (json_is_object(json_object_get(payload, "replace"))) {
        json_t *next = json_deep_copy(json_object_get(payload, "replace"));
        static const char *const marks[] = {"heart", "star", "bookmark", "tag", "clock", "briefcase", NULL};
        int mi;

        if (next == NULL) {
            json_decref(kw);
            json_decref(undo);
            return -1;
        }
        for (mi = 0; marks[mi] != NULL; mi++) {
            if (json_is_true(json_object_get(kw, marks[mi]))) {
                json_object_set_new(next, marks[mi], json_true());
            }
        }
        json_decref(kw);
        kw = next;
    } else {
        if (json_is_boolean(json_object_get(payload, "seen"))) {
            set_keyword_flag(kw, "$seen", json_is_true(json_object_get(payload, "seen")));
        }
        if (json_is_boolean(json_object_get(payload, "flagged"))) {
            set_keyword_flag(kw, "$flagged", json_is_true(json_object_get(payload, "flagged")));
        }
        if (json_is_boolean(json_object_get(payload, "answered"))) {
            set_keyword_flag(kw, "$answered", json_is_true(json_object_get(payload, "answered")));
        }
        if (json_is_boolean(json_object_get(payload, "forwarded"))) {
            set_keyword_flag(kw, "$forwarded", json_is_true(json_object_get(payload, "forwarded")));
        }
        add = json_object_get(payload, "add");
        remove = json_object_get(payload, "remove");
        if (json_is_array(add)) {
            for (i = 0; i < json_array_size(add); i++) {
                const char *name = json_string_value(json_array_get(add, i));

                if (name != NULL && name[0] != '\0') {
                    json_object_set_new(kw, name, json_true());
                }
            }
        }
        if (json_is_array(remove)) {
            for (i = 0; i < json_array_size(remove); i++) {
                const char *name = json_string_value(json_array_get(remove, i));

                if (name != NULL) {
                    json_object_del(kw, name);
                }
            }
        }
    }
    refresh_flag_columns(kw, &seen, &flagged, &answered, &forwarded, &draft, &junk);
    text = dump_json(kw);
    json_decref(kw);
    if (text == NULL) {
        json_decref(undo);
        return -1;
    }
    if (pav_db_prepare(db, "op.email_kw_upd",
                       "UPDATE email SET keywords = ?, seen = ?, flagged = ?, answered = ?, forwarded = ?, "
                       "draft = ?, junk = ? WHERE rowid = ?",
                       &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, text) != 0 || pav_db_bind_int(stmt, 2, seen) != 0 ||
        pav_db_bind_int(stmt, 3, flagged) != 0 || pav_db_bind_int(stmt, 4, answered) != 0 ||
        pav_db_bind_int(stmt, 5, forwarded) != 0 || pav_db_bind_int(stmt, 6, draft) != 0 ||
        pav_db_bind_int(stmt, 7, junk) != 0 || pav_db_bind_int64(stmt, 8, rowid) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
        free(text);
        json_decref(undo);
        return -1;
    }
    free(text);
    *undo_out = undo;
    return 0;
}

static json_t *mailbox_ids_of(sqlite3 *db, int64_t rowid) {
    sqlite3_stmt *stmt = NULL;
    json_t *ids = json_object();

    if (ids == NULL) {
        return NULL;
    }
    if (pav_db_prepare(db, "op.email_boxes", "SELECT mailbox_id FROM email_mailbox WHERE email_rowid = ?", &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, rowid) != 0) {
        json_decref(ids);
        return NULL;
    }
    while (pav_db_step(stmt) == SQLITE_ROW) {
        const char *id = (const char *)sqlite3_column_text(stmt, 0);

        if (id != NULL) {
            json_object_set_new(ids, id, json_true());
        }
    }
    return ids;
}

static int replace_mailboxes(sqlite3 *db, const char *ra_id, int64_t rowid, json_t *mailbox_ids, int64_t received_at) {
    sqlite3_stmt *stmt = NULL;
    const char *key;
    json_t *val;

    if (pav_db_prepare(db, "op.email_box_del", "DELETE FROM email_mailbox WHERE email_rowid = ?", &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, rowid) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
        return -1;
    }
    json_object_foreach(mailbox_ids, key, val) {
        if (!json_is_true(val) || key == NULL || key[0] == '\0') {
            continue;
        }
        if (pav_db_prepare(db, "op.email_box_ins",
                           "INSERT OR IGNORE INTO email_mailbox (email_rowid, ra_id, mailbox_id, received_at) "
                           "VALUES (?, ?, ?, ?)",
                           &stmt) != 0 ||
            pav_db_bind_int64(stmt, 1, rowid) != 0 || pav_db_bind_text(stmt, 2, ra_id) != 0 ||
            pav_db_bind_text(stmt, 3, key) != 0 || pav_db_bind_int64(stmt, 4, received_at) != 0 ||
            pav_db_step(stmt) != SQLITE_DONE) {
            return -1;
        }
    }
    return 0;
}

static int apply_move(sqlite3 *db, const char *ra_id, json_t *payload, json_t **undo_out) {
    const char *email_id = json_string_value(json_object_get(payload, "id"));
    const char *mailbox_id = json_string_value(json_object_get(payload, "mailboxId"));
    sqlite3_stmt *stmt = NULL;
    json_t *undo;
    json_t *prev;
    json_t *next;
    int64_t rowid = 0;
    int64_t received_at = 0;
    int found;

    if (email_id == NULL) {
        return -1;
    }
    if (!json_is_object(json_object_get(payload, "mailboxIds")) &&
        (mailbox_id == NULL || mailbox_id[0] == '\0')) {
        return -1;
    }
    found = email_rowid(db, ra_id, email_id, &rowid);
    if (found <= 0) {
        return found == 0 ? 1 : -1;
    }
    if (pav_db_prepare(db, "op.email_recv", "SELECT received_at FROM email WHERE rowid = ?", &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, rowid) != 0) {
        return -1;
    }
    if (pav_db_step(stmt) == SQLITE_ROW) {
        received_at = sqlite3_column_int64(stmt, 0);
    }
    prev = mailbox_ids_of(db, rowid);
    next = json_is_object(json_object_get(payload, "mailboxIds"))
               ? json_deep_copy(json_object_get(payload, "mailboxIds"))
               : json_object();
    undo = json_object();
    if (prev == NULL || next == NULL || undo == NULL ||
        (!json_is_object(json_object_get(payload, "mailboxIds")) &&
         json_object_set_new(next, mailbox_id, json_true()) != 0) ||
        json_object_set_new(undo, "id", json_string(email_id)) != 0 || json_object_set(undo, "mailboxIds", prev) != 0) {
        json_decref(prev);
        json_decref(next);
        json_decref(undo);
        return -1;
    }
    json_decref(prev);
    if (replace_mailboxes(db, ra_id, rowid, next, received_at) != 0) {
        json_decref(next);
        json_decref(undo);
        return -1;
    }
    json_decref(next);
    *undo_out = undo;
    return 0;
}

static int apply_destroy(sqlite3 *db, const char *ra_id, json_t *payload, json_t **undo_out) {
    const char *email_id = json_string_value(json_object_get(payload, "id"));
    sqlite3_stmt *stmt = NULL;
    json_t *undo;
    json_t *boxes;
    int64_t rowid = 0;
    int found;
    const char *keywords = NULL;
    const char *subject = NULL;

    if (email_id == NULL) {
        return -1;
    }
    found = email_rowid(db, ra_id, email_id, &rowid);
    if (found <= 0) {
        return found == 0 ? 1 : -1;
    }
    boxes = mailbox_ids_of(db, rowid);
    undo = json_object();
    if (boxes == NULL || undo == NULL) {
        json_decref(boxes);
        json_decref(undo);
        return -1;
    }
    if (pav_db_prepare(db, "op.email_snap", "SELECT keywords, subject, thread_id, received_at FROM email WHERE rowid = ?",
                       &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, rowid) != 0 || pav_db_step(stmt) != SQLITE_ROW) {
        json_decref(boxes);
        json_decref(undo);
        return -1;
    }
    keywords = (const char *)sqlite3_column_text(stmt, 0);
    subject = (const char *)sqlite3_column_text(stmt, 1);
    if (json_object_set_new(undo, "id", json_string(email_id)) != 0 ||
        json_object_set_new(undo, "keywords", json_string(keywords != NULL ? keywords : "{}")) != 0 ||
        json_object_set_new(undo, "subject", json_string(subject != NULL ? subject : "")) != 0 ||
        json_object_set(undo, "mailboxIds", boxes) != 0 ||
        json_object_set_new(undo, "threadId",
                            json_string(sqlite3_column_text(stmt, 2) != NULL
                                            ? (const char *)sqlite3_column_text(stmt, 2)
                                            : "")) != 0 ||
        json_object_set_new(undo, "receivedAt", json_integer(sqlite3_column_int64(stmt, 3))) != 0) {
        json_decref(boxes);
        json_decref(undo);
        return -1;
    }
    json_decref(boxes);
    if (pav_db_prepare(db, "op.email_del", "DELETE FROM email WHERE rowid = ?", &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, rowid) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
        json_decref(undo);
        return -1;
    }
    *undo_out = undo;
    return 0;
}

static int mailbox_exists(sqlite3 *db, const char *ra_id, const char *mailbox_id) {
    sqlite3_stmt *stmt = NULL;

    if (pav_db_prepare(db, "op.mbx_has", "SELECT 1 FROM mailbox WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, mailbox_id) != 0) {
        return -1;
    }
    return pav_db_step(stmt) == SQLITE_ROW ? 1 : 0;
}

static int apply_mailbox(sqlite3 *db, const char *ra_id, json_t *payload, json_t **undo_out) {
    const char *action = json_string_value(json_object_get(payload, "action"));
    const char *mailbox_id = json_string_value(json_object_get(payload, "id"));
    const char *name = json_string_value(json_object_get(payload, "name"));
    const char *parent = json_string_value(json_object_get(payload, "parentId"));
    const char *role = json_string_value(json_object_get(payload, "role"));
    sqlite3_stmt *stmt = NULL;
    json_t *undo = json_object();
    json_t *sub = json_object_get(payload, "subscribed");

    if (undo == NULL || action == NULL) {
        json_decref(undo);
        return -1;
    }
    json_object_set_new(undo, "action", json_string(action));
    if (strcmp(action, "create") == 0) {
        const char *cid = json_string_value(json_object_get(payload, "createId"));

        if (cid == NULL || name == NULL) {
            json_decref(undo);
            return -1;
        }
        if (pav_db_prepare(db, "op.mbx_ins",
                           "INSERT OR REPLACE INTO mailbox (ra_id, id, parent_id, name, role, sort_order, total, "
                           "unread, total_threads, unread_threads, my_rights, is_subscribed) "
                           "VALUES (?, ?, ?, ?, ?, 0, 0, 0, 0, 0, '{}', 1)",
                           &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, cid) != 0 ||
            pav_db_bind_text(stmt, 3, parent) != 0 || pav_db_bind_text(stmt, 4, name) != 0 ||
            pav_db_bind_text(stmt, 5, role) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
            json_decref(undo);
            return -1;
        }
        json_object_set_new(undo, "id", json_string(cid));
    } else if (strcmp(action, "rename") == 0) {
        int exists = mailbox_id != NULL ? mailbox_exists(db, ra_id, mailbox_id) : -1;

        if (mailbox_id == NULL || name == NULL || exists <= 0) {
            json_decref(undo);
            return exists == 0 ? 1 : -1;
        }
        if (pav_db_prepare(db, "op.mbx_name", "SELECT name FROM mailbox WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, mailbox_id) != 0 ||
            pav_db_step(stmt) != SQLITE_ROW) {
            json_decref(undo);
            return -1;
        }
        json_object_set_new(undo, "id", json_string(mailbox_id));
        json_object_set_new(undo, "name",
                            json_string(sqlite3_column_text(stmt, 0) != NULL ? (const char *)sqlite3_column_text(stmt, 0)
                                                                            : ""));
        if (pav_db_prepare(db, "op.mbx_ren", "UPDATE mailbox SET name = ? WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, name) != 0 || pav_db_bind_text(stmt, 2, ra_id) != 0 ||
            pav_db_bind_text(stmt, 3, mailbox_id) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
            json_decref(undo);
            return -1;
        }
    } else if (strcmp(action, "delete") == 0) {
        int exists = mailbox_id != NULL ? mailbox_exists(db, ra_id, mailbox_id) : -1;
        json_t *links = json_array();

        if (mailbox_id == NULL || exists <= 0 || links == NULL) {
            json_decref(links);
            json_decref(undo);
            return exists == 0 ? 1 : -1;
        }
        if (pav_db_prepare(db, "op.mbx_snap",
                           "SELECT IFNULL(name, ''), parent_id, role, IFNULL(sort_order, 0), "
                           "IFNULL(is_subscribed, 1), IFNULL(keywords, '{}'), IFNULL(my_rights, '{}') "
                           "FROM mailbox WHERE ra_id = ? AND id = ?",
                           &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, mailbox_id) != 0 ||
            pav_db_step(stmt) != SQLITE_ROW) {
            json_decref(links);
            json_decref(undo);
            return -1;
        }
        json_object_set_new(undo, "id", json_string(mailbox_id));
        json_object_set_new(undo, "name",
                            json_string(sqlite3_column_text(stmt, 0) != NULL ? (const char *)sqlite3_column_text(stmt, 0)
                                                                            : ""));
        if (sqlite3_column_text(stmt, 1) != NULL) {
            json_object_set_new(undo, "parentId", json_string((const char *)sqlite3_column_text(stmt, 1)));
        } else {
            json_object_set_new(undo, "parentId", json_null());
        }
        if (sqlite3_column_text(stmt, 2) != NULL && ((const char *)sqlite3_column_text(stmt, 2))[0] != '\0') {
            json_object_set_new(undo, "role", json_string((const char *)sqlite3_column_text(stmt, 2)));
        } else {
            json_object_set_new(undo, "role", json_null());
        }
        json_object_set_new(undo, "sortOrder", json_integer(sqlite3_column_int(stmt, 3)));
        json_object_set_new(undo, "subscribed", sqlite3_column_int(stmt, 4) ? json_true() : json_false());
        json_object_set_new(undo, "keywords",
                            json_string(sqlite3_column_text(stmt, 5) != NULL ? (const char *)sqlite3_column_text(stmt, 5)
                                                                            : "{}"));
        json_object_set_new(undo, "myRights",
                            json_string(sqlite3_column_text(stmt, 6) != NULL ? (const char *)sqlite3_column_text(stmt, 6)
                                                                            : "{}"));
        if (pav_db_prepare(db, "op.mbx_links",
                           "SELECT email_rowid, received_at FROM email_mailbox WHERE ra_id = ? AND mailbox_id = ?",
                           &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, mailbox_id) != 0) {
            json_decref(links);
            json_decref(undo);
            return -1;
        }
        while (pav_db_step(stmt) == SQLITE_ROW) {
            json_t *link = json_object();

            if (link == NULL ||
                json_object_set_new(link, "rowid", json_integer(sqlite3_column_int64(stmt, 0))) != 0 ||
                json_object_set_new(link, "receivedAt", json_integer(sqlite3_column_int64(stmt, 1))) != 0 ||
                json_array_append_new(links, link) != 0) {
                json_decref(link);
                json_decref(links);
                json_decref(undo);
                return -1;
            }
        }
        json_object_set_new(undo, "links", links);
        if (pav_db_prepare(db, "op.mbx_del", "DELETE FROM mailbox WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, mailbox_id) != 0 ||
            pav_db_step(stmt) != SQLITE_DONE) {
            json_decref(undo);
            return -1;
        }
    } else if (strcmp(action, "move") == 0) {
        int exists = mailbox_id != NULL ? mailbox_exists(db, ra_id, mailbox_id) : -1;

        if (mailbox_id == NULL || exists <= 0) {
            json_decref(undo);
            return exists == 0 ? 1 : -1;
        }
        if (pav_db_prepare(db, "op.mbx_par", "SELECT parent_id FROM mailbox WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, mailbox_id) != 0 ||
            pav_db_step(stmt) != SQLITE_ROW) {
            json_decref(undo);
            return -1;
        }
        json_object_set_new(undo, "id", json_string(mailbox_id));
        if (sqlite3_column_text(stmt, 0) != NULL) {
            json_object_set_new(undo, "parentId", json_string((const char *)sqlite3_column_text(stmt, 0)));
        } else {
            json_object_set_new(undo, "parentId", json_null());
        }
        if (pav_db_prepare(db, "op.mbx_mov", "UPDATE mailbox SET parent_id = ? WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, parent) != 0 || pav_db_bind_text(stmt, 2, ra_id) != 0 ||
            pav_db_bind_text(stmt, 3, mailbox_id) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
            json_decref(undo);
            return -1;
        }
    } else if (strcmp(action, "subscribe") == 0) {
        int on = json_is_true(sub) ? 1 : 0;

        int exists = mailbox_id != NULL ? mailbox_exists(db, ra_id, mailbox_id) : -1;

        if (mailbox_id == NULL || exists <= 0) {
            json_decref(undo);
            return exists == 0 ? 1 : -1;
        }
        if (pav_db_prepare(db, "op.mbx_sub", "SELECT is_subscribed FROM mailbox WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, mailbox_id) != 0 ||
            pav_db_step(stmt) != SQLITE_ROW) {
            json_decref(undo);
            return -1;
        }
        json_object_set_new(undo, "id", json_string(mailbox_id));
        json_object_set_new(undo, "subscribed", sqlite3_column_int(stmt, 0) ? json_true() : json_false());
        if (pav_db_prepare(db, "op.mbx_subu", "UPDATE mailbox SET is_subscribed = ? WHERE ra_id = ? AND id = ?",
                           &stmt) != 0 ||
            pav_db_bind_int(stmt, 1, on) != 0 || pav_db_bind_text(stmt, 2, ra_id) != 0 ||
            pav_db_bind_text(stmt, 3, mailbox_id) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
            json_decref(undo);
            return -1;
        }
    } else {
        json_decref(undo);
        return -1;
    }
    *undo_out = undo;
    return 0;
}

static json_t *method_call(const char *name, json_t *args, const char *cid) {
    json_t *call = json_array();

    if (call == NULL || json_array_append_new(call, json_string(name)) != 0 || json_array_append(call, args) != 0 ||
        json_array_append_new(call, json_string(cid)) != 0) {
        json_decref(call);
        return NULL;
    }
    return call;
}

static int build_email_update(const char *jmap_account_id, const char *if_in_state, json_t *payload, json_t **method_calls,
                              json_t *patch) {
    const char *email_id = json_string_value(json_object_get(payload, "id"));
    json_t *args = json_object();
    json_t *update = json_object();
    json_t *calls = json_array();
    json_t *call;

    if (email_id == NULL || args == NULL || update == NULL || calls == NULL || patch == NULL) {
        json_decref(args);
        json_decref(update);
        json_decref(calls);
        json_decref(patch);
        return -1;
    }
    json_object_set_new(args, "accountId", json_string(jmap_account_id));
    if (if_in_state != NULL && if_in_state[0] != '\0') {
        json_object_set_new(args, "ifInState", json_string(if_in_state));
    }
    json_object_set(update, email_id, patch);
    json_decref(patch);
    json_object_set_new(args, "update", update);
    call = method_call("Email/set", args, "s");
    json_decref(args);
    if (call == NULL || json_array_append_new(calls, call) != 0) {
        json_decref(call);
        json_decref(calls);
        return -1;
    }
    *method_calls = calls;
    return 0;
}

static int build_flags(const char *jmap_account_id, const char *if_in_state, json_t *payload, json_t **method_calls) {
    json_t *patch = json_object();
    json_t *add = json_object_get(payload, "add");
    json_t *remove = json_object_get(payload, "remove");
    size_t i;

    if (patch == NULL) {
        return -1;
    }
    if (json_is_object(json_object_get(payload, "replace"))) {
        json_object_set(patch, "keywords", json_object_get(payload, "replace"));
        return build_email_update(jmap_account_id, if_in_state, payload, method_calls, patch);
    }
    if (json_is_boolean(json_object_get(payload, "seen"))) {
        json_object_set_new(patch, "keywords/$seen",
                            json_is_true(json_object_get(payload, "seen")) ? json_true() : json_null());
    }
    if (json_is_boolean(json_object_get(payload, "flagged"))) {
        json_object_set_new(patch, "keywords/$flagged",
                            json_is_true(json_object_get(payload, "flagged")) ? json_true() : json_null());
    }
    if (json_is_boolean(json_object_get(payload, "answered"))) {
        json_object_set_new(patch, "keywords/$answered",
                            json_is_true(json_object_get(payload, "answered")) ? json_true() : json_null());
    }
    if (json_is_boolean(json_object_get(payload, "forwarded"))) {
        json_object_set_new(patch, "keywords/$forwarded",
                            json_is_true(json_object_get(payload, "forwarded")) ? json_true() : json_null());
    }
    if (json_is_array(add)) {
        for (i = 0; i < json_array_size(add); i++) {
            const char *name = json_string_value(json_array_get(add, i));
            char key[80];

            if (name == NULL) {
                continue;
            }
            snprintf(key, sizeof(key), "keywords/%s", name);
            json_object_set_new(patch, key, json_true());
        }
    }
    if (json_is_array(remove)) {
        for (i = 0; i < json_array_size(remove); i++) {
            const char *name = json_string_value(json_array_get(remove, i));
            char key[80];

            if (name == NULL) {
                continue;
            }
            snprintf(key, sizeof(key), "keywords/%s", name);
            json_object_set_new(patch, key, json_null());
        }
    }
    return build_email_update(jmap_account_id, if_in_state, payload, method_calls, patch);
}

static int build_move(const char *jmap_account_id, const char *if_in_state, json_t *payload, json_t **method_calls) {
    const char *mailbox_id = json_string_value(json_object_get(payload, "mailboxId"));
    json_t *patch = json_object();
    json_t *ids;

    if (json_is_object(json_object_get(payload, "mailboxIds"))) {
        ids = json_deep_copy(json_object_get(payload, "mailboxIds"));
    } else {
        ids = json_object();
        if (mailbox_id == NULL || ids == NULL || json_object_set_new(ids, mailbox_id, json_true()) != 0) {
            json_decref(patch);
            json_decref(ids);
            return -1;
        }
    }
    if (patch == NULL || ids == NULL) {
        json_decref(patch);
        json_decref(ids);
        return -1;
    }
    json_object_set_new(patch, "mailboxIds", ids);
    return build_email_update(jmap_account_id, if_in_state, payload, method_calls, patch);
}

static int build_destroy(const char *jmap_account_id, const char *if_in_state, json_t *payload, json_t **method_calls) {
    const char *email_id = json_string_value(json_object_get(payload, "id"));
    json_t *args = json_object();
    json_t *destroy = json_array();
    json_t *calls = json_array();
    json_t *call;

    if (email_id == NULL || args == NULL || destroy == NULL || calls == NULL) {
        json_decref(args);
        json_decref(destroy);
        json_decref(calls);
        return -1;
    }
    json_object_set_new(args, "accountId", json_string(jmap_account_id));
    if (if_in_state != NULL && if_in_state[0] != '\0') {
        json_object_set_new(args, "ifInState", json_string(if_in_state));
    }
    json_array_append_new(destroy, json_string(email_id));
    json_object_set_new(args, "destroy", destroy);
    call = method_call("Email/set", args, "s");
    json_decref(args);
    if (call == NULL || json_array_append_new(calls, call) != 0) {
        json_decref(call);
        json_decref(calls);
        return -1;
    }
    *method_calls = calls;
    return 0;
}

static int build_mailbox(const char *jmap_account_id, const char *if_in_state, json_t *payload, json_t **method_calls) {
    const char *action = json_string_value(json_object_get(payload, "action"));
    json_t *args = json_object();
    json_t *calls = json_array();
    json_t *call;
    json_t *obj;

    if (action == NULL || args == NULL || calls == NULL) {
        json_decref(args);
        json_decref(calls);
        return -1;
    }
    json_object_set_new(args, "accountId", json_string(jmap_account_id));
    if (if_in_state != NULL && if_in_state[0] != '\0') {
        json_object_set_new(args, "ifInState", json_string(if_in_state));
    }
    if (strcmp(action, "create") == 0) {
        const char *cid = json_string_value(json_object_get(payload, "createId"));
        json_t *create = json_object();

        obj = json_object();
        if (cid == NULL || create == NULL || obj == NULL) {
            json_decref(create);
            json_decref(obj);
            json_decref(args);
            json_decref(calls);
            return -1;
        }
        json_object_set(obj, "name", json_object_get(payload, "name"));
        if (json_object_get(payload, "parentId") != NULL) {
            json_object_set(obj, "parentId", json_object_get(payload, "parentId"));
        }
        if (json_object_get(payload, "role") != NULL) {
            json_object_set(obj, "role", json_object_get(payload, "role"));
        }
        json_object_set_new(create, cid, obj);
        json_object_set_new(args, "create", create);
    } else if (strcmp(action, "delete") == 0) {
        json_t *destroy = json_array();

        if (destroy == NULL) {
            json_decref(args);
            json_decref(calls);
            return -1;
        }
        json_array_append(destroy, json_object_get(payload, "id"));
        json_object_set_new(args, "destroy", destroy);
    } else {
        json_t *update = json_object();
        const char *id = json_string_value(json_object_get(payload, "id"));

        obj = json_object();
        if (id == NULL || update == NULL || obj == NULL) {
            json_decref(update);
            json_decref(obj);
            json_decref(args);
            json_decref(calls);
            return -1;
        }
        if (strcmp(action, "rename") == 0) {
            json_object_set(obj, "name", json_object_get(payload, "name"));
        } else if (strcmp(action, "move") == 0) {
            json_object_set(obj, "parentId", json_object_get(payload, "parentId"));
        } else if (strcmp(action, "subscribe") == 0) {
            json_object_set(obj, "isSubscribed", json_object_get(payload, "subscribed"));
        }
        json_object_set_new(update, id, obj);
        json_object_set_new(args, "update", update);
    }
    call = method_call("Mailbox/set", args, "s");
    json_decref(args);
    if (call == NULL || json_array_append_new(calls, call) != 0) {
        json_decref(call);
        json_decref(calls);
        return -1;
    }
    *method_calls = calls;
    return 0;
}

static int result_email_set(sqlite3 *db, const char *ra_id, json_t *payload, const json_t *response, int *meaningful) {
    const json_t *updated;
    const json_t *destroyed;
    const json_t *not_updated;
    const json_t *not_destroyed;
    const char *email_id = json_string_value(json_object_get(payload, "id"));
    const char *new_state = json_string_value(json_object_get(response, "newState"));
    sqlite3_stmt *stmt = NULL;

    (void)db;
    (void)ra_id;
    *meaningful = 1;
    if (email_id == NULL) {
        return -1;
    }
    not_updated = json_object_get(response, "notUpdated");
    not_destroyed = json_object_get(response, "notDestroyed");
    if (json_is_object(not_updated) && json_object_get(not_updated, email_id) != NULL) {
        const json_t *err = json_object_get(not_updated, email_id);
        const char *type = json_string_value(json_object_get(err, "type"));

        if (type != NULL && strcmp(type, "notFound") == 0) {
            *meaningful = 0;
            return 1;
        }
        return -1;
    }
    if (json_is_object(not_destroyed) && json_object_get(not_destroyed, email_id) != NULL) {
        const json_t *err = json_object_get(not_destroyed, email_id);
        const char *type = json_string_value(json_object_get(err, "type"));

        if (type != NULL && strcmp(type, "notFound") == 0) {
            *meaningful = 0;
            return 1;
        }
        return -1;
    }
    updated = json_object_get(response, "updated");
    destroyed = json_object_get(response, "destroyed");
    if ((json_is_object(updated) && json_object_get(updated, email_id) != NULL) ||
        (json_is_array(destroyed) && json_array_size(destroyed) > 0) || json_is_object(updated) ||
        json_is_array(destroyed)) {
        if (new_state != NULL && new_state[0] != '\0') {
            if (pav_db_prepare(db, "op.state_email",
                               "INSERT INTO sync_state (ra_id, type, state, updated) VALUES (?, 'Email', ?, ?) "
                               "ON CONFLICT(ra_id, type) DO UPDATE SET state = excluded.state, updated = excluded.updated",
                               &stmt) != 0 ||
                pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, new_state) != 0 ||
                pav_db_bind_int64(stmt, 3, now_ms()) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
                return -1;
            }
        }
        return 0;
    }
    return 0;
}

static int result_mailbox_set(sqlite3 *db, const char *ra_id, json_t *payload, const json_t *response, int *meaningful) {
    const char *new_state = json_string_value(json_object_get(response, "newState"));
    const char *action = json_string_value(json_object_get(payload, "action"));
    const json_t *created = json_object_get(response, "created");
    sqlite3_stmt *stmt = NULL;

    *meaningful = 1;
    if (action != NULL && strcmp(action, "create") == 0 && json_is_object(created)) {
        const char *cid = json_string_value(json_object_get(payload, "createId"));
        const json_t *row = cid != NULL ? json_object_get(created, cid) : NULL;
        const char *sid = row != NULL ? json_string_value(json_object_get(row, "id")) : NULL;

        if (cid != NULL && sid != NULL && strcmp(cid, sid) != 0) {
            json_t *undo;
            char *undo_text;
            char *next_text;

            if (pav_db_prepare(db, "op.mbx_reid", "UPDATE mailbox SET id = ? WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
                pav_db_bind_text(stmt, 1, sid) != 0 || pav_db_bind_text(stmt, 2, ra_id) != 0 ||
                pav_db_bind_text(stmt, 3, cid) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
                return -1;
            }
            if (pav_db_prepare(db, "op.mbx_undo",
                               "SELECT undo_payload FROM op_queue WHERE ra_id = ? AND kind = 'mailbox.set' "
                               "AND status = 'sending' ORDER BY id DESC LIMIT 1",
                               &stmt) != 0 ||
                pav_db_bind_text(stmt, 1, ra_id) != 0) {
                return -1;
            }
            if (pav_db_step(stmt) == SQLITE_ROW) {
                undo_text = dup_text((const char *)sqlite3_column_text(stmt, 0));
                undo = load_json(undo_text);
                free(undo_text);
                if (undo != NULL && json_is_string(json_object_get(undo, "id")) &&
                    strcmp(json_string_value(json_object_get(undo, "id")), cid) == 0) {
                    json_object_set_new(undo, "id", json_string(sid));
                    next_text = dump_json(undo);
                    json_decref(undo);
                    if (next_text == NULL ||
                        pav_db_prepare(db, "op.mbx_undou",
                                       "UPDATE op_queue SET undo_payload = ? WHERE ra_id = ? AND kind = 'mailbox.set' "
                                       "AND status = 'sending'",
                                       &stmt) != 0 ||
                        pav_db_bind_text(stmt, 1, next_text) != 0 || pav_db_bind_text(stmt, 2, ra_id) != 0 ||
                        pav_db_step(stmt) != SQLITE_DONE) {
                        free(next_text);
                        return -1;
                    }
                    free(next_text);
                } else {
                    json_decref(undo);
                }
            }
        }
    }
    if (new_state != NULL && new_state[0] != '\0') {
        if (pav_db_prepare(db, "op.state_mbx",
                           "INSERT INTO sync_state (ra_id, type, state, updated) VALUES (?, 'Mailbox', ?, ?) "
                           "ON CONFLICT(ra_id, type) DO UPDATE SET state = excluded.state, updated = excluded.updated",
                           &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, new_state) != 0 ||
            pav_db_bind_int64(stmt, 3, now_ms()) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
            return -1;
        }
    }
    return 0;
}

static int book_exists(sqlite3 *db, const char *ra_id, const char *book_id) {
    sqlite3_stmt *stmt = NULL;
    int found = 0;

    if (pav_db_prepare(db, "op.ab_exists", "SELECT 1 FROM addressbook WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, book_id) != 0) {
        return -1;
    }
    found = pav_db_step(stmt) == SQLITE_ROW;
    return found;
}

static int apply_addressbook(sqlite3 *db, const char *ra_id, json_t *payload, json_t **undo_out) {
    const char *action = json_string_value(json_object_get(payload, "action"));
    const char *book_id = json_string_value(json_object_get(payload, "id"));
    const char *name = json_string_value(json_object_get(payload, "name"));
    sqlite3_stmt *stmt = NULL;
    json_t *undo = json_object();

    if (undo == NULL || action == NULL) {
        json_decref(undo);
        return -1;
    }
    json_object_set_new(undo, "action", json_string(action));
    if (strcmp(action, "create") == 0) {
        const char *cid = json_string_value(json_object_get(payload, "createId"));

        if (cid == NULL || name == NULL) {
            json_decref(undo);
            return -1;
        }
        if (pav_db_prepare(db, "op.ab_ins",
                           "INSERT OR REPLACE INTO addressbook (ra_id, id, name, is_default, my_rights, keywords) "
                           "VALUES (?, ?, ?, 0, '{}', '{}')",
                           &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, cid) != 0 ||
            pav_db_bind_text(stmt, 3, name) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
            json_decref(undo);
            return -1;
        }
        json_object_set_new(undo, "id", json_string(cid));
    } else if (strcmp(action, "rename") == 0) {
        int exists = book_id != NULL ? book_exists(db, ra_id, book_id) : -1;

        if (book_id == NULL || name == NULL || exists <= 0) {
            json_decref(undo);
            return exists == 0 ? 1 : -1;
        }
        if (pav_db_prepare(db, "op.ab_name", "SELECT name FROM addressbook WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, book_id) != 0 ||
            pav_db_step(stmt) != SQLITE_ROW) {
            json_decref(undo);
            return -1;
        }
        json_object_set_new(undo, "id", json_string(book_id));
        json_object_set_new(undo, "name",
                            json_string(sqlite3_column_text(stmt, 0) != NULL ? (const char *)sqlite3_column_text(stmt, 0)
                                                                            : ""));
        if (pav_db_prepare(db, "op.ab_ren", "UPDATE addressbook SET name = ? WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, name) != 0 || pav_db_bind_text(stmt, 2, ra_id) != 0 ||
            pav_db_bind_text(stmt, 3, book_id) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
            json_decref(undo);
            return -1;
        }
    } else if (strcmp(action, "delete") == 0) {
        int exists = book_id != NULL ? book_exists(db, ra_id, book_id) : -1;

        if (book_id == NULL || exists <= 0) {
            json_decref(undo);
            return exists == 0 ? 1 : -1;
        }
        if (pav_db_prepare(db, "op.ab_snap",
                           "SELECT IFNULL(name, ''), IFNULL(is_default, 0), IFNULL(my_rights, '{}'), "
                           "IFNULL(keywords, '{}') FROM addressbook WHERE ra_id = ? AND id = ?",
                           &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, book_id) != 0 ||
            pav_db_step(stmt) != SQLITE_ROW) {
            json_decref(undo);
            return -1;
        }
        json_object_set_new(undo, "id", json_string(book_id));
        json_object_set_new(undo, "name",
                            json_string(sqlite3_column_text(stmt, 0) != NULL ? (const char *)sqlite3_column_text(stmt, 0)
                                                                            : ""));
        json_object_set_new(undo, "isDefault", sqlite3_column_int(stmt, 1) ? json_true() : json_false());
        json_object_set_new(undo, "myRights",
                            json_string(sqlite3_column_text(stmt, 2) != NULL ? (const char *)sqlite3_column_text(stmt, 2)
                                                                            : "{}"));
        json_object_set_new(undo, "keywords",
                            json_string(sqlite3_column_text(stmt, 3) != NULL ? (const char *)sqlite3_column_text(stmt, 3)
                                                                            : "{}"));
        if (pav_db_prepare(db, "op.ab_del", "DELETE FROM addressbook WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, book_id) != 0 ||
            pav_db_step(stmt) != SQLITE_DONE) {
            json_decref(undo);
            return -1;
        }
    } else {
        json_decref(undo);
        return -1;
    }
    *undo_out = undo;
    return 0;
}

static int build_addressbook(const char *jmap_account_id, const char *if_in_state, json_t *payload,
                             json_t **method_calls) {
    const char *action = json_string_value(json_object_get(payload, "action"));
    json_t *args = json_object();
    json_t *calls = json_array();
    json_t *call;
    json_t *obj;

    if (action == NULL || args == NULL || calls == NULL) {
        json_decref(args);
        json_decref(calls);
        return -1;
    }
    json_object_set_new(args, "accountId", json_string(jmap_account_id));
    if (if_in_state != NULL && if_in_state[0] != '\0') {
        json_object_set_new(args, "ifInState", json_string(if_in_state));
    }
    if (strcmp(action, "create") == 0) {
        const char *cid = json_string_value(json_object_get(payload, "createId"));
        json_t *create = json_object();

        obj = json_object();
        if (cid == NULL || create == NULL || obj == NULL) {
            json_decref(create);
            json_decref(obj);
            json_decref(args);
            json_decref(calls);
            return -1;
        }
        json_object_set(obj, "name", json_object_get(payload, "name"));
        json_object_set_new(create, cid, obj);
        json_object_set_new(args, "create", create);
    } else if (strcmp(action, "delete") == 0) {
        json_t *destroy = json_array();

        if (destroy == NULL) {
            json_decref(args);
            json_decref(calls);
            return -1;
        }
        json_array_append(destroy, json_object_get(payload, "id"));
        json_object_set_new(args, "destroy", destroy);
        json_object_set_new(args, "onDestroyRemoveContents", json_true());
    } else {
        json_t *update = json_object();
        const char *id = json_string_value(json_object_get(payload, "id"));

        obj = json_object();
        if (id == NULL || update == NULL || obj == NULL) {
            json_decref(update);
            json_decref(obj);
            json_decref(args);
            json_decref(calls);
            return -1;
        }
        json_object_set(obj, "name", json_object_get(payload, "name"));
        json_object_set_new(update, id, obj);
        json_object_set_new(args, "update", update);
    }
    call = method_call("AddressBook/set", args, "s");
    json_decref(args);
    if (call == NULL || json_array_append_new(calls, call) != 0) {
        json_decref(call);
        json_decref(calls);
        return -1;
    }
    *method_calls = calls;
    return 0;
}

static int result_addressbook_set(sqlite3 *db, const char *ra_id, json_t *payload, const json_t *response,
                                  int *meaningful) {
    const char *new_state = json_string_value(json_object_get(response, "newState"));
    const char *action = json_string_value(json_object_get(payload, "action"));
    const json_t *created = json_object_get(response, "created");
    sqlite3_stmt *stmt = NULL;

    *meaningful = 1;
    if (action != NULL && strcmp(action, "create") == 0 && json_is_object(created)) {
        const char *cid = json_string_value(json_object_get(payload, "createId"));
        const json_t *row = cid != NULL ? json_object_get(created, cid) : NULL;
        const char *sid = row != NULL ? json_string_value(json_object_get(row, "id")) : NULL;

        if (cid != NULL && sid != NULL && strcmp(cid, sid) != 0) {
            if (pav_db_prepare(db, "op.ab_reid", "UPDATE addressbook SET id = ? WHERE ra_id = ? AND id = ?", &stmt) !=
                    0 ||
                pav_db_bind_text(stmt, 1, sid) != 0 || pav_db_bind_text(stmt, 2, ra_id) != 0 ||
                pav_db_bind_text(stmt, 3, cid) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
                return -1;
            }
        }
    }
    if (new_state != NULL && new_state[0] != '\0') {
        if (pav_db_prepare(db, "op.state_ab",
                           "INSERT INTO sync_state (ra_id, type, state, updated) VALUES (?, 'AddressBook', ?, ?) "
                           "ON CONFLICT(ra_id, type) DO UPDATE SET state = excluded.state, updated = excluded.updated",
                           &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, new_state) != 0 ||
            pav_db_bind_int64(stmt, 3, now_ms()) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
            return -1;
        }
    }
    return 0;
}

static int apply_contact(sqlite3 *db, const char *ra_id, json_t *payload, json_t **undo_out) {
    const char *action = json_string_value(json_object_get(payload, "action"));
    const char *id = json_string_value(json_object_get(payload, "id"));
    json_t *card = json_object_get(payload, "card");
    json_t *undo = json_object();
    char *old_json = NULL;
    int created = json_is_true(json_object_get(payload, "create"));
    int rc;

    if (undo == NULL || action == NULL || id == NULL) {
        json_decref(undo);
        return -1;
    }
    if (strcmp(action, "save") == 0) {
        json_t *old_card = NULL;
        int had;

        if (!json_is_object(card)) {
            json_decref(undo);
            return -1;
        }
        had = pav_contact_load_card(db, ra_id, id, &old_json);
        if (had < 0) {
            json_decref(undo);
            return -1;
        }
        if (!created && had == 1) {
            json_decref(undo);
            free(old_json);
            return 1;
        }
        if (had == 0 && old_json != NULL) {
            old_card = json_loads(old_json, 0, NULL);
        }
        rc = pav_contact_write_row(db, ra_id, id, card, created || had == 1, now_ms());
        if (rc != 0) {
            json_decref(undo);
            json_decref(old_card);
            free(old_json);
            return rc;
        }
        if (json_is_boolean(json_object_get(payload, "allowRemote"))) {
            (void)pav_contact_set_allow(db, ra_id, id, json_is_true(json_object_get(payload, "allowRemote")));
        }
        if (created || had == 1) {
            json_object_set_new(undo, "action", json_string("create"));
            json_object_set_new(undo, "id", json_string(id));
        } else {
            json_object_set_new(undo, "action", json_string("save"));
            json_object_set_new(undo, "id", json_string(id));
            if (old_card != NULL) {
                json_object_set_new(undo, "card", old_card);
                old_card = NULL;
            }
        }
        json_decref(old_card);
        free(old_json);
    } else if (strcmp(action, "delete") == 0) {
        char *card_json = NULL;
        char *keywords = NULL;
        int allow = 0;
        int64_t created_ms = 0;
        int64_t updated_ms = 0;
        json_t *snap;

        rc = pav_contact_delete_row(db, ra_id, id, &card_json, &allow, &keywords, &created_ms, &updated_ms);
        if (rc != 0) {
            json_decref(undo);
            free(card_json);
            free(keywords);
            return rc;
        }
        snap = card_json != NULL ? json_loads(card_json, 0, NULL) : NULL;
        json_object_set_new(undo, "action", json_string("delete"));
        json_object_set_new(undo, "id", json_string(id));
        if (snap != NULL) {
            json_object_set_new(undo, "card", snap);
        }
        json_object_set_new(undo, "allowRemote", allow ? json_true() : json_false());
        json_object_set_new(undo, "keywords", json_string(keywords != NULL ? keywords : "{}"));
        json_object_set_new(undo, "created", json_integer(created_ms));
        json_object_set_new(undo, "updated", json_integer(updated_ms));
        free(card_json);
        free(keywords);
    } else {
        json_decref(undo);
        return -1;
    }
    *undo_out = undo;
    return 0;
}

static int build_contact(const char *jmap_account_id, const char *if_in_state, json_t *payload, json_t **method_calls) {
    const char *action = json_string_value(json_object_get(payload, "action"));
    const char *id = json_string_value(json_object_get(payload, "id"));
    json_t *args = json_object();
    json_t *calls = json_array();
    json_t *call;
    json_t *obj;

    if (action == NULL || id == NULL || args == NULL || calls == NULL) {
        json_decref(args);
        json_decref(calls);
        return -1;
    }
    json_object_set_new(args, "accountId", json_string(jmap_account_id));
    if (if_in_state != NULL && if_in_state[0] != '\0') {
        json_object_set_new(args, "ifInState", json_string(if_in_state));
    }
    if (strcmp(action, "delete") == 0) {
        json_t *destroy = json_array();

        if (destroy == NULL) {
            json_decref(args);
            json_decref(calls);
            return -1;
        }
        json_array_append_new(destroy, json_string(id));
        json_object_set_new(args, "destroy", destroy);
    } else {
        json_t *card = json_object_get(payload, "card");
        int created = json_is_true(json_object_get(payload, "create"));

        obj = json_is_object(card) ? json_deep_copy(card) : NULL;
        if (obj == NULL) {
            json_decref(args);
            json_decref(calls);
            return -1;
        }
        json_object_del(obj, "id");
        json_object_del(obj, "created");
        json_object_del(obj, "updated");
        {
            static const char *keep[] = {
                "@type", "version", "uid", "kind", "language", "prodId", "name", "nicknames", "emails", "phones",
                "addresses", "organizations", "titles", "notes", "anniversaries", "photos", "onlineServices",
                "addressBookIds", "speakToAs", "relatedTo", "personalInfo", "calendars", "schedulingAddresses",
                "cryptoKeys", "directories", "links", "preferredLanguages", "media", "localizations", NULL};
            const char *key;
            json_t *val;
            void *tmp;
            int i;
            int known;

            json_object_foreach_safe(obj, tmp, key, val) {
                known = 0;
                for (i = 0; keep[i] != NULL; i++) {
                    if (strcmp(key, keep[i]) == 0) {
                        known = 1;
                        break;
                    }
                }
                if (!known) {
                    json_object_del(obj, key);
                }
            }
        }
        {
            json_t *photos = json_object_get(obj, "photos");
            const char *pkey;
            json_t *pval;
            void *ptmp;
            int local_photo = 0;

            if (json_is_object(photos)) {
                json_object_foreach_safe(photos, ptmp, pkey, pval) {
                    const char *blob = json_string_value(json_object_get(pval, "blobId"));

                    if (blob != NULL && blob[0] == 'p' && blob[1] == 'h') {
                        local_photo = 1;
                        break;
                    }
                }
            }
            if (local_photo) {
                json_object_del(obj, "photos");
            }
        }
        if (created) {
            json_t *create = json_object();

            if (create == NULL) {
                json_decref(obj);
                json_decref(args);
                json_decref(calls);
                return -1;
            }
            json_object_set_new(create, id, obj);
            json_object_set_new(args, "create", create);
        } else {
            json_t *update = json_object();

            if (update == NULL) {
                json_decref(obj);
                json_decref(args);
                json_decref(calls);
                return -1;
            }
            json_object_set_new(update, id, obj);
            json_object_set_new(args, "update", update);
        }
    }
    call = method_call("ContactCard/set", args, "s");
    json_decref(args);
    if (call == NULL || json_array_append_new(calls, call) != 0) {
        json_decref(call);
        json_decref(calls);
        return -1;
    }
    *method_calls = calls;
    return 0;
}

static int result_contact_set(sqlite3 *db, const char *ra_id, json_t *payload, const json_t *response, int *meaningful) {
    const char *new_state = json_string_value(json_object_get(response, "newState"));
    const char *action = json_string_value(json_object_get(payload, "action"));
    const json_t *created = json_object_get(response, "created");
    sqlite3_stmt *stmt = NULL;

    *meaningful = 1;
    if (action != NULL && strcmp(action, "save") == 0 && json_is_true(json_object_get(payload, "create")) &&
        json_is_object(created)) {
        const char *cid = json_string_value(json_object_get(payload, "id"));
        const json_t *row = cid != NULL ? json_object_get(created, cid) : NULL;
        const char *sid = row != NULL ? json_string_value(json_object_get(row, "id")) : NULL;

        if (cid != NULL && sid != NULL && strcmp(cid, sid) != 0) {
            if (pav_contact_remap_id(db, ra_id, cid, sid) != 0) {
                return -1;
            }
            json_object_set_new(payload, "id", json_string(sid));
        }
    }
    if (new_state != NULL && new_state[0] != '\0') {
        if (pav_db_prepare(db, "op.state_card",
                           "INSERT INTO sync_state (ra_id, type, state, updated) VALUES (?, 'ContactCard', ?, ?) "
                           "ON CONFLICT(ra_id, type) DO UPDATE SET state = excluded.state, updated = excluded.updated",
                           &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, new_state) != 0 ||
            pav_db_bind_int64(stmt, 3, now_ms()) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
            return -1;
        }
    }
    return 0;
}

static int undo_contact(sqlite3 *db, const char *ra_id, json_t *undo) {
    const char *action = json_string_value(json_object_get(undo, "action"));
    const char *id = json_string_value(json_object_get(undo, "id"));
    json_t *card = json_object_get(undo, "card");

    if (action == NULL || id == NULL) {
        return -1;
    }
    if (strcmp(action, "create") == 0) {
        char *card_json = NULL;
        char *keywords = NULL;
        int rc = pav_contact_delete_row(db, ra_id, id, &card_json, NULL, &keywords, NULL, NULL);

        free(card_json);
        free(keywords);
        return rc == 0 || rc == 1 ? 0 : -1;
    }
    if (strcmp(action, "save") == 0) {
        if (!json_is_object(card)) {
            return -1;
        }
        return pav_contact_write_row(db, ra_id, id, card, 0, now_ms());
    }
    if (strcmp(action, "delete") == 0) {
        const char *card_json;
        char *dumped = NULL;
        int rc;

        if (!json_is_object(card)) {
            return -1;
        }
        dumped = json_dumps(card, JSON_COMPACT);
        card_json = dumped;
        rc = pav_contact_restore_row(db, ra_id, id, card_json,
                                     json_is_true(json_object_get(undo, "allowRemote")),
                                     json_string_value(json_object_get(undo, "keywords")),
                                     json_integer_value(json_object_get(undo, "created")),
                                     json_integer_value(json_object_get(undo, "updated")));
        free(dumped);
        return rc;
    }
    return -1;
}

static int undo_flags(sqlite3 *db, const char *ra_id, json_t *undo) {
    json_t *payload = json_object();
    json_t *kw = json_object_get(undo, "keywords");
    json_t *cur;
    const char *key;
    json_t *val;
    int rc;

    if (payload == NULL) {
        return -1;
    }
    json_object_set(payload, "id", json_object_get(undo, "id"));
    cur = json_object();
    if (cur == NULL) {
        json_decref(payload);
        return -1;
    }
    /* Restore by writing the saved keywords object as a replace. */
    json_object_foreach(kw, key, val) {
        json_object_set(cur, key, val);
    }
    {
        sqlite3_stmt *stmt = NULL;
        int64_t rowid = 0;
        const char *email_id = json_string_value(json_object_get(undo, "id"));
        char *text;
        int seen, flagged, answered, forwarded, draft, junk;

        if (email_id == NULL || email_rowid(db, ra_id, email_id, &rowid) <= 0) {
            json_decref(cur);
            json_decref(payload);
            return -1;
        }
        refresh_flag_columns(cur, &seen, &flagged, &answered, &forwarded, &draft, &junk);
        text = dump_json(cur);
        json_decref(cur);
        json_decref(payload);
        if (text == NULL) {
            return -1;
        }
        rc = (pav_db_prepare(db, "op.email_kw_upd",
                             "UPDATE email SET keywords = ?, seen = ?, flagged = ?, answered = ?, forwarded = ?, "
                             "draft = ?, junk = ? WHERE rowid = ?",
                             &stmt) != 0 ||
              pav_db_bind_text(stmt, 1, text) != 0 || pav_db_bind_int(stmt, 2, seen) != 0 ||
              pav_db_bind_int(stmt, 3, flagged) != 0 || pav_db_bind_int(stmt, 4, answered) != 0 ||
              pav_db_bind_int(stmt, 5, forwarded) != 0 || pav_db_bind_int(stmt, 6, draft) != 0 ||
              pav_db_bind_int(stmt, 7, junk) != 0 || pav_db_bind_int64(stmt, 8, rowid) != 0 ||
              pav_db_step(stmt) != SQLITE_DONE)
                 ? -1
                 : 0;
        free(text);
        return rc;
    }
}

static int undo_move(sqlite3 *db, const char *ra_id, json_t *undo) {
    const char *email_id = json_string_value(json_object_get(undo, "id"));
    json_t *boxes = json_object_get(undo, "mailboxIds");
    sqlite3_stmt *stmt = NULL;
    int64_t rowid = 0;
    int64_t received_at = 0;

    if (email_id == NULL || !json_is_object(boxes) || email_rowid(db, ra_id, email_id, &rowid) <= 0) {
        return -1;
    }
    if (pav_db_prepare(db, "op.email_recv", "SELECT received_at FROM email WHERE rowid = ?", &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, rowid) != 0) {
        return -1;
    }
    if (pav_db_step(stmt) == SQLITE_ROW) {
        received_at = sqlite3_column_int64(stmt, 0);
    }
    return replace_mailboxes(db, ra_id, rowid, boxes, received_at);
}

static int undo_destroy(sqlite3 *db, const char *ra_id, json_t *undo) {
    const char *email_id = json_string_value(json_object_get(undo, "id"));
    const char *keywords = json_string_value(json_object_get(undo, "keywords"));
    const char *subject = json_string_value(json_object_get(undo, "subject"));
    const char *thread_id = json_string_value(json_object_get(undo, "threadId"));
    json_t *boxes = json_object_get(undo, "mailboxIds");
    sqlite3_stmt *stmt = NULL;
    json_t *kw;
    int64_t received_at = json_integer_value(json_object_get(undo, "receivedAt"));
    int seen, flagged, answered, forwarded, draft, junk;
    int64_t rowid;

    if (email_id == NULL) {
        return -1;
    }
    kw = load_json(keywords);
    refresh_flag_columns(kw, &seen, &flagged, &answered, &forwarded, &draft, &junk);
    json_decref(kw);
    if (pav_db_prepare(db, "op.email_reins",
                       "INSERT INTO email (ra_id, id, thread_id, subject, received_at, seen, flagged, answered, "
                       "forwarded, draft, junk, keywords, body_state) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 'none')",
                       &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, email_id) != 0 ||
        pav_db_bind_text(stmt, 3, thread_id) != 0 || pav_db_bind_text(stmt, 4, subject) != 0 ||
        pav_db_bind_int64(stmt, 5, received_at) != 0 || pav_db_bind_int(stmt, 6, seen) != 0 ||
        pav_db_bind_int(stmt, 7, flagged) != 0 || pav_db_bind_int(stmt, 8, answered) != 0 ||
        pav_db_bind_int(stmt, 9, forwarded) != 0 || pav_db_bind_int(stmt, 10, draft) != 0 ||
        pav_db_bind_int(stmt, 11, junk) != 0 || pav_db_bind_text(stmt, 12, keywords != NULL ? keywords : "{}") != 0 ||
        pav_db_step(stmt) != SQLITE_DONE) {
        return -1;
    }
    rowid = sqlite3_last_insert_rowid(db);
    if (json_is_object(boxes)) {
        return replace_mailboxes(db, ra_id, rowid, boxes, received_at);
    }
    return 0;
}

static int undo_mailbox(sqlite3 *db, const char *ra_id, json_t *undo) {
    const char *action = json_string_value(json_object_get(undo, "action"));
    json_t *payload = json_object();
    json_t *ignored = NULL;
    int rc;

    if (action == NULL || payload == NULL) {
        json_decref(payload);
        return -1;
    }
    if (strcmp(action, "create") == 0) {
        json_object_set_new(payload, "action", json_string("delete"));
        json_object_set(payload, "id", json_object_get(undo, "id"));
    } else if (strcmp(action, "rename") == 0) {
        json_object_set_new(payload, "action", json_string("rename"));
        json_object_set(payload, "id", json_object_get(undo, "id"));
        json_object_set(payload, "name", json_object_get(undo, "name"));
    } else if (strcmp(action, "move") == 0) {
        json_object_set_new(payload, "action", json_string("move"));
        json_object_set(payload, "id", json_object_get(undo, "id"));
        json_object_set(payload, "parentId", json_object_get(undo, "parentId"));
    } else if (strcmp(action, "subscribe") == 0) {
        json_object_set_new(payload, "action", json_string("subscribe"));
        json_object_set(payload, "id", json_object_get(undo, "id"));
        json_object_set(payload, "subscribed", json_object_get(undo, "subscribed"));
    } else if (strcmp(action, "delete") == 0) {
        const char *mailbox_id = json_string_value(json_object_get(undo, "id"));
        const char *name = json_string_value(json_object_get(undo, "name"));
        const char *parent = json_string_value(json_object_get(undo, "parentId"));
        const char *role = json_string_value(json_object_get(undo, "role"));
        const char *keywords = json_string_value(json_object_get(undo, "keywords"));
        const char *rights = json_string_value(json_object_get(undo, "myRights"));
        json_t *links = json_object_get(undo, "links");
        sqlite3_stmt *stmt = NULL;
        size_t i;

        json_decref(payload);
        if (mailbox_id == NULL) {
            return -1;
        }
        if (pav_db_prepare(db, "op.mbx_reins",
                           "INSERT OR REPLACE INTO mailbox (ra_id, id, parent_id, name, role, sort_order, total, "
                           "unread, total_threads, unread_threads, my_rights, is_subscribed, keywords) "
                           "VALUES (?, ?, ?, ?, ?, ?, 0, 0, 0, 0, ?, ?, ?)",
                           &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, mailbox_id) != 0 ||
            pav_db_bind_text(stmt, 3, parent) != 0 || pav_db_bind_text(stmt, 4, name != NULL ? name : "") != 0 ||
            pav_db_bind_text(stmt, 5, role) != 0 ||
            pav_db_bind_int(stmt, 6, (int)json_integer_value(json_object_get(undo, "sortOrder"))) != 0 ||
            pav_db_bind_text(stmt, 7, rights != NULL ? rights : "{}") != 0 ||
            pav_db_bind_int(stmt, 8, json_is_false(json_object_get(undo, "subscribed")) ? 0 : 1) != 0 ||
            pav_db_bind_text(stmt, 9, keywords != NULL ? keywords : "{}") != 0 || pav_db_step(stmt) != SQLITE_DONE) {
            return -1;
        }
        if (json_is_array(links)) {
            for (i = 0; i < json_array_size(links); i++) {
                json_t *link = json_array_get(links, i);
                int64_t rowid = json_integer_value(json_object_get(link, "rowid"));
                int64_t received_at = json_integer_value(json_object_get(link, "receivedAt"));

                if (rowid <= 0) {
                    continue;
                }
                if (pav_db_prepare(db, "op.mbx_relink",
                                   "INSERT OR IGNORE INTO email_mailbox (email_rowid, ra_id, mailbox_id, received_at) "
                                   "VALUES (?, ?, ?, ?)",
                                   &stmt) != 0 ||
                    pav_db_bind_int64(stmt, 1, rowid) != 0 || pav_db_bind_text(stmt, 2, ra_id) != 0 ||
                    pav_db_bind_text(stmt, 3, mailbox_id) != 0 || pav_db_bind_int64(stmt, 4, received_at) != 0 ||
                    pav_db_step(stmt) != SQLITE_DONE) {
                    return -1;
                }
            }
        }
        return 0;
    } else {
        json_decref(payload);
        return -1;
    }
    rc = apply_mailbox(db, ra_id, payload, &ignored);
    json_decref(payload);
    json_decref(ignored);
    return rc == 0 ? 0 : -1;
}

static int undo_addressbook(sqlite3 *db, const char *ra_id, json_t *undo) {
    const char *action = json_string_value(json_object_get(undo, "action"));
    json_t *payload = json_object();
    json_t *ignored = NULL;
    int rc;

    if (action == NULL || payload == NULL) {
        json_decref(payload);
        return -1;
    }
    if (strcmp(action, "create") == 0) {
        json_object_set_new(payload, "action", json_string("delete"));
        json_object_set(payload, "id", json_object_get(undo, "id"));
    } else if (strcmp(action, "rename") == 0) {
        json_object_set_new(payload, "action", json_string("rename"));
        json_object_set(payload, "id", json_object_get(undo, "id"));
        json_object_set(payload, "name", json_object_get(undo, "name"));
    } else if (strcmp(action, "delete") == 0) {
        const char *book_id = json_string_value(json_object_get(undo, "id"));
        const char *name = json_string_value(json_object_get(undo, "name"));
        const char *rights = json_string_value(json_object_get(undo, "myRights"));
        const char *keywords = json_string_value(json_object_get(undo, "keywords"));
        sqlite3_stmt *stmt = NULL;

        json_decref(payload);
        if (book_id == NULL) {
            return -1;
        }
        if (pav_db_prepare(db, "op.ab_reins",
                           "INSERT OR REPLACE INTO addressbook (ra_id, id, name, is_default, my_rights, keywords) "
                           "VALUES (?, ?, ?, ?, ?, ?)",
                           &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, book_id) != 0 ||
            pav_db_bind_text(stmt, 3, name != NULL ? name : "") != 0 ||
            pav_db_bind_int(stmt, 4, json_is_true(json_object_get(undo, "isDefault")) ? 1 : 0) != 0 ||
            pav_db_bind_text(stmt, 5, rights != NULL ? rights : "{}") != 0 ||
            pav_db_bind_text(stmt, 6, keywords != NULL ? keywords : "{}") != 0 || pav_db_step(stmt) != SQLITE_DONE) {
            return -1;
        }
        return 0;
    } else {
        json_decref(payload);
        return -1;
    }
    rc = apply_addressbook(db, ra_id, payload, &ignored);
    json_decref(payload);
    json_decref(ignored);
    return rc == 0 ? 0 : -1;
}

static int read_state(sqlite3 *db, const char *ra_id, const char *type, char *out, size_t out_n) {
    sqlite3_stmt *stmt = NULL;

    out[0] = '\0';
    if (pav_db_prepare(db, "op.state_get", "SELECT state FROM sync_state WHERE ra_id = ? AND type = ?", &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, type) != 0) {
        return -1;
    }
    if (pav_db_step(stmt) == SQLITE_ROW && sqlite3_column_text(stmt, 0) != NULL) {
        copy_fit(out, out_n, (const char *)sqlite3_column_text(stmt, 0));
    }
    return 0;
}

static int coalesce_flags(sqlite3 *db, EnqJob *job, const char *payload_text) {
    sqlite3_stmt *stmt = NULL;
    const char *email_id = json_string_value(json_object_get(job->payload, "id"));
    int64_t last_id = 0;
    char last_kind[KIND_MAX];
    char *last_payload = NULL;
    json_t *prev;
    json_t *merged;

    last_kind[0] = '\0';
    if (email_id == NULL || strcmp(job->kind, "email.flags") != 0 ||
        json_is_object(json_object_get(job->payload, "replace"))) {
        return 0;
    }
    if (pav_db_prepare(db, "op.last",
                       "SELECT id, kind, payload FROM op_queue WHERE ra_id = ? AND status IN ('pending', 'held') "
                       "ORDER BY id DESC LIMIT 1",
                       &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, job->ra_id) != 0) {
        return -1;
    }
    if (pav_db_step(stmt) != SQLITE_ROW) {
        return 0;
    }
    last_id = sqlite3_column_int64(stmt, 0);
    copy_fit(last_kind, sizeof(last_kind), (const char *)sqlite3_column_text(stmt, 1));
    last_payload = dup_text((const char *)sqlite3_column_text(stmt, 2));
    if (strcmp(last_kind, "email.flags") != 0 || last_payload == NULL) {
        free(last_payload);
        return 0;
    }
    prev = load_json(last_payload);
    free(last_payload);
    if (strcmp(json_string_value(json_object_get(prev, "id")) != NULL ? json_string_value(json_object_get(prev, "id")) : "",
               email_id) != 0) {
        json_decref(prev);
        return 0;
    }
    merged = json_deep_copy(prev);
    json_decref(prev);
    if (merged == NULL) {
        return -1;
    }
    if (json_object_get(job->payload, "seen") != NULL) {
        json_object_set(merged, "seen", json_object_get(job->payload, "seen"));
    }
    if (json_object_get(job->payload, "flagged") != NULL) {
        json_object_set(merged, "flagged", json_object_get(job->payload, "flagged"));
    }
    if (json_object_get(job->payload, "answered") != NULL) {
        json_object_set(merged, "answered", json_object_get(job->payload, "answered"));
    }
    if (json_object_get(job->payload, "forwarded") != NULL) {
        json_object_set(merged, "forwarded", json_object_get(job->payload, "forwarded"));
    }
    if (json_is_array(json_object_get(job->payload, "add"))) {
        json_object_set(merged, "add", json_object_get(job->payload, "add"));
    }
    if (json_is_array(json_object_get(job->payload, "remove"))) {
        json_object_set(merged, "remove", json_object_get(job->payload, "remove"));
    }
    {
        char *text = dump_json(merged);

        json_decref(merged);
        if (text == NULL) {
            return -1;
        }
        if (pav_db_prepare(db, "op.coalesce", "UPDATE op_queue SET payload = ? WHERE id = ?", &stmt) != 0 ||
            pav_db_bind_text(stmt, 1, text) != 0 || pav_db_bind_int64(stmt, 2, last_id) != 0 ||
            pav_db_step(stmt) != SQLITE_DONE) {
            free(text);
            return -1;
        }
        free(text);
        (void)payload_text;
        job->op_id = last_id;
        return 1;
    }
}

static int enqueue_job(void *ctx, sqlite3 *db) {
    EnqJob *job = ctx;
    PavOpKind *kind;
    json_t *undo = NULL;
    char *payload_text;
    char *undo_text;
    char state[STATE_MAX];
    sqlite3_stmt *stmt = NULL;
    int applied;
    int coalesced;
    const char *status;
    int64_t not_before = 0;

    pthread_mutex_lock(&g_mu);
    kind = find_kind(job->kind);
    pthread_mutex_unlock(&g_mu);
    if (kind == NULL) {
        copy_fit(job->err, sizeof(job->err), "unknown op kind");
        return -1;
    }
    applied = kind->apply_local(db, job->ra_id, job->payload, &undo);
    if (applied == 1) {
        copy_fit(job->err, sizeof(job->err), "not found");
        json_decref(undo);
        return -1;
    }
    if (applied != 0) {
        copy_fit(job->err, sizeof(job->err), "cannot apply");
        json_decref(undo);
        return -1;
    }
    payload_text = dump_json(job->payload);
    undo_text = dump_json(undo);
    json_decref(undo);
    if (payload_text == NULL || undo_text == NULL) {
        free(payload_text);
        free(undo_text);
        return -1;
    }
    coalesced = coalesce_flags(db, job, payload_text);
    if (coalesced < 0) {
        free(payload_text);
        free(undo_text);
        return -1;
    }
    if (coalesced > 0) {
        free(payload_text);
        free(undo_text);
        return 0;
    }
    if (read_state(db, job->ra_id,
                   strcmp(job->kind, "mailbox.set") == 0
                       ? "Mailbox"
                       : (strcmp(job->kind, "addressbook.set") == 0
                              ? "AddressBook"
                              : (strcmp(job->kind, "contact.set") == 0 ? "ContactCard" : "Email")),
                   state, sizeof(state)) != 0) {
        free(payload_text);
        free(undo_text);
        return -1;
    }
    status = job->hold ? "held" : "pending";
    if (job->hold) {
        not_before = job->now_ms + job->hold_ms;
    }
    if (pav_db_prepare(db, "op.ins",
                       "INSERT INTO op_queue (ra_id, kind, payload, base_state, created, not_before, attempts, "
                       "status, undo_payload) VALUES (?, ?, ?, ?, ?, ?, 0, ?, ?)",
                       &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, job->ra_id) != 0 || pav_db_bind_text(stmt, 2, job->kind) != 0 ||
        pav_db_bind_text(stmt, 3, payload_text) != 0 || pav_db_bind_text(stmt, 4, state) != 0 ||
        pav_db_bind_int64(stmt, 5, job->now_ms) != 0 || pav_db_bind_int64(stmt, 6, not_before) != 0 ||
        pav_db_bind_text(stmt, 7, status) != 0 || pav_db_bind_text(stmt, 8, undo_text) != 0 ||
        pav_db_step(stmt) != SQLITE_DONE) {
        free(payload_text);
        free(undo_text);
        return -1;
    }
    job->op_id = sqlite3_last_insert_rowid(db);
    free(payload_text);
    free(undo_text);
    return 0;
}

int pav_op_enqueue(const char *ra_id, const char *kind, json_t *payload, int hold, int64_t *op_id) {
    EnqJob job;

    if (ra_id == NULL || kind == NULL || payload == NULL || !pav_db_writer_running()) {
        return -1;
    }
    memset(&job, 0, sizeof(job));
    copy_fit(job.ra_id, sizeof(job.ra_id), ra_id);
    copy_fit(job.kind, sizeof(job.kind), kind);
    job.payload = payload;
    job.hold = hold ? 1 : 0;
    job.now_ms = now_ms();
    job.hold_ms = g_hold_ms;
    if (pav_db_call(enqueue_job, &job) != 0) {
        return -1;
    }
    if (op_id != NULL) {
        *op_id = job.op_id;
    }
    pav_opqueue_kick();
    return 0;
}

static json_t *inverse_payload(const char *kind, json_t *undo) {
    json_t *payload = json_object();
    const char *action;

    if (payload == NULL || undo == NULL) {
        json_decref(payload);
        return NULL;
    }
    if (strcmp(kind, "email.flags") == 0) {
        json_object_set(payload, "id", json_object_get(undo, "id"));
        json_object_set(payload, "replace", json_object_get(undo, "keywords"));
        return payload;
    }
    if (strcmp(kind, "email.move") == 0) {
        json_object_set(payload, "id", json_object_get(undo, "id"));
        json_object_set(payload, "mailboxIds", json_object_get(undo, "mailboxIds"));
        return payload;
    }
    if (strcmp(kind, "addressbook.set") == 0) {
        action = json_string_value(json_object_get(undo, "action"));
        if (action == NULL) {
            json_decref(payload);
            return NULL;
        }
        if (strcmp(action, "create") == 0) {
            json_object_set_new(payload, "action", json_string("delete"));
            json_object_set(payload, "id", json_object_get(undo, "id"));
            return payload;
        }
        if (strcmp(action, "rename") == 0) {
            json_object_set_new(payload, "action", json_string("rename"));
            json_object_set(payload, "id", json_object_get(undo, "id"));
            json_object_set(payload, "name", json_object_get(undo, "name"));
            return payload;
        }
    }
    if (strcmp(kind, "contact.set") == 0) {
        action = json_string_value(json_object_get(undo, "action"));
        if (action == NULL) {
            json_decref(payload);
            return NULL;
        }
        if (strcmp(action, "create") == 0) {
            json_object_set_new(payload, "action", json_string("delete"));
            json_object_set(payload, "id", json_object_get(undo, "id"));
            return payload;
        }
        if (strcmp(action, "save") == 0) {
            json_object_set_new(payload, "action", json_string("save"));
            json_object_set_new(payload, "create", json_false());
            json_object_set(payload, "id", json_object_get(undo, "id"));
            json_object_set(payload, "card", json_object_get(undo, "card"));
            return payload;
        }
        if (strcmp(action, "delete") == 0) {
            json_object_set_new(payload, "action", json_string("save"));
            json_object_set_new(payload, "create", json_true());
            json_object_set(payload, "id", json_object_get(undo, "id"));
            json_object_set(payload, "card", json_object_get(undo, "card"));
            json_object_set(payload, "allowRemote", json_object_get(undo, "allowRemote"));
            json_object_set(payload, "keywords", json_object_get(undo, "keywords"));
            json_object_set(payload, "created", json_object_get(undo, "created"));
            json_object_set(payload, "updated", json_object_get(undo, "updated"));
            return payload;
        }
    }
    if (strcmp(kind, "mailbox.set") == 0) {
        action = json_string_value(json_object_get(undo, "action"));
        if (action == NULL) {
            json_decref(payload);
            return NULL;
        }
        if (strcmp(action, "create") == 0) {
            json_object_set_new(payload, "action", json_string("delete"));
            json_object_set(payload, "id", json_object_get(undo, "id"));
            return payload;
        }
        if (strcmp(action, "rename") == 0) {
            json_object_set_new(payload, "action", json_string("rename"));
            json_object_set(payload, "id", json_object_get(undo, "id"));
            json_object_set(payload, "name", json_object_get(undo, "name"));
            return payload;
        }
        if (strcmp(action, "move") == 0) {
            json_object_set_new(payload, "action", json_string("move"));
            json_object_set(payload, "id", json_object_get(undo, "id"));
            json_object_set(payload, "parentId", json_object_get(undo, "parentId"));
            return payload;
        }
        if (strcmp(action, "subscribe") == 0) {
            json_object_set_new(payload, "action", json_string("subscribe"));
            json_object_set(payload, "id", json_object_get(undo, "id"));
            json_object_set(payload, "subscribed", json_object_get(undo, "subscribed"));
            return payload;
        }
    }
    json_decref(payload);
    return NULL;
}

static int undo_job(void *ctx, sqlite3 *db) {
    UndoJob *job = ctx;
    sqlite3_stmt *stmt = NULL;
    char status[16];
    char kind[KIND_MAX];
    char ra_id[RA_MAX];
    char *undo_text = NULL;
    json_t *undo;
    json_t *inverse;
    EnqJob enq;
    const char *action;

    status[0] = '\0';
    if (pav_db_prepare(db, "op.undo_get",
                       "SELECT status, kind, ra_id, undo_payload FROM op_queue WHERE id = ?", &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, job->op_id) != 0) {
        return -1;
    }
    if (pav_db_step(stmt) != SQLITE_ROW) {
        job->missing = 1;
        return -1;
    }
    copy_fit(status, sizeof(status), (const char *)sqlite3_column_text(stmt, 0));
    copy_fit(kind, sizeof(kind), (const char *)sqlite3_column_text(stmt, 1));
    copy_fit(ra_id, sizeof(ra_id), (const char *)sqlite3_column_text(stmt, 2));
    undo_text = dup_text((const char *)sqlite3_column_text(stmt, 3));
    undo = load_json(undo_text);
    free(undo_text);
    if (strcmp(status, "sending") == 0 || strcmp(status, "undone") == 0 || strcmp(status, "dropped") == 0) {
        job->too_late = 1;
        json_decref(undo);
        return -1;
    }
    if (strcmp(status, "pending") == 0 || strcmp(status, "held") == 0) {
        if (strcmp(kind, "email.flags") == 0) {
            if (undo_flags(db, ra_id, undo) != 0) {
                json_decref(undo);
                return -1;
            }
        } else if (strcmp(kind, "email.move") == 0) {
            if (undo_move(db, ra_id, undo) != 0) {
                json_decref(undo);
                return -1;
            }
        } else if (strcmp(kind, "email.destroy") == 0) {
            if (undo_destroy(db, ra_id, undo) != 0) {
                json_decref(undo);
                return -1;
            }
        } else if (strcmp(kind, "mailbox.set") == 0) {
            if (undo_mailbox(db, ra_id, undo) != 0) {
                json_decref(undo);
                return -1;
            }
        } else if (strcmp(kind, "addressbook.set") == 0) {
            if (undo_addressbook(db, ra_id, undo) != 0) {
                json_decref(undo);
                return -1;
            }
        } else if (strcmp(kind, "contact.set") == 0) {
            if (undo_contact(db, ra_id, undo) != 0) {
                json_decref(undo);
                return -1;
            }
        } else if (strcmp(kind, "draft.destroy") == 0) {
            if (pav_draft_undo_destroy(db, ra_id, undo) != 0) {
                json_decref(undo);
                return -1;
            }
        }
        json_decref(undo);
        if (pav_db_prepare(db, "op.undo_drop", "UPDATE op_queue SET status = 'dropped' WHERE id = ?", &stmt) != 0 ||
            pav_db_bind_int64(stmt, 1, job->op_id) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
            return -1;
        }
        return 0;
    }
    if (strcmp(status, "done") != 0) {
        job->too_late = 1;
        json_decref(undo);
        return -1;
    }
    if (strcmp(kind, "email.destroy") == 0) {
        job->too_late = 1;
        json_decref(undo);
        return -1;
    }
    action = json_string_value(json_object_get(undo, "action"));
    if ((strcmp(kind, "mailbox.set") == 0 || strcmp(kind, "addressbook.set") == 0) && action != NULL &&
        strcmp(action, "delete") == 0) {
        job->too_late = 1;
        json_decref(undo);
        return -1;
    }
    inverse = inverse_payload(kind, undo);
    json_decref(undo);
    if (inverse == NULL) {
        return -1;
    }
    memset(&enq, 0, sizeof(enq));
    copy_fit(enq.ra_id, sizeof(enq.ra_id), ra_id);
    copy_fit(enq.kind, sizeof(enq.kind), kind);
    enq.payload = inverse;
    enq.hold = 0;
    enq.now_ms = job->now_ms;
    enq.hold_ms = g_hold_ms;
    if (enqueue_job(&enq, db) != 0) {
        json_decref(inverse);
        return -1;
    }
    json_decref(inverse);
    if (pav_db_prepare(db, "op.undo_done", "UPDATE op_queue SET status = 'undone' WHERE id = ?", &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, job->op_id) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
        return -1;
    }
    return 0;
}

static int pick_job(void *ctx, sqlite3 *db) {
    FlushPick *pick = ctx;
    sqlite3_stmt *stmt = NULL;
    int64_t now = now_ms();

    pick->found = 0;
    if (pav_db_prepare(db, "op.pick",
                       "SELECT o.id, o.ra_id, o.kind, o.payload, o.base_state, o.attempts, o.last_error FROM op_queue o "
                       "WHERE ((o.status = 'pending' AND (o.not_before IS NULL OR o.not_before <= 0 OR o.not_before <= ?)) "
                       "OR (o.status = 'held' AND (o.not_before IS NULL OR o.not_before <= ?))) "
                       "AND (?3 = '' OR (o.ra_id != ?3 AND o.ra_id NOT LIKE (?3 || '/%'))) "
                       "AND NOT EXISTS (SELECT 1 FROM op_queue p WHERE p.ra_id = o.ra_id AND p.id < o.id "
                       "AND p.status IN ('pending', 'held', 'sending')) "
                       "ORDER BY o.id ASC LIMIT 1",
                       &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, now) != 0 || pav_db_bind_int64(stmt, 2, now) != 0 ||
        pav_db_bind_text(stmt, 3, pick->skip_account) != 0) {
        return -1;
    }
    if (pav_db_step(stmt) != SQLITE_ROW) {
        return 0;
    }
    pick->op_id = sqlite3_column_int64(stmt, 0);
    copy_fit(pick->ra_id, sizeof(pick->ra_id), (const char *)sqlite3_column_text(stmt, 1));
    copy_fit(pick->kind, sizeof(pick->kind), (const char *)sqlite3_column_text(stmt, 2));
    pick->payload = dup_text((const char *)sqlite3_column_text(stmt, 3));
    pick->base_state = dup_text((const char *)sqlite3_column_text(stmt, 4));
    pick->attempts = sqlite3_column_int(stmt, 5);
    copy_fit(pick->last_error, sizeof(pick->last_error), (const char *)sqlite3_column_text(stmt, 6));
    pick->found = 1;
    if (pav_db_prepare(db, "op.sending", "UPDATE op_queue SET status = 'sending' WHERE id = ?", &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, pick->op_id) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
        return -1;
    }
    return 0;
}

static int load_net(const char *ra_id, NetInfo *info) {
    PavConfigLoad *load = pav_core_load();
    json_t *accounts;
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    json_t *session;
    const char *api;
    size_t i;
    char *session_json = NULL;

    memset(info, 0, sizeof(*info));
    if (split_ra(ra_id, info->account_id, sizeof(info->account_id), info->jmap_id, sizeof(info->jmap_id)) != 0) {
        return -1;
    }
    if (load == NULL || load->profile == NULL) {
        return -1;
    }
    accounts = json_object_get((json_t *)load->profile->doc, "accounts");
    if (json_is_array(accounts)) {
        for (i = 0; i < json_array_size(accounts); i++) {
            json_t *acct = json_array_get(accounts, i);
            const char *id = json_string_value(json_object_get(acct, "id"));
            const char *auth;

            if (id == NULL || strcmp(id, info->account_id) != 0) {
                continue;
            }
            copy_fit(info->username, sizeof(info->username), json_string_value(json_object_get(acct, "username")));
            auth = json_string_value(json_object_get(acct, "auth"));
            copy_fit(info->auth, sizeof(info->auth), auth != NULL && auth[0] != '\0' ? auth : "basic");
            copy_fit(info->ca_file, sizeof(info->ca_file), pav_account_ca_path(acct));
            copy_fit(info->api_url, sizeof(info->api_url), json_string_value(json_object_get(acct, "apiUrl")));
            break;
        }
    }
    snprintf(info->keyring_user, sizeof(info->keyring_user), "%s/%s", load->profile->id, info->account_id);
    if (pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "op.session",
                       "SELECT session_json FROM account_state WHERE account_id = ?", &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, info->account_id) != 0) {
        pav_db_read_end(read);
        return -1;
    }
    if (pav_db_step(stmt) == SQLITE_ROW) {
        session_json = dup_text((const char *)sqlite3_column_text(stmt, 0));
    }
    stmt = NULL;
    if (pav_db_prepare(pav_db_read_handle(read), "op.state_get", "SELECT state FROM sync_state WHERE ra_id = ? AND type = ?",
                       &stmt) == 0 &&
        pav_db_bind_text(stmt, 1, ra_id) == 0 && pav_db_bind_text(stmt, 2, "Email") == 0 &&
        pav_db_step(stmt) == SQLITE_ROW) {
        copy_fit(info->email_state, sizeof(info->email_state), (const char *)sqlite3_column_text(stmt, 0));
    }
    stmt = NULL;
    if (pav_db_prepare(pav_db_read_handle(read), "op.state_get", "SELECT state FROM sync_state WHERE ra_id = ? AND type = ?",
                       &stmt) == 0 &&
        pav_db_bind_text(stmt, 1, ra_id) == 0 && pav_db_bind_text(stmt, 2, "Mailbox") == 0 &&
        pav_db_step(stmt) == SQLITE_ROW) {
        copy_fit(info->mailbox_state, sizeof(info->mailbox_state), (const char *)sqlite3_column_text(stmt, 0));
    }
    stmt = NULL;
    if (pav_db_prepare(pav_db_read_handle(read), "op.state_get", "SELECT state FROM sync_state WHERE ra_id = ? AND type = ?",
                       &stmt) == 0 &&
        pav_db_bind_text(stmt, 1, ra_id) == 0 && pav_db_bind_text(stmt, 2, "AddressBook") == 0 &&
        pav_db_step(stmt) == SQLITE_ROW) {
        copy_fit(info->ab_state, sizeof(info->ab_state), (const char *)sqlite3_column_text(stmt, 0));
    }
    stmt = NULL;
    if (pav_db_prepare(pav_db_read_handle(read), "op.state_get", "SELECT state FROM sync_state WHERE ra_id = ? AND type = ?",
                       &stmt) == 0 &&
        pav_db_bind_text(stmt, 1, ra_id) == 0 && pav_db_bind_text(stmt, 2, "ContactCard") == 0 &&
        pav_db_step(stmt) == SQLITE_ROW) {
        copy_fit(info->card_state, sizeof(info->card_state), (const char *)sqlite3_column_text(stmt, 0));
    }
    pav_db_read_end(read);
    if (info->api_url[0] == '\0' && session_json != NULL) {
        session = load_json(session_json);
        api = json_string_value(json_object_get(session, "apiUrl"));
        copy_fit(info->api_url, sizeof(info->api_url), api);
        json_decref(session);
    }
    free(session_json);
    return info->api_url[0] != '\0' ? 0 : -1;
}

static char *build_http_body(json_t *method_calls, const char *kind) {
    json_t *root = json_object();
    json_t *using = json_array();
    char *text;

    if (root == NULL || using == NULL) {
        json_decref(root);
        json_decref(using);
        json_decref(method_calls);
        return NULL;
    }
    json_array_append_new(using, json_string("urn:ietf:params:jmap:core"));
    if (kind != NULL && (strcmp(kind, "addressbook.set") == 0 || strcmp(kind, "contact.set") == 0)) {
        json_array_append_new(using, json_string("urn:ietf:params:jmap:contacts"));
    } else {
        json_array_append_new(using, json_string("urn:ietf:params:jmap:mail"));
    }
    json_object_set_new(root, "using", using);
    json_object_set_new(root, "methodCalls", method_calls);
    json_object_set_new(root, "RequestId", json_string("pav-m6"));
    text = json_dumps(root, JSON_COMPACT);
    json_decref(root);
    return text;
}

static void op_on_done(PavReq *req, void *user);

static int mark_status(int64_t op_id, const char *status, const char *error, int attempts, int64_t not_before);

static int status_job(void *ctx, sqlite3 *db);

typedef struct StatusJob {
    int64_t op_id;
    char status[16];
    char error[160];
    int attempts;
    int64_t not_before;
} StatusJob;

static int status_job(void *ctx, sqlite3 *db) {
    StatusJob *job = ctx;
    sqlite3_stmt *stmt = NULL;

    if (pav_db_prepare(db, "op.status",
                       "UPDATE op_queue SET status = ?, last_error = ?, attempts = ?, not_before = ? WHERE id = ?",
                       &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, job->status) != 0 || pav_db_bind_text(stmt, 2, job->error) != 0 ||
        pav_db_bind_int(stmt, 3, job->attempts) != 0 || pav_db_bind_int64(stmt, 4, job->not_before) != 0 ||
        pav_db_bind_int64(stmt, 5, job->op_id) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
        return -1;
    }
    return 0;
}

static int mark_status(int64_t op_id, const char *status, const char *error, int attempts, int64_t not_before) {
    StatusJob job;

    memset(&job, 0, sizeof(job));
    job.op_id = op_id;
    copy_fit(job.status, sizeof(job.status), status);
    copy_fit(job.error, sizeof(job.error), error);
    job.attempts = attempts;
    job.not_before = not_before;
    return pav_db_call(status_job, &job);
}

/* Clear the in-flight flush. Returns 1 when a kick arrived meanwhile. */
static int flush_release(void) {
    int again;

    pthread_mutex_lock(&g_mu);
    g_flushing = 0;
    g_flush_op = 0;
    again = g_kick_again;
    g_kick_again = 0;
    pthread_mutex_unlock(&g_mu);
    return again;
}

static void flush_done(void) {
    if (flush_release()) {
        pav_opqueue_kick();
    }
}

/* 0 claimed the flush. -1 stopped, or a flush is already running. */
static int flush_claim(void) {
    pthread_mutex_lock(&g_mu);
    if (!g_alive) {
        pthread_mutex_unlock(&g_mu);
        return -1;
    }
    if (g_flushing) {
        g_kick_again = 1;
        pthread_mutex_unlock(&g_mu);
        return -1;
    }
    g_flushing = 1;
    g_kick_again = 0;
    pthread_mutex_unlock(&g_mu);
    return 0;
}

static int reapply_job(void *ctx, sqlite3 *db) {
    FlushPick *pick = ctx;
    PavOpKind *kind;
    json_t *payload;
    json_t *undo = NULL;
    int applied;

    pthread_mutex_lock(&g_mu);
    kind = find_kind(pick->kind);
    pthread_mutex_unlock(&g_mu);
    if (kind == NULL) {
        return -1;
    }
    payload = load_json(pick->payload);
    applied = kind->apply_local(db, pick->ra_id, payload, &undo);
    json_decref(payload);
    json_decref(undo);
    return applied;
}

static int64_t retry_delay_ms(int attempts) {
    int shift = attempts < 1 ? 0 : attempts - 1;
    int64_t delay;

    if (shift > 8) {
        shift = 8;
    }
    delay = 1000LL << shift;
    if (delay > 300000) {
        delay = 300000;
    }
    return delay;
}

/* 1 posted and waiting, 0 finished this op without waiting, -1 idle or stopped. */
static int flush_one(void) {
    FlushPick pick;
    NetInfo net;
    PavOpKind *kind;
    json_t *payload;
    json_t *calls = NULL;
    OpReq *req;
    const char *if_in_state;
    int reapplied;

    memset(&pick, 0, sizeof(pick));
    pthread_mutex_lock(&g_mu);
    copy_fit(pick.skip_account, sizeof(pick.skip_account), g_mismatch_account);
    pthread_mutex_unlock(&g_mu);
    if (pav_db_call(pick_job, &pick) != 0 || !pick.found) {
        free(pick.payload);
        free(pick.base_state);
        return -1;
    }
    pthread_mutex_lock(&g_mu);
    g_flush_op = pick.op_id;
    kind = find_kind(pick.kind);
    pthread_mutex_unlock(&g_mu);
    if (pick.last_error[0] != '\0' && strcmp(pick.last_error, "stateMismatch") == 0) {
        reapplied = pav_db_call(reapply_job, &pick);
        if (reapplied == 1) {
            mark_status(pick.op_id, "dropped", "notFound", pick.attempts, 0);
            free(pick.payload);
            free(pick.base_state);
            return 0;
        }
        if (reapplied != 0) {
            mark_status(pick.op_id, "failed", "cannot reapply", pick.attempts, 0);
            free(pick.payload);
            free(pick.base_state);
            return 0;
        }
    }
    if (kind == NULL || load_net(pick.ra_id, &net) != 0) {
        mark_status(pick.op_id, "failed", "cannot reach account", pick.attempts, 0);
        free(pick.payload);
        free(pick.base_state);
        return 0;
    }
    payload = load_json(pick.payload);
    if (strcmp(pick.kind, "mailbox.set") == 0) {
        if_in_state = net.mailbox_state;
    } else if (strcmp(pick.kind, "addressbook.set") == 0) {
        if_in_state = net.ab_state;
    } else if (strcmp(pick.kind, "contact.set") == 0) {
        if_in_state = net.card_state;
    } else {
        if_in_state = net.email_state;
    }
    if (if_in_state[0] == '\0') {
        if_in_state = pick.base_state;
    }
    if (kind->build_request(net.jmap_id, if_in_state, payload, &calls) != 0) {
        json_decref(payload);
        mark_status(pick.op_id, "failed", "cannot build request", pick.attempts, 0);
        free(pick.payload);
        free(pick.base_state);
        return 0;
    }
    json_decref(payload);
    req = calloc(1, sizeof(*req));
    if (req == NULL) {
        json_decref(calls);
        mark_status(pick.op_id, "pending", "out of memory", pick.attempts, 0);
        free(pick.payload);
        free(pick.base_state);
        return -1;
    }
    req->op_id = pick.op_id;
    copy_fit(req->ra_id, sizeof(req->ra_id), pick.ra_id);
    copy_fit(req->kind, sizeof(req->kind), pick.kind);
    req->payload = pick.payload;
    req->body = build_http_body(calls, pick.kind);
    copy_fit(req->url, sizeof(req->url), net.api_url);
    copy_fit(req->ca_file, sizeof(req->ca_file), net.ca_file);
    copy_fit(req->keyring_user, sizeof(req->keyring_user), net.keyring_user);
    copy_fit(req->username, sizeof(req->username), net.username);
    copy_fit(req->auth_method, sizeof(req->auth_method), net.auth);
    copy_fit(req->account_id, sizeof(req->account_id), net.account_id);
    free(pick.base_state);
    if (req->body == NULL) {
        free(req->payload);
        free(req);
        mark_status(pick.op_id, "pending", "cannot build body", pick.attempts, 0);
        return -1;
    }
    req->req.method = "POST";
    req->req.url = req->url;
    req->req.account_id = req->account_id;
    req->req.keyring_user = req->keyring_user;
    req->req.username = req->username;
    req->req.auth_method = req->auth_method;
    req->req.ca_file = req->ca_file[0] != '\0' ? req->ca_file : NULL;
    req->req.body = req->body;
    req->req.body_len = strlen(req->body);
    req->req.headers = json_pack("{s:s}", "Content-Type", "application/json");
    req->req.on_done = op_on_done;
    req->req.user = req;
    /* The queue owns retry and backoff. One net attempt keeps a cut visible
       as pending instead of holding the row in sending across net retries. */
    req->req.retry_count = PAV_NET_RETRY_MAX - 1;
    if (g_activity == 0) {
        g_activity = pav_activity_begin("queue.flush", net.account_id, "Flush queue", 0, 0);
    }
    if (req->req.headers == NULL || pav_net_request(&req->req) != 0) {
        if (req->req.headers != NULL) {
            json_decref(req->req.headers);
        }
        free(req->body);
        free(req->payload);
        free(req);
        mark_status(pick.op_id, "pending", "cannot send", pick.attempts, now_ms() + retry_delay_ms(pick.attempts + 1));
        return -1;
    }
    return 1;
}

static void start_flush(void) {
    int step;
    int again;

    for (;;) {
        if (flush_claim() != 0) {
            return;
        }
        for (;;) {
            step = flush_one();
            if (step == 1) {
                return;
            }
            if (step == 0) {
                continue;
            }
            again = flush_release();
            break;
        }
        if (!again) {
            return;
        }
    }
}

void pav_opqueue_kick(void) {
    start_flush();
}

void pav_opqueue_sync_settled(const char *account_id) {
    int kick = 0;

    if (account_id == NULL || account_id[0] == '\0') {
        return;
    }
    pthread_mutex_lock(&g_mu);
    if (g_mismatch_account[0] != '\0' && strcmp(g_mismatch_account, account_id) == 0) {
        g_mismatch_account[0] = '\0';
        kick = 1;
    }
    pthread_mutex_unlock(&g_mu);
    if (kick) {
        pav_opqueue_kick();
    }
}

static void op_on_done(PavReq *req, void *user) {
    OpReq *owned = user;
    OpResult *result;
    PavJmapResp parsed;
    char err[160];

    (void)req;
    result = calloc(1, sizeof(*result));
    if (result == NULL) {
        int64_t op_id = owned->op_id;

        if (owned->req.headers != NULL) {
            json_decref(owned->req.headers);
        }
        if (owned->req.resp_headers != NULL) {
            json_decref(owned->req.resp_headers);
        }
        pav_net_free(owned->req.body_out);
        free(owned->body);
        free(owned->payload);
        free(owned);
        mark_status(op_id, "pending", "out of memory", 0, 0);
        flush_done();
        return;
    }
    result->kind = PAV_OP_RESULT_KIND;
    result->op_id = owned->op_id;
    result->status = owned->req.status_code;
    result->auth_rc = owned->req.auth_rc;
    memset(&parsed, 0, sizeof(parsed));
    err[0] = '\0';
    if (owned->req.status_code == 200 && owned->req.body_out != NULL && owned->req.body_out_len > 0 &&
        pav_jmap_parse_response(owned->req.body_out, owned->req.body_out_len, &parsed, err, sizeof(err)) == 0) {
        result->parsed = 1;
        result->method_responses = parsed.method_responses;
        parsed.method_responses = NULL;
    } else if (err[0] != '\0') {
        copy_fit(result->error, sizeof(result->error), err);
    }
    json_decref(parsed.method_responses);
    if (owned->req.headers != NULL) {
        json_decref(owned->req.headers);
        owned->req.headers = NULL;
    }
    if (owned->req.resp_headers != NULL) {
        json_decref(owned->req.resp_headers);
        owned->req.resp_headers = NULL;
    }
    pav_net_free(owned->req.body_out);
    owned->req.body_out = NULL;
    free(owned->body);
    free(owned->payload);
    free(owned);
    if (pav_core_post_sync(result) != 0) {
        pav_opqueue_result_free(result);
        flush_done();
    }
}

void pav_opqueue_result_free(void *result) {
    OpResult *r = result;

    if (r == NULL) {
        return;
    }
    json_decref(r->method_responses);
    free(r);
}

static const json_t *method_body(const json_t *resp, const char *name) {
    size_t i;

    if (!json_is_array(resp)) {
        return NULL;
    }
    for (i = 0; i < json_array_size(resp); i++) {
        const json_t *call = json_array_get(resp, i);
        const char *got = json_string_value(json_array_get(call, 0));

        if (got != NULL && strcmp(got, name) == 0) {
            return json_array_get(call, 1);
        }
        if (got != NULL && strcmp(got, "error") == 0) {
            return json_array_get(call, 1);
        }
    }
    return NULL;
}

static int apply_result_job(void *ctx, sqlite3 *db) {
    ResultJob *job = ctx;
    PavOpKind *kind;
    sqlite3_stmt *stmt = NULL;

    pthread_mutex_lock(&g_mu);
    kind = find_kind(job->kind);
    pthread_mutex_unlock(&g_mu);
    if (job->network) {
        return 0;
    }
    if (job->mismatch) {
        return 0;
    }
    if (kind == NULL) {
        copy_fit(job->err, sizeof(job->err), "unknown op kind");
        return -1;
    }
    if (kind->on_result(db, job->ra_id, job->payload, job->response, &job->meaningful) != 0 && job->meaningful) {
        copy_fit(job->err, sizeof(job->err), "server rejected");
        return -1;
    }
    if (pav_db_prepare(db, "op.done", "UPDATE op_queue SET status = ? WHERE id = ?", &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, job->not_found || !job->meaningful ? "dropped" : "done") != 0 ||
        pav_db_bind_int64(stmt, 2, job->op_id) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
        return -1;
    }
    return 0;
}

static int load_op_job(void *ctx, sqlite3 *db) {
    ResultJob *job = ctx;
    sqlite3_stmt *stmt = NULL;

    if (pav_db_prepare(db, "op.load", "SELECT ra_id, kind, payload, attempts, last_error FROM op_queue WHERE id = ?",
                       &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, job->op_id) != 0 || pav_db_step(stmt) != SQLITE_ROW) {
        return -1;
    }
    copy_fit(job->ra_id, sizeof(job->ra_id), (const char *)sqlite3_column_text(stmt, 0));
    copy_fit(job->kind, sizeof(job->kind), (const char *)sqlite3_column_text(stmt, 1));
    job->payload = load_json((const char *)sqlite3_column_text(stmt, 2));
    job->attempts = sqlite3_column_int(stmt, 3);
    copy_fit(job->last_error, sizeof(job->last_error), (const char *)sqlite3_column_text(stmt, 4));
    return 0;
}

static void post_conflict(int64_t op_id, const char *kind, const char *detail) {
    json_t *obj = json_object();
    char *text;

    if (obj == NULL) {
        return;
    }
    json_object_set_new(obj, "opId", json_integer(op_id));
    json_object_set_new(obj, "kind", json_string(kind != NULL ? kind : ""));
    json_object_set_new(obj, "detail", json_string(detail != NULL ? detail : ""));
    text = json_dumps(obj, JSON_COMPACT);
    json_decref(obj);
    if (text != NULL) {
        pav_event_post("queue.conflict", text);
        free(text);
    }
}

static void post_messages_changed(const char *account_id, const char *email_id) {
    json_t *obj = json_object();
    json_t *updated = json_array();
    char *text;

    if (obj == NULL || updated == NULL) {
        json_decref(obj);
        json_decref(updated);
        return;
    }
    json_object_set_new(obj, "accountId", json_string(account_id != NULL ? account_id : ""));
    json_object_set_new(obj, "created", json_array());
    if (email_id != NULL) {
        json_array_append_new(updated, json_string(email_id));
    }
    json_object_set_new(obj, "updated", updated);
    json_object_set_new(obj, "destroyed", json_array());
    text = json_dumps(obj, JSON_COMPACT);
    json_decref(obj);
    if (text != NULL) {
        pav_event_post("mail.messages_changed", text);
        free(text);
    }
}

void pav_opqueue_on_result(void *raw) {
    OpResult *result = raw;
    ResultJob job;
    const json_t *body;
    const char *type;
    int attempts;
    char account_id[64];
    char jmap_id[128];

    memset(&job, 0, sizeof(job));
    account_id[0] = '\0';
    jmap_id[0] = '\0';
    if (result == NULL) {
        flush_done();
        return;
    }
    job.op_id = result->op_id;
    if (pav_db_call(load_op_job, &job) != 0) {
        pav_opqueue_result_free(result);
        flush_done();
        pav_opqueue_kick();
        return;
    }
    split_ra(job.ra_id, account_id, sizeof(account_id), jmap_id, sizeof(jmap_id));
    if (result->status == 0 || result->status >= 500 || result->status == 429) {
        attempts = job.attempts + 1;
        mark_status(job.op_id, attempts >= RETRY_MAX ? "failed" : "pending", "network", attempts,
                    now_ms() + retry_delay_ms(attempts));
        if (attempts >= RETRY_MAX && g_activity > 0) {
            pav_activity_end(g_activity, PAV_ACT_FAILED, "network");
            g_activity = 0;
        }
        json_decref(job.payload);
        pav_opqueue_result_free(result);
        flush_done();
        pav_opqueue_kick();
        return;
    }
    if (result->status == 401) {
        mark_status(job.op_id, "pending", "auth", job.attempts, now_ms() + retry_delay_ms(job.attempts + 1));
        json_decref(job.payload);
        pav_opqueue_result_free(result);
        flush_done();
        return;
    }
    if (result->status != 200 || !result->parsed || result->method_responses == NULL) {
        mark_status(job.op_id, "failed", result->error[0] != '\0' ? result->error : "bad response", job.attempts + 1, 0);
        post_conflict(job.op_id, job.kind, result->error[0] != '\0' ? result->error : "bad response");
        if (g_activity > 0) {
            pav_activity_end(g_activity, PAV_ACT_FAILED, "bad response");
            g_activity = 0;
        }
        json_decref(job.payload);
        pav_opqueue_result_free(result);
        flush_done();
        pav_opqueue_kick();
        return;
    }
    body = method_body(result->method_responses, strcmp(job.kind, "mailbox.set") == 0
                                                     ? "Mailbox/set"
                                                     : (strcmp(job.kind, "addressbook.set") == 0
                                                            ? "AddressBook/set"
                                                            : (strcmp(job.kind, "contact.set") == 0 ? "ContactCard/set"
                                                                                                   : "Email/set")));
    if (body == NULL) {
        size_t i;

        for (i = 0; i < json_array_size(result->method_responses); i++) {
            const json_t *call = json_array_get(result->method_responses, i);
            const char *got = json_string_value(json_array_get(call, 0));

            if (got != NULL && strcmp(got, "error") != 0) {
                body = json_array_get(call, 1);
                break;
            }
        }
    }
    type = body != NULL ? json_string_value(json_object_get(body, "type")) : NULL;
    if (type == NULL && body != NULL) {
        type = json_string_value(json_object_get(json_object_get(body, "error"), "type"));
    }
    if (type != NULL && strcmp(type, "stateMismatch") == 0) {
        mark_status(job.op_id, "pending", "stateMismatch", job.attempts, 0);
        pthread_mutex_lock(&g_mu);
        copy_fit(g_mismatch_account, sizeof(g_mismatch_account), account_id);
        g_kick_again = 0;
        pthread_mutex_unlock(&g_mu);
        pav_sync_now(account_id);
        json_decref(job.payload);
        pav_opqueue_result_free(result);
        flush_done();
        return;
    }
    if (body == NULL) {
        mark_status(job.op_id, "failed", "missing method response", job.attempts + 1, 0);
        post_conflict(job.op_id, job.kind, "missing method response");
        json_decref(job.payload);
        pav_opqueue_result_free(result);
        flush_done();
        pav_opqueue_kick();
        return;
    }
    job.response = json_incref((json_t *)body);
    job.meaningful = 1;
    if (pav_db_call(apply_result_job, &job) != 0) {
        mark_status(job.op_id, "failed", job.err[0] != '\0' ? job.err : "cannot store result", job.attempts + 1, 0);
        post_conflict(job.op_id, job.kind, job.err);
        if (g_activity > 0) {
            pav_activity_end(g_activity, PAV_ACT_FAILED, "server rejected");
            g_activity = 0;
        }
    } else {
        if (!job.meaningful) {
            /* notFound drops quietly */
        }
        if (strcmp(job.kind, "addressbook.set") == 0 || strcmp(job.kind, "contact.set") == 0) {
            json_t *obj = json_object();
            char *text;

            if (obj != NULL) {
                json_object_set_new(obj, "accountId", json_string(account_id));
                text = json_dumps(obj, JSON_COMPACT);
                json_decref(obj);
                if (text != NULL) {
                    pav_event_post("contacts.changed", text);
                    free(text);
                }
            }
        } else {
            post_messages_changed(account_id, json_string_value(json_object_get(job.payload, "id")));
        }
        if (strcmp(job.kind, "mailbox.set") == 0) {
            json_t *obj = json_object();
            char *text;

            if (obj != NULL) {
                json_object_set_new(obj, "accountId", json_string(account_id));
                text = json_dumps(obj, JSON_COMPACT);
                json_decref(obj);
                if (text != NULL) {
                    pav_event_post("mail.mailboxes_changed", text);
                    free(text);
                }
            }
        }
        if (g_activity > 0) {
            pav_activity_end(g_activity, PAV_ACT_DONE, NULL);
            g_activity = 0;
        }
    }
    json_decref(job.payload);
    json_decref(job.response);
    pav_opqueue_result_free(result);
    flush_done();
    pav_opqueue_kick();
}

static int reset_sending_job(void *ctx, sqlite3 *db) {
    (void)ctx;
    return pav_db_exec(db, 0, "UPDATE op_queue SET status = 'pending' WHERE status = 'sending'");
}

int pav_opqueue_deadline(struct timespec *out) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    int64_t when = 0;

    if (!g_alive || out == NULL) {
        return 0;
    }
    /* The core idle loop holds g_core_mu here. A writer round-trip would
       stall every command, including log.client's 50-per-second window. */
    if (pav_db_read_begin(&read) != 0) {
        return 0;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "op.next_hold",
                       "SELECT MIN(not_before) FROM op_queue WHERE (status = 'held' OR status = 'pending') "
                       "AND not_before IS NOT NULL AND not_before > 0",
                       &stmt) == 0 &&
        pav_db_step(stmt) == SQLITE_ROW && sqlite3_column_type(stmt, 0) != SQLITE_NULL) {
        when = sqlite3_column_int64(stmt, 0);
    }
    pav_db_read_end(read);
    if (when <= 0) {
        return 0;
    }
    out->tv_sec = (time_t)(when / 1000);
    out->tv_nsec = (long)((when % 1000) * 1000000L);
    return 1;
}

void pav_opqueue_on_wake(void) {
    pav_opqueue_kick();
}

void pav_opqueue_set_hold_ms(int ms) {
    g_hold_ms = ms < 1 ? HOLD_MS_DEFAULT : ms;
}

static int apply_contact(sqlite3 *db, const char *ra_id, json_t *payload, json_t **undo_out);
static int build_contact(const char *jmap_account_id, const char *if_in_state, json_t *payload, json_t **method_calls);
static int result_contact_set(sqlite3 *db, const char *ra_id, json_t *payload, const json_t *response, int *meaningful);
static int undo_contact(sqlite3 *db, const char *ra_id, json_t *undo);

static int register_mail_kinds(void) {
    if (pav_op_register("email.flags", apply_flags, build_flags, result_email_set) != 0 ||
        pav_op_register("email.move", apply_move, build_move, result_email_set) != 0 ||
        pav_op_register("email.destroy", apply_destroy, build_destroy, result_email_set) != 0 ||
        pav_op_register("mailbox.set", apply_mailbox, build_mailbox, result_mailbox_set) != 0 ||
        pav_op_register("addressbook.set", apply_addressbook, build_addressbook, result_addressbook_set) != 0 ||
        pav_op_register("contact.set", apply_contact, build_contact, result_contact_set) != 0) {
        return -1;
    }
    return pav_draft_boot();
}

int pav_opqueue_boot(void) {
    pthread_mutex_lock(&g_mu);
    g_alive = 1;
    g_flushing = 0;
    g_kick_again = 0;
    g_mismatch_account[0] = '\0';
    pthread_mutex_unlock(&g_mu);
    if (register_mail_kinds() != 0) {
        return -1;
    }
    (void)pav_db_call(reset_sending_job, NULL);
    pav_opqueue_kick();
    return 0;
}

void pav_opqueue_shutdown(void) {
    pthread_mutex_lock(&g_mu);
    g_alive = 0;
    pthread_mutex_unlock(&g_mu);
    if (g_activity > 0) {
        pav_activity_end(g_activity, PAV_ACT_CANCELLED, NULL);
        g_activity = 0;
    }
}

/* ---- commands ---- */

static int profile_ready(PavError *err) {
    PavConfigLoad *load = pav_core_load();

    if (load == NULL || load->profile == NULL || strcmp(load->state, "ready") != 0) {
        pav_error_set(err, "not_ready", "profile is not ready", 0);
        return -1;
    }
    return 0;
}

static int parse_msg_id(const char *raw, const char *ra_fallback, char *ra_id, size_t ra_n, char *email_id,
                        size_t email_n) {
    const char *rest;
    const char *colon;

    if (raw == NULL || raw[0] == '\0') {
        return -1;
    }
    if (strncmp(raw, "msg:", 4) == 0) {
        rest = raw + 4;
        colon = strrchr(rest, ':');
        if (colon == NULL || colon == rest || colon[1] == '\0') {
            return -1;
        }
        if ((size_t)(colon - rest) >= ra_n || strlen(colon + 1) >= email_n) {
            return -1;
        }
        memcpy(ra_id, rest, (size_t)(colon - rest));
        ra_id[colon - rest] = '\0';
        copy_fit(email_id, email_n, colon + 1);
        return 0;
    }
    if (ra_fallback == NULL || ra_fallback[0] == '\0' || strlen(raw) >= email_n) {
        return -1;
    }
    copy_fit(ra_id, ra_n, ra_fallback);
    copy_fit(email_id, email_n, raw);
    return 0;
}

static int parse_mbx_id(const char *raw, char *ra_id, size_t ra_n, char *mailbox_id, size_t mailbox_n) {
    const char *rest;
    const char *colon;

    if (raw == NULL || strncmp(raw, "mbx:", 4) != 0) {
        return -1;
    }
    rest = raw + 4;
    colon = strrchr(rest, ':');
    if (colon == NULL || colon == rest || colon[1] == '\0') {
        return -1;
    }
    if ((size_t)(colon - rest) >= ra_n || strlen(colon + 1) >= mailbox_n) {
        return -1;
    }
    memcpy(ra_id, rest, (size_t)(colon - rest));
    ra_id[colon - rest] = '\0';
    copy_fit(mailbox_id, mailbox_n, colon + 1);
    return 0;
}

static int collect_ids(json_t *args, json_t **ids_out, const char **ra_out, PavError *err) {
    json_t *ids = json_object_get(args, "ids");
    const char *ra = json_string_value(json_object_get(args, "raId"));

    if (!json_is_array(ids) || json_array_size(ids) == 0) {
        pav_error_set(err, "bad_args", "ids must be a non-empty array", 0);
        return -1;
    }
    *ids_out = ids;
    *ra_out = ra;
    return 0;
}

static int enqueue_each(json_t *ids, const char *ra_fallback, const char *kind, json_t *base, int hold, json_t **data,
                        PavError *err) {
    json_t *op_ids = json_array();
    size_t i;
    int64_t last = 0;

    if (op_ids == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    for (i = 0; i < json_array_size(ids); i++) {
        const char *raw = json_string_value(json_array_get(ids, i));
        char ra_id[RA_MAX];
        char email_id[ID_MAX];
        json_t *payload = json_deep_copy(base);
        int64_t op_id = 0;

        if (payload == NULL || parse_msg_id(raw, ra_fallback, ra_id, sizeof(ra_id), email_id, sizeof(email_id)) != 0) {
            json_decref(payload);
            json_decref(op_ids);
            pav_error_set(err, "bad_args", "each id is a stored email id with raId, or msg:<raId>:<id>", 0);
            return -1;
        }
        json_object_set_new(payload, "id", json_string(email_id));
        if (pav_op_enqueue(ra_id, kind, payload, hold, &op_id) != 0) {
            json_decref(payload);
            json_decref(op_ids);
            pav_error_set(err, "not_found", "message not found", 0);
            return -1;
        }
        json_decref(payload);
        json_array_append_new(op_ids, json_integer(op_id));
        last = op_id;
        {
            char account_id[64];
            char jmap_id[128];

            if (split_ra(ra_id, account_id, sizeof(account_id), jmap_id, sizeof(jmap_id)) == 0) {
                post_messages_changed(account_id, email_id);
            }
        }
    }
    *data = json_object();
    if (*data == NULL || json_object_set_new(*data, "opIds", op_ids) != 0 ||
        json_object_set_new(*data, "opId", json_integer(last)) != 0) {
        json_decref(op_ids);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    return 0;
}

int pav_cmd_message_set_flags(json_t *args, json_t **data, PavError *err) {
    json_t *ids;
    const char *ra;
    json_t *base;
    json_t *keywords;
    int any = 0;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (profile_ready(err) != 0 || collect_ids(args, &ids, &ra, err) != 0) {
        return -1;
    }
    base = json_object();
    if (base == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    if (json_is_boolean(json_object_get(args, "seen"))) {
        json_object_set(base, "seen", json_object_get(args, "seen"));
        any = 1;
    }
    if (json_is_boolean(json_object_get(args, "flagged"))) {
        json_object_set(base, "flagged", json_object_get(args, "flagged"));
        any = 1;
    }
    if (json_is_boolean(json_object_get(args, "answered"))) {
        json_object_set(base, "answered", json_object_get(args, "answered"));
        any = 1;
    }
    if (json_is_boolean(json_object_get(args, "forwarded"))) {
        json_object_set(base, "forwarded", json_object_get(args, "forwarded"));
        any = 1;
    }
    keywords = json_object_get(args, "keywords");
    if (json_is_object(keywords)) {
        if (json_is_array(json_object_get(keywords, "add"))) {
            json_object_set(base, "add", json_object_get(keywords, "add"));
        }
        if (json_is_array(json_object_get(keywords, "remove"))) {
            json_object_set(base, "remove", json_object_get(keywords, "remove"));
        }
        any = 1;
    }
    if (!any) {
        json_decref(base);
        pav_error_set(err, "bad_args", "no flag change", 0);
        return -1;
    }
    if (enqueue_each(ids, ra, "email.flags", base, 0, data, err) != 0) {
        json_decref(base);
        return -1;
    }
    json_decref(base);
    return 0;
}

static int role_mailbox(const char *ra_id, const char *role, char *out, size_t out_n) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    int found = 0;

    out[0] = '\0';
    if (pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "op.role", "SELECT id FROM mailbox WHERE ra_id = ? AND role = ?",
                       &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, role) != 0) {
        pav_db_read_end(read);
        return -1;
    }
    if (pav_db_step(stmt) == SQLITE_ROW && sqlite3_column_text(stmt, 0) != NULL) {
        copy_fit(out, out_n, (const char *)sqlite3_column_text(stmt, 0));
        found = 1;
    }
    pav_db_read_end(read);
    return found;
}

static int mailbox_from_arg(json_t *args, const char *ra_fallback, char *ra_id, size_t ra_n, char *mailbox_id,
                            size_t mailbox_n, PavError *err) {
    const char *raw = json_string_value(json_object_get(args, "mailboxId"));

    if (raw == NULL) {
        pav_error_set(err, "bad_args", "mailboxId is required", 0);
        return -1;
    }
    if (parse_mbx_id(raw, ra_id, ra_n, mailbox_id, mailbox_n) == 0) {
        return 0;
    }
    if (ra_fallback == NULL || ra_fallback[0] == '\0') {
        pav_error_set(err, "bad_args", "mailboxId needs raId or an mbx: id", 0);
        return -1;
    }
    copy_fit(ra_id, ra_n, ra_fallback);
    copy_fit(mailbox_id, mailbox_n, raw);
    return 0;
}

int pav_cmd_message_move(json_t *args, json_t **data, PavError *err) {
    json_t *ids;
    const char *ra;
    json_t *base;
    char ra_id[RA_MAX];
    char mailbox_id[ID_MAX];

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (profile_ready(err) != 0 || collect_ids(args, &ids, &ra, err) != 0 ||
        mailbox_from_arg(args, ra, ra_id, sizeof(ra_id), mailbox_id, sizeof(mailbox_id), err) != 0) {
        return -1;
    }
    base = json_object();
    if (base == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    json_object_set_new(base, "mailboxId", json_string(mailbox_id));
    if (enqueue_each(ids, ra != NULL ? ra : ra_id, "email.move", base, 0, data, err) != 0) {
        json_decref(base);
        return -1;
    }
    json_decref(base);
    return 0;
}

int pav_cmd_message_archive(json_t *args, json_t **data, PavError *err) {
    json_t *ids;
    const char *ra;
    json_t *base;
    char ra_id[RA_MAX];
    char email_id[ID_MAX];
    char mailbox_id[ID_MAX];
    const char *first;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (profile_ready(err) != 0 || collect_ids(args, &ids, &ra, err) != 0) {
        return -1;
    }
    first = json_string_value(json_array_get(ids, 0));
    if (parse_msg_id(first, ra, ra_id, sizeof(ra_id), email_id, sizeof(email_id)) != 0) {
        pav_error_set(err, "bad_args", "each id is a stored email id with raId, or msg:<raId>:<id>", 0);
        return -1;
    }
    if (role_mailbox(ra_id, "archive", mailbox_id, sizeof(mailbox_id)) <= 0) {
        pav_error_set(err, "not_found", "archive mailbox missing", 0);
        return -1;
    }
    base = json_object();
    if (base == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    json_object_set_new(base, "mailboxId", json_string(mailbox_id));
    if (enqueue_each(ids, ra != NULL ? ra : ra_id, "email.move", base, 0, data, err) != 0) {
        json_decref(base);
        return -1;
    }
    json_decref(base);
    return 0;
}

int pav_cmd_message_delete(json_t *args, json_t **data, PavError *err) {
    json_t *ids;
    const char *ra;
    json_t *base;
    char ra_id[RA_MAX];
    char email_id[ID_MAX];
    char mailbox_id[ID_MAX];
    const char *first;
    int permanent = json_is_true(json_object_get(args, "permanent"));

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (profile_ready(err) != 0 || collect_ids(args, &ids, &ra, err) != 0) {
        return -1;
    }
    if (json_object_get(args, "permanent") != NULL && !json_is_boolean(json_object_get(args, "permanent"))) {
        pav_error_set(err, "bad_args", "permanent must be a boolean", 0);
        return -1;
    }
    if (permanent) {
        base = json_object();
        if (base == NULL || enqueue_each(ids, ra, "email.destroy", base, 0, data, err) != 0) {
            json_decref(base);
            return -1;
        }
        json_decref(base);
        return 0;
    }
    first = json_string_value(json_array_get(ids, 0));
    if (parse_msg_id(first, ra, ra_id, sizeof(ra_id), email_id, sizeof(email_id)) != 0) {
        pav_error_set(err, "bad_args", "each id is a stored email id with raId, or msg:<raId>:<id>", 0);
        return -1;
    }
    if (role_mailbox(ra_id, "trash", mailbox_id, sizeof(mailbox_id)) <= 0) {
        pav_error_set(err, "not_found", "trash mailbox missing", 0);
        return -1;
    }
    base = json_object();
    if (base == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    json_object_set_new(base, "mailboxId", json_string(mailbox_id));
    if (enqueue_each(ids, ra != NULL ? ra : ra_id, "email.move", base, 0, data, err) != 0) {
        json_decref(base);
        return -1;
    }
    json_decref(base);
    return 0;
}

static int first_ra_for_account(const char *account_id, char *ra_id, size_t ra_n) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    int found = 0;

    ra_id[0] = '\0';
    if (account_id == NULL || account_id[0] == '\0' || pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "op.first_ra",
                       "SELECT id FROM remote_account WHERE account_id = ? ORDER BY id LIMIT 1", &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, account_id) != 0) {
        pav_db_read_end(read);
        return -1;
    }
    if (pav_db_step(stmt) == SQLITE_ROW && sqlite3_column_text(stmt, 0) != NULL) {
        copy_fit(ra_id, ra_n, (const char *)sqlite3_column_text(stmt, 0));
        found = 1;
    }
    pav_db_read_end(read);
    return found;
}

static int mailbox_cmd(json_t *args, json_t **data, PavError *err, const char *action) {
    const char *node = json_string_value(json_object_get(args, "id"));
    char ra_id[RA_MAX];
    char mailbox_id[ID_MAX];
    json_t *payload;
    int64_t op_id = 0;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (profile_ready(err) != 0) {
        return -1;
    }
    payload = json_object();
    if (payload == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    json_object_set_new(payload, "action", json_string(action));
    if (strcmp(action, "create") == 0) {
        const char *account = json_string_value(json_object_get(args, "accountId"));
        const char *ra = json_string_value(json_object_get(args, "raId"));
        const char *name = json_string_value(json_object_get(args, "name"));
        char create_id[64];

        if (name == NULL || name[0] == '\0' || (ra == NULL && account == NULL)) {
            json_decref(payload);
            pav_error_set(err, "bad_args", "create needs name and raId or accountId", 0);
            return -1;
        }
        if (ra != NULL) {
            copy_fit(ra_id, sizeof(ra_id), ra);
        } else if (first_ra_for_account(account, ra_id, sizeof(ra_id)) <= 0) {
            json_decref(payload);
            pav_error_set(err, "not_found", "remote account missing", 0);
            return -1;
        }
        snprintf(create_id, sizeof(create_id), "c%lld", (long long)now_ms());
        json_object_set_new(payload, "createId", json_string(create_id));
        json_object_set_new(payload, "name", json_string(name));
        if (json_object_get(args, "parentId") != NULL) {
            const char *parent = json_string_value(json_object_get(args, "parentId"));
            char pra[RA_MAX];
            char pid[ID_MAX];

            if (parent != NULL && parse_mbx_id(parent, pra, sizeof(pra), pid, sizeof(pid)) == 0) {
                json_object_set_new(payload, "parentId", json_string(pid));
            } else if (parent != NULL) {
                json_object_set_new(payload, "parentId", json_string(parent));
            }
        }
        if (json_is_string(json_object_get(args, "role"))) {
            json_object_set(payload, "role", json_object_get(args, "role"));
        }
    } else {
        if (parse_mbx_id(node, ra_id, sizeof(ra_id), mailbox_id, sizeof(mailbox_id)) != 0) {
            json_decref(payload);
            pav_error_set(err, "bad_args", "id must be mbx:<raId>:<mailboxId>", 0);
            return -1;
        }
        json_object_set_new(payload, "id", json_string(mailbox_id));
        if (strcmp(action, "rename") == 0) {
            const char *name = json_string_value(json_object_get(args, "name"));

            if (name == NULL || name[0] == '\0') {
                json_decref(payload);
                pav_error_set(err, "bad_args", "name is required", 0);
                return -1;
            }
            json_object_set_new(payload, "name", json_string(name));
        } else if (strcmp(action, "move") == 0) {
            const char *parent = json_string_value(json_object_get(args, "parentId"));
            char pra[RA_MAX];
            char pid[ID_MAX];

            if (parent == NULL) {
                json_object_set_new(payload, "parentId", json_null());
            } else if (parse_mbx_id(parent, pra, sizeof(pra), pid, sizeof(pid)) == 0) {
                json_object_set_new(payload, "parentId", json_string(pid));
            } else {
                json_object_set_new(payload, "parentId", json_string(parent));
            }
        } else if (strcmp(action, "subscribe") == 0) {
            if (!json_is_boolean(json_object_get(args, "subscribed"))) {
                json_decref(payload);
                pav_error_set(err, "bad_args", "subscribed must be a boolean", 0);
                return -1;
            }
            json_object_set(payload, "subscribed", json_object_get(args, "subscribed"));
        }
    }
    if (pav_op_enqueue(ra_id, "mailbox.set", payload, 0, &op_id) != 0) {
        json_decref(payload);
        pav_error_set(err, "not_found", "mailbox not found", 0);
        return -1;
    }
    json_decref(payload);
    *data = json_object();
    if (*data == NULL || json_object_set_new(*data, "opId", json_integer(op_id)) != 0) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    return 0;
}

static int split_book_id(const char *id, char *ra, size_t ra_n, char *book, size_t book_n) {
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

static int addressbook_cmd(json_t *args, json_t **data, PavError *err, const char *action) {
    const char *node = json_string_value(json_object_get(args, "id"));
    char ra_id[RA_MAX];
    char book_id[ID_MAX];
    json_t *payload;
    int64_t op_id = 0;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (profile_ready(err) != 0) {
        return -1;
    }
    payload = json_object();
    if (payload == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    json_object_set_new(payload, "action", json_string(action));
    if (strcmp(action, "create") == 0) {
        const char *account = json_string_value(json_object_get(args, "accountId"));
        const char *ra = json_string_value(json_object_get(args, "raId"));
        const char *name = json_string_value(json_object_get(args, "name"));
        char create_id[64];

        if (name == NULL || name[0] == '\0' || (ra == NULL && account == NULL)) {
            json_decref(payload);
            pav_error_set(err, "bad_args", "create needs name and raId or accountId", 0);
            return -1;
        }
        if (ra != NULL) {
            copy_fit(ra_id, sizeof(ra_id), ra);
        } else if (first_ra_for_account(account, ra_id, sizeof(ra_id)) <= 0) {
            json_decref(payload);
            pav_error_set(err, "not_found", "remote account missing", 0);
            return -1;
        }
        snprintf(create_id, sizeof(create_id), "c%lld", (long long)now_ms());
        json_object_set_new(payload, "createId", json_string(create_id));
        json_object_set_new(payload, "name", json_string(name));
    } else {
        if (split_book_id(node, ra_id, sizeof(ra_id), book_id, sizeof(book_id)) != 0) {
            json_decref(payload);
            pav_error_set(err, "bad_args", "id must be <raId>/<bookId>", 0);
            return -1;
        }
        json_object_set_new(payload, "id", json_string(book_id));
        if (strcmp(action, "rename") == 0) {
            const char *name = json_string_value(json_object_get(args, "name"));

            if (name == NULL || name[0] == '\0') {
                json_decref(payload);
                pav_error_set(err, "bad_args", "name is required", 0);
                return -1;
            }
            json_object_set_new(payload, "name", json_string(name));
        }
    }
    if (pav_op_enqueue(ra_id, "addressbook.set", payload, 0, &op_id) != 0) {
        json_decref(payload);
        pav_error_set(err, "not_found", "address book not found", 0);
        return -1;
    }
    json_decref(payload);
    *data = json_object();
    if (*data == NULL || json_object_set_new(*data, "opId", json_integer(op_id)) != 0) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    return 0;
}

int pav_cmd_addressbook_create(json_t *args, json_t **data, PavError *err) {
    return addressbook_cmd(args, data, err, "create");
}
int pav_cmd_addressbook_rename(json_t *args, json_t **data, PavError *err) {
    return addressbook_cmd(args, data, err, "rename");
}
int pav_cmd_addressbook_delete(json_t *args, json_t **data, PavError *err) {
    return addressbook_cmd(args, data, err, "delete");
}

static int contact_book_ok(const char *book_id, char *ra_id, size_t ra_n, char *book, size_t book_n) {
    return split_book_id(book_id, ra_id, ra_n, book, book_n);
}

typedef struct ContactUpWait {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int done;
    int status;
    char *body;
} ContactUpWait;

static void contact_up_done(PavReq *req, void *user) {
    ContactUpWait *wait = user;

    pthread_mutex_lock(&wait->mu);
    wait->status = req->status_code;
    wait->body = req->body_out;
    req->body_out = NULL;
    wait->done = 1;
    pthread_cond_signal(&wait->cv);
    pthread_mutex_unlock(&wait->mu);
}

static int contact_expand_account(const char *templ, const char *account, char *out, size_t n) {
    const char *hit;
    size_t pre;

    if (templ == NULL || out == NULL) {
        return -1;
    }
    hit = strstr(templ, "{accountId}");
    if (hit == NULL) {
        snprintf(out, n, "%s", templ);
        return 0;
    }
    pre = (size_t)(hit - templ);
    if (pre + strlen(account) + strlen(hit + 11) + 1 > n) {
        return -1;
    }
    memcpy(out, templ, pre);
    memcpy(out + pre, account, strlen(account));
    memcpy(out + pre + strlen(account), hit + 11, strlen(hit + 11) + 1);
    return 0;
}

static int upload_contact_photo(const char *ra_id, const char *local_blob, char *server_blob, size_t server_n) {
    PavConfigLoad *load = pav_core_load();
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    PavJmapSession sess;
    ContactUpWait wait;
    PavReq req;
    json_t *accounts;
    json_t *root;
    json_error_t jerr;
    char account_id[64];
    char jmap_id[128];
    char upload[2048];
    char retargeted[2048];
    char path[4096];
    char keyring[192];
    char username[256];
    char auth[32];
    char ca[1024];
    char api_url[2048];
    char *session_json = NULL;
    const char *blob;
    size_t i;
    int rc = -1;

    if (split_ra(ra_id, account_id, sizeof(account_id), jmap_id, sizeof(jmap_id)) != 0 || load == NULL ||
        load->profile == NULL || pav_blob_path(ra_id, local_blob, path, sizeof(path)) != 0) {
        return -1;
    }
    username[0] = '\0';
    snprintf(auth, sizeof(auth), "basic");
    ca[0] = '\0';
    api_url[0] = '\0';
    snprintf(keyring, sizeof(keyring), "%s/%s", load->profile->id, account_id);
    accounts = json_object_get((json_t *)load->profile->doc, "accounts");
    if (json_is_array(accounts)) {
        for (i = 0; i < json_array_size(accounts); i++) {
            json_t *acct = json_array_get(accounts, i);
            const char *id = json_string_value(json_object_get(acct, "id"));
            const char *a;
            const char *ca_path;
            const char *saved;

            if (id == NULL || strcmp(id, account_id) != 0) {
                continue;
            }
            copy_fit(username, sizeof(username), json_string_value(json_object_get(acct, "username")));
            a = json_string_value(json_object_get(acct, "auth"));
            if (a != NULL && a[0] != '\0') {
                copy_fit(auth, sizeof(auth), a);
            }
            ca_path = pav_account_ca_path(acct);
            if (ca_path != NULL) {
                copy_fit(ca, sizeof(ca), ca_path);
            }
            saved = json_string_value(json_object_get(acct, "apiUrl"));
            copy_fit(api_url, sizeof(api_url), saved);
            break;
        }
    }
    if (pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "op.photo_session",
                       "SELECT session_json FROM account_state WHERE account_id = ?", &stmt) == 0 &&
        pav_db_bind_text(stmt, 1, account_id) == 0 && pav_db_step(stmt) == SQLITE_ROW &&
        sqlite3_column_text(stmt, 0) != NULL) {
        session_json = strdup((const char *)sqlite3_column_text(stmt, 0));
    }
    pav_db_read_end(read);
    memset(&sess, 0, sizeof(sess));
    if (session_json == NULL || pav_jmap_parse_session(session_json, strlen(session_json), &sess, NULL, 0) != 0) {
        free(session_json);
        pav_jmap_session_free(&sess);
        return -1;
    }
    free(session_json);
    if (api_url[0] == '\0') {
        copy_fit(api_url, sizeof(api_url), sess.api_url);
    }
    if (contact_expand_account(sess.upload_url, jmap_id, upload, sizeof(upload)) != 0) {
        pav_jmap_session_free(&sess);
        return -1;
    }
    if (api_url[0] != '\0' && pav_jmap_retarget_url(upload, api_url, retargeted, sizeof(retargeted)) == 0) {
        copy_fit(upload, sizeof(upload), retargeted);
    }
    pav_jmap_session_free(&sess);
    memset(&req, 0, sizeof(req));
    memset(&wait, 0, sizeof(wait));
    pthread_mutex_init(&wait.mu, NULL);
    pthread_cond_init(&wait.cv, NULL);
    req.method = "POST";
    req.url = upload;
    req.account_id = account_id;
    req.keyring_user = keyring;
    req.username = username;
    req.auth_method = auth;
    req.ca_file = ca[0] != '\0' ? ca : NULL;
    req.upload_path = path;
    req.headers = json_pack("{s:s}", "Content-Type", "image/png");
    req.on_done = contact_up_done;
    req.user = &wait;
    req.retry_count = PAV_NET_RETRY_MAX - 1;
    if (req.headers == NULL || pav_net_request(&req) != 0) {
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
    if (wait.status < 200 || wait.status >= 300 || wait.body == NULL) {
        pav_net_free(wait.body);
        return -1;
    }
    root = json_loads(wait.body, 0, &jerr);
    pav_net_free(wait.body);
    blob = json_string_value(json_object_get(root, "blobId"));
    if (blob != NULL && strlen(blob) + 1 <= server_n) {
        memcpy(server_blob, blob, strlen(blob) + 1);
        rc = 0;
    }
    json_decref(root);
    return rc;
}

int pav_cmd_contact_save(json_t *args, json_t **data, PavError *err) {
    const char *key;
    json_t *value;
    const char *id = NULL;
    const char *book_id = NULL;
    const char *photo_png = NULL;
    json_t *card = NULL;
    char ra_id[RA_MAX];
    char server[ID_MAX];
    char book[ID_MAX];
    json_t *payload;
    json_t *copy;
    int64_t op_id = 0;
    int create = 0;
    char composite[384];
    int wrote;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (profile_ready(err) != 0) {
        return -1;
    }
    if (!json_is_object(args)) {
        pav_error_set(err, "bad_args", "arguments must be an object", 0);
        return -1;
    }
    json_object_foreach(args, key, value) {
        if (strcmp(key, "id") == 0) {
            if (!json_is_string(value) || json_string_value(value)[0] == '\0') {
                pav_error_set(err, "bad_args", "id must be a non-empty string", 0);
                return -1;
            }
            id = json_string_value(value);
        } else if (strcmp(key, "bookId") == 0) {
            if (!json_is_string(value) || json_string_value(value)[0] == '\0') {
                pav_error_set(err, "bad_args", "bookId must be a non-empty string", 0);
                return -1;
            }
            book_id = json_string_value(value);
        } else if (strcmp(key, "card") == 0) {
            if (!json_is_object(value)) {
                pav_error_set(err, "bad_args", "card must be an object", 0);
                return -1;
            }
            card = value;
        } else if (strcmp(key, "photoPng") == 0) {
            if (!json_is_string(value) || json_string_value(value)[0] == '\0') {
                pav_error_set(err, "bad_args", "photoPng must be a non-empty string", 0);
                return -1;
            }
            photo_png = json_string_value(value);
        } else {
            char buf[128];

            snprintf(buf, sizeof(buf), "unknown argument %s", key);
            pav_error_set(err, "bad_args", buf, 0);
            return -1;
        }
    }
    if (card == NULL) {
        pav_error_set(err, "bad_args", "card is required", 0);
        return -1;
    }
    copy = json_deep_copy(card);
    if (copy == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    if (id == NULL) {
        json_t *books;

        if (book_id == NULL || contact_book_ok(book_id, ra_id, sizeof(ra_id), book, sizeof(book)) != 0) {
            json_decref(copy);
            pav_error_set(err, "bad_args", "create needs bookId as <raId>/<bookId>", 0);
            return -1;
        }
        create = 1;
        snprintf(server, sizeof(server), "k%lld", (long long)now_ms());
        books = json_object();
        if (books == NULL || json_object_set_new(books, book, json_true()) != 0) {
            json_decref(books);
            json_decref(copy);
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
        json_object_set_new(copy, "addressBookIds", books);
        if (json_object_get(copy, "@type") == NULL) {
            json_object_set_new(copy, "@type", json_string("Card"));
        }
        if (json_object_get(copy, "version") == NULL) {
            json_object_set_new(copy, "version", json_string("1.0"));
        }
    } else if (split_book_id(id, ra_id, sizeof(ra_id), server, sizeof(server)) != 0) {
        json_decref(copy);
        pav_error_set(err, "bad_args", "id must be <raId>/<contactId>", 0);
        return -1;
    }
    if (photo_png != NULL) {
        unsigned char *raw = NULL;
        size_t n = 0;
        char blob[256];
        json_t *photos;
        json_t *one;

        raw = pav_b64_decode(photo_png, &n);
        if (raw == NULL || n == 0 || n > 2u * 1024u * 1024u) {
            free(raw);
            json_decref(copy);
            pav_error_set(err, "bad_args", "photoPng is not a PNG under 2 MB", 0);
            return -1;
        }
        snprintf(blob, sizeof(blob), "ph%lld", (long long)now_ms());
        if (pav_blob_write(ra_id, blob, raw, n) != 0) {
            free(raw);
            json_decref(copy);
            pav_error_set(err, "internal", "cannot store photo", 0);
            return -1;
        }
        {
            char server_blob[256];

            if (upload_contact_photo(ra_id, blob, server_blob, sizeof(server_blob)) == 0 &&
                pav_blob_write(ra_id, server_blob, raw, n) == 0) {
                snprintf(blob, sizeof(blob), "%s", server_blob);
            }
        }
        free(raw);
        photos = json_object();
        one = json_object();
        if (photos == NULL || one == NULL || json_object_set_new(one, "blobId", json_string(blob)) != 0 ||
            json_object_set_new(one, "mediaType", json_string("image/png")) != 0 ||
            json_object_set_new(photos, "p1", one) != 0) {
            json_decref(photos);
            json_decref(one);
            json_decref(copy);
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
        json_object_set_new(copy, "photos", photos);
    }
    payload = json_object();
    if (payload == NULL) {
        json_decref(copy);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    json_object_set_new(payload, "action", json_string("save"));
    json_object_set_new(payload, "create", create ? json_true() : json_false());
    json_object_set_new(payload, "id", json_string(server));
    json_object_set_new(payload, "card", copy);
    if (pav_op_enqueue(ra_id, "contact.set", payload, 0, &op_id) != 0) {
        json_decref(payload);
        pav_error_set(err, "not_found", "contact not found", 0);
        return -1;
    }
    json_decref(payload);
    wrote = snprintf(composite, sizeof(composite), "%s/%s", ra_id, server);
    *data = json_object();
    if (wrote < 0 || (size_t)wrote >= sizeof(composite) || *data == NULL ||
        json_object_set_new(*data, "id", json_string(composite)) != 0 ||
        json_object_set_new(*data, "opId", json_integer(op_id)) != 0) {
        json_decref(*data);
        *data = NULL;
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    {
        json_t *obj = json_object();
        char *text;

        if (obj != NULL) {
            json_object_set_new(obj, "accountId", json_string(""));
            text = json_dumps(obj, JSON_COMPACT);
            json_decref(obj);
            if (text != NULL) {
                pav_event_post("contacts.changed", text);
                free(text);
            }
        }
    }
    return 0;
}

int pav_cmd_contact_delete(json_t *args, json_t **data, PavError *err) {
    const char *id = json_string_value(json_object_get(args, "id"));
    char ra_id[RA_MAX];
    char server[ID_MAX];
    json_t *payload;
    int64_t op_id = 0;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (profile_ready(err) != 0) {
        return -1;
    }
    if (id == NULL || split_book_id(id, ra_id, sizeof(ra_id), server, sizeof(server)) != 0) {
        pav_error_set(err, "bad_args", "id must be <raId>/<contactId>", 0);
        return -1;
    }
    payload = json_object();
    if (payload == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    json_object_set_new(payload, "action", json_string("delete"));
    json_object_set_new(payload, "id", json_string(server));
    if (pav_op_enqueue(ra_id, "contact.set", payload, 0, &op_id) != 0) {
        json_decref(payload);
        pav_error_set(err, "not_found", "contact not found", 0);
        return -1;
    }
    json_decref(payload);
    *data = json_object();
    if (*data == NULL || json_object_set_new(*data, "opId", json_integer(op_id)) != 0) {
        json_decref(*data);
        *data = NULL;
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    {
        json_t *obj = json_object();
        char *text;

        if (obj != NULL) {
            json_object_set_new(obj, "accountId", json_string(""));
            text = json_dumps(obj, JSON_COMPACT);
            json_decref(obj);
            if (text != NULL) {
                pav_event_post("contacts.changed", text);
                free(text);
            }
        }
    }
    return 0;
}

static unsigned char *read_blob_file(const char *path, size_t *out_n) {
    FILE *fp;
    long n;
    unsigned char *buf;

    if (out_n != NULL) {
        *out_n = 0;
    }
    fp = fopen(path, "rb");
    if (fp == NULL) {
        return NULL;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return NULL;
    }
    n = ftell(fp);
    if (n <= 0 || fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return NULL;
    }
    buf = malloc((size_t)n);
    if (buf == NULL || fread(buf, 1, (size_t)n, fp) != (size_t)n) {
        free(buf);
        fclose(fp);
        return NULL;
    }
    fclose(fp);
    if (out_n != NULL) {
        *out_n = (size_t)n;
    }
    return buf;
}

static int copy_contact_photos(const char *from_ra, const char *to_ra, json_t *card) {
    json_t *photos;
    const char *key;
    json_t *item;

    photos = json_object_get(card, "photos");
    if (!json_is_object(photos) || from_ra == NULL || to_ra == NULL) {
        return 0;
    }
    json_object_foreach(photos, key, item) {
        const char *blob;
        char src[4096];
        char dest_blob[256];
        unsigned char *bytes;
        size_t n = 0;

        (void)key;
        if (!json_is_object(item)) {
            continue;
        }
        blob = json_string_value(json_object_get(item, "blobId"));
        if (blob == NULL || blob[0] == '\0' || pav_blob_path(from_ra, blob, src, sizeof(src)) != 0) {
            continue;
        }
        bytes = read_blob_file(src, &n);
        if (bytes == NULL || n == 0) {
            free(bytes);
            continue;
        }
        if (pav_blob_write(to_ra, blob, bytes, n) != 0) {
            free(bytes);
            return -1;
        }
        if (upload_contact_photo(to_ra, blob, dest_blob, sizeof(dest_blob)) == 0 && dest_blob[0] != '\0' &&
            pav_blob_write(to_ra, dest_blob, bytes, n) == 0) {
            json_object_set_new(item, "blobId", json_string(dest_blob));
        }
        free(bytes);
    }
    return 0;
}

typedef struct MoveMetaWrite {
    char ra_id[RA_MAX];
    char id[ID_MAX];
    char keywords[512];
    int allow;
} MoveMetaWrite;

static int move_meta_job(void *ctx, sqlite3 *db) {
    MoveMetaWrite *w = ctx;
    sqlite3_stmt *stmt = NULL;

    if (pav_contact_set_allow(db, w->ra_id, w->id, w->allow) < 0) {
        return -1;
    }
    if (pav_db_prepare(db, "op.card_keywords", "UPDATE contact SET keywords = ? WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, w->keywords) != 0 || pav_db_bind_text(stmt, 2, w->ra_id) != 0 ||
        pav_db_bind_text(stmt, 3, w->id) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
        return -1;
    }
    return 0;
}

static void post_contacts_changed(void) {
    json_t *obj = json_object();
    char *text;

    if (obj == NULL) {
        return;
    }
    json_object_set_new(obj, "accountId", json_string(""));
    text = json_dumps(obj, JSON_COMPACT);
    json_decref(obj);
    if (text != NULL) {
        pav_event_post("contacts.changed", text);
        free(text);
    }
}

int pav_cmd_contact_move(json_t *args, json_t **data, PavError *err) {
    const char *id = json_string_value(json_object_get(args, "id"));
    const char *book_id = json_string_value(json_object_get(args, "bookId"));
    char src_ra[RA_MAX];
    char src_id[ID_MAX];
    char dest_ra[RA_MAX];
    char dest_book[ID_MAX];
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    json_t *card = NULL;
    json_t *books;
    json_t *payload;
    json_t *op_ids;
    char *card_json = NULL;
    char keywords[512];
    int allow = 0;
    int only_here = 0;
    int64_t save_op = 0;
    int64_t delete_op = 0;
    char dest_id[ID_MAX];
    char composite[384];
    int wrote;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (profile_ready(err) != 0) {
        return -1;
    }
    if (id == NULL || book_id == NULL || split_book_id(id, src_ra, sizeof(src_ra), src_id, sizeof(src_id)) != 0 ||
        split_book_id(book_id, dest_ra, sizeof(dest_ra), dest_book, sizeof(dest_book)) != 0) {
        pav_error_set(err, "bad_args", "id and bookId must be <raId>/<id>", 0);
        return -1;
    }
    if (pav_db_read_begin(&read) != 0) {
        pav_error_set(err, "internal", "cannot read contact", 0);
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "op.card_move",
                       "SELECT card_json, allow_remote, keywords FROM contact WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, src_ra) != 0 || pav_db_bind_text(stmt, 2, src_id) != 0 ||
        pav_db_step(stmt) != SQLITE_ROW) {
        pav_db_read_end(read);
        pav_error_set(err, "not_found", "contact not found", 0);
        return -1;
    }
    card_json = strdup((const char *)sqlite3_column_text(stmt, 0) != NULL ? (const char *)sqlite3_column_text(stmt, 0)
                                                                         : "{}");
    allow = sqlite3_column_int(stmt, 1) ? 1 : 0;
    snprintf(keywords, sizeof(keywords), "%s",
             sqlite3_column_text(stmt, 2) != NULL ? (const char *)sqlite3_column_text(stmt, 2) : "{}");
    stmt = NULL;
    if (pav_db_prepare(pav_db_read_handle(read), "op.book_move",
                       "SELECT 1 FROM addressbook WHERE ra_id = ? AND id = ?", &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, dest_ra) != 0 || pav_db_bind_text(stmt, 2, dest_book) != 0 ||
        pav_db_step(stmt) != SQLITE_ROW) {
        pav_db_read_end(read);
        free(card_json);
        pav_error_set(err, "not_found", "address book not found", 0);
        return -1;
    }
    pav_db_read_end(read);
    card = card_json != NULL ? json_loads(card_json, 0, NULL) : NULL;
    free(card_json);
    if (!json_is_object(card)) {
        json_decref(card);
        pav_error_set(err, "internal", "cannot read contact", 0);
        return -1;
    }
    books = json_object_get(card, "addressBookIds");
    if (strcmp(src_ra, dest_ra) == 0 && json_is_object(books) && json_object_size(books) == 1 &&
        json_is_true(json_object_get(books, dest_book))) {
        only_here = 1;
    }
    if (only_here) {
        json_decref(card);
        *data = json_object();
        if (*data == NULL || json_object_set_new(*data, "id", json_string(id)) != 0) {
            json_decref(*data);
            *data = NULL;
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
        return 0;
    }
    books = json_object();
    if (books == NULL || json_object_set_new(books, dest_book, json_true()) != 0) {
        json_decref(books);
        json_decref(card);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    json_object_set_new(card, "addressBookIds", books);
    if (strcmp(src_ra, dest_ra) == 0) {
        snprintf(dest_id, sizeof(dest_id), "%s", src_id);
        payload = json_object();
        if (payload == NULL) {
            json_decref(card);
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
        json_object_set_new(payload, "action", json_string("save"));
        json_object_set_new(payload, "create", json_false());
        json_object_set_new(payload, "id", json_string(src_id));
        json_object_set_new(payload, "card", card);
        card = NULL;
        if (pav_op_enqueue(src_ra, "contact.set", payload, 0, &save_op) != 0) {
            json_decref(payload);
            pav_error_set(err, "not_found", "contact not found", 0);
            return -1;
        }
        json_decref(payload);
    } else {
        MoveMetaWrite meta;

        json_object_del(card, "uid");
        json_object_del(card, "id");
        if (copy_contact_photos(src_ra, dest_ra, card) != 0) {
            json_decref(card);
            pav_error_set(err, "internal", "cannot copy photo", 0);
            return -1;
        }
        snprintf(dest_id, sizeof(dest_id), "k%lld", (long long)now_ms());
        payload = json_object();
        if (payload == NULL) {
            json_decref(card);
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
        json_object_set_new(payload, "action", json_string("save"));
        json_object_set_new(payload, "create", json_true());
        json_object_set_new(payload, "id", json_string(dest_id));
        json_object_set_new(payload, "card", card);
        json_object_set_new(payload, "allowRemote", allow ? json_true() : json_false());
        card = NULL;
        if (pav_op_enqueue(dest_ra, "contact.set", payload, 0, &save_op) != 0) {
            json_decref(payload);
            pav_error_set(err, "not_found", "contact not found", 0);
            return -1;
        }
        json_decref(payload);
        memset(&meta, 0, sizeof(meta));
        snprintf(meta.ra_id, sizeof(meta.ra_id), "%s", dest_ra);
        snprintf(meta.id, sizeof(meta.id), "%s", dest_id);
        snprintf(meta.keywords, sizeof(meta.keywords), "%s", keywords);
        meta.allow = allow;
        if (pav_db_call(move_meta_job, &meta) != 0) {
            pav_error_set(err, "internal", "cannot copy contact flags", 0);
            return -1;
        }
        payload = json_object();
        if (payload == NULL) {
            pav_error_set(err, "internal", "out of memory", 0);
            return -1;
        }
        json_object_set_new(payload, "action", json_string("delete"));
        json_object_set_new(payload, "id", json_string(src_id));
        if (pav_op_enqueue(src_ra, "contact.set", payload, 0, &delete_op) != 0) {
            json_decref(payload);
            pav_error_set(err, "not_found", "contact not found", 0);
            return -1;
        }
        json_decref(payload);
    }
    json_decref(card);
    wrote = snprintf(composite, sizeof(composite), "%s/%s", strcmp(src_ra, dest_ra) == 0 ? src_ra : dest_ra, dest_id);
    *data = json_object();
    op_ids = json_array();
    if (wrote < 0 || (size_t)wrote >= sizeof(composite) || *data == NULL || op_ids == NULL ||
        json_object_set_new(*data, "id", json_string(composite)) != 0 ||
        json_object_set_new(*data, "opId", json_integer(save_op)) != 0 ||
        json_array_append_new(op_ids, json_integer(save_op)) != 0) {
        json_decref(*data);
        json_decref(op_ids);
        *data = NULL;
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    if (delete_op > 0 && json_array_append_new(op_ids, json_integer(delete_op)) != 0) {
        json_decref(*data);
        json_decref(op_ids);
        *data = NULL;
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    json_object_set_new(*data, "opIds", op_ids);
    post_contacts_changed();
    return 0;
}

int pav_cmd_mailbox_create(json_t *args, json_t **data, PavError *err) {
    return mailbox_cmd(args, data, err, "create");
}
int pav_cmd_mailbox_rename(json_t *args, json_t **data, PavError *err) {
    return mailbox_cmd(args, data, err, "rename");
}
int pav_cmd_mailbox_delete(json_t *args, json_t **data, PavError *err) {
    return mailbox_cmd(args, data, err, "delete");
}
int pav_cmd_mailbox_move(json_t *args, json_t **data, PavError *err) {
    return mailbox_cmd(args, data, err, "move");
}
int pav_cmd_mailbox_subscribe(json_t *args, json_t **data, PavError *err) {
    return mailbox_cmd(args, data, err, "subscribe");
}

int pav_cmd_undo_run(json_t *args, json_t **data, PavError *err) {
    UndoJob job;
    json_t *op = json_object_get(args, "opId");

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (profile_ready(err) != 0) {
        return -1;
    }
    if (!json_is_integer(op) || json_integer_value(op) <= 0) {
        pav_error_set(err, "bad_args", "opId must be a positive integer", 0);
        return -1;
    }
    memset(&job, 0, sizeof(job));
    job.op_id = json_integer_value(op);
    job.now_ms = now_ms();
    if (pav_db_call(undo_job, &job) != 0) {
        if (job.missing) {
            pav_error_set(err, "not_found", "op not found", 0);
        } else if (job.too_late) {
            pav_error_set(err, "conflict", "cannot undo", 0);
        } else {
            pav_error_set(err, "internal", "cannot undo", 0);
        }
        return -1;
    }
    pav_opqueue_kick();
    *data = json_object();
    if (*data == NULL || json_object_set_new(*data, "opId", json_integer(job.op_id)) != 0) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    return 0;
}
