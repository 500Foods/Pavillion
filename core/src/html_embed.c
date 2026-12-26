/* N-7. Pull data:image pictures and top-level inline SVG drawings out of
   the stored HTML so the Attachments tab can list them. */

#define _POSIX_C_SOURCE 200809L

#include "pav_body.h"

#include "pav_blob.h"
#include "pav_db.h"
#include "pav_icon.h"
#include "pav_platform.h"

#include <lexbor/dom/interfaces/document.h>
#include <lexbor/dom/interfaces/element.h>
#include <lexbor/dom/interfaces/node.h>
#include <lexbor/html/interfaces/document.h>
#include <lexbor/core/str.h>
#include <lexbor/html/serialize.h>

#include <sqlite3.h>

#include <ctype.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct HtmlPart {
    char part_id[32];
    char name[64];
    char mime[32];
    char hash[65];
    int64_t size;
} HtmlPart;

typedef struct HtmlSave {
    int64_t rowid;
    HtmlPart *parts;
    int part_n;
} HtmlSave;

typedef struct Walk {
    HtmlPart *parts;
    int part_n;
    int cap;
    int img_n;
    int svg_n;
    int failed;
} Walk;

static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static unsigned g_seq;

static int ascii_eq(const char *a, const char *b) {
    if (a == NULL || b == NULL) {
        return 0;
    }
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return 0;
        }
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static int starts_ci(const char *text, const char *prefix) {
    if (text == NULL || prefix == NULL) {
        return 0;
    }
    while (*prefix != '\0') {
        if (*text == '\0' || tolower((unsigned char)*text) != tolower((unsigned char)*prefix)) {
            return 0;
        }
        text++;
        prefix++;
    }
    return 1;
}

static char *read_file_all(const char *path, size_t *out_n) {
    int64_t size;
    FILE *fp;
    char *buf;
    size_t n = 0;

    *out_n = 0;
    if (path == NULL || path[0] == '\0') {
        return NULL;
    }
    size = pav_file_size(path);
    if (size < 0 || size > 32LL * 1024LL * 1024LL) {
        return NULL;
    }
    fp = fopen(path, "rb");
    if (fp == NULL) {
        return NULL;
    }
    buf = malloc((size_t)size + 1);
    if (buf == NULL) {
        fclose(fp);
        return NULL;
    }
    while (n < (size_t)size) {
        size_t got = fread(buf + n, 1, (size_t)size - n, fp);

        if (got == 0) {
            break;
        }
        n += got;
    }
    fclose(fp);
    if (n != (size_t)size) {
        free(buf);
        return NULL;
    }
    buf[n] = '\0';
    *out_n = n;
    return buf;
}

static int html_path_of(int64_t rowid, char *out, size_t len) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    const char *path;
    int rc = -1;

    out[0] = '\0';
    if (pav_db_read_begin(&read) != 0) {
        return -1;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "html.embed.path",
                       "SELECT html_raw_path FROM body_cache WHERE email_rowid = ?",
                       &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, rowid) != 0) {
        pav_db_read_end(read);
        return -1;
    }
    if (pav_db_step(stmt) == SQLITE_ROW) {
        path = (const char *)sqlite3_column_text(stmt, 0);
        if (path != NULL && path[0] != '\0' && strlen(path) + 1 <= len) {
            memcpy(out, path, strlen(path) + 1);
            rc = 0;
        } else {
            rc = 1;
        }
    } else {
        rc = 1;
    }
    pav_db_read_end(read);
    return rc;
}

static int already_done(int64_t rowid) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    int done = 0;

    if (pav_db_read_begin(&read) != 0) {
        return 0;
    }
    if (pav_db_prepare(pav_db_read_handle(read), "html.embed.done",
                       "SELECT 1 FROM attachment WHERE email_rowid = ? AND part_id = 'html:v2' LIMIT 1",
                       &stmt) == 0 &&
        pav_db_bind_int64(stmt, 1, rowid) == 0 && pav_db_step(stmt) == SQLITE_ROW) {
        done = 1;
    }
    pav_db_read_end(read);
    return done;
}

