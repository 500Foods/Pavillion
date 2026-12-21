#ifndef PAV_WORK_H
#define PAV_WORK_H

/* Work pool of 2. MIME parse and sanitize run here. A worker never holds
   a sqlite3 *; store writes go through pav_db_call. */

int pav_work_start(void);
void pav_work_stop(void);

/* Queue fn(ctx). 0, or -1 when the pool is stopped or the queue is full.
   When the pool is not running, fn runs on the caller. */
int pav_work_submit(void (*fn)(void *), void *ctx);

/* Run fn(ctx) on the pool and wait. Returns fn's result. When the pool is
   not running, fn runs on the caller. */
int pav_work_call(int (*fn)(void *), void *ctx);

#endif
