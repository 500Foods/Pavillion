#include "harness.h"
#include "unity.h"


void test_writes_are_serial_fifo(void) {
    char path[160];
    static int ids[4] = {0, 1, 2, 3};
    int i;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    snprintf(path, sizeof(path), "%s/mail.sqlite", g_cfg_dir);
    open_v1(path);
    g_seq_n = 0;
    pav_db_writer_hold(1);
    for (i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_INT(0, pav_db_write(seq_job, &ids[i], NULL, NULL));
    }
    pav_db_writer_hold(0);
    TEST_ASSERT_EQUAL_INT(0, pav_db_drain());
    TEST_ASSERT_EQUAL_INT(4, g_seq_n);
    for (i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_INT(i, g_seq[i]);
    }
    close_test_store();
}


void test_write_batch_one_transaction(void) {
    char path[160];
    int i;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    snprintf(path, sizeof(path), "%s/mail.sqlite", g_cfg_dir);
    open_v1(path);
    g_batch_n = 0;
    pav_db_writer_hold(1);
    for (i = 0; i < 3; i++) {
        TEST_ASSERT_EQUAL_INT(0, pav_db_write(note_batch_job, NULL, NULL, NULL));
    }
    pav_db_writer_hold(0);
    TEST_ASSERT_EQUAL_INT(0, pav_db_drain());
    TEST_ASSERT_EQUAL_INT(3, g_batch_n);
    TEST_ASSERT_TRUE(g_batch_ids[0] > 0);
    TEST_ASSERT_EQUAL_INT(g_batch_ids[0], g_batch_ids[1]);
    TEST_ASSERT_EQUAL_INT(g_batch_ids[0], g_batch_ids[2]);
    close_test_store();
}


void test_failed_job_rolls_back_alone(void) {
    char path[160];
    static int fail = 1;
    int first;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    snprintf(path, sizeof(path), "%s/mail.sqlite", g_cfg_dir);
    open_v1(path);
    g_batch_n = 0;
    pav_db_writer_hold(1);
    TEST_ASSERT_EQUAL_INT(0, pav_db_write(insert_key_job, "a", NULL, NULL));
    TEST_ASSERT_EQUAL_INT(0, pav_db_write(insert_key_job, "b", NULL, NULL));
    TEST_ASSERT_EQUAL_INT(0, pav_db_write(fail_key_job, &fail, NULL, NULL));
    pav_db_writer_hold(0);
    TEST_ASSERT_EQUAL_INT(0, pav_db_drain());
    TEST_ASSERT_EQUAL_INT(6, g_batch_n);
    first = g_batch_ids[0];
    TEST_ASSERT_EQUAL_INT(first, g_batch_ids[1]);
    TEST_ASSERT_EQUAL_INT(first, g_batch_ids[2]);
    TEST_ASSERT_TRUE(g_batch_ids[3] != first);
    TEST_ASSERT_TRUE(g_batch_ids[4] != g_batch_ids[3]);
    TEST_ASSERT_TRUE(g_batch_ids[5] != g_batch_ids[4]);
    close_test_store();
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM kv WHERE key='a'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM kv WHERE key='b'"));
    TEST_ASSERT_EQUAL_INT(0, scalar_int(path, "SELECT count(*) FROM kv WHERE key='c'"));
}


void test_read_conn_refuses_insert(void) {
    char path[160];
    PavDbRead *read = NULL;
    sqlite3_stmt *stmt = NULL;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    snprintf(path, sizeof(path), "%s/mail.sqlite", g_cfg_dir);
    open_v1(path);
    TEST_ASSERT_EQUAL_INT(0, pav_db_read_begin(&read));
    TEST_ASSERT_EQUAL_INT(
        -1, pav_db_prepare(pav_db_read_handle(read), "badins", "INSERT INTO kv(key,value) VALUES('a','b')", &stmt));
    TEST_ASSERT_NULL(stmt);
    TEST_ASSERT_EQUAL_INT(
        0, pav_db_prepare(pav_db_read_handle(read), "oksel", "SELECT count(*) FROM kv", &stmt));
    TEST_ASSERT_EQUAL_INT(SQLITE_ROW, pav_db_step(stmt));
    pav_db_read_end(read);
    close_test_store();
}


