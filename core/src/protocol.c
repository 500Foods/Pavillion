#include "pavillion.h"
#include "dispatch.h"
#include "pav_blob.h"
#include "pav_body.h"
#include "pav_icon.h"
#include "pav_platform.h"
#include "themes.h"

#include <jansson.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fill_bytes(PavBytes *out, int status, const char *content_type, const void *body, size_t n) {
    char headers[256];
    int wrote;

    wrote = snprintf(headers, sizeof(headers), "{\"Content-Type\":\"%s\",\"Cache-Control\":\"no-store\"}",
                     content_type != NULL ? content_type : "text/plain");
    if (wrote < 0 || (size_t)wrote >= sizeof(headers)) {
        return -1;
    }
    out->status = status;
    out->headers_json = malloc((size_t)wrote + 1);
    out->body = n > 0 ? malloc(n) : NULL;
    if (out->headers_json == NULL || (n > 0 && out->body == NULL)) {
        free(out->headers_json);
        free(out->body);
        out->headers_json = NULL;
        out->body = NULL;
        out->body_len = 0;
        return -1;
    }
    memcpy(out->headers_json, headers, (size_t)wrote + 1);
    if (n > 0) {
        memcpy(out->body, body, n);
    }
    out->body_len = n;
    return 0;
}

static int fill_text(PavBytes *out, const void *body, size_t n) {
    char headers[256];
    int wrote;

    wrote = snprintf(headers, sizeof(headers),
                     "{\"Content-Type\":\"text/plain; charset=utf-8\",\"Cache-Control\":\"no-store\","
                     "\"Content-Length\":\"%zu\",\"Access-Control-Allow-Origin\":\"*\"}",
                     n);
    if (wrote < 0 || (size_t)wrote >= sizeof(headers)) {
        return -1;
    }
    out->status = 200;
    out->headers_json = malloc((size_t)wrote + 1);
    out->body = malloc(n + 1);
    if (out->headers_json == NULL || out->body == NULL) {
        free(out->headers_json);
        free(out->body);
        out->headers_json = NULL;
        out->body = NULL;
        out->body_len = 0;
        return -1;
    }
    memcpy(out->headers_json, headers, (size_t)wrote + 1);
    if (n > 0 && body != NULL) {
        memcpy(out->body, body, n);
    }
    ((char *)out->body)[n] = '\0';
    out->body_len = n;
    return 0;
}

static int fill_html(PavBytes *out, const void *body, size_t n, const char *script_nonce) {
    char headers[768];
    int wrote;

    if (script_nonce != NULL) {
        wrote = snprintf(headers, sizeof(headers),
                         "{\"Content-Type\":\"text/html; charset=utf-8\",\"Cache-Control\":\"no-store\","
                         "\"Content-Length\":\"%zu\","
                         "\"Access-Control-Allow-Origin\":\"*\","
                         "\"Content-Security-Policy\":\"default-src 'none'; script-src 'nonce-%s'; "
                         "img-src pav-cid: pav-blob: data:; style-src 'unsafe-inline'; font-src data:; "
                         "frame-src pav-link:\"}",
                         n, script_nonce);
    } else {
        wrote = snprintf(headers, sizeof(headers),
                         "{\"Content-Type\":\"text/html; charset=utf-8\",\"Cache-Control\":\"no-store\","
                         "\"Content-Length\":\"%zu\","
                         "\"Access-Control-Allow-Origin\":\"*\","
                         "\"Content-Security-Policy\":\"default-src 'none'; img-src pav-cid: pav-blob: data:; "
                         "style-src 'unsafe-inline'; font-src data:; frame-src pav-link:\"}",
                         n);
    }
    if (wrote < 0 || (size_t)wrote >= sizeof(headers)) {
        return -1;
    }
    out->status = 200;
    out->headers_json = malloc((size_t)wrote + 1);
    out->body = malloc(n + 1);
    if (out->headers_json == NULL || out->body == NULL) {
        free(out->headers_json);
        free(out->body);
        out->headers_json = NULL;
        out->body = NULL;
        out->body_len = 0;
        return -1;
    }
    memcpy(out->headers_json, headers, (size_t)wrote + 1);
    if (n > 0 && body != NULL) {
        memcpy(out->body, body, n);
    }
    ((char *)out->body)[n] = '\0';
    out->body_len = n;
    return 0;
}

