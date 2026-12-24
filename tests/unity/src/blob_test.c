#include "harness.h"
#include "unity.h"


void test_blob_path_sharding(void) {
    char root[160];
    char path[4096];
    char expect[4096];

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    bind_slot_blobs(root, sizeof(root));
    TEST_ASSERT_EQUAL_INT(0, pav_blob_path("a/b", "foo", path, sizeof(path)));
    expect_segments(expect, sizeof(expect), root, "YS9i", "Zm", "Zm9v");
    TEST_ASSERT_EQUAL_STRING(expect, path);
    TEST_ASSERT_EQUAL_INT(0, pav_blob_path("a/b", "f", path, sizeof(path)));
    expect_segments(expect, sizeof(expect), root, "YS9i", "Zg", "Zg");
    TEST_ASSERT_EQUAL_STRING(expect, path);
    TEST_ASSERT_NULL(strstr(path, "/a/"));
    pav_blob_unbind();
}


void test_blob_id_is_base64url(void) {
    char root[160];
    char path[4096];

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    bind_slot_blobs(root, sizeof(root));
    TEST_ASSERT_EQUAL_INT(0, pav_blob_path("a", "foo", path, sizeof(path)));
    TEST_ASSERT_NOT_NULL(strstr(path, "Zm9v"));
    TEST_ASSERT_NULL(strchr(path, '='));
    TEST_ASSERT_EQUAL_INT(0, pav_blob_path("a", "/", path, sizeof(path)));
    TEST_ASSERT_NOT_NULL(strstr(path, "Lw"));
    TEST_ASSERT_EQUAL_INT(0, pav_blob_path("a", "..", path, sizeof(path)));
    TEST_ASSERT_NOT_NULL(strstr(path, "Li4"));
    TEST_ASSERT_NULL(strstr(path, "/../"));
    TEST_ASSERT_EQUAL_INT(-1, pav_blob_path("a", "", path, sizeof(path)));
    TEST_ASSERT_EQUAL_INT(-1, pav_blob_path("", "foo", path, sizeof(path)));
    TEST_ASSERT_EQUAL_INT(-1, pav_blob_path("a", NULL, path, sizeof(path)));
    pav_blob_unbind();
}


void test_blob_modes(void) {
    char root[160];
    char path[4096];
    char parent[4096];
    char ra_dir[4096];
    struct stat st;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    bind_slot_blobs(root, sizeof(root));
    TEST_ASSERT_EQUAL_INT(0, pav_blob_write("a/b", "foo", "hello", 5));
    TEST_ASSERT_EQUAL_INT(0, pav_blob_path("a/b", "foo", path, sizeof(path)));
    TEST_ASSERT_EQUAL_INT(0, stat(path, &st));
    TEST_ASSERT_TRUE(S_ISREG(st.st_mode));
    ASSERT_MODE(0600, st);
    TEST_ASSERT_EQUAL_INT(0, pav_path_parent(parent, sizeof(parent), path));
    TEST_ASSERT_EQUAL_INT(0, stat(parent, &st));
    TEST_ASSERT_TRUE(S_ISDIR(st.st_mode));
    ASSERT_MODE(0700, st);
    TEST_ASSERT_EQUAL_INT(0, pav_path_parent(ra_dir, sizeof(ra_dir), parent));
    TEST_ASSERT_EQUAL_INT(0, stat(ra_dir, &st));
    TEST_ASSERT_TRUE(S_ISDIR(st.st_mode));
    ASSERT_MODE(0700, st);
    TEST_ASSERT_EQUAL_INT(1, pav_blob_exists("a/b", "foo"));
    TEST_ASSERT_EQUAL_INT(0, pav_blob_remove("a/b", "foo"));
    TEST_ASSERT_EQUAL_INT(0, pav_blob_exists("a/b", "foo"));
    TEST_ASSERT_EQUAL_INT(0, pav_blob_remove("a/b", "foo"));
    pav_blob_unbind();
}


