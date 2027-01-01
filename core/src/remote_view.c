/* N-4. Remote images for the message on screen. One slot, dropped when the
   next message.get asks for the blocked view. The cached sanitized file is
   not rewritten. Received pictures are saved in the shared store. */

#include "pav_body.h"

#include "dispatch.h"
#include "pav_config.h"
#include "pav_db.h"
#include "pav_net.h"
#include "pav_platform.h"
#include "pav_sanitize.h"
#include "pavillion.h"

#include <sqlite3.h>

#include <jansson.h>

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define REMOTE_URL_MAX 2048
#define REMOTE_FETCH_MAX PAV_REMOTE_IMAGE_COUNT_MAX
#define REMOTE_IMAGE_MAX ((size_t)PAV_REMOTE_IMAGE_MB_DEFAULT * 1024u * 1024u)
#define REMOTE_TOTAL_MAX ((size_t)PAV_REMOTE_IMAGES_MB_DEFAULT * 1024u * 1024u)
#define REMOTE_TIMEOUT_MS (PAV_REMOTE_IMAGE_SEC_DEFAULT * 1000)
#define REMOTE_BUDGET_MS ((int64_t)PAV_REMOTE_IMAGES_SEC_DEFAULT * 1000)
#define REMOTE_WATCH_MAX PAV_REMOTE_IMAGE_COUNT_MAX

typedef struct RemoteSpan {
    size_t at;
    size_t len;
    int slot;
} RemoteSpan;

typedef struct RemotePlan {
    RemoteSpan *spans;
    size_t nspans;
    size_t cap;
    char *urls[REMOTE_FETCH_MAX];
    size_t nurls;
    size_t fetch_max;
} RemotePlan;

typedef struct LoadCaps {
    size_t fetch_max;
    size_t image_max;
    size_t total_max;
    int timeout_ms;
    int64_t budget_ms;
} LoadCaps;

typedef struct RemoteBatch RemoteBatch;

typedef struct ImgFetch {
    PavReq req;
    RemoteBatch *batch;
    char url[REMOTE_URL_MAX + 1];
    const char *ca_file;
    const char *mail_origin;
    char orig[REMOTE_URL_MAX + 1];
    char *data_url;
    unsigned char *raw;
    size_t nbytes;
    size_t image_max;
    char mime[32];
    int ok;
    int submitted;
    int hop;
    int gen;
    int challenged;
} ImgFetch;

struct RemoteBatch {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int left;
    ImgFetch imgs[REMOTE_FETCH_MAX];
};

static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static int g_gen;
static PavReq *g_watch[REMOTE_WATCH_MAX];
static int64_t g_rowid;
static char *g_html;

static int same_origin(const char *url, const char *origin);

static int name_char(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
}

static int boundary_before(const char *s, size_t i) {
    if (i == 0) {
        return 1;
    }
    return !name_char((unsigned char)s[i - 1]);
}

static int match_at(const char *s, size_t n, size_t i, const char *lit) {
    size_t k;

    for (k = 0; lit[k] != '\0'; k++) {
        unsigned char c;

        if (i + k >= n) {
            return 0;
        }
        c = (unsigned char)s[i + k];
        if (c >= 'A' && c <= 'Z') {
            c = (unsigned char)(c - 'A' + 'a');
        }
        if (c != (unsigned char)lit[k]) {
            return 0;
        }
    }
    return 1;
}

static char *dup_text(const char *text) {
    size_t n;
    char *out;

    if (text == NULL) {
        return NULL;
    }
    n = strlen(text);
    out = malloc(n + 1);
    if (out == NULL) {
        return NULL;
    }
    memcpy(out, text, n + 1);
    return out;
}

static void plan_clear(RemotePlan *plan) {
    size_t i;

    if (plan == NULL) {
        return;
    }
    for (i = 0; i < plan->nurls; i++) {
        free(plan->urls[i]);
        plan->urls[i] = NULL;
    }
    free(plan->spans);
    memset(plan, 0, sizeof(*plan));
}

static int add_span(RemotePlan *plan, size_t at, size_t len, int slot) {
    RemoteSpan *next;

    if (plan->nspans == plan->cap) {
        size_t cap = plan->cap == 0 ? 16 : plan->cap * 2;
        next = realloc(plan->spans, cap * sizeof(*plan->spans));
        if (next == NULL) {
            return -1;
        }
        plan->spans = next;
        plan->cap = cap;
    }
    plan->spans[plan->nspans].at = at;
    plan->spans[plan->nspans].len = len;
    plan->spans[plan->nspans].slot = slot;
    plan->nspans++;
    return 0;
}

static int unescape_value(const char *s, size_t n, char *out, size_t cap) {
    size_t i = 0;
    size_t w = 0;

    while (i < n) {
        size_t take = 1;
        char ch = s[i];

        if (s[i] == '&') {
            if (i + 5 <= n && memcmp(s + i, "&amp;", 5) == 0) {
                ch = '&';
                take = 5;
            } else if (i + 4 <= n && memcmp(s + i, "&lt;", 4) == 0) {
                ch = '<';
                take = 4;
            } else if (i + 4 <= n && memcmp(s + i, "&gt;", 4) == 0) {
                ch = '>';
                take = 4;
            } else if (i + 6 <= n && memcmp(s + i, "&quot;", 6) == 0) {
                ch = '"';
                take = 6;
            } else if (i + 5 <= n && memcmp(s + i, "&#39;", 5) == 0) {
                ch = '\'';
                take = 5;
            }
        }
        if (w + 1 >= cap) {
            return -1;
        }
        out[w++] = ch;
        i += take;
    }
    out[w] = '\0';
    return 0;
}

static int take_quoted(const char *s, size_t n, size_t i, char quote, size_t *value_at, size_t *value_len, size_t *next) {
    size_t j = i;

    *value_at = i;
    while (j < n && s[j] != quote) {
        if (j - i > 4096) {
            return -1;
        }
        j++;
    }
    if (j >= n) {
        return -1;
    }
    *value_len = j - i;
    *next = j + 1;
    return 0;
}

