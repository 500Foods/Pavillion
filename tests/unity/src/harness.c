/* Shared Unity helpers. Tests live in *_test.c. */
#include "harness.h"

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

#include "sanitize_test.h"

#include "icon_test.h"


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

#ifdef _WIN32
#include <windows.h>
#endif


#include "pav_compat.h"


int fixture_email_hold(int hold);

int fixture_email_reset(void);

int fixture_proxy_cut(int cut);

int g_email_hold;

int g_proxy_cut;


/* File modes are a no-op on Windows (G Lock), so mode checks are skipped there. */
#ifdef _WIN32
#define ASSERT_MODE(want, st) ((void)(st))
#else
#define ASSERT_MODE(want, st) TEST_ASSERT_EQUAL_INT((want), (int)((st).st_mode & 0777))
#endif


/* Removed from pavillion.h in G-8. The bodies stay so these tests still link. */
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


pthread_mutex_t g_turn_mu = PTHREAD_MUTEX_INITIALIZER;

pthread_cond_t g_turn_cv = PTHREAD_COND_INITIALIZER;

int g_turn;


char g_log_path[64];

int g_saved_stderr = -1;

char g_err_path[64];


/* A profile warn or error still copies to stderr when it is a terminal.
   Park that stream so those lines do not mix into Unity. */
void restore_stderr(void) {
    int err_fd;

    if (g_saved_stderr < 0) {
        return;
    }
    fflush(stderr);
    err_fd = fileno(stderr);
    if (err_fd >= 0) {
        dup2(g_saved_stderr, err_fd);
    }
    close(g_saved_stderr);
    g_saved_stderr = -1;
    if (g_err_path[0] != '\0') {
        unlink(g_err_path);
        g_err_path[0] = '\0';
    }
}


void capture_stderr(void) {
    char path[] = "/tmp/pav-err-XXXXXX";
    int fd;
    int err_fd;

    TEST_ASSERT_TRUE(g_saved_stderr < 0);
    fflush(stderr);
    fd = mkstemp(path);
    TEST_ASSERT_TRUE(fd >= 0);
    err_fd = fileno(stderr);
    g_saved_stderr = dup(err_fd);
    /* dup2 returns the new fd on POSIX but 0 on the Windows CRT; only -1 is failure. */
    if (g_saved_stderr < 0 || dup2(fd, err_fd) < 0) {
        char msg[160];
        int e = errno;

        snprintf(msg, sizeof(msg), "cannot capture stderr: %s failed: %s",
                 g_saved_stderr < 0 ? "dup" : "dup2", strerror(e));
        close(fd);
        if (g_saved_stderr >= 0) {
            close(g_saved_stderr);
            g_saved_stderr = -1;
        }
        unlink(path);
        TEST_FAIL_MESSAGE(msg);
    }
    TEST_ASSERT_EQUAL_INT(0, close(fd));
    TEST_ASSERT_TRUE(strlen(path) < sizeof(g_err_path));
    memcpy(g_err_path, path, strlen(path) + 1);
}


int timestamp_ok(const char *s) {
    static const char shape[] = "dddd-dd-ddTdd:dd:dd.dddZ";
    size_t i;

    if (strlen(s) < sizeof(shape) - 1) {
        return 0;
    }
    for (i = 0; shape[i] != '\0'; i++) {
        if (shape[i] == 'd') {
            if (s[i] < '0' || s[i] > '9') {
                return 0;
            }
        } else if (s[i] != shape[i]) {
            return 0;
        }
    }
    return 1;
}


void open_log(void) {
    char path[] = "/tmp/pav-log-XXXXXX";
    int fd = mkstemp(path);

    TEST_ASSERT_TRUE(fd >= 0);
    TEST_ASSERT_EQUAL_INT(0, close(fd));
    TEST_ASSERT_TRUE(strlen(path) < sizeof(g_log_path));
    memcpy(g_log_path, path, strlen(path) + 1);
    TEST_ASSERT_EQUAL_INT(0, pav_log_set_output(g_log_path));
    TEST_ASSERT_EQUAL_INT(0, pav_log_thread_start());
}


char *read_log(void) {
    FILE *f;
    long n;
    char *buf;
    size_t got;

    pav_log_thread_shutdown();
    TEST_ASSERT_EQUAL_INT(0, pav_log_set_output(NULL));
    f = fopen(g_log_path, "rb");
    TEST_ASSERT_NOT_NULL(f);
    TEST_ASSERT_EQUAL_INT(0, fseek(f, 0, SEEK_END));
    n = ftell(f);
    TEST_ASSERT_TRUE(n >= 0);
    rewind(f);
    buf = calloc((size_t)n + 1, 1);
    TEST_ASSERT_NOT_NULL(buf);
    got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    TEST_ASSERT_EQUAL_INT((int)n, (int)got);
    unlink(g_log_path);
    g_log_path[0] = '\0';
    return buf;
}


void assert_one_line(const char *text, const char *tail) {
    const char *nl = strchr(text, '\n');
    size_t tail_len = strlen(tail);

    TEST_ASSERT_NOT_NULL(nl);
    TEST_ASSERT_EQUAL_CHAR('\0', nl[1]);
    TEST_ASSERT_TRUE(timestamp_ok(text));
    TEST_ASSERT_EQUAL_UINT((unsigned)tail_len, (unsigned)(nl - (text + 24)));
    TEST_ASSERT_EQUAL_INT(0, memcmp(text + 24, tail, tail_len));
}


void setUp(void) {
    const PavPlatform *platform = pav_platform();

    if (platform == NULL || platform->name == NULL || strcmp(platform->name, "fake") != 0) {
        TEST_FAIL_MESSAGE("platform is not the fake");
    }
}


char g_cfg_dir[80];

char g_extra_dir[80];

PavStore *g_test_store;


void rm_tree(const char *path) {
    DIR *dir;
    struct dirent *ent;

    dir = opendir(path);
    if (dir == NULL) {
        unlink(path);
        return;
    }
    while ((ent = readdir(dir)) != NULL) {
        char child[512];
        struct stat st;

        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
        if (lstat(child, &st) == 0 && S_ISDIR(st.st_mode)) {
            rm_tree(child);
        } else {
            unlink(child);
        }
    }
    closedir(dir);
    rmdir(path);
}


const char *fixture_run_dir(void) {
    const char *dir = getenv("PAV_FIXTURE_RUN");

    if (dir != NULL && dir[0] != '\0') {
        return dir;
    }
    return "build/fixture-run";
}


void fixture_run_file(char *out, size_t n, const char *name) {
    int wrote = snprintf(out, n, "%s/%s", fixture_run_dir(), name);

    TEST_ASSERT_TRUE(wrote > 0 && wrote < (int)n);
}


void clear_email_overlay(void) {
    char path[512];

    fixture_run_file(path, sizeof(path), "email-delta.json");
    remove(path);
}


void remove_cfg_dir(void) {
    if (g_cfg_dir[0] != '\0') {
        rm_tree(g_cfg_dir);
        g_cfg_dir[0] = '\0';
    }
    if (g_extra_dir[0] != '\0') {
        rm_tree(g_extra_dir);
        g_extra_dir[0] = '\0';
    }
}


void tearDown(void) {
    /* These tests store a secret. The fake keyring is process-wide and capped. */
    pav_secret_delete("pavillion", "default/bpre");
    pav_secret_delete("pavillion", "default/bcid");
    pav_secret_delete("pavillion", "default/bload");
    pav_secret_delete("pavillion", "default/bhop");
    pav_secret_delete("pavillion", "default/qsrv");
    clear_email_overlay();
    {
        char fixture_path[512];

        fixture_run_file(fixture_path, sizeof(fixture_path), "push-fail");
        remove(fixture_path);
        fixture_run_file(fixture_path, sizeof(fixture_path), "push-drop");
        remove(fixture_path);
        fixture_run_file(fixture_path, sizeof(fixture_path), "push-state");
        remove(fixture_path);
    }
    if (g_email_hold) {
        g_email_hold = 0;
        (void)fixture_email_hold(0);
    }
    if (g_proxy_cut) {
        g_proxy_cut = 0;
        (void)fixture_proxy_cut(0);
    }
    pav_opqueue_set_hold_ms(0);
    unsetenv("PAVILLION_DEBUG");
    unsetenv("PAVILLION_SELFTEST");
    pav_platform_fake_reset();
    if (g_test_store != NULL) {
        pav_store_close(g_test_store);
        g_test_store = NULL;
    }
    pavillion_stop();
    pav_log_thread_shutdown();
    pav_log_set_output(NULL);
    pav_log_set_workdir(NULL);
    (void)pav_log_set_cap_mb(10);
    pav_logring_reset();
    pav_log_client_rate_reset();
    restore_stderr();
    if (g_log_path[0] != '\0') {
        unlink(g_log_path);
        g_log_path[0] = '\0';
    }
    remove_cfg_dir();
}


void make_slot(char *slot, size_t slot_len);


void *read_status(void *arg) {
    PavillionStatus *out = arg;

    if (pavillion_status(out) != 0) {
        out->state[0] = '\0';
    }
    return NULL;
}


void *alt_log_thread(void *arg) {
    int id = ((struct AltArg *)arg)->id;
    int i;

    for (i = 0; i < ALT_LINES; i++) {
        pthread_mutex_lock(&g_turn_mu);
        while (g_turn != id) {
            pthread_cond_wait(&g_turn_cv, &g_turn_mu);
        }
        pav_log("core", PAV_INFO, 2, "T%d-%02d", id, i);
        g_turn = 1 - id;
        pthread_cond_signal(&g_turn_cv);
        pthread_mutex_unlock(&g_turn_mu);
    }
    return NULL;
}


const char k_index[] =
    "{\n"
    "  \"kind\": \"pavillion-index\",\n"
    "  \"schema\": 1,\n"
    "  \"active\": \"default.json\",\n"
    "  \"profile_dir\": \"profiles\",\n"
    "  \"log_level\": \"info\",\n"
    "  \"editor\": \"andrew\"\n"
    "}";


const char k_profile[] =
    "{\n"
    "  \"kind\": \"pavillion-profile\",\n"
    "  \"schema\": 1,\n"
    "  \"id\": \"default\",\n"
    "  \"name\": \"Default\",\n"
    "  \"note\": \"keep-me\",\n"
    "  \"storage\": { \"engine\": \"sqlite\", \"path\": \"default.sqlite\" },\n"
    "  \"logs\": \"logs/default.log\",\n"
    "  \"blobs\": \"blobs/default\",\n"
    "  \"cache\": \"cache/default\",\n"
    "  \"accounts\": [],\n"
    "  \"preferences\": {\n"
    "    \"timezone\": \"America/Vancouver\",\n"
    "    \"week_start\": \"monday\",\n"
    "    \"time_format\": \"24h\",\n"
    "    \"theme\": \"system\",\n"
    "    \"density\": \"comfortable\",\n"
    "    \"zoom\": {\n"
    "      \"shell\": 1,\n"
    "      \"navButtons\": 1,\n"
    "      \"navBody\": 1,\n"
    "      \"mailList\": 1,\n"
    "      \"mailDetail\": 1\n"
    "    },\n"
    "    \"window\": {\n"
    "      \"maximized\": false,\n"
    "      \"width\": 1200,\n"
    "      \"height\": 800,\n"
    "      \"x\": null,\n"
    "      \"y\": null,\n"
    "      \"chrome\": \"system\"\n"
    "    }\n"
    "  }\n"
    "}";


const char k_default_index[] =
    "{\n"
    "  \"kind\": \"pavillion-index\",\n"
    "  \"schema\": 1,\n"
    "  \"active\": \"default.json\",\n"
    "  \"profile_dir\": \"profiles\",\n"
    "  \"log_level\": \"info\",\n"
    "  \"next_account_number\": 1\n"
    "}\n";


