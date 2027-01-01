#include "sanitize_test.h"

#include "pav_body.h"
#include "pav_platform.h"
#include "pav_sanitize.h"
#include "unity.h"

#include <lexbor/dom/interfaces/character_data.h>
#include <lexbor/dom/interfaces/document.h>
#include <lexbor/dom/interfaces/element.h>
#include <lexbor/html/interfaces/document.h>

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const k_elem[] = {
    "a",        "abbr",    "b",        "blockquote", "body",   "br",      "caption", "center", "circle",
    "clippath", "code",    "col",      "colgroup",   "dd",     "defs",    "del",     "div",    "dl",
    "dt",       "ellipse", "em",       "font",       "footer", "foreignobject", "g", "h1", "h2",
    "h3",       "h4",      "h5",       "h6",         "head",   "header",  "hr",      "html",   "i",
    "image",    "img",     "ins",      "label",      "li",     "line",    "lineargradient", "main", "mask",
    "nav",      "ol",      "p",        "path",       "pattern","polygon", "polyline","pre",     "q",
    "rect",     "s",       "section",  "small",      "span",   "stop",    "strike",  "strong", "style",
    "sub",      "sup",     "svg",      "switch",     "symbol", "table",  "tbody",   "td",      "text",
    "textpath", "tfoot",   "th",       "thead",      "title",  "tr",      "tspan",   "tt",     "u",
    "ul",       "use",
};

static const char *const k_svg[] = {
    "circle", "clippath", "defs", "ellipse", "foreignobject", "g", "image", "line", "lineargradient", "mask",
    "path", "pattern", "polygon", "polyline", "rect", "stop", "svg", "switch", "symbol", "text", "textpath", "tspan", "use",
};

static const char *const k_svg_attr[] = {
    "aria-hidden", "clip-path", "cx", "cy", "d", "dominant-baseline", "dx", "dy", "fill", "fill-opacity",
    "focusable", "font-family", "font-size", "font-weight", "height", "mask", "offset", "opacity", "patterntransform",
    "patternunits", "pointer-events", "preserveaspectratio", "r", "role", "rx", "ry", "stop-color", "stroke", "stroke-dasharray",
    "stroke-miterlimit", "stroke-width", "text-anchor", "transform", "viewbox", "width", "x", "x1", "x2", "y",
    "y1", "y2",
};

static const char *const k_props[] = {
    "align-content",
    "align-items",
    "align-self",
    "aspect-ratio",
    "background",
    "background-color",
    "background-image",
    "background-position",
    "background-position-x",
    "background-position-y",
    "background-repeat",
    "background-size",
    "border",
    "border-bottom",
    "border-bottom-color",
    "border-bottom-left-radius",
    "border-bottom-right-radius",
    "border-bottom-style",
    "border-bottom-width",
    "border-collapse",
    "border-color",
    "border-left",
    "border-left-color",
    "border-left-style",
    "border-left-width",
    "border-radius",
    "border-right",
    "border-right-color",
    "border-right-style",
    "border-right-width",
    "border-spacing",
    "border-style",
    "border-top",
    "border-top-color",
    "border-top-left-radius",
    "border-top-right-radius",
    "border-top-style",
    "border-top-width",
    "border-width",
    "box-shadow",
    "box-sizing",
    "caption-side",
    "clear",
    "color",
    "column-gap",
    "contain-intrinsic-size",
    "content-visibility",
    "direction",
    "display",
    "empty-cells",
    "fill",
    "fill-opacity",
    "fill-rule",
    "filter",
    "flex",
    "flex-basis",
    "flex-direction",
    "flex-grow",
    "flex-shrink",
    "flex-wrap",
    "float",
    "font",
    "font-family",
    "font-size",
    "font-stretch",
    "font-style",
    "font-variant",
    "font-weight",
    "gap",
    "grid-auto-flow",
    "grid-template-columns",
    "grid-template-rows",
    "height",
    "justify-content",
    "letter-spacing",
    "line-height",
    "list-style",
    "list-style-image",
    "list-style-position",
    "list-style-type",
    "margin",
    "margin-bottom",
    "margin-left",
    "margin-right",
    "margin-top",
    "max-height",
    "max-width",
    "min-height",
    "min-width",
    "object-fit",
    "opacity",
    "overflow",
    "overflow-wrap",
    "overflow-x",
    "overflow-y",
    "padding",
    "padding-bottom",
    "padding-left",
    "padding-right",
    "padding-top",
    "row-gap",
    "stroke",
    "stroke-dasharray",
    "stroke-linecap",
    "stroke-linejoin",
    "stroke-miterlimit",
    "stroke-opacity",
    "stroke-width",
    "table-layout",
    "text-align",
    "text-anchor",
    "text-decoration",
    "text-decoration-color",
    "text-decoration-line",
    "text-decoration-style",
    "text-indent",
    "text-overflow",
    "text-transform",
    "transform",
    "transform-origin",
    "transition",
    "transition-delay",
    "transition-duration",
    "transition-property",
    "transition-timing-function",
    "unicode-bidi",
    "vertical-align",
    "visibility",
    "white-space",
    "width",
    "word-break",
    "word-spacing",
    "word-wrap",
};

static const char *const k_global[] = {"dir", "lang", "title"};
static const char *const k_table_tag[] = {"body", "caption", "col", "colgroup", "table", "tbody", "td",
                                          "tfoot", "th", "thead", "tr"};
static const char *const k_table_attr[] = {"align", "bgcolor", "border", "cellpadding", "cellspacing", "colspan",
                                           "height", "rowspan", "valign", "width"};
static const char *const k_img_attr[] = {"alt", "decoding", "height", "loading", "width"};
static const char *const k_font_attr[] = {"color", "face", "size"};

static const char *const k_forbid[] = {
    "<script", "<iframe", "<form", "<math", "javascript:", "vbscript:", "expression(", "@import",
    "-moz-binding", "data:text/html",
};

static int cmp_str(const void *key, const void *elem) {
    return strcmp((const char *)key, *(const char *const *)elem);
}

static int listed(const char *name, const char *const *list, size_t n) {
    return bsearch(name, list, n, sizeof(list[0]), cmp_str) != NULL;
}

static PavSanitizeOpts base_opts(int allow, const char *const *extra) {
    PavSanitizeOpts opts;

    memset(&opts, 0, sizeof(opts));
    opts.allow_remote = allow;
    opts.email_rowid = 1;
    opts.pane_id = "t";
    opts.extra_properties = extra;
    return opts;
}

static int fold_copy(const unsigned char *s, size_t n, char *dst, size_t cap) {
    size_t i;

    if (s == NULL || n == 0 || n >= cap) {
        return -1;
    }
    for (i = 0; i < n; i++) {
        unsigned char c = s[i];

        if (c >= 'A' && c <= 'Z') {
            c = (unsigned char)(c - 'A' + 'a');
        }
        dst[i] = (char)c;
    }
    dst[n] = '\0';
    return 0;
}

static int bad_position(const char *s) {
    const char *p = s;

    while ((p = strstr(p, "position:")) != NULL) {
        if (p == s || (p[-1] != '-' && !((p[-1] >= 'A' && p[-1] <= 'Z') || (p[-1] >= 'a' && p[-1] <= 'z') ||
                                         (p[-1] >= '0' && p[-1] <= '9')))) {
            return 1;
        }
        p += 9;
    }
    return 0;
}

static void skip_ws(const char *s, size_t n, size_t *i) {
    while (*i < n && (s[*i] == ' ' || s[*i] == '\t' || s[*i] == '\n' || s[*i] == '\r')) {
        (*i)++;
    }
}