void test_concurrent_reads_during_write_no_busy(void) {
    char path[160];
    static int ids[10000];
    pthread_t threads[4];
    int i;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    snprintf(path, sizeof(path), "%s/mail.sqlite", g_cfg_dir);
    open_v1(path);
    g_write_fail = 0;
    g_read_fail = 0;
    g_busy_hits = 0;
    pav_db_writer_hold(1);
    for (i = 0; i < 10000; i++) {
        ids[i] = i;
        TEST_ASSERT_EQUAL_INT(0, pav_db_write(put_n_job, &ids[i], NULL, NULL));
    }
    for (i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_INT(0, pthread_create(&threads[i], NULL, read_loop, NULL));
    }
    pav_db_writer_hold(0);
    TEST_ASSERT_EQUAL_INT(0, pav_db_drain());
    for (i = 0; i < 4; i++) {
        pthread_join(threads[i], NULL);
    }
    TEST_ASSERT_EQUAL_INT(0, g_busy_hits);
    TEST_ASSERT_EQUAL_INT(0, g_write_fail);
    TEST_ASSERT_EQUAL_INT(0, g_read_fail);
    close_test_store();
    TEST_ASSERT_EQUAL_INT(10000, scalar_int(path, "SELECT count(*) FROM kv"));
}


void test_writer_busy_retries_once(void) {
    char path[160];
    int before;
    int rc;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    snprintf(path, sizeof(path), "%s/mail.sqlite", g_cfg_dir);
    open_v1(path);
    g_busy_calls = 0;
    before = pav_db_busy_checkpoints();
    rc = pav_db_call(busy_job, NULL);
    TEST_ASSERT_EQUAL_INT(SQLITE_BUSY, rc);
    TEST_ASSERT_EQUAL_INT(2, g_busy_calls);
    TEST_ASSERT_EQUAL_INT(before + 1, pav_db_busy_checkpoints());
    close_test_store();
}


void test_store_writer_stack_is_512kb(void) {
#ifdef _WIN32
    TEST_IGNORE_MESSAGE("winpthreads cannot read a thread stack size");
#endif
    char path[160];
    size_t stack = 0;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    snprintf(path, sizeof(path), "%s/mail.sqlite", g_cfg_dir);
    open_v1(path);
    TEST_ASSERT_EQUAL_INT(0, pav_db_writer_stack(&stack));
#if defined(__APPLE__)
    /* pthread_get_stacksize_np counts the guard page; the request is still 512 KiB. */
    TEST_ASSERT_TRUE(stack >= 512u * 1024u && stack < 512u * 1024u + 64u * 1024u);
#else
    TEST_ASSERT_EQUAL_INT(512 * 1024, (int)stack);
#endif
    close_test_store();
}


void test_migrate_fresh_to_v1(void) {
    char path[160];
    static const char *names[] = {
        "activity", "account_state", "remote_account", "identity", "mailbox", "sync_state", "kv",
        "email", "body_cache", "email_fts", "outbox", "draft_local", "icon_asset", "icon_meta",
    };
    size_t i;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    snprintf(path, sizeof(path), "%s/mail.sqlite", g_cfg_dir);
    open_v1(path);
    TEST_ASSERT_EQUAL_INT(17, user_version(path));
    TEST_ASSERT_EQUAL_INT(PAV_STORE_TABLES, user_table_count(path));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM pragma_table_info('icon_meta') WHERE name='family'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM pragma_table_info('body_cache') WHERE name='store_version'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM pragma_table_info('body_cache') WHERE name='word_count'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM pragma_table_info('body_cache') WHERE name='reading_grade'"));
    TEST_ASSERT_TRUE(journal_is_wal(path));
    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        TEST_ASSERT_TRUE(table_exists(path, names[i]));
    }
    close_test_store();
}