const char k_default_profile[] =
    "{\n"
    "  \"kind\": \"pavillion-profile\",\n"
    "  \"schema\": 1,\n"
    "  \"id\": \"default\",\n"
    "  \"name\": \"Default\",\n"
    "  \"storage\": {\n"
    "    \"engine\": \"sqlite\",\n"
    "    \"path\": \"default.sqlite\"\n"
    "  },\n"
    "  \"logs\": \"default.log.db\",\n"
    "  \"blobs\": \"blobs/default\",\n"
    "  \"cache\": \"cache/default\",\n"
    "  \"accounts\": [],\n"
    "  \"preferences\": {\n"
    "    \"timezone\": \"America/Vancouver\",\n"
    "    \"week_start\": \"monday\",\n"
    "    \"time_format\": \"24h\",\n"
    "    \"theme\": \"system\",\n"
    "    \"density\": \"comfortable\",\n"
    "    \"cache\": {\n"
    "      \"bodiesMb\": 2048,\n"
    "      \"blobsMb\": 4096,\n"
    "      \"listRows\": 10000,\n"
    "      \"inlineMb\": 2\n"
    "    },\n"
    "    \"mail\": {\n"
    "      \"cssExtra\": [],\n"
    "      \"remoteImageMb\": 10,\n"
    "      \"remoteImageCount\": 500,\n"
    "      \"remoteImagesMb\": 50,\n"
    "      \"remoteImageSec\": 8,\n"
    "      \"remoteImagesSec\": 20,\n"
    "      \"readingWpm\": 250,\n"
    "      \"markReadMs\": 1000,\n"
    "      \"composeFormat\": \"html\"\n"
    "    },\n"
    "    \"window\": {\n"
    "      \"maximized\": false,\n"
    "      \"width\": 1200,\n"
    "      \"height\": 800,\n"
    "      \"x\": null,\n"
    "      \"y\": null,\n"
    "      \"chrome\": \"system\"\n"
    "    },\n"
    "    \"ui\": {\n"
    "      \"zoom\": {\n"
    "        \"shell\": 1,\n"
    "        \"navButtons\": 1,\n"
    "        \"navBody\": 1,\n"
    "        \"mailList\": 1,\n"
    "        \"mailDetail\": 1,\n"
    "        \"mailWrapper\": 1,\n"
    "        \"mailPlain\": 1,\n"
    "        \"mailAttachments\": 1,\n"
    "        \"mailHeader\": 1,\n"
    "        \"mailSource\": 1,\n"
    "        \"composeHeader\": 1,\n"
    "        \"composeBody\": 1\n"
    "      },\n"
    "      \"nav\": { \"width\": 320, \"min\": 200, \"max\": 500 },\n"
    "      \"mail\": { \"split\": 0.5, \"min\": 0.25, \"max\": 0.75 },\n"
    "      \"contacts\": { \"split\": 0.5, \"min\": 0.25, \"max\": 0.75 },\n"
    "      \"files\": { \"split\": 0.5, \"min\": 0.25, \"max\": 0.75 },\n"
    "      \"fontawesome_kit\": \"4a6b47ce22\"\n"
    "    }\n"
    "  }\n"
    "}\n";


char *slurp(const char *path) {
    FILE *f = fopen(path, "rb");
    long n;
    char *buf;
    size_t got;

    TEST_ASSERT_NOT_NULL(f);
    TEST_ASSERT_EQUAL_INT(0, fseek(f, 0, SEEK_END));
    n = ftell(f);
    TEST_ASSERT_TRUE(n >= 0);
    rewind(f);
    buf = calloc((size_t)n + 1, 1);
    TEST_ASSERT_NOT_NULL(buf);
    got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    TEST_ASSERT_EQUAL_INT((int)n, (int)got);
    return buf;
}


char *take_stderr(void) {
    char *text;

    fflush(stderr);
    TEST_ASSERT_TRUE(g_err_path[0] != '\0');
    text = slurp(g_err_path);
    restore_stderr();
    return text;
}


int count_text(const char *haystack, const char *needle) {
    int count = 0;
    const char *p;
    size_t n;

    if (haystack == NULL || needle == NULL) {
        return 0;
    }
    n = strlen(needle);
    if (n == 0) {
        return 0;
    }
    p = haystack;
    while ((p = strstr(p, needle)) != NULL) {
        count++;
        p += n;
    }
    return count;
}


json_t *tail_lines(json_t *root) {
    json_t *lines = json_object_get(json_object_get(root, "data"), "lines");

    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    TEST_ASSERT_TRUE(json_is_array(lines));
    return lines;
}


const char *line_text(json_t *line) {
    return json_string_value(json_object_get(line, "text"));
}


int lines_have(json_t *lines, const char *text) {
    size_t i;

    for (i = 0; i < json_array_size(lines); i++) {
        const char *got = line_text(json_array_get(lines, i));

        if (got != NULL && strcmp(got, text) == 0) {
            return 1;
        }
    }
    return 0;
}


int lines_contain(json_t *lines, const char *text) {
    size_t i;

    for (i = 0; i < json_array_size(lines); i++) {
        const char *got = line_text(json_array_get(lines, i));

        if (got != NULL && text != NULL && strstr(got, text) != NULL) {
            return 1;
        }
    }
    return 0;
}


json_int_t seq_of(json_t *lines, const char *text) {
    size_t i;

    for (i = 0; i < json_array_size(lines); i++) {
        json_t *line = json_array_get(lines, i);
        const char *got = line_text(line);

        if (got != NULL && strcmp(got, text) == 0) {
            json_t *seq = json_object_get(line, "seq");

            TEST_ASSERT_TRUE(json_is_integer(seq));
            return json_integer_value(seq);
        }
    }
    TEST_FAIL_MESSAGE("line not found");
    return -1;
}


void make_slot(char *slot, size_t slot_len) {
    char templ[] = "/tmp/pav-cfg-XXXXXX";

    TEST_ASSERT_NOT_NULL(mkdtemp(templ));
    TEST_ASSERT_TRUE(strlen(templ) < slot_len);
    memcpy(slot, templ, strlen(templ) + 1);
}


void write_text(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");

    TEST_ASSERT_NOT_NULL(f);
    TEST_ASSERT_TRUE(fputs(text, f) >= 0);
    TEST_ASSERT_EQUAL_INT(0, fclose(f));
}


void write_email_delta(const char *text) {
    char path[512];
    char tmp[516];
    int n;

    fixture_run_file(path, sizeof(path), "email-delta.json");
    n = snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(tmp));
    write_text(tmp, text);
#ifdef _WIN32
    /* rename() will not replace an existing file on Windows. */
    TEST_ASSERT_TRUE(MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH));
#else
    TEST_ASSERT_EQUAL_INT(0, rename(tmp, path));
#endif
}


void write_profile_logs(const char *path, const char *id, const char *name, const char *logs) {
    FILE *f = fopen(path, "wb");

    TEST_ASSERT_NOT_NULL(f);
    TEST_ASSERT_TRUE(fprintf(f,
        "{\"kind\":\"pavillion-profile\",\"schema\":1,\"id\":\"%s\",\"name\":\"%s\","
        "\"storage\":{\"engine\":\"sqlite\",\"path\":\"default.sqlite\"},"
        "\"logs\":\"%s\",\"blobs\":\"blobs/default\",\"cache\":\"cache/default\","
        "\"accounts\":[],"
        "\"preferences\":{\"timezone\":\"America/Vancouver\",\"week_start\":\"monday\","
        "\"time_format\":\"24h\",\"theme\":\"system\",\"density\":\"comfortable\","
        "\"zoom\":{\"shell\":1},"
        "\"window\":{\"maximized\":false,\"width\":1200,\"height\":800,"
        "\"x\":null,\"y\":null,\"chrome\":\"system\"}}}",
        id, name, logs) > 0);
    TEST_ASSERT_EQUAL_INT(0, fclose(f));
}


void write_profile(const char *path, const char *id, const char *name) {
    write_profile_logs(path, id, name, "logs/default.log");
}


int tree_has_sqlite(const char *path) {
    DIR *dir;
    struct dirent *ent;
    size_t n = strlen(path);

    if (n >= 7 && strcmp(path + n - 7, ".sqlite") == 0) {
        return 1;
    }
    dir = opendir(path);
    if (dir == NULL) {
        return 0;
    }
    while ((ent = readdir(dir)) != NULL) {
        char child[512];
        int found;

        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
        found = tree_has_sqlite(child);
        if (found) {
            closedir(dir);
            return 1;
        }
    }
    closedir(dir);
    return 0;
}


void write_index(const char *path, const char *active, const char *profile_dir) {
    FILE *f = fopen(path, "wb");

    TEST_ASSERT_NOT_NULL(f);
    if (profile_dir == NULL) {
        TEST_ASSERT_TRUE(fprintf(f,
            "{\"kind\":\"pavillion-index\",\"schema\":1,\"active\":\"%s\",\"log_level\":\"info\"}",
            active) > 0);
    } else {
        TEST_ASSERT_TRUE(fprintf(f,
            "{\"kind\":\"pavillion-index\",\"schema\":1,\"active\":\"%s\","
            "\"profile_dir\":\"%s\",\"log_level\":\"info\"}",
            active, profile_dir) > 0);
    }
    TEST_ASSERT_EQUAL_INT(0, fclose(f));
}


void profile_text(char *dst, size_t dst_len, const char *storage) {
    int wrote = snprintf(dst, dst_len,
        "{\"kind\":\"pavillion-profile\",\"schema\":1,\"id\":\"default\",\"name\":\"Default\","
        "\"storage\":{%s},"
        "\"logs\":\"logs/default.log\",\"blobs\":\"blobs/default\",\"cache\":\"cache/default\","
        "\"accounts\":[],"
        "\"preferences\":{\"timezone\":\"America/Vancouver\",\"week_start\":\"monday\","
        "\"time_format\":\"24h\",\"theme\":\"system\",\"density\":\"comfortable\","
        "\"zoom\":{\"shell\":1},"
        "\"window\":{\"maximized\":false,\"width\":1200,\"height\":800,"
        "\"x\":null,\"y\":null,\"chrome\":\"system\"}}}",
        storage);

    TEST_ASSERT_TRUE(wrote > 0 && (size_t)wrote < dst_len);
}


int user_table_count(const char *path) {
    sqlite3 *db = NULL;
    sqlite3_stmt *stmt = NULL;
    int count = -1;

    if (sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        if (db != NULL) {
            sqlite3_close(db);
        }
        return -1;
    }
    if (sqlite3_prepare_v2(db,
            "SELECT count(*) FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%'",
            -1, &stmt, NULL) == SQLITE_OK &&
        sqlite3_step(stmt) == SQLITE_ROW) {
        count = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
    sqlite3_close(db);
    return count;
}


void *platform_thread_fn(void *arg) {
    int *flag = arg;

    *flag = 1;
    return NULL;
}


json_t *call_reply(const char *cmd, const char *args) {
    char *reply = NULL;
    json_error_t jerr;
    json_t *root;

    TEST_ASSERT_EQUAL_INT(0, pavillion_call(cmd, args, &reply));
    TEST_ASSERT_NOT_NULL(reply);
    root = json_loads(reply, 0, &jerr);
    pavillion_free(reply);
    TEST_ASSERT_NOT_NULL(root);
    TEST_ASSERT_TRUE(json_is_object(root));
    return root;
}


void assert_call_error(json_t *root, const char *code, const char *fragment) {
    json_t *error = json_object_get(root, "error");
    const char *message;

    TEST_ASSERT_TRUE(json_is_false(json_object_get(root, "ok")));
    TEST_ASSERT_NULL(json_object_get(root, "data"));
    TEST_ASSERT_TRUE(json_is_object(error));
    TEST_ASSERT_EQUAL_STRING(code, json_string_value(json_object_get(error, "code")));
    message = json_string_value(json_object_get(error, "message"));
    TEST_ASSERT_NOT_NULL(message);
    if (fragment != NULL) {
        TEST_ASSERT_NOT_NULL(strstr(message, fragment));
    }
    TEST_ASSERT_TRUE(json_is_false(json_object_get(error, "retryable")));
}


pthread_mutex_t g_ev_test_mu = PTHREAD_MUTEX_INITIALIZER;

pthread_cond_t g_ev_test_cv = PTHREAD_COND_INITIALIZER;


struct LinesGot g_lines_got;


void lines_test_cb(const char *name, const char *json, void *user) {
    struct LinesGot *got = user;

    if (name == NULL || strcmp(name, "log.lines") != 0 || json == NULL) {
        return;
    }
    if (strstr(json, "batch-a-h1") == NULL || strstr(json, "batch-b-h1") == NULL) {
        return;
    }
    pthread_mutex_lock(&g_ev_test_mu);
    got->hit = 1;
    snprintf(got->json, sizeof(got->json), "%s", json);
    pthread_cond_signal(&g_ev_test_cv);
    pthread_mutex_unlock(&g_ev_test_mu);
}


struct EvGot g_ev_got;

pthread_t g_ev_caller;


void ev_test_cb(const char *name, const char *json, void *user) {
    struct EvGot *got = user;

    /* Boot also emits log.lines. Recording that name would replace the
       core.state sample this test is waiting on. */
    if (name == NULL || strcmp(name, "core.state") != 0) {
        return;
    }
    pthread_mutex_lock(&g_ev_test_mu);
    got->hit = 1;
    got->on_core = pav_on_core_thread();
    got->same_as_caller = pthread_equal(pthread_self(), g_ev_caller);
    snprintf(got->name, sizeof(got->name), "%s", name != NULL ? name : "");
    snprintf(got->json, sizeof(got->json), "%s", json != NULL ? json : "");
    pthread_cond_signal(&g_ev_test_cv);
    pthread_mutex_unlock(&g_ev_test_mu);
}


#define API_SLOTS 128

#define API_NAME_LEN 64


char g_api_real[API_SLOTS][API_NAME_LEN];

char g_api_plan[API_SLOTS][API_NAME_LEN];

int g_api_real_n;

int g_api_plan_n;


void rstrip(char *line) {
    size_t n = strlen(line);

    while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r' || line[n - 1] == ' ' ||
                     line[n - 1] == '\t')) {
        line[--n] = '\0';
    }
}


