#define _POSIX_C_SOURCE 200809L

#include "account.h"
#include "dispatch.h"
#include "pav_auth.h"
#include "pav_cfg.h"
#include "pav_config.h"
#include "pav_net.h"
#include "pav_secret.h"
#include "pav_jmap.h"
#include "pav_platform.h"
#include "pav_activity.h"
#include "pavillion.h"

#include <jansson.h>

#include <errno.h>
#include <strings.h>
#include <pthread.h>
#include <stdio.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int done;
    int status_code;
    char *body;
    size_t body_len;
    char location[2048];
    char content_type[128];
} TestWait;

/* Length of "scheme://authority" in url, or 0 when url has no scheme. */
static size_t url_origin_len(const char *url) {
    const char *p = strstr(url, "://");
    if (p == NULL) return 0;
    p += 3;
    while (*p != '\0' && *p != '/' && *p != '?' && *p != '#') p++;
    return (size_t)(p - url);
}

/* The host[:port] of url into out ("" when there is none). */
void pav_account_test_host(const char *url, char *out, size_t len) {
    const char *start = url != NULL ? strstr(url, "://") : NULL;
    size_t n;

    if (len == 0) return;
    out[0] = '\0';
    if (start == NULL) return;
    start += 3;
    n = url_origin_len(url) - (size_t)(start - url);
    if (memchr(start, '@', n) != NULL) {               /* never log userinfo */
        const char *at = memchr(start, '@', n);
        n -= (size_t)(at + 1 - start);
        start = at + 1;
    }
    if (n >= len) n = len - 1;
    memcpy(out, start, n);
    out[n] = '\0';
}

/* Resolve a Location value against the request URL: absolute, "//host/path",
   "/path", or a bare relative path. 0 on success. */
static int resolve_location(const char *base, const char *loc, char *out, size_t len) {
    size_t origin = url_origin_len(base);
    int n;

    if (strstr(loc, "://") != NULL) {
        n = snprintf(out, len, "%s", loc);
    } else if (origin == 0) {
        return -1;
    } else if (loc[0] == '/' && loc[1] == '/') {
        const char *colon = strchr(base, ':');
        n = snprintf(out, len, "%.*s:%s", (int)(colon - base), base, loc);
    } else if (loc[0] == '/') {
        n = snprintf(out, len, "%.*s%s", (int)origin, base, loc);
    } else {
        const char *path = base + origin;
        const char *end = path;
        const char *slash = NULL;
        while (*end != '\0' && *end != '?' && *end != '#') {
            if (*end == '/') slash = end;
            end++;
        }
        if (slash == NULL) {
            n = snprintf(out, len, "%.*s/%s", (int)origin, base, loc);
        } else {
            n = snprintf(out, len, "%.*s%s", (int)(slash + 1 - base), base, loc);
        }
    }
    return (n < 0 || (size_t)n >= len) ? -1 : 0;
}

/* One request's state, shared by the waiter and the net thread (API Lock,
   2026-10-19). Freed by whichever lets go last, so a reply that comes after
   the waiter gave up lands in live memory and is dropped. */
typedef struct ReqCtx {
    TestWait w;     /* mu and cv guard everything here */
    PavReq req;
    char url[2048];
    int refs;
    int abandoned;
} ReqCtx;

static int g_wait_ms = 30000;

void pav_account_set_wait_ms(int ms) {
    g_wait_ms = ms > 0 ? ms : 30000;
}

static void req_ctx_release(ReqCtx *c) {
    int last;

    pthread_mutex_lock(&c->w.mu);
    last = --c->refs == 0;
    pthread_mutex_unlock(&c->w.mu);
    if (!last) return;
    if (c->req.headers != NULL) {
        pav_secret_wipe_json(c->req.headers, "Authorization");
        json_decref(c->req.headers);
    }
    free(c->w.body);
    pthread_mutex_destroy(&c->w.mu);
    pthread_cond_destroy(&c->w.cv);
    free(c);
}

static void account_test_done(PavReq *req, void *user) {
    ReqCtx *c = (ReqCtx *)user;
    TestWait *w = &c->w;
    int abandoned;

    pthread_mutex_lock(&w->mu);
    abandoned = c->abandoned;
    if (!abandoned) {
        w->done = 1;
        w->status_code = req->status_code;
        if (req->body_out != NULL) {
            w->body = strdup(req->body_out);
            w->body_len = req->body_out_len;
        }
        if (req->resp_headers != NULL) {
            const char *hkey;
            json_t *hval;

            json_object_foreach(req->resp_headers, hkey, hval) {
                if (!json_is_string(hval)) continue;
                if (strcasecmp(hkey, "Location") == 0) {
                    snprintf(w->location, sizeof(w->location), "%s", json_string_value(hval));
                } else if (strcasecmp(hkey, "Content-Type") == 0) {
                    snprintf(w->content_type, sizeof(w->content_type), "%s", json_string_value(hval));
                }
            }
        }
        pthread_cond_broadcast(&w->cv);
    }
    pthread_mutex_unlock(&w->mu);
    if (abandoned) {
        char host[256];
        pav_account_test_host(c->url, host, sizeof(host));
        pav_log("account", PAV_DEBUG, 2, "late reply dropped (%d from %s)", req->status_code, host);
    } else {
        pav_log("account", PAV_DEBUG, 1, "test response %d", req->status_code);
    }

    if (req->resp_headers != NULL) {
        json_decref(req->resp_headers);
        req->resp_headers = NULL;
    }
    pav_net_free(req->body_out);
    req->body_out = NULL;
    req_ctx_release(c);
}


/* "scheme://host:port", lowercased, with the scheme's default port filled in. */
static void origin_key(const char *url, char *out, size_t len) {
    char hp[256];
    const char *sep = strstr(url, "://");
    size_t slen = sep != NULL ? (size_t)(sep - url) : 0;
    const char *colon;
    const char *port;
    size_t hlen, i;
    int n;

    pav_account_test_host(url, hp, sizeof(hp));
    colon = hp[0] == '[' ? strstr(hp, "]:") : strrchr(hp, ':');
    if (colon != NULL && hp[0] == '[') colon++;
    hlen = colon != NULL ? (size_t)(colon - hp) : strlen(hp);
    if (colon != NULL && colon[1] != '\0') {
        port = colon + 1;
    } else if (slen == 5 && strncasecmp(url, "https", 5) == 0) {
        port = "443";
    } else if (slen == 4 && strncasecmp(url, "http", 4) == 0) {
        port = "80";
    } else {
        port = "";
    }
    n = snprintf(out, len, "%.*s://%.*s:%s", (int)slen, url, (int)hlen, hp, port);
    if (n < 0) {
        out[0] = '\0';
        return;
    }
    for (i = 0; out[i] != '\0'; i++) {
        if (out[i] >= 'A' && out[i] <= 'Z') out[i] = (char)(out[i] - 'A' + 'a');
    }
}

static int looks_like_web_page(const TestWait *w) {
    const char *p = w->body;

    if (strstr(w->content_type, "html") != NULL || strstr(w->content_type, "HTML") != NULL) {
        return 1;
    }
    if (p == NULL) return 0;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return *p == '<';
}

/* One HTTPS request. Fills *w (caller frees w->body). 0 when a reply
   arrived, -1 when the request could not be sent or the wait ran out.
   single_attempt skips the net retry. auth_header, content_type, and
   req_body may be NULL. req_body stays valid until this returns. */
