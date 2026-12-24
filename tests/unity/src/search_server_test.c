#include "harness.h"
#include "unity.h"


void test_search_run_server(void) {
    char path[160];
    char got[192];
    json_t *root;
    json_t *data;
    json_t *messages;
    json_t *row;
    json_t *rows;
    json_t *item;
    size_t i;
    int saw = 0;

    /* The fake keyring holds 32 secrets for the whole process. Earlier fixture
       tests leave theirs. Drop one so this add has a slot. */
    (void)pav_secret_delete("pavillion", "default/dblob");
    start_email_account("qsrv", "?emails=4", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, "SELECT count(*) FROM email WHERE ra_id='qsrv/a1'", 4, "qsrv",
                                                got, sizeof(got)),
                                  got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_account_state(path, "qsrv", "idle", got, sizeof(got)), got);

    root = call_reply("search.run", "{\"query\":\"subject:\\\"Hello 0\\\"\",\"server\":false}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(1, reply_total(root));
    json_decref(root);

    TEST_ASSERT_TRUE(exec_sql(path,
        "INSERT INTO email_fts(email_fts, rowid, subject, from_text, to_text, body) "
        "SELECT 'delete', rowid, 'Hello 0', 'Ann <ann@example.com>', "
        "'Andrew <andrew@test-a.local>, Bea <bea@example.com>', '' "
        "FROM email WHERE ra_id='qsrv/a1' AND id='e0'") >= 0);
    TEST_ASSERT_EQUAL_INT(1, exec_sql(path, "DELETE FROM email_mailbox WHERE ra_id='qsrv/a1' AND email_rowid IN "
                                           "(SELECT rowid FROM email WHERE ra_id='qsrv/a1' AND id='e0')"));
    TEST_ASSERT_EQUAL_INT(1, exec_sql(path, "DELETE FROM email WHERE ra_id='qsrv/a1' AND id='e0'"));

    root = call_reply("search.run", "{\"query\":\"subject:\\\"Hello 0\\\"\",\"server\":false}");
    assert_ok(root);
    TEST_ASSERT_EQUAL_INT(0, reply_total(root));
    json_decref(root);

    root = call_reply("search.run", "{\"query\":\"subject:\\\"Hello 0\\\"\",\"server\":true}");
    assert_ok(root);
    data = json_object_get(root, "data");
    TEST_ASSERT_TRUE(json_is_false(json_object_get(data, "serverPending")));
    TEST_ASSERT_EQUAL_INT(1, reply_total(root));
    messages = json_object_get(data, "messages");
    TEST_ASSERT_TRUE(json_is_array(messages));
    for (i = 0; i < json_array_size(messages); i++) {
        row = json_array_get(messages, i);
        if (strcmp(json_string_value(json_object_get(row, "id")), "e0") == 0) {
            TEST_ASSERT_TRUE(json_is_true(json_object_get(row, "serverOnly")));
            saw = 1;
        }
    }
    TEST_ASSERT_TRUE(saw);
    json_decref(root);

    rows = activity_rows(1);
    item = NULL;
    for (i = 0; i < json_array_size(rows); i++) {
        json_t *one = json_array_get(rows, i);
        const char *kind = json_string_value(json_object_get(one, "kind"));

        if (kind != NULL && strcmp(kind, "search.server") == 0) {
            item = one;
        }
    }
    TEST_ASSERT_NOT_NULL(item);
    TEST_ASSERT_EQUAL_STRING("done", json_string_value(json_object_get(item, "state")));
    json_decref(rows);
    /* The fake keyring holds 32 secrets for the whole process. Drop this one. */
    root = call_reply("account.remove", "{\"id\":\"qsrv\"}");
    assert_ok(root);
    json_decref(root);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_search_run_server);
    return UNITY_END();
}