int api_has(char names[][API_NAME_LEN], int count, const char *name) {
    int i;

    for (i = 0; i < count; i++) {
        if (strcmp(names[i], name) == 0) {
            return 1;
        }
    }
    return 0;
}


void api_add(char names[][API_NAME_LEN], int *count, const char *name) {
    TEST_ASSERT_TRUE(*count < API_SLOTS);
    TEST_ASSERT_TRUE(strlen(name) < API_NAME_LEN);
    TEST_ASSERT_TRUE(name[0] != '\0');
    TEST_ASSERT_FALSE(api_has(names, *count, name));
    memcpy(names[*count], name, strlen(name) + 1);
    (*count)++;
}


int api_name_cmp(const void *a, const void *b) {
    return strcmp(a, b);
}


json_t *profile_window(void) {
    char path[160];
    json_error_t jerr;
    json_t *root;
    json_t *window;

    snprintf(path, sizeof(path), "%s/profiles/default.json", g_cfg_dir);
    root = json_load_file(path, 0, &jerr);
    TEST_ASSERT_NOT_NULL(root);
    window = json_object_get(json_object_get(root, "preferences"), "window");
    TEST_ASSERT_TRUE(json_is_object(window));
    json_incref(window);
    json_decref(root);
    return window;
}


struct EvGot g_link_got;


void link_test_cb(const char *name, const char *json, void *user) {
    struct EvGot *got = user;

    if (name == NULL || strcmp(name, "link.clicked") != 0) {
        return;
    }
    pthread_mutex_lock(&g_ev_test_mu);
    got->hit = 1;
    snprintf(got->name, sizeof(got->name), "%s", name);
    snprintf(got->json, sizeof(got->json), "%s", json != NULL ? json : "");
    pthread_cond_signal(&g_ev_test_cv);
    pthread_mutex_unlock(&g_ev_test_mu);
}


void assert_link_404(const char *req) {
    PavBytes out;

    memset(&g_link_got, 0, sizeof(g_link_got));
    memset(&out, 0, sizeof(out));
    TEST_ASSERT_EQUAL_INT(0, pav_protocol(req, &out));
    TEST_ASSERT_EQUAL_INT(404, out.status);
    pavillion_free(out.headers_json);
    pavillion_free(out.body);
    usleep(50000);
    TEST_ASSERT_EQUAL_INT(0, g_link_got.hit);
}


/* H-4 commit 2: log.db. */
int64_t db_int(const char *path, const char *sql) {
    sqlite3 *db = NULL;
    sqlite3_stmt *stmt = NULL;
    int64_t v = -1;

    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, NULL));
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_prepare_v2(db, sql, -1, &stmt, NULL));
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        v = sqlite3_column_int64(stmt, 0);
    }
    sqlite3_finalize(stmt);
    sqlite3_close(db);
    return v;
}


char *db_text_where(const char *needle) {
    char sql[256];

    snprintf(sql, sizeof(sql), "SELECT count(*) FROM log WHERE text LIKE '%%%s%%'", needle);
    return strdup(sql);
}


int64_t db_count(const char *path, const char *needle) {
    char *sql = db_text_where(needle);
    int64_t n = db_int(path, sql);

    free(sql);
    return n;
}


/* Every row as "subsystem  text\n", oldest first. Caller frees. */
char *db_text(const char *path) {
    sqlite3 *db = NULL;
    sqlite3_stmt *stmt = NULL;
    size_t len = 0;
    char *out = calloc(1, 1);

    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, NULL));
    TEST_ASSERT_EQUAL_INT(SQLITE_OK,
                          sqlite3_prepare_v2(db, "SELECT subsystem, text FROM log ORDER BY seq", -1, &stmt, NULL));
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const char *sub = (const char *)sqlite3_column_text(stmt, 0);
        const char *txt = (const char *)sqlite3_column_text(stmt, 1);
        size_t add = strlen(sub) + strlen(txt) + 4;

        out = realloc(out, len + add);
        TEST_ASSERT_NOT_NULL(out);
        len += (size_t)snprintf(out + len, add, "%s  %s\n", sub, txt);
    }
    sqlite3_finalize(stmt);
    sqlite3_close(db);
    return out;
}


void attach_db(char *path, size_t path_len) {
    TEST_ASSERT_EQUAL_INT(0, pav_log_set_workdir(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pav_log_thread_start());
    TEST_ASSERT_TRUE(snprintf(path, path_len, "%s/default.log.db", g_cfg_dir) < (int)path_len);
    TEST_ASSERT_EQUAL_INT(0, pav_log_attach_profile(path));
}


void log_megabytes(int mb, const char *tag) {
    char line[1001];
    int i;

    memset(line, 'x', 1000);
    line[1000] = '\0';
    for (i = 0; i < mb * 1024; i++) {
        pav_log("core", PAV_INFO, 3, "%s-%d %s", tag, i, line);
    }
}


int line_with(const char *text, const char *needle, char *out, size_t out_len) {
    const char *hit;
    const char *start;
    const char *end;
    size_t n;

    if (text == NULL || needle == NULL) {
        return -1;
    }
    hit = strstr(text, needle);
    if (hit == NULL) {
        return -1;
    }
    start = hit;
    while (start > text && start[-1] != '\n') {
        start--;
    }
    end = strchr(hit, '\n');
    n = end == NULL ? strlen(start) : (size_t)(end - start) + 1;
    if (n >= out_len) {
        return -1;
    }
    memcpy(out, start, n);
    out[n] = '\0';
    return 0;
}


int count_in(const char *text, const char *needle) {
    int n = 0;
    const char *at;

    for (at = strstr(text, needle); at != NULL; at = strstr(at + 1, needle)) {
        n++;
    }
    return n;
}


void jmap_wait_done(PavJmapCtx *ctx, int status, const char *body, size_t body_len,
                           const json_t *headers, void *user) {
    JmapWait *w = user;

    (void)ctx;
    (void)body;
    (void)body_len;
    (void)headers;
    pthread_mutex_lock(&w->mu);
    w->done = 1;
    w->status = status;
    pthread_cond_broadcast(&w->cv);
    pthread_mutex_unlock(&w->mu);
}


void scribble_stack(void) {
    volatile char junk[8192];
    size_t i;

    for (i = 0; i < sizeof(junk); i++) {
        junk[i] = 'x';
    }
}


void act_text(char *dst, size_t dst_len, int64_t id) {
    snprintf(dst, dst_len, "act-%lld", (long long)id);
}


json_t *activity_rows(int history) {
    json_t *root = call_reply("activity.list", history ? "{\"includeHistory\":true}" : "{}");
    json_t *rows;

    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    rows = json_object_get(json_object_get(root, "data"), "activities");
    TEST_ASSERT_TRUE(json_is_array(rows));
    json_incref(rows);
    json_decref(root);
    return rows;
}


json_t *find_act(json_t *rows, const char *id) {
    size_t i;

    for (i = 0; i < json_array_size(rows); i++) {
        json_t *item = json_array_get(rows, i);
        const char *got = json_string_value(json_object_get(item, "id"));

        if (got != NULL && strcmp(got, id) == 0) {
            return item;
        }
    }
    return NULL;
}


json_t *find_kind(json_t *rows, const char *kind) {
    size_t i;

    for (i = 0; i < json_array_size(rows); i++) {
        json_t *item = json_array_get(rows, i);
        const char *got = json_string_value(json_object_get(item, "kind"));

        if (got != NULL && strcmp(got, kind) == 0) {
            return item;
        }
    }
    return NULL;
}


int user_version(const char *path) {
    sqlite3 *db = NULL;
    sqlite3_stmt *stmt = NULL;
    int version = -1;

    if (sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        if (db != NULL) {
            sqlite3_close(db);
        }
        return -1;
    }
    if (sqlite3_prepare_v2(db, "PRAGMA user_version", -1, &stmt, NULL) == SQLITE_OK &&
        sqlite3_step(stmt) == SQLITE_ROW) {
        version = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
    sqlite3_close(db);
    return version;
}


int wait_hist_state(const char *id, const char *state) {
    int i;

    for (i = 0; i < 50; i++) {
        json_t *rows = activity_rows(1);
        json_t *item = find_act(rows, id);
        const char *got = item != NULL ? json_string_value(json_object_get(item, "state")) : NULL;
        int match = got != NULL && strcmp(got, state) == 0;

        json_decref(rows);
        if (match) {
            return 1;
        }
        usleep(20000);
    }
    return 0;
}


struct ActEv g_act_ev;


void act_ev_cb(const char *name, const char *json, void *user) {
    struct ActEv *got = user;

    if (name == NULL || strcmp(name, "activity.changed") != 0 || json == NULL) {
        return;
    }
    pthread_mutex_lock(&g_ev_test_mu);
    got->n++;
    snprintf(got->last, sizeof(got->last), "%s", json);
    pthread_cond_signal(&g_ev_test_cv);
    pthread_mutex_unlock(&g_ev_test_mu);
}


void wait_act_events(int want) {
    struct timespec ts;
    int rc;

    pthread_mutex_lock(&g_ev_test_mu);
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += 2;
    while (g_act_ev.n < want) {
        rc = pthread_cond_timedwait(&g_ev_test_cv, &g_ev_test_mu, &ts);
        if (rc != 0) {
            break;
        }
    }
    pthread_mutex_unlock(&g_ev_test_mu);
}


int g_seq[8];

int g_seq_n;

int g_batch_ids[8];

int g_batch_n;

int g_busy_calls;

int g_write_fail;

int g_read_fail;

int g_busy_hits;


void close_test_store(void) {
    if (g_test_store != NULL) {
        pav_store_close(g_test_store);
        g_test_store = NULL;
    }
}


PavStore *open_v1(const char *path) {
    char err[256];
    PavStore *store = NULL;

    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_store_open(&store, "sqlite", path, err, sizeof(err)), err);
    g_test_store = store;
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_store_migrate(store, err, sizeof(err)), err);
    return store;
}


