#include "harness.h"
#include "unity.h"

static json_t *thread_get(const char *args) {
    return call_reply("thread.get", args);
}

void test_thread_get_order_and_skips(void) {
    char sql[4096];
    json_t *root;
    json_t *data;
    json_t *messages;
    json_t *row;
    int wrote;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    wrote = snprintf(sql, sizeof(sql),
                     "INSERT INTO account_state (account_id) VALUES ('foods');"
                     "INSERT INTO remote_account (id, account_id, jmap_account_id) VALUES "
                     "('foods/a1', 'foods', 'a1');"
                     "INSERT INTO mailbox (ra_id, id, name, role) VALUES "
                     "('foods/a1', 'in', 'Inbox', 'inbox'), ('foods/a1', 'tr', 'Trash', 'trash'), "
                     "('foods/a1', 'jk', 'Junk', 'junk');"
                     "INSERT INTO email (rowid, ra_id, id, thread_id, subject, from_json, to_json, received_at, "
                     "seen, flagged, draft, keywords) VALUES "
                     "(1, 'foods/a1', 'old', 't1', 'Old', '[{\"name\":\"Ann\",\"email\":\"a@b\"}]', '[]', 10, 1, 0, 0, "
                     "NULL),"
                     "(2, 'foods/a1', 'mid', 't1', 'Mid', '[{\"name\":\"Bea\",\"email\":\"b@c\"}]', '[]', 20, 0, 0, 0, "
                     "NULL),"
                     "(3, 'foods/a1', 'gone', 't1', 'Gone', '[]', '[]', 15, 0, 0, 0, '{\"$deleted\":true}'),"
                     "(4, 'foods/a1', 'bin', 't1', 'Bin', '[]', '[]', 25, 0, 0, 0, NULL),"
                     "(5, 'foods/a1', 'solo', '', 'Solo', '[]', '[]', 30, 0, 0, 0, NULL);"
                     "INSERT INTO email_mailbox (email_rowid, ra_id, mailbox_id, received_at) VALUES "
                     "(1, 'foods/a1', 'in', 10), (2, 'foods/a1', 'in', 20), (3, 'foods/a1', 'in', 15), "
                     "(4, 'foods/a1', 'tr', 25), (5, 'foods/a1', 'in', 30);"
                     "INSERT INTO thread (ra_id, id, email_ids) VALUES "
                     "('foods/a1', 't1', '[\"old\",\"mid\",\"gone\",\"bin\",\"missing\"]');");
    TEST_ASSERT_TRUE(wrote > 0 && (size_t)wrote < sizeof(sql));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_db_call(exec_sql_job, sql), g_sql_err);

    root = list_mailbox("mbx:foods/a1:in");
    assert_ok(root);
    data = json_object_get(root, "data");
    messages = json_object_get(data, "messages");
    TEST_ASSERT_EQUAL_INT(3, (int)json_array_size(messages));
    row = json_array_get(messages, 0);
    TEST_ASSERT_EQUAL_STRING("solo", json_string_value(json_object_get(row, "id")));
    TEST_ASSERT_EQUAL_STRING("", json_string_value(json_object_get(row, "threadId")));
    row = json_array_get(messages, 1);
    TEST_ASSERT_EQUAL_STRING("mid", json_string_value(json_object_get(row, "id")));
    TEST_ASSERT_EQUAL_STRING("t1", json_string_value(json_object_get(row, "threadId")));
    json_decref(root);

    root = thread_get("{\"id\":\"msg:foods/a1:mid\",\"mailboxId\":\"mbx:foods/a1:in\"}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING("t1", json_string_value(json_object_get(data, "threadId")));
    messages = json_object_get(data, "messages");
    TEST_ASSERT_EQUAL_INT(2, (int)json_array_size(messages));
    TEST_ASSERT_EQUAL_STRING("old", json_string_value(json_object_get(json_array_get(messages, 0), "id")));
    TEST_ASSERT_EQUAL_STRING("mid", json_string_value(json_object_get(json_array_get(messages, 1), "id")));
    json_decref(root);

    root = thread_get("{\"id\":\"msg:foods/a1:mid\",\"mailboxId\":\"mbx:foods/a1:tr\"}");
    assert_ok(root);
    messages = json_object_get(json_object_get(root, "data"), "messages");
    TEST_ASSERT_EQUAL_INT(3, (int)json_array_size(messages));
    TEST_ASSERT_EQUAL_STRING("bin", json_string_value(json_object_get(json_array_get(messages, 2), "id")));
    json_decref(root);

    root = thread_get("{\"id\":\"msg:foods/a1:mid\",\"mailboxId\":\"sf:trash\"}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(3, (int)json_array_size(json_object_get(json_object_get(root, "data"), "messages")));
    json_decref(root);

    root = thread_get("{\"id\":\"msg:foods/a1:solo\"}");
    assert_ok(root);
    messages = json_object_get(json_object_get(root, "data"), "messages");
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(messages));
    TEST_ASSERT_EQUAL_STRING("solo", json_string_value(json_object_get(json_array_get(messages, 0), "id")));
    json_decref(root);

    root = thread_get("{}");
    assert_call_error(root, "bad_args", "id");
    json_decref(root);
    root = thread_get("{\"id\":\"mid\"}");
    assert_call_error(root, "bad_args", "id");
    json_decref(root);
    root = thread_get("{\"id\":\"msg:foods/a1:mid\",\"extra\":1}");
    assert_call_error(root, "bad_args", "extra");
    json_decref(root);
    root = thread_get("{\"id\":\"msg:foods/a1:missing\"}");
    assert_call_error(root, "not_found", "message");
    json_decref(root);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_thread_get_order_and_skips);
    return UNITY_END();
}
