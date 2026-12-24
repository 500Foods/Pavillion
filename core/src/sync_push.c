/* Included from sync.c. EventSource push, debounce, backoff, and fallback. */

#define PAV_PUSH_DEBOUNCE_MS 500
#define PAV_PUSH_RETRY_MS (15 * 60 * 1000)
#define PAV_PUSH_BACKOFF_BASE_MS 1000
#define PAV_PUSH_BACKOFF_MAX_MS (5 * 60 * 1000)

typedef struct PushOwn {
    PavPush push;
    char url[2048];
    char account_id[64];
    char keyring_user[192];
    char username[256];
    char auth_method[32];
    char ca_file[1024];
    uint64_t gen;
    atomic_int refs;
} PushOwn;

typedef struct PushResult {
    int kind;
    char account_id[64];
    uint64_t gen;
    int closed;
    int opened;
    int status;
    int auth_rc;
    PushOwn *own;
    char *session_json;
} PushResult;

static void push_drop_own(PushOwn *own);
static void push_hold_own(PushOwn *own);
static void push_release_closed(PushOwn *own);

static void push_result_free(void *result) {
    PushResult *r = result;

    if (r == NULL) {
        return;
    }
    free(r->session_json);
    free(r);
}

static int64_t g_push_retry_ms = PAV_PUSH_RETRY_MS;

static int64_t push_backoff_ms(int fails) {
    int64_t base = PAV_PUSH_BACKOFF_BASE_MS;
    int i;
    int64_t jitter;
    int64_t delta;
    int64_t result;

    if (fails < 1) {
        fails = 1;
    }
    for (i = 1; i < fails; i++) {
        base *= 2;
        if (base > PAV_PUSH_BACKOFF_MAX_MS) {
            base = PAV_PUSH_BACKOFF_MAX_MS;
            break;
        }
    }
    jitter = (base * 20) / 100;
    delta = jitter > 0 ? (wall_ms() % (2 * jitter + 1)) - jitter : 0;
    result = base + delta;
    if (result < PAV_PUSH_BACKOFF_BASE_MS) {
        result = PAV_PUSH_BACKOFF_BASE_MS;
    }
    return result;
}

static void push_post(PushOwn *own, int closed, int opened, int status, int auth_rc, const char *data) {
    PushResult *r;

    if (own == NULL) {
        return;
    }
    r = calloc(1, sizeof(*r));
    if (r == NULL) {
        return;
    }
    r->kind = SYNC_KIND_PUSH;
    copy_fit(r->account_id, sizeof(r->account_id), own->account_id);
    r->gen = own->gen;
    r->closed = closed;
    r->opened = opened;
    r->status = status;
    r->auth_rc = auth_rc;
    r->own = own;
    if (data != NULL) {
        r->session_json = sync_dup(data);
    }
    if (sync_stopped() || pav_core_post_sync(r) != 0) {
        if (closed) {
            push_release_closed(own);
        }
        pav_sync_result_free(r);
    }
}

static void push_on_event(PavPush *p, const char *event, const char *data, void *user) {
    PushOwn *own = user;

    (void)p;
    if (own == NULL) {
        return;
    }
    if (event != NULL && strcmp(event, "ping") == 0) {
        return;
    }
    if (data == NULL || data[0] == '\0') {
        return;
    }
    if (event != NULL && strcmp(event, "open") == 0) {
        push_post(own, 0, 1, 200, 0, NULL);
        return;
    }
    push_post(own, 0, 0, 200, 0, data);
}

static void push_on_done(PavPush *p, int status, int auth_rc, void *user) {
    PushOwn *own = user;

    (void)p;
    if (own == NULL) {
        return;
    }
    push_post(own, 1, 0, status, auth_rc, NULL);
}

static void push_hold_own(PushOwn *own) {
    if (own != NULL) {
        atomic_fetch_add(&own->refs, 1);
    }
}

