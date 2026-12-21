#ifndef PAV_BODY_H
#define PAV_BODY_H

#include <stddef.h>
#include <stdint.h>

/* N-1. message.get is declared in dispatch.h. These are the test seams. */

/* Email/get JSON for one id. Caller frees. NULL on failure. */
char *pav_body_email_get_request(const char *jmap_account, const char *email_id);

/* Parse one Email/get list object (the email, not the method response).
   0 stored complete, 1 headers only because a used body value is missing or
   truncated (body_state unchanged; the fetch path downloads), -1 on failure. */
int pav_body_apply_jmap(int64_t email_rowid, const char *ra, const char *email_json);

/* What the fetch does after Email/get. 0 means the body is stored and the
   raw download must not start. 1 means download. -1 means stop. status 0 and
   any other non-200 stop. A 200 that failed to store stops. A 200 with
   headers only, or with no email object, downloads. missing stops.
   have_email is 1 only when an email object was applied. */
int pav_body_after_email_get(int status, int have_email, int missing, int applied);

/* Core thread. A prefetch continuation posted from the net thread.
   Kind 5 asks the core thread to start the next prefetch. The net thread
   must not call pav_net_request while it still holds the server mutex. */
#define PAV_BODY_CORE_KIND 4
#define PAV_BODY_KICK_KIND 5
int pav_body_take_core(void *result);

/* Parse raw MIME and store it the same way. */
int pav_body_store_bytes(int64_t email_rowid, const char *ra, const void *bytes, size_t len);

/* Rows the body wave still needs for one profile account. mode is none,
   recent, or all. recent keeps never-fetched received_at within 30 days of
   now_ms. Fetched rows whose store_version is missing or behind are included
   for every mode, including none. Writes at most limit rowids. 0, or -1. */
int pav_body_select(const char *account_id, const char *mode, int64_t now_ms, int limit,
                    int64_t *out, int *out_n);

/* After headers are stored, while the account is still syncing. Counts the
   bodies still needed, sets that activity's progress to the count, and
   starts the downloads. 0 when a wave is running (the caller stays syncing).
   1 when there is nothing to fetch. -1 on failure. */
int pav_body_begin_wave(const char *account_id, const char *api_url, int64_t activity_id);

/* activity.cancel for a body.fetch. Other ids are ignored. */
void pav_body_cancel(int64_t activity_id);

/* Cancel the interactive message.get that is still in flight, if any.
   Prefetch is left running. Safe from the core thread. */
void pav_body_cancel_all(void);

/* The sanitized file for one email, with pane stamped into pav-link hrefs
   and wrapped as a document. *out is malloc'd. 0 served, 1 nothing to
   serve, -1 on failure. *out is NULL unless the return is 0. A remote
   viewing slot for this row, when one is installed, is served instead of
   the blocked file. script_nonce is NULL, or 32 lowercase hex. With a nonce
   the wrapper CSP names that nonce and one script is written at the start
   of the body. A bad nonce is nothing to serve. */
int pav_html_serve(int64_t email_rowid, const char *pane, const char *script_nonce, int print, char **out,
                  size_t *out_n);

/* The held print document. 0 served, 1 nothing held, -1 on failure. */
int pav_print_serve(char **out, size_t *out_n);
void pav_print_clear(void);

/* Serve one Content-ID leaf for this email. The cid is the decoded path
   segment. 0 found, 1 missing or not this email, -1 on failure. *out is
   malloc'd and owned by the caller. mime is the stored type, or
   application/octet-stream. */
int pav_cid_read(int64_t email_rowid, const char *cid, unsigned char **out, size_t *out_n, char *mime,
                 size_t mime_n);

/* One in-memory HTML document with remote images embedded for this viewing.
   Not the shared blob store and not the cached sanitized file. */

typedef struct PavRemoteImage {
    const char *fetch_url;
    const void *bytes;
    size_t len;
    const char *mime;
} PavRemoteImage;

/* Drop the viewing slot. */
void pav_remote_view_clear(void);

/* Bump the generation and cancel image fetches still in flight. */
void pav_remote_view_cancel(void);

/* Generation a load must still match when it installs. */
int pav_remote_view_generation(void);

/* 0 and *out set when this row has a viewing document. 1 when it does not.
   -1 on failure. The caller frees *out. */
int pav_remote_view_copy(int64_t email_rowid, char **out);

/* Fetch remote images in sanitized HTML that still names them, and install
   the result when at least one image was embedded and gen is still current.
   *embedded is that count. 0, or -1. Does not log the URL or the body. */
int pav_remote_view_load(int64_t email_rowid, const char *html, int gen, int *embedded, const char *ca_file,
                         const char *mail_origin);

/* Install sanitized HTML for this viewing without fetching images. Used when
   trusted viewing has nothing to embed. 0, or -1. */
int pav_remote_view_store(int64_t email_rowid, const char *html, int gen);

/* Replace remote image URLs from images. A URL with no accepted bytes becomes
   the pixel. *out is malloc'd. *embedded counts images that were embedded.
   0, or -1. No network. */
int pav_remote_substitute(const char *html, const PavRemoteImage *images, size_t nimages, char **out, int *embedded);

#endif