void test_migrate_is_idempotent(void) {
    char path[160];
    char err[256];
    sqlite3 *raw = NULL;
    PavStore *store = NULL;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    snprintf(path, sizeof(path), "%s/mail.sqlite", g_cfg_dir);
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_open_v2(path, &raw, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL));
    TEST_ASSERT_EQUAL_INT(
        SQLITE_OK,
        sqlite3_exec(raw,
                     "CREATE TABLE activity ("
                     "id INTEGER PRIMARY KEY, kind TEXT NOT NULL, account_id TEXT, title TEXT NOT NULL, "
                     "detail TEXT, state TEXT NOT NULL, started_ms INTEGER NOT NULL, ended_ms INTEGER, "
                     "prog_done INTEGER, prog_total INTEGER, prog_unit TEXT, eta_ms INTEGER, "
                     "cancellable INTEGER NOT NULL, error TEXT, parent_id INTEGER, "
                     "dismissed INTEGER NOT NULL DEFAULT 0)",
                     NULL, NULL, NULL));
    TEST_ASSERT_EQUAL_INT(
        SQLITE_OK,
        sqlite3_exec(raw,
                     "INSERT INTO activity (id, kind, title, state, started_ms, ended_ms, cancellable) "
                     "VALUES (7, 'sync.mail', 'kept', 'done', 1, 2, 0)",
                     NULL, NULL, NULL));
    sqlite3_close(raw);
    raw = NULL;
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_store_open(&store, "sqlite", path, err, sizeof(err)), err);
    g_test_store = store;
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_store_migrate(store, err, sizeof(err)), err);
    TEST_ASSERT_EQUAL_INT(17, user_version(path));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM activity WHERE id=7 AND title='kept'"));
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_store_migrate(store, err, sizeof(err)), err);
    TEST_ASSERT_EQUAL_INT(17, user_version(path));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM activity WHERE id=7 AND title='kept'"));
    TEST_ASSERT_EQUAL_INT(PAV_STORE_TABLES, user_table_count(path));
    close_test_store();
}


void test_newer_db_is_error(void) {
    char path[160];
    char err[256];
    sqlite3 *raw = NULL;
    PavStore *store = NULL;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    snprintf(path, sizeof(path), "%s/mail.sqlite", g_cfg_dir);
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_open_v2(path, &raw, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL));
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_exec(raw, "PRAGMA user_version = 18", NULL, NULL, NULL));
    sqlite3_close(raw);
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_store_open(&store, "sqlite", path, err, sizeof(err)), err);
    g_test_store = store;
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT(-1, pav_store_migrate(store, err, sizeof(err)));
    TEST_ASSERT_NOT_NULL(strstr(err, "18"));
    TEST_ASSERT_NOT_NULL(strstr(err, "17"));
    TEST_ASSERT_NOT_NULL(strstr(err, "newer"));
    close_test_store();
}


