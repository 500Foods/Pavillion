#define _POSIX_C_SOURCE 200809L

#include "pav_net.h"
#include "pav_auth.h"
#include "pav_platform.h"
#include "pav_secret.h"
#include "pav_watchdog.h"
#include "pavillion.h"

#include <curl/curl.h>

#include <jansson.h>

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define PAV_NET_CONNECT_TIMEOUT_MS 10000
#define PAV_NET_REQUEST_TIMEOUT_MS 60000
#define PAV_NET_LOW_SPEED_LIMIT 1024
#define PAV_NET_LOW_SPEED_TIME 30
#define PAV_NET_BACKOFF_BASE_MS 1000
#define PAV_NET_BACKOFF_MAX_MS (5 * 60 * 1000)
#define PAV_NET_JITTER_PCT 20
#define PAV_NET_ACCOUNT_CAP_MAX 16
#define PAV_NET_SERVER_MAX 64
#define PAV_NET_BODY_MAX (2u * 1024u * 1024u)
/* Phase stamp. The core does not read PAVILLION_BUILD. */
#define PAV_HTTP_USER_AGENT "Pavillion/0.58"

typedef struct {
    FILE *dl_file;
    size_t *body_len;
} DlCtx;

typedef struct {
    json_t *headers;
} HeaderCtx;

typedef struct NetReqItem {
    PavReq *req;
    int retry_count;
    int64_t ready_at_ms;
    int64_t start_ms;
    CURL *eh;
    FILE *up_file;
    FILE *dl_file;
    DlCtx dlctx;
    HeaderCtx hctx;
    struct curl_slist *chunks;
    int in_flight;
    struct NetReqItem *next;
} NetReqItem;

#define PAV_PUSH_DATA_MAX 65536
#define PAV_PUSH_LINE_MAX 4096
#define PAV_PUSH_SILENCE_MS 120000

typedef struct NetPushItem {
    PavPush *push;
    CURL *eh;
    struct curl_slist *chunks;
    HeaderCtx hctx;
    char line[PAV_PUSH_LINE_MAX];
    size_t line_len;
    char event[64];
    char *data;
    size_t data_len;
    int64_t last_byte_ms;
    int started;
    int announced;
    int64_t start_ms;
    struct NetPushItem *next;
} NetPushItem;

static size_t header_callback(char *buffer, size_t size, size_t nitems,
                              void *userdata) {
    size_t len = size * nitems;
    HeaderCtx *hctx = (HeaderCtx *)userdata;

    if (len > 0 && buffer[len - 1] == '\n') {
        len--;
        if (len > 0 && buffer[len - 1] == '\r') {
            len--;
        }
    }
    if (len > 0) {
        char *colon = memchr(buffer, ':', len);
        if (colon != NULL && hctx->headers != NULL &&
            json_is_object(hctx->headers)) {
            size_t key_len = (size_t)(colon - buffer);
            char key[256];
            char *val = colon + 1;
            size_t val_len = len - key_len - 1;

            if (key_len > 0 && key_len < sizeof(key)) {
                memcpy(key, buffer, key_len);
                key[key_len] = '\0';
                char *val_copy = NULL;
                while (val_len > 0 && *val == ' ') {
                    val++;
                    val_len--;
                }
                while (val_len > 0 && (val[val_len - 1] == ' ' ||
                                       val[val_len - 1] == '\t')) {
                    val_len--;
                }
                if (val_len > 0) {
                    val_copy = malloc(val_len + 1);
                    if (val_copy != NULL) {
                        memcpy(val_copy, val, val_len);
                        val_copy[val_len] = '\0';
                    }
                }
                if (val_copy != NULL) {
                    json_object_set_new(hctx->headers, key, json_string(val_copy));
                    free(val_copy);
                }
            }
        }
    }
    return size * nitems;
}

typedef struct NetAccountEntry {
    char id[128];
    int in_flight;
} NetAccountEntry;

typedef struct PavNetServer {
    char key[512];
    CURLM *multi;
    void *thread;
    pthread_mutex_t mu;
    pthread_cond_t cv;
    NetReqItem *q_head;
    NetReqItem *q_tail;
    int q_count;
    NetReqItem *active_head;
    int in_flight;
    int running;
    int stop;
    int wd_slot;
    int account_count;
    NetAccountEntry accounts[PAV_NET_ACCOUNT_CAP_MAX];
    int active_accounts;
    NetPushItem *push_head;
    int push_count;
} PavNetServer;

static PavNetServer *g_servers[PAV_NET_SERVER_MAX];
static int g_server_count;
static pthread_mutex_t g_reg_mu = PTHREAD_MUTEX_INITIALIZER;
static int g_net_started;
static int g_net_refs;
/* Set by pav_net_cancel_all. A later submit is finished as cancelled. */
static int g_net_abandon;

static int g_overall_cap;
static int g_overall_in_flight;
static pthread_mutex_t g_overall_mu = PTHREAD_MUTEX_INITIALIZER;

static int g_flight_server = PAV_NET_PER_SERVER_CAP;
static int g_flight_account = PAV_NET_PER_ACCOUNT_CAP;
static pthread_mutex_t g_flight_mu = PTHREAD_MUTEX_INITIALIZER;
static int64_t g_push_silence_ms = PAV_PUSH_SILENCE_MS;

static void copy_flight_caps(int *per_server, int *per_account) {
    pthread_mutex_lock(&g_flight_mu);
    if (per_server != NULL) {
        *per_server = g_flight_server;
    }
    if (per_account != NULL) {
        *per_account = g_flight_account;
    }
    pthread_mutex_unlock(&g_flight_mu);
}

/* s->mu is held. Another account counts when it has a transfer in flight or
   a request still queued. */
static int account_limit_locked(PavNetServer *s, const char *account_id) {
    int server_cap;
    int account_cap;
    int other = 0;
    int i;
    NetReqItem *it;

    copy_flight_caps(&server_cap, &account_cap);
    if (account_id == NULL || account_id[0] == '\0') {
        return server_cap;
    }
    for (i = 0; i < s->account_count; i++) {
        if (s->accounts[i].in_flight > 0 && strcmp(s->accounts[i].id, account_id) != 0) {
            other = 1;
        }
    }
    for (it = s->q_head; it != NULL; it = it->next) {
        const char *id = it->req != NULL ? it->req->account_id : NULL;

        if (id != NULL && id[0] != '\0' && strcmp(id, account_id) != 0) {
            other = 1;
        }
    }
    return other ? account_cap : server_cap;
}

static int endpoint_key(const char *url, char *out, size_t out_len) {
    const char *p = url;
    if (strncmp(p, "https://", 8) == 0) p += 8;
    else if (strncmp(p, "http://", 7) == 0) p += 7;
    {
        /* Skip user:password@ so credentials are never part of the server key
           (which is logged). */
        const char *at = strchr(p, '@');
        const char *end = strpbrk(p, "/?#");

        if (at != NULL && (end == NULL || at < end)) {
            p = at + 1;
        }
    }
    const char *slash = strchr(p, '/');
    size_t host_len = slash ? (size_t)(slash - p) : strlen(p);
    if (host_len >= out_len) return -1;
    memcpy(out, p, host_len);
    out[host_len] = '\0';
    if (strchr(out, ':') == NULL) {
        const char *def = (strncmp(url, "https://", 8) == 0) ? ":443" : ":80";
        size_t n = strlen(out);
        size_t dlen = strlen(def);
        if (n + dlen + 1 >= out_len) return -1;
        memcpy(out + n, def, dlen + 1);
    }
    return 0;
}

static int account_index(PavNetServer *s, const char *id) {
    if (id == NULL || id[0] == '\0') return -1;
    int i;
    for (i = 0; i < s->account_count; i++) {
        if (strcmp(s->accounts[i].id, id) == 0) return i;
    }
    if (s->account_count >= PAV_NET_ACCOUNT_CAP_MAX) return -1;
    strncpy(s->accounts[s->account_count].id, id,
            sizeof(s->accounts[0].id) - 1);
    s->accounts[s->account_count].id[sizeof(s->accounts[0].id) - 1] = '\0';
    s->accounts[s->account_count].in_flight = 0;
    return s->account_count++;
}

