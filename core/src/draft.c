/* O-1. Local drafts, server save to Drafts, and discard. */

#define _POSIX_C_SOURCE 200809L

#include "pav_draft.h"

#include "account.h"
#include "dispatch.h"
#include "pav_blob.h"
#include "pav_body.h"
#include "pav_compose.h"
#include "pav_config.h"
#include "pav_db.h"
#include "pav_icon.h"
#include "pav_jmap.h"
#include "pav_mime_build.h"
#include "pav_net.h"
#include "pav_opqueue.h"
#include "pav_platform.h"
#include "pav_sanitize.h"
#include "pav_signature.h"
#include "pav_text_stats.h"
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

static unsigned g_seq;

static int append_attachment(json_t *draft, const char *path, int inline_part);

static const char *compose_format(void) {
    PavConfigLoad *load = pav_core_load();
    json_t *prefs;
    json_t *mail;
    const char *format;

    if (load == NULL || load->profile == NULL) {
        return "html";
    }
    prefs = json_object_get((json_t *)load->profile->doc, "preferences");
    mail = json_is_object(prefs) ? json_object_get(prefs, "mail") : NULL;
    format = json_is_object(mail) ? json_string_value(json_object_get(mail, "composeFormat")) : NULL;
    if (format != NULL && strcmp(format, "plain") == 0) {
        return "plain";
    }
    return "html";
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

static json_t *load_json(const char *text) {
    json_error_t jerr;
    json_t *obj;

    if (text == NULL || text[0] == '\0') {
        return json_object();
    }
    obj = json_loads(text, 0, &jerr);
    return json_is_object(obj) ? obj : (json_decref(obj), json_object());
}

static json_t *load_json_array(const char *text) {
    json_error_t jerr;
    json_t *obj;

    if (text == NULL || text[0] == '\0') {
        return json_array();
    }
    obj = json_loads(text, 0, &jerr);
    return json_is_array(obj) ? obj : (json_decref(obj), json_array());
}

static char *dump_json(const json_t *obj) {
    return json_dumps(obj != NULL ? obj : json_object(), JSON_COMPACT);
}

static int split_ra(const char *ra_id, char *account_id, size_t account_n) {
    const char *slash;

    if (ra_id == NULL || account_id == NULL) {
        return -1;
    }
    slash = strchr(ra_id, '/');
    if (slash == NULL || slash == ra_id) {
        return -1;
    }
    if ((size_t)(slash - ra_id) >= account_n) {
        return -1;
    }
    memcpy(account_id, ra_id, (size_t)(slash - ra_id));
    account_id[slash - ra_id] = '\0';
    return 0;
}

static int parse_message_id(const char *wire, char *ra_id, size_t ra_n, char *email_id, size_t email_n) {
    const char *rest;
    const char *cut;

    if (wire == NULL || strncmp(wire, "msg:", 4) != 0) {
        return -1;
    }
    rest = wire + 4;
    cut = strrchr(rest, ':');
    if (cut == NULL || cut == rest || cut[1] == '\0') {
        return -1;
    }
    if ((size_t)(cut - rest) >= ra_n || strlen(cut + 1) >= email_n) {
        return -1;
    }
    memcpy(ra_id, rest, (size_t)(cut - rest));
    ra_id[cut - rest] = '\0';
    memcpy(email_id, cut + 1, strlen(cut + 1) + 1);
    return 0;
}

static json_t *addr_array(json_t *in);

static json_t *identity_reply_array(sqlite3 *db, const char *ra_id, const char *id) {
    sqlite3_stmt *stmt = NULL;
    json_t *parsed = NULL;
    json_t *out;
    json_error_t jerr;
    const char *text;

    out = json_array();
    if (out == NULL || db == NULL || ra_id == NULL || id == NULL || ra_id[0] == '\0' || id[0] == '\0') {
        return out;
    }
    if (sqlite3_prepare_v2(db, "SELECT IFNULL(reply_to, '') FROM identity WHERE ra_id = ? AND id = ?", -1, &stmt, NULL) !=
        SQLITE_OK) {
        return out;
    }
    sqlite3_bind_text(stmt, 1, ra_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) == SQLITE_ROW && sqlite3_column_text(stmt, 0) != NULL) {
        text = (const char *)sqlite3_column_text(stmt, 0);
        if (text[0] != '\0') {
            parsed = json_loads(text, 0, &jerr);
        }
    }
    sqlite3_finalize(stmt);
    if (json_is_array(parsed)) {
        json_t *copy = addr_array(parsed);

        json_decref(parsed);
        if (copy != NULL) {
            json_decref(out);
            return copy;
        }
        return out;
    }
    json_decref(parsed);
    return out;
}

static json_t *addr_array(json_t *in) {
    json_t *out = json_array();
    size_t i;

    if (out == NULL) {
        return NULL;
    }
    if (!json_is_array(in)) {
        return out;
    }
    for (i = 0; i < json_array_size(in); i++) {
        json_t *item = json_array_get(in, i);
        json_t *row = json_object();
        const char *email = NULL;
        const char *name = "";

        if (row == NULL) {
            json_decref(out);
            return NULL;
        }
        if (json_is_string(item)) {
            email = json_string_value(item);
        } else if (json_is_object(item)) {
            email = json_string_value(json_object_get(item, "email"));
            if (json_is_string(json_object_get(item, "name"))) {
                name = json_string_value(json_object_get(item, "name"));
            }
        }
        if (email == NULL) {
            email = "";
        }
        if (json_object_set_new(row, "name", json_string(name)) != 0 ||
            json_object_set_new(row, "email", json_string(email)) != 0 || json_array_append_new(out, row) != 0) {
            json_decref(row);
            json_decref(out);
            return NULL;
        }
    }
    return out;
}

static json_t *string_array(json_t *in) {
    json_t *out = json_array();
    size_t i;

    if (out == NULL) {
        return NULL;
    }
    if (!json_is_array(in)) {
        return out;
    }
    for (i = 0; i < json_array_size(in); i++) {
        json_t *item = json_array_get(in, i);

        if (json_is_string(item) && json_array_append(out, item) != 0) {
            json_decref(out);
            return NULL;
        }
    }
    return out;
}

static int mode_ok(const char *mode) {
    return mode != NULL && (strcmp(mode, "new") == 0 || strcmp(mode, "reply") == 0 || strcmp(mode, "reply_all") == 0 ||
                            strcmp(mode, "forward") == 0 || strcmp(mode, "forward_attach") == 0);
}

typedef struct IdentPick {
    char account_id[64];
    char ra_id[RA_MAX];
    char id[ID_MAX];
    char name[256];
    char email[256];
    int found;
} IdentPick;

static int pick_ident_job(void *ctx, sqlite3 *db) {
    IdentPick *pick = ctx;
    sqlite3_stmt *stmt = NULL;
    int rc;

    pick->found = 0;
    if (pick->id[0] != '\0' && pick->ra_id[0] == '\0') {
        if (sqlite3_prepare_v2(db,
                               "SELECT r.account_id, i.ra_id, i.id, IFNULL(i.name, ''), IFNULL(i.email, '') "
                               "FROM identity i JOIN remote_account r ON r.id = i.ra_id "
                               "WHERE i.id = ? ORDER BY r.account_id, i.email LIMIT 1",
                               -1, &stmt, NULL) != SQLITE_OK) {
            return -1;
        }
        sqlite3_bind_text(stmt, 1, pick->id, -1, SQLITE_TRANSIENT);
    } else if (pick->ra_id[0] != '\0' && pick->id[0] != '\0') {
        if (sqlite3_prepare_v2(db,
                               "SELECT r.account_id, i.ra_id, i.id, IFNULL(i.name, ''), IFNULL(i.email, '') "
                               "FROM identity i JOIN remote_account r ON r.id = i.ra_id "
                               "WHERE i.ra_id = ? AND i.id = ?",
                               -1, &stmt, NULL) != SQLITE_OK) {
            return -1;
        }
        sqlite3_bind_text(stmt, 1, pick->ra_id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, pick->id, -1, SQLITE_TRANSIENT);
    } else if (pick->ra_id[0] != '\0') {
        if (sqlite3_prepare_v2(db,
                               "SELECT r.account_id, i.ra_id, i.id, IFNULL(i.name, ''), IFNULL(i.email, '') "
                               "FROM identity i JOIN remote_account r ON r.id = i.ra_id "
                               "WHERE i.ra_id = ? ORDER BY i.email, i.id LIMIT 1",
                               -1, &stmt, NULL) != SQLITE_OK) {
            return -1;
        }
        sqlite3_bind_text(stmt, 1, pick->ra_id, -1, SQLITE_TRANSIENT);
    } else if (pick->account_id[0] != '\0') {
        if (sqlite3_prepare_v2(db,
                               "SELECT r.account_id, i.ra_id, i.id, IFNULL(i.name, ''), IFNULL(i.email, '') "
                               "FROM identity i JOIN remote_account r ON r.id = i.ra_id "
                               "WHERE r.account_id = ? ORDER BY r.jmap_account_id, i.id LIMIT 1",
                               -1, &stmt, NULL) != SQLITE_OK) {
            return -1;
        }
        sqlite3_bind_text(stmt, 1, pick->account_id, -1, SQLITE_TRANSIENT);
    } else {
        if (sqlite3_prepare_v2(db,
                               "SELECT r.account_id, i.ra_id, i.id, IFNULL(i.name, ''), IFNULL(i.email, '') "
                               "FROM identity i JOIN remote_account r ON r.id = i.ra_id "
                               "ORDER BY r.account_id, r.jmap_account_id, i.id LIMIT 1",
                               -1, &stmt, NULL) != SQLITE_OK) {
            return -1;
        }
    }
    rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) {
        snprintf(pick->account_id, sizeof(pick->account_id), "%s",
                 sqlite3_column_text(stmt, 0) != NULL ? (const char *)sqlite3_column_text(stmt, 0) : "");
        snprintf(pick->ra_id, sizeof(pick->ra_id), "%s",
                 sqlite3_column_text(stmt, 1) != NULL ? (const char *)sqlite3_column_text(stmt, 1) : "");
        snprintf(pick->id, sizeof(pick->id), "%s",
                 sqlite3_column_text(stmt, 2) != NULL ? (const char *)sqlite3_column_text(stmt, 2) : "");
        snprintf(pick->name, sizeof(pick->name), "%s",
                 sqlite3_column_text(stmt, 3) != NULL ? (const char *)sqlite3_column_text(stmt, 3) : "");
        snprintf(pick->email, sizeof(pick->email), "%s",
                 sqlite3_column_text(stmt, 4) != NULL ? (const char *)sqlite3_column_text(stmt, 4) : "");
        pick->found = 1;
    }
    sqlite3_finalize(stmt);
    return rc == SQLITE_ROW || rc == SQLITE_DONE ? 0 : -1;
}

static const char *first_profile_account(void) {
    PavConfigLoad *load = pav_core_load();
    json_t *accounts;
    json_t *first;

    if (load == NULL || load->profile == NULL) {
        return NULL;
    }
    accounts = json_object_get((json_t *)load->profile->doc, "accounts");
    first = json_is_array(accounts) ? json_array_get(accounts, 0) : NULL;
    return json_string_value(json_object_get(first, "id"));
}

