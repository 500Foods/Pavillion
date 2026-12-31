#ifndef CONTACTSMART_H
#define CONTACTSMART_H

#include "dispatch.h"

#include <sqlite3.h>
#include <stdint.h>

/* 1 keep, 0 drop, -1 error. A parent unions its descendants. */
int pav_contactsmart_keep(sqlite3 *db, const char *smart_id, const char *ra_id, const char *contact_id,
                          const char *book_ids_json, int64_t created, int64_t updated, int64_t cutoff, int *keep,
                          PavError *err);

/* Stored search query, or NULL. Caller frees. */
int pav_contactsmart_query(sqlite3 *db, const char *smart_id, char **query_out, PavError *err);

int pav_cmd_contactsmart_list(json_t *args, json_t **data, PavError *err);
int pav_cmd_contactsmart_get(json_t *args, json_t **data, PavError *err);
int pav_cmd_contactsmart_create(json_t *args, json_t **data, PavError *err);
int pav_cmd_contactsmart_rename(json_t *args, json_t **data, PavError *err);
int pav_cmd_contactsmart_delete(json_t *args, json_t **data, PavError *err);
int pav_cmd_contactsmart_set(json_t *args, json_t **data, PavError *err);

#endif
