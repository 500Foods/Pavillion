#include "harness.h"
#include "unity.h"


void test_logring_wraps_at_capacity(void) {
    int i;
    json_t *root = NULL;
    json_t *lines;
    json_t *first;
    json_t *last;
    char line[80];

    pav_logring_reset();
    pav_log_client_rate_reset();
    for (i = 1; i <= PAV_LOGRING_CAP + 1; i++) {
        snprintf(line, sizeof(line), "2026-10-16T00:00:00.000Z INFO  core  n-%d\n", i);
        TEST_ASSERT_EQUAL_INT(0, pav_logring_push((uint64_t)i, line));
    }
    TEST_ASSERT_EQUAL_INT(0, pav_logring_read(0, PAV_LOGRING_CAP, PAV_DEBUG, NULL, &root));
    TEST_ASSERT_NOT_NULL(root);
    lines = json_object_get(root, "lines");
    TEST_ASSERT_TRUE(json_is_array(lines));
    TEST_ASSERT_EQUAL_INT(PAV_LOGRING_CAP, (int)json_array_size(lines));
    first = json_array_get(lines, 0);
    last = json_array_get(lines, (size_t)PAV_LOGRING_CAP - 1);
    TEST_ASSERT_EQUAL_INT(2, (int)json_integer_value(json_object_get(first, "seq")));
    TEST_ASSERT_EQUAL_STRING("n-2", json_string_value(json_object_get(first, "text")));
    TEST_ASSERT_EQUAL_INT(10001, (int)json_integer_value(json_object_get(last, "seq")));
    TEST_ASSERT_EQUAL_STRING("n-10001", json_string_value(json_object_get(last, "text")));
    json_decref(root);
}


void test_log_tail_since_seq(void) {
    json_t *root;
    json_t *lines;
    json_int_t seq_a;
    char args[64];
    size_t i;
    int seen_b = 0;
    int seen_c = 0;

    root = call_reply("log.tail", "{}");
    assert_call_error(root, "not_ready", "not running");
    json_decref(root);

    open_log();
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_log("core", PAV_INFO, 0, "tail-a");
    pav_log("core", PAV_INFO, 0, "tail-b");
    pav_log("core", PAV_INFO, 0, "tail-c");

    root = call_reply("log.tail", "{}");
    lines = tail_lines(root);
    seq_a = seq_of(lines, "tail-a");
    TEST_ASSERT_TRUE(seq_a > 0);
    json_decref(root);

    snprintf(args, sizeof(args), "{\"sinceSeq\":%lld}", (long long)seq_a);
    root = call_reply("log.tail", args);
    lines = tail_lines(root);
    TEST_ASSERT_FALSE(lines_have(lines, "tail-a"));
    for (i = 0; i < json_array_size(lines); i++) {
        const char *text = line_text(json_array_get(lines, i));

        if (text != NULL && strcmp(text, "tail-b") == 0) {
            TEST_ASSERT_FALSE(seen_c);
            seen_b = 1;
        }
        if (text != NULL && strcmp(text, "tail-c") == 0) {
            TEST_ASSERT_TRUE(seen_b);
            seen_c = 1;
        }
    }
    TEST_ASSERT_TRUE(seen_b);
    TEST_ASSERT_TRUE(seen_c);
    json_decref(root);

    root = call_reply("log.tail", "{\"limit\":1}");
    lines = tail_lines(root);
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(lines));
    TEST_ASSERT_EQUAL_STRING("tail-c", line_text(json_array_get(lines, 0)));
    json_decref(root);

    root = call_reply("log.tail", "{\"limit\":0}");
    assert_call_error(root, "bad_args", "limit");
    json_decref(root);
    root = call_reply("log.tail", "{\"limit\":10001}");
    assert_call_error(root, "bad_args", "limit");
    json_decref(root);
}


void test_log_tail_filters_level(void) {
    json_t *root;
    json_t *lines;

    open_log();
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_log("core", PAV_WARN, 0, "filter-warn");
    pav_log("core", PAV_INFO, 0, "filter-info");
    pav_log("config", PAV_WARN, 0, "filter-config");

    root = call_reply("log.tail", "{\"minLevel\":\"warn\"}");
    lines = tail_lines(root);
    TEST_ASSERT_TRUE(lines_have(lines, "filter-warn"));
    TEST_ASSERT_TRUE(lines_have(lines, "filter-config"));
    TEST_ASSERT_FALSE(lines_have(lines, "filter-info"));
    TEST_ASSERT_FALSE(lines_have(lines, "core ready"));
    json_decref(root);

    root = call_reply("log.tail", "{\"minLevel\":\"warn\",\"subsystems\":[\"config\"]}");
    lines = tail_lines(root);
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(lines));
    TEST_ASSERT_EQUAL_STRING("filter-config", line_text(json_array_get(lines, 0)));
    TEST_ASSERT_EQUAL_STRING("WARN", json_string_value(json_object_get(json_array_get(lines, 0), "level")));
    TEST_ASSERT_EQUAL_STRING("config",
                             json_string_value(json_object_get(json_array_get(lines, 0), "subsystem")));
    json_decref(root);
}


void test_logdb_opens_private_wal(void) {
    char path[200];
    struct stat st;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    attach_db(path, sizeof(path));
    pav_log("core", PAV_INFO, 0, "wal-line");
    pav_log_flush();
    TEST_ASSERT_EQUAL_INT(0, stat(path, &st));
    ASSERT_MODE(0600, st);
    TEST_ASSERT_EQUAL_INT64(2, db_int(path, "PRAGMA auto_vacuum"));
    {
        sqlite3 *db = NULL;
        sqlite3_stmt *stmt = NULL;

        TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, NULL));
        TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_prepare_v2(db, "PRAGMA journal_mode", -1, &stmt, NULL));
        TEST_ASSERT_EQUAL_INT(SQLITE_ROW, sqlite3_step(stmt));
        TEST_ASSERT_EQUAL_STRING("wal", (const char *)sqlite3_column_text(stmt, 0));
        sqlite3_finalize(stmt);
        sqlite3_close(db);
    }
}


void test_logdb_migrate_fresh_to_v1(void) {
    char path[200];

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    attach_db(path, sizeof(path));
    pav_log_flush();
    TEST_ASSERT_EQUAL_INT64(3, db_int(path, "PRAGMA user_version"));
    TEST_ASSERT_EQUAL_INT64(3, db_int(path, "SELECT count(*) FROM sqlite_master WHERE type='index' AND name IN "
                                            "('log_ts','log_session_seq','log_level_seq')"));
    TEST_ASSERT_EQUAL_INT64(1, db_int(path, "SELECT count(*) FROM sqlite_master WHERE type='table' AND name='watchdog'"));
    TEST_ASSERT_EQUAL_INT64(1, db_int(path, "SELECT count(*) FROM session WHERE source='run'"));
}