static int scan_decls(const char *s, size_t n, size_t *i) {
    while (*i < n) {
        char name[64];
        size_t k = 0;
        int quote = 0;
        int paren = 0;

        skip_ws(s, n, i);
        if (*i >= n || s[*i] == '}') {
            if (*i < n && s[*i] == '}') {
                (*i)++;
            }
            return 0;
        }
        while (*i < n && s[*i] != ':' && s[*i] != ';' && s[*i] != '}' && s[*i] != ' ') {
            if (k + 1 >= sizeof(name)) {
                return -1;
            }
            name[k++] = s[*i];
            (*i)++;
        }
        name[k] = '\0';
        skip_ws(s, n, i);
        if (k == 0 || *i >= n || s[*i] != ':') {
            return -1;
        }
        if (k >= 3 && name[0] == '-' && name[1] == '-') {
            size_t c;

            for (c = 2; c < k; c++) {
                char ch = name[c];

                if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-')) {
                    return -1;
                }
            }
        } else if (!listed(name, k_props, sizeof(k_props) / sizeof(k_props[0]))) {
            return -1;
        }
        (*i)++;
        while (*i < n) {
            char c = s[*i];

            if (quote != 0) {
                if (c == quote) {
                    quote = 0;
                }
                (*i)++;
                continue;
            }
            if (c == '"' || c == '\'') {
                quote = c;
                (*i)++;
                continue;
            }
            if (c == '(') {
                paren++;
                (*i)++;
                continue;
            }
            if (c == ')' && paren > 0) {
                paren--;
                (*i)++;
                continue;
            }
            if (paren == 0 && (c == ';' || c == '}')) {
                break;
            }
            (*i)++;
        }
        if (*i < n && s[*i] == ';') {
            (*i)++;
        }
    }
    return 0;
}

static int scan_font_face(const char *s, size_t n, size_t *i) {
    static const char *const props[] = {"font-family", "font-weight", "font-style", "font-stretch", "font-display",
                                        "src"};

    while (*i < n) {
        char name[64];
        size_t k = 0;
        int quote = 0;
        int paren = 0;

        skip_ws(s, n, i);
        if (*i >= n || s[*i] == '}') {
            if (*i < n && s[*i] == '}') {
                (*i)++;
            }
            return 0;
        }
        while (*i < n && s[*i] != ':' && s[*i] != ';' && s[*i] != '}' && s[*i] != ' ') {
            if (k + 1 >= sizeof(name)) {
                return -1;
            }
            name[k++] = s[*i];
            (*i)++;
        }
        name[k] = '\0';
        skip_ws(s, n, i);
        if (k == 0 || *i >= n || s[*i] != ':' || !listed(name, props, sizeof(props) / sizeof(props[0]))) {
            return -1;
        }
        (*i)++;
        while (*i < n) {
            char c = s[*i];

            if (quote != 0) {
                if (c == quote) {
                    quote = 0;
                }
                (*i)++;
                continue;
            }
            if (c == '"' || c == '\'') {
                quote = c;
                (*i)++;
                continue;
            }
            if (c == '(') {
                paren++;
                (*i)++;
                continue;
            }
            if (c == ')' && paren > 0) {
                paren--;
                (*i)++;
                continue;
            }
            if (paren == 0 && (c == ';' || c == '}')) {
                break;
            }
            (*i)++;
        }
        if (*i < n && s[*i] == ';') {
            (*i)++;
        }
    }
    return 0;
}

static int scan_sheet(const char *s, size_t n) {
    size_t i = 0;

    while (i < n) {
        skip_ws(s, n, &i);
        if (i >= n) {
            break;
        }
        if (s[i] == '}') {
            i++;
            continue;
        }
        if (s[i] == '@') {
            size_t name_at = i + 1;
            int face = 0;

            while (i < n && s[i] != '{' && s[i] != ';') {
                i++;
            }
            if (i - name_at >= 9 && (s[name_at] == 'f' || s[name_at] == 'F') &&
                (s[name_at + 1] == 'o' || s[name_at + 1] == 'O') && (s[name_at + 2] == 'n' || s[name_at + 2] == 'N') &&
                (s[name_at + 3] == 't' || s[name_at + 3] == 'T') && s[name_at + 4] == '-' &&
                (s[name_at + 5] == 'f' || s[name_at + 5] == 'F') && (s[name_at + 6] == 'a' || s[name_at + 6] == 'A') &&
                (s[name_at + 7] == 'c' || s[name_at + 7] == 'C') && (s[name_at + 8] == 'e' || s[name_at + 8] == 'E')) {
                face = i < n && s[i] == '{';
            }
            if (i < n) {
                i++;
            }
            if (face && scan_font_face(s, n, &i) != 0) {
                return -1;
            }
            continue;
        }
        while (i < n && s[i] != '{') {
            if (s[i] == '}') {
                break;
            }
            i++;
        }
        if (i >= n || s[i] != '{') {
            return -1;
        }
        i++;
        if (scan_decls(s, n, &i) != 0) {
            return -1;
        }
    }
    return 0;
}

static int attr_ok(const char *tag, const char *name, const char *value, size_t nvalue) {
    if (strcmp(tag, "style") == 0 || strcmp(tag, "title") == 0) {
        return 0;
    }
    if (name[0] == 'o' && name[1] == 'n') {
        return 0;
    }
    if (strchr(name, ':') != NULL) {
        return 0;
    }
    if (listed(name, k_global, sizeof(k_global) / sizeof(k_global[0])) || strcmp(name, "class") == 0 ||
        strcmp(name, "id") == 0 || strcmp(name, "data-pav-tip") == 0) {
        return 1;
    }
    if (strcmp(name, "style") == 0) {
        size_t at = 0;

        return value == NULL || scan_decls(value, nvalue, &at) == 0;
    }
    if (strcmp(tag, "a") == 0 && strcmp(name, "href") == 0) {
        size_t i;

        if (value == NULL) {
            return 0;
        }
        /* An in-document link is #m- plus the prefixed ident. */
        if (nvalue >= 4 && memcmp(value, "#m-", 3) == 0) {
            if (!((value[3] >= 'A' && value[3] <= 'Z') || (value[3] >= 'a' && value[3] <= 'z') || value[3] == '_')) {
                return 0;
            }
            for (i = 4; i < nvalue; i++) {
                unsigned char c = (unsigned char)value[i];

                if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' ||
                      c == '-')) {
                    return 0;
                }
            }
            return 1;
        }
        return nvalue >= 14 && memcmp(value, "pav-link://t/", 13) == 0;
    }
    if ((strcmp(name, "src") == 0 && strcmp(tag, "img") == 0) || strcmp(name, "background") == 0) {
        if (value == NULL) {
            return 0;
        }
        if (nvalue >= 11 && memcmp(value, "data:image/", 11) == 0) {
            return 1;
        }
        if (nvalue >= 9 && memcmp(value, "pav-cid://", 10) == 0) {
            return 1;
        }
        return 0;
    }
    if (strcmp(tag, "img") == 0 && listed(name, k_img_attr, sizeof(k_img_attr) / sizeof(k_img_attr[0]))) {
        return 1;
    }
    if (strcmp(tag, "font") == 0 && listed(name, k_font_attr, sizeof(k_font_attr) / sizeof(k_font_attr[0]))) {
        return 1;
    }
    if (listed(tag, k_table_tag, sizeof(k_table_tag) / sizeof(k_table_tag[0])) &&
        listed(name, k_table_attr, sizeof(k_table_attr) / sizeof(k_table_attr[0]))) {
        return 1;
    }
    if ((strcmp(tag, "image") == 0 || strcmp(tag, "use") == 0) && strcmp(name, "href") == 0) {
        if (value == NULL) {
            return 0;
        }
        if (value[0] == '#') {
            return 1;
        }
        return nvalue >= 11 && memcmp(value, "data:image/", 11) == 0;
    }
    if (listed(tag, k_svg, sizeof(k_svg) / sizeof(k_svg[0])) &&
        listed(name, k_svg_attr, sizeof(k_svg_attr) / sizeof(k_svg_attr[0]))) {
        return 1;
    }
    return 0;
}

static int text_of(lxb_dom_node_t *node, char **buf, size_t *len, size_t *cap) {
    for (node = node->first_child; node != NULL; node = node->next) {
        if (node->type == LXB_DOM_NODE_TYPE_TEXT) {
            lxb_dom_character_data_t *cd = (lxb_dom_character_data_t *)node;
            size_t n = cd->data.length;
            char *next;

            if (cd->data.data == NULL || n == 0) {
                continue;
            }
            if (*len + n + 1 > *cap) {
                next = realloc(*buf, *len + n + 1);
                if (next == NULL) {
                    return -1;
                }
                *buf = next;
                *cap = *len + n + 1;
            }
            memcpy(*buf + *len, cd->data.data, n);
            *len += n;
            (*buf)[*len] = '\0';
        }
    }
    return 0;
}