static void log_transfer(const char *method, const char *url, int status,
                         int64_t bytes, int64_t duration_ms) {
    const char *host_start = url;
    if (strncmp(url, "https://", 8) == 0) host_start += 8;
    else if (strncmp(url, "http://", 7) == 0) host_start += 7;
    const char *slash = strchr(host_start, '/');
    size_t host_len = slash ? (size_t)(slash - host_start) : strlen(host_start);
    const char *colon = memchr(host_start, ':', host_len);
    if (colon) host_len = (size_t)(colon - host_start);
    char host_only[256];
    if (host_len >= sizeof(host_only)) host_len = sizeof(host_only) - 1;
    memcpy(host_only, host_start, host_len);
    host_only[host_len] = '\0';

    const char *path = slash ? slash : "/";
    const char *qmark = strchr(path, '?');
    char path_only[1024];
    if (qmark) {
        size_t plen = (size_t)(qmark - path);
        if (plen >= sizeof(path_only)) plen = sizeof(path_only) - 1;
        memcpy(path_only, path, plen);
        path_only[plen] = '\0';
    } else {
        strncpy(path_only, path, sizeof(path_only) - 1);
        path_only[sizeof(path_only) - 1] = '\0';
    }
    pav_log("http", PAV_TRACE, 6,
            "%s %s%s -> %d (%lld bytes, %lld ms)",
            method, host_only, path_only, status,
            (long long)bytes, (long long)duration_ms);
}

static int apply_auth_header(PavReq *req) {
    char errbuf[512];
    PavAccount acct;
    const PavAuth *auth;
    char *secret_val = NULL;
    PavSecret secret;
    int rc;

    req->auth_rc = 0;
    if (req->keyring_user == NULL || req->username == NULL ||
        req->auth_method == NULL) {
        return 0;
    }
    acct.username = req->username;
    acct.auth = req->auth_method;
    auth = pav_auth_for(&acct, errbuf, sizeof(errbuf));
    if (auth == NULL) {
        req->auth_rc = PAV_SECRET_FAILED;
        pav_log("http", PAV_WARN, 1,
                "auth setup failed: %s", errbuf);
        return -1;
    }
    rc = pav_secret_get("pavillion", req->keyring_user, &secret_val);
    if (rc == PAV_SECRET_LOCKED) {
        req->auth_rc = PAV_SECRET_LOCKED;
        pav_log("http", PAV_WARN, 0, "keyring is locked");
        return -1;
    }
    if (rc != 0) {
        req->auth_rc = rc;
        pav_log("http", PAV_ERROR, 0, "cannot read secret");
        return -1;
    }
    secret.val = secret_val;
    secret.len = secret_val ? strlen(secret_val) : 0;
    rc = auth->apply(&acct, req, &secret);
    if (secret_val) {
        pav_secret_free(secret_val); /* wipes, then frees */
    }
    if (rc != 0) {
        req->auth_rc = PAV_SECRET_FAILED;
    }
    return rc;
}

static size_t write_to_memory(void *ptr, size_t size, size_t nmemb, void *userp) {
    size_t total = size * nmemb;
    PavReq *req = userp;
    size_t cap = req->body_max > 0 ? req->body_max : PAV_NET_BODY_MAX;
    char *nb;

    if (req->body_out_len + total > cap) {
        req->body_capped = 1;
        return 0;
    }
    nb = realloc(req->body_out, req->body_out_len + total + 1);
    if (!nb) return 0;
    memcpy(nb + req->body_out_len, ptr, total);
    req->body_out = nb;
    req->body_out_len += total;
    req->body_out[req->body_out_len] = '\0';
    return total;
}

static size_t write_to_file(void *ptr, size_t size, size_t nmemb, void *userp) {
    size_t total = size * nmemb;
    DlCtx *ctx = (DlCtx *)userp;
    if (ctx == NULL || ctx->dl_file == NULL) return 0;
    size_t written = fwrite(ptr, 1, total, ctx->dl_file);
    if (ctx->body_len) *ctx->body_len += written;
    return written;
}

static int xfer_info_callback(void *clientp, curl_off_t dltotal, curl_off_t dlnow,
                              curl_off_t ultotal, curl_off_t ulnow) {
    (void)dltotal;
    (void)dlnow;
    (void)ultotal;
    (void)ulnow;
    PavReq *req = clientp;
    if (req->cancelled) return 1;
    return 0;
}

static int64_t backoff_ms(int retry_count) {
    int64_t base = PAV_NET_BACKOFF_BASE_MS;
    int i;
    for (i = 0; i < retry_count; i++) {
        base *= 2;
        if (base > PAV_NET_BACKOFF_MAX_MS) {
            base = PAV_NET_BACKOFF_MAX_MS;
            break;
        }
    }
    int64_t jitter = (base * PAV_NET_JITTER_PCT) / 100;
    int64_t rand_ms = (int64_t)(pav_now_ms() % 1000);
    int64_t delta = (jitter > 0) ? (rand_ms % (2 * jitter + 1)) - jitter : 0;
    int64_t result = base + delta;
    if (result < PAV_NET_BACKOFF_BASE_MS) result = PAV_NET_BACKOFF_BASE_MS;
    return result;
}

static int should_retry(CURLcode res, int http_status, int retry_count) {
    if (res == CURLE_SSL_CACERT || res == CURLE_SSL_CACERT_BADFILE ||
        res == CURLE_PEER_FAILED_VERIFICATION) return 0;
    if (res == CURLE_WRITE_ERROR || res == CURLE_READ_ERROR) return 0;
    if (res != CURLE_OK) return (retry_count < PAV_NET_RETRY_MAX - 1) ? 1 : 0;
    if (http_status == 401) return 0;
    if (http_status == 429 || http_status == 503) return (retry_count < PAV_NET_RETRY_MAX - 1) ? 1 : 0;
    if (http_status >= 500) return (retry_count < PAV_NET_RETRY_MAX - 1) ? 1 : 0;
    return 0;
}

static void add_active(PavNetServer *s, NetReqItem *item) {
    item->next = s->active_head;
    s->active_head = item;
}

static void remove_active(PavNetServer *s, NetReqItem *item) {
    NetReqItem *cur = s->active_head;
    NetReqItem *prev = NULL;
    while (cur) {
        if (cur == item) {
            if (prev) prev->next = cur->next;
            else s->active_head = cur->next;
            item->next = NULL;
            return;
        }
        prev = cur;
        cur = cur->next;
    }
}