static int fill_status(PavBytes *out, int status, const char *body) {
    const char *headers = "{\"Content-Type\":\"text/plain\",\"Cache-Control\":\"no-store\"}";
    size_t n = body != NULL ? strlen(body) : 0;

    out->status = status;
    out->headers_json = malloc(strlen(headers) + 1);
    out->body = n > 0 ? malloc(n) : NULL;
    if (out->headers_json == NULL || (n > 0 && out->body == NULL)) {
        free(out->headers_json);
        free(out->body);
        out->headers_json = NULL;
        out->body = NULL;
        out->body_len = 0;
        return -1;
    }
    memcpy(out->headers_json, headers, strlen(headers) + 1);
    if (n > 0) {
        memcpy(out->body, body, n);
    }
    out->body_len = n;
    return 0;
}

static int hex_val(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

static int pct_decode(const char *in, char *out, size_t cap) {
    size_t o = 0;

    if (in == NULL || out == NULL || cap < 2) {
        return -1;
    }
    while (*in != '\0') {
        unsigned char c = (unsigned char)*in;

        if (c == '%') {
            int hi;
            int lo;

            if (in[1] == '\0' || in[2] == '\0') {
                return -1;
            }
            hi = hex_val(in[1]);
            lo = hex_val(in[2]);
            if (hi < 0 || lo < 0) {
                return -1;
            }
            c = (unsigned char)((hi << 4) | lo);
            in += 3;
        } else {
            in++;
        }
        if (c == 0 || o + 1 >= cap) {
            return -1;
        }
        out[o++] = (char)c;
    }
    if (o == 0) {
        return -1;
    }
    out[o] = '\0';
    return 0;
}

static int hash_ok(const char *hash) {
    size_t i;

    if (hash == NULL || strlen(hash) != 64) {
        return 0;
    }
    for (i = 0; i < 64; i++) {
        char c = hash[i];

        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return 0;
        }
    }
    return 1;
}

/* Tauri may hand C pav-blob://…, pav-blob://localhost/…, or
   http(s)://pav-blob.localhost/…. Same forms pav-asset already accepts. */
static int scheme_rest(const char *url, const char *scheme, const char **rest_out) {
    size_t slen;
    const char *rest;
    char expect[64];
    const char *host;
    const char *slash;
    size_t host_n;

    if (url == NULL || scheme == NULL || rest_out == NULL) {
        return -1;
    }
    slen = strlen(scheme);
    if (strncmp(url, scheme, slen) == 0 && url[slen] == ':') {
        rest = url + slen + 1;
        while (*rest == '/') {
            rest++;
        }
        if (strncmp(rest, "localhost/", 10) == 0) {
            rest += 10;
        }
        while (*rest == '/') {
            rest++;
        }
        *rest_out = rest;
        return rest[0] != '\0' ? 0 : -1;
    }
    if (strncmp(url, "https://", 8) == 0) {
        host = url + 8;
    } else if (strncmp(url, "http://", 7) == 0) {
        host = url + 7;
    } else {
        return -1;
    }
    slash = strchr(host, '/');
    if (slash == NULL) {
        return -1;
    }
    host_n = (size_t)(slash - host);
    if (snprintf(expect, sizeof(expect), "%s.localhost", scheme) < 0 ||
        host_n != strlen(expect) || strncmp(host, expect, host_n) != 0) {
        return -1;
    }
    rest = slash + 1;
    while (*rest == '/') {
        rest++;
    }
    *rest_out = rest;
    return rest[0] != '\0' ? 0 : -1;
}

static int blob_id_ok(const char *id) {
    size_t i;
    size_t n;

    if (id == NULL || id[0] == '\0') {
        return 0;
    }
    n = strlen(id);
    if (n > 255 || strcmp(id, ".") == 0 || strcmp(id, "..") == 0) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)id[i];

        if (c < 0x21 || c == '/' || c == '\\' || c == 0x7f) {
            return 0;
        }
    }
    return 1;
}

