#include "harness.h"
#include "unity.h"


/* Three refused streams fall back to the poll, which still stores a change. */
void test_push_fallback_to_poll(void) {
    char path[160];
    char got[192];
    int i;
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

    TEST_ASSERT_EQUAL_INT(0, fixture_proxy_q("pushFail=1"));
    start_email_account("pfall", "?emails=4", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='pfall' AND state='idle'", 1, "pfall", got, sizeof(got)),
        got);
    for (i = 0; i < 120; i++) {
        if (pav_sync_push_fallback("pfall")) {
            break;
        }
        usleep(100000);
    }
    if (!pav_sync_push_fallback("pfall")) {
        char why[192];

        snprintf(why, sizeof(why), "push did not fall back after three failures live=%d events=%d",
                 pav_sync_push_live("pfall"), events_count());
        TEST_FAIL_MESSAGE(why);
    }
    TEST_ASSERT_FALSE(pav_sync_push_live("pfall"));
    write_email_delta( overlay);
    pav_sync_set_poll_ms(1000);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, "SELECT count(*) FROM email WHERE ra_id='pfall/a1' AND id='e9'", 1,
                                                 "pfall", got, sizeof(got)),
                                  got);
    clear_email_overlay();
    TEST_ASSERT_EQUAL_INT(0, fixture_proxy_q("pushFail=0"));
    remove_fixture_account("pfall");
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_push_fallback_to_poll);
    return UNITY_END();
}