static int choose_identity(const char *identity_id, const char *account_id, const char *ra_id, IdentPick *pick,
                           PavError *err) {
    PavConfigLoad *load = pav_core_load();
    json_t *prefs;
    json_t *stored;
    const char *fallback;

    memset(pick, 0, sizeof(*pick));
    if (identity_id != NULL && identity_id[0] != '\0') {
        snprintf(pick->id, sizeof(pick->id), "%s", identity_id);
        if (ra_id != NULL) {
            snprintf(pick->ra_id, sizeof(pick->ra_id), "%s", ra_id);
        }
        if (account_id != NULL) {
            snprintf(pick->account_id, sizeof(pick->account_id), "%s", account_id);
        }
        if (pav_db_call(pick_ident_job, pick) != 0) {
            pav_error_set(err, "internal", "cannot read identities", 0);
            return -1;
        }
    }
    if (!pick->found && (identity_id == NULL || identity_id[0] == '\0') && load != NULL && load->profile != NULL) {
        prefs = json_object_get((json_t *)load->profile->doc, "preferences");
        stored = json_is_object(prefs) ? json_object_get(prefs, "default_identity") : NULL;
        if (json_is_object(stored)) {
            const char *ra = json_string_value(json_object_get(stored, "raId"));
            const char *id = json_string_value(json_object_get(stored, "id"));
            const char *acct = json_string_value(json_object_get(stored, "accountId"));

            memset(pick, 0, sizeof(*pick));
            if (acct != NULL) {
                snprintf(pick->account_id, sizeof(pick->account_id), "%s", acct);
            }
            if (ra != NULL) {
                snprintf(pick->ra_id, sizeof(pick->ra_id), "%s", ra);
            }
            if (id != NULL) {
                snprintf(pick->id, sizeof(pick->id), "%s", id);
            }
            if (pav_db_call(pick_ident_job, pick) != 0) {
                pav_error_set(err, "internal", "cannot read identities", 0);
                return -1;
            }
        }
    }
    if (!pick->found && ra_id != NULL && ra_id[0] != '\0') {
        memset(pick, 0, sizeof(*pick));
        snprintf(pick->ra_id, sizeof(pick->ra_id), "%s", ra_id);
        if (pav_db_call(pick_ident_job, pick) != 0) {
            pav_error_set(err, "internal", "cannot read identities", 0);
            return -1;
        }
    }
    if (!pick->found && account_id != NULL && account_id[0] != '\0') {
        memset(pick, 0, sizeof(*pick));
        snprintf(pick->account_id, sizeof(pick->account_id), "%s", account_id);
        if (pav_db_call(pick_ident_job, pick) != 0) {
            pav_error_set(err, "internal", "cannot read identities", 0);
            return -1;
        }
    }
    if (!pick->found) {
        fallback = first_profile_account();
        memset(pick, 0, sizeof(*pick));
        if (fallback != NULL) {
            snprintf(pick->account_id, sizeof(pick->account_id), "%s", fallback);
        }
        if (pav_db_call(pick_ident_job, pick) != 0) {
            pav_error_set(err, "internal", "cannot read identities", 0);
            return -1;
        }
    }
    if (!pick->found) {
        pav_error_set(err, "not_found", "no identity", 0);
        return -1;
    }
    return 0;
}

typedef struct SourceAddrs {
    char ra_id[RA_MAX];
    char email_id[ID_MAX];
    json_t *to;
    json_t *cc;
    json_t *bcc;
    int missing;
} SourceAddrs;

static int load_source_job(void *ctx, sqlite3 *db) {
    SourceAddrs *src = ctx;
    sqlite3_stmt *stmt = NULL;

    src->missing = 0;
    if (sqlite3_prepare_v2(db,
                           "SELECT IFNULL(to_json, '[]'), IFNULL(cc_json, '[]'), IFNULL(bcc_json, '[]') "
                           "FROM email WHERE ra_id = ? AND id = ?",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, src->ra_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, src->email_id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        src->missing = 1;
        return 0;
    }
    src->to = load_json_array((const char *)sqlite3_column_text(stmt, 0));
    src->cc = load_json_array((const char *)sqlite3_column_text(stmt, 1));
    src->bcc = load_json_array((const char *)sqlite3_column_text(stmt, 2));
    sqlite3_finalize(stmt);
    return src->to != NULL && src->cc != NULL && src->bcc != NULL ? 0 : -1;
}

typedef struct MatchJob {
    json_t *to;
    json_t *cc;
    json_t *bcc;
    char prefer_ra[RA_MAX];
    IdentPick pick;
    int none;
} MatchJob;

static int match_ident_job(void *ctx, sqlite3 *db) {
    MatchJob *job = ctx;
    int rc;

    memset(&job->pick, 0, sizeof(job->pick));
    rc = pav_compose_match_identity(db, job->to, job->cc, job->bcc, job->prefer_ra, job->pick.account_id,
                                    sizeof(job->pick.account_id), job->pick.ra_id, sizeof(job->pick.ra_id), job->pick.id,
                                    sizeof(job->pick.id));
    if (rc < 0) {
        return -1;
    }
    if (rc > 0) {
        job->none = 1;
        return 0;
    }
    job->pick.found = 1;
    return pick_ident_job(&job->pick, db);
}

static int choose_reply_identity(const char *identity_id, const char *account_id, const char *source_ra,
                                 const char *source_email, IdentPick *pick, PavError *err) {
    SourceAddrs src;
    MatchJob match;

    if (identity_id != NULL && identity_id[0] != '\0') {
        return choose_identity(identity_id, account_id, source_ra, pick, err);
    }
    memset(&src, 0, sizeof(src));
    snprintf(src.ra_id, sizeof(src.ra_id), "%s", source_ra != NULL ? source_ra : "");
    snprintf(src.email_id, sizeof(src.email_id), "%s", source_email != NULL ? source_email : "");
    if (pav_db_call(load_source_job, &src) != 0) {
        json_decref(src.to);
        json_decref(src.cc);
        json_decref(src.bcc);
        pav_error_set(err, "internal", "cannot read source", 0);
        return -1;
    }
    if (src.missing) {
        json_decref(src.to);
        json_decref(src.cc);
        json_decref(src.bcc);
        pav_error_set(err, "not_found", "source message is missing", 0);
        return -1;
    }
    memset(&match, 0, sizeof(match));
    match.to = src.to;
    match.cc = src.cc;
    match.bcc = src.bcc;
    snprintf(match.prefer_ra, sizeof(match.prefer_ra), "%s", source_ra != NULL ? source_ra : "");
    if (pav_db_call(match_ident_job, &match) != 0) {
        json_decref(src.to);
        json_decref(src.cc);
        json_decref(src.bcc);
        pav_error_set(err, "internal", "cannot read identities", 0);
        return -1;
    }
    json_decref(src.to);
    json_decref(src.cc);
    json_decref(src.bcc);
    if (match.pick.found) {
        *pick = match.pick;
        return 0;
    }
    memset(pick, 0, sizeof(*pick));
    if (source_ra != NULL) {
        snprintf(pick->ra_id, sizeof(pick->ra_id), "%s", source_ra);
        if (pav_db_call(pick_ident_job, pick) != 0) {
            pav_error_set(err, "internal", "cannot read identities", 0);
            return -1;
        }
    }
    if (pick->found) {
        return 0;
    }
    return choose_identity(NULL, account_id, NULL, pick, err);
}

typedef struct DraftRow {
    char id[ID_MAX];
    char ra_id[RA_MAX];
    char server_email_id[ID_MAX];
    json_t *json;
    int found;
} DraftRow;

static int load_draft_job(void *ctx, sqlite3 *db) {
    DraftRow *row = ctx;
    sqlite3_stmt *stmt = NULL;
    int rc;
    const char *sql;

    row->found = 0;
    json_decref(row->json);
    row->json = NULL;
    if (row->id[0] != '\0') {
        sql = "SELECT id, ra_id, json, IFNULL(server_email_id, '') FROM draft_local WHERE id = ?";
    } else {
        sql = "SELECT id, ra_id, json, IFNULL(server_email_id, '') FROM draft_local "
              "WHERE ra_id = ? AND (server_email_id = ? OR id = ?)";
    }
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    if (row->id[0] != '\0') {
        sqlite3_bind_text(stmt, 1, row->id, -1, SQLITE_TRANSIENT);
    } else {
        sqlite3_bind_text(stmt, 1, row->ra_id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, row->server_email_id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, row->server_email_id, -1, SQLITE_TRANSIENT);
    }
    rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) {
        snprintf(row->id, sizeof(row->id), "%s",
                 sqlite3_column_text(stmt, 0) != NULL ? (const char *)sqlite3_column_text(stmt, 0) : "");
        snprintf(row->ra_id, sizeof(row->ra_id), "%s",
                 sqlite3_column_text(stmt, 1) != NULL ? (const char *)sqlite3_column_text(stmt, 1) : "");
        row->json = load_json((const char *)sqlite3_column_text(stmt, 2));
        snprintf(row->server_email_id, sizeof(row->server_email_id), "%s",
                 sqlite3_column_text(stmt, 3) != NULL ? (const char *)sqlite3_column_text(stmt, 3) : "");
        row->found = row->json != NULL;
    }
    sqlite3_finalize(stmt);
    return rc == SQLITE_ROW || rc == SQLITE_DONE ? 0 : -1;
}

static int drafts_mailbox(sqlite3 *db, const char *ra_id, char *out, size_t out_n) {
    sqlite3_stmt *stmt = NULL;
    int rc;

    out[0] = '\0';
    if (sqlite3_prepare_v2(db, "SELECT id FROM mailbox WHERE ra_id = ? AND role = 'drafts' LIMIT 1", -1, &stmt, NULL) !=
        SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, ra_id, -1, SQLITE_TRANSIENT);
    rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW && sqlite3_column_text(stmt, 0) != NULL) {
        snprintf(out, out_n, "%s", (const char *)sqlite3_column_text(stmt, 0));
    }
    sqlite3_finalize(stmt);
    return out[0] != '\0' ? 0 : -1;
}

