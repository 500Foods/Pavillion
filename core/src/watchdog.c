#if defined(__linux__)
#define _GNU_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE
#endif

#include "pav_watchdog.h"

#include "pav_platform.h"
#include "pavillion.h"

#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define WD_SLOTS 32
#define WD_PENDING 64
#define WD_TICK_MS 1000
#define WD_STALL_MS 3000
#define WD_GRACE_MS 10000

enum { WD_OPEN = 1, WD_CLOSE = 2 };

typedef struct WdSlot {
    atomic_int used;
    atomic_llong beat_ms;
    char name[PAV_WD_NAME_MAX];
    int stalling;
    int64_t stall_id;
    int64_t stall_started_utc;
    int64_t stall_started_mono;
} WdSlot;

typedef struct WdPend {
    int kind;
    int64_t id;
    int64_t started;
    int64_t ended;
    int64_t duration_ms;
    char side[8];
    char name[PAV_WD_NAME_MAX];
    char js_op[PAV_WD_OP_MAX];
    int64_t js_age_ms;
    int64_t host_age_ms;
    int webkit_responsive;
    int core_rss_kb;
    int children_rss_kb;
    int child_count;
} WdPend;

static WdSlot g_slots[WD_SLOTS];
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static WdPend g_pend[WD_PENDING];
static int g_pend_n;
static int64_t g_next_id = 1;

static atomic_llong g_js_beat;
static atomic_llong g_host_beat;
static atomic_int g_js_armed;
static atomic_int g_host_armed;
static atomic_int g_ui_visible = 1;
static atomic_int g_webkit = -1;
static char g_js_op[PAV_WD_OP_MAX];

static void *g_thread;
static atomic_int g_alive;
static atomic_int g_stop;
static int64_t g_started_mono;
static int g_grace_ms = WD_GRACE_MS;
static int g_stall_ms = WD_STALL_MS;

static int64_t mono_ms(void) {
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (int64_t)ts.tv_sec * 1000 + (int64_t)(ts.tv_nsec / 1000000L);
}