static int extract_dir(char *out, size_t len) {
    const PavPlatform *platform = pav_platform();
    char root[4096];

    if (pav_blob_root(root, sizeof(root)) == 0) {
        if (pav_path_join(out, len, root, "extract") != 0) {
            return -1;
        }
    } else if (platform != NULL && platform->dir != NULL &&
               platform->dir(PAV_DIR_CACHE, root, sizeof(root)) == 0) {
        if (pav_path_join(out, len, root, "html-extract") != 0) {
            return -1;
        }
    } else {
        return -1;
    }
    if (platform == NULL || platform->mkdir_private == NULL) {
        return -1;
    }
    return platform->mkdir_private(out);
}

static int write_temp(const void *buf, size_t n, char *path, size_t path_n) {
    char dir[4096];
    char name[32];
    unsigned seq;
    FILE *fp;

    if (extract_dir(dir, sizeof(dir)) != 0) {
        return -1;
    }
    pthread_mutex_lock(&g_mu);
    seq = ++g_seq;
    pthread_mutex_unlock(&g_mu);
    if (snprintf(name, sizeof(name), "h%u.part", seq) < 0 ||
        pav_path_join(path, path_n, dir, name) != 0) {
        return -1;
    }
    fp = fopen(path, "wb");
    if (fp == NULL) {
        return -1;
    }
    if (n > 0 && fwrite(buf, 1, n, fp) != n) {
        fclose(fp);
        remove(path);
        return -1;
    }
    if (fclose(fp) != 0) {
        remove(path);
        return -1;
    }
    if (pav_file_private(path) != 0) {
        remove(path);
        return -1;
    }
    return 0;
}

static int b64_val(int c) {
    if (c >= 'A' && c <= 'Z') {
        return c - 'A';
    }
    if (c >= 'a' && c <= 'z') {
        return c - 'a' + 26;
    }
    if (c >= '0' && c <= '9') {
        return c - '0' + 52;
    }
    if (c == '+') {
        return 62;
    }
    if (c == '/') {
        return 63;
    }
    return -1;
}

static int b64_decode(const char *in, unsigned char **out, size_t *out_n) {
    size_t len;
    size_t i = 0;
    size_t o = 0;
    unsigned char *buf;

    *out = NULL;
    *out_n = 0;
    if (in == NULL) {
        return -1;
    }
    len = strlen(in);
    buf = malloc(len + 1);
    if (buf == NULL) {
        return -1;
    }
    while (i < len) {
        int a;
        int b;
        int c;
        int d;

        while (i < len && (in[i] == '\n' || in[i] == '\r' || in[i] == ' ' || in[i] == '\t')) {
            i++;
        }
        if (i >= len) {
            break;
        }
        a = b64_val((unsigned char)in[i++]);
        while (i < len && (in[i] == '\n' || in[i] == '\r' || in[i] == ' ' || in[i] == '\t')) {
            i++;
        }
        b = i < len ? b64_val((unsigned char)in[i++]) : -1;
        while (i < len && (in[i] == '\n' || in[i] == '\r' || in[i] == ' ' || in[i] == '\t')) {
            i++;
        }
        if (i < len && in[i] == '=') {
            c = -2;
            i++;
        } else {
            c = i < len ? b64_val((unsigned char)in[i++]) : -1;
        }
        while (i < len && (in[i] == '\n' || in[i] == '\r' || in[i] == ' ' || in[i] == '\t')) {
            i++;
        }
        if (i < len && in[i] == '=') {
            d = -2;
            i++;
        } else {
            d = i < len ? b64_val((unsigned char)in[i++]) : -1;
        }
        if (a < 0 || b < 0) {
            free(buf);
            return -1;
        }
        buf[o++] = (unsigned char)((a << 2) | (b >> 4));
        if (c >= 0) {
            buf[o++] = (unsigned char)(((b & 15) << 4) | (c >> 2));
        }
        if (d >= 0) {
            buf[o++] = (unsigned char)(((c & 3) << 6) | d);
        }
    }
    *out = buf;
    *out_n = o;
    return 0;
}