static void push_drop_own(PushOwn *own) {
    if (own != NULL && atomic_fetch_sub(&own->refs, 1) == 1) {
        free(own);
    }
}

/* Drop the supervisor's hold after the net thread has finished the stream. */
static void push_release_closed(PushOwn *own) {
    PavSup *s;

    if (own == NULL) {
        return;
    }
    pthread_mutex_lock(&g_sync_mu);
    s = find_sup(own->account_id);
    if (s != NULL && s->push == own) {
        s->push = NULL;
        s->push_open = 0;
        s->push_live = 0;
    }
    pthread_mutex_unlock(&g_sync_mu);
    push_drop_own(own);
}

static void push_close_sup(PavSup *s) {
    PushOwn *own;

    if (s == NULL) {
        return;
    }
    pthread_mutex_lock(&g_sync_mu);
    own = s->push;
    s->push_live = 0;
    s->push_debounce_ms = 0;
    if (own != NULL) {
        /* Hold across the unlock. The sync thread may drop the supervisor
           hold as soon as on_done is applied. */
        push_hold_own(own);
        s->push_open = 1;
        own->push.cancelled = 1;
    }
    pthread_mutex_unlock(&g_sync_mu);
    if (own != NULL) {
        pav_net_push_close(&own->push);
        push_drop_own(own);
    }
}

static void push_wait_closed(void) {
    for (;;) {
        PavSup *s;
        int busy = 0;

        pthread_mutex_lock(&g_sync_mu);
        for (s = g_sup; s != NULL; s = s->next) {
            if (s->push != NULL) {
                busy = 1;
                break;
            }
        }
        pthread_mutex_unlock(&g_sync_mu);
        if (!busy) {
            return;
        }
        {
            struct timespec ts;

            ts.tv_sec = 0;
            ts.tv_nsec = 1000000L;
            nanosleep(&ts, NULL);
        }
    }
}

static int push_wanted_remote(PavSup *s, const char *jmap_id) {
    SupRemote *r;

    if (s == NULL || jmap_id == NULL) {
        return 0;
    }
    for (r = s->remotes; r != NULL; r = r->next) {
        if (strcmp(r->jmap_id, jmap_id) == 0) {
            return 1;
        }
    }
    return 0;
}

static void push_note_change(PavSup *s, json_t *root) {
    json_t *changed;
    const char *aid;
    json_t *types;
    int hit = 0;

    changed = json_object_get(root, "changed");
    if (!json_is_object(changed)) {
        return;
    }
    json_object_foreach(changed, aid, types) {
        (void)types;
        if (push_wanted_remote(s, aid)) {
            hit = 1;
            break;
        }
    }
    if (!hit) {
        return;
    }
    pthread_mutex_lock(&g_sync_mu);
    s->push_pending = 1;
    if (s->push_debounce_ms == 0) {
        s->push_debounce_ms = wall_ms() + PAV_PUSH_DEBOUNCE_MS;
    }
    pthread_mutex_unlock(&g_sync_mu);
}