void test_watchdog_beat_fast_path_and_status(void) {
    json_t *root;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("watchdog.beat", "{\"op\":\"Tabulator.replaceData\"}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    json_decref(root);
    root = call_reply("watchdog.status", "{}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    TEST_ASSERT_TRUE(json_is_true(json_object_get(json_object_get(root, "data"), "jsArmed")));
    json_decref(root);
    pavillion_stop();
}


void test_logdb_newer_is_error(void) {
    char path[200];
    sqlite3 *db = NULL;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "%s/default.log.db", g_cfg_dir) < (int)sizeof(path));
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_open(path, &db));
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_exec(db, "PRAGMA user_version=99", NULL, NULL, NULL));
    sqlite3_close(db);
    TEST_ASSERT_EQUAL_INT(0, pav_log_set_workdir(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pav_log_thread_start());
    capture_stderr();
    TEST_ASSERT_EQUAL_INT(-1, pav_log_attach_profile(path));
    pav_log("core", PAV_DEBUG, 0, "after-newer");
    pav_log_flush();
    {
        char *err = take_stderr();

        /* No record this run: every level goes to stderr. */
        TEST_ASSERT_EQUAL_INT(1, count_text(err, "after-newer"));
        free(err);
    }
    TEST_ASSERT_EQUAL_INT64(99, db_int(path, "PRAGMA user_version"));
}


void test_logdb_batches_within_100ms(void) {
    char path[200];
    struct timespec ts = {0, 300L * 1000000L};

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    attach_db(path, sizeof(path));
    pav_log("core", PAV_INFO, 0, "batched-line");
    nanosleep(&ts, NULL);
    TEST_ASSERT_EQUAL_INT64(1, db_count(path, "batched-line"));
}


void test_logdb_error_flushes_sync(void) {
    char path[200];
    char *err;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    attach_db(path, sizeof(path));
    capture_stderr();
    pav_log("core", PAV_ERROR, 0, "sync-error-line");
    TEST_ASSERT_EQUAL_INT64(1, db_count(path, "sync-error-line"));
    err = take_stderr();
    TEST_ASSERT_EQUAL_INT(0, count_text(err, "sync-error-line")); /* DB only (H Lock) */
    free(err);
}


void test_logdb_shutdown_flushes(void) {
    char path[200];
    int i;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    attach_db(path, sizeof(path));
    for (i = 0; i < 700; i++) {
        pav_log("core", PAV_DEBUG, 1, "shutdown-row-%d", i);
    }
    pav_log_thread_shutdown();
    TEST_ASSERT_EQUAL_INT64(700, db_count(path, "shutdown-row-"));
    TEST_ASSERT_EQUAL_INT64(700, db_int(path, "SELECT count(DISTINCT seq) FROM log WHERE text LIKE 'shutdown-row-%'"));
}


void test_log_pre_attach_written_once(void) {
    char path[200];
    char *err;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pav_log_set_workdir(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pav_log_thread_start());
    capture_stderr();
    pav_log("core", PAV_INFO, 0, "early-marker-h1");
    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "%s/default.log.db", g_cfg_dir) < (int)sizeof(path));
    TEST_ASSERT_EQUAL_INT(0, pav_log_attach_profile(path));
    pav_log("core", PAV_INFO, 0, "late-marker-h1");
    pav_log_flush();
    err = take_stderr();
    free(err);
    TEST_ASSERT_EQUAL_INT64(1, db_count(path, "early-marker-h1"));
    TEST_ASSERT_EQUAL_INT64(1, db_count(path, "late-marker-h1"));
    TEST_ASSERT_TRUE(db_int(path, "SELECT seq FROM log WHERE text='early-marker-h1'") <
                     db_int(path, "SELECT seq FROM log WHERE text='late-marker-h1'"));
}


void test_log_seq_continues_across_runs(void) {
    char path[200];
    int64_t first_max;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    attach_db(path, sizeof(path));
    pav_log("core", PAV_INFO, 0, "run-one");
    pav_log_thread_shutdown();
    first_max = db_int(path, "SELECT max(seq) FROM log");
    TEST_ASSERT_TRUE(first_max > 0);

    pav_logring_reset();
    pav_log_client_rate_reset();
    TEST_ASSERT_EQUAL_INT(0, pav_log_set_workdir(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pav_log_thread_start());
    pav_log("core", PAV_INFO, 0, "run-two-early");
    TEST_ASSERT_EQUAL_INT(0, pav_log_attach_profile(path));
    pav_log("core", PAV_INFO, 0, "run-two-late");
    pav_log_thread_shutdown();
    TEST_ASSERT_EQUAL_INT64(first_max + 1, db_int(path, "SELECT seq FROM log WHERE text='run-two-early'"));
    TEST_ASSERT_EQUAL_INT64(first_max + 2, db_int(path, "SELECT seq FROM log WHERE text='run-two-late'"));
    TEST_ASSERT_EQUAL_INT64(2, db_int(path, "SELECT count(*) FROM session"));
}


void test_log_db_only_no_stderr(void) {
    char path[200];
    char *err;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    capture_stderr();
    TEST_ASSERT_EQUAL_INT(0, pav_log_set_workdir(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pav_log_thread_start());
    pav_log("core", PAV_INFO, 0, "pre-info-h4");
    pav_log("core", PAV_WARN, 0, "pre-warn-h4");
    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "%s/default.log.db", g_cfg_dir) < (int)sizeof(path));
    TEST_ASSERT_EQUAL_INT(0, pav_log_attach_profile(path));
    pav_log("core", PAV_DEBUG, 0, "post-debug-h4");
    pav_log("core", PAV_ERROR, 0, "post-error-h4");
    pav_log_flush();
    err = take_stderr();
    TEST_ASSERT_EQUAL_INT(0, count_text(err, "pre-info-h4"));
    /* H Lock 2026-10-19: once a workdir exists nothing reaches stderr. */
    TEST_ASSERT_EQUAL_INT(0, count_text(err, "pre-warn-h4"));
    TEST_ASSERT_EQUAL_INT(0, count_text(err, "post-debug-h4"));
    TEST_ASSERT_EQUAL_INT(0, count_text(err, "post-error-h4"));
    free(err);
    pav_log_thread_shutdown();
    TEST_ASSERT_EQUAL_INT64(1, db_int(path, "SELECT count(*) FROM log WHERE text='pre-warn-h4'"));
    TEST_ASSERT_EQUAL_INT64(1, db_int(path, "SELECT count(*) FROM log WHERE text='post-error-h4'"));
}


void test_log_before_workdir_stderr_only(void) {
    char *err;
    char path[160];
    struct stat st;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    capture_stderr();
    pav_log("core", PAV_INFO, 0, "stderr-only-h1");
    pav_log_flush();
    err = take_stderr();
    TEST_ASSERT_EQUAL_INT(1, count_text(err, "stderr-only-h1"));
    free(err);
    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "%s/default.log.db", g_cfg_dir) < (int)sizeof(path));
    TEST_ASSERT_TRUE(stat(path, &st) != 0);
}


