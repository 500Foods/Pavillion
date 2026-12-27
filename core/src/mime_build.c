/* O-4. Build draft MIME to a file. Attachments stream from the shared store. */

#define _POSIX_C_SOURCE 200809L

#include "pav_mime_build.h"

#include "pav_blob.h"
#include "pav_platform.h"

#include <gmime/gmime.h>

#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const char k_quote_light[] =
    "<style data-pav-quote-light=\"1\">:root{color-scheme:light}"
    "html,body{color:#000;background:#fff}</style>";

static pthread_once_t g_once = PTHREAD_ONCE_INIT;

static void mime_init(void) {
    g_mime_init();
}

static char *dup_text(const char *text) {
    size_t n;
    char *out;

    if (text == NULL) {
        text = "";
    }
    n = strlen(text);
    out = malloc(n + 1);
    if (out == NULL) {
        return NULL;
    }
    memcpy(out, text, n + 1);
    return out;
}

static const char *json_str(json_t *obj, const char *key) {
    const char *value = json_is_object(obj) ? json_string_value(json_object_get(obj, key)) : NULL;

    return value != NULL ? value : "";
}

static int replace_span(char **buf, size_t start, size_t end, const char *repl) {
    size_t buf_n = strlen(*buf);
    size_t repl_n = strlen(repl);
    size_t tail = buf_n - end;
    char *next = malloc(start + repl_n + tail + 1);

    if (next == NULL) {
        return -1;
    }
    memcpy(next, *buf, start);
    memcpy(next + start, repl, repl_n);
    memcpy(next + start + repl_n, *buf + end, tail + 1);
    free(*buf);
    *buf = next;
    return 0;
}

int pav_draft_join_quote(const char *body, const char *quote, char **out) {
    size_t bn;
    size_t qn;
    char *buf;

    if (out == NULL) {
        return -1;
    }
    *out = NULL;
    if (body == NULL) {
        body = "";
    }
    if (quote == NULL) {
        quote = "";
    }
    bn = strlen(body);
    qn = strlen(quote);
    buf = malloc(bn + qn + 1);
    if (buf == NULL) {
        return -1;
    }
    memcpy(buf, body, bn);
    memcpy(buf + bn, quote, qn + 1);
    *out = buf;
    return 0;
}

static const char *html_body_content_at(const char *html) {
    const char *p;

    if (html == NULL) {
        return NULL;
    }
    for (p = html; *p != '\0'; p++) {
        unsigned char next;

        if (p[0] != '<' || (p[1] != 'b' && p[1] != 'B') || (p[2] != 'o' && p[2] != 'O') ||
            (p[3] != 'd' && p[3] != 'D') || (p[4] != 'y' && p[4] != 'Y')) {
            continue;
        }
        next = (unsigned char)p[5];
        if (next != '>' && next != '/' && next != ' ' && next != '\t' && next != '\n' && next != '\r') {
            continue;
        }
        p = strchr(p, '>');
        return p != NULL ? p + 1 : NULL;
    }
    return NULL;
}

static int tag_name_eq(const char *p, const char *name) {
    size_t i;

    if (p == NULL || name == NULL) {
        return 0;
    }
    for (i = 0; name[i] != '\0'; i++) {
        unsigned char c = (unsigned char)p[i];
        unsigned char n = (unsigned char)name[i];

        if (c >= 'A' && c <= 'Z') {
            c = (unsigned char)(c - 'A' + 'a');
        }
        if (c != n) {
            return 0;
        }
    }
    {
        unsigned char next = (unsigned char)p[i];

        return next == '>' || next == '/' || next == ' ' || next == '\t' || next == '\n' || next == '\r';
    }
}

static const char *after_open_tag(const char *html, const char *name) {
    const char *p;

    if (html == NULL || name == NULL) {
        return NULL;
    }
    for (p = html; *p != '\0'; p++) {
        const char *gt;

        if (p[0] != '<' || !tag_name_eq(p + 1, name)) {
            continue;
        }
        gt = strchr(p, '>');
        return gt != NULL ? gt + 1 : NULL;
    }
    return NULL;
}