void test_evict_skips_flagged_and_drafts(void) {
    char db[160];
    char body[4][256];
    char blob_normal[4096];
    char sql[4096];
    const char *leaves[] = {"b-normal", "b-flagged", "b-draft", "b-outbox"};
    json_t *rows;
    json_t *item;
    int wrote;
    int i;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    TEST_ASSERT_EQUAL_INT(0, pav_path_join(db, sizeof(db), g_cfg_dir, "default.sqlite"));
    for (i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL_INT(0, pav_path_join(body[i], sizeof(body[i]), g_cfg_dir, leaves[i]));
        write_private_text(body[i], "body-bytes");
    }
    TEST_ASSERT_EQUAL_INT(0, pav_blob_write("acct/ra", "normal-blob", "blob-bytes", 10));
    TEST_ASSERT_EQUAL_INT(0, pav_blob_write("acct/ra", "flagged-blob", "blob-bytes", 10));
    TEST_ASSERT_EQUAL_INT(0, pav_blob_path("acct/ra", "normal-blob", blob_normal, sizeof(blob_normal)));
    wrote = snprintf(sql, sizeof(sql),
                     "INSERT INTO account_state (account_id) VALUES ('acct');"
                     "INSERT INTO remote_account (id, account_id, jmap_account_id) "
                     "VALUES ('acct/ra', 'acct', 'j1');"
                     "INSERT INTO email (rowid, ra_id, id, blob_id, draft, flagged, body_state, last_opened) VALUES "
                     "(1, 'acct/ra', 'normal', 'normal-blob', 0, 0, 'fetched', 50),"
                     "(2, 'acct/ra', 'flagged', 'flagged-blob', 0, 1, 'fetched', 1),"
                     "(3, 'acct/ra', 'draft', NULL, 1, 0, 'fetched', 1),"
                     "(4, 'acct/ra', 'queued', NULL, 0, 0, 'fetched', 1);"
                     "INSERT INTO outbox (ra_id, draft_email_id) VALUES ('acct/ra', 'queued');"
                     "INSERT INTO body_cache (email_rowid, text_plain_path) VALUES "
                     "(1, '%s'), (2, '%s'), (3, '%s'), (4, '%s');"
                     "INSERT INTO attachment (email_rowid, part_id, blob_id, local_path) "
                     "VALUES (1, '1', 'normal-blob', '%s');",
                     body[0], body[1], body[2], body[3], blob_normal);
    TEST_ASSERT_TRUE(wrote > 0 && (size_t)wrote < sizeof(sql));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_db_call(exec_sql_job, sql), g_sql_err);

    pav_cache_set_limits(0, 0);
    TEST_ASSERT_EQUAL_INT(0, pav_cache_evict());
    pav_cache_set_limits(PAV_CACHE_BODIES_MB, PAV_CACHE_BLOBS_MB);

    TEST_ASSERT_FALSE(pav_exists(body[0]));
    TEST_ASSERT_TRUE(pav_exists(body[1]));
    TEST_ASSERT_TRUE(pav_exists(body[2]));
    TEST_ASSERT_TRUE(pav_exists(body[3]));
    TEST_ASSERT_EQUAL_INT(0, pav_blob_exists("acct/ra", "normal-blob"));
    TEST_ASSERT_EQUAL_INT(1, pav_blob_exists("acct/ra", "flagged-blob"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(db, "SELECT count(*) FROM email WHERE id='normal' AND blob_id='normal-blob' "
                                            "AND body_state='evicted'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(db, "SELECT count(*) FROM email WHERE id='flagged' AND body_state='fetched'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(db, "SELECT count(*) FROM email WHERE id='draft' AND body_state='fetched'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(db, "SELECT count(*) FROM email WHERE id='queued' AND body_state='fetched'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(db, "SELECT count(*) FROM body_cache WHERE email_rowid=1 "
                                            "AND text_plain_path IS NULL"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(db, "SELECT count(*) FROM body_cache WHERE email_rowid=2 "
                                            "AND text_plain_path IS NOT NULL"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(db, "SELECT count(*) FROM attachment WHERE email_rowid=1 "
                                            "AND blob_id='normal-blob' AND local_path IS NULL"));

    rows = activity_rows(1);
    item = find_kind(rows, "cache.evict");
    TEST_ASSERT_NOT_NULL(item);
    TEST_ASSERT_EQUAL_STRING("done", json_string_value(json_object_get(item, "state")));
    TEST_ASSERT_EQUAL_STRING("Evict cache", json_string_value(json_object_get(item, "title")));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(item, "cancellable")));
    json_decref(rows);
}


void test_evict_clears_body_paths(void) {
    char db[160];
    char plain[256];
    char raw[256];
    char clean[256];
    char sql[2048];
    json_t *rows;
    int wrote;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    TEST_ASSERT_EQUAL_INT(0, pav_path_join(db, sizeof(db), g_cfg_dir, "default.sqlite"));
    TEST_ASSERT_EQUAL_INT(0, pav_path_join(plain, sizeof(plain), g_cfg_dir, "plain"));
    TEST_ASSERT_EQUAL_INT(0, pav_path_join(raw, sizeof(raw), g_cfg_dir, "raw"));
    TEST_ASSERT_EQUAL_INT(0, pav_path_join(clean, sizeof(clean), g_cfg_dir, "clean"));
    write_private_text(plain, "plain");
    write_private_text(raw, "raw");
    write_private_text(clean, "clean");
    wrote = snprintf(sql, sizeof(sql),
                     "INSERT INTO account_state (account_id) VALUES ('acct');"
                     "INSERT INTO remote_account (id, account_id, jmap_account_id) "
                     "VALUES ('acct/ra', 'acct', 'j1');"
                     "INSERT INTO email (rowid, ra_id, id, blob_id, body_state) "
                     "VALUES (1, 'acct/ra', 'one', 'keep-me', 'fetched');"
                     "INSERT INTO body_cache (email_rowid, text_plain_path, html_raw_path, html_sanitized_path) "
                     "VALUES (1, '%s', '%s', '%s');",
                     plain, raw, clean);
    TEST_ASSERT_TRUE(wrote > 0 && (size_t)wrote < sizeof(sql));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_db_call(exec_sql_job, sql), g_sql_err);

    TEST_ASSERT_EQUAL_INT(0, pav_cache_evict());
    TEST_ASSERT_TRUE(pav_exists(plain));
    rows = activity_rows(1);
    TEST_ASSERT_NULL(find_kind(rows, "cache.evict"));
    json_decref(rows);

    pav_cache_set_limits(0, PAV_CACHE_BLOBS_MB);
    TEST_ASSERT_EQUAL_INT(0, pav_cache_evict());
    pav_cache_set_limits(PAV_CACHE_BODIES_MB, PAV_CACHE_BLOBS_MB);

    TEST_ASSERT_FALSE(pav_exists(plain));
    TEST_ASSERT_FALSE(pav_exists(raw));
    TEST_ASSERT_FALSE(pav_exists(clean));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(db, "SELECT count(*) FROM email WHERE id='one' AND blob_id='keep-me' "
                                            "AND body_state='evicted'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(db, "SELECT count(*) FROM body_cache WHERE email_rowid=1 "
                                            "AND text_plain_path IS NULL AND html_raw_path IS NULL "
                                            "AND html_sanitized_path IS NULL"));
    rows = activity_rows(1);
    TEST_ASSERT_NOT_NULL(find_kind(rows, "cache.evict"));
    json_decref(rows);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_blob_path_sharding);
    RUN_TEST(test_blob_id_is_base64url);
    RUN_TEST(test_blob_modes);
    RUN_TEST(test_evict_skips_flagged_and_drafts);
    RUN_TEST(test_evict_clears_body_paths);
    return UNITY_END();
}