/* pav-blob://<raId>/<blobId>. raId may contain a slash. The blob id is the last segment. */
static int parse_pav_blob(const char *url, char *ra, size_t ra_cap, char *hash, size_t hash_cap) {
    const char *rest;
    const char *slash;
    char raw_ra[512];
    size_t n;

    if (scheme_rest(url, "pav-blob", &rest) != 0) {
        return -1;
    }
    slash = strrchr(rest, '/');
    if (slash == NULL || slash == rest || slash[1] == '\0') {
        return -1;
    }
    n = (size_t)(slash - rest);
    if (n == 0 || n >= sizeof(raw_ra)) {
        return -1;
    }
    memcpy(raw_ra, rest, n);
    raw_ra[n] = '\0';
    if (pct_decode(raw_ra, ra, ra_cap) != 0 || pct_decode(slash + 1, hash, hash_cap) != 0 || !blob_id_ok(hash)) {
        return -1;
    }
    return 0;
}

static int handle_pav_blob(json_t *root, PavBytes *out) {
    const char *url = json_string_value(json_object_get(root, "url"));
    char ra[256];
    char hash[256];
    char mime[128];
    unsigned char *bytes = NULL;
    size_t n = 0;
    int got;
    int rc;

    if (parse_pav_blob(url, ra, sizeof(ra), hash, sizeof(hash)) != 0) {
        return fill_status(out, 404, "not found");
    }
    if (hash_ok(hash)) {
        got = pav_blob_read(ra, hash, &bytes, &n, mime, sizeof(mime));
        if (got != 0) {
            free(bytes);
            bytes = NULL;
            n = 0;
            got = pav_contact_photo_read(ra, hash, &bytes, &n, mime, sizeof(mime));
        }
    } else {
        got = pav_contact_photo_read(ra, hash, &bytes, &n, mime, sizeof(mime));
    }
    if (got != 0 || bytes == NULL) {
        free(bytes);
        return fill_status(out, got < 0 ? 500 : 404, got < 0 ? "error" : "not found");
    }
    rc = fill_bytes(out, 200, mime[0] != '\0' ? mime : "application/octet-stream", bytes, n);
    free(bytes);
    return rc;
}

/* pav-cid://<rowid>/<cid>. The cid is one percent-encoded path segment. */
static int parse_pav_cid(const char *url, int64_t *rowid_out, char *cid, size_t cid_cap) {
    const char *rest;
    const char *slash;
    const char *digits;
    int64_t rowid = 0;
    size_t o = 0;

    if (url == NULL || cid == NULL || cid_cap < 2 || scheme_rest(url, "pav-cid", &rest) != 0) {
        return -1;
    }
    slash = strchr(rest, '/');
    if (slash == NULL || slash == rest || slash[1] == '\0' || strchr(slash + 1, '/') != NULL) {
        return -1;
    }
    digits = rest;
    if (digits[0] < '1' || digits[0] > '9') {
        return -1;
    }
    for (; digits < slash; digits++) {
        int digit;

        if (*digits < '0' || *digits > '9') {
            return -1;
        }
        digit = *digits - '0';
        if (rowid > (INT64_MAX - digit) / 10) {
            return -1;
        }
        rowid = rowid * 10 + digit;
    }
    rest = slash + 1;
    while (*rest != '\0') {
        unsigned char c = (unsigned char)*rest;

        if (c == '%') {
            int hi;
            int lo;

            if (rest[1] == '\0' || rest[2] == '\0') {
                return -1;
            }
            hi = hex_val(rest[1]);
            lo = hex_val(rest[2]);
            if (hi < 0 || lo < 0) {
                return -1;
            }
            c = (unsigned char)((hi << 4) | lo);
            rest += 3;
        } else {
            rest++;
        }
        if (c == 0 || o + 1 >= cid_cap) {
            return -1;
        }
        cid[o++] = (char)c;
    }
    if (o == 0) {
        return -1;
    }
    cid[o] = '\0';
    *rowid_out = rowid;
    return 0;
}

