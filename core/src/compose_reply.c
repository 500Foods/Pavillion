/* O-3. Identity match, reply fill, quoting, and recents autocomplete. */

#define _POSIX_C_SOURCE 200809L

#include "pav_compose.h"

#include "pav_blob.h"
#include "pav_body.h"
#include "pav_config.h"
#include "pav_db.h"
#include "pav_draft.h"
#include "pav_icon.h"
#include "pav_mime_build.h"
#include "pav_platform.h"
#include "pav_query.h"
#include "pav_sanitize.h"

#include <ctype.h>
#include <sqlite3.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define RA_MAX 256
#define ID_MAX 128
#define EMAIL_MAX 256
#define NAME_MAX 256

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

static int email_eq(const char *a, const char *b) {
    return a != NULL && b != NULL && strcasecmp(a, b) == 0;
}

static int list_has_email(json_t *list, const char *email) {
    size_t i;

    if (!json_is_array(list) || email == NULL) {
        return 0;
    }
    for (i = 0; i < json_array_size(list); i++) {
        if (email_eq(addr_email(json_array_get(list, i)), email)) {
            return 1;
        }
    }
    return 0;
}

static json_t *addr_obj(const char *name, const char *email) {
    json_t *row = json_object();

    if (row == NULL) {
        return NULL;
    }
    if (json_object_set_new(row, "name", json_string(name != NULL ? name : "")) != 0 ||
        json_object_set_new(row, "email", json_string(email != NULL ? email : "")) != 0) {
        json_decref(row);
        return NULL;
    }
    return row;
}

static int append_addr(json_t *out, const json_t *item) {
    json_t *row = addr_obj(addr_name(item), addr_email(item));

    if (row == NULL) {
        return -1;
    }
    if (json_array_append_new(out, row) != 0) {
        json_decref(row);
        return -1;
    }
    return 0;
}