static int mime_ext(const char *mime, char *ext, size_t ext_n, char *type, size_t type_n) {
    if (ascii_eq(mime, "image/png")) {
        snprintf(ext, ext_n, "png");
    } else if (ascii_eq(mime, "image/jpeg") || ascii_eq(mime, "image/jpg")) {
        snprintf(ext, ext_n, "jpg");
        mime = "image/jpeg";
    } else if (ascii_eq(mime, "image/gif")) {
        snprintf(ext, ext_n, "gif");
    } else if (ascii_eq(mime, "image/webp")) {
        snprintf(ext, ext_n, "webp");
    } else if (ascii_eq(mime, "image/svg+xml")) {
        snprintf(ext, ext_n, "svg");
    } else {
        return -1;
    }
    snprintf(type, type_n, "%s", mime);
    return 0;
}

static int grow(Walk *walk) {
    HtmlPart *grown;
    int cap = walk->cap == 0 ? 8 : walk->cap * 2;

    grown = realloc(walk->parts, (size_t)cap * sizeof(*grown));
    if (grown == NULL) {
        return -1;
    }
    walk->parts = grown;
    walk->cap = cap;
    return 0;
}

static int store_bytes(Walk *walk, const char *kind, int index, const char *mime,
                       const void *buf, size_t n) {
    HtmlPart *part;
    char path[4096];
    char ext[8];
    char type[32];

    if (mime_ext(mime, ext, sizeof(ext), type, sizeof(type)) != 0) {
        return 0;
    }
    if (walk->part_n >= walk->cap && grow(walk) != 0) {
        return -1;
    }
    if (write_temp(buf, n, path, sizeof(path)) != 0) {
        return -1;
    }
    part = &walk->parts[walk->part_n];
    memset(part, 0, sizeof(*part));
    snprintf(part->part_id, sizeof(part->part_id), "html:%s:%d", kind, index);
    snprintf(part->name, sizeof(part->name), "%s-%d.%s",
             strcmp(kind, "svg") == 0 ? "drawing" : "image", index, ext);
    snprintf(part->mime, sizeof(part->mime), "%s", type);
    part->size = (int64_t)n;
    if (pav_icon_sha256_file(path, part->hash) != 0 || pav_blob_shared_take(part->hash, path) != 0) {
        remove(path);
        return -1;
    }
    walk->part_n++;
    return 0;
}

static const char *find_ci(const char *text, const char *needle) {
    size_t n;

    if (text == NULL || needle == NULL || needle[0] == '\0') {
        return NULL;
    }
    n = strlen(needle);
    for (; *text != '\0'; text++) {
        size_t i;

        for (i = 0; i < n; i++) {
            if (text[i] == '\0' ||
                tolower((unsigned char)text[i]) != tolower((unsigned char)needle[i])) {
                break;
            }
        }
        if (i == n) {
            return text;
        }
    }
    return NULL;
}

static int take_data_url(Walk *walk, const char *url) {
    const char *comma;
    const char *semi;
    char mime[32];
    size_t mime_n;
    unsigned char *bytes = NULL;
    size_t n = 0;
    int rc;

    if (!starts_ci(url, "data:image/")) {
        return 0;
    }
    comma = strchr(url, ',');
    if (comma == NULL) {
        return 0;
    }
    semi = strchr(url + 5, ';');
    if (semi == NULL || semi > comma) {
        mime_n = (size_t)(comma - (url + 5));
    } else {
        mime_n = (size_t)(semi - (url + 5));
    }
    if (mime_n == 0 || mime_n >= sizeof(mime)) {
        return 0;
    }
    memcpy(mime, url + 5, mime_n);
    mime[mime_n] = '\0';
    if (semi != NULL && semi < comma && strstr(semi, "base64") == NULL) {
        return 0;
    }
    if (b64_decode(comma + 1, &bytes, &n) != 0 || n == 0) {
        free(bytes);
        return 0;
    }
    walk->img_n++;
    rc = store_bytes(walk, "img", walk->img_n, mime, bytes, n);
    free(bytes);
    return rc;
}

static int take_css_urls(Walk *walk, const char *css) {
    const char *p = css;

    if (css == NULL) {
        return 0;
    }
    while ((p = find_ci(p, "data:image/")) != NULL) {
        const char *end = p;
        char *copy;
        size_t n;
        int rc;

        while (*end != '\0' && *end != '"' && *end != '\'' && *end != ')') {
            end++;
        }
        n = (size_t)(end - p);
        copy = malloc(n + 1);
        if (copy == NULL) {
            return -1;
        }
        memcpy(copy, p, n);
        copy[n] = '\0';
        rc = take_data_url(walk, copy);
        free(copy);
        if (rc != 0) {
            return rc;
        }
        p = end;
    }
    return 0;
}

