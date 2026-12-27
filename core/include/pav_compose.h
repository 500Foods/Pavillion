#ifndef PAV_COMPOSE_H
#define PAV_COMPOSE_H

#include "dispatch.h"
#include "pav_body.h"

#include <jansson.h>
#include <sqlite3.h>

/* Fetch remote pictures named in the stored source HTML. Runs off the
   writer. A fetch miss leaves *n at 0. 0, or -1. */
int pav_compose_prefetch_remotes(const char *source, PavFetchedRemote **out, size_t *n);

/* Fill a reply, reply-all, or forward draft from the stored source.
   draft already has mode, sourceId, identityId, and format. remotes are
   the pictures prefetch already fetched. 0, 1 missing source, or -1. */
int pav_compose_fill(sqlite3 *db, json_t *draft, const PavFetchedRemote *remotes, size_t nremotes);

/* Match To, then Cc, then Bcc. Prefer an identity on prefer_ra. 0 found,
   1 none, or -1. */
int pav_compose_match_identity(sqlite3 *db, json_t *to, json_t *cc, json_t *bcc, const char *prefer_ra,
                               char *account_id, size_t account_n, char *ra_id, size_t ra_n, char *id,
                               size_t id_n);

int pav_cmd_contact_autocomplete(json_t *args, json_t **data, PavError *err);

/* Writer thread. Upsert To, Cc, and Bcc of a Sent message. */
int pav_recent_from_sent(sqlite3 *db, const char *ra_id, const char *to_json, const char *cc_json,
                         const char *bcc_json, int64_t used_ms);

#endif