static int parse_wire(const char *wire, char *ra_id, size_t ra_n, char *email_id, size_t email_n) {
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

static char *read_file_all(const char *path) {
    int64_t size;
    FILE *fp;
    char *buf;
    size_t n = 0;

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
    buf[n] = '\0';
    fclose(fp);
    return buf;
}

static int html_escape(const char *in, char **out) {
    size_t n = 0;
    size_t i;
    char *buf;
    size_t at = 0;

    if (in == NULL) {
        in = "";
    }
    for (i = 0; in[i] != '\0'; i++) {
        if (in[i] == '&' || in[i] == '<' || in[i] == '>' || in[i] == '"') {
            n += 6;
        } else {
            n += 1;
        }
    }
    buf = malloc(n + 1);
    if (buf == NULL) {
        return -1;
    }
    for (i = 0; in[i] != '\0'; i++) {
        if (in[i] == '&') {
            memcpy(buf + at, "&amp;", 5);
            at += 5;
        } else if (in[i] == '<') {
            memcpy(buf + at, "&lt;", 4);
            at += 4;
        } else if (in[i] == '>') {
            memcpy(buf + at, "&gt;", 4);
            at += 4;
        } else if (in[i] == '"') {
            memcpy(buf + at, "&quot;", 6);
            at += 6;
        } else {
            buf[at++] = in[i];
        }
    }
    buf[at] = '\0';
    *out = buf;
    return 0;
}

static int sanitize_quote_html(const char *html, char **out) {
    PavSanitizeOpts opts;
    char *compose = NULL;
    char **links = NULL;
    size_t nlinks = 0;
    int remote = 0;
    int version = 0;
    size_t n;

    *out = NULL;
    n = html != NULL ? strlen(html) : 0;
    memset(&opts, 0, sizeof(opts));
    opts.compose = 1;
    opts.pane_id = "compose";
    if (pav_sanitize(html, n, &opts, &compose, &links, &nlinks, &remote, &version) != 0) {
        pav_sanitize_result_free(compose, links, nlinks);
        return -1;
    }
    pav_sanitize_result_free(NULL, links, nlinks);
    *out = compose;
    return 0;
}

static char *replace_all(const char *in, const char *from, const char *to) {
    size_t from_n;
    size_t to_n;
    size_t n = 0;
    const char *p;
    char *out;
    char *w;

    if (in == NULL || from == NULL || from[0] == '\0' || to == NULL) {
        return in != NULL ? strdup(in) : NULL;
    }
    from_n = strlen(from);
    to_n = strlen(to);
    for (p = in; (p = strstr(p, from)) != NULL; p += from_n) {
        n++;
    }
    out = malloc(strlen(in) + n * (to_n > from_n ? to_n - from_n : 0) + 1);
    if (out == NULL) {
        return NULL;
    }
    w = out;
    p = in;
    while (*p != '\0') {
        if (strncmp(p, from, from_n) == 0) {
            memcpy(w, to, to_n);
            w += to_n;
            p += from_n;
        } else {
            *w++ = *p++;
        }
    }
    *w = '\0';
    return out;
}

static int html_replace(char **html, const char *from, const char *to) {
    char *next = replace_all(*html, from, to);

    if (next == NULL) {
        return -1;
    }
    free(*html);
    *html = next;
    return 0;
}

static int copy_source_parts(sqlite3 *db, json_t *draft, int64_t rowid) {
    sqlite3_stmt *stmt = NULL;

    if (sqlite3_prepare_v2(db,
                           "SELECT IFNULL(name, ''), IFNULL(mime, ''), size, IFNULL(cid, ''), "
                           "IFNULL(disposition, ''), IFNULL(blob_id, ''), IFNULL(part_id, '') "
                           "FROM attachment WHERE email_rowid = ? AND part_id != 'html:done' "
                           "AND part_id != 'html:v2' ORDER BY part_id",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_int64(stmt, 1, rowid);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const char *name = (const char *)sqlite3_column_text(stmt, 0);
        const char *mime = (const char *)sqlite3_column_text(stmt, 1);
        int64_t size = sqlite3_column_int64(stmt, 2);
        const char *cid = (const char *)sqlite3_column_text(stmt, 3);
        const char *disp = (const char *)sqlite3_column_text(stmt, 4);
        const char *hash = (const char *)sqlite3_column_text(stmt, 5);
        const char *part = (const char *)sqlite3_column_text(stmt, 6);
        int inline_part;

        if (part != NULL && strncmp(part, "html:", 5) == 0) {
            continue;
        }
        if (hash == NULL || hash[0] == '\0' || !pav_blob_shared_exists(hash)) {
            continue;
        }
        inline_part = cid != NULL && cid[0] != '\0';
        if (!inline_part && (disp == NULL || strcmp(disp, "attachment") != 0)) {
            continue;
        }
        if (pav_draft_add_part(draft, hash, name, mime, size, inline_part, cid) != 0) {
            sqlite3_finalize(stmt);
            return -1;
        }
    }
    sqlite3_finalize(stmt);
    return 0;
}

static int html_escape_amp(const char *in, char *out, size_t n) {
    size_t at = 0;
    size_t i;

    if (in == NULL || out == NULL || n == 0) {
        return -1;
    }
    for (i = 0; in[i] != '\0'; i++) {
        if (in[i] == '&') {
            if (at + 5 >= n) {
                return -1;
            }
            memcpy(out + at, "&amp;", 5);
            at += 5;
        } else {
            if (at + 1 >= n) {
                return -1;
            }
            out[at++] = in[i];
        }
    }
    out[at] = '\0';
    return 0;
}

static int carry_remote_pictures(json_t *draft, char **html, const PavFetchedRemote *rows, size_t n) {
    size_t i;

    if (html == NULL || *html == NULL || rows == NULL) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        char hash[65];
        char cid[96];
        char src[112];
        char escaped[4104];

        if (rows[i].url == NULL || rows[i].bytes == NULL || rows[i].n == 0) {
            continue;
        }
        if (pav_icon_sha256(rows[i].bytes, rows[i].n, hash) != 0 || pav_blob_shared_write(hash, rows[i].bytes, rows[i].n) != 0) {
            return -1;
        }
        snprintf(cid, sizeof(cid), "pav-%s@pavillion", hash);
        if (pav_draft_add_part(draft, hash, "image", rows[i].mime, (int64_t)rows[i].n, 1, cid) != 0) {
            return -1;
        }
        snprintf(src, sizeof(src), "cid:%s", cid);
        if (html_replace(html, rows[i].url, src) != 0) {
            return -1;
        }
        if (strchr(rows[i].url, '&') != NULL && html_escape_amp(rows[i].url, escaped, sizeof(escaped)) == 0 &&
            html_replace(html, escaped, src) != 0) {
            return -1;
        }
    }
    return 0;
}

int pav_compose_prefetch_remotes(const char *source, PavFetchedRemote **out, size_t *n) {
    char ra_id[RA_MAX];
    char email_id[ID_MAX];
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    int64_t rowid = 0;
    char html_path[4096];
    char san_path[4096];
    char *html = NULL;
    char ca[1024];
    char origin[2048];

    if (out == NULL || n == NULL) {
        return -1;
    }
    *out = NULL;
    *n = 0;
    if (parse_wire(source, ra_id, sizeof(ra_id), email_id, sizeof(email_id)) != 0) {
        return 0;
    }
    if (pav_db_read_begin(&read) != 0) {
        return 0;
    }
    if (sqlite3_prepare_v2(pav_db_read_handle(read),
                           "SELECT e.rowid, b.html_raw_path, b.html_sanitized_path FROM email e "
                           "LEFT JOIN body_cache b ON b.email_rowid = e.rowid WHERE e.ra_id = ? AND e.id = ?",
                           -1, &stmt, NULL) != SQLITE_OK) {
        pav_db_read_end(read);
        return 0;
    }
    sqlite3_bind_text(stmt, 1, ra_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, email_id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        pav_db_read_end(read);
        return 0;
    }
    rowid = sqlite3_column_int64(stmt, 0);
    snprintf(html_path, sizeof(html_path), "%s",
             sqlite3_column_text(stmt, 1) != NULL ? (const char *)sqlite3_column_text(stmt, 1) : "");
    snprintf(san_path, sizeof(san_path), "%s",
             sqlite3_column_text(stmt, 2) != NULL ? (const char *)sqlite3_column_text(stmt, 2) : "");
    sqlite3_finalize(stmt);
    pav_db_read_end(read);
    html = read_file_all(html_path[0] != '\0' ? html_path : san_path);
    if (html == NULL || rowid <= 0) {
        free(html);
        return 0;
    }
    pav_body_mail_trust(source, ca, sizeof(ca), origin, sizeof(origin));
    if (pav_remote_fetch_html(rowid, html, ca[0] != '\0' ? ca : NULL, origin[0] != '\0' ? origin : NULL, out, n) != 0) {
        *out = NULL;
        *n = 0;
    }
    free(html);
    return 0;
}

static int prefix_subject(const char *subject, const char *prefix, char *out, size_t n) {
    size_t plen = strlen(prefix);

    if (subject == NULL) {
        subject = "";
    }
    if (strncasecmp(subject, prefix, plen) == 0) {
        snprintf(out, n, "%s", subject);
        return 0;
    }
    snprintf(out, n, "%s%s", prefix, subject);
    return 0;
}

static void format_who(json_t *from, char *out, size_t n) {
    json_t *first = json_is_array(from) && json_array_size(from) > 0 ? json_array_get(from, 0) : NULL;
    const char *name = addr_name(first);
    const char *email = addr_email(first);

    if (email == NULL) {
        email = "";
    }
    if (name != NULL && name[0] != '\0') {
        snprintf(out, n, "%s <%s>", name, email);
    } else {
        snprintf(out, n, "%s", email);
    }
}

static int join_addrs(json_t *list, char *out, size_t n) {
    size_t i;
    size_t used = 0;

    out[0] = '\0';
    if (!json_is_array(list)) {
        return 0;
    }
    for (i = 0; i < json_array_size(list); i++) {
        char one[NAME_MAX + EMAIL_MAX + 8];
        json_t *item = json_array_get(list, i);
        const char *name = addr_name(item);
        const char *email = addr_email(item);
        int wrote;

        if (email == NULL || email[0] == '\0') {
            continue;
        }
        if (name != NULL && name[0] != '\0') {
            snprintf(one, sizeof(one), "%s <%s>", name, email);
        } else {
            snprintf(one, sizeof(one), "%s", email);
        }
        wrote = snprintf(out + used, n > used ? n - used : 0, "%s%s", used > 0 ? ", " : "", one);
        if (wrote < 0 || (size_t)wrote >= (n > used ? n - used : 0)) {
            return -1;
        }
        used += (size_t)wrote;
    }
    return 0;
}

static int identity_emails(sqlite3 *db, json_t **out) {
    sqlite3_stmt *stmt = NULL;
    json_t *list = json_array();

    *out = NULL;
    if (list == NULL) {
        return -1;
    }
    if (sqlite3_prepare_v2(db, "SELECT IFNULL(email, '') FROM identity", -1, &stmt, NULL) != SQLITE_OK) {
        json_decref(list);
        return -1;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const char *email = (const char *)sqlite3_column_text(stmt, 0);

        if (email != NULL && email[0] != '\0') {
            json_array_append_new(list, json_string(email));
        }
    }
    sqlite3_finalize(stmt);
    *out = list;
    return 0;
}

int pav_compose_match_identity(sqlite3 *db, json_t *to, json_t *cc, json_t *bcc, const char *prefer_ra,
                               char *account_id, size_t account_n, char *ra_id, size_t ra_n, char *id,
                               size_t id_n) {
    json_t *fields[3];
    int f;

    fields[0] = to;
    fields[1] = cc;
    fields[2] = bcc;
    if (db == NULL || account_id == NULL || ra_id == NULL || id == NULL) {
        return -1;
    }
    account_id[0] = '\0';
    ra_id[0] = '\0';
    id[0] = '\0';
    for (f = 0; f < 3; f++) {
        sqlite3_stmt *stmt = NULL;
        char hit_acct[64] = "";
        char hit_ra[RA_MAX] = "";
        char hit_id[ID_MAX] = "";
        int found = 0;
        int prefer = 0;

        if (sqlite3_prepare_v2(db,
                               "SELECT r.account_id, i.ra_id, i.id, IFNULL(i.email, '') "
                               "FROM identity i JOIN remote_account r ON r.id = i.ra_id "
                               "ORDER BY i.ra_id, i.id",
                               -1, &stmt, NULL) != SQLITE_OK) {
            return -1;
        }
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const char *acct = (const char *)sqlite3_column_text(stmt, 0);
            const char *ra = (const char *)sqlite3_column_text(stmt, 1);
            const char *iid = (const char *)sqlite3_column_text(stmt, 2);
            const char *email = (const char *)sqlite3_column_text(stmt, 3);
            int on_pref;

            if (!list_has_email(fields[f], email)) {
                continue;
            }
            on_pref = prefer_ra != NULL && ra != NULL && strcmp(ra, prefer_ra) == 0;
            if (!found || (on_pref && !prefer)) {
                snprintf(hit_acct, sizeof(hit_acct), "%s", acct != NULL ? acct : "");
                snprintf(hit_ra, sizeof(hit_ra), "%s", ra != NULL ? ra : "");
                snprintf(hit_id, sizeof(hit_id), "%s", iid != NULL ? iid : "");
                found = 1;
                prefer = on_pref;
            }
        }
        sqlite3_finalize(stmt);
        if (found) {
            snprintf(account_id, account_n, "%s", hit_acct);
            snprintf(ra_id, ra_n, "%s", hit_ra);
            snprintf(id, id_n, "%s", hit_id);
            return 0;
        }
    }
    return 1;
}