int pav_quote_light(const char *html, char **out) {
    const char *src = html != NULL ? html : "";
    const char *head_at;
    const char *html_at;
    size_t src_n;
    size_t style_n;
    size_t n;
    char *buf;

    if (out == NULL) {
        return -1;
    }
    *out = NULL;
    src_n = strlen(src);
    if (strstr(src, "data-pav-quote-light") != NULL) {
        buf = malloc(src_n + 1);
        if (buf == NULL) {
            return -1;
        }
        memcpy(buf, src, src_n + 1);
        *out = buf;
        return 0;
    }
    style_n = strlen(k_quote_light);
    head_at = after_open_tag(src, "head");
    html_at = after_open_tag(src, "html");
    if (head_at != NULL) {
        size_t at = (size_t)(head_at - src);

        n = src_n + style_n;
        buf = malloc(n + 1);
        if (buf == NULL) {
            return -1;
        }
        memcpy(buf, src, at);
        memcpy(buf + at, k_quote_light, style_n);
        memcpy(buf + at + style_n, src + at, src_n - at + 1);
        *out = buf;
        return 0;
    }
    if (html_at != NULL) {
        static const char open_head[] = "<head>";
        static const char close_head[] = "</head>";
        size_t at = (size_t)(html_at - src);

        n = src_n + strlen(open_head) + style_n + strlen(close_head);
        buf = malloc(n + 1);
        if (buf == NULL) {
            return -1;
        }
        memcpy(buf, src, at);
        memcpy(buf + at, open_head, strlen(open_head));
        memcpy(buf + at + strlen(open_head), k_quote_light, style_n);
        memcpy(buf + at + strlen(open_head) + style_n, close_head, strlen(close_head));
        memcpy(buf + at + strlen(open_head) + style_n + strlen(close_head), src + at, src_n - at + 1);
        *out = buf;
        return 0;
    }
    {
        static const char open_doc[] = "<!DOCTYPE html><html><head>";
        static const char mid_doc[] = "</head><body>";
        static const char close_doc[] = "</body></html>";

        n = strlen(open_doc) + style_n + strlen(mid_doc) + src_n + strlen(close_doc);
        buf = malloc(n + 1);
        if (buf == NULL) {
            return -1;
        }
        memcpy(buf, open_doc, strlen(open_doc));
        memcpy(buf + strlen(open_doc), k_quote_light, style_n);
        memcpy(buf + strlen(open_doc) + style_n, mid_doc, strlen(mid_doc));
        memcpy(buf + strlen(open_doc) + style_n + strlen(mid_doc), src, src_n);
        memcpy(buf + strlen(open_doc) + style_n + strlen(mid_doc) + src_n, close_doc, strlen(close_doc) + 1);
        *out = buf;
        return 0;
    }
}

int pav_draft_join_html(const char *body, const char *quote, char **out) {
    const char *at;
    size_t bn;
    size_t qn;
    size_t head_n;
    char *buf;
    char *lit = NULL;
    int rc;

    if (out == NULL) {
        return -1;
    }
    *out = NULL;
    if (body == NULL) {
        body = "";
    }
    if (quote == NULL) {
        quote = "";
    }
    if (quote[0] != '\0') {
        if (pav_quote_light(quote, &lit) != 0) {
            return -1;
        }
        quote = lit;
    }
    at = html_body_content_at(quote);
    if (at == NULL) {
        rc = pav_draft_join_quote(body, quote, out);
        free(lit);
        return rc;
    }
    bn = strlen(body);
    qn = strlen(quote);
    head_n = (size_t)(at - quote);
    buf = malloc(bn + qn + 1);
    if (buf == NULL) {
        free(lit);
        return -1;
    }
    memcpy(buf, quote, head_n);
    memcpy(buf + head_n, body, bn);
    memcpy(buf + head_n + bn, at, qn - head_n + 1);
    *out = buf;
    free(lit);
    return 0;
}

int pav_mime_map_blobs(const char *html, json_t *attachments, char **out) {
    char *buf;
    size_t i;
    size_t count;

    *out = NULL;
    buf = dup_text(html);
    if (buf == NULL) {
        return -1;
    }
    if (!json_is_array(attachments)) {
        *out = buf;
        return 0;
    }
    count = json_array_size(attachments);
    for (i = 0; i < count; i++) {
        json_t *row = json_array_get(attachments, i);
        const char *hash = json_str(row, "hash");
        const char *cid = json_str(row, "cid");
        char repl[192];
        char *hit;

        if (hash[0] == '\0' || cid[0] == '\0') {
            continue;
        }
        snprintf(repl, sizeof(repl), "cid:%s", cid);
        hit = buf;
        while ((hit = strstr(hit, hash)) != NULL) {
            char *start = hit;
            size_t start_n;
            size_t end_n;

            while (start > buf && start[-1] != '"' && start[-1] != '\'' && start[-1] != ' ' && start[-1] != '(' &&
                   start[-1] != '=') {
                start--;
            }
            if (strstr(start, "pav-blob:") != start && strstr(start, "pav-blob:") == NULL) {
                /* Keep walking only when this hash sits in a pav-blob URL. */
                if (strncmp(start, "pav-blob:", 9) != 0) {
                    hit += strlen(hash);
                    continue;
                }
            }
            if (strncmp(start, "pav-blob:", 9) != 0) {
                hit += strlen(hash);
                continue;
            }
            start_n = (size_t)(start - buf);
            end_n = (size_t)(hit - buf) + strlen(hash);
            if (replace_span(&buf, start_n, end_n, repl) != 0) {
                free(buf);
                return -1;
            }
            hit = buf + start_n + strlen(repl);
        }
    }
    *out = buf;
    return 0;
}

