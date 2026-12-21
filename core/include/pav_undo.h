#ifndef PAV_UNDO_H
#define PAV_UNDO_H

#include "dispatch.h"

#include <jansson.h>

/* Payload files for the tab-bar history. The core stores bytes by id.
   It does not read preferences.ui.undo and it does not interpret the bytes. */
int pav_cmd_undo_put(json_t *args, json_t **data, PavError *err);
int pav_cmd_undo_get(json_t *args, json_t **data, PavError *err);
int pav_cmd_undo_drop(json_t *args, json_t **data, PavError *err);

#endif