static int load_identities_self(sqlite3 *db, json_t **out) {
    return identity_emails(db, out);
}

static int fill_reply_addrs(sqlite3 *db, json_t *draft, json_t *from, json_t *to, json_t *cc, json_t *reply_to,
                            int reply_all) {
    json_t *target_src = json_is_array(reply_to) && json_array_size(reply_to) > 0 ? reply_to : from;
    json_t *out_to = json_array();
    json_t *out_cc = json_array();
    json_t *self = NULL;
    size_t i;

    if (out_to == NULL || out_cc == NULL) {
        json_decref(out_to);
        json_decref(out_cc);
        return -1;
    }
    if (json_is_array(target_src)) {
        for (i = 0; i < json_array_size(target_src); i++) {
            if (append_addr(out_to, json_array_get(target_src, i)) != 0) {
                json_decref(out_to);
                json_decref(out_cc);
                return -1;
            }
        }
    }
    if (reply_all) {
        if (load_identities_self(db, &self) != 0) {
            json_decref(out_to);
            json_decref(out_cc);
            return -1;
        }
        for (i = 0; json_is_array(to) && i < json_array_size(to); i++) {
            json_t *item = json_array_get(to, i);
            const char *email = addr_email(item);

            if (email == NULL || list_has_email(out_to, email) || list_has_email(self, email) ||
                list_has_email(out_cc, email)) {
                continue;
            }
            if (append_addr(out_cc, item) != 0) {
                json_decref(self);
                json_decref(out_to);
                json_decref(out_cc);
                return -1;
            }
        }
        for (i = 0; json_is_array(cc) && i < json_array_size(cc); i++) {
            json_t *item = json_array_get(cc, i);
            const char *email = addr_email(item);

            if (email == NULL || list_has_email(out_to, email) || list_has_email(self, email) ||
                list_has_email(out_cc, email)) {
                continue;
            }
            if (append_addr(out_cc, item) != 0) {
                json_decref(self);
                json_decref(out_to);
                json_decref(out_cc);
                return -1;
            }
        }
        json_decref(self);
    }
    json_object_set_new(draft, "to", out_to);
    json_object_set_new(draft, "cc", out_cc);
    json_object_set_new(draft, "bcc", json_array());
    return 0;
}