static int handle_pav_cid(json_t *root, PavBytes *out) {
    const char *url = json_string_value(json_object_get(root, "url"));
    int64_t rowid = 0;
    char cid[512];
    char mime[128];
    unsigned char *bytes = NULL;
    size_t n = 0;
    int got;
    int rc;

    if (parse_pav_cid(url, &rowid, cid, sizeof(cid)) != 0) {
        return fill_status(out, 404, "not found");
    }
    got = pav_cid_read(rowid, cid, &bytes, &n, mime, sizeof(mime));
    if (got != 0 || bytes == NULL) {
        free(bytes);
        return fill_status(out, got < 0 ? 500 : 404, got < 0 ? "error" : "not found");
    }
    rc = fill_bytes(out, 200, mime[0] != '\0' ? mime : "application/octet-stream", bytes, n);
    free(bytes);
    return rc;
}

/* pav-link://<paneId>/<n>. paneId is 1..64 of [A-Za-z0-9_-]. n is a decimal
   integer from 0 through 2^53-1. Anything else is 404 and emits nothing. */
static int pane_char(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' ||
           c == '-';
}

static int parse_pav_link(const char *url, char *pane, size_t pane_cap, unsigned long long *n_out) {
    static const char prefix[] = "pav-link://";
    const unsigned long long max_n = 9007199254740991ULL;
    const char *rest;
    const char *slash;
    const char *digits;
    size_t pane_len;
    size_t i;
    unsigned long long n = 0;

    if (url == NULL || strncmp(url, prefix, sizeof(prefix) - 1) != 0) {
        return -1;
    }
    rest = url + (sizeof(prefix) - 1);
    slash = strchr(rest, '/');
    if (slash == NULL || slash == rest) {
        return -1;
    }
    pane_len = (size_t)(slash - rest);
    if (pane_len < 1 || pane_len > 64 || pane_len + 1 > pane_cap) {
        return -1;
    }
    for (i = 0; i < pane_len; i++) {
        if (!pane_char(rest[i])) {
            return -1;
        }
    }
    digits = slash + 1;
    if (digits[0] == '\0') {
        return -1;
    }
    for (; *digits != '\0'; digits++) {
        unsigned digit;

        if (*digits < '0' || *digits > '9') {
            return -1;
        }
        digit = (unsigned)(*digits - '0');
        if (n > (max_n - digit) / 10ULL) {
            return -1;
        }
        n = n * 10ULL + digit;
    }
    memcpy(pane, rest, pane_len);
    pane[pane_len] = '\0';
    *n_out = n;
    return 0;
}

static int handle_pav_theme(json_t *root, PavBytes *out) {
    const char *url = json_string_value(json_object_get(root, "url"));
    void *body = NULL;
    size_t len = 0;
    const char *type = NULL;
    int rc;

    if (pav_theme_read_asset(url, &body, &len, &type) != 0) {
        return fill_status(out, 404, "not found");
    }
    rc = fill_bytes(out, 200, type, body, len);
    free(body);
    return rc;
}

static int handle_pav_asset(json_t *root, PavBytes *out) {
    const char *url = json_string_value(json_object_get(root, "url"));
    void *body = NULL;
    size_t len = 0;
    const char *type = NULL;
    int rc;

    if (pav_icon_read_asset(url, &body, &len, &type) != 0) {
        return fill_status(out, 404, "not found");
    }
    rc = fill_bytes(out, 200, type, body, len);
    free(body);
    return rc;
}

static int handle_pav_system(json_t *root, PavBytes *out) {
    const char *url = json_string_value(json_object_get(root, "url"));
    const void *body = NULL;
    size_t len = 0;
    const char *type = NULL;

    if (pav_icon_read_system(url, &body, &len, &type) != 0) {
        return fill_status(out, 404, "not found");
    }
    return fill_bytes(out, 200, type, body, len);
}

/* pav-html://<paneId>/<rowid> with an optional ?s= and 32 lowercase hex,
   and an optional &print=1 after that nonce. paneId matches pav-link. rowid
   is a positive decimal int64 with no leading zero. Anything else in the
   query is refused. nonce is cleared when absent. print is 0 or 1. */