void test_log_no_duplicate_after_profile_attach(void) {
    char path[200];
    char *err;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    capture_stderr();
    TEST_ASSERT_EQUAL_INT(0, pav_log_set_workdir(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pav_log_thread_start());
    pav_log("core", PAV_WARN, 0, "early-marker-h1");
    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "%s/default.log.db", g_cfg_dir) < (int)sizeof(path));
    TEST_ASSERT_EQUAL_INT(0, pav_log_attach_profile(path));
    pav_log("core", PAV_WARN, 0, "late-marker-h1");
    pav_log_thread_shutdown();
    err = take_stderr();
    TEST_ASSERT_EQUAL_INT(0, count_text(err, "early-marker-h1"));
    TEST_ASSERT_EQUAL_INT(0, count_text(err, "late-marker-h1"));
    free(err);
    TEST_ASSERT_EQUAL_INT64(1, db_count(path, "early-marker-h1"));
    TEST_ASSERT_EQUAL_INT64(1, db_count(path, "late-marker-h1"));
}


void test_logdb_error_wait_capped(void) {
    char path[200];
    sqlite3 *db = NULL;
    int64_t t0;
    int64_t took;
    char *err;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    attach_db(path, sizeof(path));
    pav_log_flush();
    /* Another writer holds the lock, so the commit cannot finish. */
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_open(path, &db));
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_exec(db, "BEGIN IMMEDIATE", NULL, NULL, NULL));
    capture_stderr();
    t0 = pav_now_ms();
    pav_log("core", PAV_ERROR, 0, "capped-error-line");
    took = pav_now_ms() - t0;
    TEST_ASSERT_TRUE(took >= 200);
    TEST_ASSERT_TRUE(took < 600);
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_exec(db, "COMMIT", NULL, NULL, NULL));
    sqlite3_close(db);
    pav_log_flush();
    err = take_stderr();
    free(err);
    TEST_ASSERT_EQUAL_INT64(1, db_count(path, "capped-error-line"));
}


void test_log_before_workdir_stderr_all_levels(void) {
    char *err;
    char path[160];
    struct stat st;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    capture_stderr();
    pav_log("core", PAV_DEBUG, 0, "stderr-debug-h4");
    pav_log("core", PAV_TRACE, 0, "stderr-trace-h4");
    pav_log_flush();
    err = take_stderr();
    TEST_ASSERT_EQUAL_INT(1, count_text(err, "stderr-debug-h4"));
    TEST_ASSERT_EQUAL_INT(1, count_text(err, "stderr-trace-h4"));
    free(err);
    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "%s/logs", g_cfg_dir) < (int)sizeof(path));
    TEST_ASSERT_TRUE(stat(path, &st) != 0);
}


void test_no_logs_dir_created(void) {
    char path[200];
    struct stat st;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    capture_stderr();
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pavillion_stop();
    pav_log_thread_shutdown();
    free(take_stderr());
    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "%s/logs", g_cfg_dir) < (int)sizeof(path));
    TEST_ASSERT_TRUE(stat(path, &st) != 0);
    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "%s/default.log.db", g_cfg_dir) < (int)sizeof(path));
    TEST_ASSERT_EQUAL_INT64(1, db_count(path, "core ready"));
}


void test_log_old_files_deleted(void) {
    char path[200];
    char logs[160];
    struct stat st;
    const char *names[] = {"default.log", "default.log.1", "pavillion.log"};
    size_t i;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_TRUE(snprintf(logs, sizeof(logs), "%s/logs", g_cfg_dir) < (int)sizeof(logs));
    TEST_ASSERT_EQUAL_INT(0, mkdir(logs, 0700));
    for (i = 0; i < 3; i++) {
        TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "%s/%s", logs, names[i]) < (int)sizeof(path));
        write_text(path, "old-file-line-h4\n");
    }
    capture_stderr();
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pavillion_stop();
    pav_log_thread_shutdown();
    free(take_stderr());
    TEST_ASSERT_TRUE(stat(logs, &st) != 0);
    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "%s/default.log.db", g_cfg_dir) < (int)sizeof(path));
    TEST_ASSERT_EQUAL_INT64(0, db_count(path, "old-file-line-h4"));
    TEST_ASSERT_EQUAL_INT64(1, db_count(path, "core ready"));
}


void test_log_old_files_delete_failure_warns(void) {
    char path[200];
    char logs[160];
    char dbpath[200];
    char *err;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_TRUE(snprintf(logs, sizeof(logs), "%s/logs", g_cfg_dir) < (int)sizeof(logs));
    TEST_ASSERT_EQUAL_INT(0, mkdir(logs, 0700));
    /* default.log is a non-empty directory, so remove() fails with ENOTEMPTY. */
    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "%s/default.log", logs) < (int)sizeof(path));
    TEST_ASSERT_EQUAL_INT(0, mkdir(path, 0700));
    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "%s/default.log/keep", logs) < (int)sizeof(path));
    write_text(path, "x\n");
    capture_stderr();
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pavillion_stop();
    pav_log_thread_shutdown();
    err = take_stderr();
    TEST_ASSERT_NULL(strstr(err, "cannot remove old log files")); /* DB only (H Lock) */
    free(err);
    TEST_ASSERT_TRUE(snprintf(dbpath, sizeof(dbpath), "%s/default.log.db", g_cfg_dir) < (int)sizeof(dbpath));
    TEST_ASSERT_EQUAL_INT64(1, db_count(dbpath, "cannot remove old log files"));
    TEST_ASSERT_EQUAL_INT64(1, db_count(dbpath, "core ready"));
}


void test_logdb_trim_to_cap_at_shutdown(void) {
    char path[200];
    int64_t bytes;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pav_log_set_cap_mb(1));
    attach_db(path, sizeof(path));
    log_megabytes(3, "cap");
    pav_log_thread_shutdown();
    bytes = db_int(path, "SELECT (SELECT page_count FROM pragma_page_count()) - "
                         "(SELECT freelist_count FROM pragma_freelist_count())") *
            db_int(path, "PRAGMA page_size");
    TEST_ASSERT_TRUE(bytes <= 1024 * 1024);
    TEST_ASSERT_TRUE(bytes > 512 * 1024);
    TEST_ASSERT_EQUAL_INT64(1, db_count(path, "cap-3071 "));
    TEST_ASSERT_EQUAL_INT64(0, db_count(path, "cap-0 "));
    /* incremental_vacuum gave the pages back. */
    TEST_ASSERT_TRUE(db_int(path, "PRAGMA freelist_count") < 16);
}