static char *plain_quote(const char *attr, const char *plain) {
    size_t n;
    size_t i;
    size_t lines = 1;
    char *out;
    size_t at = 0;
    const char *p;

    if (plain == NULL) {
        plain = "";
    }
    for (i = 0; plain[i] != '\0'; i++) {
        if (plain[i] == '\n') {
            lines++;
        }
    }
    n = 1 + strlen(attr) + 1 + lines * 2 + strlen(plain) + 1;
    out = malloc(n);
    if (out == NULL) {
        return NULL;
    }
    at += (size_t)snprintf(out + at, n - at, "\n%s\n", attr);
    p = plain;
    while (*p != '\0') {
        const char *nl = strchr(p, '\n');
        size_t len = nl != NULL ? (size_t)(nl - p) : strlen(p);

        memcpy(out + at, "| ", 2);
        at += 2;
        memcpy(out + at, p, len);
        at += len;
        out[at++] = '\n';
        if (nl == NULL) {
            break;
        }
        p = nl + 1;
    }
    out[at] = '\0';
    return out;
}

static const char *body_content_at(const char *html) {
    const char *p;

    if (html == NULL) {
        return NULL;
    }
    for (p = html; *p != '\0'; p++) {
        unsigned char next;

        if (p[0] != '<' || strncasecmp(p + 1, "body", 4) != 0) {
            continue;
        }
        next = (unsigned char)p[5];
        if (next != '>' && next != '/' && !isspace(next)) {
            continue;
        }
        p = strchr(p, '>');
        return p != NULL ? p + 1 : NULL;
    }
    return NULL;
}