void test_migrate_v1_to_v2(void) {
    char path[160];
    char err[256];
    char *sql;
    char *errmsg = NULL;
    sqlite3 *raw = NULL;
    PavStore *store = NULL;
    int rc;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    snprintf(path, sizeof(path), "%s/mail.sqlite", g_cfg_dir);
    sql = slurp("core/src/migrations/001_accounts.sql");
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_open_v2(path, &raw, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL));
    rc = sqlite3_exec(raw, sql, NULL, NULL, &errmsg);
    free(sql);
    TEST_ASSERT_EQUAL_INT_MESSAGE(SQLITE_OK, rc, errmsg != NULL ? errmsg : "");
    sqlite3_free(errmsg);
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_exec(raw, "PRAGMA user_version = 1", NULL, NULL, NULL));
    TEST_ASSERT_EQUAL_INT(
        SQLITE_OK,
        sqlite3_exec(raw,
                     "INSERT INTO activity (id, kind, title, state, started_ms, ended_ms, cancellable) "
                     "VALUES (4, 'sync.mail', 'kept-v1', 'done', 1, 2, 0);"
                     "INSERT INTO kv (key, value) VALUES ('keep', 'yes');",
                     NULL, NULL, NULL));
    sqlite3_close(raw);
    TEST_ASSERT_EQUAL_INT(1, user_version(path));
    TEST_ASSERT_FALSE(table_exists(path, "email"));

    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_store_open(&store, "sqlite", path, err, sizeof(err)), err);
    g_test_store = store;
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_store_migrate(store, err, sizeof(err)), err);
    TEST_ASSERT_EQUAL_INT(17, user_version(path));
    TEST_ASSERT_TRUE(table_exists(path, "email"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM pragma_table_info('email') WHERE name='list_id'"));
    TEST_ASSERT_EQUAL_INT(
        1, scalar_int(path, "SELECT count(*) FROM pragma_table_info('email') WHERE name='auth_summary'"));
    TEST_ASSERT_TRUE(table_exists(path, "body_cache"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM pragma_table_info('body_cache') WHERE name='store_version'"));
    TEST_ASSERT_TRUE(table_exists(path, "email_fts"));
    TEST_ASSERT_TRUE(table_exists(path, "outbox"));
    TEST_ASSERT_TRUE(table_exists(path, "draft_local"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM activity WHERE id=4 AND title='kept-v1'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM kv WHERE key='keep' AND value='yes'"));
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_store_migrate(store, err, sizeof(err)), err);
    TEST_ASSERT_EQUAL_INT(17, user_version(path));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM activity WHERE id=4 AND title='kept-v1'"));
    close_test_store();
}


static void apply_sql_file(sqlite3 *raw, const char *path) {
    char *sql = slurp(path);
    char *errmsg = NULL;
    int rc;

    TEST_ASSERT_NOT_NULL(sql);
    rc = sqlite3_exec(raw, sql, NULL, NULL, &errmsg);
    free(sql);
    TEST_ASSERT_EQUAL_INT_MESSAGE(SQLITE_OK, rc, errmsg != NULL ? errmsg : path);
    sqlite3_free(errmsg);
}


void test_migrate_v14_to_v15(void) {
    char path[160];
    char err[256];
    sqlite3 *raw = NULL;
    PavStore *store = NULL;
    static const char *files[] = {
        "core/src/migrations/001_accounts.sql",
        "core/src/migrations/002_mail.sql",
        "core/src/migrations/003_headers.sql",
        "core/src/migrations/004_icons.sql",
        "core/src/migrations/005_icon_family.sql",
        "core/src/migrations/006_store_version.sql",
        "core/src/migrations/007_marks.sql",
        "core/src/migrations/008_activity_marks.sql",
        "core/src/migrations/009_body_stats.sql",
        "core/src/migrations/010_smart.sql",
        "core/src/migrations/011_smart_icon.sql",
        "core/src/migrations/012_remote_image.sql",
        "core/src/migrations/013_signature.sql",
        "core/src/migrations/014_signature_group.sql",
    };
    size_t i;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    snprintf(path, sizeof(path), "%s/mail.sqlite", g_cfg_dir);
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_open_v2(path, &raw, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL));
    for (i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        apply_sql_file(raw, files[i]);
    }
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_exec(raw, "PRAGMA user_version = 14", NULL, NULL, NULL));
    sqlite3_close(raw);
    TEST_ASSERT_EQUAL_INT(14, user_version(path));
    TEST_ASSERT_TRUE(table_exists(path, "remote_allow"));
    TEST_ASSERT_FALSE(table_exists(path, "contact"));

    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_store_open(&store, "sqlite", path, err, sizeof(err)), err);
    g_test_store = store;
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_store_migrate(store, err, sizeof(err)), err);
    TEST_ASSERT_EQUAL_INT(17, user_version(path));
    TEST_ASSERT_TRUE(table_exists(path, "addressbook"));
    TEST_ASSERT_TRUE(table_exists(path, "contact"));
    TEST_ASSERT_TRUE(table_exists(path, "contact_fts"));
    TEST_ASSERT_TRUE(table_exists(path, "contact_smart"));
    TEST_ASSERT_TRUE(table_exists(path, "contact_smart_member"));
    TEST_ASSERT_FALSE(table_exists(path, "remote_allow"));
    TEST_ASSERT_FALSE(table_exists(path, "calendar"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM pragma_table_info('contact') WHERE name='allow_remote' AND dflt_value='0'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM pragma_table_info('contact') WHERE name='created'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM pragma_table_info('contact') WHERE name='updated'"));
    TEST_ASSERT_EQUAL_INT(4, scalar_int(path, "SELECT count(*) FROM contact_smart WHERE kind='starter'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM contact_smart WHERE id='cs:all' AND name='All Contacts' AND match_kind='all' AND badge='total' AND sort=0"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM contact_smart WHERE id='cs:recent-added' AND match_kind='recent_added' AND badge='total' AND sort=1"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM contact_smart WHERE id='cs:recent-modified' AND match_kind='recent_modified' AND badge='total' AND sort=2"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM contact_smart WHERE id='cs:trusted' AND name='Trusted Senders' AND match_kind='trusted' AND badge='total' AND sort=3"));
    TEST_ASSERT_EQUAL_INT(PAV_STORE_TABLES, user_table_count(path));
    close_test_store();
}


void test_migrate_v15_to_v16(void) {
    char path[160];
    char err[256];
    sqlite3 *raw = NULL;
    PavStore *store = NULL;
    static const char *files[] = {
        "core/src/migrations/001_accounts.sql",
        "core/src/migrations/002_mail.sql",
        "core/src/migrations/003_headers.sql",
        "core/src/migrations/004_icons.sql",
        "core/src/migrations/005_icon_family.sql",
        "core/src/migrations/006_store_version.sql",
        "core/src/migrations/007_marks.sql",
        "core/src/migrations/008_activity_marks.sql",
        "core/src/migrations/009_body_stats.sql",
        "core/src/migrations/010_smart.sql",
        "core/src/migrations/011_smart_icon.sql",
        "core/src/migrations/012_remote_image.sql",
        "core/src/migrations/013_signature.sql",
        "core/src/migrations/014_signature_group.sql",
        "core/src/migrations/015_contacts.sql",
    };
    size_t i;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    snprintf(path, sizeof(path), "%s/mail.sqlite", g_cfg_dir);
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_open_v2(path, &raw, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL));
    for (i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        apply_sql_file(raw, files[i]);
    }
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_exec(raw, "PRAGMA user_version = 15", NULL, NULL, NULL));
    sqlite3_close(raw);
    TEST_ASSERT_EQUAL_INT(15, user_version(path));
    TEST_ASSERT_EQUAL_INT(0, scalar_int(path, "SELECT count(*) FROM pragma_table_info('contact') WHERE name='keywords'"));
    TEST_ASSERT_EQUAL_INT(0, scalar_int(path, "SELECT count(*) FROM pragma_table_info('contact_smart') WHERE name='parent_id'"));

    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_store_open(&store, "sqlite", path, err, sizeof(err)), err);
    g_test_store = store;
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_store_migrate(store, err, sizeof(err)), err);
    TEST_ASSERT_EQUAL_INT(17, user_version(path));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM pragma_table_info('contact') WHERE name='keywords' AND dflt_value='''{}'''"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM pragma_table_info('addressbook') WHERE name='keywords' AND dflt_value='''{}'''"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM pragma_table_info('contact_smart') WHERE name='keywords' AND dflt_value='''{}'''"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM pragma_table_info('contact_smart') WHERE name='parent_id'"));
    TEST_ASSERT_EQUAL_INT(4, scalar_int(path, "SELECT count(*) FROM contact_smart WHERE parent_id IS NULL AND kind='starter'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM contact_smart WHERE id='cs:trusted' AND match_kind='trusted'"));
    TEST_ASSERT_EQUAL_INT(PAV_STORE_TABLES, user_table_count(path));
    close_test_store();
}