static int take_bare(const char *s, size_t n, size_t i, size_t *value_at, size_t *value_len, size_t *next) {
    size_t j = i;

    *value_at = i;
    while (j < n && s[j] != ')' && s[j] != ' ' && s[j] != '\t' && s[j] != '\n' && s[j] != '\r' && s[j] != '"' &&
           s[j] != '\'') {
        if (j - i > 4096) {
            return -1;
        }
        j++;
    }
    *value_len = j - i;
    *next = j;
    return *value_len > 0 ? 0 : -1;
}

static int remote_value(const char *value) {
    if (strncmp(value, "https://", 8) == 0 || strncmp(value, "http://", 7) == 0) {
        return 1;
    }
    return value[0] == '/' && value[1] == '/' && value[2] != '/';
}

static int url_rejected(const char *url) {
    size_t n;
    size_t i;
    const char *scheme;
    const char *rest;
    const char *slash;

    if (url == NULL) {
        return 1;
    }
    n = strlen(url);
    if (n == 0 || n > REMOTE_URL_MAX) {
        return 1;
    }
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)url[i];

        if (c < 0x20 || c == 0x7f || c == ' ' || c == '\\') {
            return 1;
        }
    }
    scheme = strstr(url, "://");
    rest = scheme != NULL ? scheme + 3 : url;
    slash = strchr(rest, '/');
    if (slash != NULL) {
        return memchr(rest, '@', (size_t)(slash - rest)) != NULL;
    }
    return strchr(rest, '@') != NULL;
}

static char *fetch_url_for(const char *value) {
    size_t n;
    char *out;

    if (value[0] == '/' && value[1] == '/') {
        n = strlen(value);
        out = malloc(n + 7);
        if (out == NULL) {
            return NULL;
        }
        memcpy(out, "https:", 6);
        memcpy(out + 6, value, n + 1);
        return out;
    }
    return dup_text(value);
}

static int slot_for(RemotePlan *plan, const char *fetch) {
    size_t i;

    for (i = 0; i < plan->nurls; i++) {
        if (strcmp(plan->urls[i], fetch) == 0) {
            return (int)i;
        }
    }
    if (plan->nurls >= plan->fetch_max || plan->nurls >= REMOTE_FETCH_MAX) {
        return -1;
    }
    plan->urls[plan->nurls] = dup_text(fetch);
    if (plan->urls[plan->nurls] == NULL) {
        return -2;
    }
    plan->nurls++;
    return (int)plan->nurls - 1;
}

static int note_value(RemotePlan *plan, const char *raw, size_t at, size_t len) {
    char plain[REMOTE_URL_MAX + 8];
    char *fetch = NULL;
    int slot = -1;

    if (len == 0 || len > 4096) {
        return 0;
    }
    if (unescape_value(raw, len, plain, sizeof(plain)) != 0 || !remote_value(plain)) {
        return 0;
    }
    fetch = fetch_url_for(plain);
    if (fetch == NULL) {
        return -1;
    }
    if (!url_rejected(fetch)) {
        slot = slot_for(plan, fetch);
        if (slot == -2) {
            free(fetch);
            return -1;
        }
    }
    free(fetch);
    return add_span(plan, at, len, slot);
}

static int clamp_cap(int value, int def, int min, int max) {
    if (value < min || value > max) {
        return def;
    }
    return value;
}

static LoadCaps default_caps(void) {
    LoadCaps caps;

    caps.fetch_max = (size_t)PAV_REMOTE_IMAGE_COUNT_DEFAULT;
    caps.image_max = REMOTE_IMAGE_MAX;
    caps.total_max = REMOTE_TOTAL_MAX;
    caps.timeout_ms = REMOTE_TIMEOUT_MS;
    caps.budget_ms = REMOTE_BUDGET_MS;
    return caps;
}

static LoadCaps saved_caps(void) {
    PavConfigLoad *load = pav_core_load();
    LoadCaps caps = default_caps();
    int image_mb;
    int count;
    int total_mb;
    int image_sec;
    int set_sec;

    if (load == NULL || load->profile == NULL) {
        return caps;
    }
    image_mb = clamp_cap(load->profile->remote_image_mb, PAV_REMOTE_IMAGE_MB_DEFAULT, PAV_REMOTE_IMAGE_MB_MIN,
                         PAV_REMOTE_IMAGE_MB_MAX);
    count = clamp_cap(load->profile->remote_image_count, PAV_REMOTE_IMAGE_COUNT_DEFAULT, PAV_REMOTE_IMAGE_COUNT_MIN,
                      PAV_REMOTE_IMAGE_COUNT_MAX);
    total_mb = clamp_cap(load->profile->remote_images_mb, PAV_REMOTE_IMAGES_MB_DEFAULT, PAV_REMOTE_IMAGES_MB_MIN,
                         PAV_REMOTE_IMAGES_MB_MAX);
    image_sec = clamp_cap(load->profile->remote_image_sec, PAV_REMOTE_IMAGE_SEC_DEFAULT, PAV_REMOTE_IMAGE_SEC_MIN,
                          PAV_REMOTE_IMAGE_SEC_MAX);
    set_sec = clamp_cap(load->profile->remote_images_sec, PAV_REMOTE_IMAGES_SEC_DEFAULT, PAV_REMOTE_IMAGES_SEC_MIN,
                        PAV_REMOTE_IMAGES_SEC_MAX);
    caps.fetch_max = (size_t)count;
    caps.image_max = (size_t)image_mb * 1024u * 1024u;
    caps.total_max = (size_t)total_mb * 1024u * 1024u;
    caps.timeout_ms = image_sec * 1000;
    caps.budget_ms = (int64_t)set_sec * 1000;
    return caps;
}

