/* Work pool of 2. MIME and sanitize. */

#define _POSIX_C_SOURCE 200809L

#include "pav_work.h"

#include "pav_platform.h"
#include "pav_watchdog.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WORK_CAP 32
#define WORK_THREADS 2

typedef struct WorkJob {
    void (*async_fn)(void *);
    int (*call_fn)(void *);
    void *ctx;
    int result;
    int done;
    pthread_mutex_t mu;
    pthread_cond_t cv;
} WorkJob;

static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cv = PTHREAD_COND_INITIALIZER;
static void *g_threads[WORK_THREADS];
static int g_alive;
static int g_stop;
static WorkJob *g_q[WORK_CAP];
static int g_n;

static void *work_main(void *arg) {
    char name[16];
    int slot;

    snprintf(name, sizeof(name), "work-%d", arg != NULL ? *(int *)arg : 0);
    slot = pav_watchdog_register(name);
    for (;;) {
        WorkJob *job;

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

        if (job->call_fn != NULL) {
            job->result = job->call_fn(job->ctx);
        } else if (job->async_fn != NULL) {
            job->async_fn(job->ctx);
            job->result = 0;
        }
        pav_watchdog_beat(slot);
        /* pav_work_call keeps job on the caller's stack and returns as soon
           as done is set. Do not read job after the signal. */
        {
            int async = job->async_fn != NULL;

            pthread_mutex_lock(&job->mu);
            job->done = 1;
            pthread_cond_signal(&job->cv);
            pthread_mutex_unlock(&job->mu);
            if (async) {
                pthread_mutex_destroy(&job->mu);
                pthread_cond_destroy(&job->cv);
                free(job);
            }
        }
    }
    pav_watchdog_unregister(slot);
    return NULL;
}

int pav_work_start(void) {
    int i;

    pthread_mutex_lock(&g_mu);
    if (g_alive > 0) {
        pthread_mutex_unlock(&g_mu);
        return 0;
    }
    g_stop = 0;
    g_n = 0;
    static int work_ids[WORK_THREADS];

    for (i = 0; i < WORK_THREADS; i++) {
        work_ids[i] = i;
        if (pav_thread_create(&g_threads[i], work_main, &work_ids[i]) != 0) {
            g_stop = 1;
            pthread_cond_broadcast(&g_cv);
            pthread_mutex_unlock(&g_mu);
            pav_work_stop();
            return -1;
        }
        g_alive++;
    }
    pthread_mutex_unlock(&g_mu);
    return 0;
}

void pav_work_stop(void) {
    int i;
    void *threads[WORK_THREADS];
    int n = 0;

    pthread_mutex_lock(&g_mu);
    if (g_alive == 0 && g_threads[0] == NULL && g_threads[1] == NULL) {
        pthread_mutex_unlock(&g_mu);
        return;
    }
    g_stop = 1;
    pthread_cond_broadcast(&g_cv);
    while (g_alive > 0) {
        pthread_cond_wait(&g_cv, &g_mu);
    }
    for (i = 0; i < WORK_THREADS; i++) {
        threads[i] = g_threads[i];
        g_threads[i] = NULL;
        if (threads[i] != NULL) {
            n++;
        }
    }
    pthread_mutex_unlock(&g_mu);
    for (i = 0; i < WORK_THREADS; i++) {
        if (threads[i] != NULL) {
            pav_thread_join(threads[i]);
        }
    }
    (void)n;
}

static int work_push(WorkJob *job) {
    pthread_mutex_lock(&g_mu);
    if (g_alive == 0) {
        pthread_mutex_unlock(&g_mu);
        return 1;
    }
    if (g_stop || g_n >= WORK_CAP) {
        pthread_mutex_unlock(&g_mu);
        return -1;
    }
    g_q[g_n++] = job;
    pthread_cond_signal(&g_cv);
    pthread_mutex_unlock(&g_mu);
    return 0;
}

int pav_work_submit(void (*fn)(void *), void *ctx) {
    WorkJob *job;
    int pushed;

    if (fn == NULL) {
        return -1;
    }
    job = calloc(1, sizeof(*job));
    if (job == NULL) {
        return -1;
    }
    job->async_fn = fn;
    job->ctx = ctx;
    pthread_mutex_init(&job->mu, NULL);
    pthread_cond_init(&job->cv, NULL);
    pushed = work_push(job);
    if (pushed == 1) {
        fn(ctx);
        pthread_mutex_destroy(&job->mu);
        pthread_cond_destroy(&job->cv);
        free(job);
        return 0;
    }
    if (pushed != 0) {
        pthread_mutex_destroy(&job->mu);
        pthread_cond_destroy(&job->cv);
        free(job);
        return -1;
    }
    return 0;
}

int pav_work_call(int (*fn)(void *), void *ctx) {
    WorkJob job;
    int pushed;
    int result;

    if (fn == NULL) {
        return -1;
    }
    memset(&job, 0, sizeof(job));
    job.call_fn = fn;
    job.ctx = ctx;
    pthread_mutex_init(&job.mu, NULL);
    pthread_cond_init(&job.cv, NULL);
    pushed = work_push(&job);
    if (pushed == 1) {
        result = fn(ctx);
        pthread_mutex_destroy(&job.mu);
        pthread_cond_destroy(&job.cv);
        return result;
    }
    if (pushed != 0) {
        pthread_mutex_destroy(&job.mu);
        pthread_cond_destroy(&job.cv);
        return -1;
    }
    pthread_mutex_lock(&job.mu);
    while (!job.done) {
        pthread_cond_wait(&job.cv, &job.mu);
    }
    result = job.result;
    pthread_mutex_unlock(&job.mu);
    pthread_mutex_destroy(&job.mu);
    pthread_cond_destroy(&job.cv);
    return result;
}
