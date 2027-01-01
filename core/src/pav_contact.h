#ifndef PAV_CONTACT_H
#define PAV_CONTACT_H

#include <jansson.h>
#include <sqlite3.h>

#include <stdint.h>

/* Store one JSContact card. Missing unknown keys stay from the stored card.
   allow_remote and keywords stay. 0, 1 when the row is missing on update, -1. */
int pav_contact_write_row(sqlite3 *db, const char *ra_id, const char *id, json_t *card, int create, int64_t now_ms);

/* Snapshot then delete. 0, 1 when missing, -1. */
int pav_contact_delete_row(sqlite3 *db, const char *ra_id, const char *id, char **card_json, int *allow_remote,
                           char **keywords, int64_t *created, int64_t *updated);

/* Restore a deleted row, including allow_remote and keywords. */
int pav_contact_restore_row(sqlite3 *db, const char *ra_id, const char *id, const char *card_json, int allow_remote,
                            const char *keywords, int64_t created, int64_t updated);

int pav_contact_remap_id(sqlite3 *db, const char *ra_id, const char *from_id, const char *to_id);

int pav_contact_load_card(sqlite3 *db, const char *ra_id, const char *id, char **card_json);

int pav_contact_set_allow(sqlite3 *db, const char *ra_id, const char *id, int allow);

#endif