static int parse_pav_html(const char *url, char *pane, size_t pane_cap, int64_t *rowid_out, char *nonce,
                          size_t nonce_cap, int *print_out) {
    static const char prefix[] = "pav-html://";
    const char *rest;
    const char *slash;
    const char *digits;
    size_t pane_len;
    size_t i;
    int64_t rowid = 0;

    if (nonce == NULL || nonce_cap < 33 || print_out == NULL) {
        return -1;
    }
    nonce[0] = '\0';
    *print_out = 0;
    if (url == NULL || strncmp(url, prefix, sizeof(prefix) - 1) != 0) {
        return -1;
    }
    rest = url + (sizeof(prefix) - 1);
    slash = strchr(rest, '/');
    if (slash == NULL || slash == rest) {
        return -1;
    }
    pane_len = (size_t)(slash - rest);
    if (pane_len < 1 || pane_len > 64 || pane_len + 1 > pane_cap) {
        return -1;
    }
    for (i = 0; i < pane_len; i++) {
        if (!pane_char(rest[i])) {
            return -1;
        }
    }
    digits = slash + 1;
    if (digits[0] < '1' || digits[0] > '9') {
        return -1;
    }
    for (; *digits != '\0' && *digits != '?'; digits++) {
        int digit;

        if (*digits < '0' || *digits > '9') {
            return -1;
        }
        digit = *digits - '0';
        if (rowid > (INT64_MAX - digit) / 10) {
            return -1;
        }
        rowid = rowid * 10 + digit;
    }
    if (*digits == '?') {
        size_t k;

        if (strncmp(digits, "?s=", 3) != 0) {
            return -1;
        }
        for (k = 0; k < 32; k++) {
            char c = digits[3 + k];

            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
                return -1;
            }
            nonce[k] = c;
        }
        if (digits[35] == '\0') {
            nonce[32] = '\0';
        } else if (strcmp(digits + 35, "&print=1") == 0) {
            nonce[32] = '\0';
            *print_out = 1;
        } else {
            return -1;
        }
    }
    memcpy(pane, rest, pane_len);
    pane[pane_len] = '\0';
    *rowid_out = rowid;
    return 0;
}

static int handle_pav_html(json_t *root, PavBytes *out) {
    const char *url = json_string_value(json_object_get(root, "url"));
    char pane[65];
    char nonce[33];
    int64_t rowid = 0;
    char *body = NULL;
    size_t n = 0;
    int served;
    int rc;
    int print = 0;
    const char *script_nonce;

    if (parse_pav_html(url, pane, sizeof(pane), &rowid, nonce, sizeof(nonce), &print) != 0) {
        return fill_status(out, 404, "not found");
    }
    if (strcmp(pane, "print") == 0) {
        if (rowid != 1 || nonce[0] != '\0' || print) {
            return fill_status(out, 404, "not found");
        }
        served = pav_print_serve(&body, &n);
        if (served == 1) {
            free(body);
            return fill_status(out, 404, "not found");
        }
        if (served != 0 || body == NULL) {
            free(body);
            return fill_status(out, 500, "error");
        }
        rc = fill_html(out, body, n, NULL);
        free(body);
        return rc;
    }
    if (print && nonce[0] == '\0') {
        return fill_status(out, 404, "not found");
    }
    script_nonce = nonce[0] != '\0' ? nonce : NULL;
    served = pav_html_serve(rowid, pane, script_nonce, print, &body, &n);
    if (served == 1) {
        free(body);
        return fill_status(out, 404, "not found");
    }
    if (served != 0 || body == NULL) {
        free(body);
        return fill_status(out, 500, "error");
    }
    if (strcmp(pane, "header") == 0 || strcmp(pane, "source") == 0) {
        rc = fill_text(out, body, n);
    } else {
        rc = fill_html(out, body, n, script_nonce);
    }
    free(body);
    return rc;
}

