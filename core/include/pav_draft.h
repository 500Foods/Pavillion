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
int pav_cmd_draft_attach(json_t *args, json_t **data, PavError *err);
int pav_cmd_draft_detach(json_t *args, json_t **data, PavError *err);
int pav_cmd_draft_mime(json_t *args, json_t **data, PavError *err);
int pav_cmd_html_sanitize(json_t *args, json_t **data, PavError *err);

/* Append one already-stored leaf to the draft. cid is required when inline
   is true. 0, or -1. */
int pav_draft_add_part(json_t *draft, const char *hash, const char *name, const char *mime, int64_t size,
                       int inline_part, const char *cid);

/* Pending undo of draft.destroy. 0, or -1. */
int pav_draft_undo_destroy(sqlite3 *db, const char *ra_id, json_t *undo);

#endif
