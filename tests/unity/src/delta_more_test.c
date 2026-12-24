#include "harness.h"
#include "unity.h"


/* maxChanges follows maxObjectsInGet. Two short pages cover four changes. */
void test_delta_has_more_changes_loops(void) {
    char path[160];
    char got[192];
    char text[256];
    char *trace;
    int before;
    int after;
    static const char overlay[] =
        "{\"emailState\":\"em-2\",\"threadState\":\"th-2\",\"destroy\":[\"e0\"],"
        "\"update\":{\"e1\":{\"subject\":\"Updated 1\"},\"e2\":{\"subject\":\"Updated 2\"}},"
        "\"create\":[{\"id\":\"e9\",\"threadId\":\"t9\",\"mailboxIds\":{\"in\":true},"
        "\"keywords\":{\"$seen\":true},\"size\":1009,\"receivedAt\":\"2023-11-14T22:13:29Z\","
        "\"sentAt\":\"2023-11-14T22:12:59Z\",\"messageId\":[\"<e9@test-a.local>\"],"
        "\"subject\":\"Created 9\",\"from\":[{\"name\":\"Ann\",\"email\":\"ann@example.com\"}],"
        "\"to\":[{\"name\":\"Andrew\",\"email\":\"andrew@test-a.local\"}],\"preview\":\"preview 9\","
        "\"blobId\":\"b9\"}]}";

    start_email_account("dmore", "?maxObjectsInGet=2&emails=3", path, sizeof(path));
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path, "SELECT count(*) FROM email WHERE ra_id='dmore/a1'", 3, "dmore",
                                                 got, sizeof(got)),
                                  got);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, wait_count(path,
        "SELECT count(*) FROM account_state WHERE account_id='dmore' AND state='idle'", 1, "dmore", got, sizeof(got)),
        got);
    before = trace_count("Email/changes:");
    TEST_ASSERT_TRUE(before >= 0);
    write_email_delta( overlay);
    sync_one("dmore");
    wait_typed_state(path, "dmore", "Email", "em-2");
    TEST_ASSERT_EQUAL_INT(0, scalar_int(path, "SELECT count(*) FROM email WHERE ra_id='dmore/a1' AND id='e0'"));
    scalar_text(path, "SELECT subject FROM email WHERE ra_id='dmore/a1' AND id='e1'", text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("Updated 1", text);
    scalar_text(path, "SELECT subject FROM email WHERE ra_id='dmore/a1' AND id='e2'", text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("Updated 2", text);
    scalar_text(path, "SELECT subject FROM email WHERE ra_id='dmore/a1' AND id='e9'", text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("Created 9", text);
    after = trace_count("Email/changes:");
    TEST_ASSERT_TRUE(after >= before + 2);
    trace = load_trace();
    TEST_ASSERT_NOT_NULL(trace);
    TEST_ASSERT_NOT_NULL(strstr(trace, "Email/changes:0:1:1:more"));
    TEST_ASSERT_NOT_NULL(strstr(trace, "Email/changes:1:1:0:done"));
    free(trace);
    TEST_ASSERT_EQUAL_INT(1, trace_count("Email/changes:0:1:1:more"));
    TEST_ASSERT_EQUAL_INT(1, trace_count("Email/changes:1:1:0:done"));
    clear_email_overlay();
}


int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    pav_platform_install(pav_platform_fake());
    UNITY_BEGIN();
    RUN_TEST(test_delta_has_more_changes_loops);
    return UNITY_END();
}