static void push_start_own(PavSup *s) {
    PushOwn *own;
    PavJmapSession sess;
    char err[160];
    char expanded[2048];

    if (s == NULL || s->event_url[0] == '\0') {
        return;
    }
    if (pav_jmap_event_source_url(s->event_url, expanded, sizeof(expanded)) != 0) {
        pthread_mutex_lock(&g_sync_mu);
        s->push_fallback = 1;
        pthread_mutex_unlock(&g_sync_mu);
        return;
    }
    own = calloc(1, sizeof(*own));
    if (own == NULL) {
        return;
    }
    atomic_init(&own->refs, 1);
    copy_fit(own->url, sizeof(own->url), expanded);
    copy_fit(own->account_id, sizeof(own->account_id), s->account_id);
    copy_fit(own->keyring_user, sizeof(own->keyring_user), s->keyring_user);
    copy_fit(own->username, sizeof(own->username), s->username);
    copy_fit(own->auth_method, sizeof(own->auth_method), s->auth);
    copy_fit(own->ca_file, sizeof(own->ca_file), s->ca_file);
    pthread_mutex_lock(&g_sync_mu);
    s->push_gen++;
    own->gen = s->push_gen;
    s->push = own;
    s->push_open = 1;
    s->push_live = 0;
    s->push_due_ms = 0;
    pthread_mutex_unlock(&g_sync_mu);
    own->push.url = own->url;
    own->push.account_id = own->account_id;
    own->push.keyring_user = own->keyring_user;
    own->push.username = own->username;
    own->push.auth_method = own->auth_method;
    own->push.ca_file = own->ca_file;
    own->push.on_event = push_on_event;
    own->push.on_done = push_on_done;
    own->push.user = own;
    if (pav_net_push_open(&own->push) != 0) {
        pthread_mutex_lock(&g_sync_mu);
        if (s->push == own) {
            s->push = NULL;
            s->push_open = 0;
        }
        s->push_fails++;
        s->push_due_ms = wall_ms() + push_backoff_ms(s->push_fails);
        if (s->push_fails >= 3) {
            s->push_fallback = 1;
        }
        pthread_mutex_unlock(&g_sync_mu);
        push_drop_own(own);
    }
    (void)sess;
    (void)err;
}

static void push_open_session(PavSup *s, const char *session_json) {
    PavJmapSession sess;
    char err[160];
    char prev[2048];
    int open;
    int same;

    if (s == NULL) {
        return;
    }
    memset(&sess, 0, sizeof(sess));
    if (session_json == NULL || pav_jmap_parse_session(session_json, strlen(session_json), &sess, err, sizeof(err)) != 0) {
        pthread_mutex_lock(&g_sync_mu);
        s->event_url[0] = '\0';
        s->push_fallback = 1;
        pthread_mutex_unlock(&g_sync_mu);
        return;
    }
    pthread_mutex_lock(&g_sync_mu);
    copy_fit(prev, sizeof(prev), s->event_url);
    copy_fit(s->event_url, sizeof(s->event_url), sess.event_source_url);
    open = s->push_open;
    same = strcmp(prev, s->event_url) == 0;
    pthread_mutex_unlock(&g_sync_mu);
    pav_jmap_session_free(&sess);
    if (open && same) {
        return;
    }
    if (open && !same) {
        pthread_mutex_lock(&g_sync_mu);
        s->push_reopen = 1;
        pthread_mutex_unlock(&g_sync_mu);
        push_close_sup(s);
        return;
    }
    if (s->event_url[0] == '\0') {
        pthread_mutex_lock(&g_sync_mu);
        s->push_fallback = 1;
        pthread_mutex_unlock(&g_sync_mu);
        return;
    }
    push_start_own(s);
}

static void push_fail(PavSup *s) {
    pthread_mutex_lock(&g_sync_mu);
    s->push_live = 0;
    s->push_fails++;
    if (s->push_fails >= 3) {
        s->push_fallback = 1;
        s->push_due_ms = wall_ms() + g_push_retry_ms;
    } else {
        s->push_due_ms = wall_ms() + push_backoff_ms(s->push_fails);
    }
    pthread_mutex_unlock(&g_sync_mu);
}

