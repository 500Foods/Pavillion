#ifndef PAV_MIME_H
#define PAV_MIME_H

#include <stddef.h>
#include <stdint.h>

/* Email/get asks the server to keep a body value under this. A body store
   downloads the raw message. The stored text and HTML files are the full
   decoded parts. Every leaf is written to a temp file so the store can hash
   that part into the shared blob store without holding the part in memory. */
#define PAV_MIME_BODY_MAX (2u * 1024u * 1024u)

typedef struct PavMimePart {
    char *part_id;
    char *name;
    char *mime;
    int64_t size;
    char *cid;
    char *disposition;
    char *path;
    size_t bytes_n;
} PavMimePart;

typedef struct PavMimeDoc {
    char *text;
    char *html;
    char *list_id;
    char *auth_summary;
    char *headers;
    PavMimePart *parts;
    int part_n;
    int truncated;
} PavMimeDoc;

/* 0 on a parsed message, including a malformed one that yields no parts.
   -1 on a NULL buffer or out of memory. Undecodable body bytes become U+FFFD. */
int pav_mime_parse(const void *bytes, size_t len, PavMimeDoc *out);
/* Same walk, reading the file so a large attachment is not copied first. */
int pav_mime_parse_path(const char *path, PavMimeDoc *out);
void pav_mime_free(PavMimeDoc *doc);

#endif
