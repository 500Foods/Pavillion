#ifndef PAV_WATCHDOG_H
#define PAV_WATCHDOG_H

#include <pthread.h>
#include <sqlite3.h>
#include <stdint.h>

/* H-5 Lock. Heartbeats are atomic stores. The watchdog thread never opens
   SQLite. The log thread writes stall rows. */

#define PAV_WD_NAME_MAX 24
#define PAV_WD_OP_MAX 64

int pav_watchdog_start(void);
void pav_watchdog_stop(void);

/* Returns a slot, or -1. name is copied, truncated to PAV_WD_NAME_MAX-1. */
int pav_watchdog_register(const char *name);
void pav_watchdog_unregister(int slot);
void pav_watchdog_beat(int slot);
/* Beat, then wait at most 1 s. Caller holds mu. */
void pav_watchdog_idle(int slot, pthread_cond_t *cv, pthread_mutex_t *mu);

void pav_watchdog_js_beat(const char *op);
void pav_watchdog_host_beat(void);
void pav_watchdog_set_ui_visible(int visible);
/* responsive: -1 unknown, 0 no, 1 yes. */
void pav_watchdog_set_webkit(int responsive);

/* Log thread only. Applies queued open and close rows. */
int pav_watchdog_apply(sqlite3 *db, int64_t session);
int pav_watchdog_pending(void);

/* Test-only. grace_ms and stall_ms below 1 restore the Lock defaults. */
void pav_watchdog_test_limits(int grace_ms, int stall_ms);

/* Fills ages for watchdog.status. threads_json is a JSON array text. */
int pav_watchdog_status(int64_t *js_age, int64_t *host_age, int *js_armed, int *host_armed, int *ui_visible,
                        int *webkit, char *threads_json, size_t threads_len);

#endif
