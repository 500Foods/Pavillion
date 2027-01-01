#include "harness.h"
#include "unity.h"


void test_message_list_folder(void) {
    char sql[4096];
    json_t *root;
    json_t *data;
    json_t *messages;
    json_t *row;
    int wrote;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    wrote = snprintf(sql, sizeof(sql),
                     "INSERT INTO account_state (account_id) VALUES ('foods'), ('courses');"
                     "INSERT INTO remote_account (id, account_id, jmap_account_id) VALUES "
                     "('foods/a1', 'foods', 'a1'), ('courses/b1', 'courses', 'b1');"
                     "INSERT INTO mailbox (ra_id, id, name, role) VALUES "
                     "('foods/a1', 'in', 'Inbox', 'inbox'), ('foods/a1', 'empty', 'Empty', NULL), "
                     "('foods/a1', 'a:b', 'Colon', NULL), ('courses/b1', 'in', 'Inbox', 'inbox'), "
                     "('foods/a1', 'out', 'Sent', 'sent'), ('foods/a1', 'dr', 'Drafts', 'drafts');"
                     "INSERT INTO email (rowid, ra_id, id, subject, from_json, to_json, received_at, seen, flagged, "
                     "draft, keywords) VALUES "
                     "(1, 'foods/a1', 'old', '<b>Hi</b>', '[{\"name\":\"Ann\",\"email\":\"a@b\"}]', "
                     "'[{\"name\":\"Pat\",\"email\":\"p@q\"}]', 10, 0, 0, 0, NULL),"
                     "(2, 'foods/a1', 'mid', 'Say \"hi\"', '[{\"name\":\"\",\"email\":\"a@b\"}]', '[]', 20, 1, 1, 0, "
                     "NULL),"
                     "(3, 'foods/a1', 'tie', NULL, '[]', '[]', 20, 0, 0, 0, NULL),"
                     "(4, 'courses/b1', 'other', 'Courses', '[{\"name\":\"Bea\",\"email\":\"b@c\"}]', '[]', 30, 0, 0, "
                     "0, NULL),"
                     "(5, 'foods/a1', 'colon', 'Colon', '[{\"name\":\"<script>\",\"email\":\"c@d\"}]', '[]', 5, 0, 0, "
                     "0, NULL),"
                     "(6, 'foods/a1', 'gone', 'Gone', '[{\"name\":\"Dee\",\"email\":\"d@e\"}]', '[]', 40, 0, 0, 0, "
                     "'{\"$deleted\":true}'),"
                     "(7, 'foods/a1', 'note', 'Note', '[{\"name\":\"Ann\",\"email\":\"a@b\"}]', "
                     "'[{\"name\":\"Sam\",\"email\":\"s@t\"}]', 15, 0, 0, 0, NULL),"
                     "(8, 'foods/a1', 'draft', 'Draft', '[{\"name\":\"Ann\",\"email\":\"a@b\"}]', "
                     "'[{\"name\":\"Bea\",\"email\":\"b@c\"}]', 25, 0, 0, 1, NULL);"
                     "INSERT INTO email_mailbox (email_rowid, ra_id, mailbox_id, received_at) VALUES "
                     "(1, 'foods/a1', 'in', 10), (2, 'foods/a1', 'in', 20), (3, 'foods/a1', 'in', 20), "
                     "(4, 'courses/b1', 'in', 30), (5, 'foods/a1', 'a:b', 5), (6, 'foods/a1', 'in', 40), "
                     "(7, 'foods/a1', 'out', 15), (8, 'foods/a1', 'dr', 25);");
    TEST_ASSERT_TRUE(wrote > 0 && (size_t)wrote < sizeof(sql));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_db_call(exec_sql_job, sql), g_sql_err);

    root = list_mailbox("mbx:foods/a1:in");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING("foods", json_string_value(json_object_get(data, "accountId")));
    TEST_ASSERT_EQUAL_INT(3, (int)json_integer_value(json_object_get(data, "total")));
    messages = json_object_get(data, "messages");
    TEST_ASSERT_EQUAL_INT(3, (int)json_array_size(messages));
    assert_message(messages, 0, "tie", "", "");
    assert_message(messages, 1, "mid", "a@b", "Say \"hi\"");
    assert_message(messages, 2, "old", "Ann", "<b>Hi</b>");
    row = json_array_get(messages, 1);
    TEST_ASSERT_EQUAL_STRING("", json_string_value(json_object_get(row, "to")));
    TEST_ASSERT_EQUAL_STRING("", json_string_value(json_object_get(row, "preview")));
    TEST_ASSERT_EQUAL_INT(20, (int)json_integer_value(json_object_get(row, "receivedAt")));
    TEST_ASSERT_TRUE(json_is_true(json_object_get(row, "seen")));
    TEST_ASSERT_TRUE(json_is_true(json_object_get(row, "flagged")));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(row, "answered")));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(row, "hasAttachment")));
    TEST_ASSERT_TRUE(json_is_integer(json_object_get(row, "size")));
    TEST_ASSERT_EQUAL_INT(0, (int)json_integer_value(json_object_get(row, "size")));
    TEST_ASSERT_EQUAL_STRING("b", json_string_value(json_object_get(row, "fromDomain")));
    TEST_ASSERT_EQUAL_STRING("", json_string_value(json_object_get(json_array_get(messages, 0), "fromDomain")));
    TEST_ASSERT_EQUAL_STRING("foods", json_string_value(json_object_get(row, "accountId")));
    TEST_ASSERT_EQUAL_STRING("foods/a1", json_string_value(json_object_get(row, "raId")));
    TEST_ASSERT_TRUE(json_is_array(json_object_get(row, "folders")));
    TEST_ASSERT_EQUAL_STRING("Inbox", json_string_value(json_array_get(json_object_get(row, "folders"), 0)));
    row = json_array_get(messages, 2);
    TEST_ASSERT_EQUAL_STRING("Pat", json_string_value(json_object_get(row, "to")));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(row, "seen")));
    for (wrote = 0; wrote < (int)json_array_size(messages); wrote++) {
        TEST_ASSERT_TRUE(strcmp("gone", json_string_value(json_object_get(json_array_get(messages, (size_t)wrote), "id"))) !=
                         0);
    }
    json_decref(root);

    root = list_mailbox("mbx:foods/a1:empty");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING("foods", json_string_value(json_object_get(data, "accountId")));
    TEST_ASSERT_EQUAL_INT(0, (int)json_integer_value(json_object_get(data, "total")));
    TEST_ASSERT_EQUAL_INT(0, (int)json_array_size(json_object_get(data, "messages")));
    json_decref(root);

    root = list_mailbox("mbx:courses/b1:in");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING("courses", json_string_value(json_object_get(data, "accountId")));
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(json_object_get(data, "total")));
    messages = json_object_get(data, "messages");
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(messages));
    assert_message(messages, 0, "other", "Bea", "Courses");
    json_decref(root);

    root = list_mailbox("mbx:foods/a1:a:b");
    assert_ok(root);
    data = json_object_get(root, "data");
    messages = json_object_get(data, "messages");
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(messages));
    assert_message(messages, 0, "colon", "<script>", "Colon");
    json_decref(root);

    root = list_mailbox("mbx:foods/a1:missing");
    assert_call_error(root, "not_found", "mailbox");
    json_decref(root);
    root = call_reply("message.list", "{\"view\":{\"kind\":\"mailbox\",\"id\":\"mbx:foods/a1:in\"},\"offset\":0}");
    assert_call_error(root, "bad_args", "offset");
    json_decref(root);
    root = call_reply("message.list", "{\"view\":{\"kind\":\"unified\",\"id\":\"mbx:foods/a1:in\"}}");
    assert_call_error(root, "bad_args", "view.id");
    json_decref(root);
    root = call_reply("message.list", "{\"view\":{\"kind\":\"unified\"}}");
    assert_call_error(root, "bad_args", "view.name");
    json_decref(root);
    root = call_reply("message.list", "{\"view\":{\"kind\":\"unified\",\"name\":\"later\"}}");
    assert_call_error(root, "bad_args", "view.name");
    json_decref(root);
    root = call_reply("message.list", "{\"view\":{\"kind\":\"nope\"}}");
    assert_call_error(root, "bad_args", "view.kind");
    json_decref(root);
    root = call_reply("message.list", "{\"view\":{\"kind\":\"mailbox\"}}");
    assert_call_error(root, "bad_args", "view.id");
    json_decref(root);

    root = call_reply("message.list", "{\"view\":{\"kind\":\"unified\",\"name\":\"inbox\"}}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_is_null(json_object_get(data, "accountId")));
    TEST_ASSERT_EQUAL_INT(4, (int)json_integer_value(json_object_get(data, "total")));
    messages = json_object_get(data, "messages");
    assert_message(messages, 0, "other", "Bea", "Courses");
    assert_message(messages, 1, "tie", "", "");
    assert_message(messages, 2, "mid", "a@b", "Say \"hi\"");
    TEST_ASSERT_EQUAL_STRING("foods/a1", json_string_value(json_object_get(json_array_get(messages, 2), "raId")));
    TEST_ASSERT_EQUAL_STRING("courses/b1", json_string_value(json_object_get(json_array_get(messages, 0), "raId")));
    assert_message(messages, 3, "old", "Ann", "<b>Hi</b>");
    json_decref(root);

    root = call_reply("message.list", "{\"view\":{\"kind\":\"unified\",\"name\":\"sent\"}}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_is_null(json_object_get(data, "accountId")));
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(json_object_get(data, "total")));
    messages = json_object_get(data, "messages");
    assert_message(messages, 0, "note", "Ann", "Note");
    TEST_ASSERT_EQUAL_STRING("Sam", json_string_value(json_object_get(json_array_get(messages, 0), "to")));
    json_decref(root);

    root = call_reply("message.list", "{\"view\":{\"kind\":\"unified\",\"name\":\"drafts\"}}");
    assert_ok(root);
    data = json_object_get(root, "data");
    messages = json_object_get(data, "messages");
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(json_object_get(data, "total")));
    assert_message(messages, 0, "draft", "Ann", "Draft");
    TEST_ASSERT_EQUAL_STRING("Bea", json_string_value(json_object_get(json_array_get(messages, 0), "to")));
    json_decref(root);

    root = call_reply("message.list", "{\"view\":{\"kind\":\"unified\",\"name\":\"unread\"}}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_INT(6, (int)json_integer_value(json_object_get(data, "total")));
    messages = json_object_get(data, "messages");
    assert_message(messages, 0, "other", "Bea", "Courses");
    assert_message(messages, 1, "draft", "Ann", "Draft");
    assert_message(messages, 2, "tie", "", "");
    json_decref(root);

    root = call_reply("message.list", "{\"view\":{\"kind\":\"unified\",\"name\":\"flagged\"}}");
    assert_ok(root);
    data = json_object_get(root, "data");
    messages = json_object_get(data, "messages");
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(json_object_get(data, "total")));
    assert_message(messages, 0, "mid", "a@b", "Say \"hi\"");
    json_decref(root);

    root = call_reply("message.list", "{\"view\":{\"kind\":\"threaded\",\"id\":\"mbx:foods/a1:in\"}}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_STRING("foods", json_string_value(json_object_get(data, "accountId")));
    TEST_ASSERT_EQUAL_INT(3, (int)json_integer_value(json_object_get(data, "total")));
    messages = json_object_get(data, "messages");
    assert_message(messages, 0, "tie", "", "");
    assert_message(messages, 1, "mid", "a@b", "Say \"hi\"");
    assert_message(messages, 2, "old", "Ann", "<b>Hi</b>");
    json_decref(root);

    root = call_reply("prefs.set", "{\"cache\":{\"listRows\":2}}");
    assert_ok(root);
    json_decref(root);
    root = list_mailbox("mbx:foods/a1:in");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_INT(3, (int)json_integer_value(json_object_get(data, "total")));
    messages = json_object_get(data, "messages");
    TEST_ASSERT_EQUAL_INT(2, (int)json_array_size(messages));
    assert_message(messages, 0, "tie", "", "");
    assert_message(messages, 1, "mid", "a@b", "Say \"hi\"");
    json_decref(root);

    root = call_reply("prefs.set", "{\"cache\":{\"listRows\":10000}}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_db_call(exec_sql_job,
        "UPDATE email SET subject = replace(hex(zeroblob(1100000)), '00', 'x') WHERE id IN ('mid', 'old')"),
        g_sql_err);
    root = list_mailbox("mbx:foods/a1:in");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_INT(3, (int)json_integer_value(json_object_get(data, "total")));
    messages = json_object_get(data, "messages");
    TEST_ASSERT_EQUAL_INT(2, (int)json_array_size(messages));
    TEST_ASSERT_EQUAL_STRING("tie", json_string_value(json_object_get(json_array_get(messages, 0), "id")));
    TEST_ASSERT_EQUAL_STRING("mid", json_string_value(json_object_get(json_array_get(messages, 1), "id")));
    json_decref(root);

    root = call_reply("debug.seed_messages", "{\"mailboxId\":\"mbx:foods/a1:empty\",\"count\":3}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_INT(3, (int)json_integer_value(json_object_get(data, "inserted")));
    TEST_ASSERT_EQUAL_STRING("mbx:foods/a1:empty", json_string_value(json_object_get(data, "mailboxId")));
    json_decref(root);
    root = list_mailbox("mbx:foods/a1:empty");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_INT(3, (int)json_integer_value(json_object_get(data, "total")));
    messages = json_object_get(data, "messages");
    TEST_ASSERT_EQUAL_INT(3, (int)json_array_size(messages));
    TEST_ASSERT_EQUAL_STRING("Seed", json_string_value(json_object_get(json_array_get(messages, 0), "from")));
    TEST_ASSERT_EQUAL_STRING("Seed 1", json_string_value(json_object_get(json_array_get(messages, 0), "subject")));
    json_decref(root);

    root = call_reply("prefs.set", "{\"cache\":{\"listRows\":2}}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("debug.seed_messages", "{\"mailboxId\":\"mbx:foods/a1:empty\",\"count\":9}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(2, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "inserted")));
    json_decref(root);
    root = list_mailbox("mbx:foods/a1:empty");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_INT(5, (int)json_integer_value(json_object_get(data, "total")));
    TEST_ASSERT_EQUAL_INT(2, (int)json_array_size(json_object_get(data, "messages")));
    json_decref(root);

    root = call_reply("debug.seed_messages", "{\"mailboxId\":\"mbx:foods/a1:missing\",\"count\":1}");
    assert_call_error(root, "not_found", "mailbox");
    json_decref(root);
    root = call_reply("debug.seed_messages", "{\"mailboxId\":\"mbx:foods/a1:empty\",\"count\":0}");
    assert_call_error(root, "bad_args", "count");
    json_decref(root);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_message_list_folder);
    return UNITY_END();
}
