#ifndef PAV_LOGDB_H
#define PAV_LOGDB_H

#include <sqlite3.h>

#include <stddef.h>
#include <stdint.h>

/* log.db (H-4 Lock). Only the log thread calls these; nothing else opens
   log.db. None of them log. */

typedef struct PavLogRow {
    int64_t seq;
    int64_t ts;
    int level;
    const char *subsystem;
    const char *text;
} PavLogRow;

#include "pavillion.h"

/* PavLogStats is in pavillion.h; cap_mb is left 0 here. */

/* Opens or creates path (0600, WAL, auto_vacuum=INCREMENTAL), runs the log
   migrations, and starts a session row (source "run"). *max_seq is the
   largest seq stored, 0 when empty. A log.db newer than the binary fails. */
int pav_logdb_open(const char *path, sqlite3 **out, int64_t *session, int64_t *max_seq, char *err,
                   size_t err_len);
/* Writes rows in one transaction with a prepared insert. */
int pav_logdb_insert(sqlite3 *db, int64_t session, const PavLogRow *rows, size_t count);
/* bytes is (page_count - freelist_count) * page_size. */
int pav_logdb_stats(sqlite3 *db, PavLogStats *out);
/* Deletes the oldest seq first in chunks of 1,000 rows until bytes <= cap,
   drops sessions with no lines (the current one stays), then
   incremental_vacuum. out is the stats after. */
int pav_logdb_trim(sqlite3 *db, int64_t cap_bytes, int64_t keep_session, PavLogStats *out);
/* Deletes nothing: estimates the stats after a trim to cap_bytes. */
int pav_logdb_trim_preview(sqlite3 *db, int64_t cap_bytes, PavLogStats *out);
/* log.query and log.export (H-4 Lock). session 0 is every session. level_mask
   bit n keeps level n. Rows go to fn as C-CORE file lines with a UTC stamp
   and trailing newline: newest first below before_seq (0 is no bound) and
   within since <= ts < until. fn returns 0 to go on, 1 to stop, -1 to fail. */
typedef struct PavLogQuery {
    int64_t before_seq;
    int has_since;
    int64_t since;
    int has_until;
    int64_t until;
    int64_t session;
    unsigned level_mask;
} PavLogQuery;
/* session is the row's session id (H-4 separators). */
typedef int (*PavLogLineFn)(void *ctx, int64_t seq, int64_t session, const char *line);
/* The session row's start, UTC ms. -1 when there is no such session. */
int pav_logdb_session_started(sqlite3 *db, int64_t id, int64_t *started);
int pav_logdb_walk(sqlite3 *db, const PavLogQuery *q, PavLogLineFn fn, void *ctx);
/* The newest session id below current, or 0 when there is none. */
int pav_logdb_previous_session(sqlite3 *db, int64_t current, int64_t *out);
/* Newest first. Caller owns *json_array. */
int pav_logdb_watchdog_list(sqlite3 *db, int limit, char **json_out);
/* keywords JSON for one log seq, or "{}" when the row is missing. */
int pav_logdb_log_keywords(sqlite3 *db, int64_t seq, char *out, size_t out_len);
/* Sets one mark on a log or watchdog row. missing is 1 when the row is absent.
   Caller frees *keywords. */
int pav_logdb_set_mark(sqlite3 *db, const char *kind, int64_t id, const char *mark, int on, char **keywords,
                       int *missing);

/* Defined in pavillion.c. Runs fn on the log thread with the open log.db and
   the current session id, and returns what fn returns. -2 when log.db is not
   open (a test sink, no profile, or a failed attach). */
typedef int (*PavLogDbFn)(void *ctx, sqlite3 *db, int64_t session);
int pav_log_db_call(PavLogDbFn fn, void *ctx);

/* Checkpoints the WAL and closes. */
void pav_logdb_close(sqlite3 *db);

#endif