int table_exists(const char *path, const char *name) {
    sqlite3 *db = NULL;
    sqlite3_stmt *stmt = NULL;
    int found = 0;

    if (sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        if (db != NULL) {
            sqlite3_close(db);
        }
        return 0;
    }
    if (sqlite3_prepare_v2(db, "SELECT 1 FROM sqlite_master WHERE type='table' AND name=?", -1, &stmt, NULL) ==
            SQLITE_OK &&
        sqlite3_bind_text(stmt, 1, name, -1, SQLITE_TRANSIENT) == SQLITE_OK && sqlite3_step(stmt) == SQLITE_ROW) {
        found = 1;
    }
    sqlite3_finalize(stmt);
    sqlite3_close(db);
    return found;
}


int scalar_int(const char *path, const char *sql) {
    sqlite3 *db = NULL;
    sqlite3_stmt *stmt = NULL;
    int value = -1;

    if (sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        if (db != NULL) {
            sqlite3_close(db);
        }
        return -1;
    }
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK && sqlite3_step(stmt) == SQLITE_ROW) {
        value = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
    sqlite3_close(db);
    return value;
}


int64_t scalar_i64(const char *path, const char *sql) {
    sqlite3 *db = NULL;
    sqlite3_stmt *stmt = NULL;
    int64_t value = 0;

    if (sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        if (db != NULL) {
            sqlite3_close(db);
        }
        return 0;
    }
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK && sqlite3_step(stmt) == SQLITE_ROW) {
        value = sqlite3_column_int64(stmt, 0);
    }
    sqlite3_finalize(stmt);
    sqlite3_close(db);
    return value;
}


int journal_is_wal(const char *path) {
    sqlite3 *db = NULL;
    sqlite3_stmt *stmt = NULL;
    int wal = 0;

    if (sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        if (db != NULL) {
            sqlite3_close(db);
        }
        return 0;
    }
    if (sqlite3_prepare_v2(db, "PRAGMA journal_mode", -1, &stmt, NULL) == SQLITE_OK &&
        sqlite3_step(stmt) == SQLITE_ROW) {
        const char *mode = (const char *)sqlite3_column_text(stmt, 0);
        wal = mode != NULL && strcmp(mode, "wal") == 0;
    }
    sqlite3_finalize(stmt);
    sqlite3_close(db);
    return wal;
}


void db_path_for_cfg(char *path, size_t n) {
    snprintf(path, n, "%s/default.sqlite", g_cfg_dir);
}


void account_state_text(const char *path, const char *id, char *out, size_t n) {
    char sql[320];
    sqlite3 *db = NULL;
    sqlite3_stmt *stmt = NULL;

    snprintf(out, n, "(unread)");
    snprintf(sql, sizeof(sql),
             "SELECT state, session_state, last_error, "
             "CASE WHEN session_json IS NULL THEN -1 ELSE length(session_json) END "
             "FROM account_state WHERE account_id='%s'",
             id);
    if (sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        snprintf(out, n, "(no db)");
        if (db != NULL) {
            sqlite3_close(db);
        }
        return;
    }
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK && sqlite3_step(stmt) == SQLITE_ROW) {
        const char *state = (const char *)sqlite3_column_text(stmt, 0);
        const char *session = (const char *)sqlite3_column_text(stmt, 1);
        const char *err = (const char *)sqlite3_column_text(stmt, 2);

        snprintf(out, n, "state=%s session=%s err=%s json=%d", state != NULL ? state : "(null)",
                 session != NULL ? session : "(null)", err != NULL ? err : "(null)", sqlite3_column_int(stmt, 3));
    } else {
        snprintf(out, n, "(no row)");
    }
    sqlite3_finalize(stmt);
    sqlite3_close(db);
}


/* 50 ms steps. Eight seconds is enough on Linux and macOS. On the Windows
   runner a cap of 2 turns one mailbox list plus a short last email page into
   more round trips than that. The account was still syncing, with no error.
   The 2,000-message walk on that runner finishes in about 13 seconds. Thirty
   seconds still ends before a hung transfer's 60 second timeout. */
#define SYNC_WAIT_STEPS 600


static void dump_fixture_file(const char *label, const char *path) {
    FILE *f;
    char line[512];

    f = fopen(path, "rb");
    if (f == NULL) {
        printf("fixture %s: (missing) %s\n", label, path);
        return;
    }
    printf("fixture %s: %s\n", label, path);
    while (fgets(line, sizeof(line), f) != NULL) {
        fputs(line, stdout);
        if (line[0] != '\0' && line[strlen(line) - 1] != '\n') {
            putchar('\n');
        }
    }
    fclose(f);
}

static void dump_fixture_wait(void) {
    char path[512];
    const char *run = fixture_run_dir();
    const char *slash;
    const char *id;
    FILE *f;
    char line[512];

    fixture_run_file(path, sizeof(path), "events.count");
    dump_fixture_file("events.count", path);
    fixture_run_file(path, sizeof(path), "access.log");
    dump_fixture_file("access.log", path);

    slash = strrchr(run, '/');
    if (slash == NULL) {
        slash = strrchr(run, '\\');
    }
    id = slash != NULL ? slash + 1 : run;
    f = fopen("build/fixture-access.log", "rb");
    if (f == NULL) {
        printf("fixture access: (missing) build/fixture-access.log\n");
        return;
    }
    printf("fixture access for %s:\n", id);
    while (fgets(line, sizeof(line), f) != NULL) {
        if (strstr(line, id) != NULL) {
            fputs(line, stdout);
        }
    }
    fclose(f);
}

void explain_wait(const char *path, const char *id, int count, char *why, size_t why_n) {
    char state[160];

    if (why == NULL || why_n == 0) {
        return;
    }
    account_state_text(path, id, state, sizeof(state));
    snprintf(why, why_n, "count=%d %s", count, state);
    dump_fixture_wait();
}


int wait_count(const char *path, const char *sql, int expect, const char *id, char *why, size_t why_n) {
    int i;
    int last = -1;

    for (i = 0; i < SYNC_WAIT_STEPS; i++) {
        last = scalar_int(path, sql);
        if (last == expect) {
            return 0;
        }
        usleep(50000);
    }
    explain_wait(path, id, last, why, why_n);
    return -1;
}


int wait_account_state(const char *path, const char *id, const char *state, char *why, size_t why_n) {
    char sql[192];

    snprintf(sql, sizeof(sql),
             "SELECT count(*) FROM account_state WHERE account_id='%s' AND state='%s'", id, state);
    return wait_count(path, sql, 1, id, why, why_n);
}


/* sync.now returns when the request is accepted. The attempt count moves
   on the sync thread, so a queued call is not visible yet. */
int wait_attempts(const char *account_id, int expect, char *why, size_t why_n) {
    int i;
    int last = -1;

    for (i = 0; i < SYNC_WAIT_STEPS; i++) {
        last = pav_sync_attempt_count(account_id);
        if (last == expect) {
            return 0;
        }
        usleep(50000);
    }
    if (why != NULL && why_n > 0) {
        snprintf(why, why_n, "attempts=%d expected=%d account=%s", last, expect,
                 account_id != NULL ? account_id : "");
    }
    return -1;
}


int wait_count_tries(const char *path, const char *sql, int expect, const char *id, char *why, size_t why_n,
                            int tries) {
    int i;
    int last = -1;

    for (i = 0; i < tries; i++) {
        last = scalar_int(path, sql);
        if (last == expect) {
            return 0;
        }
        usleep(50000);
    }
    explain_wait(path, id, last, why, why_n);
    return -1;
}


void assert_ok(json_t *root);


json_t *find_sync_act(json_t *rows, const char *account_id) {
    size_t i;

    for (i = 0; i < json_array_size(rows); i++) {
        json_t *item = json_array_get(rows, i);
        const char *kind = json_string_value(json_object_get(item, "kind"));
        const char *acct = json_string_value(json_object_get(item, "accountId"));

        if (kind != NULL && acct != NULL && strcmp(kind, "sync.mail") == 0 && strcmp(acct, account_id) == 0) {
            return item;
        }
    }
    return NULL;
}


/* activity.list orders by id. A later sync.now is the last matching row. */
json_t *find_sync_act_last(json_t *rows, const char *account_id) {
    size_t i;
    json_t *found = NULL;

    for (i = 0; i < json_array_size(rows); i++) {
        json_t *item = json_array_get(rows, i);
        const char *kind = json_string_value(json_object_get(item, "kind"));
        const char *acct = json_string_value(json_object_get(item, "accountId"));

        if (kind != NULL && acct != NULL && strcmp(kind, "sync.mail") == 0 && strcmp(acct, account_id) == 0) {
            found = item;
        }
    }
    return found;
}


void add_fixture_account(const char *id, const char *session_url, const char *ca) {
    char body[2048];
    json_t *root;

    snprintf(body, sizeof(body),
             "{\"kind\":\"jmap\",\"sessionUrl\":\"%s\",\"username\":\"u\",\"secret\":\"Zq9-sync-pw\","
             "\"id\":\"%s\",\"name\":\"Box\",\"caFile\":\"%s\",\"fetchBodies\":\"none\"}",
             session_url, id, ca);
    root = call_reply("account.add", body);
    assert_ok(root);
    json_decref(root);
}


void add_fixture_account_color(const char *id, const char *session_url, const char *ca, const char *color) {
    char body[2048];
    json_t *root;
    int n;

    n = snprintf(body, sizeof(body),
                 "{\"kind\":\"jmap\",\"sessionUrl\":\"%s\",\"username\":\"u\",\"secret\":\"Zq9-sync-pw\","
                 "\"id\":\"%s\",\"name\":\"Box\",\"caFile\":\"%s\",\"color\":\"%s\",\"fetchBodies\":\"none\"}",
                 session_url, id, ca, color);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(body));
    root = call_reply("account.add", body);
    assert_ok(root);
    json_decref(root);
}


int seq_job(void *ctx, sqlite3 *db) {
    (void)db;
    g_seq[g_seq_n++] = *(int *)ctx;
    return 0;
}


int note_batch_job(void *ctx, sqlite3 *db) {
    int fail = ctx != NULL && *(int *)ctx;

    (void)db;
    if (g_batch_n < (int)(sizeof(g_batch_ids) / sizeof(g_batch_ids[0]))) {
        g_batch_ids[g_batch_n++] = pav_db_writer_batch();
    }
    return fail ? 1 : 0;
}


int insert_key_job(void *ctx, sqlite3 *db) {
    const char *key = ctx;
    sqlite3_stmt *stmt = NULL;
    int rc;

    if (g_batch_n < (int)(sizeof(g_batch_ids) / sizeof(g_batch_ids[0]))) {
        g_batch_ids[g_batch_n++] = pav_db_writer_batch();
    }
    if (pav_db_prepare(db, "kvins", "INSERT INTO kv(key,value) VALUES(?, '1')", &stmt) != 0) {
        return -1;
    }
    if (pav_db_bind_text(stmt, 1, key) != 0) {
        return -1;
    }
    rc = pav_db_step(stmt);
    return rc == SQLITE_DONE ? 0 : (rc == SQLITE_BUSY ? SQLITE_BUSY : -1);
}


int fail_key_job(void *ctx, sqlite3 *db) {
    (void)ctx;
    (void)db;
    if (g_batch_n < (int)(sizeof(g_batch_ids) / sizeof(g_batch_ids[0]))) {
        g_batch_ids[g_batch_n++] = pav_db_writer_batch();
    }
    return 1;
}


int put_n_job(void *ctx, sqlite3 *db) {
    int n = *(int *)ctx;
    char key[32];
    sqlite3_stmt *stmt = NULL;
    int rc;

    snprintf(key, sizeof(key), "w%d", n);
    if (pav_db_prepare(db, "wput", "INSERT INTO kv(key,value) VALUES(?, '1')", &stmt) != 0) {
        __sync_fetch_and_add(&g_write_fail, 1);
        return -1;
    }
    if (pav_db_bind_text(stmt, 1, key) != 0) {
        __sync_fetch_and_add(&g_write_fail, 1);
        return -1;
    }
    rc = pav_db_step(stmt);
    if (rc == SQLITE_BUSY) {
        __sync_fetch_and_add(&g_busy_hits, 1);
        return SQLITE_BUSY;
    }
    if (rc != SQLITE_DONE) {
        __sync_fetch_and_add(&g_write_fail, 1);
        return -1;
    }
    return 0;
}