static int request_once(const char *url, const char *method,
                        const char *req_body, size_t req_body_len,
                        const char *auth_header, const char *content_type,
                        const char *ca_file, int single_attempt, int wait_ms,
                        TestWait *w, PavError *err) {
    ReqCtx *c;
    int rc;
    int got;
    struct timespec ts;

    memset(w, 0, sizeof(*w));
    c = calloc(1, sizeof(*c));
    if (c == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    pthread_mutex_init(&c->w.mu, NULL);
    pthread_cond_init(&c->w.cv, NULL);
    c->refs = 1;
    snprintf(c->url, sizeof(c->url), "%s", url);
    c->req.method = method;
    c->req.url = c->url;
    c->req.body = req_body;
    c->req.body_len = req_body_len;
    c->req.ca_file = ca_file;
    c->req.on_done = account_test_done;
    c->req.user = c;
    if (single_attempt) c->req.retry_count = PAV_NET_RETRY_MAX - 1;
    c->req.headers = json_object();
    if (c->req.headers == NULL) {
        req_ctx_release(c);
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    if (auth_header != NULL) {
        json_object_set_new(c->req.headers, "Authorization", json_string(auth_header));
    }
    if (content_type != NULL) {
        json_object_set_new(c->req.headers, "Content-Type", json_string(content_type));
    }

    c->refs = 2; /* this waiter and the net thread */
    rc = pav_net_request(&c->req);
    if (rc != 0) {
        c->refs = 1;
        req_ctx_release(c);
        pav_error_set(err, "internal", "cannot queue request", 0);
        return -1;
    }

    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += wait_ms / 1000;
    ts.tv_nsec += (long)(wait_ms % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec++;
        ts.tv_nsec -= 1000000000L;
    }
    pthread_mutex_lock(&c->w.mu);
    while (!c->w.done) {
        int r = pthread_cond_timedwait(&c->w.cv, &c->w.mu, &ts);
        if (r == ETIMEDOUT) break;
    }
    got = c->w.done;
    if (got) {
        w->done = 1;
        w->status_code = c->w.status_code;
        w->body = c->w.body;
        w->body_len = c->w.body_len;
        memcpy(w->location, c->w.location, sizeof(w->location));
        memcpy(w->content_type, c->w.content_type, sizeof(w->content_type));
        c->w.body = NULL;
    } else {
        c->abandoned = 1;
        c->req.cancelled = 1;
    }
    pthread_mutex_unlock(&c->w.mu);
    req_ctx_release(c);

    if (!got) {
        pav_error_set(err, "network", "the session request timed out", 1);
        return -1;
    }
    return 0;
}

/* GET the session at initial_url, following up to 3 https redirects. The
   Authorization header (NULL: none) is dropped once a redirect changes scheme,
   host, or port. final_url gets the URL that answered; *auth_sent (may be NULL)
   is 1 when that answer was fetched with Authorization. Net must be started. */
static int fetch_session(const char *initial_url, const char *auth_header, const char *ca_file,
                         int single_attempt, int *auth_sent,
                         char *final_url, size_t final_len, PavJmapSession *session,
                         PavError *err) {
    char current_url[2048];
    char errbuf[512];
    TestWait w;
    int ret = -1;
    int redirects;
    int send_auth = auth_header != NULL;
    const int max_requests = 4; /* the first request and at most 3 redirects */

    memset(&w, 0, sizeof(w));
    snprintf(current_url, sizeof(current_url), "%s", initial_url);

    for (redirects = 0; redirects < max_requests; redirects++) {
        free(w.body);
        w.body = NULL;
        if (request_once(current_url, "GET", NULL, 0, send_auth ? auth_header : NULL, NULL,
                         ca_file, single_attempt, g_wait_ms, &w, err) != 0) {
            goto done;
        }

        if (w.status_code == 302 || w.status_code == 301 ||
            w.status_code == 307 || w.status_code == 308) {
            char next[2048];
            char from_key[300];
            char to_key[300];

            if (redirects == max_requests - 1) {
                pav_error_set(err, "server", "too many redirects", 0);
                goto done;
            }
            if (w.location[0] == '\0') {
                char msg[256];
                snprintf(msg, sizeof(msg), "redirect %d without Location", w.status_code);
                pav_error_set(err, "server", msg, 0);
                goto done;
            }
            if (resolve_location(current_url, w.location, next, sizeof(next)) != 0) {
                pav_error_set(err, "server", "redirect target is invalid", 0);
                goto done;
            }
            if (strncmp(next, "https://", 8) != 0) {
                pav_error_set(err, "server", "redirect target is not https", 0);
                goto done;
            }
            origin_key(current_url, from_key, sizeof(from_key));
            origin_key(next, to_key, sizeof(to_key));
            if (send_auth && strcmp(from_key, to_key) != 0) {
                char from_host[256];
                char to_host[256];
                pav_account_test_host(current_url, from_host, sizeof(from_host));
                pav_account_test_host(next, to_host, sizeof(to_host));
                pav_log("account", PAV_DEBUG, 2,
                        "redirect leaves %s for %s: Authorization dropped", from_host, to_host);
                send_auth = 0;
            }
            pav_log("account", PAV_DEBUG, 2, "test redirect %d to %s", w.status_code, next);
            memcpy(current_url, next, sizeof(current_url));
            continue;
        }
        break;
    }

    if (w.status_code != 200) {
        if (w.status_code == 401) {
            pav_error_set(err, "auth", "credentials rejected", 0);
        } else if (w.status_code == 0) {
            pav_error_set(err, "network", "request failed", 1);
        } else {
            char msg[256];
            snprintf(msg, sizeof(msg), "server returned %d", w.status_code);
            pav_error_set(err, "server", msg, 0);
        }
        goto done;
    }
    if (looks_like_web_page(&w)) {
        pav_error_set(err, "server",
                      "the server returned a web page, not a JMAP session (check the URL)", 0);
        goto done;
    }
    if (pav_jmap_parse_session(w.body, w.body_len, session, errbuf, sizeof(errbuf)) != 0) {
        pav_error_set(err, "internal", "failed to parse session", 0);
        goto done;
    }
    snprintf(final_url, final_len, "%s", current_url);
    if (auth_sent != NULL) {
        *auth_sent = send_auth;
    }
    ret = 0;

done:
    free(w.body);
    return ret;
}

static int session_url_for(const char *email, const char *session_url,
                           char *out, size_t out_len) {
    if (session_url != NULL && session_url[0] != '\0') {
        if (strncmp(session_url, "https://", 8) != 0) {
            return -1;
        }
        strncpy(out, session_url, out_len - 1);
        out[out_len - 1] = '\0';
        return 0;
    }
    if (email == NULL || email[0] == '\0') {
        return -1;
    }
    {
        const char *at = strchr(email, '@');
        if (at == NULL) return -1;
        const char *domain = at + 1;
        size_t dlen = strlen(domain);
        if (dlen == 0 || dlen > 253) return -1;
        snprintf(out, out_len, "https://%s/.well-known/jmap", domain);
        pav_log("account", PAV_DEBUG, 0, "session URL from the address domain (well-known)");
    }
    return 0;
}

static const char k_b64chars[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static char *b64_encode_basic(const char *username, const char *password) {
    size_t ulen = username ? strlen(username) : 0;
    size_t plen = password ? strlen(password) : 0;
    size_t raw_len = ulen + 1 + plen;
    char *raw = malloc(raw_len + 1);
    char *encoded;
    size_t enc_len;
    size_t i, o;

    if (raw == NULL) return NULL;
    memcpy(raw, username, ulen);
    raw[ulen] = ':';
    memcpy(raw + ulen + 1, password, plen);
    raw[raw_len] = '\0';

    enc_len = ((raw_len + 2) / 3) * 4;
    encoded = malloc(enc_len + 1);
    if (encoded == NULL) {
        pav_secret_wipe(raw, raw_len);
        free(raw);
        return NULL;
    }

    o = 0;
    for (i = 0; i + 2 < raw_len; i += 3) {
        unsigned char b0 = (unsigned char)raw[i];
        unsigned char b1 = (unsigned char)raw[i + 1];
        unsigned char b2 = (unsigned char)raw[i + 2];
        encoded[o++] = k_b64chars[b0 >> 2];
        encoded[o++] = k_b64chars[((b0 & 0x03) << 4) | (b1 >> 4)];
        encoded[o++] = k_b64chars[((b1 & 0x0f) << 2) | (b2 >> 6)];
        encoded[o++] = k_b64chars[b2 & 0x3f];
    }
    if (i < raw_len) {
        unsigned char b0 = (unsigned char)raw[i];
        encoded[o++] = k_b64chars[b0 >> 2];
        if (i + 1 < raw_len) {
            unsigned char b1 = (unsigned char)raw[i + 1];
            encoded[o++] = k_b64chars[((b0 & 0x03) << 4) | (b1 >> 4)];
            encoded[o++] = k_b64chars[(b1 & 0x0f) << 2];
            encoded[o++] = '=';
        } else {
            encoded[o++] = k_b64chars[(b0 & 0x03) << 4];
            encoded[o++] = '=';
            encoded[o++] = '=';
        }
    }
    encoded[enc_len] = '\0';
    pav_secret_wipe(raw, raw_len);
    free(raw);
    return encoded;
}

static int ci_contains(const char *hay, const char *needle) {
    size_t n;
    size_t i;

    if (hay == NULL || needle == NULL) return 0;
    n = strlen(needle);
    if (n == 0) return 1;
    for (; *hay != '\0'; hay++) {
        for (i = 0; i < n; i++) {
            char a = hay[i];
            char b = needle[i];
            if (a == '\0') return 0;
            if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
            if (a != b) break;
        }
        if (i == n) return 1;
    }
    return 0;
}

/* 200 or 401, JSON, and not an HTML page. A 404 is never JMAP. */
static int is_jmap_answer(int status, const char *ctype, const char *body) {
    const char *p = body;

    if (status != 200 && status != 401) return 0;
    if (ci_contains(ctype, "html")) return 0;
    if (ci_contains(ctype, "json")) return 1;
    if (p == NULL) return 0;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return *p == '{';
}

/* POST an empty method call, no credentials, one attempt, no redirect.
   1 when the host answers as JMAP. */
static int probe_jmap(const char *url, const char *ca_file) {
    static const char body[] = "{\"using\":[],\"methodCalls\":[]}";
    TestWait w;
    PavError err;
    int ok;

    if (url == NULL || strncmp(url, "https://", 8) != 0) return 0;
    memset(&err, 0, sizeof(err));
    if (request_once(url, "POST", body, sizeof(body) - 1, NULL, "application/json",
                     ca_file, 1, g_wait_ms, &w, &err) != 0) {
        return 0;
    }
    ok = is_jmap_answer(w.status_code, w.content_type, w.body);
    free(w.body);
    return ok;
}

/* Keep published when its host answers as JMAP. Otherwise keep the path and
   query and use the host that served the session, when that host answers.
   Same-host URLs are not probed. out receives the chosen URL. */
static void settle_api_url(const char *published, const char *session_url,
                           const char *ca_file, char *out, size_t out_len) {
    char alt[2048];
    char from_key[300];
    char to_key[300];
    char published_host[256];
    char alt_host[256];

    if (out_len == 0) return;
    out[0] = '\0';
    if (published == NULL || published[0] == '\0') return;
    snprintf(out, out_len, "%s", published);
    if (session_url == NULL) return;
    origin_key(published, from_key, sizeof(from_key));
    origin_key(session_url, to_key, sizeof(to_key));
    if (from_key[0] == '\0' || strcmp(from_key, to_key) == 0) return;
    if (probe_jmap(published, ca_file)) return;
    if (pav_jmap_retarget_url(published, session_url, alt, sizeof(alt)) != 0) return;
    if (strcmp(alt, published) == 0) return;
    if (!probe_jmap(alt, ca_file)) return;
    snprintf(out, out_len, "%s", alt);
    pav_account_test_host(published, published_host, sizeof(published_host));
    pav_account_test_host(alt, alt_host, sizeof(alt_host));
    pav_log("account", PAV_INFO, 2, "discover API host %s did not answer; using %s",
            published_host, alt_host);
}

static int do_account_test(const char *initial_url, const char *username,
                           const char *secret_val, const char *ca_file,
                           json_t **data, PavError *err) {
    char final_url[2048];
    PavJmapSession session;
    char *encoded = NULL;
    int auth_sent = 0;
    char *auth_header = NULL;
    int started = 0;
    int ret = -1;

    memset(&session, 0, sizeof(session));

    if (pav_net_start() != 0) {
        pav_error_set(err, "internal", "cannot start net", 0);
        goto done;
    }
    started = 1;

    encoded = b64_encode_basic(username, secret_val);
    if (encoded == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        goto done;
    }
    auth_header = malloc(7 + strlen(encoded) + 1);
    if (auth_header == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        goto done;
    }
    snprintf(auth_header, 7 + strlen(encoded) + 1, "Basic %s", encoded);

    if (fetch_session(initial_url, auth_header, ca_file, 0, &auth_sent, final_url, sizeof(final_url),
                      &session, err) != 0) {
        goto done;
    }

    {
        json_t *caps_arr = json_array();
        if (caps_arr == NULL) {
            pav_error_set(err, "internal", "out of memory", 0);
            goto done;
        }
        if (session.has_mail) json_array_append_new(caps_arr, json_string("mail"));
        if (session.has_submission) json_array_append_new(caps_arr, json_string("submission"));
        if (session.has_contacts) json_array_append_new(caps_arr, json_string("contacts"));
        if (session.has_calendars) json_array_append_new(caps_arr, json_string("calendars"));
        if (session.has_sieve) json_array_append_new(caps_arr, json_string("sieve"));
        if (session.has_files) json_array_append_new(caps_arr, json_string("files"));
        if (session.has_websocket) json_array_append_new(caps_arr, json_string("websocket"));

        *data = json_object();
        if (*data == NULL) {
            json_decref(caps_arr);
            pav_error_set(err, "internal", "out of memory", 0);
            goto done;
        }
        json_object_set_new(*data, "ok", json_true());
        json_object_set_new(*data, "capabilities", caps_arr);
        json_object_set_new(*data, "sessionUrl", json_string(final_url));
        json_object_set_new(*data, "authSent", json_boolean(auth_sent));
        json_object_set_new(*data, "has_mail", json_boolean(session.has_mail));
        json_object_set_new(*data, "has_submission", json_boolean(session.has_submission));
        json_object_set_new(*data, "has_contacts", json_boolean(session.has_contacts));
        json_object_set_new(*data, "has_calendars", json_boolean(session.has_calendars));
        json_object_set_new(*data, "has_sieve", json_boolean(session.has_sieve));
        json_object_set_new(*data, "has_files", json_boolean(session.has_files));
        json_object_set_new(*data, "has_websocket", json_boolean(session.has_websocket));
        if (session.accounts != NULL) {
            json_object_set_new(*data, "accounts", json_incref(session.accounts));
        } else {
            json_object_set_new(*data, "accounts", json_array());
        }
        if (session.api_url[0] != '\0') {
            char settled[2048];
            settle_api_url(session.api_url, final_url, ca_file, settled, sizeof(settled));
            json_object_set_new(*data, "apiUrl", json_string(settled));
            json_object_set_new(*data, "api_url", json_string(settled));
        }
        if (session.session_state[0] != '\0') {
            json_object_set_new(*data, "session_state", json_string(session.session_state));
        }
        ret = 0;
    }

done:
    if (started) {
        pav_net_stop();
    }
    pav_jmap_session_free(&session);
    pav_secret_free(auth_header);
    pav_secret_free(encoded);
    if (ret != 0 && err->code[0] == '\0') {
        pav_error_set(err, "internal", "account.test failed", 0);
    }
    return ret;
}

int pav_account_test(json_t *args, json_t **data, PavError *err) {
    const char *session_url = NULL;
    const char *username = NULL;
    const char *auth = NULL;
    const char *secret = NULL;
    const char *email = NULL;
    json_t *value;
    const char *account_id = NULL;
    char *saved = NULL;
    const char *key;
    char resolved_url[2048];
    const char *ca_file = NULL;
    const char *pav_ca = getenv("PAV_FIXTURE_CA");
    int rc;

    json_object_foreach(args, key, value) {
        if (strcmp(key, "sessionUrl") == 0) {
            if (!json_is_string(value)) {
                pav_error_set(err, "bad_args", "sessionUrl must be a string", 0);
                return -1;
            }
            session_url = json_string_value(value);
        } else if (strcmp(key, "username") == 0) {
            if (!json_is_string(value)) {
                pav_error_set(err, "bad_args", "username must be a string", 0);
                return -1;
            }
            username = json_string_value(value);
        } else if (strcmp(key, "email") == 0) {
            if (!json_is_string(value)) {
                pav_error_set(err, "bad_args", "email must be a string", 0);
                return -1;
            }
            email = json_string_value(value);
        } else if (strcmp(key, "auth") == 0) {
            if (!json_is_string(value)) {
                pav_error_set(err, "bad_args", "auth must be a string", 0);
                return -1;
            }
            auth = json_string_value(value);
        } else if (strcmp(key, "secret") == 0) {
            if (!json_is_string(value)) {
                pav_error_set(err, "bad_args", "secret must be a string", 0);
                return -1;
            }
            secret = json_string_value(value);
        } else if (strcmp(key, "caFile") == 0) {
            if (!json_is_string(value)) {
                pav_error_set(err, "bad_args", "caFile must be a string", 0);
                return -1;
            }
            ca_file = json_string_value(value);
        } else if (strcmp(key, "id") == 0) {
            if (!json_is_string(value)) {
                pav_error_set(err, "bad_args", "id must be a string", 0);
                return -1;
            }
            account_id = json_string_value(value);
        } else {
            char buf[128];
            snprintf(buf, sizeof(buf), "unknown argument %s", key);
            pav_error_set(err, "bad_args", buf, 0);
            return -1;
        }
    }

    if (session_url == NULL && email == NULL) {
        pav_error_set(err, "bad_args", "sessionUrl or email is required", 0);
        return -1;
    }
    if (username == NULL || username[0] == '\0') {
        pav_error_set(err, "bad_args", "username is required", 0);
        return -1;
    }
    if (auth != NULL && strcmp(auth, "basic") != 0) {
        pav_error_set(err, "bad_args", "only auth method 'basic' is supported", 0);
        return -1;
    }
    if ((secret == NULL || secret[0] == '\0') && (account_id == NULL || account_id[0] == '\0')) {
        pav_error_set(err, "bad_args", "secret is required", 0);
        return -1;
    }

    rc = session_url_for(email, session_url, resolved_url, sizeof(resolved_url));
    if (rc != 0) {
        pav_error_set(err, "bad_args", "sessionUrl must be https:// or email is invalid", 0);
        return -1;
    }

    if (ca_file == NULL && pav_ca != NULL && pav_ca[0] != '\0') {
        ca_file = pav_ca;
    }

    {
        char host[256];
        char title[300];
        int64_t act;

        pav_account_test_host(resolved_url, host, sizeof(host));
        snprintf(title, sizeof(title), "Test %s", host[0] != '\0' ? host : "account");
        pav_log("account", PAV_DEBUG, 2, "test %s as %s", host, username);
        act = pav_activity_begin("account.test", NULL, title, 0, 0);
        rc = 0;
        /* The saved-secret lookup can take a second or more (Stronghold
           unlock), so it runs inside the activity the user sees. */
        if (secret == NULL || secret[0] == '\0') {
            rc = pav_account_saved_secret(account_id, &saved, err);
            secret = saved;
            if (rc == 0) {
                pav_log("account", PAV_DEBUG, 1, "test uses the saved secret of %s", account_id);
            }
        }
        if (rc == 0) {
            rc = do_account_test(resolved_url, username, secret, ca_file, data, err);
        }
        /* K-Q10: a verified test of a saved account is stored (core thread). */
        if (rc == 0 && account_id != NULL && account_id[0] != '\0' && *data != NULL &&
            json_is_true(json_object_get(*data, "authSent"))) {
            char checked[32];
            int64_t now = pav_platform()->now_ms != NULL ? pav_platform()->now_ms() : -1;
            time_t secs = (time_t)(now / 1000);
            struct tm tm;
            json_t *caps = pav_account_caps_clean(json_object_get(*data, "capabilities"));

            if (now >= 0 && gmtime_r(&secs, &tm) != NULL && caps != NULL) {
                size_t len = strftime(checked, sizeof(checked), "%Y-%m-%dT%H:%M:%S", &tm);
                snprintf(checked + len, sizeof(checked) - len, ".%03dZ", (int)(now % 1000));
                if (pav_core_post_capabilities(account_id, caps, checked) != 0) {
                    pav_log("account", PAV_DEBUG, 1, "capabilities of %s not queued", account_id);
                }
            } else {
                json_decref(caps);
            }
        }
        if (act > 0) {
            pav_activity_end(act, rc == 0 ? PAV_ACT_DONE : PAV_ACT_FAILED, rc == 0 ? NULL : err->message);
        }
    }
    pav_secret_free(saved);
    if (rc != 0) {
        return -1;
    }
    return 0;
}

static int g_discover_port; /* test seam: well-known port, 0 = 443 */

void pav_account_discover_set_port(int port) {
    g_discover_port = port;
}

/* One discovery candidate: no credentials, final response must carry apiUrl. */
static int discover_try(const char *url, const char *ca_file, char *final_url,
                        size_t final_len, char *api_url, size_t api_len, PavError *err) {
    PavJmapSession session;
    int rc;

    memset(&session, 0, sizeof(session));
    rc = fetch_session(url, NULL, ca_file, 1, NULL, final_url, final_len, &session, err);
    if (rc == 0 && session.api_url[0] == '\0') {
        pav_error_set(err, "server", "the JMAP session has no apiUrl", 0);
        rc = -1;
    }
    if (rc == 0) {
        snprintf(api_url, api_len, "%s", session.api_url);
    }
    pav_jmap_session_free(&session);
    return rc;
}

static int valid_domain(const char *d) {
    size_t i, n = strlen(d);

    if (n == 0 || n > 253 || d[0] == '.' || d[0] == '-' || d[n - 1] == '.') return 0;
    for (i = 0; i < n; i++) {
        char c = d[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.')) {
            return 0;
        }
    }
    return 1;
}

static int ci_eq(const char *a, size_t n, const char *lit) {
    size_t i;

    for (i = 0; lit[i] != '\0'; i++) {
        char c;
        if (i >= n) return 0;
        c = a[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != lit[i]) return 0;
    }
    return i == n;
}

static int ci_eq_str(const char *a, const char *lit) {
    return a != NULL && ci_eq(a, strlen(a), lit);
}

static const char *xml_local(const char *tag, size_t n, size_t *out_n) {
    size_t i;
    size_t colon = n;

    for (i = 0; i < n; i++) {
        if (tag[i] == ':') colon = i;
    }
    if (colon < n) {
        *out_n = n - (colon + 1);
        return tag + colon + 1;
    }
    *out_n = n;
    return tag;
}

/* The five named entities and an ASCII numeric entity. -1 when out is too small. */
static int xml_decode(const char *src, size_t n, char *out, size_t out_len) {
    size_t i = 0;
    size_t o = 0;

    if (out_len == 0) return -1;
    while (i < n) {
        unsigned char ch;
        if (src[i] != '&') {
            ch = (unsigned char)src[i++];
        } else if (i + 5 <= n && memcmp(src + i, "&amp;", 5) == 0) {
            ch = '&';
            i += 5;
        } else if (i + 4 <= n && memcmp(src + i, "&lt;", 4) == 0) {
            ch = '<';
            i += 4;
        } else if (i + 4 <= n && memcmp(src + i, "&gt;", 4) == 0) {
            ch = '>';
            i += 4;
        } else if (i + 6 <= n && memcmp(src + i, "&quot;", 6) == 0) {
            ch = '"';
            i += 6;
        } else if (i + 6 <= n && memcmp(src + i, "&apos;", 6) == 0) {
            ch = '\'';
            i += 6;
        } else if (i + 3 < n && src[i + 1] == '#') {
            unsigned long v = 0;
            size_t j = i + 2;
            int hex = 0;
            int ok = 1;
            if (j < n && (src[j] == 'x' || src[j] == 'X')) {
                hex = 1;
                j++;
            }
            if (j >= n || src[j] == ';') ok = 0;
            while (ok && j < n && src[j] != ';') {
                char d = src[j];
                unsigned dig;
                if (d >= '0' && d <= '9') dig = (unsigned)(d - '0');
                else if (hex && d >= 'a' && d <= 'f') dig = (unsigned)(d - 'a' + 10);
                else if (hex && d >= 'A' && d <= 'F') dig = (unsigned)(d - 'A' + 10);
                else {
                    ok = 0;
                    break;
                }
                v = hex ? (v << 4) + dig : v * 10 + dig;
                if (v > 126) {
                    ok = 0;
                    break;
                }
                j++;
            }
            if (ok && j < n && src[j] == ';' && v >= 32) {
                ch = (unsigned char)v;
                i = j + 1;
            } else {
                ch = '&';
                i++;
            }
        } else {
            ch = '&';
            i++;
        }
        if (o + 1 >= out_len) {
            out[0] = '\0';
            return -1;
        }
        out[o++] = (char)ch;
    }
    out[o] = '\0';
    return (int)o;
}

static const char *xml_skip_special(const char *p, const char *end) {
    if (p + 4 <= end && p[0] == '<' && p[1] == '!' && p[2] == '-' && p[3] == '-') {
        p += 4;
        while (p + 2 < end && !(p[0] == '-' && p[1] == '-' && p[2] == '>')) p++;
        return (p + 3 <= end) ? p + 3 : end;
    }
    if (p + 9 <= end && memcmp(p, "<![CDATA[", 9) == 0) {
        p += 9;
        while (p + 2 < end && !(p[0] == ']' && p[1] == ']' && p[2] == '>')) p++;
        return (p + 3 <= end) ? p + 3 : end;
    }
    if (p + 2 <= end && p[0] == '<' && p[1] == '?') {
        p += 2;
        while (p + 1 < end && !(p[0] == '?' && p[1] == '>')) p++;
        return (p + 2 <= end) ? p + 2 : end;
    }
    if (p + 2 <= end && p[0] == '<' && p[1] == '!') {
        while (p < end && *p != '>') p++;
        return (p < end) ? p + 1 : end;
    }
    return NULL;
}

static const char *xml_next(const char *p, const char *end) {
    while (p < end) {
        const char *skip;
        if (*p != '<') {
            p++;
            continue;
        }
        skip = xml_skip_special(p, end);
        if (skip != NULL) {
            p = skip;
            continue;
        }
        return p;
    }
    return end;
}

/* p points at '<'. 1 when the start tag's local name is want (lowercase). */
static int xml_open(const char *p, const char *end, const char *want,
                    const char **attr, const char **gt, int *empty) {
    const char *name;
    const char *local;
    size_t n, ln;

    if (p >= end || *p != '<') return 0;
    if (p + 1 < end && (p[1] == '/' || p[1] == '!' || p[1] == '?')) return 0;
    name = p + 1;
    p = name;
    while (p < end && *p != '>' && *p != '/' && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') p++;
    n = (size_t)(p - name);
    if (n == 0) return 0;
    local = xml_local(name, n, &ln);
    if (!ci_eq(local, ln, want)) return 0;
    *attr = p;
    while (p < end && *p != '>') p++;
    if (p >= end) return 0;
    *gt = p;
    *empty = (p > name && *(p - 1) == '/');
    return 1;
}

static int xml_close(const char *p, const char *end, const char *want, const char **after) {
    const char *name;
    const char *local;
    size_t n, ln;

    if (p + 2 >= end || p[0] != '<' || p[1] != '/') return 0;
    name = p + 2;
    p = name;
    while (p < end && *p != '>' && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') p++;
    n = (size_t)(p - name);
    local = xml_local(name, n, &ln);
    if (!ci_eq(local, ln, want)) return 0;
    while (p < end && *p != '>') p++;
    if (p >= end) return 0;
    *after = p + 1;
    return 1;
}

static int xml_span(const char *lt, const char *end, const char *name,
                    const char **inner, const char **inner_end, const char **after) {
    const char *attr;
    const char *gt;
    const char *p;
    int empty = 0;
    int depth = 1;

    if (!xml_open(lt, end, name, &attr, &gt, &empty)) return -1;
    (void)attr;
    if (empty) {
        *inner = gt;
        *inner_end = gt;
        *after = gt + 1;
        return 0;
    }
    p = gt + 1;
    *inner = p;
    while (p < end) {
        const char *after_close;
        const char *attr2;
        const char *gt2;
        int empty2 = 0;

        p = xml_next(p, end);
        if (p >= end) return -1;
        if (xml_close(p, end, name, &after_close)) {
            depth--;
            if (depth == 0) {
                *inner_end = p;
                *after = after_close;
                return 0;
            }
            p = after_close;
            continue;
        }
        if (xml_open(p, end, name, &attr2, &gt2, &empty2)) {
            if (!empty2) depth++;
            p = gt2 + 1;
            continue;
        }
        p++;
    }
    return -1;
}

static int xml_attr(const char *p, const char *gt, const char *attr, char *out, size_t out_len) {
    while (p < gt) {
        const char *ns;
        size_t n;
        while (p < gt && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == '/')) p++;
        ns = p;
        while (p < gt && *p != '=' && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' &&
               *p != '/' && *p != '>') {
            p++;
        }
        n = (size_t)(p - ns);
        while (p < gt && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
        if (p < gt && *p == '=' && n > 0 && ci_eq(ns, n, attr)) {
            const char *vs;
            char q = 0;
            p++;
            while (p < gt && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
            if (p >= gt) return 0;
            if (*p == '"' || *p == '\'') {
                q = *p;
                p++;
            }
            vs = p;
            if (q != 0) {
                while (p < gt && *p != q) p++;
            } else {
                while (p < gt && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' &&
                       *p != '/' && *p != '>') {
                    p++;
                }
            }
            return xml_decode(vs, (size_t)(p - vs), out, out_len) >= 0 ? 1 : 0;
        }
        if (p < gt && *p == '=') {
            char q = 0;
            p++;
            while (p < gt && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
            if (p < gt && (*p == '"' || *p == '\'')) {
                q = *p++;
                while (p < gt && *p != q) p++;
                if (p < gt) p++;
            } else {
                while (p < gt && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' &&
                       *p != '/' && *p != '>') {
                    p++;
                }
            }
        } else if (p < gt) {
            p++;
        }
    }
    return 0;
}

static int xml_child_text(const char *inner, const char *end, const char *name,
                          char *out, size_t out_len) {
    const char *q = inner;

    while (q < end) {
        const char *attr;
        const char *gt;
        const char *cin;
        const char *cend;
        const char *after;
        int empty = 0;

        q = xml_next(q, end);
        if (q >= end) return -1;
        if (xml_open(q, end, name, &attr, &gt, &empty)) {
            if (empty) return -1;
            if (xml_span(q, end, name, &cin, &cend, &after) != 0) return -1;
            return xml_decode(cin, (size_t)(cend - cin), out, out_len) >= 0 ? 0 : -1;
        }
        q++;
    }
    return -1;
}

static void strip_cdata(char *s) {
    size_t n = strlen(s);

    if (strncmp(s, "<![CDATA[", 9) != 0) return;
    if (n >= 12 && strcmp(s + n - 3, "]]>") == 0) {
        memmove(s, s + 9, n - 12);
        s[n - 12] = '\0';
    }
}

static int trim_copy(const char *s, char *out, size_t out_len) {
    const char *b = s;
    const char *e;
    size_t n;

    while (*b == ' ' || *b == '\t' || *b == '\r' || *b == '\n') b++;
    e = b + strlen(b);
    while (e > b && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) e--;
    n = (size_t)(e - b);
    if (n == 0 || n >= out_len) return -1;
    memcpy(out, b, n);
    out[n] = '\0';
    return 0;
}

static int https_session_url(const char *text, char *out, size_t out_len) {
    char buf[2048];
    char trimmed[2048];
    size_t i, n;

    if (trim_copy(text, buf, sizeof(buf)) != 0) return -1;
    strip_cdata(buf);
    if (trim_copy(buf, trimmed, sizeof(trimmed)) != 0) return -1;
    if (strncmp(trimmed, "https://", 8) != 0 || trimmed[8] == '\0' || trimmed[8] == '/') return -1;
    n = strlen(trimmed);
    if (n >= out_len) return -1;
    for (i = 0; i < n; i++) {
        if (trimmed[i] == ' ' || trimmed[i] == '\t' || trimmed[i] == '\r' || trimmed[i] == '\n') return -1;
    }
    memcpy(out, trimmed, n + 1);
    return 0;
}

static int host_well_known(const char *raw, char *out, size_t out_len) {
    char host[256];
    char *colon;
    size_t i, n;
    int port = 0;
    int wrote;

    if (trim_copy(raw, host, sizeof(host)) != 0) return -1;
    if (strchr(host, '/') != NULL || strstr(host, "://") != NULL) return -1;
    colon = strrchr(host, ':');
    if (colon != NULL) {
        *colon = '\0';
        port = atoi(colon + 1);
        if (port <= 0 || port > 65535) return -1;
    }
    n = strlen(host);
    if (n > 0 && host[n - 1] == '.') host[--n] = '\0';
    for (i = 0; i < n; i++) {
        if (host[i] >= 'A' && host[i] <= 'Z') host[i] = (char)(host[i] - 'A' + 'a');
    }
    if (!valid_domain(host)) return -1;
    if (port == 0 || port == 443) {
        wrote = snprintf(out, out_len, "https://%s/.well-known/jmap", host);
    } else {
        wrote = snprintf(out, out_len, "https://%s:%d/.well-known/jmap", host, port);
    }
    return (wrote > 0 && (size_t)wrote < out_len) ? 0 : -1;
}

int pav_account_autoconfig_jmap_url(const char *xml, size_t len, char *out, size_t out_len) {
    const char *p;
    const char *end;

    if (out == NULL || out_len == 0) return -1;
    out[0] = '\0';
    if (xml == NULL) return -1;
    p = xml;
    end = xml + len;
    while (p < end) {
        const char *attr;
        const char *gt;
        const char *inner;
        const char *inner_end;
        const char *after;
        const char *q;
        int empty = 0;
        char type[64];

        p = xml_next(p, end);
        if (p >= end) return -1;
        if (!xml_open(p, end, "incomingserver", &attr, &gt, &empty)) {
            p++;
            continue;
        }
        type[0] = '\0';
        if (!empty) xml_attr(attr, gt, "type", type, sizeof(type));
        if (empty || !ci_eq_str(type, "jmap")) {
            p = gt + 1;
            continue;
        }
        if (xml_span(p, end, "incomingserver", &inner, &inner_end, &after) != 0) {
            p = gt + 1;
            continue;
        }
        q = inner;
        while (q < inner_end) {
            const char *uattr;
            const char *ugt;
            int uempty = 0;
            char text[2048];

            q = xml_next(q, inner_end);
            if (q >= inner_end) break;
            if (xml_open(q, inner_end, "url", &uattr, &ugt, &uempty) && !uempty) {
                (void)uattr;
                const char *uin;
                const char *uend;
                const char *uafter;
                if (xml_span(q, inner_end, "url", &uin, &uend, &uafter) == 0 &&
                    xml_decode(uin, (size_t)(uend - uin), text, sizeof(text)) >= 0 &&
                    https_session_url(text, out, out_len) == 0) {
                    return 0;
                }
                q = ugt + 1;
                continue;
            }
            q++;
        }
        p = after;
    }
    return -1;
}

int pav_account_autodiscover_jmap_url(const char *xml, size_t len, char *out, size_t out_len) {
    const char *p;
    const char *end;

    if (out == NULL || out_len == 0) return -1;
    out[0] = '\0';
    if (xml == NULL) return -1;
    p = xml;
    end = xml + len;
    while (p < end) {
        const char *attr;
        const char *gt;
        const char *inner;
        const char *inner_end;
        const char *after;
        int empty = 0;
        char kind[64];
        char text[2048];

        p = xml_next(p, end);
        if (p >= end) return -1;
        if (!xml_open(p, end, "protocol", &attr, &gt, &empty)) {
            p++;
            continue;
        }
        (void)attr;
        if (empty || xml_span(p, end, "protocol", &inner, &inner_end, &after) != 0) {
            p = gt + 1;
            continue;
        }
        kind[0] = '\0';
        if (xml_child_text(inner, inner_end, "type", kind, sizeof(kind)) != 0) {
            p = after;
            continue;
        }
        {
            char kind_trim[64];
            if (trim_copy(kind, kind_trim, sizeof(kind_trim)) != 0 || !ci_eq_str(kind_trim, "jmap")) {
                p = after;
                continue;
            }
        }
        if (xml_child_text(inner, inner_end, "url", text, sizeof(text)) == 0 &&
            (https_session_url(text, out, out_len) == 0 || host_well_known(text, out, out_len) == 0)) {
            return 0;
        }
        if (xml_child_text(inner, inner_end, "server", text, sizeof(text)) == 0 &&
            (https_session_url(text, out, out_len) == 0 || host_well_known(text, out, out_len) == 0)) {
            return 0;
        }
        p = after;
    }
    return -1;
}

static int mail_host(const char *raw, char *out, size_t out_len) {
    char buf[256];
    size_t i, n;

    if (trim_copy(raw, buf, sizeof(buf)) != 0) return -1;
    strip_cdata(buf);
    if (trim_copy(buf, out, out_len) != 0) return -1;
    n = strlen(out);
    if (n > 0 && out[n - 1] == '.') out[--n] = '\0';
    if (n == 0 || strchr(out, '/') != NULL || strchr(out, ':') != NULL || strstr(out, "..") != NULL) return -1;
    if (out[0] == '.' || out[0] == '-' || out[n - 1] == '.' || out[n - 1] == '-') return -1;
    for (i = 0; i < n; i++) {
        char c = out[i];
        if (c >= 'A' && c <= 'Z') out[i] = (char)(c - 'A' + 'a');
        else if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.')) return -1;
    }
    return 0;
}

static int mail_port(const char *raw, int *port) {
    char buf[32];
    char *end = NULL;
    long v;

    if (trim_copy(raw, buf, sizeof(buf)) != 0) return -1;
    v = strtol(buf, &end, 10);
    if (end == buf || *end != '\0' || v < 1 || v > 65535) return -1;
    *port = (int)v;
    return 0;
}

static int socket_security(const char *raw, char *out, size_t out_len) {
    char buf[32];

    if (trim_copy(raw, buf, sizeof(buf)) != 0) return -1;
    if (ci_eq_str(buf, "ssl") || ci_eq_str(buf, "ssl/tls") || ci_eq_str(buf, "tls")) {
        snprintf(out, out_len, "ssl");
        return 0;
    }
    if (ci_eq_str(buf, "starttls")) {
        snprintf(out, out_len, "starttls");
        return 0;
    }
    return -1;
}

static int fill_endpoint_children(const char *inner, const char *end, PavMailEndpoint *ep) {
    char host[256];
    char port_text[32];
    char sock[32];
    int port = 0;

    host[0] = '\0';
    port_text[0] = '\0';
    sock[0] = '\0';
    if (xml_child_text(inner, end, "hostname", host, sizeof(host)) != 0) return -1;
    if (xml_child_text(inner, end, "port", port_text, sizeof(port_text)) != 0) return -1;
    if (xml_child_text(inner, end, "sockettype", sock, sizeof(sock)) != 0) return -1;
    if (mail_host(host, ep->host, sizeof(ep->host)) != 0) return -1;
    if (mail_port(port_text, &port) != 0 || socket_security(sock, ep->security, sizeof(ep->security)) != 0) {
        ep->host[0] = '\0';
        return -1;
    }
    ep->port = port;
    return 0;
}

static void consider_server(const char *inner, const char *end, PavMailEndpoint *ep) {
    PavMailEndpoint got;

    if (ep == NULL || ep->host[0] != '\0') return;
    memset(&got, 0, sizeof(got));
    if (fill_endpoint_children(inner, end, &got) == 0) *ep = got;
}

static void scan_autoconfig_servers(const char *xml, size_t len, PavMailEndpoint *imap, PavMailEndpoint *smtp) {
    const char *p = xml;
    const char *end = xml + len;

    while (p < end) {
        const char *attr;
        const char *gt;
        const char *inner;
        const char *inner_end;
        const char *after;
        int empty = 0;
        int incoming;
        char type[64];

        p = xml_next(p, end);
        if (p >= end) return;
        incoming = xml_open(p, end, "incomingserver", &attr, &gt, &empty);
        if (!incoming && !xml_open(p, end, "outgoingserver", &attr, &gt, &empty)) {
            p++;
            continue;
        }
        type[0] = '\0';
        if (!empty) xml_attr(attr, gt, "type", type, sizeof(type));
        if (empty || xml_span(p, end, incoming ? "incomingserver" : "outgoingserver",
                              &inner, &inner_end, &after) != 0) {
            p = gt + 1;
            continue;
        }
        if (incoming && ci_eq_str(type, "imap")) consider_server(inner, inner_end, imap);
        if (!incoming && ci_eq_str(type, "smtp")) consider_server(inner, inner_end, smtp);
        p = after;
    }
}

static int ssl_flag_on(const char *raw) {
    char buf[16];

    if (trim_copy(raw, buf, sizeof(buf)) != 0) return 0;
    return ci_eq_str(buf, "on") || ci_eq_str(buf, "1") || ci_eq_str(buf, "true");
}

static void consider_protocol(const char *inner, const char *end, const char *kind,
                              PavMailEndpoint *imap, PavMailEndpoint *smtp) {
    PavMailEndpoint *slot;
    PavMailEndpoint got;
    char server[256];
    char port_text[32];
    char ssl[16];
    int port = 0;

    if (ci_eq_str(kind, "imap")) slot = imap;
    else if (ci_eq_str(kind, "smtp")) slot = smtp;
    else return;
    if (slot == NULL || slot->host[0] != '\0') return;
    server[0] = '\0';
    port_text[0] = '\0';
    ssl[0] = '\0';
    if (xml_child_text(inner, end, "server", server, sizeof(server)) != 0) return;
    if (xml_child_text(inner, end, "port", port_text, sizeof(port_text)) != 0) return;
    if (xml_child_text(inner, end, "ssl", ssl, sizeof(ssl)) != 0) return;
    if (mail_port(port_text, &port) != 0 || !ssl_flag_on(ssl)) return;
    memset(&got, 0, sizeof(got));
    if (mail_host(server, got.host, sizeof(got.host)) != 0) return;
    got.port = port;
    snprintf(got.security, sizeof(got.security), "%s", (port == 143 || port == 587) ? "starttls" : "ssl");
    *slot = got;
}

static void scan_autodiscover_servers(const char *xml, size_t len, PavMailEndpoint *imap, PavMailEndpoint *smtp) {
    const char *p = xml;
    const char *end = xml + len;

    while (p < end) {
        const char *attr;
        const char *gt;
        const char *inner;
        const char *inner_end;
        const char *after;
        int empty = 0;
        char kind[64];
        char kind_trim[64];

        p = xml_next(p, end);
        if (p >= end) return;
        if (!xml_open(p, end, "protocol", &attr, &gt, &empty)) {
            p++;
            continue;
        }
        (void)attr;
        if (empty || xml_span(p, end, "protocol", &inner, &inner_end, &after) != 0) {
            p = gt + 1;
            continue;
        }
        kind[0] = '\0';
        if (xml_child_text(inner, inner_end, "type", kind, sizeof(kind)) == 0 &&
            trim_copy(kind, kind_trim, sizeof(kind_trim)) == 0) {
            consider_protocol(inner, inner_end, kind_trim, imap, smtp);
        }
        p = after;
    }
}

int pav_account_autoconfig_mail(const char *xml, size_t len, char *jmap_out, size_t jmap_len,
                               PavMailEndpoint *imap, PavMailEndpoint *smtp) {
    int found = 0;

    if (imap != NULL) memset(imap, 0, sizeof(*imap));
    if (smtp != NULL) memset(smtp, 0, sizeof(*smtp));
    if (jmap_out != NULL && jmap_len > 0) jmap_out[0] = '\0';
    if (xml == NULL) return -1;
    if (jmap_out != NULL && jmap_len > 0 &&
        pav_account_autoconfig_jmap_url(xml, len, jmap_out, jmap_len) == 0) {
        found = 1;
    }
    if (imap != NULL || smtp != NULL) scan_autoconfig_servers(xml, len, imap, smtp);
    if ((imap != NULL && imap->host[0] != '\0') || (smtp != NULL && smtp->host[0] != '\0')) found = 1;
    return found ? 0 : -1;
}

int pav_account_autodiscover_mail(const char *xml, size_t len, char *jmap_out, size_t jmap_len,
                                  PavMailEndpoint *imap, PavMailEndpoint *smtp) {
    int found = 0;

    if (imap != NULL) memset(imap, 0, sizeof(*imap));
    if (smtp != NULL) memset(smtp, 0, sizeof(*smtp));
    if (jmap_out != NULL && jmap_len > 0) jmap_out[0] = '\0';
    if (xml == NULL) return -1;
    if (jmap_out != NULL && jmap_len > 0 &&
        pav_account_autodiscover_jmap_url(xml, len, jmap_out, jmap_len) == 0) {
        found = 1;
    }
    if (imap != NULL || smtp != NULL) scan_autodiscover_servers(xml, len, imap, smtp);
    if ((imap != NULL && imap->host[0] != '\0') || (smtp != NULL && smtp->host[0] != '\0')) found = 1;
    return found ? 0 : -1;
}

#define DISCOVER_DOC_WAIT_MS 3000
#define DISCOVER_DOC_CAP (256 * 1024)
#define DISCOVER_TRIED 8

static int ci_prefix(const char *s, const char *lit) {
    size_t i;

    for (i = 0; lit[i] != '\0'; i++) {
        char c = s[i];
        if (c == '\0') return 0;
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != lit[i]) return 0;
    }
    return 1;
}

static int doc_is_html(const TestWait *w) {
    const char *p = w->body;

    if (ci_contains(w->content_type, "html")) return 1;
    if (p == NULL) return 1;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (w->body_len >= 3 && (unsigned char)p[0] == 0xEF &&
        (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) {
        p += 3;
    }
    return ci_prefix(p, "<!doctype html") || ci_prefix(p, "<html");
}

/* GET a config document. One attempt, short wait, up to 3 https redirects.
   Caller frees *body. 0 on a non-HTML 200. */
static int https_get_doc(const char *url, const char *ca_file, char **body, size_t *body_len) {
    char current[2048];
    TestWait w;
    int hop;

    *body = NULL;
    *body_len = 0;
    memset(&w, 0, sizeof(w));
    snprintf(current, sizeof(current), "%s", url);
    for (hop = 0; hop < 4; hop++) {
        PavError err;
        char next[2048];

        free(w.body);
        w.body = NULL;
        memset(&err, 0, sizeof(err));
        if (request_once(current, "GET", NULL, 0, NULL, NULL, ca_file, 1,
                         DISCOVER_DOC_WAIT_MS, &w, &err) != 0) {
            free(w.body);
            return -1;
        }
        if (w.status_code == 301 || w.status_code == 302 ||
            w.status_code == 307 || w.status_code == 308) {
            if (hop == 3 || w.location[0] == '\0' ||
                resolve_location(current, w.location, next, sizeof(next)) != 0 ||
                strncmp(next, "https://", 8) != 0) {
                free(w.body);
                return -1;
            }
            snprintf(current, sizeof(current), "%s", next);
            continue;
        }
        break;
    }
    if (w.status_code != 200 || w.body == NULL || w.body_len == 0 || doc_is_html(&w)) {
        free(w.body);
        return -1;
    }
    *body = w.body;
    *body_len = w.body_len;
    return 0;
}

typedef struct {
    char url[DISCOVER_TRIED][2048];
    int n;
} DiscoverTried;

/* 0 found, -1 tried and failed, 1 not attempted (duplicate or unusable). */
static int session_candidate(const char *url, const char *ca_file, DiscoverTried *tried,
                             char *final_url, size_t final_len,
                             char *api_url, size_t api_len, PavError *err) {
    char host[256];
    int i;

    if (url == NULL || strncmp(url, "https://", 8) != 0 || strlen(url) >= sizeof(tried->url[0])) {
        return 1;
    }
    for (i = 0; i < tried->n; i++) {
        if (strcmp(tried->url[i], url) == 0) {
            pav_account_test_host(url, host, sizeof(host));
            pav_log("account", PAV_DEBUG, 1, "discover skips duplicate %s", host);
            return 1;
        }
    }
    if (tried->n < DISCOVER_TRIED) {
        snprintf(tried->url[tried->n], sizeof(tried->url[0]), "%s", url);
        tried->n++;
    }
    memset(err, 0, sizeof(*err));
    if (discover_try(url, ca_file, final_url, final_len, api_url, api_len, err) == 0) return 0;
    return -1;
}

static int note_candidate(int sr, PavError *err, PavError *last) {
    if (sr < 0) *last = *err;
    return sr;
}

typedef struct {
    char jmap_autoconfig[2048];
    char jmap_autodiscover[2048];
    PavMailEndpoint imap;
    PavMailEndpoint smtp;
    const char *via_mail;
} DiscoverMail;

static void take_jmap(char *dst, size_t dst_len, const char *src) {
    if (dst[0] != '\0' || src == NULL || src[0] == '\0') return;
    snprintf(dst, dst_len, "%s", src);
}

static void take_endpoint(PavMailEndpoint *dst, const PavMailEndpoint *src,
                          const char **via, const char *source) {
    if (dst->host[0] != '\0' || src == NULL || src->host[0] == '\0') return;
    *dst = *src;
    if (via != NULL && *via == NULL) *via = source;
}

static int json_endpoint(json_t *obj, const char *key, const PavMailEndpoint *ep) {
    json_t *one;

    if (ep->host[0] == '\0') return 0;
    one = json_pack("{s:s,s:i,s:s}", "host", ep->host, "port", ep->port, "security", ep->security);
    if (one == NULL) return -1;
    if (json_object_set_new(obj, key, one) != 0) return -1;
    return 0;
}

static void collect_autoconfig(const char *domain, const char *ca_file, DiscoverMail *mail) {
    int i;

    for (i = 0; i < 2; i++) {
        char doc_url[600];
        char jmap[2048];
        char host[256];
        char *body = NULL;
        size_t blen = 0;
        size_t n;
        PavMailEndpoint imap;
        PavMailEndpoint smtp;

        if (i == 0) {
            snprintf(doc_url, sizeof(doc_url), "https://autoconfig.%s/mail/config-v1.1.xml", domain);
        } else {
            snprintf(doc_url, sizeof(doc_url),
                     "https://%s/.well-known/autoconfig/mail/config-v1.1.xml", domain);
        }
        pav_account_test_host(doc_url, host, sizeof(host));
        if (https_get_doc(doc_url, ca_file, &body, &blen) != 0) {
            pav_log("account", PAV_DEBUG, 1, "discover autoconfig %s: no document", host);
            continue;
        }
        n = blen > DISCOVER_DOC_CAP ? DISCOVER_DOC_CAP : blen;
        jmap[0] = '\0';
        if (pav_account_autoconfig_mail(body, n, jmap, sizeof(jmap), &imap, &smtp) != 0) {
            pav_log("account", PAV_DEBUG, 1, "discover autoconfig %s: no mail settings", host);
            free(body);
            continue;
        }
        free(body);
        if (jmap[0] != '\0') {
            pav_log("account", PAV_DEBUG, 2, "discover autoconfig %s gives %s", host, jmap);
        }
        take_jmap(mail->jmap_autoconfig, sizeof(mail->jmap_autoconfig), jmap);
        take_endpoint(&mail->imap, &imap, &mail->via_mail, "autoconfig");
        take_endpoint(&mail->smtp, &smtp, &mail->via_mail, "autoconfig");
    }
}

static int srv_url(const char *name, const char *path, char *url, size_t url_len) {
    const PavPlatform *plat = pav_platform();
    char target[256];
    size_t i, tl;
    int port = 0;
    int rc;

    target[0] = '\0';
    rc = (plat != NULL && plat->srv_lookup != NULL)
             ? plat->srv_lookup(name, target, sizeof(target), &port) : 1;
    if (rc != 0) return rc;
    tl = strlen(target);
    if (tl > 0 && target[tl - 1] == '.') target[--tl] = '\0';
    for (i = 0; i < tl; i++) {
        if (target[i] >= 'A' && target[i] <= 'Z') target[i] = (char)(target[i] - 'A' + 'a');
    }
    if (!valid_domain(target) || port <= 0 || port >= 65536) return 1;
    if (port == 443) snprintf(url, url_len, "https://%s%s", target, path);
    else snprintf(url, url_len, "https://%s:%d%s", target, port, path);
    return 0;
}

static int jmap_srv_candidate(const char *domain, const char *ca_file, DiscoverTried *tried,
                              char *final_url, size_t final_len,
                              char *api_url, size_t api_len, PavError *err) {
    char name[300];
    char url[600];
    int rc;

    snprintf(name, sizeof(name), "_jmap._tcp.%s", domain);
    rc = srv_url(name, "/.well-known/jmap", url, sizeof(url));
    if (rc == 0) {
        pav_log("account", PAV_DEBUG, 2, "discover SRV %s gives %s", name, url);
        rc = session_candidate(url, ca_file, tried, final_url, final_len, api_url, api_len, err);
        if (rc < 0) {
            pav_log("account", PAV_DEBUG, 2, "discover SRV candidate failed (%s): %s",
                    err->code, err->message);
        }
        return rc;
    }
    pav_log("account", PAV_DEBUG, 2, "discover SRV %s: %s", name,
            rc < 0 ? "lookup failed" : "no usable record");
    return 1;
}

static int srv_endpoint(const char *name, const char *security, PavMailEndpoint *ep) {
    const PavPlatform *plat = pav_platform();
    char target[256];
    size_t i, tl;
    int port = 0;
    int rc;

    memset(ep, 0, sizeof(*ep));
    target[0] = '\0';
    rc = (plat != NULL && plat->srv_lookup != NULL)
             ? plat->srv_lookup(name, target, sizeof(target), &port) : 1;
    if (rc != 0) return rc;
    tl = strlen(target);
    if (tl > 0 && target[tl - 1] == '.') target[--tl] = '\0';
    for (i = 0; i < tl; i++) {
        if (target[i] >= 'A' && target[i] <= 'Z') target[i] = (char)(target[i] - 'A' + 'a');
    }
    if (!valid_domain(target) || port <= 0 || port >= 65536 || tl >= sizeof(ep->host)) return 1;
    snprintf(ep->host, sizeof(ep->host), "%s", target);
    ep->port = port;
    snprintf(ep->security, sizeof(ep->security), "%s", security);
    return 0;
}

static void fill_srv_gap(const char *domain, const char *ssl_name, const char *start_name,
                         PavMailEndpoint *ep, const char **via) {
    char name[300];
    PavMailEndpoint got;

    if (ep->host[0] != '\0') return;
    snprintf(name, sizeof(name), "%s.%s", ssl_name, domain);
    if (srv_endpoint(name, "ssl", &got) == 0) {
        take_endpoint(ep, &got, via, "srv");
        pav_log("account", PAV_DEBUG, 2, "discover SRV %s gives %s", name, got.host);
        return;
    }
    snprintf(name, sizeof(name), "%s.%s", start_name, domain);
    if (srv_endpoint(name, "starttls", &got) == 0) {
        take_endpoint(ep, &got, via, "srv");
        pav_log("account", PAV_DEBUG, 2, "discover SRV %s gives %s", name, got.host);
    }
}

static void collect_autodiscover(const char *domain, const char *ca_file, DiscoverMail *mail) {
    char docs[3][600];
    int ndocs = 0;
    int i;
    char name[300];

    snprintf(name, sizeof(name), "_autodiscover._tcp.%s", domain);
    if (srv_url(name, "/autodiscover/autodiscover.xml", docs[ndocs], sizeof(docs[0])) == 0) {
        ndocs++;
    }
    snprintf(docs[ndocs], sizeof(docs[0]),
             "https://autodiscover.%s/autodiscover/autodiscover.xml", domain);
    ndocs++;
    snprintf(docs[ndocs], sizeof(docs[0]),
             "https://%s/autodiscover/autodiscover.xml", domain);
    ndocs++;

    for (i = 0; i < ndocs; i++) {
        char jmap[2048];
        char host[256];
        char *body = NULL;
        size_t blen = 0;
        size_t n;
        int seen = 0;
        int d;
        PavMailEndpoint imap;
        PavMailEndpoint smtp;

        for (d = 0; d < i; d++) {
            if (strcmp(docs[d], docs[i]) == 0) seen = 1;
        }
        if (seen) continue;
        pav_account_test_host(docs[i], host, sizeof(host));
        if (https_get_doc(docs[i], ca_file, &body, &blen) != 0) {
            pav_log("account", PAV_DEBUG, 1, "discover autodiscover %s: no document", host);
            continue;
        }
        n = blen > DISCOVER_DOC_CAP ? DISCOVER_DOC_CAP : blen;
        jmap[0] = '\0';
        if (pav_account_autodiscover_mail(body, n, jmap, sizeof(jmap), &imap, &smtp) != 0) {
            pav_log("account", PAV_DEBUG, 1, "discover autodiscover %s: no mail settings", host);
            free(body);
            continue;
        }
        free(body);
        if (jmap[0] != '\0') {
            pav_log("account", PAV_DEBUG, 2, "discover autodiscover %s gives %s", host, jmap);
        }
        take_jmap(mail->jmap_autodiscover, sizeof(mail->jmap_autodiscover), jmap);
        take_endpoint(&mail->imap, &imap, &mail->via_mail, "autodiscover");
        take_endpoint(&mail->smtp, &smtp, &mail->via_mail, "autodiscover");
    }
}

static int well_known_candidate(const char *domain, const char *ca_file, DiscoverTried *tried,
                                char *final_url, size_t final_len,
                                char *api_url, size_t api_len, PavError *err) {
    char url[600];

    if (g_discover_port > 0) {
        snprintf(url, sizeof(url), "https://%s:%d/.well-known/jmap", domain, g_discover_port);
    } else {
        snprintf(url, sizeof(url), "https://%s/.well-known/jmap", domain);
    }
    return session_candidate(url, ca_file, tried, final_url, final_len, api_url, api_len, err);
}

static int attach_mail_json(json_t *data, const DiscoverMail *mail) {
    if (json_endpoint(data, "imap", &mail->imap) != 0) return -1;
    if (json_endpoint(data, "smtp", &mail->smtp) != 0) return -1;
    return 0;
}

static int finish_discover(const char *email, const char *domain, const char *via,
                           const char *final_url, const char *api_url, const char *ca_file,
                           const DiscoverMail *mail, json_t **data, PavError *err) {
    char settled[2048];
    char host[256];

    settle_api_url(api_url, final_url, ca_file, settled, sizeof(settled));
    *data = json_object();
    if (*data == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    json_object_set_new(*data, "sessionUrl", json_string(final_url));
    json_object_set_new(*data, "apiUrl", json_string(settled[0] != '\0' ? settled : api_url));
    json_object_set_new(*data, "via", json_string(via));
    json_object_set_new(*data, "username", json_string(email));
    if (attach_mail_json(*data, mail) != 0) {
        json_decref(*data);
        *data = NULL;
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    pav_account_test_host(final_url, host, sizeof(host));
    pav_log("account", PAV_INFO, 3, "discover %s: %s via %s", domain, host, via);
    return 0;
}

static int finish_mail_only(const char *email, const char *domain, const DiscoverMail *mail,
                            json_t **data, PavError *err) {
    const char *via = mail->via_mail != NULL ? mail->via_mail : "srv";

    *data = json_object();
    if (*data == NULL) {
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    if (json_object_set_new(*data, "via", json_string(via)) != 0 ||
        json_object_set_new(*data, "username", json_string(email)) != 0 ||
        attach_mail_json(*data, mail) != 0) {
        json_decref(*data);
        *data = NULL;
        pav_error_set(err, "internal", "out of memory", 0);
        return -1;
    }
    pav_log("account", PAV_INFO, 2, "discover %s: mail via %s", domain, via);
    return 0;
}

/* K-Q16 and K-Q17: read autoconfig and autodiscover for JMAP, IMAP, and SMTP,
   fill a missing server from SRV, then try JMAP sessions. The first session wins.
   IMAP or SMTP alone is still a result. */
static int do_discover(const char *email, const char *domain, const char *ca_file,
                       json_t **data, PavError *err) {
    DiscoverTried tried;
    DiscoverMail mail;
    char final_url[2048];
    char api_url[2048];
    PavError attempt;
    PavError last;
    const char *via = NULL;
    int sr;

    memset(&tried, 0, sizeof(tried));
    memset(&mail, 0, sizeof(mail));
    memset(&last, 0, sizeof(last));
    memset(&attempt, 0, sizeof(attempt));
    final_url[0] = '\0';
    api_url[0] = '\0';

    collect_autoconfig(domain, ca_file, &mail);
    collect_autodiscover(domain, ca_file, &mail);
    fill_srv_gap(domain, "_imaps._tcp", "_imap._tcp", &mail.imap, &mail.via_mail);
    fill_srv_gap(domain, "_submissions._tcp", "_submission._tcp", &mail.smtp, &mail.via_mail);

    if (mail.jmap_autoconfig[0] != '\0') {
        sr = note_candidate(session_candidate(mail.jmap_autoconfig, ca_file, &tried,
                                               final_url, sizeof(final_url),
                                               api_url, sizeof(api_url), &attempt),
                            &attempt, &last);
        if (sr == 0) via = "autoconfig";
    }
    if (via == NULL) {
        sr = note_candidate(jmap_srv_candidate(domain, ca_file, &tried, final_url, sizeof(final_url),
                                               api_url, sizeof(api_url), &attempt),
                            &attempt, &last);
        if (sr == 0) via = "srv";
    }
    if (via == NULL && mail.jmap_autodiscover[0] != '\0') {
        sr = note_candidate(session_candidate(mail.jmap_autodiscover, ca_file, &tried,
                                               final_url, sizeof(final_url),
                                               api_url, sizeof(api_url), &attempt),
                            &attempt, &last);
        if (sr == 0) via = "autodiscover";
    }
    if (via == NULL) {
        sr = note_candidate(well_known_candidate(domain, ca_file, &tried, final_url, sizeof(final_url),
                                                 api_url, sizeof(api_url), &attempt),
                            &attempt, &last);
        if (sr == 0) via = "well-known";
    }

    if (via != NULL) {
        return finish_discover(email, domain, via, final_url, api_url, ca_file, &mail, data, err);
    }
    if (mail.imap.host[0] != '\0' || mail.smtp.host[0] != '\0') {
        return finish_mail_only(email, domain, &mail, data, err);
    }
    {
        char msg[600];
        snprintf(msg, sizeof(msg), "no JMAP session found for %.253s (%.300s)", domain,
                 last.message[0] != '\0' ? last.message : "no answer");
        pav_error_set(err, "not_found", msg, 0);
        return -1;
    }
}

int pav_account_discover(json_t *args, json_t **data, PavError *err) {
    const char *email = NULL;
    const char *ca_file = NULL;
    const char *pav_ca = getenv("PAV_FIXTURE_CA");
    const char *key;
    const char *at;
    json_t *value;
    char domain[256];
    char title[300];
    size_t i;
    int64_t act;
    int rc;

    json_object_foreach(args, key, value) {
        if (strcmp(key, "email") == 0 && json_is_string(value)) {
            email = json_string_value(value);
        } else if (strcmp(key, "caFile") == 0 && json_is_string(value)) {
            ca_file = json_string_value(value);
        } else {
            char buf[128];
            snprintf(buf, sizeof(buf), "bad argument %s", key);
            pav_error_set(err, "bad_args", buf, 0);
            return -1;
        }
    }
    at = email != NULL ? strrchr(email, '@') : NULL;
    if (at == NULL || at == email || strlen(at + 1) >= sizeof(domain)) {
        pav_error_set(err, "bad_args", "email must look like name@domain", 0);
        return -1;
    }
    for (i = 0; at[1 + i] != '\0'; i++) {
        char c = at[1 + i];
        domain[i] = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
    }
    domain[i] = '\0';
    if (!valid_domain(domain)) {
        pav_error_set(err, "bad_args", "email must look like name@domain", 0);
        return -1;
    }
    if ((ca_file == NULL || ca_file[0] == '\0') && pav_ca != NULL && pav_ca[0] != '\0') {
        ca_file = pav_ca;
    }
    if (ca_file != NULL && ca_file[0] == '\0') {
        ca_file = NULL;
    }

    if (pav_net_start() != 0) {
        pav_error_set(err, "internal", "cannot start net", 0);
        return -1;
    }
    snprintf(title, sizeof(title), "Configure %s", domain);
    act = pav_activity_begin("account.discover", NULL, title, 0, 0);
    rc = do_discover(email, domain, ca_file, data, err);
    if (act > 0) {
        pav_activity_end(act, rc == 0 ? PAV_ACT_DONE : PAV_ACT_FAILED, rc == 0 ? NULL : err->message);
    }
    pav_net_stop();
    return rc == 0 ? 0 : -1;
}