static int handle_pav_link(json_t *root, PavBytes *out) {
    const char *url = json_string_value(json_object_get(root, "url"));
    char pane[65];
    char payload[160];
    unsigned long long n = 0;
    int wrote;

    if (parse_pav_link(url, pane, sizeof(pane), &n) != 0) {
        return fill_status(out, 404, "not found");
    }
    wrote = snprintf(payload, sizeof(payload), "{\"paneId\":\"%s\",\"n\":%llu}", pane, n);
    if (wrote < 0 || (size_t)wrote >= sizeof(payload)) {
        return fill_status(out, 404, "not found");
    }
    (void)pav_event_post("link.clicked", payload);
    return fill_status(out, 204, NULL);
}

int pav_protocol(const char *req_json, PavBytes *out) {
    json_error_t jerr;
    json_t *root;
    const char *scheme;
    int rc;

    if (out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof(*out));
    root = req_json != NULL ? json_loads(req_json, 0, &jerr) : NULL;
    if (!json_is_object(root)) {
        json_decref(root);
        return fill_status(out, 404, "not found");
    }
    scheme = json_string_value(json_object_get(root, "scheme"));
    if (scheme != NULL && strcmp(scheme, "pav-blob") == 0) {
        rc = handle_pav_blob(root, out);
    } else if (scheme != NULL && strcmp(scheme, "pav-cid") == 0) {
        rc = handle_pav_cid(root, out);
    } else if (scheme != NULL && strcmp(scheme, "pav-link") == 0) {
        rc = handle_pav_link(root, out);
    } else if (scheme != NULL && strcmp(scheme, "pav-html") == 0) {
        rc = handle_pav_html(root, out);
    } else if (scheme != NULL && strcmp(scheme, "pav-theme") == 0) {
        rc = handle_pav_theme(root, out);
    } else if (scheme != NULL && strcmp(scheme, "pav-asset") == 0) {
        rc = handle_pav_asset(root, out);
    } else if (scheme != NULL && strcmp(scheme, "pav-system") == 0) {
        rc = handle_pav_system(root, out);
    } else {
        rc = fill_status(out, 404, "not found");
    }
    json_decref(root);
    return rc;
}

/* http or https, no userinfo, no whitespace or quotes. The URL is not logged. */
static int http_url_ok(const char *url) {
    const char *rest;
    size_t n;
    size_t i;

    if (url == NULL) {
        return 0;
    }
    n = strlen(url);
    if (n < 8 || n > 8192) {
        return 0;
    }
    if (strncmp(url, "https://", 8) == 0) {
        rest = url + 8;
    } else if (strncmp(url, "http://", 7) == 0) {
        rest = url + 7;
    } else {
        return 0;
    }
    if (rest[0] == '\0' || rest[0] == '/' || rest[0] == '.') {
        return 0;
    }
    for (i = 0; url[i] != '\0'; i++) {
        unsigned char c = (unsigned char)url[i];

        if (c <= 0x20 || c == 0x7f || c == '\\' || c == '"' || c == '\'' || c == '`' || c == '<' || c == '>' ||
            c == '@') {
            return 0;
        }
    }
    return 1;
}

int pav_cmd_link_open(json_t *args, json_t **data, PavError *err) {
    const char *key;
    json_t *value;
    const char *url = NULL;
    int saw = 0;
    const PavPlatform *platform;

    if (!json_is_object(args)) {
        pav_error_set(err, "bad_args", "arguments are not an object", 0);
        return -1;
    }
    json_object_foreach(args, key, value) {
        if (strcmp(key, "url") == 0) {
            if (!json_is_string(value)) {
                pav_error_set(err, "bad_args", "url must be http or https", 0);
                return -1;
            }
            url = json_string_value(value);
            saw = 1;
        } else {
            char buf[128];

            snprintf(buf, sizeof(buf), "unknown argument %s", key);
            pav_error_set(err, "bad_args", buf, 0);
            return -1;
        }
    }
    if (!saw || !http_url_ok(url)) {
        pav_error_set(err, "bad_args", "url must be http or https", 0);
        return -1;
    }
    platform = pav_platform();
    if (platform == NULL || platform->open_url == NULL || platform->open_url(url) != 0) {
        pav_error_set(err, "internal", "cannot open url", 0);
        return -1;
    }
    *data = json_object();
    if (*data == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    return 0;
}