static void push_apply(void *result) {
    PushResult *r = result;
    PavSup *s;
    json_t *root;
    const char *type;

    if (r == NULL) {
        return;
    }
    pthread_mutex_lock(&g_sync_mu);
    s = find_sup(r->account_id);
    pthread_mutex_unlock(&g_sync_mu);
    if (s == NULL || g_sync_stop) {
        if (r->closed) {
            push_release_closed(r->own);
            r->own = NULL;
        }
        pav_sync_result_free(r);
        return;
    }
    if (r->opened) {
        pthread_mutex_lock(&g_sync_mu);
        s->push_live = 1;
        s->push_fails = 0;
        s->push_fallback = 0;
        pthread_mutex_unlock(&g_sync_mu);
        pav_sync_result_free(r);
        return;
    }
    if (r->closed) {
        PushOwn *own = r->own;
        int matched = 0;

        pthread_mutex_lock(&g_sync_mu);
        if (s->push == own) {
            s->push = NULL;
            s->push_open = 0;
            s->push_live = 0;
            matched = 1;
        }
        pthread_mutex_unlock(&g_sync_mu);
        push_drop_own(own);
        r->own = NULL;
        if (!matched) {
            pav_sync_result_free(r);
            return;
        }
        if (r->auth_rc == PAV_SECRET_LOCKED) {
            publish_state(s, "locked", "keyring is locked", 1, PAV_ACT_FAILED);
            pav_sync_result_free(r);
            return;
        }
        if (r->auth_rc == PAV_SECRET_MISSING || r->auth_rc == PAV_SECRET_FAILED || r->status == 401) {
            publish_state(s, "error:auth", "authentication failed", 0, PAV_ACT_FAILED);
            pav_sync_result_free(r);
            return;
        }
        if (s->enabled && strcmp(s->state, "error:auth") != 0 && strcmp(s->state, "disabled") != 0) {
            if (!s->push_reopen) {
                push_fail(s);
            }
            if (s->push_reopen) {
                pthread_mutex_lock(&g_sync_mu);
                s->push_reopen = 0;
                s->push_due_ms = 0;
                pthread_mutex_unlock(&g_sync_mu);
                push_start_own(s);
            }
        }
        pav_sync_result_free(r);
        return;
    }
    pthread_mutex_lock(&g_sync_mu);
    if (!s->push_live) {
        s->push_live = 1;
        s->push_fails = 0;
        s->push_fallback = 0;
    }
    pthread_mutex_unlock(&g_sync_mu);
    if (r->session_json == NULL) {
        pav_sync_result_free(r);
        return;
    }
    root = json_loads(r->session_json, 0, NULL);
    type = root != NULL ? json_string_value(json_object_get(root, "@type")) : NULL;
    if (type == NULL && root != NULL) {
        type = json_string_value(json_object_get(root, "type"));
    }
    if (type != NULL && strcmp(type, "StateChange") == 0) {
        push_note_change(s, root);
    }
    json_decref(root);
    pav_sync_result_free(r);
}

static void push_on_idle(PavSup *s) {
    int pending = 0;

    if (s == NULL) {
        return;
    }
    pthread_mutex_lock(&g_sync_mu);
    pending = s->push_pending && s->push_debounce_ms > 0 && wall_ms() >= s->push_debounce_ms;
    if (pending) {
        s->push_pending = 0;
        s->push_debounce_ms = 0;
    }
    pthread_mutex_unlock(&g_sync_mu);
    if (pending && strcmp(s->state, "idle") == 0) {
        start_delta(s);
    }
}

static int64_t push_next_deadline(void) {
    PavSup *s;
    int64_t next = 0;

    pthread_mutex_lock(&g_sync_mu);
    for (s = g_sup; s != NULL; s = s->next) {
        int64_t cand = 0;

        if (s->push_debounce_ms > 0) {
            cand = s->push_debounce_ms;
        }
        if (s->push_due_ms > 0 && (cand == 0 || s->push_due_ms < cand)) {
            cand = s->push_due_ms;
        }
        if (cand > 0 && (next == 0 || cand < next)) {
            next = cand;
        }
    }
    pthread_mutex_unlock(&g_sync_mu);
    return next;
}

