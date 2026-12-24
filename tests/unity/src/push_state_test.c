#include "harness.h"
#include "unity.h"


/* Reads the recorded Stalwart Mailbox/get and asks the fixture for those
   arguments. The fixture returns the file. It does not go through Mailbox/set. */
/* A StateChange on the held stream stores the overlay and posts messages_changed. */
void test_push_state_change_triggers_changes(void) {
    char path[160];
    char got[192];
    int hits;
    static const char overlay[] =
        "{\"emailState\":\"em-2\",\"threadState\":\"th-2\","
        "\"create\":[{\"id\":\"e9\",\"threadId\":\"t9\",\"mailboxIds\":{\"in\":true},"
        "\"keywords\":{\"$seen\":true},\"size\":1009,\"receivedAt\":\"2023-11-14T22:13:29Z\","
        "\"sentAt\":\"2023-11-14T22:12:59Z\",\"messageId\":[\"<e9@test-a.local>\"],"
        "\"subject\":\"Hello 9\",\"from\":[{\"name\":\"Ann\",\"email\":\"ann@example.com\"}],"
        "\"to\":[{\"name\":\"Andrew\",\"email\":\"andrew@test-a.local\"}],\"cc\":[],\"bcc\":[],"
        "\"replyTo\":[{\"name\":\"Ann\",\"email\":\"ann@example.com\"}],\"preview\":\"preview 9\","
        "\"hasAttachment\":false,\"blobId\":\"b9\"}],"
        "\"threadUpdate\":[{\"id\":\"t9\",\"emailIds\":[\"e9\"]}]}";

    start_email_account("pchg", "?emails=4", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, "SELECT count(*) FROM email WHERE ra_id='pchg/a1'", 4, "pchg", got,
                                                 sizeof(got)),
                                  got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='pchg' AND state='idle'", 1, "pchg", got, sizeof(got)),
        got);
    wait_push_live("pchg");
    msg_watch_begin("pchg");
    write_email_delta( overlay);
    TEST_ASSERT_EQUAL_INT(0, fixture_proxy_q("pushState=1"));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, "SELECT count(*) FROM email WHERE ra_id='pchg/a1' AND id='e9'", 1,
                                                 "pchg", got, sizeof(got)),
                                  got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='pchg' AND state='idle'", 1, "pchg", got, sizeof(got)),
        got);
    hits = msg_watch_end();
    TEST_ASSERT_TRUE(hits >= 1);
    TEST_ASSERT_NOT_NULL(strstr(g_msg_all, "\"e9\""));
    clear_email_overlay();
    remove_fixture_account("pchg");
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_push_state_change_triggers_changes);
    return UNITY_END();
}
