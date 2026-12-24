#include "harness.h"
#include "unity.h"


void test_search_run_local(void) {
    int64_t sept = 0;
    int64_t oct = 0;
    char sql[4096];
    int wrote;
    json_t *root;
    json_t *data;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    add_profile_account("foods", "001", "Foods");
    add_profile_account("courses", "002", "Courses");
    TEST_ASSERT_EQUAL_INT(0, pav_local_day_utc_ms("America/Vancouver", 2026, 9, 1, &sept));
    TEST_ASSERT_EQUAL_INT(0, pav_local_day_utc_ms("America/Vancouver", 2026, 10, 1, &oct));
    wrote = snprintf(
        sql, sizeof(sql),
        "INSERT INTO account_state (account_id) VALUES ('foods'), ('courses');"
        "INSERT INTO remote_account (id, account_id, jmap_account_id, name) VALUES "
        "('foods/a1', 'foods', 'a1', 'Foods RA'), ('courses/b1', 'courses', 'b1', 'Courses RA');"
        "INSERT INTO mailbox (ra_id, id, name, role) VALUES "
        "('foods/a1', 'in', 'Inbox', 'inbox'), ('foods/a1', 'other', 'Other', NULL), "
        "('courses/b1', 'in', 'Inbox', 'inbox');"
        "INSERT INTO email (rowid, ra_id, id, subject, from_json, received_at, seen, has_attachment, body_state) "
        "VALUES "
        "(1, 'foods/a1', 'hello-only', 'hello there', '[{\"name\":\"Ann\",\"email\":\"ann@example.com\"}]', %lld, 0, "
        "0, 'none'),"
        "(2, 'foods/a1', 'both', 'hello world', '[]', %lld, 1, 1, 'none'),"
        "(3, 'foods/a1', 'dogs', 'dogs', '[]', %lld, 0, 0, 'none'),"
        "(4, 'foods/a1', 'cats', 'cats', '[]', %lld, 0, 0, 'none'),"
        "(5, 'foods/a1', 'phrase', 'exact phrase here', '[]', %lld, 0, 0, 'none'),"
        "(6, 'courses/b1', 'courses-hello', 'hello courses', '[]', %lld, 0, 0, 'none');"
        "INSERT INTO email_mailbox (email_rowid, ra_id, mailbox_id, received_at) VALUES "
        "(1, 'foods/a1', 'in', %lld), (2, 'foods/a1', 'in', %lld), (3, 'foods/a1', 'other', %lld), "
        "(4, 'foods/a1', 'in', %lld), (5, 'foods/a1', 'in', %lld), (6, 'courses/b1', 'in', %lld);"
        "INSERT INTO email_fts (rowid, subject, from_text, to_text, body) VALUES "
        "(1, 'hello there', 'Ann <ann@example.com>', '', ''),"
        "(2, 'hello world', '', '', ''),"
        "(3, 'dogs', '', '', ''),"
        "(4, 'cats', '', '', ''),"
        "(5, 'exact phrase here', '', '', ''),"
        "(6, 'hello courses', '', '', '');",
        (long long)(oct - 1), (long long)oct, (long long)sept, (long long)(sept - 1), (long long)sept,
        (long long)sept, (long long)(oct - 1), (long long)oct, (long long)sept, (long long)(sept - 1),
        (long long)sept, (long long)sept);
    TEST_ASSERT_TRUE(wrote > 0 && (size_t)wrote < sizeof(sql));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_db_call(exec_sql_job, sql), g_sql_err);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_db_call(exec_sql_job,
        "INSERT INTO email (rowid, ra_id, id, subject, from_json, received_at, seen, keywords, body_state) VALUES "
        "(7, 'foods/a1', 'hello-gone', 'hello deleted', '[]', 1, 0, '{\"$deleted\":true}', 'none');"
        "INSERT INTO email_mailbox (email_rowid, ra_id, mailbox_id, received_at) VALUES (7, 'foods/a1', 'in', 1);"
        "INSERT INTO email_fts (rowid, subject, from_text, to_text, body) VALUES (7, 'hello deleted', '', '', '');"),
        g_sql_err);

    assert_search_total("{\"query\":\"hello -world\",\"server\":false}", 2);
    assert_search_total("{\"query\":\"cats OR dogs\",\"server\":false}", 2);
    assert_search_total("{\"query\":\"\\\"exact phrase\\\"\",\"server\":false}", 1);
    assert_search_total("{\"query\":\"from:ann\",\"server\":false}", 1);
    assert_search_total("{\"query\":\"is:unread\",\"server\":false}", 5);
    assert_search_total("{\"query\":\"has:attachment\",\"server\":false}", 1);
    assert_search_total("{\"query\":\"in:Inbox\",\"server\":false}", 5);
    assert_search_total("{\"query\":\"in:inbox\",\"server\":false}", 5);
    assert_search_total("{\"query\":\"in:MissingBox\",\"server\":false}", 0);
    assert_search_total("{\"query\":\"before:2026-10-01 after:2026-09-01\",\"server\":false}", 4);
    assert_search_total("{\"query\":\"hello\",\"server\":false}", 3);
    root = call_reply("search.run", "{\"query\":\"hello\",\"server\":false}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_is_null(json_object_get(data, "accountId")));
    {
        json_t *messages = json_object_get(data, "messages");
        size_t i;
        int saw_fields = 0;

        TEST_ASSERT_EQUAL_INT(3, (int)json_array_size(messages));
        for (i = 0; i < json_array_size(messages); i++) {
            json_t *row = json_array_get(messages, i);
            const char *id = json_string_value(json_object_get(row, "id"));
            const char *subject = json_string_value(json_object_get(row, "subject"));

            TEST_ASSERT_NOT_NULL(id);
            TEST_ASSERT_TRUE(strcmp(id, "hello-gone") != 0);
            TEST_ASSERT_TRUE(subject == NULL || strcmp(subject, "hello deleted") != 0);
            if (json_is_integer(json_object_get(row, "receivedAt")) &&
                json_is_string(json_object_get(row, "accountId"))) {
                saw_fields = 1;
            }
        }
        TEST_ASSERT_TRUE(saw_fields);
    }
    json_decref(root);

    root = call_reply("search.run", "{\"query\":\"hello\",\"server\":false,\"scope\":{\"accountIds\":[\"courses\"]}}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING("courses", json_string_value(json_object_get(data, "accountId")));
    TEST_ASSERT_EQUAL_INT(1, reply_total(root));
    TEST_ASSERT_EQUAL_STRING(
        "courses-hello",
        json_string_value(json_object_get(json_array_get(json_object_get(data, "messages"), 0), "id")));
    json_decref(root);

    root = call_reply("search.run",
                      "{\"query\":\"hello\",\"server\":false,\"scope\":{\"mailboxId\":\"mbx:foods/a1:in\"}}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(2, reply_total(root));
    json_decref(root);

    assert_search_total("{\"query\":\"account:001 hello\",\"server\":false}", 2);
    root = call_reply("search.run", "{\"query\":\"account:001 hello\",\"server\":false}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("foods", json_string_value(json_object_get(json_object_get(root, "data"), "accountId")));
    json_decref(root);
    assert_search_total("{\"query\":\"account:1 hello\",\"server\":false}", 2);
    assert_search_total("{\"query\":\"account:Foods hello\",\"server\":false}", 2);
    assert_search_total("{\"query\":\"account:Nope\",\"server\":false}", 0);

    root = call_reply("search.run", "{\"query\":\"hello\",\"server\":false,\"limit\":1}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(3, reply_total(root));
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(json_object_get(json_object_get(root, "data"), "messages")));
    json_decref(root);

    root = call_reply("search.run", "{\"query\":\"hello OR -world\",\"server\":false}");
    assert_call_error(root, "bad_args", "exclusion");
    json_decref(root);
    root = call_reply("search.run", "{\"query\":\"hello\",\"server\":true}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(3, reply_total(root));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(json_object_get(root, "data"), "serverPending")));
    json_decref(root);
    root = call_reply("search.run", "{\"query\":\"hello\"}");
    assert_call_error(root, "bad_args", "server");
    json_decref(root);
    root = call_reply("search.run", "{\"query\":\"\",\"server\":false}");
    assert_call_error(root, "bad_args", "empty");
    json_decref(root);
    root = call_reply("search.run", "{\"query\":\"hello\",\"server\":false,\"scope\":{\"mailboxId\":\"mbx:nope\"}}");
    assert_call_error(root, "not_found", "mailbox");
    json_decref(root);
    root = call_reply("search.run", "{\"query\":\"hello\",\"server\":false,\"scope\":{\"accountIds\":[]}}");
    assert_call_error(root, "bad_args", "empty");
    json_decref(root);
    root = call_reply("search.run", "{\"query\":\"hello\",\"server\":false,\"scope\":{\"accountIds\":[\"missing\"]}}");
    assert_call_error(root, "not_found", "account");
    json_decref(root);

    root = call_reply("message.list", "{\"view\":{\"kind\":\"search\",\"query\":\"hello\"}}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_is_null(json_object_get(data, "accountId")));
    TEST_ASSERT_EQUAL_INT(3, reply_total(root));
    TEST_ASSERT_NOT_NULL(json_array_get(json_object_get(data, "messages"), 0));
    json_decref(root);
    assert_search_total("{\"query\":\"Hello\",\"server\":false}", 3);
    assert_search_total("{\"query\":\"Hello\",\"server\":false,\"caseSensitive\":true}", 0);
    root = call_reply("search.run", "{\"query\":\"hello\",\"server\":false,\"caseSensitive\":1}");
    assert_call_error(root, "bad_args", "caseSensitive");
    json_decref(root);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_db_call(exec_sql_job,
        "INSERT INTO mailbox (ra_id, id, name, role) VALUES "
        "('foods/a1', 'arch', 'Archive', 'archive'), ('foods/a1', 'junk', 'Junk', 'junk');"
        "INSERT INTO email (rowid, ra_id, id, subject, from_json, received_at, seen, body_state) VALUES "
        "(8, 'foods/a1', 'hello-arch', 'hello archive', '[]', 1, 0, 'none'),"
        "(9, 'foods/a1', 'hello-junk', 'hello junk', '[]', 1, 0, 'none');"
        "INSERT INTO email_mailbox (email_rowid, ra_id, mailbox_id, received_at) VALUES "
        "(8, 'foods/a1', 'arch', 1), (9, 'foods/a1', 'junk', 1);"
        "INSERT INTO email_fts (rowid, subject, from_text, to_text, body) VALUES "
        "(8, 'hello archive', '', '', ''), (9, 'hello junk', '', '', '');"),
        g_sql_err);
    assert_search_total("{\"query\":\"hello\",\"server\":false}", 5);
    assert_search_total("{\"query\":\"hello\",\"server\":false,\"includeArchive\":false}", 4);
    assert_search_total("{\"query\":\"hello\",\"server\":false,\"includeJunk\":false}", 4);
    root = call_reply("message.list",
                      "{\"view\":{\"kind\":\"search\",\"query\":\"hello\",\"includeArchive\":false,\"includeJunk\":false}}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(3, reply_total(root));
    json_decref(root);
    root = call_reply("message.list", "{\"view\":{\"kind\":\"unified\",\"id\":\"mbx:foods/a1:in\"}}");
    assert_call_error(root, "bad_args", "view.id");
    json_decref(root);
    root = call_reply("message.list", "{\"view\":{\"kind\":\"mailbox\",\"id\":\"mbx:foods/a1:in\"},\"offset\":0}");
    assert_call_error(root, "bad_args", "offset");
    json_decref(root);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_search_run_local);
    return UNITY_END();
}