static void copy_name(char *dst, size_t n, const char *src) {
    size_t i = 0;

    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    while (src[i] != '\0' && i + 1 < n) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static int64_t age_of(atomic_llong *beat, int64_t now) {
    int64_t then = atomic_load(beat);

    if (then <= 0 || now < then) {
        return 0;
    }
    return now - then;
}

static void snapshot_mem(WdPend *row) {
    PavMemoryInfo info;

    memset(&info, 0, sizeof(info));
    if (pav_memory_info(&info) == 0) {
        row->core_rss_kb = info.current_rss_kb;
        row->children_rss_kb = info.children_rss_kb;
        row->child_count = info.child_count;
    }
}

static void fill_ages(WdPend *row, int64_t now) {
    row->js_age_ms = atomic_load(&g_js_armed) ? age_of(&g_js_beat, now) : -1;
    row->host_age_ms = atomic_load(&g_host_armed) ? age_of(&g_host_beat, now) : -1;
    row->webkit_responsive = atomic_load(&g_webkit);
    pthread_mutex_lock(&g_mu);
    copy_name(row->js_op, sizeof(row->js_op), g_js_op);
    pthread_mutex_unlock(&g_mu);
    snapshot_mem(row);
}

static void queue_row(const WdPend *row) {
    pthread_mutex_lock(&g_mu);
    if (g_pend_n < WD_PENDING) {
        g_pend[g_pend_n++] = *row;
    }
    pthread_mutex_unlock(&g_mu);
}

static void emit_change(int64_t id, const char *side, const char *name, const char *state) {
    char json[192];

    snprintf(json, sizeof(json), "{\"id\":%lld,\"side\":\"%s\",\"name\":\"%s\",\"state\":\"%s\"}",
             (long long)id, side, name, state);
    (void)pav_event_post("watchdog.change", json);
}

static void open_stall(const char *side, const char *name, int64_t age, int64_t now, int64_t *id_out,
                       int64_t *started_utc, int64_t *started_mono) {
    WdPend row;

    memset(&row, 0, sizeof(row));
    pthread_mutex_lock(&g_mu);
    row.id = g_next_id++;
    pthread_mutex_unlock(&g_mu);
    row.kind = WD_OPEN;
    row.started = pav_now_ms();
    copy_name(row.side, sizeof(row.side), side);
    copy_name(row.name, sizeof(row.name), name);
    fill_ages(&row, now);
    queue_row(&row);
    pav_log("watchdog", PAV_WARN, 3, "stall %s %s %lld ms", side, name, (long long)age);
    emit_change(row.id, side, name, "open");
    *id_out = row.id;
    *started_utc = row.started;
    *started_mono = now;
}

static void close_stall(int64_t id, const char *side, const char *name, int64_t started_utc,
                        int64_t started_mono, int64_t now) {
    WdPend row;

    memset(&row, 0, sizeof(row));
    row.kind = WD_CLOSE;
    row.id = id;
    row.started = started_utc;
    row.ended = pav_now_ms();
    row.duration_ms = now - started_mono;
    copy_name(row.side, sizeof(row.side), side);
    copy_name(row.name, sizeof(row.name), name);
    queue_row(&row);
    pav_log("watchdog", PAV_INFO, 3, "stall ended %s %s %lld ms", side, name, (long long)row.duration_ms);
    emit_change(id, side, name, "closed");
}

static void check_side(int *stalling, int64_t *id, int64_t *started_utc, int64_t *started_mono,
                       const char *side, const char *name, int64_t age, int64_t now, int watch) {
    if (!watch) {
        if (*stalling) {
            close_stall(*id, side, name, *started_utc, *started_mono, now);
            *stalling = 0;
        }
        return;
    }
    if (age >= g_stall_ms) {
        if (!*stalling) {
            open_stall(side, name, age, now, id, started_utc, started_mono);
            *stalling = 1;
        }
    } else if (*stalling) {
        close_stall(*id, side, name, *started_utc, *started_mono, now);
        *stalling = 0;
    }
}

static int g_js_stalling;
static int64_t g_js_stall_id;
static int64_t g_js_stall_utc;
static int64_t g_js_stall_mono;
static int g_host_stalling;
static int64_t g_host_stall_id;
static int64_t g_host_stall_utc;
static int64_t g_host_stall_mono;
static int g_webkit_stalling;
static int64_t g_webkit_stall_id;
static int64_t g_webkit_stall_utc;
static int64_t g_webkit_stall_mono;
static int64_t g_webkit_bad_since;

static void tick(void) {
    int64_t now = mono_ms();
    int i;
    int visible = atomic_load(&g_ui_visible);
    int webkit = atomic_load(&g_webkit);

    if (now - g_started_mono < g_grace_ms) {
        return;
    }
    for (i = 0; i < WD_SLOTS; i++) {
        int64_t age;

        if (!atomic_load(&g_slots[i].used)) {
            continue;
        }
        age = age_of(&g_slots[i].beat_ms, now);
        check_side(&g_slots[i].stalling, &g_slots[i].stall_id, &g_slots[i].stall_started_utc,
                   &g_slots[i].stall_started_mono, "thread", g_slots[i].name, age, now, 1);
    }
    check_side(&g_js_stalling, &g_js_stall_id, &g_js_stall_utc, &g_js_stall_mono, "js", "js",
               atomic_load(&g_js_armed) ? age_of(&g_js_beat, now) : 0, now,
               atomic_load(&g_js_armed) && visible);
    check_side(&g_host_stalling, &g_host_stall_id, &g_host_stall_utc, &g_host_stall_mono, "host", "host",
               atomic_load(&g_host_armed) ? age_of(&g_host_beat, now) : 0, now, atomic_load(&g_host_armed));
    if (webkit == 0 && visible) {
        if (g_webkit_bad_since == 0) {
            g_webkit_bad_since = now;
        }
        check_side(&g_webkit_stalling, &g_webkit_stall_id, &g_webkit_stall_utc, &g_webkit_stall_mono, "webkit",
                   "webkit", now - g_webkit_bad_since, now, 1);
    } else {
        g_webkit_bad_since = 0;
        check_side(&g_webkit_stalling, &g_webkit_stall_id, &g_webkit_stall_utc, &g_webkit_stall_mono, "webkit",
                   "webkit", 0, now, 0);
    }
}

static void *watch_main(void *arg) {
    (void)arg;
    while (!atomic_load(&g_stop)) {
        struct timespec ts;

        tick();
        /* nanosleep rejects tv_nsec >= 1000000000. 1000 ms is one second. */
        ts.tv_sec = WD_TICK_MS / 1000;
        ts.tv_nsec = (long)(WD_TICK_MS % 1000) * 1000000L;
        nanosleep(&ts, NULL);
    }
    return NULL;
}

int pav_watchdog_start(void) {
    if (atomic_load(&g_alive)) {
        return -1;
    }
    atomic_store(&g_stop, 0);
    g_started_mono = mono_ms();
    g_js_stalling = 0;
    g_host_stalling = 0;
    g_webkit_stalling = 0;
    g_webkit_bad_since = 0;
    if (pav_thread_create(&g_thread, watch_main, NULL) != 0) {
        return -1;
    }
    atomic_store(&g_alive, 1);
    return 0;
}

void pav_watchdog_stop(void) {
    void *thread;

    if (!atomic_load(&g_alive)) {
        return;
    }
    atomic_store(&g_stop, 1);
    thread = g_thread;
    g_thread = NULL;
    pav_thread_join(thread);
    atomic_store(&g_alive, 0);
}

int pav_watchdog_register(const char *name) {
    int i;

    for (i = 0; i < WD_SLOTS; i++) {
        int expected = 0;

        if (atomic_compare_exchange_strong(&g_slots[i].used, &expected, 1)) {
            copy_name(g_slots[i].name, sizeof(g_slots[i].name), name);
            atomic_store(&g_slots[i].beat_ms, mono_ms());
            g_slots[i].stalling = 0;
            return i;
        }
    }
    return -1;
}

void pav_watchdog_unregister(int slot) {
    if (slot < 0 || slot >= WD_SLOTS) {
        return;
    }
    atomic_store(&g_slots[slot].used, 0);
    g_slots[slot].stalling = 0;
}

void pav_watchdog_beat(int slot) {
    if (slot < 0 || slot >= WD_SLOTS || !atomic_load(&g_slots[slot].used)) {
        return;
    }
    atomic_store(&g_slots[slot].beat_ms, mono_ms());
}

void pav_watchdog_idle(int slot, pthread_cond_t *cv, pthread_mutex_t *mu) {
    struct timespec ts;

    pav_watchdog_beat(slot);
    /* The store writer cond uses CLOCK_MONOTONIC on Linux. A REALTIME
       deadline on that cond is decades away, so the wait would not wake
       to stamp. clockwait names the clock. Other hosts keep REALTIME. */
#if defined(__linux__)
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        pthread_cond_wait(cv, mu);
        return;
    }
    ts.tv_sec += 1;
    (void)pthread_cond_clockwait(cv, mu, CLOCK_MONOTONIC, &ts);
#else
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) {
        pthread_cond_wait(cv, mu);
        return;
    }
    ts.tv_sec += 1;
    (void)pthread_cond_timedwait(cv, mu, &ts);
