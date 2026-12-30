#include "harness.h"
#include "unity.h"

#include <string.h>


void test_smartfolder_starters_and_inbox(void) {
    char sql[2048];
    json_t *root;
    json_t *data;
    json_t *nodes;
    json_t *messages;
    int wrote;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    wrote = snprintf(sql, sizeof(sql),
                     "INSERT INTO account_state (account_id) VALUES ('foods'), ('courses');"
                     "INSERT INTO remote_account (id, account_id, jmap_account_id) VALUES "
                     "('foods/a1', 'foods', 'a1'), ('courses/b1', 'courses', 'b1');"
                     "INSERT INTO mailbox (ra_id, id, name, role) VALUES "
                     "('foods/a1', 'in', 'Inbox', 'inbox'), ('courses/b1', 'in', 'Inbox', 'inbox'), "
                     "('foods/a1', 'tpl', 'templates', NULL), ('foods/a1', 'later', 'Later', NULL);"
                     "INSERT INTO email (rowid, ra_id, id, subject, received_at, seen, draft, size, keywords) VALUES "
                     "(1, 'foods/a1', 'a', 'Foods inbox', 10, 0, 0, 100, NULL),"
                     "(2, 'courses/b1', 'b', 'Courses inbox', 20, 0, 0, 50, NULL),"
                     "(3, 'foods/a1', 'c', 'Template', 30, 1, 0, 25, NULL),"
                     "(4, 'foods/a1', 'd', 'Later', 40, 0, 0, 10, NULL);"
                     "INSERT INTO email_mailbox (email_rowid, ra_id, mailbox_id, received_at) VALUES "
                     "(1, 'foods/a1', 'in', 10), (2, 'courses/b1', 'in', 20), "
                     "(3, 'foods/a1', 'tpl', 30), (4, 'foods/a1', 'later', 40);");
    TEST_ASSERT_TRUE(wrote > 0 && (size_t)wrote < sizeof(sql));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_db_call(exec_sql_job, sql), g_sql_err);

    root = call_reply("smartfolder.list", "{}");
    assert_ok(root);
    nodes = json_object_get(json_object_get(root, "data"), "nodes");
    TEST_ASSERT_EQUAL_INT(7, (int)json_array_size(nodes));
    TEST_ASSERT_EQUAL_STRING("sf:inbox", json_string_value(json_object_get(json_array_get(nodes, 0), "id")));
    TEST_ASSERT_EQUAL_STRING("Inbox", json_string_value(json_object_get(json_array_get(nodes, 0), "label")));
    TEST_ASSERT_EQUAL_INT(2, (int)json_integer_value(json_object_get(json_array_get(nodes, 0), "unread")));
    TEST_ASSERT_EQUAL_INT(2, (int)json_integer_value(json_object_get(json_array_get(nodes, 0), "total")));
    TEST_ASSERT_EQUAL_STRING("sf:templates", json_string_value(json_object_get(json_array_get(nodes, 6), "id")));
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(json_object_get(json_array_get(nodes, 6), "total")));
    TEST_ASSERT_TRUE(json_is_true(json_object_get(json_array_get(nodes, 0), "hasChildren")));
    TEST_ASSERT_EQUAL_STRING("sf:drafts", json_string_value(json_object_get(json_array_get(nodes, 1), "id")));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(json_array_get(nodes, 1), "hasChildren")));
    TEST_ASSERT_EQUAL_INT(0, (int)json_array_size(json_object_get(json_array_get(nodes, 1), "members")));
    {
        json_t *member_ids = json_object_get(json_array_get(nodes, 0), "members");
        int mi;
        int saw_foods = 0;
        int saw_courses = 0;

        TEST_ASSERT_TRUE(json_is_array(member_ids));
        TEST_ASSERT_EQUAL_INT(2, (int)json_array_size(member_ids));
        for (mi = 0; mi < (int)json_array_size(member_ids); mi++) {
            const char *mid = json_string_value(json_array_get(member_ids, mi));

            if (mid != NULL && strcmp(mid, "mbx:foods/a1:in") == 0) {
                saw_foods = 1;
            }
            if (mid != NULL && strcmp(mid, "mbx:courses/b1:in") == 0) {
                saw_courses = 1;
            }
        }
        TEST_ASSERT_TRUE(saw_foods);
        TEST_ASSERT_TRUE(saw_courses);
        member_ids = json_object_get(json_array_get(nodes, 6), "members");
        TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(member_ids));
        TEST_ASSERT_EQUAL_STRING("mbx:foods/a1:tpl", json_string_value(json_array_get(member_ids, 0)));
    }
    json_decref(root);

    root = call_reply("message.list", "{\"view\":{\"kind\":\"smart\",\"id\":\"sf:inbox\"}}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_is_null(json_object_get(data, "accountId")));
    TEST_ASSERT_EQUAL_INT(2, (int)json_integer_value(json_object_get(data, "total")));
    messages = json_object_get(data, "messages");
    TEST_ASSERT_EQUAL_STRING("b", json_string_value(json_object_get(json_array_get(messages, 0), "id")));
    TEST_ASSERT_EQUAL_STRING("a", json_string_value(json_object_get(json_array_get(messages, 1), "id")));
    json_decref(root);

    root = call_reply("message.list", "{\"view\":{\"kind\":\"smart\",\"id\":\"sf:templates\"}}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "total")));
    json_decref(root);

    root = call_reply("smartfolder.set",
                      "{\"id\":\"sf:inbox\",\"members\":[\"mbx:foods/a1:in\"]}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("smartfolder.list", "{}");
    assert_ok(root);
    nodes = json_object_get(json_object_get(root, "data"), "nodes");
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(json_object_get(json_array_get(nodes, 0), "members")));
    TEST_ASSERT_EQUAL_STRING("mbx:foods/a1:in",
                             json_string_value(json_array_get(json_object_get(json_array_get(nodes, 0), "members"), 0)));
    json_decref(root);
    root = call_reply("message.list", "{\"view\":{\"kind\":\"smart\",\"id\":\"sf:inbox\"}}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "total")));
    json_decref(root);

    root = call_reply("smartfolder.create", "{\"name\":\"Work\",\"parentId\":\"sf:inbox\"}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("sf:u1", json_string_value(json_object_get(json_object_get(root, "data"), "id")));
    json_decref(root);
    root = call_reply("smartfolder.set", "{\"id\":\"sf:u1\",\"members\":[\"mbx:foods/a1:later\"]}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("message.list", "{\"view\":{\"kind\":\"smart\",\"id\":\"sf:inbox\"}}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(2, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "total")));
    json_decref(root);
    root = call_reply("smartfolder.list", "{}");
    assert_ok(root);
    nodes = json_object_get(json_object_get(root, "data"), "nodes");
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(json_object_get(json_array_get(nodes, 0), "members")));
    TEST_ASSERT_EQUAL_STRING("mbx:foods/a1:in",
                             json_string_value(json_array_get(json_object_get(json_array_get(nodes, 0), "members"), 0)));
    {
        int ni;
        json_t *child = NULL;

        for (ni = 0; ni < (int)json_array_size(nodes); ni++) {
            json_t *item = json_array_get(nodes, ni);

            if (strcmp(json_string_value(json_object_get(item, "id")), "sf:u1") == 0) {
                child = item;
            }
        }
        TEST_ASSERT_NOT_NULL(child);
        TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(json_object_get(child, "members")));
        TEST_ASSERT_EQUAL_STRING("mbx:foods/a1:later",
                                 json_string_value(json_array_get(json_object_get(child, "members"), 0)));
    }
    json_decref(root);

    root = call_reply("smartfolder.rename", "{\"id\":\"sf:u1\",\"name\":\"Desk\"}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("smartfolder.get", "{\"id\":\"sf:u1\"}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("Desk", json_string_value(json_object_get(json_object_get(root, "data"), "name")));
    json_decref(root);
    root = call_reply("smartfolder.delete", "{\"id\":\"sf:u1\"}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("smartfolder.get", "{\"id\":\"sf:u1\"}");
    assert_call_error(root, "not_found", "smart folder");
    json_decref(root);
    root = call_reply("message.list", "{\"view\":{\"kind\":\"smart\",\"id\":\"sf:missing\"}}");
    assert_call_error(root, "not_found", "smart folder");
    json_decref(root);

    root = call_reply("smartfolder.create", "{\"name\":\"Unread\",\"query\":\"is:unread\"}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("sf:u1", json_string_value(json_object_get(json_object_get(root, "data"), "id")));
    json_decref(root);
    root = call_reply("smartfolder.get", "{\"id\":\"sf:u1\"}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("is:unread", json_string_value(json_object_get(json_object_get(root, "data"), "query")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(json_object_get(root, "data"), "icon")));
    json_decref(root);
    root = call_reply("smartfolder.list", "{}");
    assert_ok(root);
    nodes = json_object_get(json_object_get(root, "data"), "nodes");
    TEST_ASSERT_EQUAL_INT(8, (int)json_array_size(nodes));
    TEST_ASSERT_EQUAL_STRING("sf:u1", json_string_value(json_object_get(json_array_get(nodes, 7), "id")));
    TEST_ASSERT_EQUAL_INT(3, (int)json_integer_value(json_object_get(json_array_get(nodes, 7), "total")));
    TEST_ASSERT_EQUAL_INT(3, (int)json_integer_value(json_object_get(json_array_get(nodes, 7), "unread")));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(json_array_get(nodes, 7), "hasChildren")));
    TEST_ASSERT_EQUAL_INT(0, (int)json_array_size(json_object_get(json_array_get(nodes, 7), "members")));
    json_decref(root);
    root = call_reply("message.list", "{\"view\":{\"kind\":\"smart\",\"id\":\"sf:u1\"}}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_EQUAL_INT(3, (int)json_integer_value(json_object_get(data, "total")));
    messages = json_object_get(data, "messages");
    TEST_ASSERT_EQUAL_STRING("d", json_string_value(json_object_get(json_array_get(messages, 0), "id")));
    TEST_ASSERT_EQUAL_STRING("b", json_string_value(json_object_get(json_array_get(messages, 1), "id")));
    TEST_ASSERT_EQUAL_STRING("a", json_string_value(json_object_get(json_array_get(messages, 2), "id")));
    json_decref(root);
    root = call_reply("smartfolder.set",
                      "{\"id\":\"sf:u1\",\"icon\":\"<i class=\\\"fa-solid fa-star\\\"></i>\"}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("smartfolder.get", "{\"id\":\"sf:u1\"}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("<i class=\"fa-solid fa-star\"></i>",
                             json_string_value(json_object_get(json_object_get(root, "data"), "icon")));
    json_decref(root);
    root = call_reply("smartfolder.set", "{\"id\":\"sf:inbox\",\"icon\":\"<i class=\\\"fa-solid fa-star\\\"></i>\"}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("smartfolder.get", "{\"id\":\"sf:inbox\"}");
    assert_ok(root);
    TEST_ASSERT_TRUE(json_is_null(json_object_get(json_object_get(root, "data"), "icon")));
    json_decref(root);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_smartfolder_starters_and_inbox);
    return UNITY_END();
}
