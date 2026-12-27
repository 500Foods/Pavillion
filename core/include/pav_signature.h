#ifndef PAV_SIGNATURE_H
#define PAV_SIGNATURE_H

#include "dispatch.h"

#include <jansson.h>
#include <sqlite3.h>

int pav_cmd_signature_list(json_t *args, json_t **data, PavError *err);
int pav_cmd_signature_set(json_t *args, json_t **data, PavError *err);
int pav_cmd_signature_delete(json_t *args, json_t **data, PavError *err);

/* Insert the identity default into a new draft. 0, or -1. */
int pav_signature_insert(sqlite3 *db, json_t *draft, const char *ra_id);

/* After Identity sync, import server signatures that have no local default. */
int pav_signature_import_identity(sqlite3 *db, const char *ra_id, const char *id, const char *html,
                                  const char *text);

#endif