void test_migrate_v16_to_v17(void) {
    char path[160];
    char err[256];
    sqlite3 *raw = NULL;
    PavStore *store = NULL;
    static const char *files[] = {
        "core/src/migrations/001_accounts.sql",
        "core/src/migrations/002_mail.sql",
        "core/src/migrations/003_headers.sql",
        "core/src/migrations/004_icons.sql",
        "core/src/migrations/005_icon_family.sql",
        "core/src/migrations/006_store_version.sql",
        "core/src/migrations/007_marks.sql",
        "core/src/migrations/008_activity_marks.sql",
        "core/src/migrations/009_body_stats.sql",
        "core/src/migrations/010_smart.sql",
        "core/src/migrations/011_smart_icon.sql",
        "core/src/migrations/012_remote_image.sql",
        "core/src/migrations/013_signature.sql",
        "core/src/migrations/014_signature_group.sql",
        "core/src/migrations/015_contacts.sql",
        "core/src/migrations/016_contact_marks.sql",
    };
    size_t i;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    snprintf(path, sizeof(path), "%s/mail.sqlite", g_cfg_dir);
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_open_v2(path, &raw, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL));
    for (i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        apply_sql_file(raw, files[i]);
    }
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_exec(raw, "PRAGMA user_version = 16", NULL, NULL, NULL));
    sqlite3_close(raw);
    TEST_ASSERT_EQUAL_INT(16, user_version(path));
    TEST_ASSERT_EQUAL_INT(0, scalar_int(path, "SELECT count(*) FROM contact_smart WHERE id='cs:trusted'"));

    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_store_open(&store, "sqlite", path, err, sizeof(err)), err);
    g_test_store = store;
    err[0] = '\0';
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_store_migrate(store, err, sizeof(err)), err);
    TEST_ASSERT_EQUAL_INT(17, user_version(path));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM contact_smart WHERE id='cs:trusted' AND name='Trusted Senders' AND match_kind='trusted' AND badge='total' AND sort=3"));
    TEST_ASSERT_EQUAL_INT(PAV_STORE_TABLES, user_table_count(path));
    close_test_store();
}