static int check_element(lxb_dom_element_t *el) {
    size_t nlen = 0;
    const unsigned char *qname = lxb_dom_element_qualified_name(el, &nlen);
    char tag[64];
    lxb_dom_attr_t *attr;

    if (fold_copy(qname, nlen, tag, sizeof(tag)) != 0 ||
        !listed(tag, k_elem, sizeof(k_elem) / sizeof(k_elem[0]))) {
        return -1;
    }
    if (strcmp(tag, "style") == 0) {
        char *text = NULL;
        size_t len = 0;
        size_t cap = 0;
        int rc;

        if (el->first_attr != NULL) {
            return -1;
        }
        if (text_of(&el->node, &text, &len, &cap) != 0) {
            free(text);
            return -1;
        }
        rc = text == NULL ? 0 : scan_sheet(text, len);
        free(text);
        return rc;
    }
    for (attr = el->first_attr; attr != NULL; attr = attr->next) {
        size_t an = 0;
        size_t vn = 0;
        const unsigned char *aname = lxb_dom_attr_qualified_name(attr, &an);
        const unsigned char *avalue = lxb_dom_attr_value(attr, &vn);
        char name[64];

        if (fold_copy(aname, an, name, sizeof(name)) != 0 ||
            !attr_ok(tag, name, avalue != NULL ? (const char *)avalue : NULL, vn)) {
            return -1;
        }
    }
    return 0;
}

static int walk_nodes(lxb_dom_node_t *node) {
    for (; node != NULL; node = node->next) {
        if (node->type != LXB_DOM_NODE_TYPE_ELEMENT) {
            continue;
        }
        if (check_element((lxb_dom_element_t *)node) != 0) {
            return -1;
        }
        if (walk_nodes(node->first_child) != 0) {
            return -1;
        }
    }
    return 0;
}

/* 0 when the serialized tree stays inside the allowlists. */
static int output_ok(const char *html) {
    lxb_html_document_t *doc;
    size_t i;
    int rc;

    if (html == NULL) {
        return -1;
    }
    for (i = 0; i < sizeof(k_forbid) / sizeof(k_forbid[0]); i++) {
        if (strstr(html, k_forbid[i]) != NULL) {
            return -1;
        }
    }
    if (bad_position(html)) {
        return -1;
    }
    if (html[0] == '\0') {
        return 0;
    }
    doc = lxb_html_document_create();
    if (doc == NULL) {
        return -1;
    }
    if (lxb_html_document_parse(doc, (const unsigned char *)html, strlen(html)) != 0) {
        lxb_html_document_destroy(doc);
        return -1;
    }
    rc = walk_nodes(lxb_dom_interface_node(doc)->first_child);
    lxb_html_document_destroy(doc);
    return rc;
}