static GMimeObject *text_part(const char *text, const char *subtype) {
    GMimePart *part;
    GMimeStream *stream;
    GMimeDataWrapper *wrap;
    const char *body = text != NULL ? text : "";

    part = g_mime_part_new_with_type("text", subtype);
    if (part == NULL) {
        return NULL;
    }
    stream = g_mime_stream_mem_new_with_buffer(body, strlen(body));
    wrap = g_mime_data_wrapper_new_with_stream(stream, GMIME_CONTENT_ENCODING_DEFAULT);
    g_object_unref(stream);
    g_mime_part_set_content(part, wrap);
    g_object_unref(wrap);
    g_mime_part_set_content_encoding(part, GMIME_CONTENT_ENCODING_QUOTEDPRINTABLE);
    return GMIME_OBJECT(part);
}

static GMimeObject *file_part(const char *path, const char *mime, const char *name, const char *cid, int inline_part) {
    GMimeStream *stream;
    GMimePart *part;
    GMimeContentType *type;
    const char *media = "application";
    const char *sub = "octet-stream";
    char cid_buf[256];

    stream = g_mime_stream_fs_open(path, O_RDONLY, 0, NULL);
    if (stream == NULL) {
        return NULL;
    }
    if (mime != NULL && mime[0] != '\0') {
        type = g_mime_content_type_parse(NULL, mime);
        if (type != NULL) {
            media = g_mime_content_type_get_media_type(type);
            sub = g_mime_content_type_get_media_subtype(type);
        }
    } else {
        type = NULL;
    }
    part = g_mime_part_new_with_type(media, sub);
    if (type != NULL) {
        g_object_unref(type);
    }
    if (part == NULL) {
        g_object_unref(stream);
        return NULL;
    }
    g_mime_part_set_content(part, g_mime_data_wrapper_new_with_stream(stream, GMIME_CONTENT_ENCODING_DEFAULT));
    g_object_unref(stream);
    if (name != NULL && name[0] != '\0') {
        g_mime_part_set_filename(part, name);
    }
    g_mime_object_set_disposition(GMIME_OBJECT(part), inline_part ? "inline" : "attachment");
    if (cid != NULL && cid[0] != '\0') {
        if (cid[0] == '<') {
            g_mime_object_set_header(GMIME_OBJECT(part), "Content-ID", cid, NULL);
        } else {
            snprintf(cid_buf, sizeof(cid_buf), "<%s>", cid);
            g_mime_object_set_header(GMIME_OBJECT(part), "Content-ID", cid_buf, NULL);
        }
    }
    return GMIME_OBJECT(part);
}