static int upsert_local_email(sqlite3 *db, const char *ra_id, const char *email_id, json_t *draft, int *missing_mailbox) {
    sqlite3_stmt *stmt = NULL;
    char mailbox[ID_MAX];
    char *from_text;
    char *to_text;
    char *cc_text;
    char *bcc_text;
    char *reply_text;
    char *refs_text;
    json_t *from = json_array();
    json_t *one = json_object();
    json_t *to = addr_array(json_object_get(draft, "to"));
    json_t *cc = addr_array(json_object_get(draft, "cc"));
    json_t *bcc = addr_array(json_object_get(draft, "bcc"));
    json_t *reply = addr_array(json_object_get(draft, "replyTo"));
    json_t *refs = string_array(json_object_get(draft, "references"));
    const char *subject = json_string_value(json_object_get(draft, "subject"));
    const char *text = json_string_value(json_object_get(draft, "text"));
    const char *in_reply = json_string_value(json_object_get(draft, "inReplyTo"));
    IdentPick ident;
    int64_t now = pav_now_ms();
    int64_t rowid = 0;
    int rc;

    if (drafts_mailbox(db, ra_id, mailbox, sizeof(mailbox)) != 0) {
        if (missing_mailbox != NULL) {
            *missing_mailbox = 1;
        }
        json_decref(from);
        json_decref(one);
        json_decref(to);
        json_decref(cc);
        json_decref(bcc);
        json_decref(reply);
        json_decref(refs);
        return -1;
    }
    memset(&ident, 0, sizeof(ident));
    snprintf(ident.ra_id, sizeof(ident.ra_id), "%s", ra_id);
    if (json_is_string(json_object_get(draft, "identityId"))) {
        snprintf(ident.id, sizeof(ident.id), "%s", json_string_value(json_object_get(draft, "identityId")));
    }
    (void)pick_ident_job(&ident, db);
    if (from == NULL || one == NULL || to == NULL || cc == NULL || bcc == NULL || reply == NULL || refs == NULL ||
        json_object_set_new(one, "name", json_string(ident.name)) != 0 ||
        json_object_set_new(one, "email", json_string(ident.email)) != 0 || json_array_append_new(from, one) != 0) {
        json_decref(from);
        json_decref(one);
        json_decref(to);
        json_decref(cc);
        json_decref(bcc);
        json_decref(reply);
        json_decref(refs);
        return -1;
    }
    from_text = dump_json(from);
    to_text = dump_json(to);
    cc_text = dump_json(cc);
    bcc_text = dump_json(bcc);
    reply_text = dump_json(reply);
    refs_text = dump_json(refs);
    json_decref(from);
    json_decref(to);
    json_decref(cc);
    json_decref(bcc);
    json_decref(reply);
    json_decref(refs);
    if (from_text == NULL || to_text == NULL || cc_text == NULL || bcc_text == NULL || reply_text == NULL ||
        refs_text == NULL) {
        free(from_text);
        free(to_text);
        free(cc_text);
        free(bcc_text);
        free(reply_text);
        free(refs_text);
        return -1;
    }
    if (sqlite3_prepare_v2(db, "SELECT rowid FROM email WHERE ra_id = ? AND id = ?", -1, &stmt, NULL) != SQLITE_OK) {
        free(from_text);
        free(to_text);
        free(cc_text);
        free(bcc_text);
        free(reply_text);
        free(refs_text);
        return -1;
    }
    sqlite3_bind_text(stmt, 1, ra_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, email_id, -1, SQLITE_TRANSIENT);
    rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) {
        rowid = sqlite3_column_int64(stmt, 0);
    }
    sqlite3_finalize(stmt);
    stmt = NULL;
    if (rowid == 0) {
        if (sqlite3_prepare_v2(db,
                               "INSERT INTO email (ra_id, id, thread_id, subject, from_json, to_json, cc_json, bcc_json, "
                               "reply_to_json, in_reply_to, refs, sent_at, received_at, size, preview, has_attachment, seen, flagged, "
                               "answered, forwarded, draft, junk, keywords, body_state) "
                               "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 0, 1, 0, 0, 0, 1, 0, ?, 'fetched')",
                               -1, &stmt, NULL) != SQLITE_OK) {
            free(from_text);
            free(to_text);
            free(cc_text);
            free(bcc_text);
            free(reply_text);
            free(refs_text);
            return -1;
        }
        sqlite3_bind_text(stmt, 1, ra_id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, email_id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, email_id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, subject != NULL ? subject : "", -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 5, from_text, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 6, to_text, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 7, cc_text, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 8, bcc_text, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 9, reply_text, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 10, in_reply != NULL ? in_reply : "", -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 11, refs_text, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt, 12, now);
        sqlite3_bind_int64(stmt, 13, now);
        sqlite3_bind_int64(stmt, 14, text != NULL ? (int64_t)strlen(text) : 0);
        sqlite3_bind_text(stmt, 15, text != NULL ? text : "", -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 16, "{\"$draft\":true,\"$seen\":true}", -1, SQLITE_STATIC);
        rc = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        if (rc != SQLITE_DONE) {
            free(from_text);
            free(to_text);
            free(cc_text);
            free(bcc_text);
            free(reply_text);
            free(refs_text);
            return -1;
        }
        rowid = sqlite3_last_insert_rowid(db);
    } else {
        if (sqlite3_prepare_v2(db,
                               "UPDATE email SET subject = ?, from_json = ?, to_json = ?, cc_json = ?, bcc_json = ?, "
                               "reply_to_json = ?, in_reply_to = ?, refs = ?, preview = ?, size = ?, seen = 1, draft = 1, keywords = ?, "
                               "received_at = ? WHERE rowid = ?",
                               -1, &stmt, NULL) != SQLITE_OK) {
            free(from_text);
            free(to_text);
            free(cc_text);
            free(bcc_text);
            free(reply_text);
            free(refs_text);
            return -1;
        }
        sqlite3_bind_text(stmt, 1, subject != NULL ? subject : "", -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, from_text, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, to_text, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, cc_text, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 5, bcc_text, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 6, reply_text, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 7, in_reply != NULL ? in_reply : "", -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 8, refs_text, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 9, text != NULL ? text : "", -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt, 10, text != NULL ? (int64_t)strlen(text) : 0);
        sqlite3_bind_text(stmt, 11, "{\"$draft\":true,\"$seen\":true}", -1, SQLITE_STATIC);
        sqlite3_bind_int64(stmt, 12, now);
        sqlite3_bind_int64(stmt, 13, rowid);
        rc = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        if (rc != SQLITE_DONE) {
            free(from_text);
            free(to_text);
            free(cc_text);
            free(bcc_text);
            free(reply_text);
            free(refs_text);
            return -1;
        }
    }
    free(from_text);
    free(to_text);
    free(cc_text);
    free(bcc_text);
    free(reply_text);
    free(refs_text);
    if (sqlite3_prepare_v2(db,
                           "INSERT INTO email_mailbox (email_rowid, ra_id, mailbox_id, received_at) VALUES (?, ?, ?, ?) "
                           "ON CONFLICT(email_rowid, ra_id, mailbox_id) DO UPDATE SET received_at = excluded.received_at",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_int64(stmt, 1, rowid);
    sqlite3_bind_text(stmt, 2, ra_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, mailbox, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 4, now);
    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        return -1;
    }
    return 0;
}

typedef struct SaveLocal {
    char id[ID_MAX];
    char ra_id[RA_MAX];
    char server_email_id[ID_MAX];
    json_t *json;
    int saved_server;
    int64_t updated;
    int missing_mailbox;
} SaveLocal;

static int save_local_job(void *ctx, sqlite3 *db) {
    SaveLocal *job = ctx;
    sqlite3_stmt *stmt = NULL;
    char *text = dump_json(job->json);
    const char *email_id;
    int rc;

    if (text == NULL) {
        return -1;
    }
    if (sqlite3_prepare_v2(db,
                           "INSERT INTO draft_local (id, ra_id, json, server_email_id, updated, saved_server) "
                           "VALUES (?, ?, ?, ?, ?, ?) "
                           "ON CONFLICT(id) DO UPDATE SET ra_id = excluded.ra_id, json = excluded.json, "
                           "server_email_id = excluded.server_email_id, updated = excluded.updated, "
                           "saved_server = excluded.saved_server",
                           -1, &stmt, NULL) != SQLITE_OK) {
        free(text);
        return -1;
    }
    sqlite3_bind_text(stmt, 1, job->id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, job->ra_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, text, -1, SQLITE_TRANSIENT);
    if (job->server_email_id[0] != '\0') {
        sqlite3_bind_text(stmt, 4, job->server_email_id, -1, SQLITE_TRANSIENT);
    } else {
        sqlite3_bind_null(stmt, 4);
    }
    sqlite3_bind_int64(stmt, 5, job->updated);
    sqlite3_bind_int(stmt, 6, job->saved_server);
    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    free(text);
    if (rc != SQLITE_DONE) {
        return -1;
    }
    email_id = job->server_email_id[0] != '\0' ? job->server_email_id : job->id;
    if (upsert_local_email(db, job->ra_id, email_id, job->json, &job->missing_mailbox) != 0) {
        return -1;
    }
    return 0;
}

static json_t *draft_reply(const char *id, const char *ra_id, json_t *draft, const char *server_email_id) {
    json_t *out = json_deep_copy(draft);
    char account_id[64];

    if (out == NULL) {
        return NULL;
    }
    split_ra(ra_id, account_id, sizeof(account_id));
    json_object_set_new(out, "id", json_string(id));
    json_object_set_new(out, "accountId", json_string(account_id));
    json_object_set_new(out, "raId", json_string(ra_id != NULL ? ra_id : ""));
    if (!json_is_array(json_object_get(out, "replyTo"))) {
        json_object_set_new(out, "replyTo", json_array());
    }
    {
        const char *format = json_string_value(json_object_get(out, "format"));

        if (format == NULL || (strcmp(format, "html") != 0 && strcmp(format, "plain") != 0)) {
            json_object_set_new(out, "format", json_string("html"));
        }
    }
    if (!json_is_string(json_object_get(out, "quoteHtml"))) {
        json_object_set_new(out, "quoteHtml", json_string(""));
    }
    if (!json_is_string(json_object_get(out, "quoteText"))) {
        json_object_set_new(out, "quoteText", json_string(""));
    }
    if (server_email_id != NULL && server_email_id[0] != '\0') {
        json_object_set_new(out, "serverEmailId", json_string(server_email_id));
    } else {
        json_object_set_new(out, "serverEmailId", json_null());
    }
    return out;
}

static int fill_reply_headers(sqlite3 *db, const char *source_id, json_t *draft) {
    char ra_id[RA_MAX];
    char email_id[ID_MAX];
    sqlite3_stmt *stmt = NULL;
    json_t *refs;
    json_t *old;
    const char *message_id;
    const char *in_reply;
    const char *old_refs;

    if (parse_message_id(source_id, ra_id, sizeof(ra_id), email_id, sizeof(email_id)) != 0) {
        return -1;
    }
    if (sqlite3_prepare_v2(db, "SELECT IFNULL(message_id, ''), IFNULL(in_reply_to, ''), IFNULL(refs, '') FROM email "
                               "WHERE ra_id = ? AND id = ?",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, ra_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, email_id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        return 1;
    }
    message_id = (const char *)sqlite3_column_text(stmt, 0);
    in_reply = (const char *)sqlite3_column_text(stmt, 1);
    old_refs = (const char *)sqlite3_column_text(stmt, 2);
    refs = json_array();
    old = load_json_array(old_refs);
    if (refs == NULL || old == NULL) {
        json_decref(old);
        json_decref(refs);
        sqlite3_finalize(stmt);
        return -1;
    }
    if (json_is_array(old)) {
        size_t i;

        for (i = 0; i < json_array_size(old); i++) {
            json_array_append(refs, json_array_get(old, i));
        }
    } else if (old_refs != NULL && old_refs[0] != '\0' && old_refs[0] != '[') {
        json_array_append_new(refs, json_string(old_refs));
    }
    json_decref(old);
    if (message_id != NULL && message_id[0] != '\0') {
        json_error_t jerr;
        json_t *mid = json_loads(message_id, 0, &jerr);
        const char *one = message_id;

        if (json_is_array(mid) && json_array_size(mid) > 0 && json_is_string(json_array_get(mid, 0))) {
            one = json_string_value(json_array_get(mid, 0));
        }
        json_object_set_new(draft, "inReplyTo", json_string(one));
        json_array_append_new(refs, json_string(one));
        json_decref(mid);
    } else if (in_reply != NULL && in_reply[0] != '\0') {
        json_object_set_new(draft, "inReplyTo", json_string(in_reply));
    }
    json_object_set_new(draft, "references", refs);
    sqlite3_finalize(stmt);
    return 0;
}

typedef struct NewJob {
    json_t *draft;
    char id[ID_MAX];
    char ra_id[RA_MAX];
    char source_id[256];
    int reply;
    int fill;
    int forward_attach;
    int missing_source;
    int missing_mailbox;
    PavFetchedRemote *remotes;
    size_t nremotes;
} NewJob;

static int new_job(void *ctx, sqlite3 *db) {
    NewJob *job = ctx;
    SaveLocal save;
    int hdr;

    if (job->reply) {
        hdr = fill_reply_headers(db, job->source_id, job->draft);
        if (hdr != 0) {
            job->missing_source = hdr > 0;
            return hdr > 0 ? 0 : -1;
        }
    }
    if (job->fill) {
        hdr = pav_compose_fill(db, job->draft, job->remotes, job->nremotes);
        if (hdr != 0) {
            job->missing_source = hdr > 0;
            return hdr > 0 ? 0 : -1;
        }
    }
    if (job->forward_attach) {
        sqlite3_stmt *stmt = NULL;
        char ra_id[RA_MAX];
        char email_id[ID_MAX];
        char subject[1024];
        char subj[1032];
        const char *raw;

        if (parse_message_id(job->source_id, ra_id, sizeof(ra_id), email_id, sizeof(email_id)) != 0) {
            return -1;
        }
        if (sqlite3_prepare_v2(db, "SELECT IFNULL(subject, '') FROM email WHERE ra_id = ? AND id = ?", -1, &stmt, NULL) !=
            SQLITE_OK) {
            return -1;
        }
        sqlite3_bind_text(stmt, 1, ra_id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, email_id, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) != SQLITE_ROW) {
            sqlite3_finalize(stmt);
            job->missing_source = 1;
            return 0;
        }
        raw = sqlite3_column_text(stmt, 0) != NULL ? (const char *)sqlite3_column_text(stmt, 0) : "";
        snprintf(subject, sizeof(subject), "%s", raw);
        sqlite3_finalize(stmt);
        if ((subject[0] == 'F' || subject[0] == 'f') && (subject[1] == 'W' || subject[1] == 'w') &&
            (subject[2] == 'D' || subject[2] == 'd') && subject[3] == ':') {
            snprintf(subj, sizeof(subj), "%s", subject);
        } else {
            snprintf(subj, sizeof(subj), "Fwd: %s", subject);
        }
        json_object_set_new(job->draft, "subject", json_string(subj));
        json_object_set_new(job->draft, "to", json_array());
        json_object_set_new(job->draft, "cc", json_array());
        json_object_set_new(job->draft, "bcc", json_array());
    }
    if (pav_signature_insert(db, job->draft, job->ra_id) != 0) {
        return -1;
    }
    {
        IdentPick ident;
        json_t *reply;

        memset(&ident, 0, sizeof(ident));
        snprintf(ident.ra_id, sizeof(ident.ra_id), "%s", job->ra_id);
        if (json_is_string(json_object_get(job->draft, "identityId"))) {
            snprintf(ident.id, sizeof(ident.id), "%s", json_string_value(json_object_get(job->draft, "identityId")));
        }
        (void)pick_ident_job(&ident, db);
        if (ident.found) {
            reply = identity_reply_array(db, ident.ra_id, ident.id);
            if (reply != NULL) {
                json_object_set_new(job->draft, "replyTo", reply);
            }
        }
    }
    memset(&save, 0, sizeof(save));
    snprintf(save.id, sizeof(save.id), "%s", job->id);
    snprintf(save.ra_id, sizeof(save.ra_id), "%s", job->ra_id);
    save.json = job->draft;
    save.updated = pav_now_ms();
    if (save_local_job(&save, db) != 0) {
        job->missing_mailbox = save.missing_mailbox;
        return -1;
    }
    return 0;
}

