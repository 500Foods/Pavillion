#include "harness.h"
#include "unity.h"


void test_sync_mailboxes_initial(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char session_url[512];
    char path[160];
    char got[192];
    json_t *root;
    json_t *idents;
    json_t *andrew;
    json_t *rows;
    json_t *item;
    int waited;
    int hit;

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");
    make_slot(g_cfg_dir, sizeof(g_cfg_dir));
    TEST_ASSERT_EQUAL_INT(0, pavillion_start(g_cfg_dir, NULL, 0));
    pav_sync_set_poll_ms(3600000);
    mbx_watch_begin("init");
    snprintf(session_url, sizeof(session_url), "%s/jmap/session", url);
    add_fixture_account("init", session_url, ca);
    db_path_for_cfg(path, sizeof(path));
    waited = wait_count(path,
                        "SELECT count(*) FROM mailbox WHERE ra_id='init/a1' AND id='later' AND name='Later' "
                        "AND parent_id='in' AND unread=1 AND total=3",
                        1, "init", got, sizeof(got));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, waited, got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='init' AND state='idle'", 1, "init", got, sizeof(got)),
        got);
    hit = mbx_watch_end();
    TEST_ASSERT_EQUAL_INT(1, hit);
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM sync_state WHERE ra_id='init/a1' AND type='Mailbox' AND state='mbx-1'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM sync_state WHERE ra_id='init/a1' AND type='Identity' AND state='idn-1'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM sync_state WHERE ra_id='init/a2' AND type='Mailbox' AND state='mbx-1'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM sync_state WHERE ra_id='init/a2' AND type='Identity' AND state='idn-1'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM identity WHERE ra_id='init/a1' AND email='andrew@test-a.local' AND may_delete=0"));
    TEST_ASSERT_EQUAL_INT(4, scalar_int(path, "SELECT count(*) FROM mailbox WHERE ra_id='init/a1'"));
    TEST_ASSERT_EQUAL_INT(2, scalar_int(path, "SELECT count(*) FROM mailbox WHERE ra_id='init/a2'"));
    TEST_ASSERT_EQUAL_INT(1, pav_sync_attempt_count("init"));

    root = call_reply("identity.list", "{\"accountId\":\"init\"}");
    assert_ok(root);
    idents = json_object_get(json_object_get(root, "data"), "identities");
    TEST_ASSERT_EQUAL_INT(2, json_array_size(idents));
    TEST_ASSERT_EQUAL_STRING("alice@test-a.local",
                             json_string_value(json_object_get(json_array_get(idents, 0), "email")));
    andrew = json_array_get(idents, 1);
    TEST_ASSERT_EQUAL_STRING("init", json_string_value(json_object_get(andrew, "accountId")));
    TEST_ASSERT_EQUAL_STRING("init/a1", json_string_value(json_object_get(andrew, "raId")));
    TEST_ASSERT_EQUAL_STRING("Andrew", json_string_value(json_object_get(andrew, "name")));
    TEST_ASSERT_EQUAL_STRING("andrew@test-a.local", json_string_value(json_object_get(andrew, "email")));
    TEST_ASSERT_TRUE(json_is_false(json_object_get(andrew, "mayDelete")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(andrew, "replyTo")));
    TEST_ASSERT_TRUE(json_is_null(json_object_get(andrew, "bcc")));
    json_decref(root);

    rows = activity_rows(1);
    item = find_sync_act(rows, "init");
    TEST_ASSERT_NOT_NULL(item);
    TEST_ASSERT_EQUAL_STRING("done", json_string_value(json_object_get(item, "state")));
    TEST_ASSERT_EQUAL_STRING("Messages", json_string_value(json_object_get(item, "detail")));
    json_decref(rows);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_sync_mailboxes_initial);
    return UNITY_END();
}
