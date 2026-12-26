#ifndef PAV_HARNESS_H
#define PAV_HARNESS_H

#if defined(__APPLE__)
#define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L

#include "pav_activity.h"
#include "dispatch.h"
#include "pav_net.h"
#include "pav_jmap.h"
#include "pav_auth.h"
#include "account.h"
#include "pav_platform.h"
#include "pav_secret.h"
#include "pav_store.h"
#include "pav_cfg.h"
#include "pav_config.h"
#include "pav_db.h"
#include "pav_blob.h"
#include "pav_sync.h"
#include "pav_opqueue.h"
#include "pav_body.h"
#include "pav_text_stats.h"
#include "pav_fts.h"
#include "pav_mime.h"
#include "pav_query.h"
#include "pav_search.h"
#include "pavillion.h"
#include "pav_watchdog.h"
#include "logring.h"
#include "unity.h"
#include <jansson.h>
#include <sqlite3.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#ifndef _WIN32
#include <sys/file.h>
#endif
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "pav_compat.h"

#ifdef _WIN32
#define ASSERT_MODE(want, st) ((void)(st))
#else
#define ASSERT_MODE(want, st) TEST_ASSERT_EQUAL_INT((want), (int)((st).st_mode & 0777))
#endif

#define ALT_LINES 20
#define API_SLOTS 128
#define API_NAME_LEN 64

typedef struct PavillionStatus {
    char profile_name[256];
    char profile_id[64];
    char state[32];
    char error[512];
} PavillionStatus;

int pavillion_status(PavillionStatus *out);
int pavillion_prefs_get(PavShellPrefs *out);
int pavillion_prefs_apply(const PavShellPrefs *in, unsigned mask, char *err, size_t err_len);
int pavillion_icons_get(char **out, char *err, size_t err_len);
int pavillion_icons_apply(const char *json, char *err, size_t err_len);
int pavillion_kit_get(char *out, size_t out_len, char *err, size_t err_len);
int pavillion_kit_apply(const char *kit, char *err, size_t err_len);
int pavillion_ui_get(char **json_out, char *err, size_t err_len);
int pavillion_ui_set(const char *json, char *err, size_t err_len);
int usleep(unsigned int usec);

typedef struct JmapWait {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int done;
    int status;
} JmapWait;

struct NetDone {
    int hit;
    int status_code;
    size_t body_len;
};
typedef struct NetDone NetDone;

typedef struct BodySetJob {
    int64_t rowid;
    const char *old_body;
    const char *new_body;
} BodySetJob;

typedef struct CorpusJob {
    int n;
    int unique_at;
} CorpusJob;

struct AltArg {
    int id;
};