static int plan_html(const char *html, RemotePlan *plan, size_t fetch_max) {
    size_t n;
    size_t i = 0;

    memset(plan, 0, sizeof(*plan));
    plan->fetch_max = fetch_max;
    if (plan->fetch_max == 0 || plan->fetch_max > REMOTE_FETCH_MAX) {
        plan->fetch_max = REMOTE_FETCH_MAX;
    }
    if (html == NULL) {
        return 0;
    }
    n = strlen(html);
    while (i < n) {
        size_t value_at = 0;
        size_t value_len = 0;
        size_t next = i + 1;
        int took = -1;

        if (boundary_before(html, i) && match_at(html, n, i, "src=\"")) {
            took = take_quoted(html, n, i + 5, '"', &value_at, &value_len, &next);
        } else if (boundary_before(html, i) && match_at(html, n, i, "src='")) {
            took = take_quoted(html, n, i + 5, '\'', &value_at, &value_len, &next);
        } else if (boundary_before(html, i) && match_at(html, n, i, "background=\"")) {
            took = take_quoted(html, n, i + 12, '"', &value_at, &value_len, &next);
        } else if (boundary_before(html, i) && match_at(html, n, i, "background='")) {
            took = take_quoted(html, n, i + 12, '\'', &value_at, &value_len, &next);
        } else if (match_at(html, n, i, "url(")) {
            size_t k = i + 4;

            while (k < n && (html[k] == ' ' || html[k] == '\t')) {
                k++;
            }
            if (k < n && html[k] == '"') {
                took = take_quoted(html, n, k + 1, '"', &value_at, &value_len, &next);
            } else if (k < n && html[k] == '\'') {
                took = take_quoted(html, n, k + 1, '\'', &value_at, &value_len, &next);
            } else {
                took = take_bare(html, n, k, &value_at, &value_len, &next);
            }
        }
        if (took == 0) {
            if (note_value(plan, html + value_at, value_at, value_len) != 0) {
                plan_clear(plan);
                return -1;
            }
            i = next;
            continue;
        }
        i++;
    }
    return 0;
}

static const char *magic_mime(const unsigned char *p, size_t n) {
    if (p == NULL) {
        return NULL;
    }
    if (n >= 8 && p[0] == 0x89 && p[1] == 'P' && p[2] == 'N' && p[3] == 'G' && p[4] == 0x0d && p[5] == 0x0a &&
        p[6] == 0x1a && p[7] == 0x0a) {
        return "image/png";
    }
    if (n >= 6 && (memcmp(p, "GIF87a", 6) == 0 || memcmp(p, "GIF89a", 6) == 0)) {
        return "image/gif";
    }
    if (n >= 3 && p[0] == 0xff && p[1] == 0xd8 && p[2] == 0xff) {
        return "image/jpeg";
    }
    if (n >= 12 && memcmp(p, "RIFF", 4) == 0 && memcmp(p + 8, "WEBP", 4) == 0) {
        return "image/webp";
    }
    return NULL;
}

static const char *type_mime(const char *ctype) {
    char buf[64];
    size_t n = 0;

    if (ctype == NULL || ctype[0] == '\0') {
        return NULL;
    }
    while (ctype[n] != '\0' && ctype[n] != ';' && n + 1 < sizeof(buf)) {
        unsigned char c = (unsigned char)ctype[n];

        if (c >= 'A' && c <= 'Z') {
            c = (unsigned char)(c - 'A' + 'a');
        }
        buf[n++] = (char)c;
    }
    while (n > 0 && buf[n - 1] == ' ') {
        n--;
    }
    buf[n] = '\0';
    if (strcmp(buf, "image/png") == 0) {
        return "image/png";
    }
    if (strcmp(buf, "image/gif") == 0) {
        return "image/gif";
    }
    if (strcmp(buf, "image/jpeg") == 0 || strcmp(buf, "image/jpg") == 0) {
        return "image/jpeg";
    }
    if (strcmp(buf, "image/webp") == 0) {
        return "image/webp";
    }
    return NULL;
}

static const char *accept_mime(const char *ctype, const void *bytes, size_t n) {
    const char *magic = magic_mime(bytes, n);
    const char *typed = type_mime(ctype);

    if (magic == NULL) {
        return NULL;
    }
    if (typed != NULL && strcmp(typed, magic) != 0) {
        return NULL;
    }
    return magic;
}

static int ra_unreserved(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
           c == '.' || c == '~';
}

static char *make_blob_url(const char *ra, const char *hash) {
    char enc[768];
    size_t w = 0;
    size_t i;
    char *out;
    int wrote;

    if (ra == NULL || ra[0] == '\0' || hash == NULL || strlen(hash) != 64) {
        return NULL;
    }
    for (i = 0; ra[i] != '\0'; i++) {
        unsigned char c = (unsigned char)ra[i];

        if (w + 4 >= sizeof(enc)) {
            return NULL;
        }
        if (ra_unreserved(c)) {
            enc[w++] = (char)c;
        } else {
            static const char hex[] = "0123456789ABCDEF";

            enc[w++] = '%';
            enc[w++] = hex[(c >> 4) & 15];
            enc[w++] = hex[c & 15];
        }
    }
    enc[w] = '\0';
    out = malloc(w + 64 + 24);
    if (out == NULL) {
        return NULL;
    }
    wrote = snprintf(out, w + 64 + 24, "pav-blob://localhost/%s/%s", enc, hash);
    if (wrote < 0) {
        free(out);
        return NULL;
    }
    return out;
}

static int email_ra(int64_t rowid, char *ra, size_t ra_n) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    const char *text;

    if (rowid <= 0 || ra == NULL || ra_n == 0 || pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "remote.ra", "SELECT ra_id FROM email WHERE rowid = ?", &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, rowid) != 0 || pav_db_step(stmt) != SQLITE_ROW) {
        pav_db_read_end(read);
        return 1;
    }
    text = (const char *)sqlite3_column_text(stmt, 0);
    if (text == NULL || text[0] == '\0' || strlen(text) + 1 > ra_n) {
        pav_db_read_end(read);
        return 1;
    }
    memcpy(ra, text, strlen(text) + 1);
    pav_db_read_end(read);
    return 0;
}

