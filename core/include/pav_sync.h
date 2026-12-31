#ifndef PAV_SYNC_H
#define PAV_SYNC_H

#include <jansson.h>

#include <stdint.h>
#include <time.h>

/* Completions posted to the sync thread. The first field of each object is
   one of these kinds. Each value is unique: pav_sync_on_result dispatches on
   it. Body core is 7 so it cannot collide with push. */
#define PAV_SYNC_KIND_SESSION 0
#define PAV_SYNC_KIND_TYPES 1
#define PAV_SYNC_KIND_EMAIL 2
#define PAV_SYNC_KIND_BODY_RESUME 3
#define PAV_SYNC_KIND_PUSH 4
#define PAV_SYNC_KIND_CONTACTS 8
#define PAV_SYNC_KIND_CONTACT_BLOB 9

/* Register supervisors for the profile's enabled JMAP accounts and start the
   sync thread. Does not open a Session. The page calls pav_sync_now after the
   local UI has painted. Core thread. */
int pav_sync_boot(json_t *profile_doc, const char *profile_id);

/* Join the sync thread, then cancel in-flight requests and drop supervisors.
   Does not join the net threads and does not touch the store. Core thread,
   before the store closes. Does not take the sync op lock before the join. */
void pav_sync_shutdown(void);

/* After the profile change is stored. Runs at once when the sync thread is
   between pages. During a page write the call copies what it needs, queues
   the work, and returns without waiting. */
void pav_sync_note_account(json_t *account);
void pav_sync_note_removed(const char *account_id);
void pav_sync_note_secret(const char *account_id);

/* NULL syncs every enabled account. An unknown or disabled id does nothing.
   Returns 0, or -1 when the request cannot be queued. Does not wait on a
   page the sync thread is already storing. */
int pav_sync_now(const char *account_id);

/* 1 when a poll is armed. *out is an absolute CLOCK_REALTIME deadline. */
int pav_sync_deadline(struct timespec *out);

/* Runs due retries when the sync thread is between pages. During a page
   write the wake is queued and this returns without waiting. No-op when the
   deadline has not passed. */
void pav_sync_on_wake(void);

/* Sync thread. Takes ownership of a completion posted from the net thread.
   The core thread does not call this. */
void pav_sync_on_result(void *result);

/* Net thread, or any thread that is not holding the sync op lock. Queues a
   completion for the sync thread. 0 takes ownership. -1 leaves it with the
   caller. */
int pav_sync_enqueue(void *result);
void pav_sync_result_free(void *result);

/* Test seams. poll_ms below 1000 is raised to 1000. */
void pav_sync_set_poll_ms(int64_t ms);
int pav_sync_attempt_count(const char *account_id);
/* Push retry while polling. Below 1000 is raised to 1000. */
void pav_sync_set_push_retry_ms(int64_t ms);
int pav_sync_push_live(const char *account_id);
int pav_sync_push_fallback(const char *account_id);

/* N-1. A user body fetch holds the next email page. hold 1 increments.
   hold 0 decrements and, at zero, posts a resume for the sync thread.
   An account with no supervisor is a no-op. Does not take the sync op lock. */
void pav_sync_set_body_hold(const char *account_id, int hold);

/* 1 when the account is idle, nothing is in flight, and no body fetch holds
   the walk. No supervisor is 0. */
int pav_sync_is_idle(const char *account_id);

/* Sync thread. The body wave finished. Publishes idle and ends the activity. */
void pav_sync_bodies_finished(const char *account_id);

#endif