void test_contact_fts_contentless(void) {
    char path[160];
    sqlite3 *db = NULL;
    sqlite3_stmt *stmt = NULL;
    const char *sql = NULL;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    snprintf(path, sizeof(path), "%s/mail.sqlite", g_cfg_dir);
    open_v1(path);
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, NULL));
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_prepare_v2(db, "SELECT sql FROM sqlite_master WHERE name='contact_fts'", -1, &stmt, NULL));
    TEST_ASSERT_EQUAL_INT(SQLITE_ROW, sqlite3_step(stmt));
    sql = (const char *)sqlite3_column_text(stmt, 0);
    TEST_ASSERT_NOT_NULL(sql);
    TEST_ASSERT_NOT_NULL(strstr(sql, "content=''"));
    sqlite3_finalize(stmt);
    sqlite3_close(db);
    close_test_store();

    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE, NULL));
    TEST_ASSERT_EQUAL_INT(
        SQLITE_OK,
        sqlite3_exec(db,
                     "INSERT INTO contact_fts(rowid, full_name, emails, org, notes) "
                     "VALUES (1, 'Ada Lovelace', 'ada@example.com', 'Analytical', 'notes')",
                     NULL, NULL, NULL));
    sqlite3_close(db);
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM contact_fts WHERE contact_fts MATCH 'Lovelace'"));
}


void test_db_bind_never_concatenates(void) {
    char path[160];
    sqlite3 *db = NULL;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    snprintf(path, sizeof(path), "%s/mail.sqlite", g_cfg_dir);
    TEST_ASSERT_EQUAL_INT(SQLITE_OK, sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL));
    TEST_ASSERT_EQUAL_INT(0, pav_db_exec(db, 0, "CREATE TABLE kv(key TEXT PRIMARY KEY, value TEXT)"));
    TEST_ASSERT_EQUAL_INT(-1, pav_db_exec(db, 1, "INSERT INTO kv(key,value) VALUES('%s','x')", "pwn"));
    TEST_ASSERT_EQUAL_INT(0, pav_db_exec(db, 0, "INSERT INTO kv(key,value) VALUES('ok','1')"));
    sqlite3_close(db);
    TEST_ASSERT_EQUAL_INT(0, scalar_int(path, "SELECT count(*) FROM kv WHERE key='pwn'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM kv WHERE key='ok'"));
}


void test_foreign_keys_on(void) {
    char path[160];
    int on = 0;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    snprintf(path, sizeof(path), "%s/mail.sqlite", g_cfg_dir);
    open_v1(path);
    TEST_ASSERT_EQUAL_INT(0, pav_db_call(fk_job, &on));
    TEST_ASSERT_EQUAL_INT(1, on);
    close_test_store();
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_writes_are_serial_fifo);
    RUN_TEST(test_write_batch_one_transaction);
    RUN_TEST(test_failed_job_rolls_back_alone);
    RUN_TEST(test_read_conn_refuses_insert);
    RUN_TEST(test_concurrent_reads_during_write_no_busy);
    RUN_TEST(test_writer_busy_retries_once);
    RUN_TEST(test_store_writer_stack_is_512kb);
    RUN_TEST(test_migrate_fresh_to_v1);
    RUN_TEST(test_migrate_is_idempotent);
    RUN_TEST(test_newer_db_is_error);
    RUN_TEST(test_migrate_v1_to_v2);
    RUN_TEST(test_migrate_v14_to_v15);
    RUN_TEST(test_migrate_v15_to_v16);
    RUN_TEST(test_migrate_v16_to_v17);
    RUN_TEST(test_contact_fts_contentless);
    RUN_TEST(test_db_bind_never_concatenates);
    RUN_TEST(test_foreign_keys_on);
    return UNITY_END();
}
