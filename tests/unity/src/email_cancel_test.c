#include "harness.h"
#include "unity.h"


/* A cancel drops the held page and leaves no Email state. sync.now stores the rest. */
void test_email_sync_cancel_resumes(void) {
    char path[160];
    char got[192];
    char body[128];
    char why[64];
    json_t *rows;
    json_t *item;
    json_t *root;
    const char *act;
    int n;
    int i;
    int ready = 0;

    TEST_ASSERT_EQUAL_INT(0, fixture_email_hold(0));
    TEST_ASSERT_EQUAL_INT(0, fixture_email_hold(1));
    g_email_hold = 1;
    start_email_account("can", "?maxObjectsInGet=2&emails=6", path, sizeof(path));
    for (i = 0; i < SYNC_WAIT_STEPS; i++) {
        int rows_n = scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='can/a1'");
        int syncing = scalar_int(path,
            "SELECT count(*) FROM account_state WHERE account_id='can' AND state='syncing'");

        if (rows_n >= 2 && syncing == 1) {
            ready = 1;
            break;
        }
        usleep(50000);
    }
    TEST_ASSERT_TRUE_MESSAGE(ready, "sync did not pause after the first page");
    rows = activity_rows(0);
    item = find_sync_act(rows, "can");
    TEST_ASSERT_NOT_NULL(item);
    act = json_string_value(json_object_get(item, "id"));
    TEST_ASSERT_NOT_NULL(act);
    snprintf(body, sizeof(body), "{\"id\":\"%s\"}", act);
    json_decref(rows);
    root = call_reply("activity.cancel", body);
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT(0, fixture_email_hold(0));
    g_email_hold = 0;
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='can' AND state='idle'", 1, "can", got, sizeof(got)),
        got);
    n = scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='can/a1'");
    snprintf(why, sizeof(why), "count %d", n);
    TEST_ASSERT_TRUE_MESSAGE(n >= 2 && n < 6, why);
    TEST_ASSERT_EQUAL_INT(0, scalar_int(path,
        "SELECT count(*) FROM sync_state WHERE ra_id='can/a1' AND type='Email'"));
    rows = activity_rows(1);
    item = find_sync_act(rows, "can");
    TEST_ASSERT_NOT_NULL(item);
    TEST_ASSERT_EQUAL_STRING("cancelled", json_string_value(json_object_get(item, "state")));
    json_decref(rows);
    root = call_reply("sync.now", "{\"accountId\":\"can\"}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count_tries(path,
        "SELECT count(*) FROM email WHERE ra_id='can/a1'", 6, "can", got, sizeof(got), 400), got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='can' AND state='idle'", 1, "can", got, sizeof(got)),
        got);
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM sync_state WHERE ra_id='can/a1' AND type='Email' AND state='em-1'"));
    rows = activity_rows(1);
    item = find_sync_act_last(rows, "can");
    TEST_ASSERT_NOT_NULL(item);
    TEST_ASSERT_EQUAL_STRING("done", json_string_value(json_object_get(item, "state")));
    json_decref(rows);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_email_sync_cancel_resumes);
    return UNITY_END();
}