void *read_loop(void *arg) {
    int i;

    (void)arg;
    for (i = 0; i < 2000; i++) {
        PavDbRead *read = NULL;
        sqlite3_stmt *stmt = NULL;

        if (pav_db_read_begin(&read) != 0) {
            __sync_fetch_and_add(&g_read_fail, 1);
            continue;
        }
        if (pav_db_prepare(pav_db_read_handle(read), "kvcnt", "SELECT count(*) FROM kv", &stmt) != 0 ||
            pav_db_step(stmt) != SQLITE_ROW) {
            __sync_fetch_and_add(&g_read_fail, 1);
        }
        pav_db_read_end(read);
    }
    return NULL;
}


int busy_job(void *ctx, sqlite3 *db) {
    (void)ctx;
    (void)db;
    g_busy_calls++;
    return SQLITE_BUSY;
}


char g_sql_err[256];


int exec_sql_job(void *ctx, sqlite3 *db) {
    char *errmsg = NULL;
    int rc = sqlite3_exec(db, ctx, NULL, NULL, &errmsg);

    g_sql_err[0] = '\0';
    if (errmsg != NULL) {
        snprintf(g_sql_err, sizeof(g_sql_err), "%s", errmsg);
        sqlite3_free(errmsg);
    }
    return rc == SQLITE_OK ? 0 : -1;
}


void write_private_text(const char *path, const char *text) {
    const PavPlatform *platform = pav_platform();

    TEST_ASSERT_NOT_NULL(platform);
    TEST_ASSERT_NOT_NULL(platform->write_private);
    TEST_ASSERT_EQUAL_INT(0, platform->write_private(path, text, strlen(text)));
}


void expect_segments(char *out, size_t len, const char *root, const char *ra, const char *shard,
                            const char *id) {
    char one[4096];
    char two[4096];

    TEST_ASSERT_EQUAL_INT(0, pav_path_join(one, sizeof(one), root, ra));
    TEST_ASSERT_EQUAL_INT(0, pav_path_join(two, sizeof(two), one, shard));
    TEST_ASSERT_EQUAL_INT(0, pav_path_join(out, len, two, id));
}


void bind_slot_blobs(char *root, size_t len) {
    TEST_ASSERT_EQUAL_INT(0, pav_path_join(root, len, g_cfg_dir, "blobs"));
    TEST_ASSERT_EQUAL_INT(0, pav_blob_bind(root));
}


int using_has(json_t *root, const char *urn) {
    size_t i;
    json_t *item;

    json_array_foreach(json_object_get(root, "using"), i, item) {
        const char *text = json_string_value(item);

        if (text != NULL && strcmp(text, urn) == 0) {
            return 1;
        }
    }
    return 0;
}


json_t *method_named(json_t *root, const char *name) {
    size_t i;
    json_t *call;

    json_array_foreach(json_object_get(root, "methodCalls"), i, call) {
        const char *have = json_string_value(json_array_get(call, 0));

        if (have != NULL && strcmp(have, name) == 0) {
            return call;
        }
    }
    return NULL;
}


void assert_blank_figure(json_t *row, const char *name) {
    json_t *fig = json_object_get(row, name);

    TEST_ASSERT_TRUE(json_is_object(fig));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(fig, "count")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(fig, "bytes")));
}


json_t *usage_row(json_t *data, const char *id) {
    size_t i;
    json_t *row;

    json_array_foreach(json_object_get(data, "accounts"), i, row) {
        const char *have = json_string_value(json_object_get(row, "id"));

        if (have != NULL && strcmp(have, id) == 0) {
            return row;
        }
    }
    return NULL;
}


int pav_posix_volume_free(const char *path, int64_t *out);


char *replace_once(const char *src, const char *from, const char *to) {
    const char *hit = strstr(src, from);
    size_t head;
    size_t nfrom;
    size_t nto;
    char *out;

    if (src == NULL || from == NULL || to == NULL || hit == NULL) {
        return NULL;
    }
    head = (size_t)(hit - src);
    nfrom = strlen(from);
    nto = strlen(to);
    out = malloc(head + nto + strlen(hit + nfrom) + 1);
    if (out == NULL) {
        return NULL;
    }
    memcpy(out, src, head);
    memcpy(out + head, to, nto);
    memcpy(out + head + nto, hit + nfrom, strlen(hit + nfrom) + 1);
    return out;
}


int fk_job(void *ctx, sqlite3 *db) {
    sqlite3_stmt *stmt = NULL;
    int *on = ctx;

    if (pav_db_prepare(db, "fkpragma", "PRAGMA foreign_keys", &stmt) != 0) {
        return -1;
    }
    if (pav_db_step(stmt) != SQLITE_ROW) {
        return -1;
    }
    *on = sqlite3_column_int(stmt, 0);
    if (sqlite3_exec(db, "INSERT INTO identity(ra_id, id, email) VALUES('missing','i','a@b')", NULL, NULL, NULL) ==
        SQLITE_OK) {
        return -1;
    }
    return 0;
}


int log_has(const char *needle) {
    json_t *out = NULL;
    json_t *lines;
    size_t i;
    int found = 0;

    if (pav_logring_read(0, 10000, PAV_DEBUG, NULL, &out) != 0 || out == NULL) {
        return 0;
    }
    lines = json_object_get(out, "lines");
    if (!json_is_array(lines)) {
        json_decref(out);
        return 0;
    }
    for (i = 0; i < json_array_size(lines); i++) {
        const char *text = json_string_value(json_object_get(json_array_get(lines, i), "text"));
        if (text != NULL && strstr(text, needle) != NULL) {
            found = 1;
            break;
        }
    }
    json_decref(out);
    return found;
}


void assert_ok(json_t *root) {
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    TEST_ASSERT_NULL(json_object_get(root, "error"));
}


int exec_sql(const char *path, const char *sql);


pthread_mutex_t g_net_test_mu = PTHREAD_MUTEX_INITIALIZER;

pthread_cond_t g_net_test_cv = PTHREAD_COND_INITIALIZER;


void net_done_cb(PavReq *req, void *user) {
    struct NetDone *done = user;
    pthread_mutex_lock(&g_net_test_mu);
    if (done) {
        done->hit = 1;
        done->status_code = req->status_code;
        done->body_len = req->body_out_len;
    }
    pthread_cond_broadcast(&g_net_test_cv);
    pthread_mutex_unlock(&g_net_test_mu);
}


void net_done_init(struct NetDone *done) {
    done->hit = 0;
    done->status_code = 0;
    done->body_len = 0;
}


int64_t net_mono_ms(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000L;
}


int net_wait_done(struct NetDone *done, int timeout_sec) {
    struct timespec ts;
    int rc;
    int ok = 0;

    pthread_mutex_lock(&g_net_test_mu);
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += timeout_sec;
    while (!done->hit) {
        rc = pthread_cond_timedwait(&g_net_test_cv, &g_net_test_mu, &ts);
        if (rc != 0) break;
    }
    ok = done->hit;
    pthread_mutex_unlock(&g_net_test_mu);
    return ok;
}


/* Caller holds g_net_test_mu. */
int net_hit_count(const NetDone *dones, int n) {
    int i;
    int count = 0;

    for (i = 0; i < n; i++) {
        if (dones[i].hit) count++;
    }
    return count;
}


/* Wait until `want` of `n` requests have finished, then a short settle so a
   completion from the same wave can still land. The fixture holds ?slow=1 for
   2s, so a request a cap is still holding cannot finish in that settle. A
   wall clock of N times that delay races the queued request: on a fast runner
   it finishes inside the window. Returns the hit count (mutex released). */
int net_wait_cap(NetDone *dones, int n, int want, int timeout_sec) {
    struct timespec ts;
    int count;

    pthread_mutex_lock(&g_net_test_mu);
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += timeout_sec;
    for (;;) {
        count = net_hit_count(dones, n);
        if (count >= want) break;
        if (pthread_cond_timedwait(&g_net_test_cv, &g_net_test_mu, &ts) != 0) break;
    }
    if (count == want) {
        struct timespec settle;

        clock_gettime(CLOCK_REALTIME, &settle);
        settle.tv_nsec += 250000000L;
        if (settle.tv_nsec >= 1000000000L) {
            settle.tv_sec++;
            settle.tv_nsec -= 1000000000L;
        }
        pthread_cond_timedwait(&g_net_test_cv, &g_net_test_mu, &settle);
        count = net_hit_count(dones, n);
    }
    pthread_mutex_unlock(&g_net_test_mu);
    return count;
}


/* A failed wait leaves the request in flight, and its callback would write into
   this test's stack after Unity unwinds it. Stop the net thread first. */
#define NET_CHECK(cond) \
    do { \
        if (!(cond)) { \
            pav_net_stop(); \
            TEST_FAIL_MESSAGE("net check failed: " #cond); \
        } \
    } while (0)

int net_get_once(const char *url, const char *ca, int expect_status,
                        char **body_out, int timeout_sec) {
    PavNetServer *s;
    PavReq req;
    NetDone done;
    int ok;

    if (pav_net_start() != 0) return -1;
    s = pav_net_server_for(url);
    if (s == NULL) {
        pav_net_stop();
        return -1;
    }
    net_done_init(&done);
    memset(&req, 0, sizeof(req));
    req.method = "GET";
    req.url = url;
    req.ca_file = ca;
    req.on_done = net_done_cb;
    req.user = &done;
    if (pav_net_request(&req) != 0) {
        pav_net_stop();
        return -1;
    }
    ok = net_wait_done(&done, timeout_sec);
    if (!ok) {
        pav_net_stop();
        return -1;
    }
    if (done.status_code != expect_status) {
        if (done.body_len > 0) pav_net_free(req.body_out);
        pav_net_stop();
        return -2;
    }
    if (body_out != NULL && req.body_out != NULL) {
        *body_out = strdup(req.body_out);
    }
    if (req.body_out) pav_net_free(req.body_out);
    pav_net_stop();
    return 0;
}


/* POST one JSON body. Starts and stops the net. The caller must not already hold it. */
int net_post_once(const char *url, const char *ca, const char *body, char **body_out, int timeout_sec) {
    PavReq req;
    NetDone done;
    json_t *headers;
    int ok;

    if (pav_net_start() != 0) {
        return -1;
    }
    if (pav_net_server_for(url) == NULL) {
        pav_net_stop();
        return -1;
    }
    net_done_init(&done);
    memset(&req, 0, sizeof(req));
    headers = json_pack("{s:s}", "Content-Type", "application/json");
    if (headers == NULL) {
        pav_net_stop();
        return -1;
    }
    req.method = "POST";
    req.url = url;
    req.ca_file = ca;
    req.headers = headers;
    req.body = body;
    req.body_len = strlen(body);
    req.on_done = net_done_cb;
    req.user = &done;
    if (pav_net_request(&req) != 0) {
        json_decref(headers);
        pav_net_stop();
        return -1;
    }
    ok = net_wait_done(&done, timeout_sec);
    json_decref(headers);
    if (!ok || done.status_code != 200) {
        if (req.body_out != NULL) {
            pav_net_free(req.body_out);
        }
        pav_net_stop();
        return -1;
    }
    if (body_out != NULL && req.body_out != NULL) {
        *body_out = strdup(req.body_out);
    }
    if (req.body_out != NULL) {
        pav_net_free(req.body_out);
    }
    pav_net_stop();
    return 0;
}


int g_mbx_watch;

int g_mbx_hit;

char g_mbx_expect[80];

PavReq g_fix_req;

NetDone g_fix_done;

char g_fix_url[512];

char g_fix_ca[1024];

char g_fix_body[1024];


void mbx_event_cb(const char *name, const char *json, void *user) {
    (void)user;
    pthread_mutex_lock(&g_ev_test_mu);
    if (g_mbx_watch && name != NULL && json != NULL && strcmp(name, "mail.mailboxes_changed") == 0 &&
        strstr(json, g_mbx_expect) != NULL) {
        g_mbx_hit = 1;
        pthread_cond_signal(&g_ev_test_cv);
    }
    pthread_mutex_unlock(&g_ev_test_mu);
}


void mbx_watch_begin(const char *account_id) {
    pthread_mutex_lock(&g_ev_test_mu);
    g_mbx_hit = 0;
    snprintf(g_mbx_expect, sizeof(g_mbx_expect), "\"accountId\":\"%s\"", account_id);
    g_mbx_watch = 1;
    pthread_mutex_unlock(&g_ev_test_mu);
    pav_on_event(mbx_event_cb, NULL);
}


int mbx_watch_end(void) {
    struct timespec ts;
    int hit;
    int rc;

    pthread_mutex_lock(&g_ev_test_mu);
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += 2;
    while (g_mbx_watch && !g_mbx_hit) {
        rc = pthread_cond_timedwait(&g_ev_test_cv, &g_ev_test_mu, &ts);
        if (rc != 0) {
            break;
        }
    }
    g_mbx_watch = 0;
    hit = g_mbx_hit;
    pthread_mutex_unlock(&g_ev_test_mu);
    pav_on_event(NULL, NULL);
    return hit;
}


json_t *node_by_id(json_t *nodes, const char *id) {
    size_t i;

    TEST_ASSERT_TRUE(json_is_array(nodes));
    for (i = 0; i < json_array_size(nodes); i++) {
        json_t *node = json_array_get(nodes, i);
        const char *got = json_string_value(json_object_get(node, "id"));

        if (got != NULL && strcmp(got, id) == 0) {
            return node;
        }
    }
    return NULL;
}


/* Counts a method name in the fixture trace. The file is repo-root relative. */
int trace_count(const char *needle) {
    FILE *f;
    long n;
    char *buf;
    const char *p;
    int count = 0;
    size_t len;
    char fixture_path[512];

    fixture_run_file(fixture_path, sizeof(fixture_path), "mailstate.json");
    f = fopen(fixture_path, "rb");
    if (f == NULL) {
        /* A worker directory is seeded on the first fixture request. */
        return 0;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return -1;
    }
    n = ftell(f);
    if (n < 0 || n > 8 * 1024 * 1024 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return -1;
    }
    buf = malloc((size_t)n + 1);
    if (buf == NULL) {
        fclose(f);
        return -1;
    }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        fclose(f);
        return -1;
    }
    buf[n] = '\0';
    fclose(f);
    len = strlen(needle);
    for (p = buf; len > 0 && (p = strstr(p, needle)) != NULL; p += len) {
        count++;
    }
    free(buf);
    return count;
}