static char *html_lead_into(const char *lead, const char *quoted) {
    const char *src = quoted != NULL ? quoted : "";
    const char *at;
    size_t lead_n;
    size_t src_n;
    size_t head_n;
    char *out;

    if (lead == NULL) {
        lead = "";
    }
    lead_n = strlen(lead);
    src_n = strlen(src);
    at = body_content_at(src);
    out = malloc(lead_n + src_n + 1);
    if (out == NULL) {
        return NULL;
    }
    if (at != NULL) {
        head_n = (size_t)(at - src);
        memcpy(out, src, head_n);
        memcpy(out + head_n, lead, lead_n);
        memcpy(out + head_n + lead_n, at, src_n - head_n + 1);
    } else {
        memcpy(out, lead, lead_n);
        memcpy(out + lead_n, src, src_n + 1);
    }
    return out;
}

static int quote_has_picture(const char *html) {
    const char *p;

    if (html == NULL) {
        return 0;
    }
    for (p = html; *p != '\0'; p++) {
        if (p[0] == '<' && strncasecmp(p + 1, "img", 3) == 0) {
            unsigned char next = (unsigned char)p[4];

            if (next == '>' || next == '/' || isspace(next)) {
                return 1;
            }
        }
        if (strncasecmp(p, "cid:", 4) == 0 || strncasecmp(p, "data:image", 10) == 0) {
            return 1;
        }
    }
    return 0;
}

static char *html_join_edit(const char *quote) {
    const char *src = quote != NULL ? quote : "";
    size_t n = 12 + strlen(src) + 1;
    char *out = malloc(n);

    if (out == NULL) {
        return NULL;
    }
    snprintf(out, n, "<p><br></p>%s", src);
    return out;
}

static char *html_reply_quote(const char *attr, const char *quoted_html) {
    char *esc = NULL;
    char *lead = NULL;
    char *out;
    size_t n;

    if (html_escape(attr, &esc) != 0) {
        return NULL;
    }
    n = strlen(esc) + 8;
    lead = malloc(n);
    if (lead == NULL) {
        free(esc);
        return NULL;
    }
    snprintf(lead, n, "<p>%s</p>", esc);
    free(esc);
    out = html_lead_into(lead, quoted_html);
    free(lead);
    return out;
}

static char *html_reply_blockquote(const char *attr, const char *quoted_html) {
    char *lead = html_reply_quote(attr, "");
    char *inner;
    char *out;
    size_t n;
    const char *src = quoted_html != NULL ? quoted_html : "";

    if (lead == NULL) {
        return NULL;
    }
    inner = html_lead_into("", src);
    if (inner == NULL) {
        free(lead);
        return NULL;
    }
    n = strlen(lead) + strlen(inner) + 26;
    out = malloc(n);
    if (out == NULL) {
        free(lead);
        free(inner);
        return NULL;
    }
    snprintf(out, n, "%s<blockquote>%s</blockquote>", lead, inner);
    free(lead);
    free(inner);
    return out;
}

