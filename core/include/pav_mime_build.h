#ifndef PAV_MIME_BUILD_H
#define PAV_MIME_BUILD_H

#include <jansson.h>
#include <stddef.h>

/* Build one draft as MIME on disk. Inline parts are multipart/related.
   0, or -1. */
int pav_mime_build_draft(json_t *draft, const char *from_name, const char *from_email, const char *path);

/* Rewrite compose pav-blob img/video src values to cid: using attachments.
   Caller frees *out. 0, or -1. */
int pav_mime_map_blobs(const char *html, json_t *attachments, char **out);

/* Join the editable body and the quoted letter. Caller frees *out. 0, or -1. */
int pav_draft_join_quote(const char *body, const char *quote, char **out);

/* Join editable HTML with a quoted letter. A full quote document keeps its
   head, and the editable HTML is inserted at the start of that body.
   Caller frees *out. 0, or -1. */
int pav_draft_join_html(const char *body, const char *quote, char **out);

/* Write the light message defaults at the start of a pictured quote.
   A letter that set its own colors keeps them. Caller frees *out.
   0, or -1. */
int pav_quote_light(const char *html, char **out);

#endif