void test_logdb_trim_drops_empty_sessions(void) {
    char path[200];

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    attach_db(path, sizeof(path));
    pav_log("core", PAV_INFO, 0, "old-session-line");
    pav_log_thread_shutdown();
    TEST_ASSERT_EQUAL_INT(0, pav_log_set_cap_mb(1));
    TEST_ASSERT_EQUAL_INT(0, pav_log_set_workdir(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pav_log_thread_start());
    TEST_ASSERT_EQUAL_INT(0, pav_log_attach_profile(path));
    log_megabytes(2, "drop");
    pav_log_thread_shutdown();
    TEST_ASSERT_EQUAL_INT64(0, db_count(path, "old-session-line"));
    TEST_ASSERT_EQUAL_INT64(1, db_int(path, "SELECT count(*) FROM session"));
}


void test_log_stats_reports_size_records_oldest(void) {
    char path[200];
    PavLogStats st;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    attach_db(path, sizeof(path));
    pav_log("core", PAV_INFO, 0, "stats-a");
    pav_log("core", PAV_INFO, 0, "stats-b");
    pav_log_flush();
    TEST_ASSERT_EQUAL_INT(0, pav_log_stats(&st));
    TEST_ASSERT_EQUAL_INT64(2, st.records);
    TEST_ASSERT_TRUE(st.bytes > 0);
    TEST_ASSERT_EQUAL_INT64(db_int(path, "SELECT seq FROM log WHERE text='stats-a'"), st.oldest_seq);
    TEST_ASSERT_EQUAL_INT64(db_int(path, "SELECT ts FROM log WHERE text='stats-a'"), st.oldest_ts);
    TEST_ASSERT_EQUAL_INT(10, st.cap_mb);
}


void test_log_trim_preview_deletes_nothing(void) {
    char path[200];
    PavLogStats before;
    PavLogStats preview;
    PavLogStats after;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    attach_db(path, sizeof(path));
    log_megabytes(2, "prev");
    pav_log_flush();
    TEST_ASSERT_EQUAL_INT(0, pav_log_stats(&before));
    TEST_ASSERT_EQUAL_INT(0, pav_log_trim_preview(1, &preview));
    TEST_ASSERT_TRUE(preview.bytes <= 1024 * 1024);
    TEST_ASSERT_TRUE(preview.records > 0 && preview.records < before.records);
    TEST_ASSERT_TRUE(preview.oldest_seq > before.oldest_seq);
    TEST_ASSERT_EQUAL_INT(0, pav_log_stats(&after));
    TEST_ASSERT_EQUAL_INT64(before.records, after.records);
    TEST_ASSERT_EQUAL_INT(10, after.cap_mb);
}


void test_log_trim_now_uses_saved_cap(void) {
    char path[200];
    PavLogStats st;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pav_log_set_cap_mb(1));
    attach_db(path, sizeof(path));
    log_megabytes(3, "now");
    pav_log_flush();
    TEST_ASSERT_EQUAL_INT(0, pav_log_stats(&st));
    TEST_ASSERT_TRUE(st.bytes > 2 * 1024 * 1024);
    TEST_ASSERT_EQUAL_INT(0, pav_log_trim(0, &st));
    TEST_ASSERT_TRUE(st.bytes <= 1024 * 1024);
    TEST_ASSERT_EQUAL_INT(1, st.cap_mb);
    TEST_ASSERT_EQUAL_INT64(st.records, db_int(path, "SELECT count(*) FROM log"));
}


void test_log_trim_bad_mb(void) {
    char path[200];
    PavLogStats st;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    attach_db(path, sizeof(path));
    TEST_ASSERT_EQUAL_INT(-1, pav_log_trim(101, &st));
    TEST_ASSERT_EQUAL_INT(-1, pav_log_trim(-1, &st));
    TEST_ASSERT_EQUAL_INT(-1, pav_log_trim_preview(0, &st));
    TEST_ASSERT_EQUAL_INT(-1, pav_log_set_cap_mb(0));
    TEST_ASSERT_EQUAL_INT(-1, pav_log_set_cap_mb(101));
    TEST_ASSERT_EQUAL_INT(0, pav_log_stats(&st));
    TEST_ASSERT_EQUAL_INT(10, st.cap_mb);
}


void test_log_lines_one_batch(void) {
    struct timespec ts;
    int rc;

    memset(&g_lines_got, 0, sizeof(g_lines_got));
    open_log();
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    /* Flush the boot lines, then let their batch leave, so the next two
       lines share a fresh 100 ms batch. */
    pav_log_flush();
    usleep(200000);
    pav_on_event(lines_test_cb, &g_lines_got);
    pav_log("core", PAV_INFO, 0, "batch-a-h1");
    pav_log("core", PAV_INFO, 0, "batch-b-h1");

    pthread_mutex_lock(&g_ev_test_mu);
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += 2;
    while (!g_lines_got.hit) {
        rc = pthread_cond_timedwait(&g_ev_test_cv, &g_ev_test_mu, &ts);
        if (rc != 0) {
            break;
        }
    }
    pthread_mutex_unlock(&g_ev_test_mu);
    pav_on_event(NULL, NULL);

    TEST_ASSERT_EQUAL_INT(1, g_lines_got.hit);
    TEST_ASSERT_NOT_NULL(strstr(g_lines_got.json, "\"seq\""));
    TEST_ASSERT_NOT_NULL(strstr(g_lines_got.json, "batch-a-h1"));
    TEST_ASSERT_NOT_NULL(strstr(g_lines_got.json, "batch-b-h1"));
}


void test_log_client_sanitizes(void) {
    json_t *root;
    char msg[2001];
    char args[2100];
    char *text;
    char *at;

    open_log();
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));

    root = call_reply("log.client",
                      "{\"subsystem\":\"ui\",\"level\":\"error\",\"message\":\"a\\r\\nb\"}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    json_decref(root);

    memset(msg, 'b', 2000);
    msg[2000] = '\0';
    snprintf(args, sizeof(args),
             "{\"subsystem\":\"ui\",\"level\":\"info\",\"message\":\"%s\"}", msg);
    root = call_reply("log.client", args);
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    json_decref(root);

    text = read_log();
    TEST_ASSERT_NOT_NULL(strstr(text, "a\xE2\x8E\xAA" "b"));
    at = strstr(text, msg);
    TEST_ASSERT_NOT_NULL(at);
    TEST_ASSERT_EQUAL_CHAR('\n', at[2000]);
    free(text);
}


