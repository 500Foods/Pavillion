#include "harness.h"
#include "unity.h"


/* Dropped folder links come back on the next sync. The email rows and the
   Email state stay. The fixture Inbox total is 0, so the test raises it. */
void test_email_membership_repair(void) {
    char path[160];
    char got[192];
    json_t *root;
    json_t *lines;

    start_email_account("erep", "?emails=4", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, "SELECT count(*) FROM email WHERE ra_id='erep/a1'", 4, "erep",
                                                 got, sizeof(got)),
                                  got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM email_mailbox WHERE ra_id='erep/a1' AND mailbox_id='in'", 4, "erep", got, sizeof(got)),
        got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='erep' AND state='idle'", 1, "erep", got, sizeof(got)),
        got);
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM sync_state WHERE ra_id='erep/a1' AND type='Email' AND state='em-1'"));
    TEST_ASSERT_EQUAL_INT(1, exec_sql(path, "UPDATE mailbox SET total=4 WHERE ra_id='erep/a1' AND id='in'"));
    TEST_ASSERT_TRUE(exec_sql(path, "DELETE FROM email_mailbox WHERE ra_id='erep/a1'") >= 4);
    TEST_ASSERT_EQUAL_INT(4, scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='erep/a1'"));
    TEST_ASSERT_EQUAL_INT(0, scalar_int(path, "SELECT count(*) FROM email_mailbox WHERE ra_id='erep/a1'"));
    sync_one("erep");
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM email_mailbox WHERE ra_id='erep/a1' AND mailbox_id='in'", 4, "erep", got, sizeof(got)),
        got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='erep' AND state='idle'", 1, "erep", got, sizeof(got)),
        got);
    TEST_ASSERT_EQUAL_INT(4, scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='erep/a1'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path,
        "SELECT count(*) FROM sync_state WHERE ra_id='erep/a1' AND type='Email' AND state='em-1'"));
    root = call_reply("log.tail", "{\"minLevel\":\"info\",\"subsystems\":[\"sync\"],\"limit\":10000}");
    lines = tail_lines(root);
    TEST_ASSERT_TRUE(lines_contain(lines, "mail membership erep"));
    json_decref(root);
    /* The fake keyring holds 32 secrets for the whole process. Drop this one. */
    root = call_reply("account.remove", "{\"id\":\"erep\"}");
    assert_ok(root);
    json_decref(root);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_email_membership_repair);
    return UNITY_END();
}