int pav_mime_build_draft(json_t *draft, const char *from_name, const char *from_email, const char *path) {
    GMimeMessage *msg = NULL;
    GMimeMultipart *mixed = NULL;
    GMimeMultipart *related = NULL;
    GMimeMultipart *alt = NULL;
    GMimeObject *plain = NULL;
    GMimeObject *html = NULL;
    GMimeStream *stream = NULL;
    json_t *attachments;
    json_t *to;
    const char *text;
    const char *html_raw;
    char *joined_text = NULL;
    char *joined_html = NULL;
    char *mapped = NULL;
    size_t i;
    int has_inline = 0;
    int has_attach = 0;
    int rc = -1;

    pthread_once(&g_once, mime_init);
    if (draft == NULL || path == NULL || path[0] == '\0') {
        return -1;
    }
    attachments = json_object_get(draft, "attachments");
    if (json_is_array(attachments)) {
        for (i = 0; i < json_array_size(attachments); i++) {
            json_t *row = json_array_get(attachments, i);

            if (json_is_true(json_object_get(row, "inline"))) {
                has_inline = 1;
            } else {
                has_attach = 1;
            }
        }
    }
    if (pav_draft_join_quote(json_str(draft, "text"), json_str(draft, "quoteText"), &joined_text) != 0 ||
        pav_draft_join_html(json_str(draft, "html"), json_str(draft, "quoteHtml"), &joined_html) != 0) {
        free(joined_text);
        free(joined_html);
        return -1;
    }
    text = joined_text;
    html_raw = joined_html;
    if (pav_mime_map_blobs(html_raw, attachments, &mapped) != 0) {
        free(joined_text);
        free(joined_html);
        return -1;
    }
    msg = g_mime_message_new(TRUE);
    mixed = g_mime_multipart_new_with_subtype("mixed");
    related = g_mime_multipart_new_with_subtype("related");
    alt = g_mime_multipart_new_with_subtype("alternative");
    plain = text_part(text, "plain");
    html = text_part(mapped, "html");
    if (msg == NULL || mixed == NULL || related == NULL || alt == NULL || plain == NULL || html == NULL) {
        goto done;
    }
    g_mime_multipart_add(alt, plain);
    g_mime_multipart_add(alt, html);
    if (has_inline) {
        g_mime_multipart_add(related, GMIME_OBJECT(alt));
        for (i = 0; json_is_array(attachments) && i < json_array_size(attachments); i++) {
            json_t *row = json_array_get(attachments, i);
            char blob[4096];
            GMimeObject *part;

            if (!json_is_true(json_object_get(row, "inline"))) {
                continue;
            }
            if (pav_blob_shared_path(json_str(row, "hash"), blob, sizeof(blob)) != 0) {
                goto done;
            }
            part = file_part(blob, json_str(row, "mime"), json_str(row, "name"), json_str(row, "cid"), 1);
            if (part == NULL) {
                goto done;
            }
            g_mime_multipart_add(related, part);
            g_object_unref(part);
        }
    }
    if (has_attach) {
        if (has_inline) {
            g_mime_multipart_add(mixed, GMIME_OBJECT(related));
        } else {
            g_mime_multipart_add(mixed, GMIME_OBJECT(alt));
        }
        for (i = 0; json_is_array(attachments) && i < json_array_size(attachments); i++) {
            json_t *row = json_array_get(attachments, i);
            char blob[4096];
            GMimeObject *part;

            if (json_is_true(json_object_get(row, "inline"))) {
                continue;
            }
            if (pav_blob_shared_path(json_str(row, "hash"), blob, sizeof(blob)) != 0) {
                goto done;
            }
            part = file_part(blob, json_str(row, "mime"), json_str(row, "name"), NULL, 0);
            if (part == NULL) {
                goto done;
            }
            g_mime_multipart_add(mixed, part);
            g_object_unref(part);
        }
        g_mime_message_set_mime_part(msg, GMIME_OBJECT(mixed));
    } else if (has_inline) {
        g_mime_message_set_mime_part(msg, GMIME_OBJECT(related));
    } else if (mapped[0] != '\0') {
        g_mime_message_set_mime_part(msg, GMIME_OBJECT(alt));
    } else {
        g_mime_message_set_mime_part(msg, plain);
    }
    if (from_email != NULL && from_email[0] != '\0') {
        g_mime_message_add_mailbox(msg, GMIME_ADDRESS_TYPE_FROM, from_name != NULL ? from_name : "", from_email);
    }
    to = json_object_get(draft, "to");
    if (json_is_array(to)) {
        for (i = 0; i < json_array_size(to); i++) {
            json_t *one = json_array_get(to, i);

            g_mime_message_add_mailbox(msg, GMIME_ADDRESS_TYPE_TO, json_str(one, "name"), json_str(one, "email"));
        }
    }
    g_mime_message_set_subject(msg, json_str(draft, "subject"), NULL);
    stream = g_mime_stream_fs_open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600, NULL);
    if (stream == NULL) {
        goto done;
    }
    if (g_mime_object_write_to_stream(GMIME_OBJECT(msg), NULL, stream) < 0) {
        goto done;
    }
    g_mime_stream_flush(stream);
    (void)pav_file_private(path);
    rc = 0;
done:
    free(joined_text);
    free(joined_html);
    free(mapped);
    if (stream != NULL) {
        g_object_unref(stream);
    }
    if (plain != NULL) {
        g_object_unref(plain);
    }
    if (html != NULL) {
        g_object_unref(html);
    }
    if (alt != NULL) {
        g_object_unref(alt);
    }
    if (related != NULL) {
        g_object_unref(related);
    }
    if (mixed != NULL) {
        g_object_unref(mixed);
    }
    if (msg != NULL) {
        g_object_unref(msg);
    }
    return rc;
}