static const char *el_name(lxb_dom_element_t *el) {
    size_t n = 0;
    const lxb_char_t *name = lxb_dom_element_local_name(el, &n);

    return name != NULL ? (const char *)name : "";
}

static const char *el_attr(lxb_dom_element_t *el, const char *name) {
    size_t n = 0;
    const lxb_char_t *value = lxb_dom_element_get_attribute(el, (const lxb_char_t *)name, strlen(name), &n);

    (void)n;
    return value != NULL ? (const char *)value : NULL;
}

static int svg_with_ns(const char *in, size_t n, char **out, size_t *out_n) {
    static const char ns[] = " xmlns=\"http://www.w3.org/2000/svg\"";
    static const char xlink[] = " xmlns:xlink=\"http://www.w3.org/1999/xlink\"";
    const char *svg;
    const char *gt;
    int need_ns;
    int need_xlink;
    size_t extra;
    char *buf;
    size_t head;

    *out = NULL;
    *out_n = 0;
    if (in == NULL || n < 4) {
        return -1;
    }
    svg = in;
    if (n >= 4 && strncmp(svg, "<svg", 4) != 0) {
        return -1;
    }
    gt = memchr(svg, '>', n);
    if (gt == NULL) {
        return -1;
    }
    need_ns = strstr(svg, "xmlns=") == NULL || strstr(svg, "xmlns=") > gt;
    need_xlink = strstr(svg, "xlink:") != NULL && (strstr(svg, "xmlns:xlink=") == NULL || strstr(svg, "xmlns:xlink=") > gt);
    extra = (need_ns ? sizeof(ns) - 1 : 0) + (need_xlink ? sizeof(xlink) - 1 : 0);
    buf = malloc(n + extra + 1);
    if (buf == NULL) {
        return -1;
    }
    head = 4;
    memcpy(buf, svg, head);
    if (need_ns) {
        memcpy(buf + head, ns, sizeof(ns) - 1);
        head += sizeof(ns) - 1;
    }
    if (need_xlink) {
        memcpy(buf + head, xlink, sizeof(xlink) - 1);
        head += sizeof(xlink) - 1;
    }
    memcpy(buf + head, svg + 4, n - 4);
    buf[n + extra] = '\0';
    *out = buf;
    *out_n = n + extra;
    return 0;
}

static int take_svg(Walk *walk, lxb_dom_node_t *node) {
    lexbor_str_t str = {0};
    char *fixed = NULL;
    size_t fixed_n = 0;
    int rc;

    if (lxb_html_serialize_tree_str(node, &str) != LXB_STATUS_OK || str.data == NULL) {
        return -1;
    }
    walk->svg_n++;
    if (svg_with_ns((const char *)str.data, str.length, &fixed, &fixed_n) == 0) {
        rc = store_bytes(walk, "svg", walk->svg_n, "image/svg+xml", fixed, fixed_n);
        free(fixed);
    } else {
        rc = store_bytes(walk, "svg", walk->svg_n, "image/svg+xml", str.data, str.length);
    }
    if (str.data != NULL) {
        lexbor_str_destroy(&str, node->owner_document->text, false);
    }
    return rc;
}