static int setup_request(PavNetServer *s, NetReqItem *item) {
    PavReq *req = item->req;
    CURL *eh = NULL;
    struct curl_slist *chunks = NULL;
    FILE *up_file = NULL;
    FILE *dl_file = NULL;
    long total_ms;
    long connect_ms;

    req->body_out = NULL;
    req->body_out_len = 0;
    req->body_capped = 0;
    req->status_code = 0;
    req->auth_rc = 0;

    eh = curl_easy_init();
    if (!eh) return -1;

    total_ms = req->timeout_ms > 0 ? req->timeout_ms : PAV_NET_REQUEST_TIMEOUT_MS;
    connect_ms = PAV_NET_CONNECT_TIMEOUT_MS;
    if (total_ms < connect_ms) {
        connect_ms = total_ms;
    }
    curl_easy_setopt(eh, CURLOPT_URL, req->url);
    curl_easy_setopt(eh, CURLOPT_USERAGENT, PAV_HTTP_USER_AGENT);
    curl_easy_setopt(eh, CURLOPT_CUSTOMREQUEST, req->method);
    curl_easy_setopt(eh, CURLOPT_CONNECTTIMEOUT_MS, connect_ms);
    curl_easy_setopt(eh, CURLOPT_TIMEOUT_MS, total_ms);
    curl_easy_setopt(eh, CURLOPT_LOW_SPEED_LIMIT, PAV_NET_LOW_SPEED_LIMIT);
    curl_easy_setopt(eh, CURLOPT_LOW_SPEED_TIME, PAV_NET_LOW_SPEED_TIME);
    curl_easy_setopt(eh, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_2TLS);
    curl_easy_setopt(eh, CURLOPT_TCP_KEEPALIVE, 1L);
    /* A live EventSource is HTTP/1.1 keep-alive. Open a new connection for
       the API call instead of offering that stream to the request. */
    if (s->push_count > 0) {
        curl_easy_setopt(eh, CURLOPT_FRESH_CONNECT, 1L);
    }
    curl_easy_setopt(eh, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(eh, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(eh, CURLOPT_XFERINFOFUNCTION, xfer_info_callback);
    curl_easy_setopt(eh, CURLOPT_XFERINFODATA, req);
    curl_easy_setopt(eh, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(eh, CURLOPT_HEADERFUNCTION, header_callback);
    curl_easy_setopt(eh, CURLOPT_HEADERDATA, &item->hctx);

    if (req->ca_file && req->ca_file[0] != '\0') {
        curl_easy_setopt(eh, CURLOPT_CAINFO, req->ca_file);
    }
#ifdef _WIN32
    else {
        /* MSYS2 libcurl uses OpenSSL with a compiled-in CA bundle path under
         * the MSYS2 prefix, which the MSI does not ship. Trust the Windows
         * certificate store instead (works with OpenSSL and Schannel). */
        curl_easy_setopt(eh, CURLOPT_CAINFO, NULL);
        curl_easy_setopt(eh, CURLOPT_CAPATH, NULL);
        curl_easy_setopt(eh, CURLOPT_SSL_OPTIONS, (long)CURLSSLOPT_NATIVE_CA);
    }
#endif

    if (apply_auth_header(req) != 0) {
        req->status_code = 0;
        curl_easy_cleanup(eh);
        return -2;
    }

    if (req->headers && json_is_object(req->headers)) {
        json_t *hdr = req->headers;
        const char *key;
        json_t *val;
        json_object_foreach(hdr, key, val) {
            if (json_is_string(val)) {
                char line[512];
                int n = snprintf(line, sizeof(line), "%s: %s",
                                 key, json_string_value(val));
                if (n > 0 && n < (int)sizeof(line)) {
                    chunks = curl_slist_append(chunks, line);
                }
                pav_secret_wipe(line, sizeof(line)); /* may hold Authorization */
            }
        }
    }
    curl_easy_setopt(eh, CURLOPT_HTTPHEADER, chunks);

    if (req->body && req->body_len > 0) {
        curl_easy_setopt(eh, CURLOPT_POSTFIELDS, req->body);
        curl_easy_setopt(eh, CURLOPT_POSTFIELDSIZE, (long)req->body_len);
    }

    if (req->upload_path) {
        up_file = fopen(req->upload_path, "rb");
        if (up_file) {
            curl_easy_setopt(eh, CURLOPT_READFUNCTION, fread);
            curl_easy_setopt(eh, CURLOPT_READDATA, up_file);
            fseek(up_file, 0, SEEK_END);
            long flen = ftell(up_file);
            fseek(up_file, 0, SEEK_SET);
            curl_easy_setopt(eh, CURLOPT_INFILESIZE, flen);
            curl_easy_setopt(eh, CURLOPT_UPLOAD, 1L);
        }
    }

    if (req->download_path) {
        dl_file = fopen(req->download_path, "wb");
        if (dl_file) {
            item->dlctx.dl_file = dl_file;
            item->dlctx.body_len = &req->body_out_len;
            curl_easy_setopt(eh, CURLOPT_WRITEFUNCTION, write_to_file);
            curl_easy_setopt(eh, CURLOPT_WRITEDATA, &item->dlctx);
        }
    } else {
        curl_easy_setopt(eh, CURLOPT_WRITEFUNCTION, write_to_memory);
        curl_easy_setopt(eh, CURLOPT_WRITEDATA, req);
    }

    if (req->resp_headers == NULL) {
        req->resp_headers = json_object();
    }
    item->hctx.headers = req->resp_headers;

    item->eh = eh;
    item->up_file = up_file;
    item->dl_file = dl_file;
    item->chunks = chunks;
    item->start_ms = pav_now_ms();

    CURLMcode mc = curl_multi_add_handle(s->multi, eh);
    if (mc != CURLM_OK) {
        item->eh = NULL;
        item->chunks = NULL;
        if (up_file) fclose(up_file);
        if (dl_file) fclose(dl_file);
        curl_easy_cleanup(eh);
        return -1;
    }

    add_active(s, item);
    item->in_flight = 1;
    return 0;
}

static void release_item_resources(NetReqItem *item) {
    if (item->eh) {
        curl_easy_cleanup(item->eh);
        item->eh = NULL;
    }
    if (item->chunks) {
        struct curl_slist *s;
        /* K Lock: header lines may carry Authorization; wipe before free. */
        for (s = item->chunks; s != NULL; s = s->next) {
            if (s->data != NULL) pav_secret_wipe(s->data, strlen(s->data));
        }
        curl_slist_free_all(item->chunks);
        item->chunks = NULL;
    }
    if (item->up_file) {
        fclose(item->up_file);
        item->up_file = NULL;
    }
    if (item->dl_file) {
        fclose(item->dl_file);
        item->dl_file = NULL;
    }
}

/* Caller holds s->mu. The item leaves the active list. Counters move here so
   a later on_done does not run while this mutex is held. */
static void detach_active_locked(PavNetServer *s, NetReqItem *item) {
    remove_active(s, item);
    if (s->in_flight > 0) {
        s->in_flight--;
    }
    if (item->req != NULL && item->req->account_id != NULL && item->req->account_id[0] != '\0') {
        int idx = account_index(s, item->req->account_id);

        if (idx >= 0 && s->accounts[idx].in_flight > 0) {
            s->accounts[idx].in_flight--;
        }
    }
    if (g_overall_cap > 0 && g_overall_in_flight > 0) {
        pthread_mutex_lock(&g_overall_mu);
        g_overall_in_flight--;
        pthread_mutex_unlock(&g_overall_mu);
    }
    item->in_flight = 0;
    item->next = NULL;
}

static void requeue_locked(PavNetServer *s, NetReqItem *item) {
    item->next = NULL;
    item->in_flight = 0;
    if (s->q_tail != NULL) {
        s->q_tail->next = item;
    } else {
        s->q_head = item;
    }
    s->q_tail = item;
    s->q_count++;
}

/* Owner thread, s->mu not held. The item is on no list. curl_multi_wakeup
   from another thread holds s->mu, and on_done may take g_sync_mu, so neither
   runs while this mutex is held. Returns 1 when the caller should requeue. */
static int settle_transfer(PavNetServer *s, NetReqItem *item, CURLcode res) {
    PavReq *req = item->req;
    int64_t end_ms = pav_now_ms();
    int64_t duration_ms = (end_ms - item->start_ms > 0) ? (end_ms - item->start_ms) : 0;
    int http_status = 0;
    int retry = 0;
    int64_t retry_after_ms = 0;

    if (item->eh != NULL && s->multi != NULL) {
        curl_multi_remove_handle(s->multi, item->eh);
    }

    if (res == CURLE_OK && item->eh != NULL) {
        long http = 0;
        curl_easy_getinfo(item->eh, CURLINFO_RESPONSE_CODE, &http);
        http_status = (int)http;
    }
    req->status_code = http_status;

    if (req->resp_headers && (http_status == 429 || http_status == 503) && item->eh != NULL) {
        long retry_after_val = 0;
        curl_easy_getinfo(item->eh, CURLINFO_RETRY_AFTER, &retry_after_val);
        if (retry_after_val > 0) {
            json_object_set_new(req->resp_headers, "Retry-After",
                                json_integer((json_int_t)retry_after_val));
        }
    }

    log_transfer(req->method, req->url, req->status_code,
                 (int64_t)req->body_out_len, duration_ms);
    if (req->body_capped) {
        pav_log("http", PAV_INFO, 1, "response capped at %lld bytes", (long long)req->body_out_len);
    }

    if (req->cancelled) {
        req->status_code = 0;
    } else {
        retry = should_retry(res, req->status_code, req->retry_count);
        if (retry) {
            req->retry_count++;
            req->status_code = 0;
            req->body_out = NULL;
            req->body_out_len = 0;
            if (req->resp_headers) {
                json_t *ra = json_object_get(req->resp_headers, "Retry-After");
                if (json_is_integer(ra)) {
                    retry_after_ms = json_integer_value(ra) * 1000;
                }
            }
            if (retry_after_ms == 0) {
                retry_after_ms = backoff_ms(req->retry_count);
            }
            pav_log("http", PAV_DEBUG, 4, "retry %d to %s in %lld ms (%s)", req->retry_count, s->key, (long long)retry_after_ms, res != CURLE_OK ? curl_easy_strerror(res) : "server busy or error");
        } else if (res != CURLE_OK && !req->body_capped) {
            pav_log("http", PAV_WARN, 2, "transfer to %s failed: %s", s->key, curl_easy_strerror(res));
        } else if (req->status_code >= 400) {
            pav_log("http", PAV_DEBUG, 2, "%s answered %d", s->key, req->status_code);
        }
    }

    release_item_resources(item);

    if (retry && !req->cancelled) {
        item->ready_at_ms = pav_now_ms() + retry_after_ms;
        item->in_flight = 0;
        return 1;
    }

    if (req->on_done) {
        req->on_done(req, req->user);
    }
    return 0;
}

/* No lock. A queued item has no easy handle. */
static void finish_unstarted(NetReqItem *item) {
    item->in_flight = 0;
    if (item->req != NULL) {
        item->req->status_code = 0;
        item->req->cancelled = 1;
        if (item->req->on_done != NULL) {
            item->req->on_done(item->req, item->req->user);
        }
    }
    release_item_resources(item);
    free(item);
}

static void unlink_push_locked(PavNetServer *s, NetPushItem *item);
static void finish_push(PavNetServer *s, NetPushItem *item, CURLcode res);

/* Caller holds s->mu on entry and on return. The mutex is dropped around
   curl and on_done. Removing the handle before CURLMSG_DONE means that
   message is not delivered. */
static void drop_cancelled_locked(PavNetServer *s) {
    NetReqItem *prev = NULL;
    NetReqItem *cur = s->q_head;
    NetReqItem *queued = NULL;
    NetReqItem *active = NULL;

    while (cur != NULL) {
        NetReqItem *next = cur->next;

        if (cur->req != NULL && cur->req->cancelled) {
            if (prev != NULL) {
                prev->next = next;
            } else {
                s->q_head = next;
            }
            if (s->q_tail == cur) {
                s->q_tail = prev;
            }
            s->q_count--;
            cur->next = queued;
            queued = cur;
            cur = next;
            continue;
        }
        prev = cur;
        cur = next;
    }

    cur = s->active_head;
    while (cur != NULL) {
        NetReqItem *next = cur->next;

        if (cur->req != NULL && cur->req->cancelled && cur->eh != NULL) {
            detach_active_locked(s, cur);
            cur->next = active;
            active = cur;
        }
        cur = next;
    }

    {
        NetPushItem *pit = s->push_head;
        NetPushItem *pcancel = NULL;

        while (pit != NULL) {
            NetPushItem *pnext = pit->next;

            if (pit->started && pit->push != NULL && pit->push->cancelled) {
                unlink_push_locked(s, pit);
                pit->next = pcancel;
                pcancel = pit;
            }
            pit = pnext;
        }

        if (queued == NULL && active == NULL && pcancel == NULL) {
            return;
        }

        pthread_mutex_unlock(&s->mu);
        while (queued != NULL) {
            NetReqItem *item = queued;

            queued = item->next;
            item->next = NULL;
            finish_unstarted(item);
        }
        while (active != NULL) {
            NetReqItem *item = active;

            active = item->next;
            item->next = NULL;
            /* Cancelled work is not retried. */
            (void)settle_transfer(s, item, CURLE_ABORTED_BY_CALLBACK);
            free(item);
        }
        while (pcancel != NULL) {
            NetPushItem *item = pcancel;

            pcancel = item->next;
            item->next = NULL;
            finish_push(s, item, CURLE_ABORTED_BY_CALLBACK);
            free(item);
        }
        pthread_mutex_lock(&s->mu);
    }
}

static int push_xfer_info(void *clientp, curl_off_t dltotal, curl_off_t dlnow,
                         curl_off_t ultotal, curl_off_t ulnow) {
    PavPush *push = clientp;

    (void)dltotal;
    (void)dlnow;
    (void)ultotal;
    (void)ulnow;
    if (push != NULL && push->cancelled) {
        return 1;
    }
    return 0;
}

static void push_dispatch(NetPushItem *item) {
    PavPush *push = item->push;
    const char *ev = item->event[0] != '\0' ? item->event : "message";

    if (push != NULL && push->on_event != NULL && item->data != NULL) {
        push->on_event(push, ev, item->data, push->user);
    }
    item->event[0] = '\0';
    item->data_len = 0;
    if (item->data != NULL) {
        item->data[0] = '\0';
    }
}

static void push_line(NetPushItem *item, char *line) {
    size_t n;

    if (line[0] == '\0') {
        push_dispatch(item);
        return;
    }
    if (line[0] == ':') {
        return;
    }
    if (strncmp(line, "event:", 6) == 0) {
        const char *v = line + 6;

        while (*v == ' ') {
            v++;
        }
        snprintf(item->event, sizeof(item->event), "%s", v);
        return;
    }
    if (strncmp(line, "data:", 5) != 0) {
        return;
    }
    {
        const char *v = line + 5;

        while (*v == ' ') {
            v++;
        }
        n = strlen(v);
        if (item->data_len + n + 2 > PAV_PUSH_DATA_MAX) {
            return;
        }
        if (item->data == NULL) {
            item->data = malloc(PAV_PUSH_DATA_MAX);
            if (item->data == NULL) {
                return;
            }
            item->data[0] = '\0';
        }
        if (item->data_len > 0) {
            item->data[item->data_len++] = '\n';
        }
        memcpy(item->data + item->data_len, v, n);
        item->data_len += n;
        item->data[item->data_len] = '\0';
    }
}

static void push_announce_open(NetPushItem *item) {
    long http = 0;

    if (item == NULL || item->push == NULL || item->announced || item->eh == NULL) {
        return;
    }
    curl_easy_getinfo(item->eh, CURLINFO_RESPONSE_CODE, &http);
    item->push->status_code = (int)http;
    if (http == 200 && item->push->on_event != NULL) {
        item->announced = 1;
        item->push->on_event(item->push, "open", "{}", item->push->user);
    }
}

static size_t push_header(char *buffer, size_t size, size_t nitems, void *userdata) {
    NetPushItem *item = userdata;
    size_t n;

    if (item == NULL) {
        return 0;
    }
    item->last_byte_ms = pav_now_ms();
    n = header_callback(buffer, size, nitems, &item->hctx);
    /* Stalwart answers 200 and then holds the stream with no body until a
       ping or a StateChange. The stream is live once those headers arrive. */
    push_announce_open(item);
    return n;
}

static size_t push_write(void *ptr, size_t size, size_t nmemb, void *userp) {
    NetPushItem *item = userp;
    const char *in = ptr;
    size_t total = size * nmemb;
    size_t i;
    long http = 0;

    if (item == NULL || item->push == NULL) {
        return 0;
    }
    item->last_byte_ms = pav_now_ms();
    push_announce_open(item);
    http = item->push->status_code;
    if (http != 0 && http != 200) {
        return total;
    }
    for (i = 0; i < total; i++) {
        char c = in[i];

        if (c == '\n') {
            if (item->line_len > 0 && item->line[item->line_len - 1] == '\r') {
                item->line_len--;
            }
            item->line[item->line_len] = '\0';
            push_line(item, item->line);
            item->line_len = 0;
            continue;
        }
        if (item->line_len + 1 < sizeof(item->line)) {
            item->line[item->line_len++] = c;
        }
    }
    return total;
}

static void push_release(NetPushItem *item) {
    if (item->eh != NULL) {
        curl_easy_cleanup(item->eh);
        item->eh = NULL;
    }
    if (item->chunks != NULL) {
        struct curl_slist *s;

        for (s = item->chunks; s != NULL; s = s->next) {
            if (s->data != NULL) {
                pav_secret_wipe(s->data, strlen(s->data));
            }
        }
        curl_slist_free_all(item->chunks);
        item->chunks = NULL;
    }
    free(item->data);
    item->data = NULL;
    if (item->hctx.headers != NULL) {
        json_decref(item->hctx.headers);
        item->hctx.headers = NULL;
    }
}

static int setup_push(PavNetServer *s, NetPushItem *item) {
    PavPush *push = item->push;
    PavReq auth;
    CURL *eh;
    struct curl_slist *chunks = NULL;

    memset(&auth, 0, sizeof(auth));
    auth.keyring_user = push->keyring_user;
    auth.username = push->username;
    auth.auth_method = push->auth_method;
    if (apply_auth_header(&auth) != 0) {
        push->auth_rc = auth.auth_rc;
        if (auth.headers != NULL) {
            json_decref(auth.headers);
        }
        return -2;
    }
    push->auth_rc = 0;
    eh = curl_easy_init();
    if (eh == NULL) {
        if (auth.headers != NULL) {
            json_decref(auth.headers);
        }
        return -1;
    }
    curl_easy_setopt(eh, CURLOPT_URL, push->url);
    curl_easy_setopt(eh, CURLOPT_USERAGENT, PAV_HTTP_USER_AGENT);
    curl_easy_setopt(eh, CURLOPT_HTTPGET, 1L);
    curl_easy_setopt(eh, CURLOPT_CONNECTTIMEOUT_MS, (long)PAV_NET_CONNECT_TIMEOUT_MS);
    curl_easy_setopt(eh, CURLOPT_TIMEOUT_MS, 0L);
    curl_easy_setopt(eh, CURLOPT_LOW_SPEED_LIMIT, 0L);
    curl_easy_setopt(eh, CURLOPT_LOW_SPEED_TIME, 0L);
    curl_easy_setopt(eh, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_2TLS);
    curl_easy_setopt(eh, CURLOPT_TCP_KEEPALIVE, 1L);
    curl_easy_setopt(eh, CURLOPT_FRESH_CONNECT, 1L);
    curl_easy_setopt(eh, CURLOPT_FORBID_REUSE, 1L);
    curl_easy_setopt(eh, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(eh, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(eh, CURLOPT_XFERINFOFUNCTION, push_xfer_info);
    curl_easy_setopt(eh, CURLOPT_XFERINFODATA, push);
    curl_easy_setopt(eh, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(eh, CURLOPT_WRITEFUNCTION, push_write);
    curl_easy_setopt(eh, CURLOPT_WRITEDATA, item);
    curl_easy_setopt(eh, CURLOPT_HEADERFUNCTION, push_header);
    item->hctx.headers = json_object();
    curl_easy_setopt(eh, CURLOPT_HEADERDATA, item);
    if (push->ca_file != NULL && push->ca_file[0] != '\0') {
        curl_easy_setopt(eh, CURLOPT_CAINFO, push->ca_file);
    }
#ifdef _WIN32
    else {
        curl_easy_setopt(eh, CURLOPT_CAINFO, NULL);
        curl_easy_setopt(eh, CURLOPT_CAPATH, NULL);
        curl_easy_setopt(eh, CURLOPT_SSL_OPTIONS, (long)CURLSSLOPT_NATIVE_CA);
    }
#endif
    chunks = curl_slist_append(chunks, "Accept: text/event-stream");
    if (auth.headers != NULL && json_is_object(auth.headers)) {
        const char *key;
        json_t *val;

        json_object_foreach(auth.headers, key, val) {
            if (json_is_string(val)) {
                char line[512];
                int n = snprintf(line, sizeof(line), "%s: %s", key, json_string_value(val));

                if (n > 0 && n < (int)sizeof(line)) {
                    chunks = curl_slist_append(chunks, line);
                }
                pav_secret_wipe(line, sizeof(line));
            }
        }
        json_decref(auth.headers);
    }
    curl_easy_setopt(eh, CURLOPT_HTTPHEADER, chunks);
    item->eh = eh;
    item->chunks = chunks;
    item->start_ms = pav_now_ms();
    item->last_byte_ms = item->start_ms;
    if (curl_multi_add_handle(s->multi, eh) != CURLM_OK) {
        push_release(item);
        return -1;
    }
    item->started = 1;
    return 0;
}

static void finish_push(PavNetServer *s, NetPushItem *item, CURLcode res) {
    PavPush *push = item->push;
    int http = 0;
    int64_t duration_ms;

    if (item->eh != NULL && s->multi != NULL) {
        curl_multi_remove_handle(s->multi, item->eh);
    }
    if (res == CURLE_OK && item->eh != NULL) {
        long code = 0;

        curl_easy_getinfo(item->eh, CURLINFO_RESPONSE_CODE, &code);
        http = (int)code;
    }
    if (push != NULL) {
        push->status_code = push->cancelled ? 0 : http;
    }
    duration_ms = pav_now_ms() - item->start_ms;
    if (duration_ms < 0) {
        duration_ms = 0;
    }
    if (push != NULL) {
        log_transfer("GET", push->url, push->status_code, 0, duration_ms);
    }
    push_release(item);
    if (push != NULL && push->on_done != NULL) {
        push->on_done(push, push->status_code, push->auth_rc, push->user);
    }
}

static void unlink_push_locked(PavNetServer *s, NetPushItem *item);

/* Two connections stay for API calls. Each EventSource takes one more,
   because a stream that falls back to HTTP/1.1 occupies a whole connection. */
static long host_connection_cap(const PavNetServer *s) {
    long cap = 2L;

    if (s->push_count > 0) {
        cap += (long)s->push_count;
    }
    return cap;
}

/* Caller holds s->mu. Returns with s->mu held. */
static void start_waiting_push(PavNetServer *s) {
    NetPushItem *it = s->push_head;

    while (it != NULL) {
        NetPushItem *next = it->next;
        int rc;

        if (it->started || it->push == NULL) {
            it = next;
            continue;
        }
        if (it->push->cancelled) {
            PavPush *push = it->push;

            unlink_push_locked(s, it);
            pthread_mutex_unlock(&s->mu);
            push_release(it);
            if (push->on_done != NULL) {
                push->status_code = 0;
                push->on_done(push, 0, push->auth_rc, push->user);
            }
            free(it);
            pthread_mutex_lock(&s->mu);
            it = s->push_head;
            continue;
        }
        pthread_mutex_unlock(&s->mu);
        rc = setup_push(s, it);
        pthread_mutex_lock(&s->mu);
        if (rc != 0) {
            PavPush *push = it->push;

            unlink_push_locked(s, it);
            pthread_mutex_unlock(&s->mu);
            push_release(it);
            if (push != NULL && push->on_done != NULL) {
                push->status_code = 0;
                push->on_done(push, 0, push->auth_rc, push->user);
            }
            free(it);
            pthread_mutex_lock(&s->mu);
            it = s->push_head;
            continue;
        }
        it = next;
    }
}

static void drop_silent_push_locked(PavNetServer *s, int64_t now_ms) {
    NetPushItem *it;
    int64_t silence = g_push_silence_ms;

    for (it = s->push_head; it != NULL; it = it->next) {
        if (it->started && it->push != NULL && !it->push->cancelled &&
            it->last_byte_ms > 0 && now_ms - it->last_byte_ms >= silence) {
            it->push->cancelled = 1;
        }
    }
}

static void unlink_push_locked(PavNetServer *s, NetPushItem *item) {
    NetPushItem *cur = s->push_head;
    NetPushItem *prev = NULL;

    while (cur != NULL) {
        if (cur == item) {
            if (prev != NULL) {
                prev->next = cur->next;
            } else {
                s->push_head = cur->next;
            }
            if (s->push_count > 0) {
                s->push_count--;
            }
            item->next = NULL;
            return;
        }
        prev = cur;
        cur = cur->next;
    }
}

static void *server_thread_main(void *arg) {
    PavNetServer *s = arg;

    s->multi = curl_multi_init();
    if (!s->multi) {
        pav_log("http", PAV_ERROR, 1,
                "curl_multi_init failed for %s", s->key);
        pthread_mutex_lock(&s->mu);
        s->running = -1;
        pthread_cond_broadcast(&s->cv);
        pthread_mutex_unlock(&s->mu);
        return NULL;
    }

    curl_multi_setopt(s->multi, CURLMOPT_PIPELINING, CURLPIPE_MULTIPLEX);
    curl_multi_setopt(s->multi, CURLMOPT_MAX_HOST_CONNECTIONS, 2L);
    curl_multi_setopt(s->multi, CURLMOPT_MAX_CONCURRENT_STREAMS,
                      (long)PAV_NET_PER_SERVER_CAP);

    pthread_mutex_lock(&s->mu);
    s->running = 1;
    pthread_cond_broadcast(&s->cv);
    pthread_mutex_unlock(&s->mu);
    s->wd_slot = pav_watchdog_register("net");

    for (;;) {
        int did_work = 0;
        int64_t now_ms;

        pav_watchdog_beat(s->wd_slot);

        pthread_mutex_lock(&s->mu);
        now_ms = pav_now_ms();
        drop_cancelled_locked(s);
        drop_silent_push_locked(s, now_ms);

        if (s->in_flight == 0 && s->q_count == 0 && s->push_count == 0) {
            if (s->stop) {
                pthread_mutex_unlock(&s->mu);
                break;
            }
            pav_watchdog_idle(s->wd_slot, &s->cv, &s->mu);
            pthread_mutex_unlock(&s->mu);
            continue;
        }

        if (s->stop) {
            NetReqItem *pending = s->q_head;
            NetPushItem *push_left = s->push_head;

            s->q_head = NULL;
            s->q_tail = NULL;
            s->q_count = 0;
            s->in_flight = 0;
            s->push_head = NULL;
            s->push_count = 0;
            pthread_mutex_unlock(&s->mu);
            while (pending != NULL) {
                NetReqItem *next = pending->next;

                pending->next = NULL;
                finish_unstarted(pending);
                pending = next;
            }
            while (push_left != NULL) {
                NetPushItem *next = push_left->next;
                PavPush *push = push_left->push;

                push_left->next = NULL;
                if (push_left->eh != NULL && s->multi != NULL) {
                    curl_multi_remove_handle(s->multi, push_left->eh);
                }
                push_release(push_left);
                if (push != NULL && push->on_done != NULL) {
                    push->status_code = 0;
                    push->on_done(push, 0, push->auth_rc, push->user);
                }
                free(push_left);
                push_left = next;
            }
            break;
        }

        int server_cap = PAV_NET_PER_SERVER_CAP;

        copy_flight_caps(&server_cap, NULL);
        curl_multi_setopt(s->multi, CURLMOPT_MAX_HOST_CONNECTIONS, host_connection_cap(s));
        curl_multi_setopt(s->multi, CURLMOPT_MAX_CONCURRENT_STREAMS, (long)server_cap);

        while (s->q_count > 0 && s->in_flight < server_cap) {
            int overall_ok = 1;
            pthread_mutex_lock(&g_overall_mu);
            if (g_overall_cap > 0 && g_overall_in_flight >= g_overall_cap) {
                overall_ok = 0;
            }
            if (overall_ok && g_overall_cap > 0) {
                g_overall_in_flight++;
            }
            pthread_mutex_unlock(&g_overall_mu);
            if (!overall_ok) break;

            NetReqItem *cur = s->q_head;
            NetReqItem *prev = NULL;
            NetReqItem *picked = NULL;
            NetReqItem *picked_prev = NULL;

            while (cur) {
                if (cur->ready_at_ms <= now_ms) {
                    const char *aid = cur->req->account_id;
                    int acc_ok = 1;
                    if (aid && aid[0] != '\0') {
                        int idx = account_index(s, aid);
                        int limit = account_limit_locked(s, aid);
                        if (idx >= 0 && s->accounts[idx].in_flight >= limit) {
                            acc_ok = 0;
                        }
                    }
                    if (acc_ok) {
                        picked = cur;
                        picked_prev = prev;
                        break;
                    }
                }
                prev = cur;
                cur = cur->next;
            }

            if (!picked) {
                if (overall_ok && g_overall_cap > 0) {
                    pthread_mutex_lock(&g_overall_mu);
                    g_overall_in_flight--;
                    pthread_mutex_unlock(&g_overall_mu);
                }
                break;
            }

            if (picked_prev) {
                picked_prev->next = picked->next;
            } else {
                s->q_head = picked->next;
            }
            if (picked == s->q_tail) {
                s->q_tail = picked_prev;
            }
            s->q_count--;
            picked->next = NULL;

            if (picked->req->account_id && picked->req->account_id[0] != '\0') {
                int idx = account_index(s, picked->req->account_id);
                if (idx >= 0) s->accounts[idx].in_flight++;
            }

            pthread_cond_broadcast(&s->cv);
            pthread_mutex_unlock(&s->mu);

            int rc = setup_request(s, picked);

            pthread_mutex_lock(&s->mu);
            if (rc != 0) {
                PavReq *failed = picked->req;

                if (failed != NULL && failed->account_id != NULL && failed->account_id[0] != '\0') {
                    int idx = account_index(s, failed->account_id);
                    if (idx >= 0 && s->accounts[idx].in_flight > 0)
                        s->accounts[idx].in_flight--;
                }
                if (overall_ok && g_overall_cap > 0) {
                    pthread_mutex_lock(&g_overall_mu);
                    g_overall_in_flight--;
                    pthread_mutex_unlock(&g_overall_mu);
                }
                release_item_resources(picked);
                free(picked);
                pthread_mutex_unlock(&s->mu);
                if (failed != NULL && failed->on_done != NULL) {
                    failed->status_code = 0;
                    /* auth_rc stays. Locked and missing secrets land here. */
                    failed->on_done(failed, failed->user);
                }
                pthread_mutex_lock(&s->mu);
            } else {
                s->in_flight++;
            }
        }

        /* API calls first: each EventSource holds its own host connection.
           Starting the stream first can leave a following POST waiting on
           Windows HTTP/1.1. */
        start_waiting_push(s);

        did_work = (s->in_flight > 0 || s->push_count > 0);
        pthread_cond_broadcast(&s->cv);
        pthread_mutex_unlock(&s->mu);

        if (did_work) {
            int still_running = 0;
             curl_multi_perform(s->multi, &still_running);

            CURLMsg *msg;
            int msgs_left;
            while ((msg = curl_multi_info_read(s->multi, &msgs_left))) {
                if (msg->msg == CURLMSG_DONE) {
                    CURL *eh = msg->easy_handle;
                    CURLcode res = msg->data.result;

                    pthread_mutex_lock(&s->mu);
                    NetReqItem *item_to_finish = NULL;
                    for (NetReqItem *it = s->active_head; it; it = it->next) {
                        if (it->eh == eh) {
                            item_to_finish = it;
                            break;
                        }
                    }
                    if (item_to_finish) {
                        detach_active_locked(s, item_to_finish);
                        pthread_mutex_unlock(&s->mu);
                        if (settle_transfer(s, item_to_finish, res)) {
                            pthread_mutex_lock(&s->mu);
                            requeue_locked(s, item_to_finish);
                            pthread_cond_broadcast(&s->cv);
                            pthread_mutex_unlock(&s->mu);
                        } else {
                            free(item_to_finish);
                        }
                    } else {
                        NetPushItem *push_done = NULL;
                        NetPushItem *pit;

                        for (pit = s->push_head; pit != NULL; pit = pit->next) {
                            if (pit->eh == eh) {
                                push_done = pit;
                                break;
                            }
                        }
                        if (push_done != NULL) {
                            unlink_push_locked(s, push_done);
                            pthread_mutex_unlock(&s->mu);
                            finish_push(s, push_done, res);
                            free(push_done);
                        } else {
                            pthread_mutex_unlock(&s->mu);
                            if (eh != NULL && s->multi != NULL) {
                                curl_multi_remove_handle(s->multi, eh);
                                curl_easy_cleanup(eh);
                            }
                        }
                    }
                }
            }

            if (still_running) {
                long timeout_ms = -1;
                int numfds = 0;

                curl_multi_timeout(s->multi, &timeout_ms);
                if (timeout_ms < 0) timeout_ms = 100;
                if (timeout_ms > 500) timeout_ms = 500;
                /* poll, not select: another thread can curl_multi_wakeup this wait. */
                if (curl_multi_poll(s->multi, NULL, 0, (int)timeout_ms, &numfds) != CURLM_OK) {
                    struct timespec ts;

                    ts.tv_sec = 0;
                    ts.tv_nsec = 10000000L;
                    nanosleep(&ts, NULL);
                }
            }
        } else {
            pthread_mutex_lock(&s->mu);
            if (s->q_count == 0 && s->in_flight == 0 && s->push_count == 0) {
                if (s->stop) {
                    pthread_mutex_unlock(&s->mu);
                    break;
                }
                pthread_cond_wait(&s->cv, &s->mu);
            } else if (s->in_flight == 0 && s->push_count == 0 && s->q_count > 0) {
                pthread_cond_broadcast(&s->cv);
            }
            pthread_cond_broadcast(&s->cv);
            pthread_mutex_unlock(&s->mu);
        }
    }

    pthread_mutex_lock(&s->mu);
    {
        NetReqItem *left = s->active_head;
        NetPushItem *push_left = s->push_head;
        CURLM *multi = s->multi;

        s->active_head = NULL;
        s->in_flight = 0;
        s->push_head = NULL;
        s->push_count = 0;
        /* Retire the pointer under the same lock wakeup holds, then
           destroy it. A wakeup after this sees NULL. */
        s->multi = NULL;
        pthread_mutex_unlock(&s->mu);
        while (left != NULL) {
            NetReqItem *next = left->next;

            left->next = NULL;
            if (left->eh != NULL && multi != NULL) {
                curl_multi_remove_handle(multi, left->eh);
            }
            release_item_resources(left);
            if (left->req != NULL) {
                left->req->status_code = 0;
                if (left->req->on_done != NULL) {
                    left->req->on_done(left->req, left->req->user);
                }
            }
            free(left);
            left = next;
        }
        while (push_left != NULL) {
            NetPushItem *next = push_left->next;
            PavPush *push = push_left->push;

            push_left->next = NULL;
            if (push_left->eh != NULL && multi != NULL) {
                curl_multi_remove_handle(multi, push_left->eh);
            }
            push_release(push_left);
            if (push != NULL && push->on_done != NULL) {
                push->status_code = 0;
                push->on_done(push, 0, push->auth_rc, push->user);
            }
            free(push_left);
            push_left = next;
        }
        if (multi != NULL) {
            curl_multi_cleanup(multi);
        }
    }
    s->running = 0;
    pav_watchdog_unregister(s->wd_slot);
    pav_log("http", PAV_DEBUG, 1, "server thread stopped: %s", s->key);
    return NULL;
}

static PavNetServer *server_create_locked(const char *key) {
    PavNetServer *s = calloc(1, sizeof(*s));
    if (!s) return NULL;
    strncpy(s->key, key, sizeof(s->key) - 1);
    s->key[sizeof(s->key) - 1] = '\0';
    pthread_mutex_init(&s->mu, NULL);
    pthread_cond_init(&s->cv, NULL);
    s->stop = 0;
    s->wd_slot = -1;

    int rc = pav_thread_create((void **)&s->thread, server_thread_main, s);
    if (rc != 0) {
        pthread_mutex_destroy(&s->mu);
        pthread_cond_destroy(&s->cv);
        free(s);
        return NULL;
    }

    pthread_mutex_lock(&s->mu);
    while (s->running == 0) {
        pthread_cond_wait(&s->cv, &s->mu);
    }
    pthread_mutex_unlock(&s->mu);

    if (s->running < 0) {
        free(s);
        return NULL;
    }
    pav_log("http", PAV_DEBUG, 1, "server thread started: %s", s->key);
    return s;
}

static PavNetServer *find_server_locked(const char *key) {
    int i;
    for (i = 0; i < g_server_count; i++) {
        if (strcmp(g_servers[i]->key, key) == 0) return g_servers[i];
    }
    return NULL;
}

int pav_net_start(void) {
    pthread_mutex_lock(&g_reg_mu);
    if (g_net_refs == 0) {
        if (curl_global_init(CURL_GLOBAL_DEFAULT) != 0) {
            pthread_mutex_unlock(&g_reg_mu);
            pav_log("http", PAV_ERROR, 0, "curl_global_init failed");
            return -1;
        }
        pav_log("http", PAV_DEBUG, 0, "network started");
        {
            const char *ver = curl_version();
            const char *start = ver;
            const char *p = ver;
            while (*p != '\0') {
                if (*p == ' ') {
                    if (p > start) {
                        char buf[256];
                        size_t len = (size_t)(p - start);
                        if (len >= sizeof(buf)) len = sizeof(buf) - 1;
                        memcpy(buf, start, len);
                        buf[len] = '\0';
                        pav_log("http", PAV_TRACE, 1, "network library loaded:  %s", buf);
                    }
                    p++;
                    start = p;
                } else {
                    p++;
                }
            }
            if (p > start) {
                char buf[256];
                size_t len = (size_t)(p - start);
                if (len >= sizeof(buf)) len = sizeof(buf) - 1;
                memcpy(buf, start, len);
                buf[len] = '\0';
                pav_log("http", PAV_TRACE, 1, "network library loaded:  %s", buf);
            }
        }
        g_net_started = 1;
        g_net_abandon = 0;
        g_overall_cap = 0;
        g_overall_in_flight = 0;
    }
    g_net_refs++;
    pthread_mutex_unlock(&g_reg_mu);
    return 0;
}

/* The owner thread never calls curl while holding s->mu. Wakeup stays
   inside that lock so it cannot run after curl_multi_cleanup. */
static void server_wakeup_locked(PavNetServer *s) {
    if (s != NULL && s->multi != NULL) {
        curl_multi_wakeup(s->multi);
    }
}

void pav_net_wakeup(void) {
    int i;

    pthread_mutex_lock(&g_reg_mu);
    for (i = 0; i < g_server_count; i++) {
        PavNetServer *s = g_servers[i];

        pthread_mutex_lock(&s->mu);
        server_wakeup_locked(s);
        pthread_mutex_unlock(&s->mu);
    }
    pthread_mutex_unlock(&g_reg_mu);
}

void pav_net_cancel_all(void) {
    int i;

    pthread_mutex_lock(&g_reg_mu);
    g_net_abandon = 1;
    for (i = 0; i < g_server_count; i++) {
        PavNetServer *s = g_servers[i];
        NetReqItem *it;

        pthread_mutex_lock(&s->mu);
        for (it = s->q_head; it != NULL; it = it->next) {
            if (it->req != NULL) {
                it->req->cancelled = 1;
            }
        }
        for (it = s->active_head; it != NULL; it = it->next) {
            if (it->req != NULL) {
                it->req->cancelled = 1;
            }
        }
        {
            NetPushItem *pit;

            for (pit = s->push_head; pit != NULL; pit = pit->next) {
                if (pit->push != NULL) {
                    pit->push->cancelled = 1;
                }
            }
        }
        pthread_cond_broadcast(&s->cv);
        server_wakeup_locked(s);
        pthread_mutex_unlock(&s->mu);
    }
    pthread_mutex_unlock(&g_reg_mu);
}

void pav_net_stop(void) {
    int i;

    pthread_mutex_lock(&g_reg_mu);
    if (g_net_refs == 0) {
        pthread_mutex_unlock(&g_reg_mu);
        return;
    }
    g_net_refs--;
    if (g_net_refs > 0) {
        /* account.test and discover drop their own reference. The process
           keeps one from boot, so a Test does not join the sync threads. */
        pthread_mutex_unlock(&g_reg_mu);
        return;
    }
    g_net_started = 0;
    for (i = 0; i < g_server_count; i++) {
        PavNetServer *s = g_servers[i];
        pthread_mutex_lock(&s->mu);
        s->stop = 1;
        pthread_cond_broadcast(&s->cv);
        server_wakeup_locked(s);
        pthread_mutex_unlock(&s->mu);
    }
    pthread_mutex_unlock(&g_reg_mu);

    for (i = 0; i < g_server_count; i++) {
        PavNetServer *s = g_servers[i];
        pav_thread_join(s->thread);
        pthread_mutex_destroy(&s->mu);
        pthread_cond_destroy(&s->cv);
        free(s);
    }
    pav_log("http", PAV_DEBUG, 1, "net stopped, %d server threads joined", g_server_count);
    g_server_count = 0;

    curl_global_cleanup();
    g_net_started = 0;
}

PavNetServer *pav_net_server_for(const char *url) {
    char key[512];
    if (endpoint_key(url, key, sizeof(key)) != 0) return NULL;

    pthread_mutex_lock(&g_reg_mu);
    PavNetServer *s = find_server_locked(key);
    if (!s) {
        if (g_server_count >= PAV_NET_SERVER_MAX) {
            pav_log("http", PAV_WARN, 1, "server limit reached, refusing %s", key);
            pthread_mutex_unlock(&g_reg_mu);
            return NULL;
        }
        s = server_create_locked(key);
        if (s) g_servers[g_server_count++] = s;
    }
    pthread_mutex_unlock(&g_reg_mu);
    return s;
}

static void track_account(PavNetServer *s, const char *account_id) {
    if (!account_id || account_id[0] == '\0') return;
    account_index(s, account_id);
    s->active_accounts++;
}

int pav_net_request(PavReq *req) {
    if (!req || !req->url || !req->method) return -1;
    PavNetServer *s = pav_net_server_for(req->url);
    if (!s) return -1;

    NetReqItem *item = calloc(1, sizeof(*item));
    if (!item) return -1;
    item->req = req;
    item->retry_count = req->retry_count;
    item->ready_at_ms = pav_now_ms();
    item->next = NULL;

    pthread_mutex_lock(&g_reg_mu);
    pthread_mutex_lock(&s->mu);
    if (g_net_abandon) {
        req->cancelled = 1;
    }
    track_account(s, req->account_id);

    if (s->q_tail) s->q_tail->next = item;
    else s->q_head = item;
    s->q_tail = item;
    s->q_count++;

    pthread_cond_signal(&s->cv);
    /* After Session the sync thread opens EventSource, then queues the API
       POST. The net thread may already be in curl_multi_poll for that stream.
       Signalling cv does not leave poll; wakeup does. */
    server_wakeup_locked(s);
    pthread_mutex_unlock(&s->mu);
    pthread_mutex_unlock(&g_reg_mu);

    return 0;
}

int pav_net_set_overall_cap(int cap) {
    int prev = g_overall_cap;
    pthread_mutex_lock(&g_overall_mu);
    g_overall_cap = cap;
    pthread_mutex_unlock(&g_overall_mu);
    return prev;
}

static int clamp_flight(int value) {
    if (value < PAV_NET_CAP_MIN) {
        return PAV_NET_CAP_MIN;
    }
    if (value > PAV_NET_CAP_MAX) {
        return PAV_NET_CAP_MAX;
    }
    return value;
}

void pav_net_set_flight_caps(int per_server, int per_account) {
    per_server = clamp_flight(per_server);
    per_account = clamp_flight(per_account);
    if (per_account > per_server) {
        per_account = per_server;
    }
    pthread_mutex_lock(&g_flight_mu);
    g_flight_server = per_server;
    g_flight_account = per_account;
    pthread_mutex_unlock(&g_flight_mu);
}

void pav_net_flight_caps(int *per_server, int *per_account) {
    copy_flight_caps(per_server, per_account);
}

int pav_net_effective_account_cap(const char *url, const char *account_id) {
    char key[512];
    PavNetServer *found = NULL;
    int limit;
    int i;

    if (url == NULL || endpoint_key(url, key, sizeof(key)) != 0) {
        int server_cap = PAV_NET_PER_SERVER_CAP;

        copy_flight_caps(&server_cap, NULL);
        return server_cap;
    }
    pthread_mutex_lock(&g_reg_mu);
    for (i = 0; i < g_server_count; i++) {
        if (g_servers[i] != NULL && strcmp(g_servers[i]->key, key) == 0) {
            found = g_servers[i];
            break;
        }
    }
    pthread_mutex_unlock(&g_reg_mu);
    if (found == NULL) {
        int server_cap = PAV_NET_PER_SERVER_CAP;

        copy_flight_caps(&server_cap, NULL);
        return server_cap;
    }
    pthread_mutex_lock(&found->mu);
    limit = account_limit_locked(found, account_id);
    pthread_mutex_unlock(&found->mu);
    return limit;
}

int pav_net_release_account(PavNetServer *s, const char *account_id) {
    int i;
    int found = 0;

    if (!s || !account_id || account_id[0] == '\0') return -1;
    pthread_mutex_lock(&s->mu);
    for (i = 0; i < s->account_count; i++) {
        if (strcmp(s->accounts[i].id, account_id) == 0) {
            s->accounts[i].id[0] = '\0';
            s->accounts[i].in_flight = 0;
            found = 1;
            if (s->active_accounts > 0) s->active_accounts--;
            break;
        }
    }
    if (found && s->in_flight == 0 && s->q_count == 0 && s->push_count == 0 && s->active_accounts == 0) {
        s->stop = 1;
        pthread_cond_broadcast(&s->cv);
    }
    pthread_mutex_unlock(&s->mu);
    return found ? 0 : -1;
}

void pav_net_free(void *p) {
    free(p);
}

void pav_net_set_push_silence_ms(int64_t ms) {
    if (ms < 1000) {
        ms = 1000;
    }
    g_push_silence_ms = ms;
}

int pav_net_push_open(PavPush *push) {
    PavNetServer *s;
    NetPushItem *item;

    if (push == NULL || push->url == NULL || strncmp(push->url, "https://", 8) != 0) {
        return -1;
    }
    s = pav_net_server_for(push->url);
    if (s == NULL) {
        return -1;
    }
    item = calloc(1, sizeof(*item));
    if (item == NULL) {
        return -1;
    }
    item->push = push;
    pthread_mutex_lock(&g_reg_mu);
    pthread_mutex_lock(&s->mu);
    if (g_net_abandon) {
        push->cancelled = 1;
    }
    item->next = s->push_head;
    s->push_head = item;
    s->push_count++;
    pthread_cond_signal(&s->cv);
    server_wakeup_locked(s);
    pthread_mutex_unlock(&s->mu);
    pthread_mutex_unlock(&g_reg_mu);
    return 0;
}

void pav_net_push_close(PavPush *push) {
    int i;

    if (push == NULL) {
        return;
    }
    push->cancelled = 1;
    pthread_mutex_lock(&g_reg_mu);
    for (i = 0; i < g_server_count; i++) {
        PavNetServer *s = g_servers[i];

        pthread_mutex_lock(&s->mu);
        pthread_cond_broadcast(&s->cv);
        server_wakeup_locked(s);
        pthread_mutex_unlock(&s->mu);
    }
    pthread_mutex_unlock(&g_reg_mu);
}