static void push_run_due(void) {
    PavSup *s;
    int64_t now = wall_ms();

    pthread_mutex_lock(&g_sync_mu);
    s = g_sup;
    pthread_mutex_unlock(&g_sync_mu);
    for (; s != NULL; s = s->next) {
        int debounce = 0;
        int reopen = 0;
        int idle = 0;

        pthread_mutex_lock(&g_sync_mu);
        idle = strcmp(s->state, "idle") == 0;
        if (s->push_pending && s->push_debounce_ms > 0 && now >= s->push_debounce_ms) {
            debounce = 1;
            if (idle && s->inflight == NULL) {
                s->push_pending = 0;
                s->push_debounce_ms = 0;
            }
        }
        if (!s->push_open && s->enabled && s->event_url[0] != '\0' && s->push_due_ms > 0 && now >= s->push_due_ms &&
            strcmp(s->state, "error:auth") != 0) {
            reopen = 1;
            s->push_due_ms = 0;
        }
        pthread_mutex_unlock(&g_sync_mu);
        if (debounce && idle && s->inflight == NULL) {
            start_delta(s);
        }
        if (reopen) {
            push_start_own(s);
        }
    }
}

static void push_on_wake(void) {
    int64_t next = push_next_deadline();

    if (next == 0 || wall_ms() < next) {
        return;
    }
    if (pthread_mutex_trylock(&g_sync_op) == 0) {
        push_run_due();
        pthread_mutex_unlock(&g_sync_op);
        return;
    }
    (void)sync_job_push(SYNC_JOB_PUSH, NULL);
}

static void push_hook_cb(void *user) {
    (void)user;
    (void)sync_job_push(SYNC_JOB_HOOK, NULL);
}

static void push_boot(void) {
    const PavPlatform *p = pav_platform();

    if (p == NULL) {
        return;
    }
    if (p->on_network_change != NULL) {
        p->on_network_change(push_hook_cb, NULL);
    }
    if (p->on_resume != NULL) {
        p->on_resume(push_hook_cb, NULL);
    }
}

static void push_shutdown(void) {
    const PavPlatform *p = pav_platform();
    PavSup *s;

    if (p != NULL) {
        if (p->on_network_change != NULL) {
            p->on_network_change(NULL, NULL);
        }
        if (p->on_resume != NULL) {
            p->on_resume(NULL, NULL);
        }
    }
    pthread_mutex_lock(&g_sync_mu);
    s = g_sup;
    pthread_mutex_unlock(&g_sync_mu);
    for (; s != NULL; s = s->next) {
        push_close_sup(s);
    }
}

static void push_network_or_resume(void) {
    PavSup *s;

    pthread_mutex_lock(&g_sync_mu);
    s = g_sup;
    pthread_mutex_unlock(&g_sync_mu);
    for (; s != NULL; s = s->next) {
        int idle = 0;

        if (!s->enabled) {
            continue;
        }
        pthread_mutex_lock(&g_sync_mu);
        s->push_fails = 0;
        s->push_due_ms = 0;
        idle = strcmp(s->state, "idle") == 0 && s->inflight == NULL && s->api_url[0] != '\0';
        pthread_mutex_unlock(&g_sync_mu);
        if (s->push_open) {
            pthread_mutex_lock(&g_sync_mu);
            s->push_reopen = 1;
            pthread_mutex_unlock(&g_sync_mu);
            push_close_sup(s);
        } else if (s->event_url[0] != '\0') {
            push_start_own(s);
        }
        if (idle) {
            start_delta(s);
        }
    }
}

void pav_sync_set_push_retry_ms(int64_t ms) {
    if (ms < 1000) {
        ms = 1000;
    }
    g_push_retry_ms = ms;
}

int pav_sync_push_live(const char *account_id) {
    PavSup *s;
    int live = 0;

    pthread_mutex_lock(&g_sync_mu);
    s = find_sup(account_id);
    if (s != NULL) {
        live = s->push_live;
    }
    pthread_mutex_unlock(&g_sync_mu);
    return live;
}

int pav_sync_push_fallback(const char *account_id) {
    PavSup *s;
    int fallback = 0;

    pthread_mutex_lock(&g_sync_mu);
    s = find_sup(account_id);
    if (s != NULL) {
        fallback = s->push_fallback;
    }
    pthread_mutex_unlock(&g_sync_mu);
    return fallback;
}