static int apply_plan(const char *html, const RemotePlan *plan, char **repl, char **out, int *embedded) {
    size_t n;
    size_t need;
    size_t w = 0;
    size_t cursor = 0;
    size_t i;
    char *doc;
    int seen[REMOTE_FETCH_MAX];

    *out = NULL;
    *embedded = 0;
    if (html == NULL) {
        return -1;
    }
    n = strlen(html);
    need = n + 1;
    memset(seen, 0, sizeof(seen));
    for (i = 0; i < plan->nspans; i++) {
        const char *rep = PAV_SANITIZE_PIXEL;
        size_t rep_n = sizeof(PAV_SANITIZE_PIXEL) - 1;
        int slot = plan->spans[i].slot;

        if (slot >= 0 && repl != NULL && repl[slot] != NULL) {
            rep = repl[slot];
            rep_n = strlen(rep);
            if (slot < REMOTE_FETCH_MAX && !seen[slot]) {
                seen[slot] = 1;
                (*embedded)++;
            }
        }
        if (plan->spans[i].len > need) {
            return -1;
        }
        need = need - plan->spans[i].len + rep_n;
    }
    doc = malloc(need + 1);
    if (doc == NULL) {
        return -1;
    }
    for (i = 0; i < plan->nspans; i++) {
        const char *rep = PAV_SANITIZE_PIXEL;
        size_t rep_n = sizeof(PAV_SANITIZE_PIXEL) - 1;
        int slot = plan->spans[i].slot;
        size_t at = plan->spans[i].at;
        size_t len = plan->spans[i].len;

        if (at < cursor || at + len > n) {
            free(doc);
            return -1;
        }
        if (slot >= 0 && repl != NULL && repl[slot] != NULL) {
            rep = repl[slot];
            rep_n = strlen(rep);
        }
        memcpy(doc + w, html + cursor, at - cursor);
        w += at - cursor;
        memcpy(doc + w, rep, rep_n);
        w += rep_n;
        cursor = at + len;
    }
    memcpy(doc + w, html + cursor, n - cursor);
    w += n - cursor;
    doc[w] = '\0';
    *out = doc;
    return 0;
}

static const char *header_named(json_t *headers, const char *want) {
    const char *key;
    json_t *val;
    size_t want_n;

    if (!json_is_object(headers) || want == NULL) {
        return NULL;
    }
    want_n = strlen(want);
    json_object_foreach(headers, key, val) {
        size_t i;
        int match = 1;

        for (i = 0; i < want_n; i++) {
            unsigned char c = (unsigned char)key[i];

            if (c >= 'A' && c <= 'Z') {
                c = (unsigned char)(c - 'A' + 'a');
            }
            if (c != (unsigned char)want[i]) {
                match = 0;
                break;
            }
        }
        if (match && key[want_n] == '\0' && json_is_string(val)) {
            return json_string_value(val);
        }
    }
    return NULL;
}

static const char *header_type(json_t *headers) {
    return header_named(headers, "content-type");
}

static int challenge_reply(json_t *headers) {
    const char *val = header_named(headers, "cf-mitigated");
    const char *want = "challenge";
    size_t i;
    size_t n;

    if (val == NULL) {
        return 0;
    }
    n = strlen(val);
    for (i = 0; i + 9 <= n; i++) {
        size_t k;
        int match = 1;

        for (k = 0; k < 9; k++) {
            unsigned char c = (unsigned char)val[i + k];

            if (c >= 'A' && c <= 'Z') {
                c = (unsigned char)(c - 'A' + 'a');
            }
            if (c != (unsigned char)want[k]) {
                match = 0;
                break;
            }
        }
        if (match) {
            return 1;
        }
    }
    return 0;
}

static int take_bytes(ImgFetch *img, const char *mime, const void *bytes, size_t n) {
    unsigned char *copy;

    if (img == NULL || mime == NULL || bytes == NULL || n == 0 || n > img->image_max) {
        return -1;
    }
    copy = malloc(n);
    if (copy == NULL) {
        return -1;
    }
    memcpy(copy, bytes, n);
    free(img->data_url);
    free(img->raw);
    img->data_url = NULL;
    img->raw = copy;
    img->nbytes = n;
    img->ok = 1;
    snprintf(img->mime, sizeof(img->mime), "%s", mime);
    return 0;
}

static int host_of(const char *url, char *out, size_t n) {
    const char *rest;
    const char *end;
    size_t len;

    if (url == NULL || out == NULL || n == 0) {
        return -1;
    }
    if (strncmp(url, "https://", 8) == 0) {
        rest = url + 8;
    } else if (strncmp(url, "http://", 7) == 0) {
        rest = url + 7;
    } else {
        return -1;
    }
    end = rest;
    while (*end != '\0' && *end != '/' && *end != '?' && *end != '#') {
        end++;
    }
    len = (size_t)(end - rest);
    if (len == 0 || len >= n || memchr(rest, '@', len) != NULL) {
        return -1;
    }
    memcpy(out, rest, len);
    out[len] = '\0';
    /* Compare the host name. The port changes on an http to https upgrade. */
    if (out[0] != '[') {
        char *colon = strrchr(out, ':');

        if (colon != NULL) {
            *colon = '\0';
        }
    }
    return out[0] == '\0' ? -1 : 0;
}

