#ifndef ACCOUNT_H
#define ACCOUNT_H

#include "dispatch.h"

#include <stddef.h>

int pav_account_list(json_t *args, json_t **data, PavError *err);
int pav_account_add(json_t *args, json_t **data, PavError *err);
int pav_account_update(json_t *args, json_t **data, PavError *err);
int pav_account_remove(json_t *args, json_t **data, PavError *err);
int pav_account_set_secret(json_t *args, json_t **data, PavError *err);
int pav_account_test(json_t *args, json_t **data, PavError *err);
/* K-Q6: give each account without "email" its default (the username when it
   is an address, else ""). Returns how many changed. */
int pav_account_migrate_email(json_t *doc);
/* Insert an idle account_state row for each account still in the profile.
   An existing row is left alone. 0, or -1 if a write fails. */
int pav_account_ensure_states(json_t *doc);
/* The saved secret of account id (free with pav_secret_free). 0, or -1 with err. */
int pav_account_saved_secret(const char *id, char **out, PavError *err);
/* K-Q10: known capability words of raw, or NULL when raw is not an array. */
json_t *pav_account_caps_clean(json_t *raw);
/* Core thread only. Stores a verified Test result; takes ownership of caps. */
int pav_account_store_capabilities(const char *id, json_t *caps, const char *checked);
/* host[:port] of a URL for log lines, without userinfo; "" when none. */
void pav_account_test_host(const char *url, char *out, size_t len);
/* The account's saved apiUrl when it is https. 0 and a copy, or -1. */
int pav_account_saved_api_url(const char *account_id, char *out, size_t out_len);
/* caFile when caOn is not false and the path is non-empty. Else NULL.
   The pointer is into acct. */
const char *pav_account_ca_path(json_t *acct);
/* account.discover (K-Q5). */
int pav_account_discover(json_t *args, json_t **data, PavError *err);
/* Test seam: the well-known fallback uses this port (0: 443). */
void pav_account_discover_set_port(int port);
/* K-Q16: JMAP session URL from an autoconfig or autodiscover document.
   0 and a copy into out, or -1. */
int pav_account_autoconfig_jmap_url(const char *xml, size_t len, char *out, size_t out_len);
int pav_account_autodiscover_jmap_url(const char *xml, size_t len, char *out, size_t out_len);

/* One IMAP or SMTP server from discovery. host is empty when unset. */
typedef struct PavMailEndpoint {
    char host[256];
    int port;
    char security[16]; /* "ssl" or "starttls" */
} PavMailEndpoint;

/* K-Q17: JMAP session URL plus IMAP and SMTP from the same document.
   0 when at least one was found, or -1. A NULL out is skipped.
   Endpoints are zeroed. The first usable server of each kind wins. */
int pav_account_autoconfig_mail(const char *xml, size_t len, char *jmap_out, size_t jmap_len,
                                PavMailEndpoint *imap, PavMailEndpoint *smtp);
int pav_account_autodiscover_mail(const char *xml, size_t len, char *jmap_out, size_t jmap_len,
                                  PavMailEndpoint *imap, PavMailEndpoint *smtp);
/* Test seam: how long account.test and account.discover wait per request (ms;
   0 or less restores 30000). */
void pav_account_set_wait_ms(int ms);

#endif
