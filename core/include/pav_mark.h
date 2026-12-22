#ifndef PAV_MARK_H
#define PAV_MARK_H

#include "dispatch.h"

#include <jansson.h>

/* The six row marks. Names do not start with $. */
int pav_mark_ok(const char *name);

/* New array of mark names that are on. Never NULL on success. */
json_t *pav_marks_array(const char *keywords_json);

/* Writes a keywords object with one mark set or cleared. Caller frees *out. */
int pav_mark_apply_text(const char *keywords_json, const char *mark, int on, char **out);

/* Server keywords, with the six local marks kept. Caller frees. */
char *pav_mark_merge_local(const char *server_json, const char *local_json);

int pav_cmd_mark_set(json_t *args, json_t **data, PavError *err);
int pav_cmd_mark_list(json_t *args, json_t **data, PavError *err);

#endif