static char *read_whole(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    long sz;
    char *buf;

    if (f == NULL) {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    sz = ftell(f);
    if (sz < 0) {
        fclose(f);
        return NULL;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    buf = malloc((size_t)sz + 1);
    if (buf == NULL) {
        fclose(f);
        return NULL;
    }
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        free(buf);
        fclose(f);
        return NULL;
    }
    buf[sz] = '\0';
    fclose(f);
    *n = (size_t)sz;
    return buf;
}

void test_sanitize_links_and_remote(void) {
    PavSanitizeOpts opts = base_opts(0, NULL);
    char *out = NULL;
    char **links = NULL;
    size_t n = 0;
    int remote = 0;
    int ver = 0;
    const char *html =
        "<a href=\"javascript:alert(1)\">no</a>"
        "<a href=\"http://example.test/a\">A</a>"
        "<a href=\"mailto:a@b.test\">M</a>"
        "<a href=\"#ccc-toc\">T</a>"
        "<a href=\"#1bad\">N</a>"
        "<img src=\"https://example.test/a.png\" alt=\"pic\">"
        "<img src=\"cid:foo@bar\" alt=\"c\">";

    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(html, strlen(html), &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_EQUAL_INT(PAV_SANITIZER_VERSION, ver);
    TEST_ASSERT_EQUAL_INT(1, remote);
    TEST_ASSERT_EQUAL_UINT(2, (unsigned)n);
    TEST_ASSERT_EQUAL_STRING("http://example.test/a", links[0]);
    TEST_ASSERT_EQUAL_STRING("mailto:a@b.test", links[1]);
    TEST_ASSERT_NOT_NULL(strstr(out, "href=\"pav-link://t/0\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "href=\"pav-link://t/1\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "href=\"#m-ccc-toc\""));
    TEST_ASSERT_NULL(strstr(out, "href=\"#ccc-toc\""));
    TEST_ASSERT_NULL(strstr(out, "#1bad"));
    TEST_ASSERT_NOT_NULL(strstr(out, "src=\"pav-cid://1/foo%40bar\""));
    TEST_ASSERT_NOT_NULL(strstr(out, PAV_SANITIZE_PIXEL));
    TEST_ASSERT_NULL(strstr(out, "javascript:"));
    TEST_ASSERT_NULL(strstr(out, "https://example.test"));
    TEST_ASSERT_EQUAL_INT(0, output_ok(out));
    pav_sanitize_result_free(out, links, n);

    opts.allow_remote = 1;
    out = NULL;
    links = NULL;
    n = 0;
    remote = 0;
    {
        const char *img = "<img src=\"https://example.test/a.png\" alt=\"pic\">";

        TEST_ASSERT_EQUAL_INT(0, pav_sanitize(img, strlen(img), &opts, &out, &links, &n, &remote, &ver));
    }
    TEST_ASSERT_EQUAL_INT(1, remote);
    TEST_ASSERT_NOT_NULL(strstr(out, "src=\"https://example.test/a.png\""));
    pav_sanitize_result_free(out, links, n);
}

void test_sanitize_newsletter(void) {
    size_t nfile = 0;
    char *file = read_whole("tests/corpus/newsletter.eml", &nfile);
    char *html;
    size_t nhtml;
    PavSanitizeOpts opts = base_opts(0, NULL);
    char *out = NULL;
    char **links = NULL;
    size_t n = 0;
    int remote = 0;
    int ver = 0;

    TEST_ASSERT_NOT_NULL(file);
    html = strstr(file, "<table>");
    TEST_ASSERT_NOT_NULL(html);
    nhtml = strlen(html);
    while (nhtml > 0 && (html[nhtml - 1] == '\n' || html[nhtml - 1] == '\r')) {
        nhtml--;
    }
    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(html, nhtml, &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_EQUAL_INT(1, remote);
    TEST_ASSERT_EQUAL_UINT(0, (unsigned)n);
    TEST_ASSERT_NOT_NULL(strstr(out, "<table"));
    TEST_ASSERT_NOT_NULL(strstr(out, "<tbody>"));
    TEST_ASSERT_NOT_NULL(strstr(out, "<td>News</td>"));
    TEST_ASSERT_NOT_NULL(strstr(out, "alt=\"pic\""));
    TEST_ASSERT_NOT_NULL(strstr(out, PAV_SANITIZE_PIXEL));
    TEST_ASSERT_NULL(strstr(out, "example.test"));
    TEST_ASSERT_EQUAL_INT(0, output_ok(out));
    pav_sanitize_result_free(out, links, n);

    opts.allow_remote = 1;
    out = NULL;
    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(html, nhtml, &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_EQUAL_INT(1, remote);
    TEST_ASSERT_NOT_NULL(strstr(out, "https://example.test/a.png"));
    TEST_ASSERT_NOT_NULL(strstr(out, "<td>News</td>"));
    pav_sanitize_result_free(out, links, n);
    free(file);
}

void test_sanitize_hostile_dir(void) {
    DIR *dir = opendir("tests/corpus/hostile");
    struct dirent *ent;
    int count = 0;

    TEST_ASSERT_NOT_NULL(dir);
    while ((ent = readdir(dir)) != NULL) {
        char path[288];
        size_t nfile = 0;
        char *file;
        PavSanitizeOpts opts = base_opts(0, NULL);
        char *out = NULL;
        char **links = NULL;
        size_t n = 0;
        int remote = 0;
        int ver = 0;
        size_t namelen = strlen(ent->d_name);

        if (namelen < 6 || strcmp(ent->d_name + namelen - 5, ".html") != 0) {
            continue;
        }
        snprintf(path, sizeof(path), "tests/corpus/hostile/%s", ent->d_name);
        file = read_whole(path, &nfile);
        TEST_ASSERT_NOT_NULL(file);
        TEST_ASSERT_EQUAL_INT(0, pav_sanitize(file, nfile, &opts, &out, &links, &n, &remote, &ver));
        TEST_ASSERT_EQUAL_INT(PAV_SANITIZER_VERSION, ver);
        if (output_ok(out) != 0) {
            printf("hostile checker failed: %s\n%s\n", ent->d_name, out);
        }
        TEST_ASSERT_EQUAL_INT(0, output_ok(out));
        if (strcmp(ent->d_name, "template.html") == 0) {
            TEST_ASSERT_NULL(strstr(out, "hidden"));
            TEST_ASSERT_NOT_NULL(strstr(out, "kept"));
        }
        if (strcmp(ent->d_name, "lookalike.html") == 0) {
            TEST_ASSERT_NOT_NULL(strstr(out, "https://bank.test/login"));
        }
        if (strcmp(ent->d_name, "base.html") == 0) {
            TEST_ASSERT_EQUAL_UINT(1, (unsigned)n);
            TEST_ASSERT_EQUAL_STRING("http://ok.test/a", links[0]);
            TEST_ASSERT_NULL(strstr(out, "evil.test"));
        }
        if (strcmp(ent->d_name, "import.html") == 0 || strcmp(ent->d_name, "css-url.html") == 0 ||
            strcmp(ent->d_name, "onerror.html") == 0) {
            TEST_ASSERT_EQUAL_INT(1, remote);
        }
        if (strcmp(ent->d_name, "javascript-link.html") == 0 || strcmp(ent->d_name, "javascript-entity.html") == 0) {
            TEST_ASSERT_EQUAL_UINT(0, (unsigned)n);
            TEST_ASSERT_NOT_NULL(strstr(out, "click"));
        }
        pav_sanitize_result_free(out, links, n);
        free(file);
        count++;
    }
    closedir(dir);
    TEST_ASSERT_EQUAL_INT(21, count);
}

void test_sanitize_huge(void) {
    size_t n = 10u * 1024u * 1024u;
    size_t i;
    char *html = malloc(n);
    PavSanitizeOpts opts = base_opts(0, NULL);
    char *out = NULL;
    char **links = NULL;
    size_t nlinks = 0;
    int remote = 0;
    int ver = 0;

    TEST_ASSERT_NOT_NULL(html);
    for (i = 0; i + 8 <= n; i += 8) {
        memcpy(html + i, "<p>a</p>", 8);
    }
    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(html, n, &opts, &out, &links, &nlinks, &remote, &ver));
    free(html);
    TEST_ASSERT_EQUAL_INT(PAV_SANITIZER_VERSION, ver);
    TEST_ASSERT_EQUAL_INT(0, remote);
    TEST_ASSERT_EQUAL_UINT(0, (unsigned)nlinks);
    TEST_ASSERT_NOT_NULL(strstr(out, "<p>a</p>"));
    TEST_ASSERT_NULL(strstr(out, "<script"));
    pav_sanitize_result_free(out, links, nlinks);
}

void test_sanitize_dashboard(void) {
    PavSanitizeOpts opts = base_opts(0, NULL);
    char *out = NULL;
    char **links = NULL;
    size_t n = 0;
    int remote = 0;
    int ver = 0;
    const char *html =
        "<style>:root{--color-primary:#800000;--Color-Secondary:#400000}"
        ".banner{display:flex;justify-content:space-between;align-items:center;gap:6px;flex-wrap:wrap;"
        "background:linear-gradient(135deg,var(--color-primary),var(--color-secondary))}"
        ".toc{display:grid;grid-template-rows:repeat(7, 1fr);grid-auto-flow:column;gap:4px}"
        "@font-face{font-family:X;src:url('https://fonts.example.test/a.woff2')}</style>"
        "<header class=\"banner\"><svg viewBox=\"0 0 10 10\" onload=\"alert(1)\">"
        "<script>alert(1)</script>"
        "<defs><clipPath id=\"plot\"><rect width=\"4\" height=\"4\"></rect></clipPath>"
        "<mask id=\"leaf\"><rect width=\"4\" height=\"4\" fill=\"#fff\"></rect></mask></defs>"
        "<g clip-path=\"url(#plot)\" mask=\"url(#leaf)\">"
        "<rect width=\"10\" height=\"10\" fill=\"#800000\"></rect></g>"
        "<switch><foreignObject width=\"4\" height=\"4\"><span>ok</span></foreignObject></switch>"
        "<image xlink:href=\"data:image/png;base64,aaaa\" width=\"10\" height=\"10\"></image>"
        "<image href=\"https://evil.test/a.png\"></image>"
        "<use href=\"#plot\"></use>"
        "<path style=\"fill:#51a2da;fill-opacity:1;fill-rule:nonzero;stroke:none;stroke-width:0.24;text-anchor:end;transition:max-height 0.4s ease;filter:drop-shadow(0 1px 2px #000)\"></path>"
        "</svg><a xlink:href=\"https://example.test/z\">z</a></header>"
        "<p style=\"aspect-ratio:1 / 1;aspect-ratio:expression(alert(1));fill:expression(alert(1));"
        "fill:url(javascript:alert(1));text-anchor:expression(alert(1));filter:expression(alert(1))\">sq</p>";

    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(html, strlen(html), &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_EQUAL_INT(PAV_SANITIZER_VERSION, ver);
    TEST_ASSERT_EQUAL_INT(0, remote);
    TEST_ASSERT_NOT_NULL(strstr(out, "<svg"));
    TEST_ASSERT_NOT_NULL(strstr(out, "<rect"));
    TEST_ASSERT_NOT_NULL(strstr(out, "fill=\"#800000\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "fill=\"#fff\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "<header"));
    TEST_ASSERT_NOT_NULL(strstr(out, "class=\"m-banner\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "<mask"));
    TEST_ASSERT_NOT_NULL(strstr(out, "<switch"));
    TEST_ASSERT_NOT_NULL(strstr(out, "id=\"m-plot\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "id=\"m-leaf\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "url(#m-plot)"));
    TEST_ASSERT_NOT_NULL(strstr(out, "url(#m-leaf)"));
    TEST_ASSERT_NOT_NULL(strstr(out, "href=\"#m-plot\""));
    TEST_ASSERT_NULL(strstr(out, "url(#plot)"));
    TEST_ASSERT_NULL(strstr(out, "id=\"plot\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "data:image/png;base64,aaaa"));
    TEST_ASSERT_NOT_NULL(strstr(out, "--color-primary"));
    TEST_ASSERT_NOT_NULL(strstr(out, "--color-secondary"));
    TEST_ASSERT_NOT_NULL(strstr(out, "justify-content"));
    TEST_ASSERT_NOT_NULL(strstr(out, "display:grid"));
    TEST_ASSERT_NOT_NULL(strstr(out, "grid-auto-flow"));
    TEST_ASSERT_NULL(strstr(out, "<script"));
    TEST_ASSERT_NULL(strstr(out, "onload"));
    TEST_ASSERT_NULL(strstr(out, "evil.test"));
    TEST_ASSERT_NULL(strstr(out, "example.test"));
    TEST_ASSERT_NULL(strstr(out, "xlink:"));
    TEST_ASSERT_NOT_NULL(strstr(out, "pav-link://"));
    TEST_ASSERT_NULL(strstr(out, "fonts.example"));
    TEST_ASSERT_NULL(strstr(out, "javascript:"));
    TEST_ASSERT_NOT_NULL(strstr(out, "fill:#51a2da"));
    TEST_ASSERT_NOT_NULL(strstr(out, "fill-opacity:1"));
    TEST_ASSERT_NOT_NULL(strstr(out, "fill-rule:nonzero"));
    TEST_ASSERT_NOT_NULL(strstr(out, "stroke:none"));
    TEST_ASSERT_NOT_NULL(strstr(out, "aspect-ratio:1 / 1"));
    TEST_ASSERT_NOT_NULL(strstr(out, "text-anchor:end"));
    TEST_ASSERT_NOT_NULL(strstr(out, "transition:max-height 0.4s ease"));
    TEST_ASSERT_NOT_NULL(strstr(out, "filter:drop-shadow(0 1px 2px #000)"));
    TEST_ASSERT_NULL(strstr(out, "expression"));
    TEST_ASSERT_EQUAL_INT(0, output_ok(out));
    pav_sanitize_result_free(out, links, n);
}

void test_sanitize_font_face(void) {
    PavSanitizeOpts opts = base_opts(0, NULL);
    char *out = NULL;
    char **links = NULL;
    size_t n = 0;
    int remote = 0;
    int ver = 0;
    const char *html =
        "<style>"
        "@font-face{font-family:'Vanadium Sans Semi-Extended';src:local('Vanadium Sans Semi-Extended'),"
        "url('https://fonts.example.test/a.woff2') format('woff2')}"
        "@font-face{font-family:Embed;src:url('data:font/woff2;base64,AAAA') format('woff2')}"
        "@font-face{font-family:Gone;src:url('https://fonts.example.test/b.woff2')}"
        "body{font-family:'Vanadium Sans Semi-Extended',sans-serif;color:#333;background:#fff}"
        "</style><p>face</p>";

    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(html, strlen(html), &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_EQUAL_INT(PAV_SANITIZER_VERSION, ver);
    TEST_ASSERT_EQUAL_INT(0, remote);
    TEST_ASSERT_NOT_NULL(strstr(out, "@font-face"));
    TEST_ASSERT_NOT_NULL(strstr(out, "local("));
    TEST_ASSERT_NOT_NULL(strstr(out, "Vanadium Sans Semi-Extended"));
    TEST_ASSERT_NOT_NULL(strstr(out, "data:font/woff2"));
    TEST_ASSERT_NOT_NULL(strstr(out, "color:#333"));
    TEST_ASSERT_NULL(strstr(out, "fonts.example.test"));
    TEST_ASSERT_NULL(strstr(out, "font-family:Gone"));
    TEST_ASSERT_EQUAL_INT(0, output_ok(out));
    pav_sanitize_result_free(out, links, n);
}

void test_sanitize_css_filter(void) {
    PavSanitizeOpts opts = base_opts(0, NULL);
    char *out = NULL;
    char **links = NULL;
    size_t n = 0;
    int remote = 0;
    int ver = 0;
    const char *html =
        "<p style=\"filter:drop-shadow(0 2px 4px rgba(0,0,0,.3));color:#111\">shadow</p>"
        "<style>.icon{filter:drop-shadow(0 0 0.28rem #800000)}.bad{filter:url(https://evil.test/f.svg)}</style>";

    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(html, strlen(html), &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_EQUAL_INT(PAV_SANITIZER_VERSION, ver);
    TEST_ASSERT_NOT_NULL(strstr(out, "filter:drop-shadow(0 2px 4px rgba(0,0,0,0.3))"));
    TEST_ASSERT_NOT_NULL(strstr(out, "filter:drop-shadow(0 0 0.28rem #800000)"));
    TEST_ASSERT_NULL(strstr(out, "evil.test"));
    TEST_ASSERT_EQUAL_INT(0, output_ok(out));
    pav_sanitize_result_free(out, links, n);

    opts.trusted = 1;
    out = NULL;
    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(html, strlen(html), &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_NOT_NULL(strstr(out, "filter:drop-shadow(0 2px 4px rgba(0,0,0,0.3))"));
    TEST_ASSERT_NOT_NULL(strstr(out, "filter:drop-shadow(0 0 0.28rem #800000)"));
    TEST_ASSERT_EQUAL_INT(0, output_ok(out));
    pav_sanitize_result_free(out, links, n);
}

void test_sanitize_lazy_paint(void) {
    PavSanitizeOpts opts = base_opts(0, NULL);
    char *out = NULL;
    char **links = NULL;
    size_t n = 0;
    int remote = 0;
    int ver = 0;
    const char *html =
        "<img src=\"data:image/png;base64,AA\" alt=\"a\" loading=\"Lazy\" decoding=\"ASYNC\" width=\"10\" height=\"10\">"
        "<img src=\"data:image/png;base64,BB\" loading=\"evil\" decoding=\"nope\">"
        "<style>"
        ".chart{content-visibility:auto;contain-intrinsic-size:auto 320px}"
        "@media print{.chart{content-visibility:visible}}"
        ".bad{content-visibility:expression(alert(1))}"
        "</style>";

    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(html, strlen(html), &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_EQUAL_INT(PAV_SANITIZER_VERSION, ver);
    TEST_ASSERT_NOT_NULL(strstr(out, "loading=\"lazy\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "decoding=\"async\""));
    TEST_ASSERT_NULL(strstr(out, "Lazy"));
    TEST_ASSERT_NULL(strstr(out, "evil"));
    TEST_ASSERT_NULL(strstr(out, "nope"));
    TEST_ASSERT_NOT_NULL(strstr(out, "content-visibility:auto"));
    TEST_ASSERT_NOT_NULL(strstr(out, "contain-intrinsic-size:auto 320px"));
    TEST_ASSERT_NOT_NULL(strstr(out, "content-visibility:visible"));
    TEST_ASSERT_NULL(strstr(out, "expression"));
    TEST_ASSERT_EQUAL_INT(0, output_ok(out));
    pav_sanitize_result_free(out, links, n);
}

void test_sanitize_anchor_text(void) {
    PavSanitizeOpts opts = base_opts(0, NULL);
    char *out = NULL;
    char **links = NULL;
    char **texts = NULL;
    size_t n = 0;
    int remote = 0;
    int ver = 0;
    const char *html = "<a href=\"https://evil.test/x\">https://good.test/login</a>"
                       "<a href=\"https://example.test/a\">Go <b>now</b></a>";

    TEST_ASSERT_EQUAL_INT(0, pav_sanitize_with_text(html, strlen(html), &opts, &out, &links, &texts, &n, &remote, &ver));
    TEST_ASSERT_EQUAL_UINT(2, (unsigned)n);
    TEST_ASSERT_EQUAL_STRING("https://evil.test/x", links[0]);
    TEST_ASSERT_EQUAL_STRING("https://good.test/login", texts[0]);
    TEST_ASSERT_EQUAL_STRING("https://example.test/a", links[1]);
    TEST_ASSERT_EQUAL_STRING("Go now", texts[1]);
    pav_sanitize_result_free(out, links, n);
    pav_sanitize_texts_free(texts, n);
}

void test_sanitize_svg_href_and_tip(void) {
    PavSanitizeOpts opts = base_opts(0, NULL);
    char *out = NULL;
    char **links = NULL;
    size_t n = 0;
    int remote = 0;
    int ver = 0;
    char html[4096];
    char href[2200];
    size_t i;

    memcpy(href, "data:image/png;base64,", 22);
    for (i = 22; i < 2100; i++) {
        href[i] = 'A';
    }
    href[2100] = '\0';
    TEST_ASSERT_TRUE(snprintf(html, sizeof(html),
                              "<svg><image href=\"%s\" width=\"10\" height=\"10\"></image>"
                              "<circle fill=\"none\" stroke=\"none\" pointer-events=\"all\" "
                              "onmouseover=\"showTooltip(this, '2026-Nov-25', 'Estimate: $29.72')\" "
                              "onmousemove=\"moveTooltip(event)\" onmouseout=\"hideTooltip()\" "
                              "data-pav-tip=\"forged\"></circle>"
                              "<circle pointer-events=\"url(https://evil.test)\"></circle>"
                              "<rect onmouseover=\"alert(1)\"></rect></svg>",
                              href) > 0);
    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(html, strlen(html), &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_EQUAL_INT(PAV_SANITIZER_VERSION, ver);
    TEST_ASSERT_NOT_NULL(strstr(out, href));
    TEST_ASSERT_NULL(strstr(out, "data-pav-tip"));
    TEST_ASSERT_NOT_NULL(strstr(out, "pointer-events=\"all\""));
    TEST_ASSERT_NULL(strstr(out, "evil.test"));
    TEST_ASSERT_NULL(strstr(out, "onmouseover"));
    TEST_ASSERT_NULL(strstr(out, "showTooltip"));
    TEST_ASSERT_NULL(strstr(out, "forged"));
    TEST_ASSERT_NULL(strstr(out, "alert(1)"));
    TEST_ASSERT_EQUAL_INT(0, output_ok(out));
    pav_sanitize_result_free(out, links, n);

    opts.trusted = 1;
    out = NULL;
    links = NULL;
    n = 0;
    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(html, strlen(html), &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_NOT_NULL(strstr(out, "data-pav-tip=\"2026-Nov-25\nEstimate: $29.72\""));
    TEST_ASSERT_NULL(strstr(out, "onmouseover"));
    TEST_ASSERT_NULL(strstr(out, "showTooltip"));
    TEST_ASSERT_NULL(strstr(out, "forged"));
    pav_sanitize_result_free(out, links, n);

    opts = base_opts(0, NULL);
    html[0] = '\0';
    TEST_ASSERT_TRUE(snprintf(html, sizeof(html),
                              "<svg><symbol id=\"ccc-dd-s1\"><rect width=\"4\" height=\"4\"></rect></symbol>"
                              "<use href=\"#ccc-dd-s1\"></use>"
                              "<circle data-t=\"Nov\" data-v=\"Estimate\"></circle>"
                              "<circle data-tooltip-title=\"T\" data-tooltip-content=\"C\"></circle></svg>") > 0);
    out = NULL;
    links = NULL;
    n = 0;
    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(html, strlen(html), &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_NOT_NULL(strstr(out, "<symbol"));
    TEST_ASSERT_NOT_NULL(strstr(out, "id=\"m-ccc-dd-s1\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "href=\"#m-ccc-dd-s1\""));
    TEST_ASSERT_NULL(strstr(out, "data-pav-tip"));
    TEST_ASSERT_NULL(strstr(out, "data-t="));
    TEST_ASSERT_NULL(strstr(out, "data-v="));
    TEST_ASSERT_NULL(strstr(out, "data-tooltip-title"));
    TEST_ASSERT_EQUAL_INT(0, output_ok(out));
    pav_sanitize_result_free(out, links, n);

    opts.trusted = 1;
    out = NULL;
    links = NULL;
    n = 0;
    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(html, strlen(html), &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_NOT_NULL(strstr(out, "<symbol"));
    TEST_ASSERT_NOT_NULL(strstr(out, "href=\"#m-ccc-dd-s1\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "data-pav-tip=\"Nov\nEstimate\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "data-pav-tip=\"T\nC\""));
    TEST_ASSERT_NULL(strstr(out, "data-t="));
    TEST_ASSERT_NULL(strstr(out, "data-tooltip-title"));
    TEST_ASSERT_EQUAL_INT(0, output_ok(out));
    pav_sanitize_result_free(out, links, n);
}

void test_sanitize_extra_property(void) {
    const char *extra[] = {"cursor", NULL};
    const char *banned[] = {"position", NULL};
    PavSanitizeOpts opts = base_opts(0, NULL);
    char *out = NULL;
    char **links = NULL;
    size_t n = 0;
    int remote = 0;
    int ver = 0;
    const char *html = "<p style=\"cursor: help; color: blue; position: absolute\">q</p>";

    TEST_ASSERT_EQUAL_INT(1, pav_css_property_extra_ok("cursor"));
    TEST_ASSERT_EQUAL_INT(0, pav_css_property_extra_ok("position"));
    TEST_ASSERT_EQUAL_INT(0, pav_css_property_extra_ok("behavior"));
    TEST_ASSERT_EQUAL_INT(0, pav_css_property_extra_ok("-moz-binding"));
    TEST_ASSERT_EQUAL_INT(0, pav_css_property_extra_ok("Gap"));
    TEST_ASSERT_EQUAL_INT(0, pav_css_property_extra_ok(""));
    TEST_ASSERT_EQUAL_INT(1, pav_css_property_extra_ok("color"));

    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(html, strlen(html), &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_NOT_NULL(strstr(out, "color:blue"));
    TEST_ASSERT_NULL(strstr(out, "cursor"));
    TEST_ASSERT_EQUAL_INT(0, output_ok(out));
    pav_sanitize_result_free(out, links, n);

    opts.extra_properties = extra;
    out = NULL;
    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(html, strlen(html), &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_NOT_NULL(strstr(out, "cursor:help"));
    TEST_ASSERT_NOT_NULL(strstr(out, "color:blue"));
    TEST_ASSERT_NULL(strstr(out, "position"));
    pav_sanitize_result_free(out, links, n);

    opts.extra_properties = banned;
    out = NULL;
    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(html, strlen(html), &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_NULL(strstr(out, "position"));
    TEST_ASSERT_NULL(strstr(out, "cursor"));
    pav_sanitize_result_free(out, links, n);
}

void test_sanitize_bad_pane(void) {
    PavSanitizeOpts opts = base_opts(0, NULL);
    char *out = NULL;
    char **links = NULL;
    size_t n = 0;
    int remote = 0;
    int ver = 0;
    char long_id[66];

    TEST_ASSERT_EQUAL_INT(-1, pav_sanitize("<p>a</p>", 8, NULL, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_NULL(out);
    opts.pane_id = "bad pane";
    TEST_ASSERT_EQUAL_INT(-1, pav_sanitize("<p>a</p>", 8, &opts, &out, &links, &n, &remote, &ver));
    opts.pane_id = "";
    TEST_ASSERT_EQUAL_INT(-1, pav_sanitize("<p>a</p>", 8, &opts, &out, &links, &n, &remote, &ver));
    memset(long_id, 'a', sizeof(long_id) - 1);
    long_id[sizeof(long_id) - 1] = '\0';
    opts.pane_id = long_id;
    TEST_ASSERT_EQUAL_INT(-1, pav_sanitize("<p>a</p>", 8, &opts, &out, &links, &n, &remote, &ver));
    opts = base_opts(0, NULL);
    opts.email_rowid = -1;
    TEST_ASSERT_EQUAL_INT(-1, pav_sanitize("<p>a</p>", 8, &opts, &out, &links, &n, &remote, &ver));
    opts = base_opts(0, NULL);
    TEST_ASSERT_EQUAL_INT(-1, pav_sanitize(NULL, 4, &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(NULL, 0, &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_NOT_NULL(out);
    TEST_ASSERT_EQUAL_STRING("", out);
    TEST_ASSERT_EQUAL_INT(PAV_SANITIZER_VERSION, ver);
    TEST_ASSERT_EQUAL_UINT(0, (unsigned)n);
    pav_sanitize_result_free(out, links, n);
}

void test_sanitize_trusted_checkbox(void) {
    PavSanitizeOpts opts = base_opts(0, NULL);
    char *out = NULL;
    char **links = NULL;
    size_t n = 0;
    int remote = 0;
    int ver = 0;
    const char *html =
        "<style>input[type=\"checkbox\"]:checked + .ccc-info-panel{max-height:20px}</style>"
        "<label for=\"ccc-toc-toggle\" title=\"Toggle info panel\">?</label>"
        "<input type=\"checkbox\" id=\"ccc-toc-toggle\" style=\"display:none\" checked>"
        "<div class=\"ccc-info-panel\">TOCINFO</div>"
        "<input type=\"text\" id=\"name\" value=\"nope\">"
        "<input id=\"notype\">"
        "<script>SCRIPTSECRET</script>"
        "<form><input type=\"checkbox\" id=\"inside\"><p>FORMBODY</p></form>";

    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(html, strlen(html), &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_NULL(strstr(out, "<input"));
    TEST_ASSERT_NULL(strstr(out, "for="));
    TEST_ASSERT_NULL(strstr(out, "SCRIPTSECRET"));
    TEST_ASSERT_NULL(strstr(out, "FORMBODY"));
    TEST_ASSERT_NOT_NULL(strstr(out, "TOCINFO"));
    TEST_ASSERT_NOT_NULL(strstr(out, ":checked"));
    TEST_ASSERT_EQUAL_INT(0, output_ok(out));
    pav_sanitize_result_free(out, links, n);

    opts.trusted = 1;
    out = NULL;
    links = NULL;
    n = 0;
    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(html, strlen(html), &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_NOT_NULL(strstr(out, "<input type=\"checkbox\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "id=\"m-ccc-toc-toggle\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "for=\"m-ccc-toc-toggle\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "checked"));
    TEST_ASSERT_NOT_NULL(strstr(out, "TOCINFO"));
    TEST_ASSERT_NULL(strstr(out, "type=\"text\""));
    TEST_ASSERT_NULL(strstr(out, "notype"));
    TEST_ASSERT_NULL(strstr(out, "SCRIPTSECRET"));
    TEST_ASSERT_NULL(strstr(out, "<script"));
    TEST_ASSERT_NULL(strstr(out, "<form"));
    TEST_ASSERT_NULL(strstr(out, "FORMBODY"));
    TEST_ASSERT_NULL(strstr(out, "m-inside"));
    pav_sanitize_result_free(out, links, n);
}

void test_sanitize_url_space(void) {
    PavSanitizeOpts opts = base_opts(0, NULL);
    char *out = NULL;
    char **links = NULL;
    size_t n = 0;
    int remote = 0;
    int ver = 0;
    const char *html =
        "<img src=\"https://assets.example.test/Service BC.png\" alt=\"logo\" height=\"108\">"
        "<a href=\"https://example.test/a b\">Go</a>"
        "<p style=\"background-image:url('https://assets.example.test/x y.png')\">z</p>"
        "<img src=\"https://example.test/a\tb.png\" alt=\"tab\">"
        "<img src=\"https://example.test/a\\b.png\" alt=\"slash\">";

    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(html, strlen(html), &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_EQUAL_INT(PAV_SANITIZER_VERSION, ver);
    TEST_ASSERT_EQUAL_INT(1, remote);
    TEST_ASSERT_NOT_NULL(strstr(out, PAV_SANITIZE_PIXEL));
    TEST_ASSERT_EQUAL_UINT(1, (unsigned)n);
    TEST_ASSERT_EQUAL_STRING("https://example.test/a%20b", links[0]);
    TEST_ASSERT_NULL(strstr(out, "Service BC.png"));
    TEST_ASSERT_NULL(strstr(out, "a\tb.png"));
    TEST_ASSERT_NULL(strstr(out, "a\\b.png"));
    pav_sanitize_result_free(out, links, n);

    opts.allow_remote = 1;
    out = NULL;
    links = NULL;
    n = 0;
    remote = 0;
    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(html, strlen(html), &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_NOT_NULL(strstr(out, "https://assets.example.test/Service%20BC.png"));
    TEST_ASSERT_NOT_NULL(strstr(out, "https://assets.example.test/x%20y.png"));
    TEST_ASSERT_NULL(strstr(out, "Service BC.png"));
    pav_sanitize_result_free(out, links, n);
}

void test_sanitize_compose(void) {
    PavSanitizeOpts opts = base_opts(0, NULL);
    char *out = NULL;
    char **links = NULL;
    size_t n = 0;
    int remote = 0;
    int ver = 0;
    const char *html =
        "<p class=\"keep\" id=\"here\"><a href=\"https://example.test/a\">A</a>"
        "<span class=\"se-math\" data-se-value=\"x^2\" data-se-type=\"katex\">x</span>"
        "<script>alert(1)</script></p>";

    opts.compose = 1;
    opts.pane_id = "compose";
    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(html, strlen(html), &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_NOT_NULL(strstr(out, "class=\"keep\""));
    TEST_ASSERT_NULL(strstr(out, "m-keep"));
    {
        char *styled = NULL;
        char **styled_links = NULL;
        size_t styled_n = 0;
        int styled_remote = 0;
        int styled_ver = 0;
        const char *css_html = "<style>.keep { color: red }</style><p class=\"keep\">A</p>";

        TEST_ASSERT_EQUAL_INT(0, pav_sanitize(css_html, strlen(css_html), &opts, &styled, &styled_links, &styled_n,
                                              &styled_remote, &styled_ver));
        TEST_ASSERT_NOT_NULL(strstr(styled, ".keep"));
        TEST_ASSERT_NULL(strstr(styled, ".m-keep"));
        TEST_ASSERT_NOT_NULL(strstr(styled, "class=\"keep\""));
        pav_sanitize_result_free(styled, styled_links, styled_n);
    }
    {
        char *doc = NULL;
        char **doc_links = NULL;
        size_t doc_n = 0;
        int doc_remote = 0;
        int doc_ver = 0;
        const char *letter =
            "<html><head><style>.keep { color: red }</style></head>"
            "<body bgcolor=\"#ffffff\"><table cellpadding=\"8\"><tr><td class=\"keep\">A</td></tr></table></body></html>";

        TEST_ASSERT_EQUAL_INT(0, pav_sanitize(letter, strlen(letter), &opts, &doc, &doc_links, &doc_n, &doc_remote, &doc_ver));
        TEST_ASSERT_NOT_NULL(strstr(doc, ".keep"));
        TEST_ASSERT_NULL(strstr(doc, ".m-keep"));
        TEST_ASSERT_NOT_NULL(strstr(doc, "bgcolor=\"#ffffff\""));
        TEST_ASSERT_NOT_NULL(strstr(doc, "cellpadding=\"8\""));
        TEST_ASSERT_NOT_NULL(strstr(doc, "class=\"keep\""));
        pav_sanitize_result_free(doc, doc_links, doc_n);
    }
    TEST_ASSERT_NOT_NULL(strstr(out, "id=\"here\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "href=\"https://example.test/a\""));
    TEST_ASSERT_NULL(strstr(out, "pav-link://"));
    TEST_ASSERT_NOT_NULL(strstr(out, "data-se-value=\"x^2\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "data-se-type=\"katex\""));
    TEST_ASSERT_NULL(strstr(out, "<script"));
    TEST_ASSERT_EQUAL_UINT(0, (unsigned)n);
    pav_sanitize_result_free(out, links, n);
}

void test_sanitize_selectors(void) {
    PavSanitizeOpts opts = base_opts(0, NULL);
    char *out = NULL;
    char **links = NULL;
    size_t n = 0;
    int remote = 0;
    int ver = 0;
    const char *html =
        "<style>div p.foo #bar { margin: 1px solid; color: red } .1bad { color: blue } "
        "p[id=foo]{color:green} li:nth-child(2){color:red}</style>"
        "<p class=\"Foo 1bad bar\" id=\"Foo\">z</p>";

    TEST_ASSERT_EQUAL_INT(0, pav_sanitize(html, strlen(html), &opts, &out, &links, &n, &remote, &ver));
    TEST_ASSERT_NOT_NULL(strstr(out, "div p.m-foo #m-bar{margin:1px solid;color:red}"));
    TEST_ASSERT_NOT_NULL(strstr(out, "p[id=foo]{color:green}"));
    TEST_ASSERT_NOT_NULL(strstr(out, "nth-child"));
    TEST_ASSERT_NULL(strstr(out, "1bad"));
    TEST_ASSERT_NULL(strstr(out, "color:blue"));
    TEST_ASSERT_NOT_NULL(strstr(out, "class=\"m-Foo m-bar\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "id=\"m-Foo\""));
    TEST_ASSERT_EQUAL_INT(0, output_ok(out));
    pav_sanitize_result_free(out, links, n);
}

void test_remote_substitute_embeds_images(void) {
    static const unsigned char png[] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    static const unsigned char gif[] = {'G', 'I', 'F', '8', '9', 'a'};
    static const char png_id[] = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    static const char gif_id[] = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
    const char *html =
        "<p>Read https://example.test/docs before the pictures.</p>"
        "<img src=\"https://images.example.test/a.png\">"
        "<img src=\"https://images.example.test/a.png/extra\">"
        "<img src=\"//cdn.example.test/b.gif?a=1&amp;b=2\">"
        "<div style='background:url(\"https://cdn.example.test/b.gif?a=1&amp;b=2\")'></div>"
        "<img src=\"https://eve:pw@evil.test/secret.png\">";
    PavRemoteImage images[2];
    char *out = NULL;
    int embedded = 0;

    memset(images, 0, sizeof(images));
    images[0].fetch_url = "https://images.example.test/a.png";
    images[0].bytes = png;
    images[0].len = sizeof(png);
    images[0].mime = "image/png";
    images[0].blob_id = png_id;
    images[1].fetch_url = "https://cdn.example.test/b.gif?a=1&b=2";
    images[1].bytes = gif;
    images[1].len = sizeof(gif);
    images[1].mime = "image/gif";
    images[1].blob_id = gif_id;
    TEST_ASSERT_EQUAL_INT(0, pav_remote_substitute("acct/a1", html, images, 2, &out, &embedded));
    TEST_ASSERT_NOT_NULL(out);
    TEST_ASSERT_EQUAL_INT(2, embedded);
    TEST_ASSERT_NOT_NULL(strstr(out, "https://example.test/docs"));
    TEST_ASSERT_NOT_NULL(strstr(out, "pav-blob://localhost/acct%2Fa1/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"));
    TEST_ASSERT_NOT_NULL(strstr(out, "pav-blob://localhost/acct%2Fa1/bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"));
    TEST_ASSERT_NULL(strstr(out, "data:image/png;base64,"));
    TEST_ASSERT_NOT_NULL(strstr(out, PAV_SANITIZE_PIXEL));
    TEST_ASSERT_NULL(strstr(out, "images.example.test"));
    TEST_ASSERT_NULL(strstr(out, "cdn.example.test"));
    TEST_ASSERT_NULL(strstr(out, "evil.test"));
    TEST_ASSERT_NULL(strstr(out, "/extra"));
    free(out);
}

void test_remote_substitute_limits(void) {
    static const unsigned char png[] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    static const char blob_id[] = "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc";
    char html[4096];
    char image_urls[17][64];
    PavRemoteImage images[17];
    PavRemoteImage many[501];
    char *many_html = NULL;
    char *urls = NULL;
    unsigned char *big = NULL;
    unsigned char *over = NULL;
    unsigned char *ten = NULL;
    char *out = NULL;
    int embedded = 0;
    size_t i;
    size_t n = 0;
    size_t many_n = 0;

    html[0] = '\0';
    memset(images, 0, sizeof(images));
    for (i = 0; i < 17; i++) {
        char tag[96];

        snprintf(image_urls[i], sizeof(image_urls[i]), "https://images.example.test/%zu.png", i);
        snprintf(tag, sizeof(tag), "<img src=\"%s\">", image_urls[i]);
        TEST_ASSERT_TRUE(n + strlen(tag) < sizeof(html));
        memcpy(html + n, tag, strlen(tag) + 1);
        n += strlen(tag);
        images[i].fetch_url = image_urls[i];
        images[i].bytes = png;
        images[i].len = sizeof(png);
        images[i].mime = "image/png";
        images[i].blob_id = blob_id;
    }
    TEST_ASSERT_EQUAL_INT(0, pav_remote_substitute("acct/a1", html, images, 17, &out, &embedded));
    TEST_ASSERT_NOT_NULL(out);
    TEST_ASSERT_EQUAL_INT(17, embedded);
    TEST_ASSERT_NULL(strstr(out, "images.example.test"));
    free(out);
    out = NULL;

    many_html = malloc(501 * 80 + 1);
    urls = malloc(501 * 64);
    TEST_ASSERT_NOT_NULL(many_html);
    TEST_ASSERT_NOT_NULL(urls);
    many_html[0] = '\0';
    memset(many, 0, sizeof(many));
    for (i = 0; i < 501; i++) {
        char tag[96];
        char *url = urls + i * 64;

        snprintf(url, 64, "https://images.example.test/m%zu.png", i);
        snprintf(tag, sizeof(tag), "<img src=\"%s\">", url);
        TEST_ASSERT_TRUE(many_n + strlen(tag) < 501 * 80 + 1);
        memcpy(many_html + many_n, tag, strlen(tag) + 1);
        many_n += strlen(tag);
        many[i].fetch_url = url;
        many[i].bytes = png;
        many[i].len = sizeof(png);
        many[i].mime = "image/png";
        many[i].blob_id = blob_id;
    }
    TEST_ASSERT_EQUAL_INT(0, pav_remote_substitute("acct/a1", many_html, many, 501, &out, &embedded));
    TEST_ASSERT_NOT_NULL(out);
    TEST_ASSERT_EQUAL_INT(500, embedded);
    TEST_ASSERT_NOT_NULL(strstr(out, PAV_SANITIZE_PIXEL));
    free(out);
    out = NULL;
    free(many_html);
    free(urls);

    big = malloc(1024 * 1024 + 16);
    TEST_ASSERT_NOT_NULL(big);
    memset(big, 0, 1024 * 1024 + 16);
    memcpy(big, png, sizeof(png));
    images[0].bytes = big;
    images[0].len = 1024 * 1024 + 16;
    images[0].blob_id = blob_id;
    TEST_ASSERT_EQUAL_INT(0, pav_remote_substitute("acct/a1", "<img src=\"https://images.example.test/0.png\">", images, 1, &out, &embedded));
    TEST_ASSERT_EQUAL_INT(1, embedded);
    TEST_ASSERT_NOT_NULL(strstr(out, "pav-blob://localhost/acct%2Fa1/cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc"));
    free(out);
    out = NULL;

    over = malloc(10 * 1024 * 1024 + 1);
    TEST_ASSERT_NOT_NULL(over);
    memset(over, 0, 10 * 1024 * 1024 + 1);
    memcpy(over, png, sizeof(png));
    images[0].bytes = over;
    images[0].len = 10 * 1024 * 1024 + 1;
    images[0].blob_id = blob_id;
    TEST_ASSERT_EQUAL_INT(0, pav_remote_substitute("acct/a1", "<img src=\"https://images.example.test/0.png\">", images, 1, &out, &embedded));
    TEST_ASSERT_EQUAL_INT(0, embedded);
    TEST_ASSERT_NOT_NULL(strstr(out, PAV_SANITIZE_PIXEL));
    free(out);
    out = NULL;

    ten = malloc(10 * 1024 * 1024);
    TEST_ASSERT_NOT_NULL(ten);
    memset(ten, 0, 10 * 1024 * 1024);
    memcpy(ten, png, sizeof(png));
    html[0] = '\0';
    n = 0;
    for (i = 0; i < 6; i++) {
        char tag[96];

        snprintf(image_urls[i], sizeof(image_urls[i]), "https://images.example.test/t%zu.png", i);
        snprintf(tag, sizeof(tag), "<img src=\"%s\">", image_urls[i]);
        TEST_ASSERT_TRUE(n + strlen(tag) < sizeof(html));
        memcpy(html + n, tag, strlen(tag) + 1);
        n += strlen(tag);
        images[i].fetch_url = image_urls[i];
        images[i].bytes = ten;
        images[i].len = 10 * 1024 * 1024;
        images[i].mime = "image/png";
        images[i].blob_id = blob_id;
    }
    TEST_ASSERT_EQUAL_INT(0, pav_remote_substitute("acct/a1", html, images, 6, &out, &embedded));
    TEST_ASSERT_NOT_NULL(out);
    TEST_ASSERT_EQUAL_INT(5, embedded);
    TEST_ASSERT_NOT_NULL(strstr(out, PAV_SANITIZE_PIXEL));
    free(out);
    free(big);
    free(over);
    free(ten);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_sanitize_links_and_remote);
    RUN_TEST(test_sanitize_newsletter);
    RUN_TEST(test_sanitize_hostile_dir);
    RUN_TEST(test_sanitize_huge);
    RUN_TEST(test_sanitize_extra_property);
    RUN_TEST(test_sanitize_dashboard);
    RUN_TEST(test_sanitize_svg_href_and_tip);
    RUN_TEST(test_sanitize_font_face);
    RUN_TEST(test_sanitize_css_filter);
    RUN_TEST(test_sanitize_lazy_paint);
    RUN_TEST(test_sanitize_anchor_text);
    RUN_TEST(test_sanitize_bad_pane);
    RUN_TEST(test_sanitize_trusted_checkbox);
    RUN_TEST(test_sanitize_url_space);
    RUN_TEST(test_sanitize_selectors);
    RUN_TEST(test_sanitize_compose);
    RUN_TEST(test_remote_substitute_embeds_images);
    RUN_TEST(test_remote_substitute_limits);
    return UNITY_END();
}