int wait_trace_more(const char *needle, int before) {
    int i;
    int last = before;

    for (i = 0; i < SYNC_WAIT_STEPS; i++) {
        last = trace_count(needle);
        if (last > before) {
            return 0;
        }
        usleep(50000);
    }
    return -1;
}


/* Posts to the fixture while the core holds the net. Does not start or stop it. */
int fixture_post(const char *url, const char *ca, const char *body) {
    json_t *headers;
    size_t len;
    int hit;

    if (url == NULL || ca == NULL || body == NULL) {
        return -1;
    }
    len = strlen(body);
    if (strlen(url) >= sizeof(g_fix_url) || strlen(ca) >= sizeof(g_fix_ca) || len >= sizeof(g_fix_body)) {
        return -1;
    }
    memcpy(g_fix_url, url, strlen(url) + 1);
    memcpy(g_fix_ca, ca, strlen(ca) + 1);
    memcpy(g_fix_body, body, len + 1);
    net_done_init(&g_fix_done);
    memset(&g_fix_req, 0, sizeof(g_fix_req));
    headers = json_pack("{s:s}", "Content-Type", "application/json");
    if (headers == NULL) {
        return -1;
    }
    g_fix_req.method = "POST";
    g_fix_req.url = g_fix_url;
    g_fix_req.ca_file = g_fix_ca;
    g_fix_req.headers = headers;
    g_fix_req.body = g_fix_body;
    g_fix_req.body_len = len;
    g_fix_req.on_done = net_done_cb;
    g_fix_req.user = &g_fix_done;
    if (pav_net_request(&g_fix_req) != 0) {
        json_decref(headers);
        g_fix_req.headers = NULL;
        return -1;
    }
    hit = net_wait_done(&g_fix_done, 8);
    if (!hit) {
        return -1;
    }
    json_decref(g_fix_req.resp_headers);
    json_decref(headers);
    g_fix_req.resp_headers = NULL;
    g_fix_req.headers = NULL;
    if (g_fix_done.status_code != 200 || g_fix_req.body_out == NULL ||
        strstr(g_fix_req.body_out, "Mailbox/set") == NULL) {
        pav_net_free(g_fix_req.body_out);
        g_fix_req.body_out = NULL;
        return -1;
    }
    pav_net_free(g_fix_req.body_out);
    g_fix_req.body_out = NULL;
    return 0;
}


int fixture_jmap_ok(const char *url, const char *ca, const char *body, const char *needle) {
    json_t *headers;
    size_t len;
    int hit;

    if (url == NULL || ca == NULL || body == NULL || needle == NULL) {
        return -1;
    }
    len = strlen(body);
    if (strlen(url) >= sizeof(g_fix_url) || strlen(ca) >= sizeof(g_fix_ca) || len >= sizeof(g_fix_body)) {
        return -1;
    }
    memcpy(g_fix_url, url, strlen(url) + 1);
    memcpy(g_fix_ca, ca, strlen(ca) + 1);
    memcpy(g_fix_body, body, len + 1);
    net_done_init(&g_fix_done);
    memset(&g_fix_req, 0, sizeof(g_fix_req));
    headers = json_pack("{s:s}", "Content-Type", "application/json");
    if (headers == NULL) {
        return -1;
    }
    g_fix_req.method = "POST";
    g_fix_req.url = g_fix_url;
    g_fix_req.ca_file = g_fix_ca;
    g_fix_req.headers = headers;
    g_fix_req.body = g_fix_body;
    g_fix_req.body_len = len;
    g_fix_req.on_done = net_done_cb;
    g_fix_req.user = &g_fix_done;
    if (pav_net_request(&g_fix_req) != 0) {
        json_decref(headers);
        g_fix_req.headers = NULL;
        return -1;
    }
    hit = net_wait_done(&g_fix_done, 8);
    if (!hit) {
        return -1;
    }
    json_decref(g_fix_req.resp_headers);
    json_decref(headers);
    g_fix_req.resp_headers = NULL;
    g_fix_req.headers = NULL;
    if (g_fix_done.status_code != 200 || g_fix_req.body_out == NULL || strstr(g_fix_req.body_out, needle) == NULL) {
        pav_net_free(g_fix_req.body_out);
        g_fix_req.body_out = NULL;
        return -1;
    }
    pav_net_free(g_fix_req.body_out);
    g_fix_req.body_out = NULL;
    return 0;
}


void scalar_text(const char *path, const char *sql, char *out, size_t n) {
    sqlite3 *db = NULL;
    sqlite3_stmt *stmt = NULL;

    if (n > 0) {
        out[0] = '\0';
    }
    if (sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        if (db != NULL) {
            sqlite3_close(db);
        }
        return;
    }
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK && sqlite3_step(stmt) == SQLITE_ROW) {
        const char *text = (const char *)sqlite3_column_text(stmt, 0);

        if (text != NULL && n > 0) {
            snprintf(out, n, "%s", text);
        }
    }
    sqlite3_finalize(stmt);
    sqlite3_close(db);
}


int exec_sql(const char *path, const char *sql) {
    sqlite3 *db = NULL;
    char *errmsg = NULL;
    int rc;
    int changes = -1;

    if (sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE, NULL) != SQLITE_OK) {
        if (db != NULL) {
            sqlite3_close(db);
        }
        return -1;
    }
    sqlite3_busy_timeout(db, 2000);
    rc = sqlite3_exec(db, sql, NULL, NULL, &errmsg);
    sqlite3_free(errmsg);
    if (rc == SQLITE_OK) {
        changes = sqlite3_changes(db);
    }
    sqlite3_close(db);
    return changes;
}


void assert_bad_account_id(const char *cmd, const char *args) {
    json_t *root = call_reply(cmd, args);

    assert_call_error(root, "bad_args", "accountId must be a non-empty string");
    json_decref(root);
}


void sync_slot(const char *id, int with_color, char *path, size_t path_n) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char session_url[512];

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_sync_set_poll_ms(3600000);
    snprintf(session_url, sizeof(session_url), "%s/jmap/session", url);
    if (with_color) {
        add_fixture_account_color(id, session_url, ca, "#336699");
    } else {
        add_fixture_account(id, session_url, ca);
    }
    db_path_for_cfg(path, path_n);
}


int g_msg_watch;

int g_msg_hits;

char g_msg_expect[80];

char g_msg_first[4096];

char g_msg_all[16384];


void msg_remember(const char *json) {
    size_t used;
    size_t jlen;
    size_t extra;

    if (json == NULL) {
        return;
    }
    used = strlen(g_msg_all);
    jlen = strlen(json);
    extra = (used > 0 ? 1 : 0) + jlen;
    if (used + extra + 1 > sizeof(g_msg_all)) {
        return;
    }
    if (used > 0) {
        g_msg_all[used++] = '\n';
    }
    memcpy(g_msg_all + used, json, jlen + 1);
}


int fixture_email_hold(int hold) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char cmd[1600];
    const char *sink;
    int n;

    if (url == NULL || ca == NULL) {
        return -1;
    }
#ifdef _WIN32
    sink = "NUL";
#else
    sink = "/dev/null";
#endif
    /* cmd.exe keeps the single quotes, so --data '' posts two apostrophes. */
    n = snprintf(cmd, sizeof(cmd),
                 "curl -fsS -X POST --data \"{}\" --max-time 10 --cacert \"%s\" -o %s "
                 "\"%s/jmap/proxy?emailHold=%d\" < %s",
                 ca, sink, url, hold ? 1 : 0, sink);
    if (n < 0 || n >= (int)sizeof(cmd)) {
        return -1;
    }
    return system(cmd) == 0 ? 0 : -1;
}


int fixture_email_reset(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char cmd[1600];
    const char *sink;
    int n;

    if (url == NULL || ca == NULL) {
        return -1;
    }
#ifdef _WIN32
    sink = "NUL";
#else
    sink = "/dev/null";
#endif
    n = snprintf(cmd, sizeof(cmd),
                 "curl -fsS -X POST --data \"{}\" --max-time 10 --cacert \"%s\" -o %s "
                 "\"%s/jmap/proxy?emailReset=1\" < %s",
                 ca, sink, url, sink);
    if (n < 0 || n >= (int)sizeof(cmd)) {
        return -1;
    }
    return system(cmd) == 0 ? 0 : -1;
}


int fixture_proxy_cut(int cut) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char cmd[1600];
    const char *sink;
    int n;

    if (url == NULL || ca == NULL) {
        return -1;
    }
#ifdef _WIN32
    sink = "NUL";
#else
    sink = "/dev/null";
#endif
    n = snprintf(cmd, sizeof(cmd),
                 "curl -fsS -X POST --data \"{}\" --max-time 10 --cacert \"%s\" -o %s "
                 "\"%s/jmap/proxy?%s=1\" < %s",
                 ca, sink, url, cut ? "cut" : "restore", sink);
    if (n < 0 || n >= (int)sizeof(cmd)) {
        return -1;
    }
    return system(cmd) == 0 ? 0 : -1;
}


int fixture_proxy_q(const char *query) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char cmd[1600];
    const char *sink;
    int n;

    if (url == NULL || ca == NULL || query == NULL) {
        return -1;
    }
#ifdef _WIN32
    sink = "NUL";
#else
    sink = "/dev/null";
#endif
    n = snprintf(cmd, sizeof(cmd),
                 "curl -fsS -X POST --data \"{}\" --max-time 10 --cacert \"%s\" -o %s "
                 "\"%s/jmap/proxy?%s\" < %s",
                 ca, sink, url, query, sink);
    if (n < 0 || n >= (int)sizeof(cmd)) {
        return -1;
    }
    return system(cmd) == 0 ? 0 : -1;
}


