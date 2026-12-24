#include "harness.h"
#include "unity.h"


/* The cap is 2 and two local folders are missing, so the next sync walks the
   tree again. That walk must not drop the Inbox links. A folder the server
   does not return is still removed, and its link goes with it. */
void test_sync_mailbox_refresh_keeps_links(void) {
    char path[160];
    char got[192];
    json_t *root;
    int n;

    start_email_account("mkeep", "?maxObjectsInGet=2&emails=3", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM email_mailbox WHERE ra_id='mkeep/a1' AND mailbox_id='in'", 3, "mkeep", got,
        sizeof(got)),
        got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='mkeep' AND state='idle'", 1, "mkeep", got, sizeof(got)),
        got);
    TEST_ASSERT_EQUAL_INT(4, scalar_int(path, "SELECT count(*) FROM mailbox WHERE ra_id='mkeep/a1'"));
    TEST_ASSERT_TRUE(exec_sql(path, "DELETE FROM mailbox WHERE ra_id='mkeep/a1' AND id IN ('sent','drafts')") >= 2);
    TEST_ASSERT_EQUAL_INT(1, exec_sql(path,
        "INSERT INTO mailbox (ra_id, id, name, sort_order, total, unread, total_threads, unread_threads, "
        "my_rights, is_subscribed) VALUES ('mkeep/a1', 'stale', 'Stale', 99, 0, 0, 0, 0, '', 1)"));
    TEST_ASSERT_EQUAL_INT(1, exec_sql(path,
        "INSERT INTO email_mailbox (email_rowid, ra_id, mailbox_id, received_at) "
        "SELECT rowid, ra_id, 'stale', received_at FROM email WHERE ra_id='mkeep/a1' LIMIT 1"));
    n = pav_sync_attempt_count("mkeep");
    root = call_reply("sync.now", "{\"accountId\":\"mkeep\"}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_attempts("mkeep", n + 1, got, sizeof(got)), got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM mailbox m JOIN account_state a ON a.account_id='mkeep' "
        "WHERE m.ra_id='mkeep/a1' AND m.id='sent' AND a.state='idle'",
        1, "mkeep", got, sizeof(got)),
        got);
    TEST_ASSERT_EQUAL_INT(3, scalar_int(path,
        "SELECT count(*) FROM email_mailbox WHERE ra_id='mkeep/a1' AND mailbox_id='in'"));
    TEST_ASSERT_EQUAL_INT(3, scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='mkeep/a1'"));
    TEST_ASSERT_EQUAL_INT(0, scalar_int(path, "SELECT count(*) FROM mailbox WHERE ra_id='mkeep/a1' AND id='stale'"));
    TEST_ASSERT_EQUAL_INT(0, scalar_int(path,
        "SELECT count(*) FROM email_mailbox WHERE ra_id='mkeep/a1' AND mailbox_id='stale'"));
    TEST_ASSERT_EQUAL_INT(1, scalar_int(path, "SELECT count(*) FROM mailbox WHERE ra_id='mkeep/a1' AND id='drafts'"));
    TEST_ASSERT_EQUAL_INT(4, scalar_int(path, "SELECT count(*) FROM mailbox WHERE ra_id='mkeep/a1'"));
    /* The fake keyring holds 32 secrets for the whole process. Drop this one. */
    root = call_reply("account.remove", "{\"id\":\"mkeep\"}");
    assert_ok(root);
    json_decref(root);
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_sync_mailbox_refresh_keeps_links);
    return UNITY_END();
}
