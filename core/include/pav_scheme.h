#ifndef PAV_SCHEME_H
#define PAV_SCHEME_H

/* Scheme pool of 4. URI scheme reads run here, off the WebKit thread. */

int pav_scheme_start(void);
void pav_scheme_stop(void);

#endif