int events_count(void) {
    char fixture_path[512];
    FILE *f;
    int n = 0;
    int c;

    fixture_run_file(fixture_path, sizeof(fixture_path), "events.count");
    f = fopen(fixture_path, "rb");

    if (f == NULL) {
        return 0;
    }
    while ((c = fgetc(f)) != EOF) {
        if (c == '\n') {
            n++;
        }
    }
    fclose(f);
    return n;
}


void wait_push_live(const char *id) {
    int i;

    for (i = 0; i < 80; i++) {
        if (pav_sync_push_live(id)) {
            return;
        }
        usleep(100000);
    }
    TEST_FAIL_MESSAGE("EventSource did not become live");
}


void msg_event_cb(const char *name, const char *json, void *user) {
    (void)user;
    pthread_mutex_lock(&g_ev_test_mu);
    if (g_msg_watch && name != NULL && json != NULL && strcmp(name, "mail.messages_changed") == 0 &&
        strstr(json, g_msg_expect) != NULL) {
        if (g_msg_hits == 0) {
            snprintf(g_msg_first, sizeof(g_msg_first), "%s", json);
        }
        msg_remember(json);
        g_msg_hits++;
        pthread_cond_signal(&g_ev_test_cv);
    }
    pthread_mutex_unlock(&g_ev_test_mu);
}


void msg_watch_begin(const char *account_id) {
    pthread_mutex_lock(&g_ev_test_mu);
    g_msg_hits = 0;
    g_msg_first[0] = '\0';
    g_msg_all[0] = '\0';
    snprintf(g_msg_expect, sizeof(g_msg_expect), "\"accountId\":\"%s\"", account_id);
    g_msg_watch = 1;
    pthread_mutex_unlock(&g_ev_test_mu);
    pav_on_event(msg_event_cb, NULL);
}


int msg_watch_end(void) {
    struct timespec ts;
    int hits;
    int seen;
    int quiet;
    int rc;

    pthread_mutex_lock(&g_ev_test_mu);
    /* The page commit is visible to the test before the event thread
       delivers mail.messages_changed. Wait out a quiet stretch so a page
       still sitting in the queue is counted. */
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += 2;
    while (g_msg_watch && g_msg_hits == 0) {
        rc = pthread_cond_timedwait(&g_ev_test_cv, &g_ev_test_mu, &ts);
        if (rc != 0) {
            break;
        }
    }
    for (quiet = 0; quiet < 20; quiet++) {
        seen = g_msg_hits;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_nsec += 100000000L;
        if (ts.tv_nsec >= 1000000000L) {
            ts.tv_sec += 1;
            ts.tv_nsec -= 1000000000L;
        }
        while (g_msg_watch && g_msg_hits == seen) {
            rc = pthread_cond_timedwait(&g_ev_test_cv, &g_ev_test_mu, &ts);
            if (rc != 0) {
                break;
            }
        }
        if (g_msg_hits == seen) {
            break;
        }
    }
    g_msg_watch = 0;
    hits = g_msg_hits;
    pthread_mutex_unlock(&g_ev_test_mu);
    pav_on_event(NULL, NULL);
    return hits;
}


void start_email_account(const char *id, const char *query, char *path, size_t path_n) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char session_url[512];
    int n;

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");
    clear_email_overlay();
    TEST_ASSERT_EQUAL_INT(0, fixture_email_reset());
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_sync_set_poll_ms(3600000);
    n = snprintf(session_url, sizeof(session_url), "%s/jmap/session%s", url, query != NULL ? query : "");
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(session_url));
    add_fixture_account(id, session_url, ca);
    db_path_for_cfg(path, path_n);
}


/* The fake keyring holds 32 secrets for the whole process. */
void remove_fixture_account(const char *id) {
    char args[96];
    json_t *root;
    int n;

    n = snprintf(args, sizeof(args), "{\"id\":\"%s\"}", id);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(args));
    root = call_reply("account.remove", args);
    assert_ok(root);
    json_decref(root);
}


char *load_trace(void) {
    FILE *f;
    long n;
    char *buf;
    char fixture_path[512];

    fixture_run_file(fixture_path, sizeof(fixture_path), "mailstate.json");
    f = fopen(fixture_path, "rb");
    if (f == NULL) {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    n = ftell(f);
    if (n < 0 || n > 8 * 1024 * 1024 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    buf = malloc((size_t)n + 1);
    if (buf == NULL) {
        fclose(f);
        return NULL;
    }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        fclose(f);
        return NULL;
    }
    buf[n] = '\0';
    fclose(f);
    return buf;
}


int collect_email_queries(int *pos, int *lim, int cap) {
    char *buf = load_trace();
    const char *p;
    int n = 0;

    if (buf == NULL) {
        return -1;
    }
    p = buf;
    while (n < cap) {
        const char *hit = strstr(p, "Email/query:");
        int at = 0;
        int a;
        int b;

        if (hit == NULL) {
            break;
        }
        hit += strlen("Email/query:");
        if (sscanf(hit, "%d:%d%n", &a, &b, &at) == 2 && at > 0) {
            pos[n] = a;
            lim[n] = b;
            n++;
            p = hit + (size_t)at;
        } else {
            p = hit;
        }
    }
    free(buf);
    return n;
}


void assert_backfill_trace(void) {
    int pos[160];
    int lim[160];
    int n;
    int at = 0;
    int i;
    static const int want[] = {0, 500, 1000, 1500};
    char why[80];

    n = collect_email_queries(pos, lim, 160);
    TEST_ASSERT_TRUE(n >= 0);
    for (i = 0; i < n && at < 4; i++) {
        if (lim[i] == 500 && pos[i] == want[at]) {
            at++;
        }
    }
    snprintf(why, sizeof(why), "backfill matched %d of 4 pages", at);
    TEST_ASSERT_EQUAL_INT_MESSAGE(4, at, why);
}


void assert_first_page_trace(void) {
    int pos[160];
    int lim[160];
    int n;
    int i;
    int saw = 0;

    n = collect_email_queries(pos, lim, 160);
    TEST_ASSERT_TRUE(n >= 0);
    for (i = 0; i < n; i++) {
        if (!saw && pos[i] == 0 && lim[i] == 2) {
            saw = 1;
        } else if (saw && pos[i] == 2 && lim[i] == 2) {
            return;
        }
    }
    TEST_FAIL_MESSAGE("Email/query:0:2 then Email/query:2:2 not in the trace");
}


void assert_limit_trace(void) {
    int pos[160];
    int lim[160];
    int n;
    int i;
    int anchor = -1;
    int saw0 = 0;
    int saw2 = 0;
    int saw4 = 0;
    char why[64];

    n = collect_email_queries(pos, lim, 160);
    TEST_ASSERT_TRUE(n >= 0);
    for (i = 0; i < n; i++) {
        if (lim[i] > 2) {
            anchor = i;
        }
    }
    for (i = anchor + 1; i < n; i++) {
        snprintf(why, sizeof(why), "Email/query:%d:%d after the anchor", pos[i], lim[i]);
        TEST_ASSERT_TRUE_MESSAGE(lim[i] <= 2, why);
        if (pos[i] == 0) {
            saw0 = 1;
        }
        if (pos[i] == 2) {
            saw2 = 1;
        }
        if (pos[i] == 4) {
            saw4 = 1;
        }
    }
    TEST_ASSERT_TRUE_MESSAGE(saw0 && saw2 && saw4, "positions 0, 2, and 4 were not all queried");
}


void sync_one(const char *id) {
    char body[80];
    json_t *root;
    int n;

    n = snprintf(body, sizeof(body), "{\"accountId\":\"%s\"}", id);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(body));
    root = call_reply("sync.now", body);
    assert_ok(root);
    json_decref(root);
}


void wait_typed_state(const char *path, const char *id, const char *type, const char *state) {
    char sql[384];
    char got[192];
    int n;

    n = snprintf(sql, sizeof(sql),
                 "SELECT count(*) FROM sync_state s JOIN account_state a ON a.account_id='%s' "
                 "WHERE s.ra_id='%s/a1' AND s.type='%s' AND s.state='%s' AND a.state='idle'",
                 id, id, type, state);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(sql));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, id, got, sizeof(got)), got);
}


void wait_queue_idle(const char *path, const char *id, char *got, size_t got_n) {
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM op_queue WHERE status IN ('pending', 'held', 'sending')", 0, id, got, got_n),
        got);
}


void start_queue_account(const char *id, char *path, size_t path_n, char *got, size_t got_n) {
    char sql[160];

    start_email_account(id, "?emails=4", path, path_n);
    snprintf(sql, sizeof(sql), "SELECT count(*) FROM email WHERE ra_id='%s/a1'", id);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 4, id, got, got_n), got);
    snprintf(sql, sizeof(sql),
             "SELECT count(*) FROM account_state WHERE account_id='%s' AND state='idle'", id);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, sql, 1, id, got, got_n), got);
}


int later_apply(sqlite3 *db, const char *ra_id, json_t *payload, json_t **undo_out) {
    (void)db;
    (void)ra_id;
    (void)payload;
    *undo_out = json_object();
    return *undo_out != NULL ? 0 : -1;
}


int later_build(const char *jmap_account_id, const char *if_in_state, json_t *payload, json_t **method_calls) {
    json_t *args = json_object();
    json_t *update = json_object();
    json_t *patch = json_object();
    json_t *call = json_array();
    json_t *calls = json_array();

    (void)payload;
    if (args == NULL || update == NULL || patch == NULL || call == NULL || calls == NULL) {
        json_decref(args);
        json_decref(update);
        json_decref(patch);
        json_decref(call);
        json_decref(calls);
        return -1;
    }
    json_object_set_new(args, "accountId", json_string(jmap_account_id));
    if (if_in_state != NULL && if_in_state[0] != '\0') {
        json_object_set_new(args, "ifInState", json_string(if_in_state));
    }
    json_object_set_new(patch, "keywords/$answered", json_true());
    json_object_set_new(update, "e0", patch);
    json_object_set_new(args, "update", update);
    json_array_append_new(call, json_string("Email/set"));
    json_array_append_new(call, args);
    json_array_append_new(call, json_string("t"));
    json_array_append_new(calls, call);
    *method_calls = calls;
    return 0;
}


int later_result(sqlite3 *db, const char *ra_id, json_t *payload, const json_t *response, int *meaningful) {
    (void)db;
    (void)ra_id;
    (void)payload;
    (void)response;
    *meaningful = 1;
    return 0;
}


void run_gate_script(const char *script_path, const char *out_path, const char *err_path) {
    char cmd[512];
    int n;
    char err[512];
    FILE *ef;

    n = snprintf(cmd, sizeof(cmd), "bash \"%s\" > \"%s\" 2> \"%s\"", script_path, out_path, err_path);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(cmd));
    n = system(cmd);
    if (n == 0) {
        return;
    }
    err[0] = '\0';
    ef = fopen(err_path, "rb");
    if (ef != NULL) {
        size_t got_n = fread(err, 1, sizeof(err) - 1, ef);

        err[got_n] = '\0';
        fclose(ef);
    }
    TEST_FAIL_MESSAGE(err[0] != '\0' ? err : "container gate script failed");
}


void assert_message(json_t *messages, int index, const char *id, const char *from, const char *subject) {
    json_t *row = json_array_get(messages, (size_t)index);

    TEST_ASSERT_NOT_NULL(row);
    TEST_ASSERT_EQUAL_STRING(id, json_string_value(json_object_get(row, "id")));
    TEST_ASSERT_EQUAL_STRING(from, json_string_value(json_object_get(row, "from")));
    TEST_ASSERT_EQUAL_STRING(subject, json_string_value(json_object_get(row, "subject")));
}


json_t *list_mailbox(const char *id) {
    char args[768];
    int n = snprintf(args, sizeof(args), "{\"view\":{\"kind\":\"mailbox\",\"id\":\"%s\"}}", id);

    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(args));
    return call_reply("message.list", args);
}



