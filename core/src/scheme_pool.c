/* Scheme pool of 4. pav_protocol_submit runs pav_protocol here. */

#define _POSIX_C_SOURCE 200809L

#include "pav_scheme.h"

#include "pav_platform.h"
#include "pav_watchdog.h"
#include "pavillion.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SCHEME_CAP 256
#define SCHEME_THREADS 4

typedef struct SchemeJob {
    char *req;
    pav_protocol_done done;
    void *user;
} SchemeJob;

static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cv = PTHREAD_COND_INITIALIZER;
static void *g_threads[SCHEME_THREADS];
static int g_alive;
static int g_stop;
static SchemeJob *g_q[SCHEME_CAP];
static int g_n;

static void run_job(SchemeJob *job) {
    PavBytes out;

    memset(&out, 0, sizeof(out));
    if (pav_protocol(job->req, &out) != 0) {
        memset(&out, 0, sizeof(out));
        out.status = 500;
    }
    if (job->done != NULL) {
        job->done(job->user, &out);
    } else {
        pavillion_free(out.headers_json);
        pavillion_free(out.body);
    }
    free(job->req);
    free(job);
}

static void *scheme_main(void *arg) {
    char name[16];
    int slot;

    snprintf(name, sizeof(name), "scheme-%d", arg != NULL ? *(int *)arg : 0);
    slot = pav_watchdog_register(name);
    for (;;) {
        SchemeJob *job;

        pthread_mutex_lock(&g_mu);
        while (g_n == 0 && !g_stop) {
            pav_watchdog_idle(slot, &g_cv, &g_mu);
        }
        if (g_n == 0 && g_stop) {
            g_alive--;
            pthread_cond_broadcast(&g_cv);
            pthread_mutex_unlock(&g_mu);
            break;
        }
        job = g_q[0];
        if (g_n > 1) {
            memmove(&g_q[0], &g_q[1], (size_t)(g_n - 1) * sizeof(g_q[0]));
        }
        g_n--;
        pthread_mutex_unlock(&g_mu);
        run_job(job);
        pav_watchdog_beat(slot);
    }
    pav_watchdog_unregister(slot);
    return NULL;
}

int pav_scheme_start(void) {
    int i;
    static int scheme_ids[SCHEME_THREADS];

    pthread_mutex_lock(&g_mu);
    if (g_alive > 0) {
        pthread_mutex_unlock(&g_mu);
        return 0;
    }
    g_stop = 0;
    g_n = 0;
    for (i = 0; i < SCHEME_THREADS; i++) {
        scheme_ids[i] = i;
        if (pav_thread_create(&g_threads[i], scheme_main, &scheme_ids[i]) != 0) {
            g_stop = 1;
            pthread_cond_broadcast(&g_cv);
            pthread_mutex_unlock(&g_mu);
            pav_scheme_stop();
            return -1;
        }
        g_alive++;
    }
    pthread_mutex_unlock(&g_mu);
    return 0;
}

void pav_scheme_stop(void) {
    int i;
    void *threads[SCHEME_THREADS];

    pthread_mutex_lock(&g_mu);
    if (g_alive == 0 && g_threads[0] == NULL) {
        pthread_mutex_unlock(&g_mu);
        return;
    }
    g_stop = 1;
    pthread_cond_broadcast(&g_cv);
    while (g_alive > 0) {
        pthread_cond_wait(&g_cv, &g_mu);
    }
    for (i = 0; i < SCHEME_THREADS; i++) {
        threads[i] = g_threads[i];
        g_threads[i] = NULL;
    }
    pthread_mutex_unlock(&g_mu);
    for (i = 0; i < SCHEME_THREADS; i++) {
        if (threads[i] != NULL) {
            pav_thread_join(threads[i]);
        }
    }
}

int pav_protocol_submit(const char *req_json, pav_protocol_done done, void *user) {
    SchemeJob *job;
    size_t n;

    if (done == NULL) {
        return -1;
    }
    job = calloc(1, sizeof(*job));
    if (job == NULL) {
        return -1;
    }
    n = req_json != NULL ? strlen(req_json) : 0;
    job->req = malloc(n + 1);
    if (job->req == NULL) {
        free(job);
        return -1;
    }
    if (n > 0) {
        memcpy(job->req, req_json, n);
    }
    job->req[n] = '\0';
    job->done = done;
    job->user = user;

    pthread_mutex_lock(&g_mu);
    if (g_alive == 0 || g_stop || g_n >= SCHEME_CAP) {
        pthread_mutex_unlock(&g_mu);
        run_job(job);
        return 0;
    }
    g_q[g_n++] = job;
    pthread_cond_signal(&g_cv);
    pthread_mutex_unlock(&g_mu);
    return 0;
}
