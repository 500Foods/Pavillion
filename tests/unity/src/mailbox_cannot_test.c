#include "harness.h"
#include "unity.h"


void test_sync_mailboxes_cannot_calculate(void) {
    char path[160];
    char got[192];
    char mbx_state[64];
    char why[512];
    json_t *root;
    int n;
    int waited_rc;

    sync_slot("calc", 0, path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM sync_state s, account_state a "
        "WHERE s.ra_id='calc/a1' AND s.type='Mailbox' AND s.state='mbx-1' "
        "AND a.account_id='calc' AND a.state='idle'",
        1, "calc", got, sizeof(got)), got);
    TEST_ASSERT_TRUE(exec_sql(path,
        "UPDATE sync_state SET state='gone' WHERE ra_id='calc/a1' AND type='Mailbox'") >= 1);
    n = pav_sync_attempt_count("calc");
    root = call_reply("sync.now", "{\"accountId\":\"calc\"}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_attempts("calc", n + 1, got, sizeof(got)), got);
    waited_rc = wait_count(path,
        "SELECT count(*) FROM sync_state s, account_state a "
        "WHERE s.ra_id='calc/a1' AND s.type='Mailbox' AND s.state='mbx-1' "
        "AND a.account_id='calc' AND a.state='idle'",
        1, "calc", got, sizeof(got));
    scalar_text(path, "SELECT state FROM sync_state WHERE ra_id='calc/a1' AND type='Mailbox'", mbx_state,
                sizeof(mbx_state));
    snprintf(why, sizeof(why), "%s mailbox_state=%s gets=%d changes=%d", got,
             mbx_state[0] != '\0' ? mbx_state : "(none)", trace_count("Mailbox/get"), trace_count("Mailbox/changes"));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, waited_rc, why);
    TEST_ASSERT_EQUAL_INT(4, scalar_int(path, "SELECT count(*) FROM mailbox WHERE ra_id='calc/a1'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM identity WHERE ra_id='calc/a1' AND email='andrew@test-a.local'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM sync_state WHERE ra_id='calc/a1' AND type='Identity' AND state='idn-1'"));
    TEST_ASSERT_EQUAL_INT(n + 1, pav_sync_attempt_count("calc"));
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_sync_mailboxes_cannot_calculate);
    return UNITY_END();
}