static int walk_node(Walk *walk, lxb_dom_node_t *node, int in_svg) {
    lxb_dom_node_t *child;

    if (walk->failed) {
        return -1;
    }
    if (node->type == LXB_DOM_NODE_TYPE_ELEMENT) {
        lxb_dom_element_t *el = lxb_dom_interface_element(node);
        const char *name = el_name(el);

        if (!in_svg && ascii_eq(name, "svg")) {
            if (take_svg(walk, node) != 0) {
                walk->failed = 1;
                return -1;
            }
            in_svg = 1;
        } else if (ascii_eq(name, "img")) {
            if (take_data_url(walk, el_attr(el, "src")) != 0) {
                walk->failed = 1;
                return -1;
            }
        } else if (ascii_eq(name, "image")) {
            const char *href = el_attr(el, "href");

            if (href == NULL) {
                href = el_attr(el, "xlink:href");
            }
            if (take_data_url(walk, href) != 0) {
                walk->failed = 1;
                return -1;
            }
        } else if (ascii_eq(name, "style")) {
            size_t css_n = 0;
            const lxb_char_t *css = lxb_dom_node_text_content(node, &css_n);

            (void)css_n;
            if (take_css_urls(walk, css != NULL ? (const char *)css : NULL) != 0) {
                walk->failed = 1;
                return -1;
            }
        }
        if (take_css_urls(walk, el_attr(el, "style")) != 0 ||
            take_data_url(walk, el_attr(el, "background")) != 0) {
            walk->failed = 1;
            return -1;
        }
    }
    for (child = node->first_child; child != NULL; child = child->next) {
        if (walk_node(walk, child, in_svg) != 0) {
            return -1;
        }
    }
    return 0;
}

static int save_job(void *ctx, sqlite3 *db) {
    HtmlSave *save = ctx;
    sqlite3_stmt *stmt = NULL;
    int i;

    if (pav_db_prepare(db, "html.embed.clear",
                       "DELETE FROM attachment WHERE email_rowid = ? AND part_id LIKE 'html:%'",
                       &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, save->rowid) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
        return -1;
    }
    stmt = NULL;
    for (i = 0; i < save->part_n; i++) {
        const HtmlPart *part = &save->parts[i];

        if (pav_db_prepare(db, "html.embed.insert",
                           "INSERT OR REPLACE INTO attachment (email_rowid, part_id, blob_id, name, mime, size, cid, "
                           "disposition, local_path) VALUES (?, ?, ?, ?, ?, ?, NULL, 'inline', NULL)",
                           &stmt) != 0 ||
            pav_db_bind_int64(stmt, 1, save->rowid) != 0 || pav_db_bind_text(stmt, 2, part->part_id) != 0 ||
            pav_db_bind_text(stmt, 3, part->hash) != 0 || pav_db_bind_text(stmt, 4, part->name) != 0 ||
            pav_db_bind_text(stmt, 5, part->mime) != 0 || pav_db_bind_int64(stmt, 6, part->size) != 0 ||
            pav_db_step(stmt) != SQLITE_DONE) {
            return -1;
        }
        stmt = NULL;
    }
    if (pav_db_prepare(db, "html.embed.mark",
                       "INSERT OR REPLACE INTO attachment (email_rowid, part_id, blob_id, name, mime, size, cid, "
                       "disposition, local_path) VALUES (?, 'html:v2', NULL, '', '', 0, NULL, NULL, NULL)",
                       &stmt) != 0 ||
        pav_db_bind_int64(stmt, 1, save->rowid) != 0 || pav_db_step(stmt) != SQLITE_DONE) {
        return -1;
    }
    return 0;
}

int pav_html_embed_ensure(int64_t email_rowid) {
    char path[4096];
    char *html;
    size_t html_n = 0;
    lxb_html_document_t *doc;
    Walk walk;
    HtmlSave save;
    int got;
    int rc;

    if (email_rowid <= 0 || already_done(email_rowid)) {
        return 0;
    }
    got = html_path_of(email_rowid, path, sizeof(path));
    if (got != 0) {
        return got < 0 ? -1 : 0;
    }
    html = read_file_all(path, &html_n);
    if (html == NULL) {
        return 0;
    }
    doc = lxb_html_document_create();
    if (doc == NULL) {
        free(html);
        return -1;
    }
    if (lxb_html_document_parse(doc, (const lxb_char_t *)html, html_n) != LXB_STATUS_OK) {
        lxb_html_document_destroy(doc);
        free(html);
        return -1;
    }
    memset(&walk, 0, sizeof(walk));
    rc = walk_node(&walk, lxb_dom_interface_node(doc), 0);
    lxb_html_document_destroy(doc);
    free(html);
    if (rc != 0) {
        free(walk.parts);
        return -1;
    }
    memset(&save, 0, sizeof(save));
    save.rowid = email_rowid;
    save.parts = walk.parts;
    save.part_n = walk.part_n;
    rc = pav_db_call(save_job, &save);
    free(walk.parts);
    return rc;
}