int fixture_account_test(const char *path, json_t **data, PavError *err) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char full[512];
    json_t *args;
    int rc;

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");
    snprintf(full, sizeof(full), "%s%s", url, path);
    args = json_object();
    TEST_ASSERT_NOT_NULL(args);
    json_object_set_new(args, "sessionUrl", json_string(full));
    json_object_set_new(args, "username", json_string("andrew@test-a.local"));
    json_object_set_new(args, "auth", json_string("basic"));
    json_object_set_new(args, "secret", json_string("testpassword"));
    json_object_set_new(args, "caFile", json_string(ca));
    memset(err, 0, sizeof(*err));
    rc = pav_account_test(args, data, err);
    json_decref(args);
    return rc;
}


int fixture_port(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *c = url != NULL ? strrchr(url, ':') : NULL;
    return c != NULL ? atoi(c + 1) : 0;
}


int run_discover(const char *email, json_t **data, PavError *err) {
    json_t *args = json_object();
    int rc;

    json_object_set_new(args, "email", json_string(email));
    json_object_set_new(args, "caFile", json_string(getenv("PAV_FIXTURE_CA")));
    memset(err, 0, sizeof(*err));
    *data = NULL;
    rc = pav_account_discover(args, data, err);
    json_decref(args);
    return rc;
}


json_t *first_account(json_t *root) {
    return json_array_get(json_object_get(json_object_get(root, "data"), "accounts"), 0);
}


int caps_has(json_t *acct, const char *word) {
    size_t i;
    json_t *v;
    json_array_foreach(json_object_get(acct, "capabilities"), i, v) {
        if (strcmp(json_string_value(v), word) == 0) return 1;
    }
    return 0;
}


/* H-4 commit 3: history from log.db through the core. */
void start_core_db(void) {
    capture_stderr();
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
}


void stop_core_db(void) {
    pavillion_stop();
    pav_log_thread_shutdown();
    free(take_stderr());
}


json_t *query_lines(const char *args, json_t **root_out) {
    json_t *root = call_reply("log.query", args);
    json_t *lines;

    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    lines = json_object_get(json_object_get(root, "data"), "lines");
    TEST_ASSERT_TRUE(json_is_array(lines));
    *root_out = root;
    return lines;
}


json_int_t line_seq(json_t *lines, size_t i) {
    return json_integer_value(json_object_get(json_array_get(lines, i), "seq"));
}


void assert_mime_file(const char *path, const char *needle, int parts) {
    PavMimeDoc doc;

    TEST_ASSERT_EQUAL_INT(0, pav_mime_parse_path(path, &doc));
    TEST_ASSERT_NOT_NULL(doc.text);
    if (needle != NULL) {
        TEST_ASSERT_NOT_NULL_MESSAGE(strstr(doc.text, needle), doc.text);
    }
    TEST_ASSERT_EQUAL_INT(parts, doc.part_n);
    pav_mime_free(&doc);
}


void seed_body_account(void) {
    static const char sql[] =
        "INSERT INTO account_state (account_id) VALUES ('foods');"
        "INSERT INTO remote_account (id, account_id, jmap_account_id) VALUES ('foods/a1', 'foods', 'a1');"
        "INSERT INTO identity (ra_id, id, email) VALUES ('foods/a1', 'idn1', 'A@B');"
        "INSERT INTO email (rowid, ra_id, id, subject, from_json, to_json, message_id, sent_at, received_at, draft, "
        "body_state) VALUES "
        "(1, 'foods/a1', 'e1', 'Hello', '[{\"name\":\"Ann\",\"email\":\"a@b\"}]', '[]', '[\"<id@host>\"]', "
        "1700000000000, 1700000001000, 0, 'none'),"
        "(2, 'foods/a1', 'e:2', 'Colon', '[{\"email\":\"a@b\"}]', '[]', '\"<bare>\"', NULL, 10, 1, 'none');";

    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_db_call(exec_sql_job, (void *)sql), g_sql_err);
}


void assert_term(const PavQuery *query, int index, int kind, int neg, const char *text) {
    int got_kind = 0;
    int got_neg = 0;
    const char *got = NULL;

    TEST_ASSERT_EQUAL_INT(0, pav_query_term(query, 0, index, &got_kind, &got_neg, &got));
    TEST_ASSERT_EQUAL_INT(kind, got_kind);
    TEST_ASSERT_EQUAL_INT(neg, got_neg);
    TEST_ASSERT_EQUAL_STRING(text, got);
}


void assert_fts(const char *text, const char *match_expect, const char *only_expect) {
    PavQuery *query = NULL;
    char *match = NULL;
    char *only_not = NULL;
    char err[64];

    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(0, pav_query_parse(text, &query, err, sizeof(err)));
    TEST_ASSERT_EQUAL_INT(0, pav_query_fts(query, &match, &only_not));
    if (match_expect == NULL) {
        TEST_ASSERT_NULL(match);
    } else {
        TEST_ASSERT_EQUAL_STRING(match_expect, match);
    }
    if (only_expect == NULL) {
        TEST_ASSERT_NULL(only_not);
    } else {
        TEST_ASSERT_EQUAL_STRING(only_expect, only_not);
    }
    free(match);
    free(only_not);
    pav_query_free(query);
}


void assert_midnight(const char *zone, int year, int month, int day, int hour) {
    int64_t ms = 0;
    time_t sec;
    struct tm tm;

    TEST_ASSERT_EQUAL_INT(0, pav_local_day_utc_ms(zone, year, month, day, &ms));
    TEST_ASSERT_EQUAL_INT(0, (int)(ms % 1000));
    sec = (time_t)(ms / 1000);
    TEST_ASSERT_NOT_NULL(gmtime_r(&sec, &tm));
    TEST_ASSERT_EQUAL_INT(hour, tm.tm_hour);
    TEST_ASSERT_EQUAL_INT(0, tm.tm_min);
    TEST_ASSERT_EQUAL_INT(0, tm.tm_sec);
    TEST_ASSERT_EQUAL_INT(day, tm.tm_mday);
    TEST_ASSERT_EQUAL_INT(month, tm.tm_mon + 1);
    TEST_ASSERT_EQUAL_INT(year, tm.tm_year + 1900);
}


int set_body_job(void *ctx, sqlite3 *db) {
    BodySetJob *job = ctx;

    return pav_fts_set_body(db, job->rowid, job->old_body, job->new_body);
}


/* The delete and a later statement share the writer's transaction. */
int remove_then_see_job(void *ctx, sqlite3 *db) {
    sqlite3_stmt *stmt = NULL;

    (void)ctx;
    if (pav_fts_remove(db, 1) != 0) {
        return -1;
    }
    if (sqlite3_prepare_v2(db, "UPDATE email SET seen = 1 WHERE rowid = 1", -1, &stmt, NULL) != SQLITE_OK ||
        sqlite3_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        return -1;
    }
    sqlite3_finalize(stmt);
    return 0;
}


int fts_count(const char *match) {
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;
    int n;
    int rc;

    TEST_ASSERT_EQUAL_INT(0, pav_db_read_begin(&read));
    rc = sqlite3_prepare_v2(pav_db_read_handle(read), "SELECT count(*) FROM email_fts WHERE email_fts MATCH ?1", -1,
                            &stmt, NULL);
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, rc);
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_bind_text(stmt, 1, match, -1, SQLITE_TRANSIENT));
    TEST_ASSERT_EQUAL_INT(SQLITE_ROW, sqlite3_step(stmt));
    n = sqlite3_column_int(stmt, 0);
    sqlite3_finalize(stmt);
    pav_db_read_end(read);
    return n;
}


void add_profile_account(const char *id, const char *number, const char *name) {
    PavConfigLoad *load = pav_core_load();
    json_t *accounts;
    json_t *obj;

    TEST_ASSERT_NOT_NULL(load);
    TEST_ASSERT_NOT_NULL(load->profile);
    accounts = json_object_get((json_t *)load->profile->doc, "accounts");
    TEST_ASSERT_TRUE(json_is_array(accounts));
    obj = json_pack("{s:s,s:s,s:s}", "id", id, "number", number, "name", name);
    TEST_ASSERT_NOT_NULL(obj);
    TEST_ASSERT_EQUAL_INT(0, json_array_append_new(accounts, obj));
}


int reply_total(json_t *root) {
    return (int)json_integer_value(json_object_get(json_object_get(root, "data"), "total"));
}


void assert_search_total(const char *args, int total) {
    json_t *root = call_reply("search.run", args);

    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(total, reply_total(root));
    json_decref(root);
}


void wait_rebuild(const char *id) {
    int i;

    for (i = 0; i < 200; i++) {
        json_t *rows = activity_rows(1);
        json_t *item = find_act(rows, id);
        const char *state = item != NULL ? json_string_value(json_object_get(item, "state")) : NULL;

        if (state != NULL && strcmp(state, "done") == 0) {
            json_decref(rows);
            return;
        }
        if (state != NULL && strcmp(state, "failed") == 0) {
            json_decref(rows);
            TEST_FAIL_MESSAGE("index rebuild failed");
        }
        json_decref(rows);
        usleep(20000);
    }
    TEST_FAIL_MESSAGE("index rebuild did not finish");
}


int under_valgrind(void) {
#if defined(__linux__)
    FILE *f = fopen("/proc/self/maps", "r");
    char line[512];

    if (f == NULL) {
        return 0;
    }
    while (fgets(line, sizeof(line), f) != NULL) {
        if (strstr(line, "vgpreload") != NULL) {
            fclose(f);
            return 1;
        }
    }
    fclose(f);
#endif
    return 0;
}


int seed_corpus_job(void *ctx, sqlite3 *db) {
    CorpusJob *job = ctx;
    sqlite3_stmt *email = NULL;
    sqlite3_stmt *fts = NULL;
    int i;

    if (sqlite3_exec(db,
                     "INSERT INTO account_state (account_id) VALUES ('q1');"
                     "INSERT INTO remote_account (id, account_id, jmap_account_id) VALUES ('q1/a', 'q1', 'a');",
                     NULL, NULL, NULL) != SQLITE_OK) {
        return -1;
    }
    if (sqlite3_prepare_v2(db,
                           "INSERT INTO email (ra_id, id, subject, from_json, received_at, seen, body_state) "
                           "VALUES ('q1/a', ?, ?, '[]', ?, 0, 'none')",
                           -1, &email, NULL) != SQLITE_OK ||
        sqlite3_prepare_v2(db,
                           "INSERT INTO email_fts (rowid, subject, from_text, to_text, body) VALUES (?, ?, '', '', '')",
                           -1, &fts, NULL) != SQLITE_OK) {
        sqlite3_finalize(email);
        sqlite3_finalize(fts);
        return -1;
    }
    for (i = 0; i < job->n; i++) {
        char id[32];
        const char *subject = i == job->unique_at ? "zzuniqueq1token" : "bulk";
        sqlite3_int64 rowid;

        snprintf(id, sizeof(id), "m%d", i);
        if (sqlite3_bind_text(email, 1, id, -1, SQLITE_TRANSIENT) != SQLITE_OK ||
            sqlite3_bind_text(email, 2, subject, -1, SQLITE_TRANSIENT) != SQLITE_OK ||
            sqlite3_bind_int64(email, 3, i) != SQLITE_OK || sqlite3_step(email) != SQLITE_DONE) {
            sqlite3_finalize(email);
            sqlite3_finalize(fts);
            return -1;
        }
        rowid = sqlite3_last_insert_rowid(db);
        sqlite3_reset(email);
        sqlite3_clear_bindings(email);
        if (sqlite3_bind_int64(fts, 1, rowid) != SQLITE_OK ||
            sqlite3_bind_text(fts, 2, subject, -1, SQLITE_TRANSIENT) != SQLITE_OK || sqlite3_step(fts) != SQLITE_DONE) {
            sqlite3_finalize(email);
            sqlite3_finalize(fts);
            return -1;
        }
        sqlite3_reset(fts);
        sqlite3_clear_bindings(fts);
    }
    sqlite3_finalize(email);
    sqlite3_finalize(fts);
    return 0;
}


#ifndef _WIN32
int lock_profile_fd(void) {
    char path[220];
    int fd;

    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "%s/profiles/default.json.lock", g_cfg_dir) < (int)sizeof(path));
    fd = open(path, O_RDWR | O_CREAT, 0600);
    TEST_ASSERT_TRUE(fd >= 0);
    return fd;
}

#endif
