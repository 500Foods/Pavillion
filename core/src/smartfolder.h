#ifndef SMARTFOLDER_H
#define SMARTFOLDER_H

#include "dispatch.h"

#include <sqlite3.h>

/* JSON array of [ra_id, mailbox_id] for this folder and its descendants.
   *json_out is malloc'd. 0 ok, -1 with err set. */
int pav_smart_member_json(sqlite3 *db, const char *folder_id, char **json_out, PavError *err);

/* JSON array of email ids from this folder and descendant search queries.
   *json_out is malloc'd. 0 ok, -1 with err set. */
int pav_smart_hit_json(sqlite3 *db, const char *folder_id, char **json_out, PavError *err);

int pav_cmd_smartfolder_list(json_t *args, json_t **data, PavError *err);
int pav_cmd_smartfolder_get(json_t *args, json_t **data, PavError *err);
int pav_cmd_smartfolder_create(json_t *args, json_t **data, PavError *err);
int pav_cmd_smartfolder_rename(json_t *args, json_t **data, PavError *err);
int pav_cmd_smartfolder_delete(json_t *args, json_t **data, PavError *err);
int pav_cmd_smartfolder_set(json_t *args, json_t **data, PavError *err);

#endif
