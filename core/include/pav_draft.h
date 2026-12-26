#ifndef PAV_DRAFT_H
#define PAV_DRAFT_H

#include "dispatch.h"

#include <jansson.h>
#include <sqlite3.h>

int pav_draft_boot(void);

int pav_cmd_draft_new(json_t *args, json_t **data, PavError *err);
int pav_cmd_draft_get(json_t *args, json_t **data, PavError *err);
int pav_cmd_draft_save(json_t *args, json_t **data, PavError *err);
int pav_cmd_draft_discard(json_t *args, json_t **data, PavError *err);
int pav_cmd_html_sanitize(json_t *args, json_t **data, PavError *err);

/* Pending undo of draft.destroy. 0, or -1. */
int pav_draft_undo_destroy(sqlite3 *db, const char *ra_id, json_t *undo);

#endif