void test_log_export_filter(void) {
    char args[700];
    char path[160];
    char line[512];
    char other[512];
    char dotted[512];
    char *log_text;
    char *exported;
    json_t *root;
    json_t *data;
    struct stat st;

    open_log();
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_log("config", PAV_WARN, 0, "h3-alpha saved");
    pav_log("config", PAV_INFO, 0, "h3-alpha hidden-level");
    pav_log("core", PAV_WARN, 0, "h3-alpha other");
    pav_log("config", PAV_WARN, 0, "h3-beta");
    pav_log("config", PAV_WARN, 0, "h3 a.b kept");
    pav_log("config", PAV_WARN, 0, "h3 axb dropped");
    pav_log_flush();
    log_text = slurp(g_log_path);
    TEST_ASSERT_EQUAL_INT(0, line_with(log_text, "h3-alpha saved", line, sizeof(line)));
    TEST_ASSERT_EQUAL_INT(0, line_with(log_text, "h3-alpha other", other, sizeof(other)));
    TEST_ASSERT_EQUAL_INT(0, line_with(log_text, "h3 a.b kept", dotted, sizeof(dotted)));

    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "%s/h3-export.log", g_cfg_dir) < (int)sizeof(path));
    TEST_ASSERT_TRUE(snprintf(args, sizeof(args),
                              "{\"path\":\"%s\",\"filter\":{\"levels\":[\"WARN\"],\"subsystems\":[\"config\"],"
                              "\"text\":\"h3-alpha\"}}",
                              path) < (int)sizeof(args));
    root = call_reply("log.export", args);
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(json_object_get(data, "lines")));
    json_decref(root);
    exported = slurp(path);
    TEST_ASSERT_EQUAL_STRING(line, exported);
    free(exported);
    TEST_ASSERT_EQUAL_INT(0, stat(path, &st));
    ASSERT_MODE(0600, st);

    TEST_ASSERT_TRUE(snprintf(args, sizeof(args),
                              "{\"path\":\"%s\",\"filter\":{\"levels\":[\"WARN\"],\"subsystems\":[\"config\"],"
                              "\"text\":\"H3-ALPHA\"}}",
                              path) < (int)sizeof(args));
    root = call_reply("log.export", args);
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "lines")));
    json_decref(root);
    exported = slurp(path);
    TEST_ASSERT_EQUAL_STRING(line, exported);
    free(exported);

    TEST_ASSERT_TRUE(snprintf(args, sizeof(args),
                              "{\"path\":\"%s\",\"filter\":{\"levels\":[\"WARN\"],\"subsystems\":null,"
                              "\"text\":\"h3-alpha\"}}",
                              path) < (int)sizeof(args));
    root = call_reply("log.export", args);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_INT(2, (int)json_integer_value(json_object_get(data, "lines")));
    json_decref(root);
    exported = slurp(path);
    TEST_ASSERT_EQUAL_INT(0, strncmp(exported, line, strlen(line)));
    TEST_ASSERT_EQUAL_STRING(other, exported + strlen(line));
    TEST_ASSERT_NULL(strstr(exported, "hidden-level"));
    free(exported);

    TEST_ASSERT_TRUE(snprintf(args, sizeof(args),
                              "{\"path\":\"%s\",\"filter\":{\"levels\":[\"WARN\"],\"subsystems\":[\"config\"],"
                              "\"text\":\"a.b\"}}",
                              path) < (int)sizeof(args));
    root = call_reply("log.export", args);
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "lines")));
    json_decref(root);
    exported = slurp(path);
    TEST_ASSERT_EQUAL_STRING(dotted, exported);
    TEST_ASSERT_NULL(strstr(exported, "axb"));
    free(exported);

    TEST_ASSERT_TRUE(snprintf(args, sizeof(args),
                              "{\"path\":\"%s\",\"filter\":{\"levels\":[\"WARN\"],\"subsystems\":[],\"text\":\"\"}}",
                              path) < (int)sizeof(args));
    root = call_reply("log.export", args);
    TEST_ASSERT_EQUAL_INT(0, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "lines")));
    json_decref(root);
    exported = slurp(path);
    TEST_ASSERT_EQUAL_STRING("", exported);
    free(exported);

    root = call_reply("log.export", "{\"path\":\"h3-export.log\",\"filter\":{\"levels\":[\"WARN\"]}}");
    assert_call_error(root, "bad_args", "absolute");
    json_decref(root);
    free(log_text);
}


/* D-10: export.write_text writes the text whole, 0600, and checks the path. */
void test_export_write_text(void) {
    char args[700];
    char path[160];
    char *written;
    json_t *root;
    struct stat st;

    open_log();
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "%s/accounts.csv", g_cfg_dir) < (int)sizeof(path));
    TEST_ASSERT_TRUE(snprintf(args, sizeof(args), "{\"path\":\"%s\",\"text\":\"Number,Name\\n001,Caf\\u00e9\\n\"}", path) <
                     (int)sizeof(args));
    root = call_reply("export.write_text", args);
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    TEST_ASSERT_EQUAL_INT(22, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "bytes")));
    json_decref(root);
    written = slurp(path);
    TEST_ASSERT_EQUAL_STRING("Number,Name\n001,Caf\xc3\xa9\n", written);
    free(written);
    TEST_ASSERT_EQUAL_INT(0, stat(path, &st));
    ASSERT_MODE(0600, st);
    TEST_ASSERT_TRUE(snprintf(args, sizeof(args), "{\"path\":\"%s\"}", path) < (int)sizeof(args));
    root = call_reply("export.read_text", args);
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    TEST_ASSERT_EQUAL_STRING("Number,Name\n001,Caf\xc3\xa9\n",
                             json_string_value(json_object_get(json_object_get(root, "data"), "text")));
    json_decref(root);
    TEST_ASSERT_TRUE(snprintf(args, sizeof(args), "{\"path\":\"%s/missing.json\"}", g_cfg_dir) < (int)sizeof(args));
    root = call_reply("export.read_text", args);
    assert_call_error(root, "bad_args", "does not exist");
    json_decref(root);
    root = call_reply("export.read_text", "{}");
    assert_call_error(root, "bad_args", "requires");
    json_decref(root);

    root = call_reply("export.write_text", "{\"path\":\"rel.csv\",\"text\":\"x\"}");
    assert_call_error(root, "bad_args", "absolute");
    json_decref(root);
    TEST_ASSERT_TRUE(snprintf(args, sizeof(args), "{\"path\":\"%s/no-such-dir/a.csv\",\"text\":\"x\"}", g_cfg_dir) <
                     (int)sizeof(args));
    root = call_reply("export.write_text", args);
    assert_call_error(root, "bad_args", "directory");
    json_decref(root);
    TEST_ASSERT_TRUE(snprintf(args, sizeof(args), "{\"path\":\"%s\",\"text\":\"x\"}", g_cfg_dir) < (int)sizeof(args));
    root = call_reply("export.write_text", args);
    assert_call_error(root, "bad_args", "directory");
    json_decref(root);
    TEST_ASSERT_TRUE(snprintf(args, sizeof(args), "{\"path\":\"%s\",\"text\":1}", path) < (int)sizeof(args));
    root = call_reply("export.write_text", args);
    assert_call_error(root, "bad_args", "text");
    json_decref(root);
    root = call_reply("export.write_text", "{\"text\":\"x\"}");
    assert_call_error(root, "bad_args", "requires");
    json_decref(root);
}


