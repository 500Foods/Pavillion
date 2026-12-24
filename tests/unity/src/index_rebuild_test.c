#include "harness.h"
#include "unity.h"


void test_index_rebuild(void) {
    json_t *root;
    json_t *rows;
    json_t *item;
    const char *id;
    const char *id2;
    const char *sql = "INSERT INTO account_state (account_id) VALUES ('q1');"
                      "INSERT INTO remote_account (id, account_id, jmap_account_id) VALUES ('q1/a', 'q1', 'a');"
                      "INSERT INTO email (rowid, ra_id, id, subject, from_json, to_json, cc_json, received_at, seen, "
                      "body_state) VALUES "
                      "(1, 'q1/a', 'a', 'rebuildalpha', '[]', '[]', '[]', 1, 0, 'none'),"
                      "(2, 'q1/a', 'b', 'rebuildbeta', '[]', '[]', '[]', 2, 0, 'none');"
                      "INSERT INTO email_fts (rowid, subject, from_text, to_text, body) VALUES "
                      "(1, 'rebuildalpha', '', '', ''), (2, 'rebuildbeta', '', '', '');";

    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    root = call_reply("index.rebuild", "{}");
    assert_ok(root);
    id = json_string_value(json_object_get(json_object_get(root, "data"), "activityId"));
    TEST_ASSERT_NOT_NULL(id);
    id = strdup(id);
    json_decref(root);
    TEST_ASSERT_NOT_NULL(id);
    wait_rebuild(id);
    free((void *)id);

    TEST_ASSERT_EQUAL_INT_MESSAGE(0, pav_db_call(exec_sql_job, (void *)sql), g_sql_err);
    TEST_ASSERT_EQUAL_INT_MESSAGE(
        0, pav_db_call(exec_sql_job, "INSERT INTO email_fts(email_fts) VALUES('delete-all');"), g_sql_err);
    root = call_reply("search.run", "{\"query\":\"rebuildalpha\",\"server\":false}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(0, reply_total(root));
    json_decref(root);

    root = call_reply("index.rebuild", "{}");
    assert_ok(root);
    id = json_string_value(json_object_get(json_object_get(root, "data"), "activityId"));
    TEST_ASSERT_NOT_NULL(id);
    id = strdup(id);
    json_decref(root);
    {
        json_t *again = call_reply("index.rebuild", "{}");
        const char *second;

        assert_ok(again);
        second = json_string_value(json_object_get(json_object_get(again, "data"), "activityId"));
        TEST_ASSERT_NOT_NULL(second);
        id2 = strdup(second);
        json_decref(again);
    }
    rows = activity_rows(0);
    item = find_act(rows, id);
    if (item != NULL && strcmp(json_string_value(json_object_get(item, "state")), "running") == 0) {
        TEST_ASSERT_EQUAL_STRING(id, id2);
    }
    json_decref(rows);
    wait_rebuild(id);
    wait_rebuild(id2);
    free((void *)id);
    free((void *)id2);
    root = call_reply("search.run", "{\"query\":\"rebuildalpha\",\"server\":false}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(1, reply_total(root));
    json_decref(root);
    root = call_reply("search.run", "{\"query\":\"rebuildbeta\",\"server\":false}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(1, reply_total(root));
    json_decref(root);
    root = call_reply("index.rebuild", "{\"extra\":1}");
    assert_call_error(root, "bad_args", "extra");
    json_decref(root);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_index_rebuild);
    return UNITY_END();
}
