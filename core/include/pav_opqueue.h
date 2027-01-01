#ifndef PAV_OPQUEUE_H
#define PAV_OPQUEUE_H

#include "dispatch.h"

#include <jansson.h>
#include <sqlite3.h>
#include <stdint.h>
#include <time.h>

/* Sync-thread completion. First field is this kind so pav_sync_on_result
   can hand the object to the queue. */
#define PAV_OP_RESULT_KIND 6

typedef int (*PavOpApply)(sqlite3 *db, const char *ra_id, json_t *payload, json_t **undo_out);
typedef int (*PavOpBuild)(const char *jmap_account_id, const char *if_in_state, json_t *payload,
                          json_t **method_calls);
typedef int (*PavOpResult)(sqlite3 *db, const char *ra_id, json_t *payload, const json_t *response,
                           int *meaningful);

int pav_op_register(const char *kind, PavOpApply apply_local, PavOpBuild build_request,
                    PavOpResult on_result);

/* Registers the mail kinds and loads pending rows. Core thread, after the
   store writer is running. */
int pav_opqueue_boot(void);
void pav_opqueue_shutdown(void);

/* One write job: apply_local, then the op_queue row. hold 1 sets held and
   not_before = now + hold. *op_id is the row id. 0, or -1. */
int pav_op_enqueue(const char *ra_id, const char *kind, json_t *payload, int hold, int64_t *op_id);

/* Flush due ops. Safe from the core thread. */
void pav_opqueue_kick(void);

/* The account left syncing. A stateMismatch wait for that account ends,
   and the queue flushes. Sync thread. */
void pav_opqueue_sync_settled(const char *account_id);

/* 1 when a held or retrying op has a deadline. *out is CLOCK_REALTIME. */
int pav_opqueue_deadline(struct timespec *out);
void pav_opqueue_on_wake(void);

/* Sync thread. Takes ownership of a PAV_OP_RESULT_KIND object. */
void pav_opqueue_on_result(void *result);
void pav_opqueue_result_free(void *result);

/* Test seam. ms below 1 restores 5000. */
void pav_opqueue_set_hold_ms(int ms);

int pav_cmd_message_set_flags(json_t *args, json_t **data, PavError *err);
int pav_cmd_message_move(json_t *args, json_t **data, PavError *err);
int pav_cmd_message_archive(json_t *args, json_t **data, PavError *err);
int pav_cmd_message_delete(json_t *args, json_t **data, PavError *err);
int pav_cmd_addressbook_create(json_t *args, json_t **data, PavError *err);
int pav_cmd_addressbook_rename(json_t *args, json_t **data, PavError *err);
int pav_cmd_addressbook_delete(json_t *args, json_t **data, PavError *err);
int pav_cmd_contact_save(json_t *args, json_t **data, PavError *err);
int pav_cmd_contact_delete(json_t *args, json_t **data, PavError *err);
int pav_cmd_contact_move(json_t *args, json_t **data, PavError *err);
int pav_cmd_mailbox_create(json_t *args, json_t **data, PavError *err);
int pav_cmd_mailbox_rename(json_t *args, json_t **data, PavError *err);
int pav_cmd_mailbox_delete(json_t *args, json_t **data, PavError *err);
int pav_cmd_mailbox_move(json_t *args, json_t **data, PavError *err);
int pav_cmd_mailbox_subscribe(json_t *args, json_t **data, PavError *err);
int pav_cmd_undo_run(json_t *args, json_t **data, PavError *err);

#endif