static int same_host_name(const char *a, const char *b) {
    size_t i;

    if (a == NULL || b == NULL || strlen(a) != strlen(b)) {
        return 0;
    }
    for (i = 0; a[i] != '\0'; i++) {
        unsigned char ca = (unsigned char)a[i];
        unsigned char cb = (unsigned char)b[i];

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
    return 1;
}

/* One hop: Location is https on the same host. The request may be http or
   https. A relative Location is resolved onto that host as https. */
static int https_upgrade(const char *from, const char *loc, char *out, size_t n) {
    char from_host[256];
    char to_host[256];
    char built[REMOTE_URL_MAX + 1];
    const char *target = loc;
    const char *rest;
    int wrote;

    if (from == NULL || loc == NULL || out == NULL) {
        return -1;
    }
    if (strncmp(from, "https://", 8) == 0) {
        rest = from + 8;
    } else if (strncmp(from, "http://", 7) == 0) {
        rest = from + 7;
    } else {
        return -1;
    }
    if (host_of(from, from_host, sizeof(from_host)) != 0) {
        return -1;
    }
    if (loc[0] == '/' && loc[1] != '/') {
        const char *slash = strchr(rest, '/');
        size_t host_n = slash != NULL ? (size_t)(slash - rest) : strlen(rest);

        wrote = snprintf(built, sizeof(built), "https://%.*s%s", (int)host_n, rest, loc);
        if (wrote < 0 || (size_t)wrote >= sizeof(built)) {
            return -1;
        }
        target = built;
    }
    if (strncmp(target, "https://", 8) != 0 || url_rejected(target)) {
        return -1;
    }
    if (host_of(target, to_host, sizeof(to_host)) != 0 || !same_host_name(from_host, to_host)) {
        return -1;
    }
    wrote = snprintf(out, n, "%s", target);
    return (wrote < 0 || (size_t)wrote >= n) ? -1 : 0;
}

static int redirect_status(int status) {
    return status == 301 || status == 302 || status == 307 || status == 308;
}

static void unwatch(PavReq *req) {
    int i;

    pthread_mutex_lock(&g_mu);
    for (i = 0; i < REMOTE_WATCH_MAX; i++) {
        if (g_watch[i] == req) {
            g_watch[i] = NULL;
        }
    }
    pthread_mutex_unlock(&g_mu);
}

static void watch(PavReq *req, int gen) {
    int i;

    pthread_mutex_lock(&g_mu);
    if (g_gen != gen) {
        req->cancelled = 1;
    } else {
        int placed = 0;

        for (i = 0; i < REMOTE_WATCH_MAX; i++) {
            if (g_watch[i] == NULL) {
                g_watch[i] = req;
                placed = 1;
                break;
            }
        }
        if (!placed) {
            req->cancelled = 1;
        }
    }
    pthread_mutex_unlock(&g_mu);
}

static void finish_img(ImgFetch *img, int ok, size_t n) {
    RemoteBatch *batch = img->batch;

    pthread_mutex_lock(&batch->mu);
    img->nbytes = n;
    img->ok = ok;
    if (batch->left > 0) {
        batch->left--;
    }
    pthread_cond_signal(&batch->cv);
    pthread_mutex_unlock(&batch->mu);
}

static void on_img(PavReq *req, void *user) {
    ImgFetch *img = user;
    int ok = 0;
    size_t n = 0;
    char next[REMOTE_URL_MAX + 1];
    const char *loc;

    unwatch(req);
    if (!req->cancelled && img->hop == 0 && redirect_status(req->status_code)) {
        loc = header_named(req->resp_headers, "location");
        if (loc != NULL && https_upgrade(img->url, loc, next, sizeof(next)) == 0) {
            pav_net_free(req->body_out);
            req->body_out = NULL;
            req->body_out_len = 0;
            json_decref(req->resp_headers);
            req->resp_headers = NULL;
            memcpy(img->url, next, strlen(next) + 1);
            img->hop = 1;
            img->req.url = img->url;
            img->req.status_code = 0;
            img->req.cancelled = 0;
            img->req.body_capped = 0;
            img->req.body_out = NULL;
            img->req.body_out_len = 0;
            img->req.resp_headers = NULL;
            img->req.ca_file = (img->ca_file != NULL && img->ca_file[0] != '\0' &&
                                same_origin(img->url, img->mail_origin))
                                   ? img->ca_file
                                   : NULL;
            watch(&img->req, img->gen);
            if (!img->req.cancelled && pav_net_request(&img->req) == 0) {
                return;
            }
            unwatch(&img->req);
            finish_img(img, 0, 0);
            return;
        }
    }
    if (!req->cancelled && challenge_reply(req->resp_headers)) {
        img->challenged = 1;
    }
    if (!req->cancelled && req->status_code == 200 && !req->body_capped && req->body_out != NULL && req->body_out_len > 0 &&
        req->body_out_len <= img->image_max) {
        const char *mime = accept_mime(header_type(req->resp_headers), req->body_out, req->body_out_len);

        if (mime != NULL && take_bytes(img, mime, req->body_out, req->body_out_len) == 0) {
            ok = 1;
            n = img->nbytes;
        }
    }
    pav_net_free(req->body_out);
    req->body_out = NULL;
    req->body_out_len = 0;
    json_decref(req->resp_headers);
    req->resp_headers = NULL;
    finish_img(img, ok, n);
}

static void wait_batch(RemoteBatch *batch, int gen, int64_t start, int64_t budget_ms) {
    pthread_mutex_lock(&batch->mu);
    while (batch->left > 0) {
        struct timespec ts;
        int64_t now;
        int current;

        pthread_mutex_unlock(&batch->mu);
        pthread_mutex_lock(&g_mu);
        current = g_gen;
        pthread_mutex_unlock(&g_mu);
        now = pav_now_ms();
        if (current != gen || (start > 0 && now > start && now - start > budget_ms)) {
            size_t i;

            for (i = 0; i < REMOTE_FETCH_MAX; i++) {
                if (batch->imgs[i].submitted) {
                    batch->imgs[i].req.cancelled = 1;
                }
            }
            pav_net_wakeup();
        }
        pthread_mutex_lock(&batch->mu);
        if (batch->left == 0) {
            break;
        }
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_nsec += 100000000L;
        if (ts.tv_nsec >= 1000000000L) {
            ts.tv_sec++;
            ts.tv_nsec -= 1000000000L;
        }
        pthread_cond_timedwait(&batch->cv, &batch->mu, &ts);
    }
    pthread_mutex_unlock(&batch->mu);
}

/* 1 installed. 0 the generation moved; html is freed. */
static int install_html(int64_t rowid, char *html, int gen) {
    char *old = NULL;
    int ok = 0;

    pthread_mutex_lock(&g_mu);
    if (g_gen == gen) {
        old = g_html;
        g_html = html;
        g_rowid = rowid;
        ok = 1;
    }
    pthread_mutex_unlock(&g_mu);
    if (!ok) {
        free(html);
        return 0;
    }
    free(old);
    return 1;
}

void pav_remote_view_clear(void) {
    char *old;

    pthread_mutex_lock(&g_mu);
    old = g_html;
    g_html = NULL;
    g_rowid = 0;
    pthread_mutex_unlock(&g_mu);
    free(old);
}

void pav_remote_view_cancel(void) {
    int i;

    pthread_mutex_lock(&g_mu);
    g_gen++;
    if (g_gen < 0) {
        g_gen = 1;
    }
    for (i = 0; i < REMOTE_WATCH_MAX; i++) {
        if (g_watch[i] != NULL) {
            g_watch[i]->cancelled = 1;
        }
    }
    pthread_mutex_unlock(&g_mu);
    pav_net_wakeup();
}

int pav_remote_view_generation(void) {
    int gen;

    pthread_mutex_lock(&g_mu);
    gen = g_gen;
    pthread_mutex_unlock(&g_mu);
    return gen;
}

int pav_remote_view_copy(int64_t email_rowid, char **out) {
    char *copy = NULL;
    int found = 0;

    if (out == NULL) {
        return -1;
    }
    *out = NULL;
    pthread_mutex_lock(&g_mu);
    if (g_html != NULL && g_rowid == email_rowid) {
        found = 1;
        copy = dup_text(g_html);
    }
    pthread_mutex_unlock(&g_mu);
    if (!found) {
        return 1;
    }
    if (copy == NULL) {
        return -1;
    }
    *out = copy;
    return 0;
}

int pav_remote_substitute(const char *ra, const char *html, const PavRemoteImage *images, size_t nimages, char **out,
                          int *embedded) {
    RemotePlan plan;
    char *repl[REMOTE_FETCH_MAX];
    size_t i;
    size_t used;
    int rc;

    if (out == NULL || embedded == NULL) {
        return -1;
    }
    *out = NULL;
    *embedded = 0;
    if (plan_html(html, &plan, (size_t)PAV_REMOTE_IMAGE_COUNT_DEFAULT) != 0) {
        return -1;
    }
    memset(repl, 0, sizeof(repl));
    used = 0;
    for (i = 0; i < plan.nurls; i++) {
        size_t k;

        for (k = 0; images != NULL && k < nimages; k++) {
            const char *mime;

            if (images[k].fetch_url == NULL || strcmp(images[k].fetch_url, plan.urls[i]) != 0) {
                continue;
            }
            if (images[k].bytes == NULL || images[k].len == 0 || images[k].len > REMOTE_IMAGE_MAX) {
                break;
            }
            if (used + images[k].len > REMOTE_TOTAL_MAX) {
                break;
            }
            mime = accept_mime(images[k].mime, images[k].bytes, images[k].len);
            if (mime == NULL || images[k].blob_id == NULL) {
                break;
            }
            repl[i] = make_blob_url(ra, images[k].blob_id);
            if (repl[i] != NULL) {
                used += images[k].len;
            }
            break;
        }
    }
    rc = apply_plan(html, &plan, repl, out, embedded);
    for (i = 0; i < REMOTE_FETCH_MAX; i++) {
        free(repl[i]);
    }
    plan_clear(&plan);
    if (rc != 0) {
        free(*out);
        *out = NULL;
        *embedded = 0;
    }
    return rc;
}

int pav_remote_saved_complete(int64_t email_rowid, const char *html) {
    RemotePlan plan;
    size_t i;
    LoadCaps caps = saved_caps();

    if (html == NULL || html[0] == '\0') {
        return 0;
    }
    if (plan_html(html, &plan, caps.fetch_max) != 0) {
        return 0;
    }
    if (plan.nurls == 0) {
        plan_clear(&plan);
        return 0;
    }
    for (i = 0; i < plan.nurls; i++) {
        char hash[65];

        if (pav_remote_cache_hash(email_rowid, plan.urls[i], hash, sizeof(hash)) != 0) {
            plan_clear(&plan);
            return 0;
        }
    }
    plan_clear(&plan);
    return 1;
}

int pav_remote_rewrite_saved(int64_t email_rowid, const char *ra, const char *html, char **out, int *embedded) {
    RemotePlan plan;
    char *repl[REMOTE_FETCH_MAX];
    size_t i;
    int rc;
    LoadCaps caps = saved_caps();

    if (out == NULL || embedded == NULL) {
        return -1;
    }
    *out = NULL;
    *embedded = 0;
    if (html == NULL || html[0] == '\0') {
        return 0;
    }
    if (plan_html(html, &plan, caps.fetch_max) != 0) {
        return -1;
    }
    memset(repl, 0, sizeof(repl));
    for (i = 0; i < plan.nurls; i++) {
        char hash[65];

        if (pav_remote_cache_hash(email_rowid, plan.urls[i], hash, sizeof(hash)) == 0) {
            repl[i] = make_blob_url(ra, hash);
        }
    }
    rc = apply_plan(html, &plan, repl, out, embedded);
    for (i = 0; i < REMOTE_FETCH_MAX; i++) {
        free(repl[i]);
    }
    plan_clear(&plan);
    if (rc != 0) {
        free(*out);
        *out = NULL;
        *embedded = 0;
    }
    return rc;
}

int pav_remote_view_store(int64_t email_rowid, const char *html, int gen) {
    char *copy;

    if (html == NULL || html[0] == '\0' || email_rowid <= 0) {
        return 0;
    }
    copy = dup_text(html);
    if (copy == NULL) {
        return -1;
    }
    if (!install_html(email_rowid, copy, gen)) {
        return 0;
    }
    return 0;
}

static int origin_of(const char *url, char *out, size_t n) {
    const char *slash;
    size_t len;

    if (url == NULL || out == NULL || n == 0) {
        return -1;
    }
    if (strncmp(url, "https://", 8) != 0 && strncmp(url, "http://", 7) != 0) {
        return -1;
    }
    slash = strchr(url + (url[4] == 's' ? 8 : 7), '/');
    len = slash != NULL ? (size_t)(slash - url) : strlen(url);
    if (len == 0 || len >= n) {
        return -1;
    }
    memcpy(out, url, len);
    out[len] = '\0';
    return 0;
}

static int same_origin(const char *url, const char *origin) {
    char got[2048];
    size_t i;

    if (origin == NULL || origin[0] == '\0' || origin_of(url, got, sizeof(got)) != 0) {
        return 0;
    }
    if (strlen(got) != strlen(origin)) {
        return 0;
    }
    for (i = 0; got[i] != '\0'; i++) {
        unsigned char a = (unsigned char)got[i];
        unsigned char b = (unsigned char)origin[i];

        if (a >= 'A' && a <= 'Z') {
            a = (unsigned char)(a - 'A' + 'a');
        }
        if (b >= 'A' && b <= 'Z') {
            b = (unsigned char)(b - 'A' + 'a');
        }
        if (a != b) {
            return 0;
        }
    }
    return 1;
}

int pav_remote_view_load(int64_t email_rowid, const char *html, int gen, int *embedded, const char *ca_file,
                         const char *mail_origin) {
    RemotePlan plan;
    RemoteBatch *batch = NULL;
    char *repl[REMOTE_FETCH_MAX];
    char *doc = NULL;
    size_t i;
    size_t used = 0;
    int count = 0;
    int64_t start;
    RemotePlan check;
    LoadCaps caps = saved_caps();

    if (embedded == NULL) {
        return -1;
    }
    *embedded = 0;
    if (html == NULL || html[0] == '\0') {
        return 0;
    }
    if (plan_html(html, &plan, caps.fetch_max) != 0) {
        return -1;
    }
    if (plan.nurls == 0) {
        plan_clear(&plan);
        return 0;
    }
    batch = calloc(1, sizeof(*batch));
    if (batch == NULL) {
        plan_clear(&plan);
        return -1;
    }
    pthread_mutex_init(&batch->mu, NULL);
    pthread_cond_init(&batch->cv, NULL);
    start = pav_now_ms();
    for (i = 0; i < plan.nurls; i++) {
        ImgFetch *img = &batch->imgs[i];

        img->batch = batch;
        img->ca_file = ca_file;
        img->mail_origin = mail_origin;
        img->gen = gen;
        img->hop = 0;
        img->image_max = caps.image_max;
        if (strlen(plan.urls[i]) > REMOTE_URL_MAX) {
            continue;
        }
        memcpy(img->url, plan.urls[i], strlen(plan.urls[i]) + 1);
        memcpy(img->orig, plan.urls[i], strlen(plan.urls[i]) + 1);
        {
            unsigned char *cached = NULL;
            size_t cached_n = 0;
            char mime[32];

            if (pav_remote_cache_get(email_rowid, img->orig, &cached, &cached_n, mime, sizeof(mime)) == 0) {
                const char *okmime = accept_mime(mime[0] != '\0' ? mime : NULL, cached, cached_n);

                if (okmime != NULL && take_bytes(img, okmime, cached, cached_n) == 0) {
                    free(cached);
                    continue;
                }
                free(cached);
            }
        }
        img->req.method = "GET";
        img->req.url = img->url;
        img->req.on_done = on_img;
        img->req.user = img;
        img->req.retry_count = PAV_NET_RETRY_MAX - 1;
        img->req.timeout_ms = caps.timeout_ms;
        img->req.body_max = caps.image_max;
        if (ca_file != NULL && ca_file[0] != '\0' && same_origin(plan.urls[i], mail_origin)) {
            img->req.ca_file = ca_file;
        }
        watch(&img->req, gen);
        if (img->req.cancelled) {
            continue;
        }
        pthread_mutex_lock(&batch->mu);
        batch->left++;
        pthread_mutex_unlock(&batch->mu);
        if (pav_net_request(&img->req) != 0) {
            pthread_mutex_lock(&batch->mu);
            if (batch->left > 0) {
                batch->left--;
            }
            pthread_cond_signal(&batch->cv);
            pthread_mutex_unlock(&batch->mu);
            unwatch(&img->req);
            continue;
        }
        img->submitted = 1;
    }
    wait_batch(batch, gen, start, caps.budget_ms);
    for (i = 0; i < plan.nurls; i++) {
        ImgFetch *img = &batch->imgs[i];
        unsigned char *got = NULL;
        size_t got_n = 0;
        char mime[32];
        const char *okmime;
        int current;

        if (img->ok || !img->challenged) {
            continue;
        }
        pthread_mutex_lock(&g_mu);
        current = g_gen;
        pthread_mutex_unlock(&g_mu);
        if (current != gen) {
            break;
        }
        {
            int attempt;

            for (attempt = 0; attempt < 3 && !img->ok; attempt++) {
                free(got);
                got = NULL;
                got_n = 0;
                mime[0] = '\0';
                if (pav_browser_fetch(img->url[0] != '\0' ? img->url : img->orig, caps.timeout_ms, &got, &got_n, mime,
                                      sizeof(mime)) != 0) {
                    continue;
                }
                okmime = accept_mime(mime[0] != '\0' ? mime : NULL, got, got_n);
                if (okmime != NULL) {
                    (void)take_bytes(img, okmime, got, got_n);
                }
            }
        }
        free(got);
    }
    memset(repl, 0, sizeof(repl));
    {
        char ra[256];

        ra[0] = '\0';
        (void)email_ra(email_rowid, ra, sizeof(ra));
        for (i = 0; i < plan.nurls; i++) {
            char hash[65];

            if (batch->imgs[i].ok && batch->imgs[i].raw != NULL && batch->imgs[i].mime[0] != '\0') {
                (void)pav_remote_cache_put(email_rowid, batch->imgs[i].orig, batch->imgs[i].raw, batch->imgs[i].nbytes,
                                           batch->imgs[i].mime);
            }
            if (!batch->imgs[i].ok) {
                continue;
            }
            if (used + batch->imgs[i].nbytes > caps.total_max) {
                continue;
            }
            if (ra[0] == '\0' || pav_remote_cache_hash(email_rowid, batch->imgs[i].orig, hash, sizeof(hash)) != 0) {
                continue;
            }
            used += batch->imgs[i].nbytes;
            repl[i] = make_blob_url(ra, hash);
            if (repl[i] != NULL) {
                count++;
            }
        }
    }
    for (i = 0; i < REMOTE_FETCH_MAX; i++) {
        free(batch->imgs[i].data_url);
        free(batch->imgs[i].raw);
    }
    pthread_mutex_destroy(&batch->mu);
    pthread_cond_destroy(&batch->cv);
    free(batch);
    if (count <= 0 || apply_plan(html, &plan, repl, &doc, embedded) != 0) {
        for (i = 0; i < REMOTE_FETCH_MAX; i++) {
            free(repl[i]);
        }
        plan_clear(&plan);
        free(doc);
        *embedded = 0;
        return count < 0 ? -1 : 0;
    }
    for (i = 0; i < REMOTE_FETCH_MAX; i++) {
        free(repl[i]);
    }
    plan_clear(&plan);
    if (*embedded <= 0 || plan_html(doc, &check, caps.fetch_max) != 0 || check.nspans > 0) {
        plan_clear(&check);
        free(doc);
        *embedded = 0;
        return 0;
    }
    plan_clear(&check);
    if (!install_html(email_rowid, doc, gen)) {
        *embedded = 0;
        return 0;
    }
    pav_log("mail", PAV_INFO, 1, "remote images %d", *embedded);
    return 0;
}

void pav_remote_fetch_free(PavFetchedRemote *rows, size_t n) {
    size_t i;

    if (rows == NULL) {
        return;
    }
    for (i = 0; i < n; i++) {
        free(rows[i].url);
        free(rows[i].bytes);
    }
    free(rows);
}

int pav_remote_fetch_html(int64_t email_rowid, const char *html, const char *ca_file, const char *mail_origin,
                          PavFetchedRemote **out, size_t *n) {
    RemotePlan plan;
    RemoteBatch *batch = NULL;
    PavFetchedRemote *rows = NULL;
    size_t i;
    size_t got = 0;
    int64_t start;
    int gen;
    LoadCaps caps = saved_caps();

    if (out == NULL || n == NULL) {
        return -1;
    }
    *out = NULL;
    *n = 0;
    if (html == NULL || html[0] == '\0') {
        return 0;
    }
    if (plan_html(html, &plan, caps.fetch_max) != 0) {
        return -1;
    }
    if (plan.nurls == 0) {
        plan_clear(&plan);
        return 0;
    }
    batch = calloc(1, sizeof(*batch));
    rows = calloc(plan.nurls, sizeof(*rows));
    if (batch == NULL || rows == NULL) {
        free(batch);
        free(rows);
        plan_clear(&plan);
        return -1;
    }
    pthread_mutex_init(&batch->mu, NULL);
    pthread_cond_init(&batch->cv, NULL);
    gen = pav_remote_view_generation();
    start = pav_now_ms();
    for (i = 0; i < plan.nurls; i++) {
        ImgFetch *img = &batch->imgs[i];

        img->batch = batch;
        img->ca_file = ca_file;
        img->mail_origin = mail_origin;
        img->gen = gen;
        img->hop = 0;
        img->image_max = caps.image_max;
        if (strlen(plan.urls[i]) > REMOTE_URL_MAX) {
            continue;
        }
        memcpy(img->url, plan.urls[i], strlen(plan.urls[i]) + 1);
        memcpy(img->orig, plan.urls[i], strlen(plan.urls[i]) + 1);
        {
            unsigned char *cached = NULL;
            size_t cached_n = 0;
            char mime[32];

            if (pav_remote_cache_get(email_rowid, img->orig, &cached, &cached_n, mime, sizeof(mime)) == 0) {
                const char *okmime = accept_mime(mime[0] != '\0' ? mime : NULL, cached, cached_n);

                if (okmime != NULL && take_bytes(img, okmime, cached, cached_n) == 0) {
                    free(cached);
                    continue;
                }
                free(cached);
            }
        }
        img->req.method = "GET";
        img->req.url = img->url;
        img->req.on_done = on_img;
        img->req.user = img;
        img->req.retry_count = PAV_NET_RETRY_MAX - 1;
        img->req.timeout_ms = caps.timeout_ms;
        img->req.body_max = caps.image_max;
        if (ca_file != NULL && ca_file[0] != '\0' && same_origin(plan.urls[i], mail_origin)) {
            img->req.ca_file = ca_file;
        }
        watch(&img->req, gen);
        if (img->req.cancelled) {
            continue;
        }
        pthread_mutex_lock(&batch->mu);
        batch->left++;
        pthread_mutex_unlock(&batch->mu);
        if (pav_net_request(&img->req) != 0) {
            pthread_mutex_lock(&batch->mu);
            if (batch->left > 0) {
                batch->left--;
            }
            pthread_cond_signal(&batch->cv);
            pthread_mutex_unlock(&batch->mu);
            unwatch(&img->req);
            continue;
        }
        img->submitted = 1;
    }
    wait_batch(batch, gen, start, caps.budget_ms);
    for (i = 0; i < plan.nurls; i++) {
        ImgFetch *img = &batch->imgs[i];
        unsigned char *got_bytes = NULL;
        size_t got_n = 0;
        char mime[32];
        const char *okmime;

        if (img->ok || !img->challenged) {
            continue;
        }
        {
            int attempt;

            for (attempt = 0; attempt < 3 && !img->ok; attempt++) {
                free(got_bytes);
                got_bytes = NULL;
                got_n = 0;
                mime[0] = '\0';
                if (pav_browser_fetch(img->url[0] != '\0' ? img->url : img->orig, caps.timeout_ms, &got_bytes, &got_n,
                                      mime, sizeof(mime)) != 0) {
                    continue;
                }
                okmime = accept_mime(mime[0] != '\0' ? mime : NULL, got_bytes, got_n);
                if (okmime != NULL) {
                    (void)take_bytes(img, okmime, got_bytes, got_n);
                }
            }
        }
        free(got_bytes);
    }
    for (i = 0; i < plan.nurls; i++) {
        if (batch->imgs[i].ok && batch->imgs[i].raw != NULL && batch->imgs[i].mime[0] != '\0') {
            (void)pav_remote_cache_put(email_rowid, batch->imgs[i].orig, batch->imgs[i].raw, batch->imgs[i].nbytes,
                                       batch->imgs[i].mime);
            rows[got].url = dup_text(batch->imgs[i].orig);
            rows[got].bytes = batch->imgs[i].raw;
            rows[got].n = batch->imgs[i].nbytes;
            snprintf(rows[got].mime, sizeof(rows[got].mime), "%s", batch->imgs[i].mime);
            batch->imgs[i].raw = NULL;
            if (rows[got].url != NULL) {
                got++;
            } else {
                free(rows[got].bytes);
                rows[got].bytes = NULL;
            }
        }
    }
    for (i = 0; i < REMOTE_FETCH_MAX; i++) {
        free(batch->imgs[i].data_url);
        free(batch->imgs[i].raw);
    }
    pthread_mutex_destroy(&batch->mu);
    pthread_cond_destroy(&batch->cv);
    free(batch);
    plan_clear(&plan);
    *out = rows;
    *n = got;
    return 0;
}
