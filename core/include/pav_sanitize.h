#ifndef PAV_SANITIZE_H
#define PAV_SANITIZE_H

#include <stddef.h>
#include <stdint.h>

/* 2 adds the SVG allowlist and the flex, grid, and custom-property rules.
   3 keeps an in-document #ident href, prefixed the same way as the id.
   4 keeps fill, stroke, and aspect-ratio in CSS.
   5 keeps text-anchor in CSS. The SVG attribute was already kept.
   6 keeps transition in CSS.
   7 keeps a data:image href on SVG image and use at any length, writes
   data-pav-tip from a matching showTooltip handler, and keeps a listed
   SVG pointer-events value.
   8 keeps an @font-face whose src is local() or a data: font.
   9 keeps img loading (lazy, eager, auto) and decoding (async, auto, sync),
   and CSS content-visibility (visible, auto, hidden) and contain-intrinsic-size.
   10 does not change the allowlist. An older cached version, on a letter with
   Content-ID parts, downloads the raw message again and stores those parts
   before the sanitized files are written again.
   11 keeps SVG symbol, so a use href can still name that sprite. A trusted
   viewing writes data-pav-tip from a matching showTooltip handler, or from
   data-t and data-v, or from data-tooltip-title and data-tooltip-content.
   An untrusted viewing writes no chart tip.
   12 keeps CSS filter on every viewing, including drop-shadow. Trust does
   not change that list. A url() in that value still follows the URL rule.
   13 writes a space in an otherwise allowed URL as %20. An ASCII control
   other than space, and a backslash, stay removed.
   A cached file from an older version is written again on the next open. */
#define PAV_SANITIZER_VERSION 13
/* Cached HTML is sanitized with this pane id. pav-html rewrites it on serve.
   The home reader asks for PAV_HTML_HOME_PANE. Neither id is an email rowid. */
#define PAV_HTML_SENTINEL "pav-sentinel"
#define PAV_HTML_HOME_PANE "mail"
#define PAV_CSS_EXTRA_MAX 32
#define PAV_SANITIZE_MAX_LINKS 10000
#define PAV_SANITIZE_PIXEL \
    "data:image/gif;base64,R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7"

typedef struct PavSanitizeOpts {
    int allow_remote;
    int trusted; /* 1 keeps a checkbox input and a label for. Scripts stay out. */
    int compose; /* 1 is draft HTML: no m- prefix, ordinary href, math data attrs */
    int64_t email_rowid;
    const char *pane_id;
    const char *const *extra_properties; /* NULL, or NULL-terminated */
} PavSanitizeOpts;

/* 0 on success. Outputs are set. On failure every output is NULL or 0.
   html NULL and html_len 0 is an empty document. Success returns a non-NULL
   html string. nlinks 0 leaves *out_links NULL. */
int pav_sanitize(const char *html, size_t html_len, const PavSanitizeOpts *opts, char **out_html,
                 char ***out_links, size_t *out_nlinks, int *out_has_remote, int *out_version);

/* Same as pav_sanitize, and *out_texts is the visible text of each link.
   nlinks 0 leaves *out_texts NULL. */
int pav_sanitize_with_text(const char *html, size_t html_len, const PavSanitizeOpts *opts, char **out_html,
                           char ***out_links, char ***out_texts, size_t *out_nlinks, int *out_has_remote,
                           int *out_version);

void pav_sanitize_result_free(char *html, char **links, size_t nlinks);
void pav_sanitize_texts_free(char **texts, size_t nlinks);

/* Plain text from the same parse the sanitizer uses. script, style, and the
   drop-with-content tags are skipped with their contents. *out is malloc'd
   and capped at cap bytes. 0, or -1. */
int pav_html_text(const char *html, size_t html_len, size_t cap, char **out);

/* 1 when name may be stored in preferences.mail.cssExtra. */
int pav_css_property_extra_ok(const char *name);

/* is_stylesheet 0 is a declaration list (a style attribute). 1 is a style element.
   *out is malloc'd and may be empty. *has_remote is OR'd, not cleared. */
int pav_css_filter(const char *css, size_t css_len, int is_stylesheet, int allow_remote,
                   int64_t email_rowid, const char *const *extra_properties, int *has_remote, char **out);
int pav_css_filter_mode(const char *css, size_t css_len, int is_stylesheet, int allow_remote, int compose,
                        int64_t email_rowid, const char *const *extra_properties, int *has_remote, char **out);

#endif