/* D-9: export.write_bytes writes the decoded PNG, 0600, and checks the path. */
void test_export_write_bytes(void) {
    char args[700];
    char path[160];
    char *written;
    json_t *root;
    struct stat st;
    static const unsigned char sig[8] = {0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a};

    open_log();
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "%s/icon.png", g_cfg_dir) < (int)sizeof(path));
    TEST_ASSERT_TRUE(snprintf(args, sizeof(args), "{\"path\":\"%s\",\"base64\":\"iVBORw0KGgo=\"}", path) <
                     (int)sizeof(args));
    root = call_reply("export.write_bytes", args);
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    TEST_ASSERT_EQUAL_INT(8, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "bytes")));
    json_decref(root);
    written = slurp(path);
    TEST_ASSERT_EQUAL_MEMORY(sig, written, sizeof(sig));
    free(written);
    TEST_ASSERT_EQUAL_INT(0, stat(path, &st));
    TEST_ASSERT_EQUAL_INT(8, (int)st.st_size);
    ASSERT_MODE(0600, st);

    root = call_reply("export.write_bytes", "{\"path\":\"rel.png\",\"base64\":\"iVBORw0KGgo=\"}");
    assert_call_error(root, "bad_args", "absolute");
    json_decref(root);
    root = call_reply("export.write_bytes", "{\"path\":\"/tmp/icon.png\"}");
    assert_call_error(root, "bad_args", "requires");
    json_decref(root);
    TEST_ASSERT_TRUE(snprintf(args, sizeof(args), "{\"path\":\"%s\",\"base64\":\"@@@@\"}", path) < (int)sizeof(args));
    root = call_reply("export.write_bytes", args);
    assert_call_error(root, "bad_args", "valid");
    json_decref(root);
}


void test_log_redacts_known_secret_shapes(void) {
    json_t *root;
    char *text;

    open_log();
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_log("http", PAV_DEBUG, 1, "%s", "header Authorization: Basic dXNlcjpwYXNzd29yZA==");
    pav_log("http", PAV_DEBUG, 1, "%s", "sent Bearer abcdef0123456789xyz now");
    pav_log("http", PAV_TRACE, 1, "%s", "GET https://mail.example.com/jmap?access_token=s3cr3tQ&x=1 -> 200");
    pav_log("config", PAV_DEBUG, 1, "%s", "pref apiKey=hunter2value saved");
    pav_log("config", PAV_DEBUG, 1, "%s", "{\"password\": \"pw-fixture-9\"}");
    pav_log("account", PAV_INFO, 1, "%s", "added user@example.com");
    pav_log("account", PAV_DEBUG, 1, "%s", "debug user2@example.com");
    pav_log("auth", PAV_INFO, 1, "%s", "auth basic apply ok");
    pav_log("http", PAV_DEBUG, 1, "%s", "GET https://alice:pa55-userinfo@mail.example.com/jmap -> 401");
    pav_log("http", PAV_INFO, 1, "%s", "server http://bob@files.example.com:8080/dav");
    root = call_reply("log.client",
                      "{\"subsystem\":\"ui\",\"level\":\"info\",\"message\":\"token=tok-fixture-7 for c@d.org\"}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    json_decref(root);
    root = call_reply("prefs.ui.set", "{\"zoom\":{\"log\":1.1},\"proxyPassword\":\"pref-secret-5\"}");
    json_decref(root);
    text = read_log();
    TEST_ASSERT_NULL(strstr(text, "dXNlcjpwYXNzd29yZA"));
    TEST_ASSERT_NULL(strstr(text, "abcdef0123456789xyz"));
    TEST_ASSERT_NULL(strstr(text, "s3cr3tQ"));
    TEST_ASSERT_NULL(strstr(text, "access_token"));
    TEST_ASSERT_NULL(strstr(text, "hunter2value"));
    TEST_ASSERT_NULL(strstr(text, "pw-fixture-9"));
    TEST_ASSERT_NULL(strstr(text, "tok-fixture-7"));
    TEST_ASSERT_NULL(strstr(text, "pref-secret-5"));
    TEST_ASSERT_NULL(strstr(text, "user@example.com"));
    TEST_ASSERT_NULL(strstr(text, "c@d.org"));
    TEST_ASSERT_NOT_NULL(strstr(text, "debug user2@example.com"));
    TEST_ASSERT_NOT_NULL(strstr(text, "https://mail.example.com/jmap?[redacted]"));
    TEST_ASSERT_NOT_NULL(strstr(text, "added [email]"));
    TEST_ASSERT_NOT_NULL(strstr(text, "auth basic apply ok"));
    TEST_ASSERT_NULL(strstr(text, "pa55-userinfo"));
    TEST_ASSERT_NULL(strstr(text, "alice"));
    TEST_ASSERT_NULL(strstr(text, "bob@"));
    TEST_ASSERT_NOT_NULL(strstr(text, "https://[redacted]@mail.example.com/jmap -> 401"));
    TEST_ASSERT_NOT_NULL(strstr(text, "http://[redacted]@files.example.com:8080/dav"));
    free(text);
}


void test_log_points_lifecycle_and_commands(void) {
    json_t *root;
    char *text;

    open_log();
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("no.such.command", "{}");
    json_decref(root);
    root = call_reply("prefs.set", "{\"timezone\":\"UTC\"}");
    json_decref(root);
    pavillion_stop();
    text = read_log();
    TEST_ASSERT_NOT_NULL(strstr(text, " INFO  core  started: api "));
    TEST_ASSERT_NOT_NULL(strstr(text, " INFO  core  profile default attaching"));
    TEST_ASSERT_NOT_NULL(strstr(text, " INFO  core  core ready: profile default"));
    TEST_ASSERT_NOT_NULL(strstr(text, " WARN  dispatch  unknown command no.such.command"));
    TEST_ASSERT_NOT_NULL(strstr(text, " DEBUG config  prefs set: timezone"));
    TEST_ASSERT_NOT_NULL(strstr(text, " INFO  core  stopping"));
    TEST_ASSERT_NOT_NULL(strstr(text, " INFO  core  stopped"));
    free(text);
}


void test_log_repeats_collapse_on_different_line(void) {
    char *text;
    int i;

    open_log();
    for (i = 0; i < 5; i++) {
        pav_log("window", PAV_DEBUG, 0, "same-line");
    }
    pav_log("window", PAV_DEBUG, 0, "other-line");
    pav_log("window", PAV_INFO, 0, "other-line");
    pav_log("core", PAV_INFO, 0, "other-line");
    text = read_log();
    TEST_ASSERT_EQUAL_INT(1, count_in(text, "same-line"));
    TEST_ASSERT_NOT_NULL(strstr(text, " DEBUG window  previous line repeated 4 times"));
    /* Same text at another level or subsystem is a different line. */
    TEST_ASSERT_EQUAL_INT(3, count_in(text, "other-line"));
    TEST_ASSERT_EQUAL_INT(1, count_in(text, "previous line repeated"));
    TEST_ASSERT_TRUE(strstr(text, "repeated 4 times") < strstr(text, "other-line"));
    free(text);
}


void test_log_repeats_flush_at_shutdown(void) {
    char *text;
    int i;

    open_log();
    pav_log("store", PAV_WARN, 0, "warn-repeat");
    for (i = 0; i < 9; i++) {
        pav_log("store", PAV_WARN, 0, "warn-repeat");
    }
    text = read_log();
    TEST_ASSERT_EQUAL_INT(1, count_in(text, "warn-repeat"));
    TEST_ASSERT_NOT_NULL(strstr(text, " WARN  store  previous line repeated 9 times"));
    free(text);
}


void test_log_query_pages_before_seq(void) {
    json_t *root;
    json_t *lines;
    json_int_t oldest;
    size_t i;
    char args[128];
    int got = 0;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    start_core_db();
    for (i = 0; i < 12000; i++) {
        pav_log("core", PAV_DEBUG, 1, "page-row-%d", (int)i);
    }
    /* The ring holds 10,000 lines; older ones come only from log.db. */
    root = call_reply("log.tail", "{\"limit\":1}");
    json_decref(root);
    lines = query_lines("{\"limit\":5000,\"text\":\"page-row-\"}", &root);
    TEST_ASSERT_EQUAL_INT(5000, (int)json_array_size(lines));
    TEST_ASSERT_EQUAL_STRING("page-row-11999",
                             json_string_value(json_object_get(json_array_get(lines, 4999), "text")));
    for (i = 1; i < 5000; i++) {
        TEST_ASSERT_TRUE(line_seq(lines, i - 1) < line_seq(lines, i));
    }
    oldest = line_seq(lines, 0);
    json_decref(root);
    for (;;) {
        snprintf(args, sizeof(args), "{\"limit\":5000,\"text\":\"page-row-\",\"beforeSeq\":%lld}", (long long)oldest);
        lines = query_lines(args, &root);
        got += (int)json_array_size(lines);
        if (json_array_size(lines) == 0) {
            json_decref(root);
            break;
        }
        TEST_ASSERT_TRUE(line_seq(lines, json_array_size(lines) - 1) < oldest);
        oldest = line_seq(lines, 0);
        if (json_array_size(lines) < 5000) {
            TEST_ASSERT_EQUAL_STRING("page-row-0", json_string_value(json_object_get(json_array_get(lines, 0), "text")));
            json_decref(root);
            break;
        }
        json_decref(root);
    }
    TEST_ASSERT_EQUAL_INT(7000, got);
    stop_core_db();
}


void test_log_query_since_until(void) {
    json_t *root;
    json_t *lines;
    char args[200];
    char path[200];
    sqlite3 *db = NULL;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    start_core_db();
    stop_core_db();
    /* Rows at known times: 1000, 2000, 3000 ms. */
    TEST_ASSERT_TRUE(snprintf(path, sizeof(path), "%s/default.log.db", g_cfg_dir) < (int)sizeof(path));
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_open(path, &db));
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_exec(db,
                                                  "INSERT INTO log (seq, ts, session, level, subsystem, text) VALUES "
                                                  "(100001, 1000, 1, 2, 'core', 'range-a'),"
                                                  "(100002, 2000, 1, 2, 'core', 'range-b'),"
                                                  "(100003, 3000, 1, 2, 'core', 'range-c')",
                                                  NULL, NULL, NULL));
    sqlite3_close(db);
    start_core_db();
    snprintf(args, sizeof(args), "{\"limit\":100,\"text\":\"range-\",\"since\":2000,\"until\":3000}");
    lines = query_lines(args, &root);
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(lines));
    TEST_ASSERT_EQUAL_STRING("range-b", json_string_value(json_object_get(json_array_get(lines, 0), "text")));
    json_decref(root);
    lines = query_lines("{\"limit\":100,\"text\":\"range-\",\"since\":2000}", &root);
    TEST_ASSERT_EQUAL_INT(2, (int)json_array_size(lines));
    json_decref(root);
    lines = query_lines("{\"limit\":100,\"text\":\"range-\",\"until\":2000}", &root);
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(lines));
    TEST_ASSERT_EQUAL_STRING("range-a", json_string_value(json_object_get(json_array_get(lines, 0), "text")));
    json_decref(root);
    stop_core_db();
}