int pav_cmd_draft_new(json_t *args, json_t **data, PavError *err) {
    static const char *const ok[] = {"mode", "sourceId", "identityId", "accountId", NULL};
    const char *mode;
    const char *source;
    const char *identity_id;
    const char *account_id;
    IdentPick ident;
    NewJob job;
    json_t *draft;
    int64_t now;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (!ready(err) || unknown_keys(args, ok, err) != 0) {
        return -1;
    }
    mode = json_string_value(json_object_get(args, "mode"));
    source = json_string_value(json_object_get(args, "sourceId"));
    identity_id = json_string_value(json_object_get(args, "identityId"));
    account_id = json_string_value(json_object_get(args, "accountId"));
    if (!mode_ok(mode)) {
        pav_error_set(err, "bad_args", "mode is missing or unknown", 0);
        return -1;
    }
    if ((strcmp(mode, "new") != 0) && (source == NULL || source[0] == '\0')) {
        pav_error_set(err, "bad_args", "sourceId is required", 0);
        return -1;
    }
    {
        char source_ra[RA_MAX];
        char source_email[ID_MAX];
        const char *source_ra_id = NULL;
        int reply_mode = strcmp(mode, "reply") == 0 || strcmp(mode, "reply_all") == 0 || strcmp(mode, "forward") == 0 ||
                         strcmp(mode, "forward_attach") == 0;

        if (source != NULL && parse_message_id(source, source_ra, sizeof(source_ra), source_email, sizeof(source_email)) == 0) {
            source_ra_id = source_ra;
        }
        if (reply_mode) {
            if (source_ra_id == NULL) {
                pav_error_set(err, "bad_args", "sourceId is required", 0);
                return -1;
            }
            if (pav_body_ensure(source, "body.fetch", err) != 0 && err->code[0] != '\0' &&
                strcmp(err->code, "not_found") == 0) {
                return -1;
            }
            err->code[0] = '\0';
            if (choose_reply_identity(identity_id, account_id, source_ra, source_email, &ident, err) != 0) {
                return -1;
            }
        } else if (choose_identity(identity_id, account_id, source_ra_id, &ident, err) != 0) {
            return -1;
        }
    }
    now = pav_now_ms();
    g_seq++;
    draft = json_object();
    if (draft == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    memset(&job, 0, sizeof(job));
    snprintf(job.id, sizeof(job.id), "dr-%lld-%u", (long long)now, g_seq);
    json_object_set_new(draft, "id", json_string(job.id));
    json_object_set_new(draft, "accountId", json_string(ident.account_id));
    json_object_set_new(draft, "identityId", json_string(ident.id));
    json_object_set_new(draft, "mode", json_string(mode));
    if (source != NULL) {
        json_object_set_new(draft, "sourceId", json_string(source));
    }
    json_object_set_new(draft, "to", json_array());
    json_object_set_new(draft, "cc", json_array());
    json_object_set_new(draft, "bcc", json_array());
    json_object_set_new(draft, "replyTo", json_array());
    json_object_set_new(draft, "subject", json_string(""));
    json_object_set_new(draft, "text", json_string(""));
    json_object_set_new(draft, "html", json_string(""));
    json_object_set_new(draft, "quoteHtml", json_string(""));
    json_object_set_new(draft, "quoteText", json_string(""));
    json_object_set_new(draft, "format", json_string(compose_format()));
    json_object_set_new(draft, "attachments", json_array());
    json_object_set_new(draft, "references", json_array());
    json_object_set_new(draft, "updatedMs", json_integer(now));
    snprintf(job.ra_id, sizeof(job.ra_id), "%s", ident.ra_id);
    job.draft = draft;
    job.reply = strcmp(mode, "reply") == 0 || strcmp(mode, "reply_all") == 0;
    job.fill = job.reply || strcmp(mode, "forward") == 0;
    job.forward_attach = strcmp(mode, "forward_attach") == 0;
    if (source != NULL) {
        snprintf(job.source_id, sizeof(job.source_id), "%s", source);
    }
    if (job.fill) {
        (void)pav_compose_prefetch_remotes(source, &job.remotes, &job.nremotes);
    }
    if (pav_db_call(new_job, &job) != 0) {
        pav_remote_fetch_free(job.remotes, job.nremotes);
        json_decref(draft);
        if (job.missing_mailbox) {
            pav_error_set(err, "not_found", "drafts mailbox is missing", 0);
        } else {
            pav_error_set(err, "internal", "cannot store draft", 0);
        }
        return -1;
    }
    pav_remote_fetch_free(job.remotes, job.nremotes);
    job.remotes = NULL;
    job.nremotes = 0;
    if (job.missing_source) {
        json_decref(draft);
        pav_error_set(err, "not_found", "source message is missing", 0);
        return -1;
    }
    if (job.forward_attach) {
        PavConfigLoad *load = pav_core_load();
        DraftRow row;
        SaveLocal save;
        PavError raw_err;
        char dir[4096];
        char dest[4096];
        char name[160];
        const char *slash = strrchr(source, ':');
        const char *email = slash != NULL && slash[1] != '\0' ? slash + 1 : "message";

        memset(&raw_err, 0, sizeof(raw_err));
        if (load == NULL || load->profile == NULL ||
            pav_path_join(dir, sizeof(dir), load->profile->resolved_cache, "attach") != 0 ||
            pav_platform()->mkdir_private(dir) != 0) {
            json_decref(draft);
            pav_error_set(err, "internal", "cannot attach that message", 0);
            return -1;
        }
        snprintf(name, sizeof(name), "%s.eml", email);
        if (pav_path_join(dest, sizeof(dest), dir, name) != 0 || pav_body_download_raw(source, dest, &raw_err) != 0) {
            json_decref(draft);
            pav_error_set(err, raw_err.code[0] != '\0' ? raw_err.code : "internal",
                          raw_err.message[0] != '\0' ? raw_err.message : "cannot attach that message", 0);
            return -1;
        }
        memset(&row, 0, sizeof(row));
        snprintf(row.id, sizeof(row.id), "%s", job.id);
        if (pav_db_call(load_draft_job, &row) != 0 || !row.found || append_attachment(row.json, dest, 0) != 0) {
            json_decref(row.json);
            json_decref(draft);
            pav_error_set(err, "internal", "cannot attach that message", 0);
            return -1;
        }
        memset(&save, 0, sizeof(save));
        snprintf(save.id, sizeof(save.id), "%s", row.id);
        snprintf(save.ra_id, sizeof(save.ra_id), "%s", row.ra_id);
        save.json = row.json;
        save.updated = pav_now_ms();
        if (pav_db_call(save_local_job, &save) != 0) {
            json_decref(row.json);
            json_decref(draft);
            pav_error_set(err, "internal", "cannot store draft", 0);
            return -1;
        }
        json_decref(draft);
        draft = row.json;
        ident.ra_id[0] = '\0';
        snprintf(ident.ra_id, sizeof(ident.ra_id), "%s", row.ra_id);
    }
    *data = draft_reply(job.id, ident.ra_id, draft, NULL);
    json_decref(draft);
    if (*data == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    pav_log("mail", PAV_DEBUG, 1, "draft new %s", job.id);
    return 0;
}

typedef struct ImportJob {
    char ra_id[RA_MAX];
    char email_id[ID_MAX];
    char draft_id[ID_MAX];
    json_t *draft;
    int missing;
} ImportJob;

static int import_job(void *ctx, sqlite3 *db) {
    ImportJob *job = ctx;
    sqlite3_stmt *stmt = NULL;
    DraftRow row;
    SaveLocal save;
    IdentPick ident;
    int64_t now = pav_now_ms();

    memset(&row, 0, sizeof(row));
    snprintf(row.ra_id, sizeof(row.ra_id), "%s", job->ra_id);
    snprintf(row.server_email_id, sizeof(row.server_email_id), "%s", job->email_id);
    if (load_draft_job(&row, db) != 0) {
        return -1;
    }
    if (row.found) {
        snprintf(job->draft_id, sizeof(job->draft_id), "%s", row.id);
        job->draft = row.json;
        row.json = NULL;
        return 0;
    }
    if (sqlite3_prepare_v2(db,
                           "SELECT IFNULL(subject, ''), IFNULL(to_json, '[]'), IFNULL(cc_json, '[]'), "
                           "IFNULL(bcc_json, '[]'), IFNULL(preview, ''), IFNULL(in_reply_to, ''), IFNULL(refs, '[]'), "
                           "IFNULL(keywords, ''), IFNULL(reply_to_json, '[]') FROM email WHERE ra_id = ? AND id = ?",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, job->ra_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, job->email_id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        job->missing = 1;
        return 0;
    }
    if (strstr((const char *)sqlite3_column_text(stmt, 7), "$draft") == NULL) {
        sqlite3_finalize(stmt);
        job->missing = 1;
        return 0;
    }
    memset(&ident, 0, sizeof(ident));
    snprintf(ident.ra_id, sizeof(ident.ra_id), "%s", job->ra_id);
    (void)pick_ident_job(&ident, db);
    g_seq++;
    snprintf(job->draft_id, sizeof(job->draft_id), "dr-%lld-%u", (long long)now, g_seq);
    job->draft = json_object();
    if (job->draft == NULL) {
        sqlite3_finalize(stmt);
        return -1;
    }
    json_object_set_new(job->draft, "id", json_string(job->draft_id));
    json_object_set_new(job->draft, "identityId", json_string(ident.found ? ident.id : ""));
    json_object_set_new(job->draft, "mode", json_string("new"));
    json_object_set_new(job->draft, "subject", json_string((const char *)sqlite3_column_text(stmt, 0)));
    json_object_set_new(job->draft, "to", load_json_array((const char *)sqlite3_column_text(stmt, 1)));
    json_object_set_new(job->draft, "cc", load_json_array((const char *)sqlite3_column_text(stmt, 2)));
    json_object_set_new(job->draft, "bcc", load_json_array((const char *)sqlite3_column_text(stmt, 3)));
    json_object_set_new(job->draft, "replyTo", load_json_array((const char *)sqlite3_column_text(stmt, 8)));
    json_object_set_new(job->draft, "text", json_string((const char *)sqlite3_column_text(stmt, 4)));
    json_object_set_new(job->draft, "attachments", json_array());
    json_object_set_new(job->draft, "inReplyTo", json_string((const char *)sqlite3_column_text(stmt, 5)));
    json_object_set_new(job->draft, "references", load_json_array((const char *)sqlite3_column_text(stmt, 6)));
    json_object_set_new(job->draft, "updatedMs", json_integer(now));
    sqlite3_finalize(stmt);
    memset(&save, 0, sizeof(save));
    snprintf(save.id, sizeof(save.id), "%s", job->draft_id);
    snprintf(save.ra_id, sizeof(save.ra_id), "%s", job->ra_id);
    snprintf(save.server_email_id, sizeof(save.server_email_id), "%s", job->email_id);
    save.json = job->draft;
    save.updated = now;
    save.saved_server = 1;
    return save_local_job(&save, db);
}

int pav_cmd_draft_get(json_t *args, json_t **data, PavError *err) {
    static const char *const ok[] = {"id", "messageId", NULL};
    const char *id = json_string_value(json_object_get(args, "id"));
    const char *message_id = json_string_value(json_object_get(args, "messageId"));
    DraftRow row;
    ImportJob imp;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (!ready(err) || unknown_keys(args, ok, err) != 0) {
        return -1;
    }
    if ((id == NULL || id[0] == '\0') == (message_id == NULL || message_id[0] == '\0')) {
        pav_error_set(err, "bad_args", "id or messageId is required", 0);
        return -1;
    }
    if (id != NULL && id[0] != '\0') {
        memset(&row, 0, sizeof(row));
        snprintf(row.id, sizeof(row.id), "%s", id);
        if (pav_db_call(load_draft_job, &row) != 0) {
            pav_error_set(err, "internal", "cannot read draft", 0);
            return -1;
        }
        if (!row.found) {
            pav_error_set(err, "not_found", "draft is missing", 0);
            return -1;
        }
        *data = draft_reply(row.id, row.ra_id, row.json, row.server_email_id);
        json_decref(row.json);
        return *data != NULL ? 0 : -1;
    }
    memset(&imp, 0, sizeof(imp));
    if (parse_message_id(message_id, imp.ra_id, sizeof(imp.ra_id), imp.email_id, sizeof(imp.email_id)) != 0) {
        pav_error_set(err, "bad_args", "messageId is invalid", 0);
        return -1;
    }
    if (pav_db_call(import_job, &imp) != 0) {
        json_decref(imp.draft);
        pav_error_set(err, "internal", "cannot read draft", 0);
        return -1;
    }
    if (imp.missing || imp.draft == NULL) {
        json_decref(imp.draft);
        pav_error_set(err, "not_found", "draft is missing", 0);
        return -1;
    }
    memset(&row, 0, sizeof(row));
    snprintf(row.id, sizeof(row.id), "%s", imp.draft_id);
    if (pav_db_call(load_draft_job, &row) != 0 || !row.found) {
        json_decref(imp.draft);
        json_decref(row.json);
        pav_error_set(err, "internal", "cannot read draft", 0);
        return -1;
    }
    *data = draft_reply(row.id, row.ra_id, row.json, row.server_email_id);
    json_decref(imp.draft);
    json_decref(row.json);
    return *data != NULL ? 0 : -1;
}

static int copy_field(json_t *draft, json_t *args, const char *key, int array) {
    json_t *value = json_object_get(args, key);

    if (value == NULL) {
        return 0;
    }
    if (array) {
        json_t *copy = strcmp(key, "references") == 0 ? string_array(value) : addr_array(value);

        if (copy == NULL || json_object_set_new(draft, key, copy) != 0) {
            json_decref(copy);
            return -1;
        }
        return 0;
    }
    if (!json_is_string(value)) {
        return -1;
    }
    return json_object_set(draft, key, value);
}

typedef struct CidFill {
    json_t *draft;
} CidFill;

static int cid_fill_job(void *ctx, sqlite3 *db) {
    CidFill *job = ctx;
    json_t *attachments;
    const char *html;
    const char *hit;

    html = json_string_value(json_object_get(job->draft, "html"));
    if (html == NULL) {
        return 0;
    }
    attachments = json_object_get(job->draft, "attachments");
    if (!json_is_array(attachments)) {
        attachments = json_array();
        json_object_set_new(job->draft, "attachments", attachments);
    }
    hit = html;
    while (hit != NULL && *hit != '\0') {
        char cid[160];
        char hash[65];
        size_t n = 0;
        size_t i;
        int found = 0;
        sqlite3_stmt *stmt = NULL;
        const char *cid_hit = strstr(hit, "cid:");
        const char *blob_hit = strstr(hit, "pav-blob:");

        hash[0] = '\0';
        cid[0] = '\0';
        if (cid_hit == NULL && blob_hit == NULL) {
            break;
        }
        if (blob_hit != NULL && (cid_hit == NULL || blob_hit < cid_hit)) {
            const char *slash = strrchr(blob_hit, '/');

            hit = blob_hit + 9;
            if (slash == NULL) {
                continue;
            }
            while (slash[1 + n] != '\0' && slash[1 + n] != '"' && slash[1 + n] != '\'' && slash[1 + n] != ' ' &&
                   n + 1 < sizeof(hash)) {
                hash[n] = slash[1 + n];
                n++;
            }
            hash[n] = '\0';
            if (n != 64) {
                continue;
            }
        } else {
            hit = cid_hit + 4;
            while (hit[n] != '\0' && hit[n] != '"' && hit[n] != '\'' && hit[n] != ' ' && hit[n] != '>' &&
                   n + 1 < sizeof(cid)) {
                cid[n] = hit[n];
                n++;
            }
            cid[n] = '\0';
            if (n == 0) {
                continue;
            }
        }
        for (i = 0; json_is_array(attachments) && i < json_array_size(attachments); i++) {
            json_t *one = json_array_get(attachments, i);
            const char *have_cid = json_string_value(json_object_get(one, "cid"));
            const char *have_hash = json_string_value(json_object_get(one, "hash"));

            if ((cid[0] != '\0' && have_cid != NULL && strcmp(have_cid, cid) == 0) ||
                (hash[0] != '\0' && have_hash != NULL && strcmp(have_hash, hash) == 0)) {
                found = 1;
                break;
            }
        }
        if (found) {
            continue;
        }
        if (hash[0] != '\0') {
            if (sqlite3_prepare_v2(db,
                                   "SELECT cid, blob_id, IFNULL(name, ''), IFNULL(mime, ''), IFNULL(size, 0) "
                                   "FROM signature_part WHERE blob_id = ? LIMIT 1",
                                   -1, &stmt, NULL) != SQLITE_OK) {
                return -1;
            }
            sqlite3_bind_text(stmt, 1, hash, -1, SQLITE_TRANSIENT);
        } else if (sqlite3_prepare_v2(db,
                                      "SELECT cid, blob_id, IFNULL(name, ''), IFNULL(mime, ''), IFNULL(size, 0) "
                                      "FROM signature_part WHERE cid = ? LIMIT 1",
                                      -1, &stmt, NULL) != SQLITE_OK) {
            return -1;
        } else {
            sqlite3_bind_text(stmt, 1, cid, -1, SQLITE_TRANSIENT);
        }
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            json_t *row = json_object();
            char id[64];
            static unsigned seq;

            seq++;
            snprintf(id, sizeof(id), "att-sig-%u", seq);
            if (row != NULL) {
                json_object_set_new(row, "id", json_string(id));
                json_object_set_new(row, "cid", json_string((const char *)sqlite3_column_text(stmt, 0)));
                json_object_set_new(row, "hash", json_string((const char *)sqlite3_column_text(stmt, 1)));
                json_object_set_new(row, "name", json_string((const char *)sqlite3_column_text(stmt, 2)));
                json_object_set_new(row, "mime", json_string((const char *)sqlite3_column_text(stmt, 3)));
                json_object_set_new(row, "size", json_integer(sqlite3_column_int64(stmt, 4)));
                json_object_set_new(row, "inline", json_true());
                json_array_append_new(attachments, row);
            }
        }
        sqlite3_finalize(stmt);
    }
    return 0;
}

int pav_cmd_draft_save(json_t *args, json_t **data, PavError *err) {
    static const char *const ok[] = {"id", "to", "cc", "bcc", "replyTo", "subject", "text", "html", "identityId", "server",
                                     NULL};
    const char *id = json_string_value(json_object_get(args, "id"));
    DraftRow row;
    SaveLocal save;
    json_t *payload;
    int64_t op_id = 0;
    int server;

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
    if (json_object_get(args, "server") != NULL && !json_is_boolean(json_object_get(args, "server"))) {
        pav_error_set(err, "bad_args", "server must be a boolean", 0);
        return -1;
    }
    memset(&row, 0, sizeof(row));
    snprintf(row.id, sizeof(row.id), "%s", id);
    if (pav_db_call(load_draft_job, &row) != 0) {
        pav_error_set(err, "internal", "cannot read draft", 0);
        return -1;
    }
    if (!row.found) {
        pav_error_set(err, "not_found", "draft is missing", 0);
        return -1;
    }
    if (copy_field(row.json, args, "to", 1) != 0 || copy_field(row.json, args, "cc", 1) != 0 ||
        copy_field(row.json, args, "bcc", 1) != 0 || copy_field(row.json, args, "replyTo", 1) != 0 ||
        copy_field(row.json, args, "subject", 0) != 0 || copy_field(row.json, args, "text", 0) != 0) {
        json_decref(row.json);
        pav_error_set(err, "bad_args", "draft field is invalid", 0);
        return -1;
    }
    if (json_object_get(args, "html") != NULL) {
        const char *raw = json_string_value(json_object_get(args, "html"));
        char *safe = NULL;
        char *plain = NULL;

        if (!json_is_string(json_object_get(args, "html")) || raw == NULL ||
            sanitize_compose(raw, &safe, json_object_get(args, "text") == NULL ? &plain : NULL) != 0) {
            json_decref(row.json);
            pav_error_set(err, "bad_args", "draft html is invalid", 0);
            return -1;
        }
        json_object_set_new(row.json, "html", json_string(safe));
        {
            CidFill fill;

            memset(&fill, 0, sizeof(fill));
            fill.draft = row.json;
            if (pav_db_call(cid_fill_job, &fill) != 0) {
                free(safe);
                free(plain);
                json_decref(row.json);
                pav_error_set(err, "internal", "cannot attach signature images", 0);
                return -1;
            }
        }
        {
            char *mapped = NULL;

            if (pav_mime_map_blobs(safe, json_object_get(row.json, "attachments"), &mapped) != 0) {
                free(safe);
                free(plain);
                json_decref(row.json);
                pav_error_set(err, "internal", "cannot map draft images", 0);
                return -1;
            }
            json_object_set_new(row.json, "html", json_string(mapped));
            free(mapped);
        }
        if (plain != NULL) {
            json_object_set_new(row.json, "text", json_string(plain));
        }
        free(safe);
        free(plain);
    }
    if (json_is_string(json_object_get(args, "identityId"))) {
        json_object_set(row.json, "identityId", json_object_get(args, "identityId"));
    }
    json_object_set_new(row.json, "updatedMs", json_integer(pav_now_ms()));
    memset(&save, 0, sizeof(save));
    snprintf(save.id, sizeof(save.id), "%s", row.id);
    snprintf(save.ra_id, sizeof(save.ra_id), "%s", row.ra_id);
    snprintf(save.server_email_id, sizeof(save.server_email_id), "%s", row.server_email_id);
    save.json = row.json;
    save.updated = pav_now_ms();
    save.saved_server = 0;
    if (pav_db_call(save_local_job, &save) != 0) {
        json_decref(row.json);
        pav_error_set(err, "internal", "cannot store draft", 0);
        return -1;
    }
    server = json_is_true(json_object_get(args, "server"));
    if (server) {
        payload = json_object();
        if (payload == NULL || json_object_set_new(payload, "draftId", json_string(row.id)) != 0 ||
            pav_op_enqueue(row.ra_id, "draft.save", payload, 0, &op_id) != 0) {
            json_decref(payload);
            json_decref(row.json);
            pav_error_set(err, "internal", "cannot queue draft save", 0);
            return -1;
        }
        json_decref(payload);
    }
    *data = draft_reply(row.id, row.ra_id, row.json, row.server_email_id);
    json_decref(row.json);
    return *data != NULL ? 0 : -1;
}

typedef struct DropLocal {
    char id[ID_MAX];
    char ra_id[RA_MAX];
    char email_id[ID_MAX];
} DropLocal;

static int drop_local_job(void *ctx, sqlite3 *db) {
    DropLocal *job = ctx;
    sqlite3_stmt *stmt = NULL;

    if (sqlite3_prepare_v2(db, "DELETE FROM draft_local WHERE id = ?", -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, job->id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        return -1;
    }
    sqlite3_finalize(stmt);
    if (job->email_id[0] != '\0') {
        if (sqlite3_prepare_v2(db, "DELETE FROM email WHERE ra_id = ? AND id = ?", -1, &stmt, NULL) != SQLITE_OK) {
            return -1;
        }
        sqlite3_bind_text(stmt, 1, job->ra_id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, job->email_id, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) != SQLITE_DONE) {
            sqlite3_finalize(stmt);
            return -1;
        }
        sqlite3_finalize(stmt);
    }
    if (strcmp(job->email_id, job->id) != 0) {
        if (sqlite3_prepare_v2(db, "DELETE FROM email WHERE ra_id = ? AND id = ?", -1, &stmt, NULL) != SQLITE_OK) {
            return -1;
        }
        sqlite3_bind_text(stmt, 1, job->ra_id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, job->id, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) != SQLITE_DONE) {
            sqlite3_finalize(stmt);
            return -1;
        }
        sqlite3_finalize(stmt);
    }
    return 0;
}

int pav_cmd_draft_discard(json_t *args, json_t **data, PavError *err) {
    static const char *const ok[] = {"id", NULL};
    const char *id = json_string_value(json_object_get(args, "id"));
    DraftRow row;
    json_t *payload;
    int64_t op_id = 0;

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
    memset(&row, 0, sizeof(row));
    snprintf(row.id, sizeof(row.id), "%s", id);
    if (pav_db_call(load_draft_job, &row) != 0) {
        pav_error_set(err, "internal", "cannot read draft", 0);
        return -1;
    }
    if (!row.found) {
        pav_error_set(err, "not_found", "draft is missing", 0);
        return -1;
    }
    payload = json_object();
    if (payload == NULL || json_object_set_new(payload, "draftId", json_string(row.id)) != 0 ||
        json_object_set_new(payload, "emailId",
                            json_string(row.server_email_id[0] != '\0' ? row.server_email_id : row.id)) != 0 ||
        pav_op_enqueue(row.ra_id, "draft.destroy", payload, 0, &op_id) != 0) {
        json_decref(payload);
        json_decref(row.json);
        pav_error_set(err, "internal", "cannot queue draft discard", 0);
        return -1;
    }
    json_decref(payload);
    json_decref(row.json);
    *data = json_object();
    if (*data == NULL || json_object_set_new(*data, "opId", json_integer(op_id)) != 0) {
        json_decref(*data);
        *data = NULL;
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    return 0;
}

static int apply_save(sqlite3 *db, const char *ra_id, json_t *payload, json_t **undo_out) {
    const char *draft_id = json_string_value(json_object_get(payload, "draftId"));
    DraftRow row;
    const char *email_id;

    *undo_out = json_object();
    if (*undo_out == NULL || draft_id == NULL) {
        return -1;
    }
    memset(&row, 0, sizeof(row));
    snprintf(row.id, sizeof(row.id), "%s", draft_id);
    if (load_draft_job(&row, db) != 0 || !row.found) {
        json_decref(row.json);
        return row.found ? -1 : 1;
    }
    email_id = row.server_email_id[0] != '\0' ? row.server_email_id : row.id;
    json_object_set_new(*undo_out, "draftId", json_string(row.id));
    json_object_set_new(*undo_out, "serverEmailId", json_string(row.server_email_id));
    if (upsert_local_email(db, ra_id, email_id, row.json, NULL) != 0) {
        json_decref(row.json);
        return -1;
    }
    json_decref(row.json);
    return 0;
}

static int apply_destroy(sqlite3 *db, const char *ra_id, json_t *payload, json_t **undo_out) {
    const char *draft_id = json_string_value(json_object_get(payload, "draftId"));
    DraftRow row;
    DropLocal drop;

    *undo_out = json_object();
    if (*undo_out == NULL || draft_id == NULL) {
        return -1;
    }
    memset(&row, 0, sizeof(row));
    snprintf(row.id, sizeof(row.id), "%s", draft_id);
    if (load_draft_job(&row, db) != 0) {
        return -1;
    }
    json_object_set_new(*undo_out, "draftId", json_string(draft_id));
    json_object_set_new(*undo_out, "raId", json_string(ra_id));
    json_object_set_new(*undo_out, "emailId",
                        json_string(row.server_email_id[0] != '\0' ? row.server_email_id : draft_id));
    if (row.json != NULL) {
        json_object_set(*undo_out, "json", row.json);
    }
    memset(&drop, 0, sizeof(drop));
    snprintf(drop.id, sizeof(drop.id), "%s", draft_id);
    snprintf(drop.ra_id, sizeof(drop.ra_id), "%s", ra_id);
    snprintf(drop.email_id, sizeof(drop.email_id), "%s",
             row.server_email_id[0] != '\0' ? row.server_email_id : draft_id);
    json_decref(row.json);
    return drop_local_job(&drop, db);
}

static int upload_draft_blobs(DraftRow *row);

static int build_save(const char *jmap_account_id, const char *if_in_state, json_t *payload, json_t **method_calls) {
    const char *draft_id = json_string_value(json_object_get(payload, "draftId"));
    DraftRow row;
    IdentPick ident;
    json_t *args = json_object();
    json_t *create = json_object();
    json_t *email = json_object();
    json_t *mailbox_ids = json_object();
    json_t *keywords = json_object();
    json_t *from = json_array();
    json_t *one = json_object();
    json_t *body_values = json_object();
    json_t *body = json_object();
    json_t *text_body = json_array();
    json_t *part = json_object();
    json_t *destroy = json_array();
    json_t *calls = json_array();
    json_t *call = json_array();
    char mailbox[ID_MAX];
    const char *text;
    PavDbRead *read = NULL;
    sqlite3 *db;

    *method_calls = NULL;
    if (draft_id == NULL || args == NULL || create == NULL || email == NULL || mailbox_ids == NULL || keywords == NULL ||
        from == NULL || one == NULL || body_values == NULL || body == NULL || text_body == NULL || part == NULL ||
        destroy == NULL || calls == NULL || call == NULL) {
        goto fail;
    }
    memset(&row, 0, sizeof(row));
    snprintf(row.id, sizeof(row.id), "%s", draft_id);
    if (pav_db_call(load_draft_job, &row) != 0 || !row.found) {
        json_decref(row.json);
        goto fail;
    }
    if (upload_draft_blobs(&row) != 0) {
        json_decref(row.json);
        goto fail;
    }
    if (pav_db_read_begin(&read) != 0) {
        json_decref(row.json);
        goto fail;
    }
    db = pav_db_read_handle(read);
    if (drafts_mailbox(db, row.ra_id, mailbox, sizeof(mailbox)) != 0) {
        pav_db_read_end(read);
        json_decref(row.json);
        goto fail;
    }
    memset(&ident, 0, sizeof(ident));
    snprintf(ident.ra_id, sizeof(ident.ra_id), "%s", row.ra_id);
    if (json_is_string(json_object_get(row.json, "identityId"))) {
        snprintf(ident.id, sizeof(ident.id), "%s", json_string_value(json_object_get(row.json, "identityId")));
    }
    (void)pick_ident_job(&ident, db);
    pav_db_read_end(read);
    text = json_string_value(json_object_get(row.json, "text"));
    json_object_set_new(args, "accountId", json_string(jmap_account_id));
    if (if_in_state != NULL && if_in_state[0] != '\0') {
        json_object_set_new(args, "ifInState", json_string(if_in_state));
    }
    json_object_set_new(mailbox_ids, mailbox, json_true());
    json_object_set_new(keywords, "$draft", json_true());
    json_object_set_new(keywords, "$seen", json_true());
    json_object_set_new(one, "name", json_string(ident.name));
    json_object_set_new(one, "email", json_string(ident.email));
    json_array_append_new(from, one);
    json_object_set_new(email, "mailboxIds", mailbox_ids);
    json_object_set_new(email, "keywords", keywords);
    json_object_set_new(email, "from", from);
    json_object_set(email, "to", json_object_get(row.json, "to"));
    json_object_set(email, "cc", json_object_get(row.json, "cc"));
    json_object_set(email, "bcc", json_object_get(row.json, "bcc"));
    if (json_is_array(json_object_get(row.json, "replyTo")) && json_array_size(json_object_get(row.json, "replyTo")) > 0) {
        json_object_set(email, "replyTo", json_object_get(row.json, "replyTo"));
    }
    json_object_set(email, "subject", json_object_get(row.json, "subject"));
    if (json_is_string(json_object_get(row.json, "inReplyTo"))) {
        json_t *irt = json_array();

        json_array_append(irt, json_object_get(row.json, "inReplyTo"));
        json_object_set_new(email, "inReplyTo", irt);
    }
    if (json_is_array(json_object_get(row.json, "references"))) {
        json_object_set(email, "references", json_object_get(row.json, "references"));
    }
    {
        char *joined_text = NULL;

        if (pav_draft_join_quote(text, json_string_value(json_object_get(row.json, "quoteText")), &joined_text) != 0) {
            json_decref(row.json);
            goto fail;
        }
        json_object_set_new(body, "value", json_string(joined_text));
        free(joined_text);
    }
    json_object_set_new(body_values, "body", body);
    json_object_set_new(part, "partId", json_string("body"));
    json_object_set_new(part, "type", json_string("text/plain"));
    json_array_append_new(text_body, part);
    json_object_set_new(email, "bodyValues", body_values);
    json_object_set_new(email, "textBody", text_body);
    {
        const char *html = json_string_value(json_object_get(row.json, "html"));
        const char *quote_html = json_string_value(json_object_get(row.json, "quoteHtml"));
        json_t *attachments = json_object_get(row.json, "attachments");
        char *joined_html = NULL;

        if (pav_draft_join_html(html, quote_html, &joined_html) != 0) {
            json_decref(row.json);
            goto fail;
        }
        html = joined_html;
        if (html != NULL && html[0] != '\0') {
            json_t *html_body = json_array();
            json_t *html_part = json_object();
            json_t *html_val = json_object();

            json_object_set_new(html_val, "value", json_string(html));
            json_object_set_new(body_values, "html", html_val);
            json_object_set_new(html_part, "partId", json_string("html"));
            json_object_set_new(html_part, "type", json_string("text/html"));
            json_array_append_new(html_body, html_part);
            json_object_set_new(email, "htmlBody", html_body);
        }
        if (json_is_array(attachments) && json_array_size(attachments) > 0) {
            json_t *list = json_array();
            size_t i;

            for (i = 0; i < json_array_size(attachments); i++) {
                json_t *src = json_array_get(attachments, i);
                json_t *one_att = json_object();
                const char *blob = json_string_value(json_object_get(src, "serverBlobId"));
                const char *cid = json_string_value(json_object_get(src, "cid"));

                if (blob == NULL || blob[0] == '\0') {
                    json_decref(one_att);
                    continue;
                }
                json_object_set_new(one_att, "blobId", json_string(blob));
                json_object_set_new(one_att, "type",
                                    json_string(json_string_value(json_object_get(src, "mime")) != NULL
                                                    ? json_string_value(json_object_get(src, "mime"))
                                                    : "application/octet-stream"));
                json_object_set_new(one_att, "name",
                                    json_string(json_string_value(json_object_get(src, "name")) != NULL
                                                    ? json_string_value(json_object_get(src, "name"))
                                                    : "attachment"));
                json_object_set_new(one_att, "disposition",
                                    json_string(json_is_true(json_object_get(src, "inline")) ? "inline" : "attachment"));
                if (cid != NULL && cid[0] != '\0') {
                    json_object_set_new(one_att, "cid", json_string(cid));
                }
                json_array_append_new(list, one_att);
            }
            json_object_set_new(email, "attachments", list);
        }
        free(joined_html);
    }
    json_object_set_new(create, draft_id, email);
    json_object_set_new(args, "create", create);
    if (row.server_email_id[0] != '\0') {
        json_array_append_new(destroy, json_string(row.server_email_id));
        json_object_set_new(args, "destroy", destroy);
    } else {
        json_decref(destroy);
    }
    json_array_append_new(call, json_string("Email/set"));
    json_array_append_new(call, args);
    json_array_append_new(call, json_string("d"));
    json_array_append_new(calls, call);
    json_decref(row.json);
    *method_calls = calls;
    return 0;
fail:
    json_decref(args);
    json_decref(create);
    json_decref(email);
    json_decref(mailbox_ids);
    json_decref(keywords);
    json_decref(from);
    json_decref(one);
    json_decref(body_values);
    json_decref(body);
    json_decref(text_body);
    json_decref(part);
    json_decref(destroy);
    json_decref(calls);
    json_decref(call);
    return -1;
}

static int build_destroy_op(const char *jmap_account_id, const char *if_in_state, json_t *payload,
                            json_t **method_calls) {
    const char *email_id = json_string_value(json_object_get(payload, "emailId"));
    json_t *args = json_object();
    json_t *destroy = json_array();
    json_t *calls = json_array();
    json_t *call = json_array();

    *method_calls = NULL;
    if (email_id == NULL || args == NULL || destroy == NULL || calls == NULL || call == NULL) {
        json_decref(args);
        json_decref(destroy);
        json_decref(calls);
        json_decref(call);
        return -1;
    }
    json_object_set_new(args, "accountId", json_string(jmap_account_id));
    if (if_in_state != NULL && if_in_state[0] != '\0') {
        json_object_set_new(args, "ifInState", json_string(if_in_state));
    }
    json_array_append_new(destroy, json_string(email_id));
    json_object_set_new(args, "destroy", destroy);
    json_array_append_new(call, json_string("Email/set"));
    json_array_append_new(call, args);
    json_array_append_new(call, json_string("x"));
    json_array_append_new(calls, call);
    *method_calls = calls;
    return 0;
}

typedef struct CreatedJob {
    char draft_id[ID_MAX];
    char ra_id[RA_MAX];
    char new_id[ID_MAX];
    char old_id[ID_MAX];
} CreatedJob;

static int created_job(void *ctx, sqlite3 *db) {
    CreatedJob *job = ctx;
    sqlite3_stmt *stmt = NULL;
    DraftRow row;
    SaveLocal save;

    memset(&row, 0, sizeof(row));
    snprintf(row.id, sizeof(row.id), "%s", job->draft_id);
    if (load_draft_job(&row, db) != 0 || !row.found) {
        json_decref(row.json);
        return -1;
    }
    snprintf(job->old_id, sizeof(job->old_id), "%s",
             row.server_email_id[0] != '\0' ? row.server_email_id : row.id);
    memset(&save, 0, sizeof(save));
    snprintf(save.id, sizeof(save.id), "%s", row.id);
    snprintf(save.ra_id, sizeof(save.ra_id), "%s", row.ra_id);
    snprintf(save.server_email_id, sizeof(save.server_email_id), "%s", job->new_id);
    save.json = row.json;
    save.updated = pav_now_ms();
    save.saved_server = 1;
    if (save_local_job(&save, db) != 0) {
        json_decref(row.json);
        return -1;
    }
    if (strcmp(job->old_id, job->new_id) != 0) {
        if (sqlite3_prepare_v2(db, "DELETE FROM email WHERE ra_id = ? AND id = ?", -1, &stmt, NULL) != SQLITE_OK) {
            json_decref(row.json);
            return -1;
        }
        sqlite3_bind_text(stmt, 1, row.ra_id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, job->old_id, -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
    json_decref(row.json);
    return 0;
}

static int store_email_state(sqlite3 *db, const char *ra_id, const json_t *response) {
    const char *new_state = json_string_value(json_object_get((json_t *)response, "newState"));
    sqlite3_stmt *stmt = NULL;

    if (new_state == NULL || new_state[0] == '\0') {
        return 0;
    }
    if (pav_db_prepare(db, "draft.email_state",
                       "INSERT INTO sync_state (ra_id, type, state, updated) VALUES (?, 'Email', ?, ?) "
                       "ON CONFLICT(ra_id, type) DO UPDATE SET state = excluded.state, updated = excluded.updated",
                       &stmt) != 0 ||
        pav_db_bind_text(stmt, 1, ra_id) != 0 || pav_db_bind_text(stmt, 2, new_state) != 0 ||
        pav_db_bind_int64(stmt, 3, pav_now_ms()) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
        return -1;
    }
    return 0;
}

static int result_save(sqlite3 *db, const char *ra_id, json_t *payload, const json_t *response, int *meaningful) {
    const char *draft_id = json_string_value(json_object_get(payload, "draftId"));
    const json_t *created = json_object_get(response, "created");
    const json_t *row = (draft_id != NULL && json_is_object(created)) ? json_object_get(created, draft_id) : NULL;
    const char *sid = row != NULL ? json_string_value(json_object_get(row, "id")) : NULL;
    CreatedJob job;

    *meaningful = 1;
    if (draft_id == NULL || sid == NULL) {
        return -1;
    }
    memset(&job, 0, sizeof(job));
    snprintf(job.draft_id, sizeof(job.draft_id), "%s", draft_id);
    snprintf(job.ra_id, sizeof(job.ra_id), "%s", ra_id);
    snprintf(job.new_id, sizeof(job.new_id), "%s", sid);
    if (created_job(&job, db) != 0) {
        return -1;
    }
    return store_email_state(db, ra_id, response);
}

static int result_destroy(sqlite3 *db, const char *ra_id, json_t *payload, const json_t *response, int *meaningful) {
    (void)payload;
    *meaningful = 1;
    return store_email_state(db, ra_id, response);
}

int pav_draft_undo_destroy(sqlite3 *db, const char *ra_id, json_t *undo) {
    SaveLocal save;
    const char *draft_id = json_string_value(json_object_get(undo, "draftId"));
    json_t *draft = json_object_get(undo, "json");
    const char *email_id = json_string_value(json_object_get(undo, "emailId"));

    if (draft_id == NULL || !json_is_object(draft)) {
        return -1;
    }
    memset(&save, 0, sizeof(save));
    snprintf(save.id, sizeof(save.id), "%s", draft_id);
    snprintf(save.ra_id, sizeof(save.ra_id), "%s", ra_id);
    if (email_id != NULL) {
        snprintf(save.server_email_id, sizeof(save.server_email_id), "%s", email_id);
    }
    save.json = draft;
    save.updated = pav_now_ms();
    return save_local_job(&save, db);
}

int pav_cmd_html_sanitize(json_t *args, json_t **data, PavError *err) {
    static const char *const ok[] = {"html", "text", NULL};
    const char *html;
    const char *plain;
    char *safe = NULL;
    char *text = NULL;
    const char *owned_html = NULL;
    const char *owned_text = NULL;
    int words = 0;
    int grade = -1;
    json_t *out;
    json_t *grade_json;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (!ready(err) || unknown_keys(args, ok, err) != 0) {
        return -1;
    }
    html = json_string_value(json_object_get(args, "html"));
    plain = json_string_value(json_object_get(args, "text"));
    if (html == NULL && plain == NULL) {
        pav_error_set(err, "bad_args", "html is required", 0);
        return -1;
    }
    if (html != NULL) {
        if (sanitize_compose(html, &safe, &text) != 0) {
            pav_error_set(err, "internal", "cannot sanitize html", 0);
            return -1;
        }
        owned_html = safe;
        owned_text = text != NULL ? text : "";
    } else {
        owned_html = "";
        owned_text = plain;
    }
    if (pav_text_stats(owned_text, &words, &grade) != 0) {
        words = 0;
        grade = -1;
    }
    grade_json = grade >= 1 ? json_integer(grade) : json_null();
    out = json_object();
    if (out == NULL || grade_json == NULL ||
        json_object_set_new(out, "html", json_string(owned_html)) != 0 ||
        json_object_set_new(out, "text", json_string(owned_text)) != 0 ||
        json_object_set_new(out, "wordCount", json_integer(words > 0 ? words : 0)) != 0) {
        json_decref(out);
        json_decref(grade_json);
        free(safe);
        free(text);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    if (json_object_set_new(out, "readingGrade", grade_json) != 0) {
        json_decref(out);
        json_decref(grade_json);
        free(safe);
        free(text);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    free(safe);
    free(text);
    *data = out;
    return 0;
}

static const char *base_name(const char *path) {
    const char *slash;
    const char *bslash;

    if (path == NULL) {
        return "attachment";
    }
    slash = strrchr(path, '/');
    bslash = strrchr(path, '\\');
    if (bslash != NULL && (slash == NULL || bslash > slash)) {
        slash = bslash;
    }
    return slash != NULL && slash[1] != '\0' ? slash + 1 : path;
}

static const char *mime_of_name(const char *name) {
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
    if (strcmp(dot, ".pdf") == 0) {
        return "application/pdf";
    }
    if (strcmp(dot, ".eml") == 0) {
        return "message/rfc822";
    }
    if (strcmp(dot, ".txt") == 0) {
        return "text/plain";
    }
    return "application/octet-stream";
}

static int copy_file(const char *src, const char *dst) {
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

static int store_attach_file(const char *path, char *hash, size_t hash_n, int64_t *size_out) {
    PavConfigLoad *load = pav_core_load();
    const PavPlatform *platform = pav_platform();
    char dir[4096];
    char tmp[4096];
    struct stat st;
    int n;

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
    n = snprintf(tmp, sizeof(tmp), "%s/in-%lld.bin", dir, (long long)pav_now_ms());
    if (n < 0 || (size_t)n >= sizeof(tmp) || pav_path_join(tmp, sizeof(tmp), dir, "incoming.bin") != 0) {
        /* pav_path_join overwrites tmp; keep a unique name. */
    }
    {
        char name[64];

        snprintf(name, sizeof(name), "in-%lld.bin", (long long)pav_now_ms());
        if (pav_path_join(tmp, sizeof(tmp), dir, name) != 0) {
            return -1;
        }
    }
    if (copy_file(path, tmp) != 0 || pav_icon_sha256_file(tmp, hash) != 0 || pav_blob_shared_take(hash, tmp) != 0) {
        remove(tmp);
        return -1;
    }
    if (size_out != NULL) {
        *size_out = (int64_t)st.st_size;
    }
    return 0;
}

static int append_attachment(json_t *draft, const char *path, int inline_part) {
    json_t *attachments = json_object_get(draft, "attachments");
    json_t *row;
    char hash[65];
    char id[64];
    char cid[96];
    int64_t size = 0;
    const char *name;
    static unsigned seq;

    if (!json_is_array(attachments)) {
        attachments = json_array();
        json_object_set_new(draft, "attachments", attachments);
    }
    if (store_attach_file(path, hash, sizeof(hash), &size) != 0) {
        return -1;
    }
    seq++;
    snprintf(id, sizeof(id), "att-%u", seq);
    name = base_name(path);
    row = json_object();
    if (row == NULL) {
        return -1;
    }
    json_object_set_new(row, "id", json_string(id));
    json_object_set_new(row, "name", json_string(name));
    json_object_set_new(row, "mime", json_string(mime_of_name(name)));
    json_object_set_new(row, "size", json_integer(size));
    json_object_set_new(row, "hash", json_string(hash));
    json_object_set_new(row, "inline", inline_part ? json_true() : json_false());
    if (inline_part) {
        snprintf(cid, sizeof(cid), "pav-%s@pavillion", hash);
        json_object_set_new(row, "cid", json_string(cid));
    }
    return json_array_append_new(attachments, row);
}

int pav_draft_add_part(json_t *draft, const char *hash, const char *name, const char *mime, int64_t size, int inline_part,
                       const char *cid) {
    json_t *attachments;
    json_t *row;
    char id[64];
    size_t i;

    if (draft == NULL || hash == NULL || hash[0] == '\0' || !pav_blob_shared_exists(hash)) {
        return -1;
    }
    if (inline_part && (cid == NULL || cid[0] == '\0')) {
        return -1;
    }
    attachments = json_object_get(draft, "attachments");
    if (!json_is_array(attachments)) {
        attachments = json_array();
        json_object_set_new(draft, "attachments", attachments);
    }
    if (inline_part) {
        for (i = 0; i < json_array_size(attachments); i++) {
            const char *have = json_string_value(json_object_get(json_array_get(attachments, i), "cid"));

            if (have != NULL && strcmp(have, cid) == 0) {
                return 0;
            }
        }
    }
    g_seq++;
    snprintf(id, sizeof(id), "att-%u", g_seq);
    row = json_object();
    if (row == NULL) {
        return -1;
    }
    json_object_set_new(row, "id", json_string(id));
    json_object_set_new(row, "name", json_string(name != NULL && name[0] != '\0' ? name : "attachment"));
    json_object_set_new(row, "mime", json_string(mime != NULL && mime[0] != '\0' ? mime : "application/octet-stream"));
    json_object_set_new(row, "size", json_integer(size));
    json_object_set_new(row, "hash", json_string(hash));
    json_object_set_new(row, "inline", inline_part ? json_true() : json_false());
    if (inline_part) {
        json_object_set_new(row, "cid", json_string(cid));
    }
    return json_array_append_new(attachments, row);
}

int pav_cmd_draft_attach(json_t *args, json_t **data, PavError *err) {
    static const char *const ok[] = {"draftId", "path", "inline", NULL};
    const char *draft_id = json_string_value(json_object_get(args, "draftId"));
    const char *path = json_string_value(json_object_get(args, "path"));
    DraftRow row;
    SaveLocal save;
    int inline_part;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (!ready(err) || unknown_keys(args, ok, err) != 0) {
        return -1;
    }
    if (draft_id == NULL || draft_id[0] == '\0' || path == NULL || !pav_path_is_absolute(path) ||
        !json_is_boolean(json_object_get(args, "inline"))) {
        pav_error_set(err, "bad_args", "draftId, path, and inline are required", 0);
        return -1;
    }
    inline_part = json_is_true(json_object_get(args, "inline"));
    memset(&row, 0, sizeof(row));
    snprintf(row.id, sizeof(row.id), "%s", draft_id);
    if (pav_db_call(load_draft_job, &row) != 0) {
        pav_error_set(err, "internal", "cannot read draft", 0);
        return -1;
    }
    if (!row.found) {
        pav_error_set(err, "not_found", "draft is missing", 0);
        return -1;
    }
    if (append_attachment(row.json, path, inline_part) != 0) {
        json_decref(row.json);
        pav_error_set(err, "bad_args", "cannot copy that file", 0);
        return -1;
    }
    memset(&save, 0, sizeof(save));
    snprintf(save.id, sizeof(save.id), "%s", row.id);
    snprintf(save.ra_id, sizeof(save.ra_id), "%s", row.ra_id);
    snprintf(save.server_email_id, sizeof(save.server_email_id), "%s", row.server_email_id);
    save.json = row.json;
    save.updated = pav_now_ms();
    if (pav_db_call(save_local_job, &save) != 0) {
        json_decref(row.json);
        pav_error_set(err, "internal", "cannot store draft", 0);
        return -1;
    }
    *data = draft_reply(row.id, row.ra_id, row.json, row.server_email_id);
    json_decref(row.json);
    return *data != NULL ? 0 : -1;
}

int pav_cmd_draft_detach(json_t *args, json_t **data, PavError *err) {
    static const char *const ok[] = {"draftId", "id", NULL};
    const char *draft_id = json_string_value(json_object_get(args, "draftId"));
    const char *id = json_string_value(json_object_get(args, "id"));
    DraftRow row;
    SaveLocal save;
    json_t *attachments;
    json_t *next;
    size_t i;
    int found = 0;

    if (data == NULL) {
        pav_error_set(err, "internal", "missing data", 0);
        return -1;
    }
    *data = NULL;
    if (!ready(err) || unknown_keys(args, ok, err) != 0) {
        return -1;
    }
    if (draft_id == NULL || draft_id[0] == '\0' || id == NULL || id[0] == '\0') {
        pav_error_set(err, "bad_args", "draftId and id are required", 0);
        return -1;
    }
    memset(&row, 0, sizeof(row));
    snprintf(row.id, sizeof(row.id), "%s", draft_id);
    if (pav_db_call(load_draft_job, &row) != 0) {
        pav_error_set(err, "internal", "cannot read draft", 0);
        return -1;
    }
    if (!row.found) {
        pav_error_set(err, "not_found", "draft is missing", 0);
        return -1;
    }
    attachments = json_object_get(row.json, "attachments");
    next = json_array();
    if (json_is_array(attachments) && next != NULL) {
        for (i = 0; i < json_array_size(attachments); i++) {
            json_t *one = json_array_get(attachments, i);
            const char *aid = json_string_value(json_object_get(one, "id"));

            if (aid != NULL && strcmp(aid, id) == 0) {
                found = 1;
                continue;
            }
            json_array_append(next, one);
        }
    }
    if (!found) {
        json_decref(next);
        json_decref(row.json);
        pav_error_set(err, "not_found", "attachment is missing", 0);
        return -1;
    }
    json_object_set_new(row.json, "attachments", next);
    memset(&save, 0, sizeof(save));
    snprintf(save.id, sizeof(save.id), "%s", row.id);
    snprintf(save.ra_id, sizeof(save.ra_id), "%s", row.ra_id);
    snprintf(save.server_email_id, sizeof(save.server_email_id), "%s", row.server_email_id);
    save.json = row.json;
    save.updated = pav_now_ms();
    if (pav_db_call(save_local_job, &save) != 0) {
        json_decref(row.json);
        pav_error_set(err, "internal", "cannot store draft", 0);
        return -1;
    }
    *data = draft_reply(row.id, row.ra_id, row.json, row.server_email_id);
    json_decref(row.json);
    return *data != NULL ? 0 : -1;
}

int pav_cmd_draft_mime(json_t *args, json_t **data, PavError *err) {
    static const char *const ok[] = {"id", NULL};
    const char *id = json_string_value(json_object_get(args, "id"));
    DraftRow row;
    IdentPick ident;
    PavConfigLoad *load = pav_core_load();
    PavDbRead *read = NULL;
    char dir[4096];
    char path[4096];
    char name[160];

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
    memset(&row, 0, sizeof(row));
    snprintf(row.id, sizeof(row.id), "%s", id);
    if (pav_db_call(load_draft_job, &row) != 0) {
        pav_error_set(err, "internal", "cannot read draft", 0);
        return -1;
    }
    if (!row.found) {
        pav_error_set(err, "not_found", "draft is missing", 0);
        return -1;
    }
    if (load == NULL || load->profile == NULL ||
        pav_path_join(dir, sizeof(dir), load->profile->resolved_cache, "mime") != 0 ||
        pav_platform()->mkdir_private(dir) != 0) {
        json_decref(row.json);
        pav_error_set(err, "internal", "cannot write mime", 0);
        return -1;
    }
    snprintf(name, sizeof(name), "%s.eml", row.id);
    if (pav_path_join(path, sizeof(path), dir, name) != 0) {
        json_decref(row.json);
        pav_error_set(err, "internal", "cannot write mime", 0);
        return -1;
    }
    memset(&ident, 0, sizeof(ident));
    snprintf(ident.ra_id, sizeof(ident.ra_id), "%s", row.ra_id);
    if (json_is_string(json_object_get(row.json, "identityId"))) {
        snprintf(ident.id, sizeof(ident.id), "%s", json_string_value(json_object_get(row.json, "identityId")));
    }
    if (pav_db_read_begin(&read) == 0) {
        (void)pick_ident_job(&ident, pav_db_read_handle(read));
        pav_db_read_end(read);
    }
    if (pav_mime_build_draft(row.json, ident.name, ident.email, path) != 0) {
        json_decref(row.json);
        pav_error_set(err, "internal", "cannot build mime", 0);
        return -1;
    }
    json_decref(row.json);
    *data = json_pack("{s:s}", "path", path);
    return *data != NULL ? 0 : -1;
}

typedef struct WaitUp {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int done;
    int status;
    char *body;
} WaitUp;

static void up_done(PavReq *req, void *user) {
    WaitUp *wait = user;

    pthread_mutex_lock(&wait->mu);
    wait->status = req->status_code;
    wait->body = req->body_out;
    req->body_out = NULL;
    wait->done = 1;
    pthread_cond_signal(&wait->cv);
    pthread_mutex_unlock(&wait->mu);
}

static int upload_one(const char *url, const char *account_id, const char *keyring, const char *username,
                      const char *auth, const char *ca, const char *path, const char *mime, char *blob, size_t blob_n) {
    PavReq req;
    WaitUp wait;
    json_t *root;
    json_error_t jerr;
    const char *id;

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
    req.upload_path = path;
    req.headers = json_pack("{s:s}", "Content-Type", mime != NULL && mime[0] != '\0' ? mime : "application/octet-stream");
    req.on_done = up_done;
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
    if (wait.status < 200 || wait.status >= 300 || wait.body == NULL) {
        pav_net_free(wait.body);
        return -1;
    }
    root = json_loads(wait.body, 0, &jerr);
    pav_net_free(wait.body);
    id = json_string_value(json_object_get(root, "blobId"));
    if (id == NULL || strlen(id) + 1 > blob_n) {
        json_decref(root);
        return -1;
    }
    memcpy(blob, id, strlen(id) + 1);
    json_decref(root);
    return 0;
}

static int expand_account(const char *templ, const char *account, char *out, size_t n) {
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

static int upload_draft_blobs(DraftRow *row) {
    PavConfigLoad *load = pav_core_load();
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    json_t *attachments;
    json_t *session = NULL;
    json_error_t jerr;
    PavJmapSession sess;
    char account_id[64];
    char jmap_id[128];
    char upload[2048];
    char keyring[192];
    char username[256];
    char auth[32];
    char ca[1024];
    char *session_json = NULL;
    const char *slash;
    json_t *accounts;
    size_t i;
    int changed = 0;

    attachments = json_object_get(row->json, "attachments");
    if (!json_is_array(attachments) || json_array_size(attachments) == 0) {
        return 0;
    }
    if (load == NULL || load->profile == NULL) {
        return -1;
    }
    slash = strchr(row->ra_id, '/');
    if (slash == NULL) {
        return -1;
    }
    memcpy(account_id, row->ra_id, (size_t)(slash - row->ra_id));
    account_id[slash - row->ra_id] = '\0';
    snprintf(jmap_id, sizeof(jmap_id), "%s", slash + 1);
    snprintf(keyring, sizeof(keyring), "%s/%s", load->profile->id, account_id);
    username[0] = '\0';
    snprintf(auth, sizeof(auth), "basic");
    ca[0] = '\0';
    accounts = json_object_get((json_t *)load->profile->doc, "accounts");
    if (json_is_array(accounts)) {
        for (i = 0; i < json_array_size(accounts); i++) {
            json_t *acct = json_array_get(accounts, i);
            const char *id = json_string_value(json_object_get(acct, "id"));
            const char *a;
            const char *ca_path;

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
            ca_path = pav_account_ca_path(acct);
            if (ca_path != NULL && ca_path[0] != '\0') {
                snprintf(ca, sizeof(ca), "%s", ca_path);
            }
            break;
        }
    }
    if (pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "draft.session",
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
    if (expand_account(sess.upload_url, jmap_id, upload, sizeof(upload)) != 0) {
        pav_jmap_session_free(&sess);
        return -1;
    }
    pav_jmap_session_free(&sess);
    (void)session;
    (void)jerr;
    for (i = 0; i < json_array_size(attachments); i++) {
        json_t *one = json_array_get(attachments, i);
        const char *have = json_string_value(json_object_get(one, "serverBlobId"));
        const char *hash = json_string_value(json_object_get(one, "hash"));
        const char *mime = json_string_value(json_object_get(one, "mime"));
        char path[4096];
        char blob[256];

        if (have != NULL && have[0] != '\0') {
            continue;
        }
        if (hash == NULL || pav_blob_shared_path(hash, path, sizeof(path)) != 0) {
            return -1;
        }
        if (upload_one(upload, account_id, keyring, username, auth, ca[0] != '\0' ? ca : NULL, path, mime, blob,
                       sizeof(blob)) != 0) {
            return -1;
        }
        json_object_set_new(one, "serverBlobId", json_string(blob));
        changed = 1;
    }
    if (changed) {
        SaveLocal save;

        memset(&save, 0, sizeof(save));
        snprintf(save.id, sizeof(save.id), "%s", row->id);
        snprintf(save.ra_id, sizeof(save.ra_id), "%s", row->ra_id);
        snprintf(save.server_email_id, sizeof(save.server_email_id), "%s", row->server_email_id);
        save.json = row->json;
        save.updated = pav_now_ms();
        if (pav_db_call(save_local_job, &save) != 0) {
            return -1;
        }
    }
    return 0;
}

int pav_draft_boot(void) {
    if (pav_op_register("draft.save", apply_save, build_save, result_save) != 0 ||
        pav_op_register("draft.destroy", apply_destroy, build_destroy_op, result_destroy) != 0) {
        return -1;
    }
    return 0;
}
