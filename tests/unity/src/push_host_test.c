#include "harness.h"
#include "unity.h"


/* Two logins on one host each hold an EventSource. An API call still finishes. */
void test_two_logins_keep_api_open(void) {
    const char *url = getenv("PAV_FIXTURE_URL");
    const char *ca = getenv("PAV_FIXTURE_CA");
    char path[160];
    char got[192];
    char session_url[512];
    json_t *root;
    int n;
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

    TEST_ASSERT_NOT_NULL_MESSAGE(url, "PAV_FIXTURE_URL must be set by make test");
    TEST_ASSERT_NOT_NULL_MESSAGE(ca, "PAV_FIXTURE_CA must be set by make test");
    start_email_account("phost", "?emails=4", path, sizeof(path));
    n = snprintf(session_url, sizeof(session_url), "%s/jmap/session?emails=4", url);
    TEST_ASSERT_TRUE(n > 0 && n < (int)sizeof(session_url));
    add_fixture_account("phost2", session_url, ca);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='phost' AND state='idle'", 1, "phost", got, sizeof(got)),
        got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='phost2' AND state='idle'", 1, "phost2", got, sizeof(got)),
        got);
    wait_push_live("phost");
    wait_push_live("phost2");
    TEST_ASSERT_TRUE(events_count() >= 2);
    write_email_delta(overlay);
    root = call_reply("sync.now", "{}");
    assert_ok(root);
    json_decref(root);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, "SELECT count(*) FROM email WHERE ra_id='phost/a1' AND id='e9'", 1,
                                                 "phost", got, sizeof(got)),
                                  got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, "SELECT count(*) FROM email WHERE ra_id='phost2/a1' AND id='e9'", 1,
                                                 "phost2", got, sizeof(got)),
                                  got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='phost' AND state='idle'", 1, "phost", got, sizeof(got)),
        got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='phost2' AND state='idle'", 1, "phost2", got, sizeof(got)),
        got);
    clear_email_overlay();
    remove_fixture_account("phost2");
    remove_fixture_account("phost");
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_two_logins_keep_api_open);
    return UNITY_END();
}