static char *html_forward_quote(const char *from, const char *date, const char *subject, const char *to,
                                const char *cc, const char *quoted_html) {
    char *e_from = NULL;
    char *e_date = NULL;
    char *e_subj = NULL;
    char *e_to = NULL;
    char *e_cc = NULL;
    char *out;
    size_t n;
    int has_cc = cc != NULL && cc[0] != '\0';

    if (html_escape(from, &e_from) != 0 || html_escape(date, &e_date) != 0 || html_escape(subject, &e_subj) != 0 ||
        html_escape(to, &e_to) != 0 || html_escape(has_cc ? cc : "", &e_cc) != 0) {
        free(e_from);
        free(e_date);
        free(e_subj);
        free(e_to);
        free(e_cc);
        return NULL;
    }
    n = strlen(e_from) + strlen(e_date) + strlen(e_subj) + strlen(e_to) + strlen(e_cc) + 220;
    out = malloc(n);
    if (out == NULL) {
        free(e_from);
        free(e_date);
        free(e_subj);
        free(e_to);
        free(e_cc);
        return NULL;
    }
    if (has_cc) {
        snprintf(out, n,
                 "<p>---------- Forwarded message ----------</p>"
                 "<p>From: %s</p><p>Date: %s</p><p>Subject: %s</p><p>To: %s</p><p>Cc: %s</p>",
                 e_from, e_date, e_subj, e_to, e_cc);
    } else {
        snprintf(out, n,
                 "<p>---------- Forwarded message ----------</p>"
                 "<p>From: %s</p><p>Date: %s</p><p>Subject: %s</p><p>To: %s</p>",
                 e_from, e_date, e_subj, e_to);
    }
    free(e_from);
    free(e_date);
    free(e_subj);
    free(e_to);
    free(e_cc);
    {
        char *joined = html_lead_into(out, quoted_html);

        free(out);
        return joined;
    }
}

static char *plain_forward(const char *from, const char *date, const char *subject, const char *to, const char *cc,
                           const char *plain) {
    size_t n = 256 + strlen(from) + strlen(date) + strlen(subject) + strlen(to) + strlen(cc != NULL ? cc : "") +
               strlen(plain != NULL ? plain : "");
    char *out = malloc(n);

    if (out == NULL) {
        return NULL;
    }
    if (cc != NULL && cc[0] != '\0') {
        snprintf(out, n,
                 "\n---------- Forwarded message ----------\nFrom: %s\nDate: %s\nSubject: %s\nTo: %s\nCc: %s\n\n%s",
                 from, date, subject, to, cc, plain != NULL ? plain : "");
    } else {
        snprintf(out, n, "\n---------- Forwarded message ----------\nFrom: %s\nDate: %s\nSubject: %s\nTo: %s\n\n%s", from,
                 date, subject, to, plain != NULL ? plain : "");
    }
    return out;
}