int fixture_email_hold(int hold);
int fixture_email_reset(void);
int fixture_proxy_cut(int cut);
extern int g_email_hold;
extern int g_proxy_cut;
#ifdef _WIN32
#define ASSERT_MODE(want, st) ((void)(st))
#else
#define ASSERT_MODE(want, st) TEST_ASSERT_EQUAL_INT((want), (int)((st).st_mode & 0777))
#endif
int pavillion_status(PavillionStatus *out);
int pavillion_prefs_get(PavShellPrefs *out);
int pavillion_prefs_apply(const PavShellPrefs *in, unsigned mask, char *err, size_t err_len);
int pavillion_icons_get(char **out, char *err, size_t err_len);
int pavillion_icons_apply(const char *json, char *err, size_t err_len);
int pavillion_kit_get(char *out, size_t out_len, char *err, size_t err_len);
int pavillion_kit_apply(const char *kit, char *err, size_t err_len);
int pavillion_ui_get(char **json_out, char *err, size_t err_len);
int pavillion_ui_set(const char *json, char *err, size_t err_len);
int usleep(unsigned int usec);
#define ALT_LINES 20
extern pthread_mutex_t g_turn_mu;
extern pthread_cond_t g_turn_cv;
extern int g_turn;
extern char g_log_path[64];
extern int g_saved_stderr;
extern char g_err_path[64];
void restore_stderr(void);
void capture_stderr(void);
int timestamp_ok(const char *s);
void open_log(void);
char *read_log(void);
void assert_one_line(const char *text, const char *tail);
void setUp(void);
extern char g_cfg_dir[80];
extern char g_extra_dir[80];
extern PavStore *g_test_store;
void rm_tree(const char *path);
const char *fixture_run_dir(void);
void fixture_run_file(char *out, size_t n, const char *name);
void clear_email_overlay(void);
void remove_cfg_dir(void);
void tearDown(void);
void make_slot(char *slot, size_t slot_len);
void *read_status(void *arg);
void *alt_log_thread(void *arg);
extern const char k_index[];
extern const char k_profile[];
extern const char k_default_index[];
extern const char k_default_profile[];
char *slurp(const char *path);
char *take_stderr(void);
int count_text(const char *haystack, const char *needle);
json_t *tail_lines(json_t *root);
const char *line_text(json_t *line);
int lines_have(json_t *lines, const char *text);
int lines_contain(json_t *lines, const char *text);
json_int_t seq_of(json_t *lines, const char *text);
void make_slot(char *slot, size_t slot_len);
void write_text(const char *path, const char *text);
void write_email_delta(const char *text);
void write_profile_logs(const char *path, const char *id, const char *name, const char *logs);
void write_profile(const char *path, const char *id, const char *name);
int tree_has_sqlite(const char *path);
void write_index(const char *path, const char *active, const char *profile_dir);
void profile_text(char *dst, size_t dst_len, const char *storage);
enum { PAV_STORE_TABLES = 29 };
int user_table_count(const char *path);
void *platform_thread_fn(void *arg);
json_t *call_reply(const char *cmd, const char *args);
void assert_call_error(json_t *root, const char *code, const char *fragment);
extern pthread_mutex_t g_ev_test_mu;
extern pthread_cond_t g_ev_test_cv;
struct LinesGot {
    int hit;
    char json[8192];
};
extern struct LinesGot g_lines_got;
void lines_test_cb(const char *name, const char *json, void *user);
struct EvGot {
    int hit;
    int on_core;
    int same_as_caller;
    char name[64];
    char json[128];
};
extern struct EvGot g_ev_got;
extern pthread_t g_ev_caller;
void ev_test_cb(const char *name, const char *json, void *user);
#define API_SLOTS 128
#define API_NAME_LEN 64
extern char g_api_real[API_SLOTS][API_NAME_LEN];
extern char g_api_plan[API_SLOTS][API_NAME_LEN];
extern int g_api_real_n;
extern int g_api_plan_n;
void rstrip(char *line);
int api_has(char names[][API_NAME_LEN], int count, const char *name);
void api_add(char names[][API_NAME_LEN], int *count, const char *name);
int api_name_cmp(const void *a, const void *b);
json_t *profile_window(void);
extern struct EvGot g_link_got;
void link_test_cb(const char *name, const char *json, void *user);
void assert_link_404(const char *req);
int64_t db_int(const char *path, const char *sql);
char *db_text_where(const char *needle);
int64_t db_count(const char *path, const char *needle);
char *db_text(const char *path);
void attach_db(char *path, size_t path_len);
void log_megabytes(int mb, const char *tag);
int line_with(const char *text, const char *needle, char *out, size_t out_len);
int count_in(const char *text, const char *needle);
void jmap_wait_done(PavJmapCtx *ctx, int status, const char *body, size_t body_len, const json_t *headers, void *user);
void scribble_stack(void);
void act_text(char *dst, size_t dst_len, int64_t id);
json_t *activity_rows(int history);
json_t *find_act(json_t *rows, const char *id);
json_t *find_kind(json_t *rows, const char *kind);
int user_version(const char *path);
int wait_hist_state(const char *id, const char *state);
struct ActEv {
    int n;
    char last[2048];
};
extern struct ActEv g_act_ev;
void act_ev_cb(const char *name, const char *json, void *user);
void wait_act_events(int want);
extern int g_seq[8];
extern int g_seq_n;
extern int g_batch_ids[8];
extern int g_batch_n;
extern int g_busy_calls;
extern int g_write_fail;
extern int g_read_fail;
extern int g_busy_hits;
void close_test_store(void);
PavStore *open_v1(const char *path);
int table_exists(const char *path, const char *name);
int scalar_int(const char *path, const char *sql);
int64_t scalar_i64(const char *path, const char *sql);
int journal_is_wal(const char *path);
void db_path_for_cfg(char *path, size_t n);
void account_state_text(const char *path, const char *id, char *out, size_t n);
#define SYNC_WAIT_STEPS 600
void explain_wait(const char *path, const char *id, int count, char *why, size_t why_n);
int wait_count(const char *path, const char *sql, int expect, const char *id, char *why, size_t why_n);
int wait_account_state(const char *path, const char *id, const char *state, char *why, size_t why_n);
int wait_attempts(const char *account_id, int expect, char *why, size_t why_n);
int wait_count_tries(const char *path, const char *sql, int expect, const char *id, char *why, size_t why_n, int tries);
void assert_ok(json_t *root);
json_t *find_sync_act(json_t *rows, const char *account_id);
json_t *find_sync_act_last(json_t *rows, const char *account_id);
void add_fixture_account(const char *id, const char *session_url, const char *ca);
void add_fixture_account_color(const char *id, const char *session_url, const char *ca, const char *color);
int seq_job(void *ctx, sqlite3 *db);
int note_batch_job(void *ctx, sqlite3 *db);
int insert_key_job(void *ctx, sqlite3 *db);
int fail_key_job(void *ctx, sqlite3 *db);
int put_n_job(void *ctx, sqlite3 *db);
void *read_loop(void *arg);
int busy_job(void *ctx, sqlite3 *db);
extern char g_sql_err[256];
int exec_sql_job(void *ctx, sqlite3 *db);
void write_private_text(const char *path, const char *text);
void expect_segments(char *out, size_t len, const char *root, const char *ra, const char *shard, const char *id);
void bind_slot_blobs(char *root, size_t len);
int using_has(json_t *root, const char *urn);
json_t *method_named(json_t *root, const char *name);
void assert_blank_figure(json_t *row, const char *name);
json_t *usage_row(json_t *data, const char *id);
int pav_posix_volume_free(const char *path, int64_t *out);
char *replace_once(const char *src, const char *from, const char *to);
int fk_job(void *ctx, sqlite3 *db);
int log_has(const char *needle);
void assert_ok(json_t *root);
int exec_sql(const char *path, const char *sql);
extern pthread_mutex_t g_net_test_mu;
extern pthread_cond_t g_net_test_cv;
void net_done_cb(PavReq *req, void *user);
void net_done_init(struct NetDone *done);
int64_t net_mono_ms(void);
int net_wait_done(struct NetDone *done, int timeout_sec);
int net_hit_count(const NetDone *dones, int n);
int net_wait_cap(NetDone *dones, int n, int want, int timeout_sec);
#define NET_CHECK(cond) \
    do { \
        if (!(cond)) { \
            pav_net_stop(); \
            TEST_FAIL_MESSAGE("net check failed: " #cond); \
        } \
    } while (0)
int net_get_once(const char *url, const char *ca, int expect_status, char **body_out, int timeout_sec);
int net_post_once(const char *url, const char *ca, const char *body, char **body_out, int timeout_sec);
extern int g_mbx_watch;
extern int g_mbx_hit;
extern char g_mbx_expect[80];
extern PavReq g_fix_req;
extern NetDone g_fix_done;
extern char g_fix_url[512];
extern char g_fix_ca[1024];
extern char g_fix_body[1024];
void mbx_event_cb(const char *name, const char *json, void *user);
void mbx_watch_begin(const char *account_id);
int mbx_watch_end(void);
json_t *node_by_id(json_t *nodes, const char *id);
int trace_count(const char *needle);
int wait_trace_more(const char *needle, int before);
int fixture_post(const char *url, const char *ca, const char *body);
int fixture_jmap_ok(const char *url, const char *ca, const char *body, const char *needle);
void scalar_text(const char *path, const char *sql, char *out, size_t n);
int exec_sql(const char *path, const char *sql);
void assert_bad_account_id(const char *cmd, const char *args);
void sync_slot(const char *id, int with_color, char *path, size_t path_n);
extern int g_msg_watch;
extern int g_msg_hits;
extern char g_msg_expect[80];
extern char g_msg_first[4096];
extern char g_msg_all[16384];
void msg_remember(const char *json);
int fixture_email_hold(int hold);
#ifdef _WIN32
#else
#endif
int fixture_email_reset(void);
#ifdef _WIN32
#else
#endif
int fixture_proxy_cut(int cut);
#ifdef _WIN32
#else
#endif
int fixture_proxy_q(const char *query);
#ifdef _WIN32
#else
#endif
int events_count(void);
void wait_push_live(const char *id);
void msg_event_cb(const char *name, const char *json, void *user);
void msg_watch_begin(const char *account_id);
int msg_watch_end(void);
void start_email_account(const char *id, const char *query, char *path, size_t path_n);
void remove_fixture_account(const char *id);
char *load_trace(void);
int collect_email_queries(int *pos, int *lim, int cap);
void assert_backfill_trace(void);
void assert_first_page_trace(void);
void assert_limit_trace(void);
void sync_one(const char *id);
void wait_typed_state(const char *path, const char *id, const char *type, const char *state);
void wait_queue_idle(const char *path, const char *id, char *got, size_t got_n);
void start_queue_account(const char *id, char *path, size_t path_n, char *got, size_t got_n);
int later_apply(sqlite3 *db, const char *ra_id, json_t *payload, json_t **undo_out);
int later_build(const char *jmap_account_id, const char *if_in_state, json_t *payload, json_t **method_calls);
int later_result(sqlite3 *db, const char *ra_id, json_t *payload, const json_t *response, int *meaningful);
void run_gate_script(const char *script_path, const char *out_path, const char *err_path);
void assert_message(json_t *messages, int index, const char *id, const char *from, const char *subject);
json_t *list_mailbox(const char *id);
int fixture_account_test(const char *path, json_t **data, PavError *err);
int fixture_port(void);
int run_discover(const char *email, json_t **data, PavError *err);
json_t *first_account(json_t *root);
int caps_has(json_t *acct, const char *word);
void start_core_db(void);
void stop_core_db(void);
json_t *query_lines(const char *args, json_t **root_out);
json_int_t line_seq(json_t *lines, size_t i);
void assert_mime_file(const char *path, const char *needle, int parts);
void seed_body_account(void);
void assert_term(const PavQuery *query, int index, int kind, int neg, const char *text);
void assert_fts(const char *text, const char *match_expect, const char *only_expect);
void assert_midnight(const char *zone, int year, int month, int day, int hour);
int set_body_job(void *ctx, sqlite3 *db);
int remove_then_see_job(void *ctx, sqlite3 *db);
int fts_count(const char *match);
void add_profile_account(const char *id, const char *number, const char *name);
int reply_total(json_t *root);
void assert_search_total(const char *args, int total);
void wait_rebuild(const char *id);
int under_valgrind(void);
#if defined(__linux__)
#endif
int seed_corpus_job(void *ctx, sqlite3 *db);
#ifndef _WIN32
int lock_profile_fd(void);
#endif

#endif
