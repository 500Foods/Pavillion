#include "harness.h"
#include "unity.h"

#include <string.h>


static void seed_contacts(void) {
    char sql[4096];
    int wrote;

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    wrote = snprintf(sql, sizeof(sql),
                     "INSERT INTO account_state (account_id) VALUES ('init');"
                     "INSERT INTO remote_account (id, account_id, jmap_account_id) VALUES ('init/a1', 'init', 'a1');"
                     "INSERT INTO addressbook (ra_id, id, name, is_default, my_rights) VALUES "
                     "('init/a1', 'ab1', 'Andrew', 1, '{}'), ('init/a1', 'ab2', 'Work', 0, '{}'), "
                     "('init/a1', 'ab3', 'Trusted Senders', 0, '{}');"
                     "INSERT INTO contact (rowid, ra_id, id, book_ids, uid, full_name, sort_name, emails_json, "
                     "card_json, allow_remote, created, updated) VALUES "
                     "(1, 'init/a1', 'c-ada', '[\"ab1\"]', 'u1', 'Ada Lovelace', 'Lovelace Ada', "
                     "'[\"ada@example.com\"]', '{}', 0, 1, 1),"
                     "(2, 'init/a1', 'c-alan', '[\"ab2\"]', 'u2', 'Alan Turing', 'Turing Alan', "
                     "'[\"alan@example.com\"]', '{}', 0, 1, 1),"
                     "(3, 'init/a1', 'c-trust', '[\"ab3\"]', 'u3', 'Trusted Person', 'Person Trusted', "
                     "'[\"trust@example.com\"]', '{}', 0, 1, 1);"
                     "INSERT INTO contact_fts(rowid, full_name, emails, org, notes) VALUES "
                     "(1, 'Ada Lovelace', 'ada@example.com', '', ''),"
                     "(2, 'Alan Turing', 'alan@example.com', '', ''),"
                     "(3, 'Trusted Person', 'trust@example.com', '', '');");
    TEST_ASSERT_TRUE(wrote > 0 && (size_t)wrote < sizeof(sql));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_db_call(exec_sql_job, sql), g_sql_err);
}


void test_contactsmart_starters_and_marks(void) {
    json_t *root;
    json_t *nodes;
    json_t *rows;
    json_t *marks;

    seed_contacts();
    root = call_reply("contactsmart.list", "{}");
    assert_ok(root);
    nodes = json_object_get(json_object_get(root, "data"), "nodes");
    TEST_ASSERT_EQUAL_INT(4, (int)json_array_size(nodes));
    TEST_ASSERT_EQUAL_STRING("cs:all", json_string_value(json_object_get(json_array_get(nodes, 0), "id")));
    TEST_ASSERT_EQUAL_INT(3, (int)json_integer_value(json_object_get(json_array_get(nodes, 0), "total")));
    TEST_ASSERT_EQUAL_STRING("cs:trusted", json_string_value(json_object_get(json_array_get(nodes, 3), "id")));
    TEST_ASSERT_EQUAL_INT(1, (int)json_integer_value(json_object_get(json_array_get(nodes, 3), "total")));
    json_decref(root);

    root = call_reply("contact.list", "{\"smartId\":\"cs:all\",\"offset\":0,\"limit\":10}");
    assert_ok(root);
    rows = json_object_get(json_object_get(root, "data"), "contacts");
    TEST_ASSERT_EQUAL_INT(3, (int)json_array_size(rows));
    TEST_ASSERT_TRUE(json_is_array(json_object_get(json_array_get(rows, 0), "marks")));
    json_decref(root);

    root = call_reply("mark.set", "{\"kind\":\"contact\",\"id\":\"init/a1/c-ada\",\"mark\":\"star\",\"on\":true}");
    assert_ok(root);
    marks = json_object_get(json_object_get(root, "data"), "marks");
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(marks));
    TEST_ASSERT_EQUAL_STRING("star", json_string_value(json_array_get(marks, 0)));
    json_decref(root);

    root = call_reply("contact.get", "{\"id\":\"init/a1/c-ada\"}");
    assert_ok(root);
    marks = json_object_get(json_object_get(root, "data"), "marks");
    TEST_ASSERT_EQUAL_STRING("star", json_string_value(json_array_get(marks, 0)));
    json_decref(root);

    root = call_reply("mark.set", "{\"kind\":\"contactsmart\",\"id\":\"cs:all\",\"mark\":\"heart\",\"on\":true}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("contactsmart.get", "{\"id\":\"cs:all\"}");
    assert_ok(root);
    marks = json_object_get(json_object_get(root, "data"), "marks");
    TEST_ASSERT_EQUAL_STRING("heart", json_string_value(json_array_get(marks, 0)));
    json_decref(root);
}


void test_contactsmart_custom_search_and_nest(void) {
    json_t *root;
    json_t *rows;

    seed_contacts();
    root = call_reply("contactsmart.create", "{\"name\":\"Work\"}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("cs:u1", json_string_value(json_object_get(json_object_get(root, "data"), "id")));
    json_decref(root);
    root = call_reply("contactsmart.set", "{\"id\":\"cs:u1\",\"members\":[\"init/a1/ab2\"]}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("contact.list", "{\"smartId\":\"cs:u1\",\"offset\":0,\"limit\":10}");
    assert_ok(root);
    rows = json_object_get(json_object_get(root, "data"), "contacts");
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(rows));
    TEST_ASSERT_EQUAL_STRING("Alan Turing", json_string_value(json_object_get(json_array_get(rows, 0), "fullName")));
    json_decref(root);

    root = call_reply("contactsmart.create", "{\"name\":\"Ada\",\"query\":\"Lovelace\"}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_STRING("cs:u2", json_string_value(json_object_get(json_object_get(root, "data"), "id")));
    json_decref(root);
    root = call_reply("contact.list", "{\"smartId\":\"cs:u2\",\"offset\":0,\"limit\":10}");
    assert_ok(root);
    rows = json_object_get(json_object_get(root, "data"), "contacts");
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(rows));
    TEST_ASSERT_EQUAL_STRING("Ada Lovelace", json_string_value(json_object_get(json_array_get(rows, 0), "fullName")));
    json_decref(root);

    root = call_reply("contactsmart.create", "{\"name\":\"Both\",\"parentId\":\"cs:u1\"}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("contactsmart.set", "{\"id\":\"cs:u3\",\"members\":[\"init/a1/ab1\"]}");
    assert_ok(root);
    json_decref(root);
    root = call_reply("contact.list", "{\"smartId\":\"cs:u1\",\"offset\":0,\"limit\":10}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(2, (int)json_integer_value(json_object_get(json_object_get(root, "data"), "total")));
    json_decref(root);

    root = call_reply("contact.list", "{\"smartId\":\"cs:trusted\",\"offset\":0,\"limit\":10}");
    assert_ok(root);
    rows = json_object_get(json_object_get(root, "data"), "contacts");
    TEST_ASSERT_EQUAL_INT(1, (int)json_array_size(rows));
    TEST_ASSERT_EQUAL_STRING("Trusted Person", json_string_value(json_object_get(json_array_get(rows, 0), "fullName")));
    json_decref(root);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_contactsmart_starters_and_marks);
    RUN_TEST(test_contactsmart_custom_search_and_nest);
    return UNITY_END();
}
