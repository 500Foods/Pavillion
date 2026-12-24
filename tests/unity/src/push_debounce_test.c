#include "harness.h"
#include "unity.h"


/* Two StateChange events inside 500 ms run Email/changes once. */
void test_push_debounce(void) {
    char path[160];
    char got[192];
    int before;
    int after;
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

    start_email_account("pdeb", "?emails=4", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='pdeb' AND state='idle'", 1, "pdeb", got, sizeof(got)),
        got);
    wait_push_live("pdeb");
    before = trace_count("Email/changes");
    write_email_delta( overlay);
    TEST_ASSERT_EQUAL_INT(0, fixture_proxy_q("pushState=1"));
    {
        char push_state[512];

        fixture_run_file(push_state, sizeof(push_state), "push-state");
        for (after = 0; after < 40 && pav_exists(push_state); after++) {
            usleep(25000);
        }
        TEST_ASSERT_FALSE(pav_exists(push_state));
    }
    TEST_ASSERT_EQUAL_INT(0, fixture_proxy_q("pushState=1"));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, "SELECT count(*) FROM email WHERE ra_id='pdeb/a1' AND id='e9'", 1,
                                                 "pdeb", got, sizeof(got)),
                                  got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='pdeb' AND state='idle'", 1, "pdeb", got, sizeof(got)),
        got);
    after = trace_count("Email/changes");
    TEST_ASSERT_TRUE(after > before);
    usleep(700000);
    TEST_ASSERT_EQUAL_INT(after, trace_count("Email/changes"));
    clear_email_overlay();
    remove_fixture_account("pdeb");
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_push_debounce);
    return UNITY_END();
}
