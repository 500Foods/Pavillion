#include "harness.h"
#include "unity.h"


void test_cache_usage_sums_local_files(void) {
    char body_a[256];
    char body_b[256];
    char sql[2048];
    json_t *root;
    json_t *data;
    json_t *row;
    int wrote;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    TEST_ASSERT_EQUAL_INT(0, pav_path_join(body_a, sizeof(body_a), g_cfg_dir, "body-a"));
    TEST_ASSERT_EQUAL_INT(0, pav_path_join(body_b, sizeof(body_b), g_cfg_dir, "body-b"));
    write_private_text(body_a, "hello");
    write_private_text(body_b, "abcd");
    TEST_ASSERT_EQUAL_INT(0, pav_blob_write("acct-a/ra", "same-blob", "blob-bytes", 10));
    wrote = snprintf(sql, sizeof(sql),
                     "INSERT INTO account_state (account_id, session_json) VALUES "
                     "('acct-a', '{\"capabilities\":{}}'), ('acct-b', NULL);"
                     "INSERT INTO remote_account (id, account_id, jmap_account_id) VALUES "
                     "('acct-a/ra', 'acct-a', 'j1'), ('acct-b/ra', 'acct-b', 'j2');"
                     "INSERT INTO email (rowid, ra_id, id, blob_id, body_state) VALUES "
                     "(1, 'acct-a/ra', 'one', 'same-blob', 'fetched'),"
                     "(2, 'acct-b/ra', 'two', NULL, 'fetched');"
                     "INSERT INTO body_cache (email_rowid, text_plain_path) VALUES (1, '%s'), (2, '%s');"
                     "INSERT INTO attachment (email_rowid, part_id, blob_id) VALUES (1, '1', 'same-blob');",
                     body_a, body_b);
    TEST_ASSERT_TRUE(wrote > 0 && (size_t)wrote < sizeof(sql));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_db_call(exec_sql_job, sql), g_sql_err);

    root = call_reply("cache.usage", "{}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_INT(9, (int)json_integer_value(json_object_get(data, "bodiesBytes")));
    TEST_ASSERT_EQUAL_INT(10, (int)json_integer_value(json_object_get(data, "blobsBytes")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(data, "volumeFreeBytes")));
    row = usage_row(data, "acct-a");
    TEST_ASSERT_NOT_NULL(row);
    TEST_ASSERT_EQUAL_INT(5, (int)json_integer_value(json_object_get(row, "bodiesBytes")));
    TEST_ASSERT_EQUAL_INT(10, (int)json_integer_value(json_object_get(row, "blobsBytes")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(row, "serverBytes")));
    assert_blank_figure(row, "mail");
    assert_blank_figure(row, "contacts");
    assert_blank_figure(row, "calendars");
    assert_blank_figure(row, "files");
    TEST_ASSERT_TRUE(json_is_null(json_object_get(data, "sizesCheckedAt")));
    row = usage_row(data, "acct-b");
    TEST_ASSERT_NOT_NULL(row);
    TEST_ASSERT_EQUAL_INT(4, (int)json_integer_value(json_object_get(row, "bodiesBytes")));
    TEST_ASSERT_EQUAL_INT(0, (int)json_integer_value(json_object_get(row, "blobsBytes")));
    json_decref(root);

    pav_platform_fake_set_volume_free(4096);
    root = call_reply("cache.usage", "{}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    TEST_ASSERT_EQUAL_INT(4096, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "volumeFreeBytes")));
    json_decref(root);

    root = call_reply("cache.usage", "{\"measure\":true}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    data = json_object_get(root, "data");
    row = usage_row(data, "acct-a");
    assert_blank_figure(row, "mail");
    TEST_ASSERT_TRUE(json_is_null(json_object_get(data, "sizesCheckedAt")));
    json_decref(root);

    root = call_reply("cache.usage", "{\"measure\":1}");
    assert_call_error(root, "bad_args", "measure");
    json_decref(root);

    root = call_reply("cache.usage", "{\"nope\":1}");
    assert_call_error(root, "bad_args", "nope");
    json_decref(root);

    root = call_reply("cache.usage", "{\"cancel\":true}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    TEST_ASSERT_TRUE(json_is_true(json_object_get(json_object_get(root, "data"), "cancelled")));
    json_decref(root);

    root = call_reply("cache.usage", "{\"cancel\":1}");
    assert_call_error(root, "bad_args", "cancel");
    json_decref(root);

    root = call_reply("cache.usage", "{\"measure\":true,\"cancel\":true}");
    assert_call_error(root, "bad_args", "cancel");
    json_decref(root);
}


void test_cache_usage_keeps_measured_sizes(void) {
    json_t *root;
    json_t *data;
    json_t *row;
    json_t *mail;
    const char *sql =
        "UPDATE account_state SET session_json = "
        "'{\"capabilities\":{\"urn:ietf:params:jmap:mail\":{}},"
        "\"primaryAccounts\":{\"urn:ietf:params:jmap:mail\":\"j1\"},"
        "\"accounts\":{\"j1\":{\"isPersonal\":true}}}' "
        "WHERE account_id = 'acct-a';"
        "INSERT OR REPLACE INTO kv (key, value) VALUES ('limits.server', "
        "'{\"checkedAt\":1710000000000,\"accounts\":{"
        "\"acct-a\":{\"mailBytes\":42,\"mailBodiesBytes\":11,\"mailAttachmentsBytes\":30,"
        "\"mailAttachmentsCount\":3,\"filesBytes\":7},"
        "\"acct-imap\":{\"mailBytes\":99}}}');";

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("account.add",
                      "{\"kind\":\"jmap\",\"sessionUrl\":\"https://example.com/jmap\","
                      "\"username\":\"a@example.com\",\"secret\":\"x\",\"id\":\"acct-a\"}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("account.add",
                      "{\"kind\":\"imap\",\"sessionUrl\":\"https://example.com/jmap\","
                      "\"username\":\"imap@example.com\",\"secret\":\"x\",\"id\":\"acct-imap\"}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_db_call(exec_sql_job, (void *)sql), g_sql_err);

    root = call_reply("cache.usage", "{}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_integer_value(json_object_get(data, "sizesCheckedAt")) == 1710000000000LL);
    row = usage_row(data, "acct-a");
    mail = json_object_get(row, "mail");
    TEST_ASSERT_TRUE(json_is_null(json_object_get(mail, "count")));
    TEST_ASSERT_EQUAL_INT(42, (int)json_integer_value(json_object_get(mail, "bytes")));
    TEST_ASSERT_EQUAL_INT(11, (int)json_integer_value(json_object_get(mail, "bodiesBytes")));
    TEST_ASSERT_EQUAL_INT(30, (int)json_integer_value(json_object_get(mail, "attachmentsBytes")));
    TEST_ASSERT_EQUAL_INT(3, (int)json_integer_value(json_object_get(mail, "attachmentsCount")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(json_object_get(row, "files"), "bytes")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(row, "serverBytes")));
    row = usage_row(data, "acct-imap");
    assert_blank_figure(row, "mail");
    TEST_ASSERT_TRUE(json_is_null(json_object_get(json_object_get(row, "mail"), "bodiesBytes")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(json_object_get(row, "mail"), "attachmentsBytes")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(json_object_get(row, "mail"), "attachmentsCount")));
    assert_blank_figure(row, "files");
    json_decref(root);

    root = call_reply("cache.usage", "{\"measure\":true}");
    TEST_ASSERT_TRUE(json_is_true(json_object_get(root, "ok")));
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_integer_value(json_object_get(data, "sizesCheckedAt")) == 1710000000000LL);
    row = usage_row(data, "acct-a");
    TEST_ASSERT_EQUAL_INT(42, (int)json_integer_value(json_object_get(json_object_get(row, "mail"), "bytes")));
    json_decref(root);
}


void test_runtime_dir_removed_on_stop(void) {
    const PavPlatform *platform = pav_platform();
    char runtime[4096];
    char open_dir[4096];
    char child[4096];
    struct stat st;

    TEST_ASSERT_NOT_NULL(platform);
    TEST_ASSERT_NOT_NULL(platform->dir);
    TEST_ASSERT_NOT_NULL(platform->write_private);
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    TEST_ASSERT_EQUAL_INT(0, platform->dir(PAV_DIR_RUNTIME, runtime, sizeof(runtime)));
    TEST_ASSERT_EQUAL_INT(0, pav_path_join(open_dir, sizeof(open_dir), runtime, "open"));
    TEST_ASSERT_EQUAL_INT(0, stat(open_dir, &st));
    TEST_ASSERT_TRUE(S_ISDIR(st.st_mode));
    ASSERT_MODE(0700, st);
    TEST_ASSERT_EQUAL_INT(0, pav_path_join(child, sizeof(child), open_dir, "note"));
    TEST_ASSERT_EQUAL_INT(0, platform->write_private(child, "x", 1));
    TEST_ASSERT_TRUE(pav_exists(child));
    pavillion_stop();
    TEST_ASSERT_FALSE(pav_exists(open_dir));
    TEST_ASSERT_FALSE(pav_exists(child));
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_cache_usage_sums_local_files);
    RUN_TEST(test_cache_usage_keeps_measured_sizes);
    RUN_TEST(test_runtime_dir_removed_on_stop);
    return UNITY_END();
}