#endif
}

void pav_watchdog_js_beat(const char *op) {
    atomic_store(&g_js_beat, mono_ms());
    atomic_store(&g_js_armed, 1);
    if (op != NULL && op[0] != '\0') {
        pthread_mutex_lock(&g_mu);
        copy_name(g_js_op, sizeof(g_js_op), op);
        pthread_mutex_unlock(&g_mu);
    }
}

void pav_watchdog_host_beat(void) {
    atomic_store(&g_host_beat, mono_ms());
    atomic_store(&g_host_armed, 1);
}

void pav_watchdog_set_ui_visible(int visible) {
    atomic_store(&g_ui_visible, visible ? 1 : 0);
}

void pav_watchdog_set_webkit(int responsive) {
    if (responsive < -1) {
        responsive = -1;
    }
    if (responsive > 1) {
        responsive = 1;
    }
    atomic_store(&g_webkit, responsive);
}

int pav_watchdog_pending(void) {
    int n;

    pthread_mutex_lock(&g_mu);
    n = g_pend_n;
    pthread_mutex_unlock(&g_mu);
    return n;
}

int pav_watchdog_apply(sqlite3 *db, int64_t session) {
    WdPend rows[WD_PENDING];
    int n;
    int i;
    sqlite3_stmt *ins = NULL;
    sqlite3_stmt *upd = NULL;

    if (db == NULL) {
        return -1;
    }
    pthread_mutex_lock(&g_mu);
    n = g_pend_n;
    if (n > 0) {
        memcpy(rows, g_pend, (size_t)n * sizeof(rows[0]));
        g_pend_n = 0;
    }
    pthread_mutex_unlock(&g_mu);
    if (n == 0) {
        return 0;
    }
    if (sqlite3_prepare_v2(db,
                           "INSERT OR REPLACE INTO watchdog (id, session, started, ended, duration_ms, side, name, "
                           "js_op, js_age_ms, host_age_ms, webkit_responsive, core_rss_kb, children_rss_kb, child_count) "
                           "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
                           -1, &ins, NULL) != SQLITE_OK ||
        sqlite3_prepare_v2(db, "UPDATE watchdog SET ended=?, duration_ms=? WHERE id=?", -1, &upd, NULL) != SQLITE_OK) {
        sqlite3_finalize(ins);
        sqlite3_finalize(upd);
        return -1;
    }
    for (i = 0; i < n; i++) {
        if (rows[i].kind == WD_OPEN) {
            sqlite3_bind_int64(ins, 1, rows[i].id);
            sqlite3_bind_int64(ins, 2, session);
            sqlite3_bind_int64(ins, 3, rows[i].started);
            sqlite3_bind_null(ins, 4);
            sqlite3_bind_null(ins, 5);
            sqlite3_bind_text(ins, 6, rows[i].side, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(ins, 7, rows[i].name, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(ins, 8, rows[i].js_op, -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(ins, 9, rows[i].js_age_ms);
            sqlite3_bind_int64(ins, 10, rows[i].host_age_ms);
            sqlite3_bind_int(ins, 11, rows[i].webkit_responsive);
            sqlite3_bind_int(ins, 12, rows[i].core_rss_kb);
            sqlite3_bind_int(ins, 13, rows[i].children_rss_kb);
            sqlite3_bind_int(ins, 14, rows[i].child_count);
            if (sqlite3_step(ins) != SQLITE_DONE) {
                sqlite3_finalize(ins);
                sqlite3_finalize(upd);
                return -1;
            }
            sqlite3_reset(ins);
            sqlite3_clear_bindings(ins);
        } else {
            sqlite3_bind_int64(upd, 1, rows[i].ended);
            sqlite3_bind_int64(upd, 2, rows[i].duration_ms);
            sqlite3_bind_int64(upd, 3, rows[i].id);
            if (sqlite3_step(upd) != SQLITE_DONE) {
                sqlite3_finalize(ins);
                sqlite3_finalize(upd);
                return -1;
            }
            sqlite3_reset(upd);
            sqlite3_clear_bindings(upd);
        }
    }
    sqlite3_finalize(ins);
    sqlite3_finalize(upd);
    return 0;
}

void pav_watchdog_test_limits(int grace_ms, int stall_ms) {
    g_grace_ms = grace_ms < 1 ? WD_GRACE_MS : grace_ms;
    g_stall_ms = stall_ms < 1 ? WD_STALL_MS : stall_ms;
}

int pav_watchdog_status(int64_t *js_age, int64_t *host_age, int *js_armed, int *host_armed, int *ui_visible,
                        int *webkit, char *threads_json, size_t threads_len) {
    int64_t now = mono_ms();
    size_t used = 0;
    int i;
    int first = 1;

    if (js_age == NULL || host_age == NULL || js_armed == NULL || host_armed == NULL || ui_visible == NULL ||
        webkit == NULL || threads_json == NULL || threads_len < 3) {
        return -1;
    }
    *js_armed = atomic_load(&g_js_armed);
    *host_armed = atomic_load(&g_host_armed);
    *ui_visible = atomic_load(&g_ui_visible);
    *webkit = atomic_load(&g_webkit);
    *js_age = *js_armed ? age_of(&g_js_beat, now) : -1;
    *host_age = *host_armed ? age_of(&g_host_beat, now) : -1;
    threads_json[used++] = '[';
    for (i = 0; i < WD_SLOTS; i++) {
        int n;

        if (!atomic_load(&g_slots[i].used)) {
            continue;
        }
        n = snprintf(threads_json + used, threads_len - used, "%s{\"name\":\"%s\",\"ageMs\":%lld}", first ? "" : ",",
                     g_slots[i].name, (long long)age_of(&g_slots[i].beat_ms, now));
        if (n < 0 || (size_t)n >= threads_len - used) {
            return -1;
        }
        used += (size_t)n;
        first = 0;
    }
    if (used + 2 > threads_len) {
        return -1;
    }
    threads_json[used++] = ']';
    threads_json[used] = '\0';
    return 0;
}