int pav_compose_fill(sqlite3 *db, json_t *draft, const PavFetchedRemote *remotes, size_t nremotes) {
    const char *mode;
    const char *source;
    char ra_id[RA_MAX];
    char email_id[ID_MAX];
    int64_t email_rowid = 0;
    sqlite3_stmt *stmt = NULL;
    json_t *from = NULL;
    json_t *to = NULL;
    json_t *cc = NULL;
    json_t *bcc = NULL;
    json_t *reply_to = NULL;
    char subject[1024];
    int64_t sent_at;
    int64_t received_at;
    char preview[512];
    char text_path[4096];
    char html_path[4096];
    char san_path[4096];
    char *plain = NULL;
    char *html = NULL;
    char *quoted_html = NULL;
    char stamp[24];
    char who[NAME_MAX + EMAIL_MAX + 8];
    char attr[NAME_MAX + EMAIL_MAX + 64];
    char subj[1024];
    char from_line[1024];
    char to_line[2048];
    char cc_line[2048];
    const char *zone = "America/Vancouver";
    const char *format;
    PavConfigLoad *load;
    int reply;
    int reply_all;
    int forward;

    if (db == NULL || draft == NULL) {
        return -1;
    }
    mode = json_string_value(json_object_get(draft, "mode"));
    source = json_string_value(json_object_get(draft, "sourceId"));
    reply = mode != NULL && strcmp(mode, "reply") == 0;
    reply_all = mode != NULL && strcmp(mode, "reply_all") == 0;
    forward = mode != NULL && strcmp(mode, "forward") == 0;
    if (!reply && !reply_all && !forward) {
        return 0;
    }
    if (parse_wire(source, ra_id, sizeof(ra_id), email_id, sizeof(email_id)) != 0) {
        return -1;
    }
    if (sqlite3_prepare_v2(db,
                           "SELECT IFNULL(e.subject, ''), IFNULL(e.from_json, '[]'), IFNULL(e.to_json, '[]'), "
                           "IFNULL(e.cc_json, '[]'), IFNULL(e.bcc_json, '[]'), IFNULL(e.reply_to_json, '[]'), "
                           "e.sent_at, e.received_at, IFNULL(e.preview, ''), b.text_plain_path, b.html_raw_path, "
                           "b.html_sanitized_path, e.rowid FROM email e LEFT JOIN body_cache b ON b.email_rowid = e.rowid "
                           "WHERE e.ra_id = ? AND e.id = ?",
                           -1, &stmt, NULL) != SQLITE_OK) {
        return -1;
    }
    sqlite3_bind_text(stmt, 1, ra_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, email_id, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        return 1;
    }
    snprintf(subject, sizeof(subject), "%s",
             sqlite3_column_text(stmt, 0) != NULL ? (const char *)sqlite3_column_text(stmt, 0) : "");
    from = load_array((const char *)sqlite3_column_text(stmt, 1));
    to = load_array((const char *)sqlite3_column_text(stmt, 2));
    cc = load_array((const char *)sqlite3_column_text(stmt, 3));
    bcc = load_array((const char *)sqlite3_column_text(stmt, 4));
    reply_to = load_array((const char *)sqlite3_column_text(stmt, 5));
    sent_at = sqlite3_column_int64(stmt, 6);
    received_at = sqlite3_column_int64(stmt, 7);
    snprintf(preview, sizeof(preview), "%s",
             sqlite3_column_text(stmt, 8) != NULL ? (const char *)sqlite3_column_text(stmt, 8) : "");
    snprintf(text_path, sizeof(text_path), "%s",
             sqlite3_column_text(stmt, 9) != NULL ? (const char *)sqlite3_column_text(stmt, 9) : "");
    snprintf(html_path, sizeof(html_path), "%s",
             sqlite3_column_text(stmt, 10) != NULL ? (const char *)sqlite3_column_text(stmt, 10) : "");
    snprintf(san_path, sizeof(san_path), "%s",
             sqlite3_column_text(stmt, 11) != NULL ? (const char *)sqlite3_column_text(stmt, 11) : "");
    email_rowid = sqlite3_column_int64(stmt, 12);
    sqlite3_finalize(stmt);
    plain = read_file_all(text_path);
    html = read_file_all(html_path[0] != '\0' ? html_path : san_path);
    if (email_rowid > 0 && copy_source_parts(db, draft, email_rowid) != 0) {
        free(plain);
        free(html);
        json_decref(from);
        json_decref(to);
        json_decref(cc);
        json_decref(bcc);
        json_decref(reply_to);
        return -1;
    }
    if (html != NULL && carry_remote_pictures(draft, &html, remotes, nremotes) != 0) {
        free(plain);
        free(html);
        json_decref(from);
        json_decref(to);
        json_decref(cc);
        json_decref(bcc);
        json_decref(reply_to);
        return -1;
    }
    if (plain == NULL) {
        plain = strdup(preview);
    }
    if (html == NULL && plain != NULL) {
        char *esc = NULL;

        if (html_escape(plain, &esc) == 0) {
            size_t n = strlen(esc) + 8;
            html = malloc(n);
            if (html != NULL) {
                snprintf(html, n, "<pre>%s</pre>", esc);
            }
            free(esc);
        }
    }
    if (from == NULL || to == NULL || cc == NULL || bcc == NULL || reply_to == NULL || plain == NULL) {
        json_decref(from);
        json_decref(to);
        json_decref(cc);
        json_decref(bcc);
        json_decref(reply_to);
        free(plain);
        free(html);
        return -1;
    }
    load = pav_core_load();
    if (load != NULL && load->profile != NULL && load->profile->timezone[0] != '\0') {
        zone = load->profile->timezone;
    }
    if (pav_local_stamp(zone, sent_at > 0 ? sent_at : received_at, stamp, sizeof(stamp)) != 0) {
        snprintf(stamp, sizeof(stamp), "1970-01-01 00:00");
    }
    format_who(from, who, sizeof(who));
    snprintf(attr, sizeof(attr), "On %s, %s wrote:", stamp, who);
    if (html != NULL) {
        if (sanitize_quote_html(html, &quoted_html) != 0) {
            quoted_html = strdup("");
        }
    } else {
        quoted_html = strdup("");
    }
    format = json_string_value(json_object_get(draft, "format"));
    if (reply || reply_all) {
        char *qplain;
        char *qhtml;
        int pictures;

        if (fill_reply_addrs(db, draft, from, to, cc, reply_to, reply_all) != 0) {
            goto fail;
        }
        prefix_subject(subject, "Re: ", subj, sizeof(subj));
        json_object_set_new(draft, "subject", json_string(subj));
        pictures = quote_has_picture(quoted_html);
        qplain = plain_quote(attr, plain);
        qhtml = pictures ? html_reply_quote(attr, quoted_html) : html_reply_blockquote(attr, quoted_html);
        if (qplain == NULL || qhtml == NULL) {
            free(qplain);
            free(qhtml);
            goto fail;
        }
        if (pictures) {
            char *lit = NULL;

            if (pav_quote_light(qhtml, &lit) != 0) {
                free(qplain);
                free(qhtml);
                goto fail;
            }
            free(qhtml);
            qhtml = lit;
            json_object_set_new(draft, "text", json_string(""));
            json_object_set_new(draft, "html", json_string("<p><br></p>"));
            json_object_set_new(draft, "quoteText", json_string(qplain));
            json_object_set_new(draft, "quoteHtml", json_string(qhtml));
        } else {
            char *edit = html_join_edit(qhtml);

            if (edit == NULL) {
                free(qplain);
                free(qhtml);
                goto fail;
            }
            json_object_set_new(draft, "text", json_string(qplain));
            json_object_set_new(draft, "html", json_string(edit));
            json_object_set_new(draft, "quoteText", json_string(""));
            json_object_set_new(draft, "quoteHtml", json_string(""));
            free(edit);
        }
        free(qplain);
        free(qhtml);
    } else {
        char *qplain;
        char *qhtml;
        int pictures;

        json_object_set_new(draft, "to", json_array());
        json_object_set_new(draft, "cc", json_array());
        json_object_set_new(draft, "bcc", json_array());
        prefix_subject(subject, "Fwd: ", subj, sizeof(subj));
        json_object_set_new(draft, "subject", json_string(subj));
        format_who(from, from_line, sizeof(from_line));
        join_addrs(to, to_line, sizeof(to_line));
        join_addrs(cc, cc_line, sizeof(cc_line));
        pictures = quote_has_picture(quoted_html);
        qplain = plain_forward(from_line, stamp, subject, to_line, cc_line, plain);
        qhtml = html_forward_quote(from_line, stamp, subject, to_line, cc_line, quoted_html);
        if (qplain == NULL || qhtml == NULL) {
            free(qplain);
            free(qhtml);
            goto fail;
        }
        if (pictures) {
            char *lit = NULL;

            if (pav_quote_light(qhtml, &lit) != 0) {
                free(qplain);
                free(qhtml);
                goto fail;
            }
            free(qhtml);
            qhtml = lit;
            json_object_set_new(draft, "text", json_string(""));
            json_object_set_new(draft, "html", json_string("<p><br></p>"));
            json_object_set_new(draft, "quoteText", json_string(qplain));
            json_object_set_new(draft, "quoteHtml", json_string(qhtml));
        } else {
            char *edit = html_join_edit(qhtml);

            if (edit == NULL) {
                free(qplain);
                free(qhtml);
                goto fail;
            }
            json_object_set_new(draft, "text", json_string(qplain));
            json_object_set_new(draft, "html", json_string(edit));
            json_object_set_new(draft, "quoteText", json_string(""));
            json_object_set_new(draft, "quoteHtml", json_string(""));
            free(edit);
        }
        free(qplain);
        free(qhtml);
    }
    (void)format;
    json_decref(from);
    json_decref(to);
    json_decref(cc);
    json_decref(bcc);
    json_decref(reply_to);
    free(plain);
    free(html);
    free(quoted_html);
    return 0;

fail:
    json_decref(from);
    json_decref(to);
    json_decref(cc);
    json_decref(bcc);
    json_decref(reply_to);
    free(plain);
    free(html);
    free(quoted_html);
    return -1;
}