void test_log_query_filters(void) {
    json_t *root;
    json_t *lines;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    start_core_db();
    pav_log("core", PAV_WARN, 0, "filt-warn");
    pav_log("ui", PAV_INFO, 0, "filt-info");
    pav_log("ui", PAV_TRACE, 0, "filt-trace");
    lines = query_lines("{\"limit\":100,\"text\":\"FILT-\",\"levels\":[\"WARN\",\"TRACE\"]}", &root);
    TEST_ASSERT_EQUAL_INT(2, (int)json_array_size(lines));
    TEST_ASSERT_EQUAL_STRING("WARN", json_string_value(json_object_get(json_array_get(lines, 0), "level")));
    TEST_ASSERT_EQUAL_STRING("TRACE", json_string_value(json_object_get(json_array_get(lines, 1), "level")));
    json_decref(root);
    lines = query_lines("{\"limit\":100,\"text\":\"filt-\",\"subsystems\":[\"ui\"]}", &root);
    TEST_ASSERT_EQUAL_INT(2, (int)json_array_size(lines));
    json_decref(root);
    lines = query_lines("{\"limit\":100,\"text\":\"filt-\",\"levels\":[]}", &root);
    TEST_ASSERT_EQUAL_INT(0, (int)json_array_size(lines));
    json_decref(root);
    lines = query_lines("{\"limit\":1,\"text\":\"filt-\"}", &root);
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(lines));
    TEST_ASSERT_EQUAL_STRING("filt-trace", json_string_value(json_object_get(json_array_get(lines, 0), "text")));
    json_decref(root);
    stop_core_db();
}


void test_log_query_session_current_previous_all(void) {
    json_t *root;
    json_t *lines;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    start_core_db();
    lines = query_lines("{\"limit\":100,\"session\":\"previous\"}", &root);
    TEST_ASSERT_EQUAL_INT(0, (int)json_array_size(lines));
    json_decref(root);
    pav_log("core", PAV_INFO, 0, "sess-one");
    stop_core_db();
    start_core_db();
    pav_log("core", PAV_INFO, 0, "sess-two");
    lines = query_lines("{\"limit\":100,\"text\":\"sess-\",\"session\":\"current\"}", &root);
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(lines));
    TEST_ASSERT_EQUAL_STRING("sess-two", json_string_value(json_object_get(json_array_get(lines, 0), "text")));
    json_decref(root);
    lines = query_lines("{\"limit\":100,\"text\":\"sess-\",\"session\":\"previous\"}", &root);
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(lines));
    TEST_ASSERT_EQUAL_STRING("sess-one", json_string_value(json_object_get(json_array_get(lines, 0), "text")));
    json_decref(root);
    lines = query_lines("{\"limit\":100,\"text\":\"sess-\",\"session\":\"all\"}", &root);
    TEST_ASSERT_EQUAL_INT(2, (int)json_array_size(lines));
    json_decref(root);
    lines = query_lines("{\"limit\":100,\"text\":\"sess-\",\"session\":1}", &root);
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(lines));
    json_decref(root);
    stop_core_db();
}


