/* Host browser fetch for a challenged remote picture. Tests install a fake. */

#include "pav_body.h"
#include "pavillion.h"

#include <stddef.h>

static pav_browser_fetch_fn g_fetch;

void pav_browser_fetch_set(pav_browser_fetch_fn fn) {
    g_fetch = fn;
}

int pav_browser_fetch(const char *url, int timeout_ms, unsigned char **out, size_t *out_n, char *mime,
                      size_t mime_n) {
    if (out == NULL || out_n == NULL) {
        return -1;
    }
    *out = NULL;
    *out_n = 0;
    if (mime != NULL && mime_n > 0) {
        mime[0] = '\0';
    }
    if (g_fetch == NULL || url == NULL || url[0] == '\0') {
        return 1;
    }
    return g_fetch(url, timeout_ms, out, out_n, mime, mime_n);
}