void test_log_query_bad_args(void) {
    static const char *const bad_args[] = {
        "{}", "{\"limit\":0}", "{\"limit\":10001}", "{\"limit\":5,\"beforeSeq\":0}",
        "{\"limit\":5,\"since\":-1}", "{\"limit\":5,\"until\":\"x\"}", "{\"limit\":5,\"session\":\"later\"}",
        "{\"limit\":5,\"levels\":[\"LOUD\"]}", "{\"limit\":5,\"subsystems\":7}", "{\"limit\":5,\"bogus\":1}",
    };
    size_t i;
    json_t *root;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    start_core_db();
    for (i = 0; i < sizeof(bad_args) / sizeof(bad_args[0]); i++) {
        root = call_reply("log.query", bad_args[i]);
        assert_call_error(root, "bad_args", NULL);
        json_decref(root);
    }
    stop_core_db();
}


void test_log_export_reads_db(void) {
    json_t *root;
    char out[200];
    char args[400];
    char *text;
    int i;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    start_core_db();
    for (i = 0; i < 10500; i++) {
        pav_log("core", PAV_DEBUG, 1, "exp-row-%d.", i);
    }
    TEST_ASSERT_TRUE(snprintf(out, sizeof(out), "%s/export.log", g_cfg_dir) < (int)sizeof(out));
    snprintf(args, sizeof(args),
             "{\"path\":\"%s\",\"filter\":{\"levels\":[\"DEBUG\"],\"text\":\"exp-row-\",\"session\":\"current\"}}", out);
    root = call_reply("log.export", args);
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    TEST_ASSERT_EQUAL_INT(10500, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "lines")));
    json_decref(root);
    text = slurp(out);
    /* Older than the ring, and in order, as UTC C-CORE lines. */
    TEST_ASSERT_NOT_NULL(strstr(text, " DEBUG core  exp-row-0.\n"));
    TEST_ASSERT_TRUE(strstr(text, "exp-row-0.") < strstr(text, "exp-row-10499."));
    TEST_ASSERT_EQUAL_CHAR('Z', text[23]);
    free(text);
    stop_core_db();
}


void test_log_trim_apply_saves_pref(void) {
    json_t *root;
    json_t *data;
    char path[200];
    json_error_t jerr;
    json_t *profile;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    start_core_db();
    log_megabytes(3, "apply");
    root = call_reply("log.stats", "{}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    TEST_ASSERT_EQUAL_INT(10, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "capMb")));
    json_decref(root);
    root = call_reply("log.trim_preview", "{\"mb\":1}");
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_integer_value(json_object_get(data, "bytes")) <= 1024 * 1024);
    TEST_ASSERT_NULL(json_object_get(data, "capMb"));
    json_decref(root);
    root = call_reply("log.trim", "{\"mb\":1}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(json_object_get(data, "capMb")));
    TEST_ASSERT_TRUE(json_integer_value(json_object_get(data, "bytes")) <= 1024 * 1024);
    TEST_ASSERT_TRUE(json_is_integer(json_object_get(data, "oldestSeq")));
    json_decref(root);
    snprintf(path, sizeof(path), "%s/profiles/default.json", g_cfg_dir);
    profile = json_load_file(path, 0, &jerr);
    TEST_ASSERT_NOT_NULL(profile);
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(
                                 json_object_get(json_object_get(profile, "preferences"), "log_max_mb")));
    json_decref(profile);
    root = call_reply("log.trim", "{\"mb\":0}");
    assert_call_error(root, "bad_args", "mb");
    json_decref(root);
    root = call_reply("log.trim_preview", "{}");
    assert_call_error(root, "bad_args", "mb");
    json_decref(root);
    stop_core_db();
    /* The saved cap is read at the next start. */
    start_core_db();
    root = call_reply("log.stats", "{}");
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "capMb")));
    json_decref(root);
    stop_core_db();
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_logring_wraps_at_capacity);
    RUN_TEST(test_log_tail_since_seq);
    RUN_TEST(test_log_tail_filters_level);
    RUN_TEST(test_logdb_opens_private_wal);
    RUN_TEST(test_logdb_migrate_fresh_to_v1);
    RUN_TEST(test_watchdog_beat_fast_path_and_status);
    RUN_TEST(test_logdb_newer_is_error);
    RUN_TEST(test_logdb_batches_within_100ms);
    RUN_TEST(test_logdb_error_flushes_sync);
    RUN_TEST(test_logdb_shutdown_flushes);
    RUN_TEST(test_log_pre_attach_written_once);
    RUN_TEST(test_log_seq_continues_across_runs);
    RUN_TEST(test_log_db_only_no_stderr);
    RUN_TEST(test_log_before_workdir_stderr_only);
    RUN_TEST(test_log_no_duplicate_after_profile_attach);
    RUN_TEST(test_logdb_error_wait_capped);
    RUN_TEST(test_log_before_workdir_stderr_all_levels);
    RUN_TEST(test_no_logs_dir_created);
    RUN_TEST(test_log_old_files_deleted);
    RUN_TEST(test_log_old_files_delete_failure_warns);
    RUN_TEST(test_logdb_trim_to_cap_at_shutdown);
    RUN_TEST(test_logdb_trim_drops_empty_sessions);
    RUN_TEST(test_log_stats_reports_size_records_oldest);
    RUN_TEST(test_log_trim_preview_deletes_nothing);
    RUN_TEST(test_log_trim_now_uses_saved_cap);
    RUN_TEST(test_log_trim_bad_mb);
    RUN_TEST(test_log_lines_one_batch);
    RUN_TEST(test_log_client_sanitizes);
    RUN_TEST(test_log_export_filter);
    RUN_TEST(test_export_write_text);
    RUN_TEST(test_export_write_bytes);
    RUN_TEST(test_log_redacts_known_secret_shapes);
    RUN_TEST(test_log_points_lifecycle_and_commands);
    RUN_TEST(test_log_repeats_collapse_on_different_line);
    RUN_TEST(test_log_repeats_flush_at_shutdown);
    RUN_TEST(test_log_query_pages_before_seq);
    RUN_TEST(test_log_query_since_until);
    RUN_TEST(test_log_query_filters);
    RUN_TEST(test_log_query_session_current_previous_all);
    RUN_TEST(test_log_query_bad_args);
    RUN_TEST(test_log_export_reads_db);
    RUN_TEST(test_log_trim_apply_saves_pref);
    return UNITY_END();
}
